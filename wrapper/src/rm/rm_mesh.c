/* Retained Mode meshes: IDirect3DRMMeshBuilder2 (with the binary .x loader) and IDirect3DRMMesh.

   MeshBuilder::CreateMesh makes one group per material (in material order, the unused ones left out), and in a
   group one vertex per distinct (position, normal) pair, in the order the faces reach them. The game keeps a copy
   of the car meshes' vertices in buffers of 9 groups x 150 vertices (it dents them in crashes and restores them):
   this layout gives at most 140 vertices per group for the cars, as the original d3drm must have. */
#include "rm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ==== the .x loader (binary, 32-bit floats; Mesh, MeshNormals, MeshTextureCoords, MeshMaterialList, Material,
   TextureFilename: all Super Taxi Driver uses) ==== */

enum { T_NAME = 1, T_STRING = 2, T_INTEGER = 3, T_GUID = 5, T_INTEGER_LIST = 6, T_FLOAT_LIST = 7,
       T_OBRACE = 10, T_CBRACE = 11, T_TEMPLATE = 31 };

typedef struct XObj XObj;
struct XObj {
    char tmpl[48];
    DWORD *ints; int nints, cints;
    float *floats; int nfloats, cfloats;
    char str[260];
    XObj **child; int nchild, cchild;
};

static void x_free(XObj *o)
{
    for (int i = 0; i < o->nchild; i++) x_free(o->child[i]);
    free(o->child); free(o->ints); free(o->floats); free(o);
}

static void push_int(XObj *o, DWORD v)
{
    if (o->nints == o->cints) { o->cints = o->cints ? o->cints * 2 : 64; o->ints = realloc(o->ints, o->cints * 4); }
    o->ints[o->nints++] = v;
}

static void push_float(XObj *o, float v)
{
    if (o->nfloats == o->cfloats) { o->cfloats = o->cfloats ? o->cfloats * 2 : 64; o->floats = realloc(o->floats, o->cfloats * 4); }
    o->floats[o->nfloats++] = v;
}

static void push_child(XObj *o, XObj *c)
{
    if (o->nchild == o->cchild) { o->cchild = o->cchild ? o->cchild * 2 : 4; o->child = realloc(o->child, o->cchild * sizeof *o->child); }
    o->child[o->nchild++] = c;
}

/* parses the file into a tree under root; FALSE on a format we do not read */
static BOOL x_parse(const BYTE *d, DWORD size, XObj *root)
{
    if (size < 16 || memcmp(d, "xof ", 4) || memcmp(d + 8, "bin ", 4) || memcmp(d + 12, "0032", 4)) return FALSE;
    XObj *stack[32];
    int depth = 0, skip = 0;    /* skip: inside a template declaration, its brace depth */
    stack[0] = root;
    char pending[48] = "";
    DWORD p = 16;
#define NEED(n) do { if (p + (n) > size) return FALSE; } while (0)
    while (p + 2 <= size) {
        WORD t = *(const WORD *)(d + p);
        p += 2;
        DWORD n;
        switch (t) {
        case T_NAME:
            NEED(4); n = *(const DWORD *)(d + p); p += 4; NEED(n);
            if (!pending[0] && !skip) { memcpy(pending, d + p, min(n, sizeof pending - 1)); pending[min(n, sizeof pending - 1)] = 0; }
            p += n;
            break;
        case T_STRING:
            NEED(4); n = *(const DWORD *)(d + p); p += 4; NEED(n + 2);
            if (!skip && depth > 0) {
                XObj *o = stack[depth];
                DWORD k = min(n, sizeof o->str - 1);
                memcpy(o->str, d + p, k);
                o->str[k] = 0;
            }
            p += n + 2;         /* and the terminator token */
            break;
        case T_INTEGER:
            NEED(4);
            if (!skip && depth > 0) push_int(stack[depth], *(const DWORD *)(d + p));
            p += 4;
            break;
        case T_GUID: NEED(16); p += 16; break;
        case T_INTEGER_LIST:
            NEED(4); n = *(const DWORD *)(d + p); p += 4; NEED(n * 4);
            for (DWORD i = 0; i < n && !skip && depth > 0; i++) push_int(stack[depth], ((const DWORD *)(d + p))[i]);
            p += n * 4;
            break;
        case T_FLOAT_LIST:
            NEED(4); n = *(const DWORD *)(d + p); p += 4; NEED(n * 4);
            for (DWORD i = 0; i < n && !skip && depth > 0; i++) push_float(stack[depth], ((const float *)(d + p))[i]);
            p += n * 4;
            break;
        case T_TEMPLATE:
            skip = 1;
            pending[0] = 0;
            break;
        case T_OBRACE:
            if (skip) { skip++; break; }       /* the template's own brace */
            if (depth + 1 >= ARRAYSIZE(stack)) return FALSE;
            {
                XObj *o = calloc(1, sizeof *o);
                lstrcpynA(o->tmpl, pending, sizeof o->tmpl);
                push_child(stack[depth], o);
                stack[++depth] = o;
            }
            pending[0] = 0;
            break;
        case T_CBRACE:
            if (skip) { if (--skip == 1) skip = 0; break; }   /* back to 1: the template ended */
            if (depth > 0) depth--;
            pending[0] = 0;
            break;
        default:                /* separators and template member types: no data */
            break;
        }
    }
#undef NEED
    return TRUE;
}

static XObj *x_find(XObj *o, const char *tmpl)
{
    for (int i = 0; i < o->nchild; i++)
        if (!lstrcmpiA(o->child[i]->tmpl, tmpl)) return o->child[i];
    return NULL;
}

HRESULT xfile_load(MeshBuilder *b, const char *path, D3DRMLOADTEXTURECALLBACK cb, void *ctx)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        log_line("d3drm: Load %s: not found", path);
        return D3DRMERR_FILENOTFOUND;
    }
    DWORD size = GetFileSize(h, NULL), got = 0;
    BYTE *d = malloc(size ? size : 1);
    ReadFile(h, d, size, &got, NULL);
    CloseHandle(h);
    XObj root = { 0 };
    BOOL ok = x_parse(d, got, &root);
    free(d);
    XObj *mesh = ok ? x_find(&root, "Mesh") : NULL;
    if (!mesh || mesh->nints < 2) {
        log_line("d3drm: Load %s: not a binary .x file with a mesh we read", path);
        for (int i = 0; i < root.nchild; i++) x_free(root.child[i]);
        free(root.child);
        return D3DRMERR_BADFILE;
    }

    /* vertices and faces */
    int npos = min((int)mesh->ints[0], mesh->nfloats / 3);
    int nfaces = mesh->ints[1];
    int ncorners = mesh->nints - 2 - nfaces;
    if (nfaces < 0 || ncorners < 0) ncorners = 0;
    b->pos = malloc(max(npos, 1) * sizeof *b->pos);
    memcpy(b->pos, mesh->floats, npos * sizeof *b->pos);
    b->npos = npos;
    b->uv = calloc(max(npos, 1), sizeof *b->uv);
    b->face_start = malloc(max(nfaces, 1) * sizeof(int));
    b->face_n = malloc(max(nfaces, 1) * sizeof(int));
    b->face_mat = calloc(max(nfaces, 1), sizeof(int));
    b->corner_pos = malloc(max(ncorners, 1) * sizeof(int));
    b->corner_nrm = malloc(max(ncorners, 1) * sizeof(int));
    int at = 2, k = 0, f;
    for (f = 0; f < nfaces && at < mesh->nints; f++) {
        int c = mesh->ints[at++];
        b->face_start[f] = k;
        b->face_n[f] = 0;
        for (int i = 0; i < c && at < mesh->nints && k < ncorners; i++) {
            int v = mesh->ints[at++];
            b->corner_pos[k] = v < npos ? v : 0;
            b->corner_nrm[k] = -1;
            k++;
            b->face_n[f]++;
        }
    }
    b->nfaces = f;
    b->ncorners = k;

    /* normals: one index per corner, face by face */
    XObj *nrm = x_find(mesh, "MeshNormals");
    if (nrm && nrm->nints >= 2) {
        int nn = min((int)nrm->ints[0], nrm->nfloats / 3);
        b->nrm = malloc(max(nn, 1) * sizeof *b->nrm);
        memcpy(b->nrm, nrm->floats, nn * sizeof *b->nrm);
        b->nnrm = nn;
        int nf = min((int)nrm->ints[1], b->nfaces);
        at = 2;
        for (f = 0; f < nf && at < nrm->nints; f++) {
            int c = nrm->ints[at++];
            for (int i = 0; i < c && at < nrm->nints; i++) {
                int ni = nrm->ints[at++];
                if (i < b->face_n[f]) b->corner_nrm[b->face_start[f] + i] = ni < nn ? ni : -1;
            }
        }
    }

    /* texture coordinates, one per vertex */
    XObj *tc = x_find(mesh, "MeshTextureCoords");
    if (tc && tc->nints >= 1) {
        int n = min(min((int)tc->ints[0], tc->nfloats / 2), npos);
        memcpy(b->uv, tc->floats, n * sizeof *b->uv);
    }

    /* materials */
    XObj *ml = x_find(mesh, "MeshMaterialList");
    int nmat = 0;
    if (ml) for (int i = 0; i < ml->nchild; i++) nmat += !lstrcmpiA(ml->child[i]->tmpl, "Material");
    b->mats = calloc(max(nmat, 1), sizeof *b->mats);
    b->nmats = max(nmat, 1);
    b->mats[0].r = b->mats[0].g = b->mats[0].b = b->mats[0].a = 1;
    for (int i = 0, m = 0; ml && i < ml->nchild; i++) {
        XObj *mo = ml->child[i];
        if (lstrcmpiA(mo->tmpl, "Material")) continue;
        Material *mt = &b->mats[m++];
        const float *v = mo->floats;
        if (mo->nfloats >= 11) {
            mt->r = v[0]; mt->g = v[1]; mt->b = v[2]; mt->a = v[3]; mt->power = v[4];
            mt->sr = v[5]; mt->sg = v[6]; mt->sb = v[7]; mt->er = v[8]; mt->eg = v[9]; mt->eb = v[10];
        } else mt->r = mt->g = mt->b = mt->a = 1;
        XObj *tf = x_find(mo, "TextureFilename");
        if (tf && tf->str[0] && cb) {
            char name[MAX_PATH];
            lstrcpynA(name, tf->str, sizeof name);
            void *tex = NULL;
            HRESULT hr = cb(name, ctx, &tex);
            Texture *t = (Texture *)obj_from(tex);
            if (SUCCEEDED(hr) && t && t->o.kind == RM_TEXTURE) {
                mt->tex = t;
                texture_use(t);
            } else log_line("d3drm: %s: texture %s not loaded (0x%08lx, %p)", path, tf->str, hr, tex);
        }
    }
    if (ml && ml->nints >= 2) {
        int nidx = min((int)ml->ints[1], ml->nints - 2);
        for (f = 0; f < b->nfaces; f++) {
            int m = nidx > 0 ? ml->ints[2 + min(f, nidx - 1)] : 0;
            b->face_mat[f] = m < b->nmats ? m : 0;
        }
    }
    log_debug("d3drm: Load %s: %d vertices, %d normals, %d faces, %d materials", path, b->npos, b->nnrm, b->nfaces, nmat);
    for (int i = 0; i < root.nchild; i++) x_free(root.child[i]);
    free(root.child);
    return S_OK;
}

/* ==== mesh builders ==== */

#define MB(p) ((MeshBuilder *)(p))

static void builder_clear(MeshBuilder *b)
{
    for (int i = 0; i < b->nmats; i++) texture_unuse(b->mats[i].tex);
    free(b->pos); free(b->uv); free(b->nrm); free(b->face_start); free(b->face_n); free(b->face_mat);
    free(b->corner_pos); free(b->corner_nrm); free(b->mats);
    b->pos = NULL; b->uv = NULL; b->nrm = NULL; b->face_start = b->face_n = b->face_mat = NULL;
    b->corner_pos = b->corner_nrm = NULL; b->mats = NULL;
    b->npos = b->nnrm = b->nfaces = b->ncorners = b->nmats = 0;
    if (b->mesh) { obj_release(&b->mesh->o); b->mesh = NULL; }
}

void meshbuilder_destroy(MeshBuilder *b)
{
    builder_clear(b);
    free(b);
}

static D3DVECTOR face_normal(const MeshBuilder *b, int f)
{
    const int *c = b->corner_pos + b->face_start[f];
    D3DVECTOR n = { 0, 0, 0 };
    for (int i = 2; i < b->face_n[f]; i++) {   /* clockwise faces in a left-handed space */
        D3DVECTOR e1 = vec_sub(b->pos[c[i - 1]], b->pos[c[0]]), e2 = vec_sub(b->pos[c[i]], b->pos[c[0]]);
        D3DVECTOR x = vec_cross(e1, e2);
        n.x += x.x; n.y += x.y; n.z += x.z;
    }
    return vec_normalize(n);
}

static D3DCOLOR mat_color(const Material *m)
{
#define C8(v) ((int)(min(max((v), 0.0f), 1.0f) * 255 + 0.5f))
    return RGBA_MAKE(C8(m->r), C8(m->g), C8(m->b), C8(m->a));
#undef C8
}

Mesh *meshbuilder_mesh(MeshBuilder *b)
{
    Mesh *m = calloc(1, sizeof *m);
    obj_init(&m->o, RM_MESH, mesh_vtbl);
    m->groups = calloc(max(b->nmats, 1), sizeof *m->groups);
    int cap = 1;
    while (cap < b->ncorners * 2 + 16) cap <<= 1;
    int *hkey_p = malloc(cap * sizeof(int)), *hkey_n = malloc(cap * sizeof(int)), *hval = malloc(cap * sizeof(int));
    for (int mi = 0; mi < b->nmats; mi++) {
        int nf = 0, nc = 0, uniform = -1;
        for (int f = 0; f < b->nfaces; f++)
            if (b->face_mat[f] == mi && b->face_n[f] >= 3) {
                nf++; nc += b->face_n[f];
                uniform = uniform == -1 ? b->face_n[f] : uniform == b->face_n[f] ? uniform : 0;
            }
        if (!nf) continue;
        Group *g = &m->groups[m->ngroups++];
        g->v = malloc(nc * sizeof *g->v);
        g->vperface = uniform;
        g->nfaces = nf;
        g->fdata_size = uniform ? nc : nc + nf;
        g->fdata = malloc(g->fdata_size * sizeof(unsigned));
        g->tri = malloc((nc - 2 * nf) * 3 * sizeof(WORD));
        g->mat = b->mats[mi];
        texture_use(g->mat.tex);
        g->color = mat_color(&g->mat);
        g->quality = b->quality;
        g->perspective = b->perspective;
        for (int i = 0; i < cap; i++) hkey_p[i] = -1;
        int fd = 0;
        for (int f = 0; f < b->nfaces; f++) {
            if (b->face_mat[f] != mi || b->face_n[f] < 3) continue;
            D3DVECTOR fn = { 0, 0, 0 };
            BOOL have_fn = FALSE;
            if (!uniform) g->fdata[fd++] = b->face_n[f];
            int first = fd;
            for (int i = 0; i < b->face_n[f]; i++) {
                int c = b->face_start[f] + i, p = b->corner_pos[c], n = b->corner_nrm[c];
                /* a corner without a normal gets the face's: (-2 - face) keeps those apart */
                int key_n = n >= 0 ? n : -2 - f;
                unsigned hsh = ((unsigned)p * 2654435761u ^ (unsigned)key_n * 40503u) & (cap - 1);
                while (hkey_p[hsh] != -1 && (hkey_p[hsh] != p || hkey_n[hsh] != key_n)) hsh = (hsh + 1) & (cap - 1);
                if (hkey_p[hsh] == -1) {
                    hkey_p[hsh] = p; hkey_n[hsh] = key_n; hval[hsh] = g->nv;
                    D3DRMVERTEX *v = &g->v[g->nv++];
                    v->position = b->pos[p];
                    if (n >= 0) v->normal = b->nrm[n];
                    else {
                        if (!have_fn) { fn = face_normal(b, f); have_fn = TRUE; }
                        v->normal = fn;
                    }
                    v->tu = b->uv[p][0]; v->tv = b->uv[p][1];
                    v->color = g->color;
                }
                g->fdata[fd++] = hval[hsh];
            }
            for (int i = 2; i < b->face_n[f]; i++) {
                g->tri[g->ntri * 3] = (WORD)g->fdata[first];
                g->tri[g->ntri * 3 + 1] = (WORD)g->fdata[first + i - 1];
                g->tri[g->ntri * 3 + 2] = (WORD)g->fdata[first + i];
                g->ntri++;
            }
        }
    }
    free(hkey_p); free(hkey_n); free(hval);
    return m;
}

static Mesh *builder_visual_mesh(MeshBuilder *b)
{
    if (!b->mesh) b->mesh = meshbuilder_mesh(b);
    return b->mesh;
}

static HRESULT WINAPI mb_Load(void *s, void *filename, void *name, DWORD flags, D3DRMLOADTEXTURECALLBACK cb, void *ctx)
{
    if (flags & 0xf) {                  /* only D3DRMLOAD_FROMFILE (0) */
        log_once("d3drm: MeshBuilder::Load from source type 0x%lx is not supported", flags);
        return E_NOTIMPL;
    }
    builder_clear(MB(s));
    return xfile_load(MB(s), filename, cb, ctx);
}

static HRESULT WINAPI mb_SetQuality(void *s, D3DRMRENDERQUALITY q) { MB(s)->quality = q; return S_OK; }
static HRESULT WINAPI mb_SetPerspective(void *s, BOOL b) { MB(s)->perspective = b; return S_OK; }
static D3DRMRENDERQUALITY WINAPI mb_GetQuality(void *s) { return MB(s)->quality; }
static BOOL WINAPI mb_GetPerspective(void *s) { return MB(s)->perspective; }
static int WINAPI mb_GetFaceCount(void *s) { return MB(s)->nfaces; }
static int WINAPI mb_GetVertexCount(void *s) { return MB(s)->npos; }

static HRESULT WINAPI mb_CreateMesh(void *s, void **out)
{
    *out = meshbuilder_mesh(MB(s));
    return S_OK;
}

static HRESULT WINAPI mb_GetBox(void *s, D3DRMBOX *box)
{
    MeshBuilder *b = s;
    if (!b->npos) { memset(box, 0, sizeof *box); return S_OK; }
    box->min = box->max = b->pos[0];
    for (int i = 1; i < b->npos; i++) {
        D3DVECTOR p = b->pos[i];
        box->min.x = min(box->min.x, p.x); box->min.y = min(box->min.y, p.y); box->min.z = min(box->min.z, p.z);
        box->max.x = max(box->max.x, p.x); box->max.y = max(box->max.y, p.y); box->max.z = max(box->max.z, p.z);
    }
    return S_OK;
}

static HRESULT WINAPI mb_Scale(void *s, D3DVALUE x, D3DVALUE y, D3DVALUE z)
{
    MeshBuilder *b = s;
    for (int i = 0; i < b->npos; i++) { b->pos[i].x *= x; b->pos[i].y *= y; b->pos[i].z *= z; }
    if (b->mesh) { obj_release(&b->mesh->o); b->mesh = NULL; }
    return S_OK;
}

static HRESULT WINAPI mb_Translate(void *s, D3DVALUE x, D3DVALUE y, D3DVALUE z)
{
    MeshBuilder *b = s;
    for (int i = 0; i < b->npos; i++) { b->pos[i].x += x; b->pos[i].y += y; b->pos[i].z += z; }
    if (b->mesh) { obj_release(&b->mesh->o); b->mesh = NULL; }
    return S_OK;
}

static HRESULT WINAPI mb_SetColorRGB(void *s, D3DVALUE r, D3DVALUE g, D3DVALUE bl)
{
    MeshBuilder *b = s;
    for (int i = 0; i < b->nmats; i++) { b->mats[i].r = r; b->mats[i].g = g; b->mats[i].b = bl; b->mats[i].a = 1; }
    if (b->mesh) { obj_release(&b->mesh->o); b->mesh = NULL; }
    return S_OK;
}

static HRESULT WINAPI mb_SetColor(void *s, D3DCOLOR c)
{
    return mb_SetColorRGB(s, ((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f);
}

STUB3(mb_Save)
static HRESULT WINAPI mb_SetColorSource(void *s, DWORD src) { return S_OK; }
STUB0(mb_GenerateNormals)
static DWORD WINAPI mb_GetColorSource(void *s) { return 0; }
STUB1(mb_AddMesh)
STUB1(mb_AddMeshBuilder)
STUB1(mb_AddFrame)
STUB1(mb_AddFace)
STUB6(mb_AddFaces)
static HRESULT WINAPI mb_ReserveSpace(void *s, DWORD v, DWORD n, DWORD f) { return S_OK; }
STUB1(mb_SetTexture)
STUB1(mb_SetMaterial)
static HRESULT WINAPI mb_SetTextureTopology(void *s, BOOL u, BOOL v) { return S_OK; }
STUB4(mb_SetVertex)
STUB4(mb_SetNormal)
STUB3(mb_SetTextureCoordinates)
STUB2(mb_SetVertexColor)
STUB4(mb_SetVertexColorRGB)
STUB1(mb_GetFaces)
STUB6(mb_GetVertices)
STUB3(mb_GetTextureCoordinates)
static int WINAPI mb_AddVertex(void *s, D3DVALUE x, D3DVALUE y, D3DVALUE z) { rm_unimplemented("MeshBuilder::AddVertex"); return 0; }
static int WINAPI mb_AddNormal(void *s, D3DVALUE x, D3DVALUE y, D3DVALUE z) { rm_unimplemented("MeshBuilder::AddNormal"); return 0; }
STUB1(mb_CreateFace)
static D3DCOLOR WINAPI mb_GetVertexColor(void *s, DWORD i) { return 0xffffffff; }
STUB2(mb_GenerateNormals2)
STUB2(mb_GetFace)

const void *const meshbuilder_vtbl[] = {
    OBJECT_METHODS,
    mb_Load, mb_Save, mb_Scale, mb_Translate, mb_SetColorSource, mb_GetBox, mb_GenerateNormals, mb_GetColorSource,
    mb_AddMesh, mb_AddMeshBuilder, mb_AddFrame, mb_AddFace, mb_AddFaces, mb_ReserveSpace, mb_SetColorRGB,
    mb_SetColor, mb_SetTexture, mb_SetMaterial, mb_SetTextureTopology, mb_SetQuality, mb_SetPerspective,
    mb_SetVertex, mb_SetNormal, mb_SetTextureCoordinates, mb_SetVertexColor, mb_SetVertexColorRGB, mb_GetFaces,
    mb_GetVertices, mb_GetTextureCoordinates, mb_AddVertex, mb_AddNormal, mb_CreateFace, mb_GetQuality,
    mb_GetPerspective, mb_GetFaceCount, mb_GetVertexCount, mb_GetVertexColor, mb_CreateMesh,
    mb_GenerateNormals2, mb_GetFace,
};

/* ==== meshes ==== */

#define ME(p) ((Mesh *)(p))

void mesh_destroy(Mesh *m)
{
    for (int i = 0; i < m->ngroups; i++) {
        Group *g = &m->groups[i];
        texture_unuse(g->mat.tex);
        free(g->v); free(g->fdata); free(g->tri);
    }
    free(m->groups);
    free(m);
}

Mesh *mesh_of_visual(Obj *v)
{
    if (v->kind == RM_MESH) return (Mesh *)v;
    if (v->kind == RM_MESHBUILDER) return builder_visual_mesh((MeshBuilder *)v);
    return NULL;
}

static Group *group(Mesh *m, D3DRMGROUPINDEX id) { return id >= 0 && id < m->ngroups ? &m->groups[id] : NULL; }

static HRESULT WINAPI me_Scale(void *s, D3DVALUE x, D3DVALUE y, D3DVALUE z)
{
    for (int i = 0; i < ME(s)->ngroups; i++) {
        Group *g = &ME(s)->groups[i];
        for (unsigned j = 0; j < g->nv; j++) { g->v[j].position.x *= x; g->v[j].position.y *= y; g->v[j].position.z *= z; }
    }
    return S_OK;
}

static HRESULT WINAPI me_Translate(void *s, D3DVALUE x, D3DVALUE y, D3DVALUE z)
{
    for (int i = 0; i < ME(s)->ngroups; i++) {
        Group *g = &ME(s)->groups[i];
        for (unsigned j = 0; j < g->nv; j++) { g->v[j].position.x += x; g->v[j].position.y += y; g->v[j].position.z += z; }
    }
    return S_OK;
}

static HRESULT WINAPI me_GetBox(void *s, D3DRMBOX *box)
{
    BOOL first = TRUE;
    memset(box, 0, sizeof *box);
    for (int i = 0; i < ME(s)->ngroups; i++) {
        Group *g = &ME(s)->groups[i];
        for (unsigned j = 0; j < g->nv; j++) {
            D3DVECTOR p = g->v[j].position;
            if (first) { box->min = box->max = p; first = FALSE; continue; }
            box->min.x = min(box->min.x, p.x); box->min.y = min(box->min.y, p.y); box->min.z = min(box->min.z, p.z);
            box->max.x = max(box->max.x, p.x); box->max.y = max(box->max.y, p.y); box->max.z = max(box->max.z, p.z);
        }
    }
    return S_OK;
}

static HRESULT WINAPI me_SetVertices(void *s, D3DRMGROUPINDEX id, unsigned index, unsigned count, D3DRMVERTEX *values)
{
    Group *g = group(ME(s), id);
    if (!g || index + count > g->nv) return D3DRMERR_BADVALUE;
    memcpy(g->v + index, values, count * sizeof *values);
    return S_OK;
}

static HRESULT WINAPI me_GetVertices(void *s, D3DRMGROUPINDEX id, DWORD index, DWORD count, D3DRMVERTEX *out)
{
    Group *g = group(ME(s), id);
    if (!g || index + count > g->nv) return D3DRMERR_BADVALUE;
    memcpy(out, g->v + index, count * sizeof *out);
    return S_OK;
}

static HRESULT WINAPI me_SetGroupColor(void *s, D3DRMGROUPINDEX id, D3DCOLOR c)
{
    Group *g = group(ME(s), id);
    if (!g) return D3DRMERR_BADVALUE;
    g->color = c;
    return S_OK;
}

static HRESULT WINAPI me_SetGroupColorRGB(void *s, D3DRMGROUPINDEX id, D3DVALUE r, D3DVALUE gr, D3DVALUE b)
{
    Group *g = group(ME(s), id);
    if (!g) return D3DRMERR_BADVALUE;
    g->color = RGBA_MAKE((int)(r * 255), (int)(gr * 255), (int)(b * 255), 255);
    return S_OK;
}

static HRESULT WINAPI me_SetGroupQuality(void *s, D3DRMGROUPINDEX id, D3DRMRENDERQUALITY q)
{
    Group *g = group(ME(s), id);
    if (!g) return D3DRMERR_BADVALUE;
    g->quality = q;
    return S_OK;
}

static unsigned WINAPI me_GetGroupCount(void *s) { return ME(s)->ngroups; }

static HRESULT WINAPI me_GetGroup(void *s, D3DRMGROUPINDEX id, unsigned *vcount, unsigned *fcount, unsigned *vperface,
                                  DWORD *fdata_size, unsigned *fdata)
{
    Group *g = group(ME(s), id);
    if (!g) return D3DRMERR_BADVALUE;
    if (vcount) *vcount = g->nv;
    if (fcount) *fcount = g->nfaces;
    if (vperface) *vperface = g->vperface;
    if (fdata_size) {
        if (fdata && *fdata_size >= g->fdata_size) memcpy(fdata, g->fdata, g->fdata_size * sizeof *fdata);
        *fdata_size = g->fdata_size;
    }
    return S_OK;
}

static D3DCOLOR WINAPI me_GetGroupColor(void *s, D3DRMGROUPINDEX id)
{
    Group *g = group(ME(s), id);
    return g ? g->color : 0;
}

static D3DRMRENDERQUALITY WINAPI me_GetGroupQuality(void *s, D3DRMGROUPINDEX id)
{
    Group *g = group(ME(s), id);
    return g ? g->quality : 0;
}

STUB5(me_AddGroup)
STUB2(me_SetGroupMapping)
STUB2(me_SetGroupMaterial)
STUB2(me_SetGroupTexture)
static DWORD WINAPI me_GetGroupMapping(void *s, D3DRMGROUPINDEX id) { return 0; }
STUB2(me_GetGroupMaterial)
STUB2(me_GetGroupTexture)

const void *const mesh_vtbl[] = {
    OBJECT_METHODS,
    me_Scale, me_Translate, me_GetBox, me_AddGroup, me_SetVertices, me_SetGroupColor, me_SetGroupColorRGB,
    me_SetGroupMapping, me_SetGroupQuality, me_SetGroupMaterial, me_SetGroupTexture, me_GetGroupCount, me_GetGroup,
    me_GetVertices, me_GetGroupColor, me_GetGroupMapping, me_GetGroupQuality, me_GetGroupMaterial, me_GetGroupTexture,
};
