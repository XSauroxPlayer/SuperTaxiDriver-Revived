/* Retained Mode drawing: Viewport::Clear and Viewport::Render through the game's IDirect3DDevice2.

   We light the vertices (RGB model: emissive + color x (ambient + sum of diffuse) + specular), compute the fog
   factor (in the specular alpha, as Direct3D's vertex fog) and send world-space D3DLVERTEX triangles; the device
   transforms them with our view and projection, clips and rasterizes them (at the port's resolution). Faces
   with a color alpha below 1 are blended after the opaque ones, the farthest first. */
#include "rm.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    D3DVECTOR dir;              /* directional: the way the light travels (the frame's z axis) */
    D3DVECTOR pos;              /* point and spot: where it is */
    float r, g, b;
    const Light *l;
} LightW;

typedef struct {
    Device *d;
    Viewport *v;
    Frame *root;
    D3DVECTOR cam_pos, cam_z;
    float amb_r, amb_g, amb_b;
    LightW lights[32];
    int nlights;
} Ctx;

/* deferred transparent groups */
typedef struct {
    float depth;
    int first, count;           /* in g_tverts */
    DWORD tex_handle;
    BOOL keyed, perspective;
    int shade;
} Deferred;

static D3DLVERTEX *g_verts, *g_tverts;
static int g_cverts, g_ntverts, g_ctverts;
static Deferred *g_def;
static int g_ndef, g_cdef;

static D3DLVERTEX *verts(int n)
{
    if (n > g_cverts) { g_cverts = n * 2; g_verts = realloc(g_verts, g_cverts * sizeof *g_verts); }
    return g_verts;
}

static void color_rgb(D3DCOLOR c, float *r, float *g, float *b)
{
    *r = ((c >> 16) & 255) / 255.0f; *g = ((c >> 8) & 255) / 255.0f; *b = (c & 255) / 255.0f;
}

static BYTE c8(float v) { return (BYTE)(v <= 0 ? 0 : v >= 1 ? 255 : (int)(v * 255 + 0.5f)); }

/* ---- scene walk ---- */

static void collect_lights(Ctx *c, Frame *f, const D3DRMMATRIX4D parent)
{
    D3DRMMATRIX4D w;
    mat_mul(w, f->m, parent);
    for (int i = 0; i < f->nlight; i++) {
        const Light *l = f->light[i];
        if (l->type == RMLIGHT_AMBIENT) { c->amb_r += l->r; c->amb_g += l->g; c->amb_b += l->b; continue; }
        if (c->nlights == ARRAYSIZE(c->lights)) continue;
        LightW *o = &c->lights[c->nlights++];
        D3DVECTOR z = { w[2][0], w[2][1], w[2][2] };
        o->dir = vec_normalize(z);
        o->pos.x = w[3][0]; o->pos.y = w[3][1]; o->pos.z = w[3][2];
        o->r = l->r; o->g = l->g; o->b = l->b;
        o->l = l;
    }
    for (int i = 0; i < f->nchild; i++) collect_lights(c, f->child[i], w);
}

/* color and specular (with the fog factor in its alpha) of a point with normal n */
static void shade_point(const Ctx *c, const Group *g, BOOL lit, D3DVECTOR p, D3DVECTOR n, float base_r, float base_g,
                        float base_b, BYTE alpha, DWORD *color, DWORD *specular)
{
    float r = base_r, gg = base_g, b = base_b, sr = 0, sg = 0, sb = 0;
    if (lit) {
        float dr = c->amb_r, dg = c->amb_g, db = c->amb_b;
        BOOL spec = g->mat.power > 0 && (g->mat.sr > 0 || g->mat.sg > 0 || g->mat.sb > 0);
        D3DVECTOR view = spec ? vec_normalize(vec_sub(c->cam_pos, p)) : p;
        for (int i = 0; i < c->nlights; i++) {
            const LightW *l = &c->lights[i];
            D3DVECTOR to;               /* toward the light */
            float att = 1;
            if (l->l->type == RMLIGHT_DIRECTIONAL) { to.x = -l->dir.x; to.y = -l->dir.y; to.z = -l->dir.z; }
            else if (l->l->type == RMLIGHT_PARALLELPOINT) to = vec_normalize(vec_sub(l->pos, p));
            else {
                D3DVECTOR dv = vec_sub(l->pos, p);
                float dist = sqrtf(vec_dot(dv, dv));
                if (dist > l->l->range) continue;
                to = vec_normalize(dv);
                float a = l->l->att0 + l->l->att1 * dist + l->l->att2 * dist * dist;
                att = a > 1e-6f ? 1 / a : 1;
                if (l->l->type == RMLIGHT_SPOT) {
                    float cs = -vec_dot(to, l->dir), cu = cosf(l->l->umbra), cp = cosf(l->l->penumbra);
                    if (cs <= cp) continue;
                    if (cs < cu) att *= (cs - cp) / (cu - cp);
                }
            }
            float d = vec_dot(n, to);
            if (d <= 0) continue;
            dr += l->r * d * att; dg += l->g * d * att; db += l->b * d * att;
            if (spec) {
                D3DVECTOR h = { to.x + view.x, to.y + view.y, to.z + view.z };
                float s = vec_dot(n, vec_normalize(h));
                if (s > 0) {
                    s = powf(s, g->mat.power) * att;
                    sr += g->mat.sr * l->r * s; sg += g->mat.sg * l->g * s; sb += g->mat.sb * l->b * s;
                }
            }
        }
        r = g->mat.er + base_r * dr;
        gg = g->mat.eg + base_g * dg;
        b = g->mat.eb + base_b * db;
    }
    float fog = 1;
    const Frame *s = c->root;
    if (s->fog) {
        float z = vec_dot(vec_sub(p, c->cam_pos), c->cam_z);
        z /= g_rm_distance;            /* the fog moves out with the draw distance */
        if (s->fog_mode == RMFOG_LINEAR) fog = s->fog_end > s->fog_start ? (s->fog_end - z) / (s->fog_end - s->fog_start) : 1;
        else if (s->fog_mode == RMFOG_EXPONENTIAL) fog = expf(-s->fog_density * z);
        else fog = expf(-(s->fog_density * z) * (s->fog_density * z));
    }
    *color = RGBA_MAKE(c8(r), c8(gg), c8(b), alpha);
    *specular = RGBA_MAKE(c8(sr), c8(sg), c8(sb), c8(fog));
}

static DWORD texture_handle(Device *d, Texture *t)
{
    if (!t || !t->tex2) return 0;
    if (t->handle_dev != d->dev) {
        t->handle = 0;
        if (FAILED(IDirect3DTexture2_GetHandle(t->tex2, d->dev, &t->handle))) t->handle = 0;
        t->handle_dev = d->dev;
    }
    return t->handle;
}

static void set_rs(IDirect3DDevice2 *dev, D3DRENDERSTATETYPE s, DWORD v) { IDirect3DDevice2_SetRenderState(dev, s, v); }

static void draw_list(Device *d, const D3DLVERTEX *v, int n, DWORD tex, BOOL keyed, BOOL perspective, int shade)
{
    IDirect3DDevice2 *dev = d->dev;
    set_rs(dev, D3DRENDERSTATE_TEXTUREHANDLE, tex);
    set_rs(dev, D3DRENDERSTATE_COLORKEYENABLE, tex && keyed);
    set_rs(dev, D3DRENDERSTATE_TEXTUREPERSPECTIVE, perspective);
    set_rs(dev, D3DRENDERSTATE_SHADEMODE, shade);
    for (int at = 0; at < n; ) {        /* in pieces the device takes */
        int k = min(n - at, 65535 / 3 * 3);
        IDirect3DDevice2_DrawPrimitive(dev, D3DPT_TRIANGLELIST, D3DVT_LVERTEX, (void *)(v + at), k, D3DDP_WAIT);
        at += k;
    }
}

static void draw_group(Ctx *c, Group *g, const D3DRMMATRIX4D w)
{
    if (!g->ntri) return;
    Device *d = c->d;
    D3DRMRENDERQUALITY q = g->quality;
    int shade = (int)min(q & D3DRMSHADE_MASK, d->quality & D3DRMSHADE_MASK);
    BOOL lit = (q & D3DRMLIGHT_MASK) == D3DRMLIGHT_ON && (d->quality & D3DRMLIGHT_MASK) == D3DRMLIGHT_ON;
    BOOL flat = shade == D3DRMSHADE_FLAT && !g_rm_shading;
    float br, bg, bb;
    color_rgb(g->color, &br, &bg, &bb);
    BYTE alpha = (BYTE)(g->color >> 24);
    BOOL blend = alpha < 255;
    Texture *t = g->mat.tex;
    DWORD tex = texture_handle(d, t);

    /* the group's vertices in the world, lit per vertex when smooth */
    static D3DVECTOR *wp, *wn;
    static DWORD *col, *spc;
    static unsigned cap;
    if (g->nv > cap) {
        cap = g->nv * 2;
        wp = realloc(wp, cap * sizeof *wp); wn = realloc(wn, cap * sizeof *wn);
        col = realloc(col, cap * sizeof *col); spc = realloc(spc, cap * sizeof *spc);
    }
    for (unsigned i = 0; i < g->nv; i++) {
        wp[i] = vec_xform(w, g->v[i].position);
        wn[i] = vec_normalize(vec_xform_dir(w, g->v[i].normal));
        if (!flat) shade_point(c, g, lit, wp[i], wn[i], br, bg, bb, alpha, &col[i], &spc[i]);
    }
    int n = g->ntri * 3;
    D3DLVERTEX *out;
    if (blend) {
        if (g_ntverts + n > g_ctverts) { g_ctverts = (g_ntverts + n) * 2; g_tverts = realloc(g_tverts, g_ctverts * sizeof *g_tverts); }
        out = g_tverts + g_ntverts;
    } else out = verts(n);
    D3DVECTOR centre = { 0, 0, 0 };
    for (unsigned t3 = 0; t3 < g->ntri; t3++) {
        const WORD *ix = g->tri + t3 * 3;
        DWORD fc = 0, fs = 0;
        if (flat) {
            D3DVECTOR fn = { wn[ix[0]].x + wn[ix[1]].x + wn[ix[2]].x, wn[ix[0]].y + wn[ix[1]].y + wn[ix[2]].y,
                             wn[ix[0]].z + wn[ix[1]].z + wn[ix[2]].z };
            D3DVECTOR fp = { (wp[ix[0]].x + wp[ix[1]].x + wp[ix[2]].x) / 3, (wp[ix[0]].y + wp[ix[1]].y + wp[ix[2]].y) / 3,
                             (wp[ix[0]].z + wp[ix[1]].z + wp[ix[2]].z) / 3 };
            shade_point(c, g, lit, fp, vec_normalize(fn), br, bg, bb, alpha, &fc, &fs);
        }
        for (int k = 0; k < 3; k++) {
            unsigned i = ix[k];
            D3DLVERTEX *o = &out[t3 * 3 + k];
            o->x = wp[i].x; o->y = wp[i].y; o->z = wp[i].z;
            o->dwReserved = 0;
            o->color = flat ? fc : col[i];
            o->specular = flat ? fs : spc[i];
            if (flat && c->root->fog) {  /* fog stays per vertex */
                DWORD dummy, s2;
                shade_point(c, g, FALSE, wp[i], wn[i], 0, 0, 0, 0, &dummy, &s2);
                o->specular = (o->specular & 0x00ffffff) | (s2 & 0xff000000);
            }
            o->tu = g->v[i].tu; o->tv = g->v[i].tv;
            centre.x += wp[i].x; centre.y += wp[i].y; centre.z += wp[i].z;
        }
    }
    int sm = flat ? D3DSHADE_FLAT : D3DSHADE_GOURAUD;
    if (!blend) {
        draw_list(d, out, n, tex, t && t->keyed, g->perspective, sm);
        return;
    }
    if (g_ndef == g_cdef) { g_cdef = g_cdef ? g_cdef * 2 : 16; g_def = realloc(g_def, g_cdef * sizeof *g_def); }
    Deferred *df = &g_def[g_ndef++];
    centre.x /= n; centre.y /= n; centre.z /= n;
    df->depth = vec_dot(vec_sub(centre, c->cam_pos), c->cam_z);
    df->first = g_ntverts; df->count = n;
    df->tex_handle = tex; df->keyed = t && t->keyed; df->perspective = g->perspective; df->shade = sm;
    g_ntverts += n;
}

static void draw_frame(Ctx *c, Frame *f, const D3DRMMATRIX4D parent)
{
    D3DRMMATRIX4D w;
    mat_mul(w, f->m, parent);
    for (int i = 0; i < f->nvisual; i++) {
        Obj *v = f->visual[i];
        if (v->kind == RM_FRAME) { draw_frame(c, (Frame *)v, w); continue; }
        Mesh *m = mesh_of_visual(v);
        if (m) for (int k = 0; k < m->ngroups; k++) draw_group(c, &m->groups[k], w);
    }
    for (int i = 0; i < f->nchild; i++) draw_frame(c, f->child[i], w);
}

static int cmp_depth(const void *a, const void *b)
{
    float da = ((const Deferred *)a)->depth, db = ((const Deferred *)b)->depth;
    return da < db ? 1 : da > db ? -1 : 0;
}

/* ---- viewport ---- */

HRESULT viewport_clear(Viewport *v)
{
    if (!v->vp) return D3DRMERR_BADOBJECT;
    Frame *root = frame_root(v->camera);
    D3DMATERIAL m = { sizeof m };
    color_rgb(root->background, &m.dcvDiffuse.r, &m.dcvDiffuse.g, &m.dcvDiffuse.b);
    m.dcvDiffuse.a = 1;
    if (v->bg) {
        IDirect3DMaterial2_SetMaterial(v->bg, &m);
        IDirect3DViewport2_SetBackground(v->vp, v->bg_handle);
    }
    D3DRECT r = { v->x, v->y, v->x + v->w, v->y + v->h };
    return IDirect3DViewport2_Clear(v->vp, 1, &r, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER);
}

HRESULT viewport_render(Viewport *v, Frame *scene)
{
    Device *d = v->dev;
    IDirect3DDevice2 *dev = d->dev;
    Ctx c = { d, v, frame_root(scene) };

    D3DRMMATRIX4D cam, view, proj, ident;
    frame_world(v->camera, cam);
    mat_invert(view, cam);
    c.cam_pos.x = cam[3][0]; c.cam_pos.y = cam[3][1]; c.cam_pos.z = cam[3][2];
    D3DVECTOR z = { cam[2][0], cam[2][1], cam[2][2] };
    c.cam_z = vec_normalize(z);

    float hx = v->field, hy = v->field;
    if (v->uniform && v->w && v->h) {
        if (g_rm_field_vertical) hx = v->field * v->w / v->h;
        else hy = v->field * v->h / v->w;
    }
    float q = v->back / (v->back - v->front);
    memset(proj, 0, sizeof proj);
    proj[0][0] = v->front / hx;
    proj[1][1] = v->front / hy;
    proj[2][2] = q;
    proj[2][3] = 1;
    proj[3][2] = -q * v->front;
    mat_identity(ident);

    /* lights of the whole scene */
    D3DRMMATRIX4D above;
    if (scene->parent) frame_world(scene->parent, above); else mat_identity(above);
    collect_lights(&c, frame_root(scene), ident);

    HRESULT hr = IDirect3DDevice2_BeginScene(dev);
    BOOL in_scene = SUCCEEDED(hr);
    IDirect3DDevice2_SetCurrentViewport(dev, v->vp);
    IDirect3DDevice2_SetTransform(dev, D3DTRANSFORMSTATE_WORLD, (D3DMATRIX *)ident);
    IDirect3DDevice2_SetTransform(dev, D3DTRANSFORMSTATE_VIEW, (D3DMATRIX *)view);
    IDirect3DDevice2_SetTransform(dev, D3DTRANSFORMSTATE_PROJECTION, (D3DMATRIX *)proj);

    int zmode = c.root->zbuffer;
    set_rs(dev, D3DRENDERSTATE_ZENABLE, zmode != RMZBUFFER_DISABLE);
    set_rs(dev, D3DRENDERSTATE_ZWRITEENABLE, TRUE);
    set_rs(dev, D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);
    set_rs(dev, D3DRENDERSTATE_CULLMODE, D3DCULL_CCW);
    set_rs(dev, D3DRENDERSTATE_FILLMODE, (d->quality & D3DRMFILL_MASK) == D3DRMFILL_WIREFRAME ? D3DFILL_WIREFRAME :
                                         (d->quality & D3DRMFILL_MASK) == D3DRMFILL_POINTS ? D3DFILL_POINT : D3DFILL_SOLID);
    DWORD filter = d->texture_quality ? D3DFILTER_LINEAR : D3DFILTER_NEAREST;
    set_rs(dev, D3DRENDERSTATE_TEXTUREMAG, filter);
    set_rs(dev, D3DRENDERSTATE_TEXTUREMIN, filter);
    set_rs(dev, D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_MODULATEALPHA);
    set_rs(dev, D3DRENDERSTATE_TEXTUREADDRESS, D3DTADDRESS_WRAP);
    set_rs(dev, D3DRENDERSTATE_DITHERENABLE, d->dither);
    set_rs(dev, D3DRENDERSTATE_SPECULARENABLE, TRUE);
    set_rs(dev, D3DRENDERSTATE_FOGENABLE, c.root->fog);
    set_rs(dev, D3DRENDERSTATE_FOGCOLOR, c.root->fog_color);
    set_rs(dev, D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    set_rs(dev, D3DRENDERSTATE_ALPHATESTENABLE, FALSE);

    g_ntverts = 0;
    g_ndef = 0;
    draw_frame(&c, scene, above);

    if (g_ndef) {
        qsort(g_def, g_ndef, sizeof *g_def, cmp_depth);
        set_rs(dev, D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
        set_rs(dev, D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
        set_rs(dev, D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
        set_rs(dev, D3DRENDERSTATE_ZWRITEENABLE, FALSE);
        for (int i = 0; i < g_ndef; i++) {
            const Deferred *df = &g_def[i];
            draw_list(d, g_tverts + df->first, df->count, df->tex_handle, df->keyed, df->perspective, df->shade);
        }
        set_rs(dev, D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
        set_rs(dev, D3DRENDERSTATE_ZWRITEENABLE, TRUE);
    }
    if (in_scene) IDirect3DDevice2_EndScene(dev);
    return S_OK;
}
