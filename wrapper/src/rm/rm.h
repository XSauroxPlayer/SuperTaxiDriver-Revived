/* Our own Direct3D Retained Mode (d3drm.dll): the part of IDirect3DRM / IDirect3DRM2 that Super Taxi Driver uses.
   It draws through the game's IDirect3DDevice2 (our ddraw.dll): we light and fog the vertices, the device
   transforms, clips and rasterizes them. Shared types. */
#pragma once
#define CINTERFACE
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>
#include "../log.h"

/* ---- Retained Mode types (d3drmdef.h) ---- */

typedef D3DVALUE D3DRMMATRIX4D[4][4];
typedef struct { D3DVECTOR min, max; } D3DRMBOX;
typedef struct { D3DVECTOR position, normal; D3DVALUE tu, tv; D3DCOLOR color; } D3DRMVERTEX;
typedef struct { D3DVALUE x, y, z, w; } D3DRMVECTOR4D;
typedef LONG D3DRMGROUPINDEX;
typedef DWORD D3DRMRENDERQUALITY;
typedef HRESULT (__cdecl *D3DRMLOADTEXTURECALLBACK)(char *name, void *arg, void **texture);   /* CDECL, as in d3drm.h */

#define D3DRMSHADE_MASK 0x07
#define D3DRMSHADE_FLAT 0
#define D3DRMLIGHT_MASK 0x38
#define D3DRMLIGHT_ON 0x08
#define D3DRMFILL_MASK 0x1c0
#define D3DRMFILL_WIREFRAME 0x40
#define D3DRMFILL_POINTS 0x00

enum { RMLIGHT_AMBIENT, RMLIGHT_POINT, RMLIGHT_SPOT, RMLIGHT_DIRECTIONAL, RMLIGHT_PARALLELPOINT };
enum { RMFOG_LINEAR, RMFOG_EXPONENTIAL, RMFOG_EXPONENTIALSQUARED };
enum { RMZBUFFER_FROMPARENT, RMZBUFFER_ENABLE, RMZBUFFER_DISABLE };

#define D3DRMERR_BADOBJECT MAKE_HRESULT(1, 0x876, 781)
#define D3DRMERR_BADVALUE MAKE_HRESULT(1, 0x876, 782)
#define D3DRMERR_NOTFOUND MAKE_HRESULT(1, 0x876, 785)
#define D3DRMERR_FILENOTFOUND MAKE_HRESULT(1, 0x876, 787)
#define D3DRMERR_BADFILE MAKE_HRESULT(1, 0x876, 788)

/* ---- our objects ---- */

typedef struct { const void *const *vtbl; } Iface;
#define CONTAINER(ptr, type, field) ((type *)((BYTE *)(ptr) - offsetof(type, field)))

enum Kind { RM_RM, RM_FRAME, RM_MESH, RM_MESHBUILDER, RM_LIGHT, RM_TEXTURE, RM_DEVICE, RM_VIEWPORT };

/* Every object starts with this: one vtable pointer (all the interface versions of an object share it, since each
   later version only adds methods at the end), the reference count and the kind. */
typedef struct {
    Iface iface;
    LONG ref;
    int kind;
    DWORD appdata;
} Obj;

typedef struct Texture {
    Obj o;
    IDirectDrawSurface *surf;  /* the game's texture surface (CreateTextureFromSurface) */
    IDirect3DTexture2 *tex2;
    DWORD handle;               /* for the device it was last used with */
    void *handle_dev;
    BOOL keyed;                 /* the surface has a source color key: those texels are transparent */
    LONG uses;                  /* meshes using it: the game hands the same texture out without AddRef */
} Texture;

typedef struct {
    D3DVALUE r, g, b, a;        /* face color */
    D3DVALUE power;
    D3DVALUE sr, sg, sb;        /* specular */
    D3DVALUE er, eg, eb;        /* emissive */
    Texture *tex;
} Material;

typedef struct {
    D3DRMVERTEX *v;
    unsigned nv;
    unsigned nfaces, vperface;  /* vperface 0: faces of different sizes */
    unsigned *fdata;            /* GetGroup's face data: for each face, (count,) then the vertex indexes */
    DWORD fdata_size;           /* in unsigned */
    WORD *tri;                  /* the faces as triangles (fan) */
    unsigned ntri;
    D3DCOLOR color;
    Material mat;
    D3DRMRENDERQUALITY quality;
    BOOL perspective;
} Group;

typedef struct {
    Obj o;
    Group *groups;
    int ngroups;
} Mesh;

typedef struct {
    Obj o;
    D3DVECTOR *pos;             /* vertices */
    D3DVALUE (*uv)[2];          /* texture coordinates, one per vertex */
    int npos;
    D3DVECTOR *nrm;
    int nnrm;
    /* faces: for face f, face_n[f] corners starting at face_start[f] in corner_pos / corner_nrm */
    int nfaces, ncorners;
    int *face_start, *face_n, *face_mat;
    int *corner_pos, *corner_nrm;
    Material *mats;
    int nmats;
    D3DRMRENDERQUALITY quality;
    BOOL perspective;
    Mesh *mesh;                 /* the mesh drawn when the builder itself is a visual */
} MeshBuilder;

typedef struct {
    Obj o;
    int type;
    D3DVALUE r, g, b;
    D3DVALUE range, umbra, penumbra, att0, att1, att2;
} Light;

typedef struct Frame Frame;
struct Frame {
    Obj o;
    Frame *parent;
    Frame **child;
    int nchild, cchild;
    Obj **visual;
    int nvisual, cvisual;
    Light **light;
    int nlight, clight;
    D3DRMMATRIX4D m;            /* to the parent: rows are the x, y, z axes and the position (row vectors) */
    int zbuffer, sort;
    /* scene (root frame) properties */
    D3DCOLOR background;
    BOOL fog;
    D3DCOLOR fog_color;
    int fog_mode;
    D3DVALUE fog_start, fog_end, fog_density;
};

typedef struct {
    Obj o;
    IDirect3D2 *d3d;
    IDirect3DDevice2 *dev;
    IDirectDrawSurface *target;
    int width, height;
    D3DRMRENDERQUALITY quality;
    int texture_quality;        /* 0 nearest, 1 linear */
    DWORD render_mode;          /* 1 = blended transparency */
    BOOL dither;
} Device;

typedef struct {
    Obj o;
    Device *dev;
    Frame *camera;
    int x, y, w, h;
    D3DVALUE front, back, field;
    BOOL uniform;
    int projection;
    IDirect3DViewport2 *vp;
    IDirect3DMaterial2 *bg;
    D3DMATERIALHANDLE bg_handle;
} Viewport;

/* ---- shared functions ---- */

void obj_init(Obj *o, int kind, const void *const *vtbl);
ULONG obj_addref(Obj *o);
ULONG obj_release(Obj *o);        /* frees the object at 0 */
HRESULT obj_query(Obj *o, REFIID iid, void **out);
Obj *obj_from(void *iface);       /* NULL unless one of ours */
const char *rm_kind_name(int kind);

extern const void *const rm_vtbl[], *const frame_vtbl[], *const mesh_vtbl[], *const meshbuilder_vtbl[],
    *const light_vtbl[], *const texture_vtbl[], *const device_vtbl[], *const viewport_vtbl[];

Frame *frame_create(Frame *parent);
void frame_destroy(Frame *f);
void frame_world(const Frame *f, D3DRMMATRIX4D out);   /* frame -> world */
Frame *frame_root(Frame *f);
void meshbuilder_destroy(MeshBuilder *b);
void mesh_destroy(Mesh *m);
Mesh *meshbuilder_mesh(MeshBuilder *b);                 /* a mesh of the builder's faces (CreateMesh) */
Mesh *mesh_of_visual(Obj *v);                            /* what a frame visual draws, NULL: nothing */
Texture *texture_create(IDirectDrawSurface *surf);
void texture_use(Texture *t);
void texture_unuse(Texture *t);
void texture_destroy(Texture *t);
void light_destroy(Light *l);
void device_destroy(Device *d);
void viewport_destroy(Viewport *v);
HRESULT viewport_clear(Viewport *v);
HRESULT viewport_render(Viewport *v, Frame *scene);

HRESULT xfile_load(MeshBuilder *b, const char *path, D3DRMLOADTEXTURECALLBACK cb, void *ctx);

/* math (row vectors, as Direct3D) */
void mat_identity(D3DRMMATRIX4D m);
void mat_mul(D3DRMMATRIX4D out, const D3DRMMATRIX4D a, const D3DRMMATRIX4D b);   /* a then b */
void mat_invert_rigid(D3DRMMATRIX4D out, const D3DRMMATRIX4D m);                  /* rotation + translation */
void mat_invert(D3DRMMATRIX4D out, const D3DRMMATRIX4D m);
D3DVECTOR vec_xform(const D3DRMMATRIX4D m, D3DVECTOR v);       /* point */
D3DVECTOR vec_xform_dir(const D3DRMMATRIX4D m, D3DVECTOR v);   /* direction */
D3DVECTOR vec_cross(D3DVECTOR a, D3DVECTOR b);
D3DVALUE vec_dot(D3DVECTOR a, D3DVECTOR b);
D3DVECTOR vec_normalize(D3DVECTOR v);
D3DVECTOR vec_sub(D3DVECTOR a, D3DVECTOR b);

/* settings ([d3drm] of the ini) */
extern int g_rm_shading;          /* 0 as the game asks (flat), 1 smooth (Gouraud) */
extern float g_rm_distance;        /* [display] draw_distance: the back clip plane and the fog go that much further */
extern int g_rm_field_vertical;   /* the viewport field is the vertical half-extent instead of the horizontal one */

/* method stubs we do not implement: log once, fail. N = arguments after this. */
void rm_unimplemented(const char *name);
#define STUB0(fn) static HRESULT WINAPI fn(void *s) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB1(fn) static HRESULT WINAPI fn(void *s, void *a) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB2(fn) static HRESULT WINAPI fn(void *s, void *a, void *b) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB3(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB4(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB5(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d, void *e) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB6(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d, void *e, void *f) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB7(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d, void *e, void *f, void *g) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB9(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d, void *e, void *f, void *g, void *h, void *i) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB10(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d, void *e, void *f, void *g, void *h, void *i, void *j) { rm_unimplemented(#fn); return E_NOTIMPL; }
#define STUB16(fn) static HRESULT WINAPI fn(void *s, void *a, void *b, void *c, void *d, void *e, void *f, void *g, void *h, void *i, void *j, void *k, void *l, void *m, void *n, void *o, void *p) { rm_unimplemented(#fn); return E_NOTIMPL; }

/* IUnknown and IDirect3DRMObject methods (rm_main.c), the start of every vtable but IDirect3DRM's */
HRESULT WINAPI obj_QueryInterface(void *s, REFIID iid, void **out);
ULONG WINAPI obj_AddRef(void *s);
ULONG WINAPI obj_Release(void *s);
HRESULT WINAPI obj_Clone(void *s, void *outer, REFIID iid, void **out);
HRESULT WINAPI obj_AddDestroyCallback(void *s, void *cb, void *ctx);
HRESULT WINAPI obj_DeleteDestroyCallback(void *s, void *cb, void *ctx);
HRESULT WINAPI obj_SetAppData(void *s, DWORD data);
DWORD WINAPI obj_GetAppData(void *s);
HRESULT WINAPI obj_SetName(void *s, const char *name);
HRESULT WINAPI obj_GetName(void *s, DWORD *size, char *name);
HRESULT WINAPI obj_GetClassName(void *s, DWORD *size, char *name);
#define OBJECT_METHODS obj_QueryInterface, obj_AddRef, obj_Release, obj_Clone, obj_AddDestroyCallback, \
    obj_DeleteDestroyCallback, obj_SetAppData, obj_GetAppData, obj_SetName, obj_GetName, obj_GetClassName
void rm_config(const char *ini);
