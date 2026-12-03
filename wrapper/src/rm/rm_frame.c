/* Retained Mode frames (IDirect3DRMFrame / IDirect3DRMFrame2) and the vector math.

   A frame's transform to its parent is a row-vector matrix: rows 0..2 are its x, y, z axes and row 3 its position,
   all in the parent's coordinates. A parent holds a reference to each child; a child released to 0 by the game
   (it releases its frames until they go) leaves its parent. */
#include "rm.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- math ---- */

void mat_identity(D3DRMMATRIX4D m)
{
    memset(m, 0, sizeof(D3DRMMATRIX4D));
    m[0][0] = m[1][1] = m[2][2] = m[3][3] = 1;
}

void mat_mul(D3DRMMATRIX4D out, const D3DRMMATRIX4D a, const D3DRMMATRIX4D b)
{
    D3DRMMATRIX4D r;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j];
    memcpy(out, r, sizeof r);
}

void mat_invert_rigid(D3DRMMATRIX4D out, const D3DRMMATRIX4D m)
{
    D3DRMMATRIX4D r;
    mat_identity(r);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r[i][j] = m[j][i];
    for (int j = 0; j < 3; j++)
        r[3][j] = -(m[3][0] * r[0][j] + m[3][1] * r[1][j] + m[3][2] * r[2][j]);
    memcpy(out, r, sizeof r);
}

/* general 4x4 inverse (frames may carry a scale) */
void mat_invert(D3DRMMATRIX4D out, const D3DRMMATRIX4D m)
{
    float a[4][8];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 8; j++) a[i][j] = j < 4 ? m[i][j] : (j - 4 == i);
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int r = c + 1; r < 4; r++) if (fabsf(a[r][c]) > fabsf(a[p][c])) p = r;
        if (fabsf(a[p][c]) < 1e-12f) { mat_invert_rigid(out, m); return; }
        if (p != c) for (int j = 0; j < 8; j++) { float t = a[c][j]; a[c][j] = a[p][j]; a[p][j] = t; }
        float d = a[c][c];
        for (int j = 0; j < 8; j++) a[c][j] /= d;
        for (int r = 0; r < 4; r++)
            if (r != c && a[r][c] != 0) {
                float f = a[r][c];
                for (int j = 0; j < 8; j++) a[r][j] -= f * a[c][j];
            }
    }
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) out[i][j] = a[i][j + 4];
}

D3DVECTOR vec_xform(const D3DRMMATRIX4D m, D3DVECTOR v)
{
    D3DVECTOR r = { v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + m[3][0],
                    v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + m[3][1],
                    v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + m[3][2] };
    return r;
}

D3DVECTOR vec_xform_dir(const D3DRMMATRIX4D m, D3DVECTOR v)
{
    D3DVECTOR r = { v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0],
                    v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1],
                    v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] };
    return r;
}

D3DVECTOR vec_cross(D3DVECTOR a, D3DVECTOR b)
{
    D3DVECTOR r = { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
    return r;
}

D3DVALUE vec_dot(D3DVECTOR a, D3DVECTOR b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

D3DVECTOR vec_normalize(D3DVECTOR v)
{
    D3DVALUE l = sqrtf(vec_dot(v, v));
    if (l > 1e-20f) { v.x /= l; v.y /= l; v.z /= l; }
    return v;
}

D3DVECTOR vec_sub(D3DVECTOR a, D3DVECTOR b)
{
    D3DVECTOR r = { a.x - b.x, a.y - b.y, a.z - b.z };
    return r;
}

/* ---- frames ---- */

#define FR(p) ((Frame *)(p))

static void list_add(void ***list, int *n, int *cap, void *item)
{
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 4;
        *list = realloc(*list, *cap * sizeof(void *));
    }
    (*list)[(*n)++] = item;
}

static BOOL list_remove(void **list, int *n, void *item)
{
    for (int i = 0; i < *n; i++)
        if (list[i] == item) {
            memmove(list + i, list + i + 1, (*n - i - 1) * sizeof(void *));
            (*n)--;
            return TRUE;
        }
    return FALSE;
}

static void attach(Frame *parent, Frame *child)    /* the parent takes a reference */
{
    obj_addref(&child->o);
    list_add((void ***)&parent->child, &parent->nchild, &parent->cchild, child);
    child->parent = parent;
}

Frame *frame_create(Frame *parent)
{
    Frame *f = calloc(1, sizeof *f);
    obj_init(&f->o, RM_FRAME, frame_vtbl);
    mat_identity(f->m);
    f->background = 0xff000000;
    f->fog_color = 0xff000000;
    f->fog_end = 1;
    f->fog_density = 1;
    if (parent) attach(parent, f);
    return f;
}

void frame_destroy(Frame *f)
{
    if (f->parent) list_remove((void **)f->parent->child, &f->parent->nchild, f);
    for (int i = 0; i < f->nchild; i++) {
        Frame *c = f->child[i];
        c->parent = NULL;
        obj_release(&c->o);
    }
    for (int i = 0; i < f->nvisual; i++) obj_release(f->visual[i]);
    for (int i = 0; i < f->nlight; i++) obj_release(&f->light[i]->o);
    free(f->child);
    free(f->visual);
    free(f->light);
    free(f);
}

Frame *frame_root(Frame *f)
{
    while (f->parent) f = f->parent;
    return f;
}

void frame_world(const Frame *f, D3DRMMATRIX4D out)
{
    memcpy(out, f->m, sizeof(D3DRMMATRIX4D));
    for (const Frame *p = f->parent; p; p = p->parent) mat_mul(out, out, p->m);
}

/* the matrix that takes coordinates of ref (NULL: the parent of f) to world coordinates */
static void ref_world(const Frame *f, const Frame *ref, D3DRMMATRIX4D out)
{
    if (ref) frame_world(ref, out);
    else if (f->parent) frame_world(f->parent, out);
    else mat_identity(out);
}

static void parent_world(const Frame *f, D3DRMMATRIX4D out)
{
    if (f->parent) frame_world(f->parent, out);
    else mat_identity(out);
}

static Frame *frame_arg(void *p)
{
    Frame *f = (Frame *)obj_from(p);
    return f && f->o.kind == RM_FRAME ? f : NULL;
}

static HRESULT WINAPI fr_AddChild(void *s, void *child)
{
    Frame *c = frame_arg(child), *f = FR(s);
    if (!c) return D3DRMERR_BADOBJECT;
    if (c->parent == f) return S_OK;
    D3DRMMATRIX4D w, pw, inv;          /* it keeps its place in the world, as in d3drm */
    frame_world(c, w);
    if (c->parent) {                    /* the old parent's reference goes to the new one */
        list_remove((void **)c->parent->child, &c->parent->nchild, c);
        list_add((void ***)&f->child, &f->nchild, &f->cchild, c);
        c->parent = f;
    } else attach(f, c);
    frame_world(f, pw);
    mat_invert(inv, pw);
    mat_mul(c->m, w, inv);
    return S_OK;
}

static HRESULT WINAPI fr_DeleteChild(void *s, void *child)
{
    Frame *c = frame_arg(child);
    if (!c || c->parent != FR(s)) return D3DRMERR_BADOBJECT;
    list_remove((void **)FR(s)->child, &FR(s)->nchild, c);
    c->parent = NULL;
    obj_release(&c->o);
    return S_OK;
}

static HRESULT WINAPI fr_AddLight(void *s, void *light)
{
    Light *l = (Light *)obj_from(light);
    if (!l || l->o.kind != RM_LIGHT) return D3DRMERR_BADOBJECT;
    obj_addref(&l->o);
    list_add((void ***)&FR(s)->light, &FR(s)->nlight, &FR(s)->clight, l);
    return S_OK;
}

static HRESULT WINAPI fr_DeleteLight(void *s, void *light)
{
    if (!list_remove((void **)FR(s)->light, &FR(s)->nlight, light)) return D3DRMERR_BADOBJECT;
    obj_release(light);
    return S_OK;
}

static HRESULT WINAPI fr_AddVisual(void *s, void *visual)
{
    Obj *v = obj_from(visual);
    if (!v || (v->kind != RM_MESH && v->kind != RM_MESHBUILDER && v->kind != RM_FRAME)) {
        log_once("d3drm: AddVisual of %p (%s): not drawn", visual, v ? rm_kind_name(v->kind) : "not ours");
        if (!v) return D3DRMERR_BADOBJECT;
    }
    obj_addref(v);
    list_add((void ***)&FR(s)->visual, &FR(s)->nvisual, &FR(s)->cvisual, v);
    return S_OK;
}

static HRESULT WINAPI fr_DeleteVisual(void *s, void *visual)
{
    if (!list_remove((void **)FR(s)->visual, &FR(s)->nvisual, visual)) return D3DRMERR_BADOBJECT;
    obj_release(visual);
    return S_OK;
}

static HRESULT WINAPI fr_GetParent(void *s, void **out)
{
    *out = FR(s)->parent;
    if (*out) obj_addref(*out);
    return S_OK;
}

static HRESULT WINAPI fr_GetScene(void *s, void **out)
{
    *out = frame_root(FR(s));
    obj_addref(*out);
    return S_OK;
}

static HRESULT WINAPI fr_GetPosition(void *s, void *ref, D3DVECTOR *pos)
{
    D3DRMMATRIX4D w, rw, inv;
    frame_world(FR(s), w);
    ref_world(FR(s), frame_arg(ref), rw);
    mat_invert(inv, rw);
    D3DVECTOR p = { w[3][0], w[3][1], w[3][2] };
    *pos = vec_xform(inv, p);
    return S_OK;
}

static HRESULT WINAPI fr_GetOrientation(void *s, void *ref, D3DVECTOR *dir, D3DVECTOR *up)
{
    D3DRMMATRIX4D w, rw, inv;
    frame_world(FR(s), w);
    ref_world(FR(s), frame_arg(ref), rw);
    mat_invert(inv, rw);
    D3DVECTOR z = { w[2][0], w[2][1], w[2][2] }, y = { w[1][0], w[1][1], w[1][2] };
    *dir = vec_normalize(vec_xform_dir(inv, z));
    *up = vec_normalize(vec_xform_dir(inv, y));
    return S_OK;
}

static HRESULT WINAPI fr_GetTransform(void *s, D3DRMMATRIX4D out)
{
    memcpy(out, FR(s)->m, sizeof(D3DRMMATRIX4D));
    return S_OK;
}

/* the world position of the frame expressed in ref, stored as the frame's position in its parent */
static HRESULT WINAPI fr_SetPosition(void *s, void *ref, D3DVALUE x, D3DVALUE y, D3DVALUE z)
{
    Frame *f = FR(s);
    D3DRMMATRIX4D rw, pw, inv;
    ref_world(f, frame_arg(ref), rw);
    D3DVECTOR p = { x, y, z };
    p = vec_xform(rw, p);
    parent_world(f, pw);
    mat_invert(inv, pw);
    p = vec_xform(inv, p);
    f->m[3][0] = p.x; f->m[3][1] = p.y; f->m[3][2] = p.z;
    return S_OK;
}

/* z axis along dir and y axis toward up, both in ref; the position stays */
static HRESULT WINAPI fr_SetOrientation(void *s, void *ref, D3DVALUE dx, D3DVALUE dy, D3DVALUE dz, D3DVALUE ux,
                                        D3DVALUE uy, D3DVALUE uz)
{
    Frame *f = FR(s);
    D3DVECTOR d = { dx, dy, dz }, u = { ux, uy, uz };
    d = vec_normalize(d);
    D3DVECTOR x = vec_normalize(vec_cross(u, d));
    if (vec_dot(x, x) < 0.5f) return D3DRMERR_BADVALUE;   /* up along dir */
    D3DVECTOR y = vec_cross(d, x);
    D3DRMMATRIX4D r, rw, pw, inv;
    mat_identity(r);
    r[0][0] = x.x; r[0][1] = x.y; r[0][2] = x.z;
    r[1][0] = y.x; r[1][1] = y.y; r[1][2] = y.z;
    r[2][0] = d.x; r[2][1] = d.y; r[2][2] = d.z;
    ref_world(f, frame_arg(ref), rw);
    rw[3][0] = rw[3][1] = rw[3][2] = 0;
    mat_mul(r, r, rw);                  /* axes in world */
    parent_world(f, pw);
    pw[3][0] = pw[3][1] = pw[3][2] = 0;
    mat_invert(inv, pw);
    mat_mul(r, r, inv);                 /* axes in the parent */
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) f->m[i][j] = r[i][j];
    return S_OK;
}

static HRESULT WINAPI fr_SetRotation(void *s, void *ref, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta)
{
    rm_unimplemented("Frame::SetRotation (the frame does not spin)");
    return S_OK;
}

static HRESULT WINAPI fr_AddTransform(void *s, DWORD type, D3DRMMATRIX4D m)
{
    Frame *f = FR(s);
    switch (type) {
    case 0: memcpy(f->m, m, sizeof(D3DRMMATRIX4D)); break;   /* replace */
    case 1: mat_mul(f->m, m, f->m); break;                     /* before */
    default: mat_mul(f->m, f->m, m); break;                    /* after */
    }
    return S_OK;
}

static HRESULT WINAPI fr_AddTranslation(void *s, DWORD type, D3DVALUE x, D3DVALUE y, D3DVALUE z)
{
    D3DRMMATRIX4D m;
    mat_identity(m);
    m[3][0] = x; m[3][1] = y; m[3][2] = z;
    return fr_AddTransform(s, type, m);
}

static HRESULT WINAPI fr_AddScale(void *s, DWORD type, D3DVALUE x, D3DVALUE y, D3DVALUE z)
{
    D3DRMMATRIX4D m;
    mat_identity(m);
    m[0][0] = x; m[1][1] = y; m[2][2] = z;
    return fr_AddTransform(s, type, m);
}

static HRESULT WINAPI fr_AddRotation(void *s, DWORD type, D3DVALUE x, D3DVALUE y, D3DVALUE z, D3DVALUE theta)
{
    D3DVECTOR axis = { x, y, z }, e[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    D3DRMMATRIX4D m;
    mat_identity(m);
    axis = vec_normalize(axis);
    D3DVALUE c = cosf(theta), sn = sinf(theta);
    for (int i = 0; i < 3; i++) {
        D3DVECTOR v = e[i], k = vec_cross(axis, v);
        D3DVALUE d = vec_dot(axis, v);
        m[i][0] = v.x * c + k.x * sn + axis.x * d * (1 - c);
        m[i][1] = v.y * c + k.y * sn + axis.y * d * (1 - c);
        m[i][2] = v.z * c + k.z * sn + axis.z * d * (1 - c);
    }
    return fr_AddTransform(s, type, m);
}

static HRESULT WINAPI fr_Transform(void *s, D3DVECTOR *d, D3DVECTOR *v)
{
    D3DRMMATRIX4D w;
    frame_world(FR(s), w);
    *d = vec_xform(w, *v);
    return S_OK;
}

static HRESULT WINAPI fr_InverseTransform(void *s, D3DVECTOR *d, D3DVECTOR *v)
{
    D3DRMMATRIX4D w, inv;
    frame_world(FR(s), w);
    mat_invert(inv, w);
    *d = vec_xform(inv, *v);
    return S_OK;
}

static HRESULT WINAPI fr_SetSortMode(void *s, DWORD m) { FR(s)->sort = m; return S_OK; }
static DWORD WINAPI fr_GetSortMode(void *s) { return FR(s)->sort; }
static HRESULT WINAPI fr_SetZbufferMode(void *s, DWORD m) { FR(s)->zbuffer = m; return S_OK; }
static DWORD WINAPI fr_GetZbufferMode(void *s) { return FR(s)->zbuffer; }

static D3DCOLOR rgb_color(D3DVALUE r, D3DVALUE g, D3DVALUE b)
{
    int R = (int)(min(max(r, 0), 1) * 255 + 0.5f), G = (int)(min(max(g, 0), 1) * 255 + 0.5f), B = (int)(min(max(b, 0), 1) * 255 + 0.5f);
    return RGBA_MAKE(R, G, B, 255);
}

static D3DCOLOR WINAPI fr_GetSceneBackground(void *s) { return FR(s)->background; }
static HRESULT WINAPI fr_SetSceneBackground(void *s, D3DCOLOR c) { FR(s)->background = c; return S_OK; }
static HRESULT WINAPI fr_SetSceneBackgroundRGB(void *s, D3DVALUE r, D3DVALUE g, D3DVALUE b) { FR(s)->background = rgb_color(r, g, b); return S_OK; }
static D3DCOLOR WINAPI fr_GetSceneFogColor(void *s) { return FR(s)->fog_color; }
static BOOL WINAPI fr_GetSceneFogEnable(void *s) { return FR(s)->fog; }
static DWORD WINAPI fr_GetSceneFogMode(void *s) { return FR(s)->fog_mode; }
static HRESULT WINAPI fr_GetSceneFogParams(void *s, D3DVALUE *start, D3DVALUE *end, D3DVALUE *density)
{
    if (start) *start = FR(s)->fog_start;
    if (end) *end = FR(s)->fog_end;
    if (density) *density = FR(s)->fog_density;
    return S_OK;
}
static HRESULT WINAPI fr_SetSceneFogEnable(void *s, BOOL b) { FR(s)->fog = b; return S_OK; }
static HRESULT WINAPI fr_SetSceneFogColor(void *s, D3DCOLOR c) { FR(s)->fog_color = c; return S_OK; }
static HRESULT WINAPI fr_SetSceneFogMode(void *s, DWORD m) { FR(s)->fog_mode = m; return S_OK; }
static HRESULT WINAPI fr_SetSceneFogParams(void *s, D3DVALUE start, D3DVALUE end, D3DVALUE density)
{
    FR(s)->fog_start = start; FR(s)->fog_end = end; FR(s)->fog_density = density;
    return S_OK;
}
static HRESULT WINAPI fr_SetColor(void *s, D3DCOLOR c) { return S_OK; }
static HRESULT WINAPI fr_SetColorRGB(void *s, D3DVALUE r, D3DVALUE g, D3DVALUE b) { return S_OK; }
static D3DCOLOR WINAPI fr_GetColor(void *s) { return 0xffffffff; }
static HRESULT WINAPI fr_SetMaterialMode(void *s, DWORD m) { return S_OK; }
static DWORD WINAPI fr_GetMaterialMode(void *s) { return 0; }

STUB2(fr_AddMoveCallback)
STUB1(fr_GetChildren)
STUB1(fr_GetLights)
STUB3(fr_GetRotation)
STUB1(fr_GetTexture)
STUB3(fr_GetVelocity)
STUB1(fr_GetVisuals)
STUB2(fr_GetTextureTopology)
STUB5(fr_Load)
STUB3(fr_LookAt)
static HRESULT WINAPI fr_Move(void *s, D3DVALUE delta) { return S_OK; }
STUB2(fr_DeleteMoveCallback)
STUB1(fr_GetSceneBackgroundDepth)
STUB1(fr_SetSceneBackgroundDepth)
STUB1(fr_SetSceneBackgroundImage)
STUB1(fr_SetTexture)
STUB2(fr_SetTextureTopology)
STUB5(fr_SetVelocity)
STUB3(fr_AddMoveCallback2)
STUB1(fr_GetBox)
STUB0(fr_GetBoxEnable)
STUB2(fr_GetAxes)
STUB1(fr_GetMaterial)
STUB0(fr_GetInheritAxes)
STUB1(fr_GetHierarchyBox)
STUB1(fr_SetBox)
STUB1(fr_SetBoxEnable)
STUB6(fr_SetAxes)
STUB1(fr_SetInheritAxes)
STUB1(fr_SetMaterial)
STUB2(fr_SetQuaternion)
STUB4(fr_RayPick)
STUB3(fr_Save)

const void *const frame_vtbl[] = {
    OBJECT_METHODS,
    fr_AddChild, fr_AddLight, fr_AddMoveCallback, fr_AddTransform, fr_AddTranslation, fr_AddScale, fr_AddRotation,
    fr_AddVisual, fr_GetChildren, fr_GetColor, fr_GetLights, fr_GetMaterialMode, fr_GetParent, fr_GetPosition,
    fr_GetRotation, fr_GetScene, fr_GetSortMode, fr_GetTexture, fr_GetTransform, fr_GetVelocity, fr_GetOrientation,
    fr_GetVisuals, fr_GetTextureTopology, fr_InverseTransform, fr_Load, fr_LookAt, fr_Move, fr_DeleteChild,
    fr_DeleteLight, fr_DeleteMoveCallback, fr_DeleteVisual, fr_GetSceneBackground, fr_GetSceneBackgroundDepth,
    fr_GetSceneFogColor, fr_GetSceneFogEnable, fr_GetSceneFogMode, fr_GetSceneFogParams, fr_SetSceneBackground,
    fr_SetSceneBackgroundRGB, fr_SetSceneBackgroundDepth, fr_SetSceneBackgroundImage, fr_SetSceneFogEnable,
    fr_SetSceneFogColor, fr_SetSceneFogMode, fr_SetSceneFogParams, fr_SetColor, fr_SetColorRGB, fr_GetZbufferMode,
    fr_SetMaterialMode, fr_SetOrientation, fr_SetPosition, fr_SetRotation, fr_SetSortMode, fr_SetTexture,
    fr_SetTextureTopology, fr_SetVelocity, fr_SetZbufferMode, fr_Transform,
    fr_AddMoveCallback2, fr_GetBox, fr_GetBoxEnable, fr_GetAxes, fr_GetMaterial, fr_GetInheritAxes,
    fr_GetHierarchyBox, fr_SetBox, fr_SetBoxEnable, fr_SetAxes, fr_SetInheritAxes, fr_SetMaterial, fr_SetQuaternion,
    fr_RayPick, fr_Save,
};
