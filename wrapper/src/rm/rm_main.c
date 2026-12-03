/* Retained Mode: the exports, the object basics and the small objects (IDirect3DRM, lights, textures, devices,
   viewports). Frames are in rm_frame.c, meshes in rm_mesh.c, drawing in rm_render.c. */
#include "rm.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* the interface IDs we answer QueryInterface with (d3drm.h) */
static const GUID IID_RM = { 0x2bc49361, 0x8327, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RM2 = { 0x4516ecc8, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
static const GUID IID_RMObject = { 0xeb16cb00, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RMVisual = { 0xeb16cb04, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RMFrame = { 0xeb16cb03, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RMFrame2 = { 0xc3dfbd60, 0x3988, 0x11d0, { 0x9e, 0xc2, 0x00, 0x00, 0xc0, 0x29, 0x1a, 0xc3 } };
static const GUID IID_RMMesh = { 0xa3a80d01, 0x6e12, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RMMeshBuilder = { 0xa3a80d02, 0x6e12, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RMMeshBuilder2 = { 0x4516ec77, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
static const GUID IID_RMLight = { 0xeb16cb08, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RMTexture = { 0xeb16cb09, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RMTexture2 = { 0x120f30c0, 0x1629, 0x11d0, { 0x94, 0x1c, 0x00, 0x80, 0xc8, 0x0c, 0xfa, 0x7b } };
static const GUID IID_RMDevice = { 0xe9e19280, 0x6e05, 0x11cf, { 0xac, 0x4a, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };
static const GUID IID_RMDevice2 = { 0x4516ec78, 0x8f20, 0x11d0, { 0x9b, 0x6d, 0x00, 0x00, 0xc0, 0x78, 0x1b, 0xc3 } };
static const GUID IID_RMViewport = { 0xeb16cb02, 0xd271, 0x11ce, { 0xac, 0x48, 0x00, 0x00, 0xc0, 0x38, 0x25, 0xa1 } };

int g_rm_shading, g_rm_field_vertical;
float g_rm_distance = 1;

void rm_unimplemented(const char *name)
{
    log_once("d3drm: %s is not implemented", name);
}

const char *rm_kind_name(int kind)
{
    static const char *const names[] = { "Direct3DRM", "Frame", "Mesh", "MeshBuilder", "Light", "Texture", "Device", "Viewport" };
    return kind >= 0 && kind < ARRAYSIZE(names) ? names[kind] : "?";
}

/* ---- objects ---- */

static const void *const *const all_vtbls[] = { rm_vtbl, frame_vtbl, mesh_vtbl, meshbuilder_vtbl, light_vtbl,
                                                texture_vtbl, device_vtbl, viewport_vtbl };

void obj_init(Obj *o, int kind, const void *const *vtbl)
{
    o->iface.vtbl = vtbl;
    o->ref = 1;
    o->kind = kind;
}

/* The Direct3DRM object: as in d3drm, IDirect3DRM and IDirect3DRM2 are two interfaces with their own reference
   counts (the game checks that its last Release of IDirect3DRM2 gives 0 while it still holds IDirect3DRM; else it
   shows "ERROR 1"). The object goes when both are 0. */
typedef struct {
    Obj o;                      /* IDirect3DRM, o.ref its count */
    Iface rm2;                  /* IDirect3DRM2 */
    LONG ref2;
} RM;

static const void *rm2_vtbl[36];
#define RM_OF_RM2(p) ((RM *)((BYTE *)(p) - offsetof(RM, rm2)))

Obj *obj_from(void *iface)
{
    if (!iface) return NULL;
    Obj *o = iface;
    if (o->iface.vtbl == rm2_vtbl) return &RM_OF_RM2(iface)->o;
    for (int i = 0; i < ARRAYSIZE(all_vtbls); i++)
        if (o->iface.vtbl == all_vtbls[i]) return o;
    return NULL;
}

ULONG obj_addref(Obj *o) { return InterlockedIncrement(&o->ref); }

ULONG obj_release(Obj *o)
{
    LONG r = InterlockedDecrement(&o->ref);
    if (r > 0) return r;
    if (r < 0) {                /* released once too often: keep it, it may still be in use */
        log_debug("d3drm: %s %p released below 0", rm_kind_name(o->kind), o);
        o->ref = 0;
        return 0;
    }
    switch (o->kind) {
    case RM_RM: if (!((RM *)o)->ref2) free(o); break;
    case RM_FRAME: frame_destroy((Frame *)o); break;
    case RM_MESH: mesh_destroy((Mesh *)o); break;
    case RM_MESHBUILDER: meshbuilder_destroy((MeshBuilder *)o); break;
    case RM_LIGHT: light_destroy((Light *)o); break;
    case RM_TEXTURE: texture_destroy((Texture *)o); break;
    case RM_DEVICE: device_destroy((Device *)o); break;
    case RM_VIEWPORT: viewport_destroy((Viewport *)o); break;
    }
    return 0;
}

HRESULT obj_query(Obj *o, REFIID iid, void **out)
{
    static const struct { const GUID *iid; int kind; } table[] = {
        { &IID_RM, RM_RM }, { &IID_RM2, RM_RM },
        { &IID_RMFrame, RM_FRAME }, { &IID_RMFrame2, RM_FRAME }, { &IID_RMVisual, RM_FRAME },
        { &IID_RMMesh, RM_MESH }, { &IID_RMVisual, RM_MESH },
        { &IID_RMMeshBuilder, RM_MESHBUILDER }, { &IID_RMMeshBuilder2, RM_MESHBUILDER }, { &IID_RMVisual, RM_MESHBUILDER },
        { &IID_RMLight, RM_LIGHT }, { &IID_RMTexture, RM_TEXTURE }, { &IID_RMTexture2, RM_TEXTURE },
        { &IID_RMVisual, RM_TEXTURE }, { &IID_RMDevice, RM_DEVICE }, { &IID_RMDevice2, RM_DEVICE },
        { &IID_RMViewport, RM_VIEWPORT },
    };
    BOOL ok = IsEqualGUID(iid, &IID_IUnknown) || (IsEqualGUID(iid, &IID_RMObject) && o->kind != RM_RM);
    for (int i = 0; !ok && i < ARRAYSIZE(table); i++)
        ok = table[i].kind == o->kind && IsEqualGUID(iid, table[i].iid);
    if (!ok) {
        log_line("d3drm: %s QueryInterface(%s): not supported", rm_kind_name(o->kind), fmt_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }
    if (o->kind == RM_RM && IsEqualGUID(iid, &IID_RM2)) {
        InterlockedIncrement(&((RM *)o)->ref2);
        *out = &((RM *)o)->rm2;
        return S_OK;
    }
    obj_addref(o);
    *out = o;
    return S_OK;
}

/* IUnknown and IDirect3DRMObject methods, shared by every vtable */
#define OBJ(p) ((Obj *)(p))
HRESULT WINAPI obj_QueryInterface(void *s, REFIID iid, void **out) { return obj_query(OBJ(s), iid, out); }
ULONG WINAPI obj_AddRef(void *s) { return obj_addref(OBJ(s)); }
#include <intrin.h>
ULONG WINAPI obj_Release(void *s)
{
    int kind = OBJ(s)->kind;
    ULONG r = obj_release(OBJ(s));
    if (r && g_log_level >= 2)          /* the game checks some Release results as errors ("ERROR 1") */
        log_line("d3drm: Release of a %s from %p = %lu", rm_kind_name(kind), _ReturnAddress(), r);
    return r;
}
HRESULT WINAPI obj_Clone(void *s, void *outer, REFIID iid, void **out) { rm_unimplemented("Clone"); return E_NOTIMPL; }
HRESULT WINAPI obj_AddDestroyCallback(void *s, void *cb, void *ctx) { return S_OK; }
HRESULT WINAPI obj_DeleteDestroyCallback(void *s, void *cb, void *ctx) { return S_OK; }
HRESULT WINAPI obj_SetAppData(void *s, DWORD data) { OBJ(s)->appdata = data; return S_OK; }
DWORD WINAPI obj_GetAppData(void *s) { return OBJ(s)->appdata; }
HRESULT WINAPI obj_SetName(void *s, const char *name) { return S_OK; }
HRESULT WINAPI obj_GetName(void *s, DWORD *size, char *name)
{
    if (name && *size) name[0] = 0;
    *size = 1;
    return S_OK;
}
HRESULT WINAPI obj_GetClassName(void *s, DWORD *size, char *name)
{
    const char *n = rm_kind_name(OBJ(s)->kind);
    DWORD len = lstrlenA(n) + 1;
    if (name && *size >= len) lstrcpyA(name, n);
    *size = len;
    return S_OK;
}
#define OBJECT_METHODS obj_QueryInterface, obj_AddRef, obj_Release, obj_Clone, obj_AddDestroyCallback, \
    obj_DeleteDestroyCallback, obj_SetAppData, obj_GetAppData, obj_SetName, obj_GetName, obj_GetClassName

/* ==== IDirect3DRM / IDirect3DRM2 ==== */

static HRESULT WINAPI rm_CreateFrame(void *s, void *parent, void **out)
{
    Frame *p = (Frame *)obj_from(parent);
    if (parent && (!p || p->o.kind != RM_FRAME)) return D3DRMERR_BADOBJECT;
    *out = frame_create(p);
    return S_OK;
}

static HRESULT WINAPI rm_CreateMesh(void *s, void **out)
{
    Mesh *m = calloc(1, sizeof *m);
    obj_init(&m->o, RM_MESH, mesh_vtbl);
    *out = m;
    return S_OK;
}

static HRESULT WINAPI rm_CreateMeshBuilder(void *s, void **out)
{
    MeshBuilder *b = calloc(1, sizeof *b);
    obj_init(&b->o, RM_MESHBUILDER, meshbuilder_vtbl);
    b->quality = 0x80 | D3DRMLIGHT_ON | 1;  /* solid, lit, Gouraud */
    b->perspective = FALSE;
    *out = b;
    return S_OK;
}

static Light *light_new(int type, D3DVALUE r, D3DVALUE g, D3DVALUE b)
{
    Light *l = calloc(1, sizeof *l);
    obj_init(&l->o, RM_LIGHT, light_vtbl);
    l->type = type;
    l->r = r; l->g = g; l->b = b;
    l->range = 256; l->umbra = 0.4f; l->penumbra = 0.8f; l->att0 = 1;
    return l;
}

static HRESULT WINAPI rm_CreateLight(void *s, DWORD type, D3DCOLOR c, void **out)
{
    *out = light_new(type, ((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f);
    return S_OK;
}

static HRESULT WINAPI rm_CreateLightRGB(void *s, DWORD type, D3DVALUE r, D3DVALUE g, D3DVALUE b, void **out)
{
    log_debug("d3drm: CreateLightRGB(type %lu, %.2f %.2f %.2f)", type, r, g, b);
    *out = light_new(type, r, g, b);
    return S_OK;
}

static HRESULT WINAPI rm_CreateDeviceFromD3D(void *s, IDirect3D2 *d3d, IDirect3DDevice2 *dev, void **out)
{
    Device *d = calloc(1, sizeof *d);
    obj_init(&d->o, RM_DEVICE, device_vtbl);
    d->d3d = d3d; d->dev = dev;
    IDirect3D2_AddRef(d3d);
    IDirect3DDevice2_AddRef(dev);
    d->quality = 0x80 | D3DRMLIGHT_ON;
    d->render_mode = 0;
    if (SUCCEEDED(IDirect3DDevice2_GetRenderTarget(dev, &d->target))) {
        DDSURFACEDESC sd = { sizeof sd };
        if (SUCCEEDED(IDirectDrawSurface_GetSurfaceDesc(d->target, &sd))) { d->width = sd.dwWidth; d->height = sd.dwHeight; }
    }
    log_line("d3drm: device %dx%d on the game's Direct3D device %p", d->width, d->height, dev);
    *out = d;
    return S_OK;
}

static HRESULT WINAPI rm_CreateTextureFromSurface(void *s, IDirectDrawSurface *surf, void **out)
{
    *out = texture_create(surf);
    return *out ? S_OK : D3DRMERR_BADOBJECT;
}

static HRESULT WINAPI rm_CreateViewport(void *s, void *device, void *camera, DWORD x, DWORD y, DWORD w, DWORD h, void **out)
{
    Device *d = (Device *)obj_from(device);
    Frame *c = (Frame *)obj_from(camera);
    if (!d || d->o.kind != RM_DEVICE || !c || c->o.kind != RM_FRAME) return D3DRMERR_BADOBJECT;
    Viewport *v = calloc(1, sizeof *v);
    obj_init(&v->o, RM_VIEWPORT, viewport_vtbl);
    v->dev = d; obj_addref(&d->o);
    v->camera = c; obj_addref(&c->o);
    v->x = x; v->y = y; v->w = w; v->h = h;
    v->front = 1; v->back = 100; v->field = 0.5f; v->uniform = TRUE;
    HRESULT hr = IDirect3D2_CreateViewport(d->d3d, &v->vp, NULL);
    if (SUCCEEDED(hr)) hr = IDirect3DDevice2_AddViewport(d->dev, v->vp);
    if (SUCCEEDED(hr)) {
        D3DVIEWPORT2 vp = { sizeof vp };
        vp.dwX = x; vp.dwY = y; vp.dwWidth = w; vp.dwHeight = h;
        vp.dvClipX = -1; vp.dvClipY = 1; vp.dvClipWidth = 2; vp.dvClipHeight = 2;
        vp.dvMinZ = 0; vp.dvMaxZ = 1;
        hr = IDirect3DViewport2_SetViewport2(v->vp, &vp);
    }
    if (SUCCEEDED(hr) && SUCCEEDED(IDirect3D2_CreateMaterial(d->d3d, &v->bg, NULL)))
        IDirect3DMaterial2_GetHandle(v->bg, d->dev, &v->bg_handle);
    log_line("d3drm: viewport %lu,%lu %lux%lu: 0x%08lx", x, y, w, h, hr);
    *out = v;
    return S_OK;
}

static HRESULT WINAPI rm_SetDefaultTextureColors(void *s, DWORD n) { return S_OK; }
static HRESULT WINAPI rm_SetDefaultTextureShades(void *s, DWORD n) { return S_OK; }

STUB4(rm_CreateObject)
STUB1(rm_CreateFace)
STUB1(rm_CreateAnimation)
STUB1(rm_CreateAnimationSet)
STUB2(rm_CreateTexture)
STUB2(rm_CreateMaterial)
STUB3(rm_CreateDevice)
STUB4(rm_CreateDeviceFromSurface)
STUB5(rm_CreateDeviceFromClipper)
STUB9(rm_CreateShadow)
STUB16(rm_CreateWrap)
STUB3(rm_CreateUserVisual)
STUB2(rm_LoadTexture)
STUB4(rm_LoadTextureFromResource)
STUB1(rm_SetSearchPath)
STUB1(rm_AddSearchPath)
STUB2(rm_GetSearchPath)
STUB1(rm_GetDevices)
STUB2(rm_GetNamedObject)
STUB2(rm_EnumerateObjects)
STUB10(rm_Load)
STUB1(rm_Tick)
STUB1(rm_CreateProgressiveMesh)

const void *const rm_vtbl[] = {
    obj_QueryInterface, obj_AddRef, obj_Release,
    rm_CreateObject, rm_CreateFrame, rm_CreateMesh, rm_CreateMeshBuilder, rm_CreateFace, rm_CreateAnimation,
    rm_CreateAnimationSet, rm_CreateTexture, rm_CreateLight, rm_CreateLightRGB, rm_CreateMaterial, rm_CreateDevice,
    rm_CreateDeviceFromSurface, rm_CreateDeviceFromD3D, rm_CreateDeviceFromClipper, rm_CreateTextureFromSurface,
    rm_CreateShadow, rm_CreateViewport, rm_CreateWrap, rm_CreateUserVisual, rm_LoadTexture, rm_LoadTextureFromResource,
    rm_SetSearchPath, rm_AddSearchPath, rm_GetSearchPath, rm_SetDefaultTextureColors, rm_SetDefaultTextureShades,
    rm_GetDevices, rm_GetNamedObject, rm_EnumerateObjects, rm_Load, rm_Tick, rm_CreateProgressiveMesh,
};

C_ASSERT(sizeof rm2_vtbl == sizeof rm_vtbl);     /* IDirect3DRM2 has as many methods as our table */
static HRESULT WINAPI rm2_QueryInterface(void *s, REFIID iid, void **out) { return obj_query(&RM_OF_RM2(s)->o, iid, out); }
static ULONG WINAPI rm2_AddRef(void *s) { return InterlockedIncrement(&RM_OF_RM2(s)->ref2); }
static ULONG WINAPI rm2_Release(void *s)
{
    RM *rm = RM_OF_RM2(s);
    LONG r = InterlockedDecrement(&rm->ref2);
    if (r < 0) { rm->ref2 = 0; return 0; }
    if (r == 0 && rm->o.ref <= 0) free(rm);
    return r;
}

/* ==== lights ==== */

#define LIGHT(p) ((Light *)(p))
void light_destroy(Light *l) { free(l); }
static HRESULT WINAPI light_SetType(void *s, DWORD t) { LIGHT(s)->type = t; return S_OK; }
static HRESULT WINAPI light_SetColor(void *s, D3DCOLOR c)
{
    LIGHT(s)->r = ((c >> 16) & 255) / 255.0f; LIGHT(s)->g = ((c >> 8) & 255) / 255.0f; LIGHT(s)->b = (c & 255) / 255.0f;
    return S_OK;
}
static HRESULT WINAPI light_SetColorRGB(void *s, D3DVALUE r, D3DVALUE g, D3DVALUE b)
{
    LIGHT(s)->r = r; LIGHT(s)->g = g; LIGHT(s)->b = b;
    return S_OK;
}
static HRESULT WINAPI light_SetRange(void *s, D3DVALUE v) { LIGHT(s)->range = v; return S_OK; }
static HRESULT WINAPI light_SetUmbra(void *s, D3DVALUE v) { LIGHT(s)->umbra = v; return S_OK; }
static HRESULT WINAPI light_SetPenumbra(void *s, D3DVALUE v) { LIGHT(s)->penumbra = v; return S_OK; }
static HRESULT WINAPI light_SetConstantAttenuation(void *s, D3DVALUE v) { LIGHT(s)->att0 = v; return S_OK; }
static HRESULT WINAPI light_SetLinearAttenuation(void *s, D3DVALUE v) { LIGHT(s)->att1 = v; return S_OK; }
static HRESULT WINAPI light_SetQuadraticAttenuation(void *s, D3DVALUE v) { LIGHT(s)->att2 = v; return S_OK; }
static D3DVALUE WINAPI light_GetRange(void *s) { return LIGHT(s)->range; }
static D3DVALUE WINAPI light_GetUmbra(void *s) { return LIGHT(s)->umbra; }
static D3DVALUE WINAPI light_GetPenumbra(void *s) { return LIGHT(s)->penumbra; }
static D3DVALUE WINAPI light_GetConstantAttenuation(void *s) { return LIGHT(s)->att0; }
static D3DVALUE WINAPI light_GetLinearAttenuation(void *s) { return LIGHT(s)->att1; }
static D3DVALUE WINAPI light_GetQuadraticAttenuation(void *s) { return LIGHT(s)->att2; }
static D3DCOLOR WINAPI light_GetColor(void *s)
{
    Light *l = s;
    return RGBA_MAKE((int)(l->r * 255), (int)(l->g * 255), (int)(l->b * 255), 255);
}
static DWORD WINAPI light_GetType(void *s) { return LIGHT(s)->type; }
STUB1(light_SetEnableFrame)
STUB1(light_GetEnableFrame)

const void *const light_vtbl[] = {
    OBJECT_METHODS,
    light_SetType, light_SetColor, light_SetColorRGB, light_SetRange, light_SetUmbra, light_SetPenumbra,
    light_SetConstantAttenuation, light_SetLinearAttenuation, light_SetQuadraticAttenuation, light_GetRange,
    light_GetUmbra, light_GetPenumbra, light_GetConstantAttenuation, light_GetLinearAttenuation,
    light_GetQuadraticAttenuation, light_GetColor, light_GetType, light_SetEnableFrame, light_GetEnableFrame,
};

/* ==== textures ==== */

/* The game hands the same texture to several meshes without AddRef (its load callback keeps a cache), so a
   texture goes only when no mesh uses it any more and its count is down; the object itself is kept, a mesh the
   game builds later from its cache then draws untextured instead of reading freed memory. */
Texture *texture_create(IDirectDrawSurface *surf)
{
    if (!surf) return NULL;
    Texture *t = calloc(1, sizeof *t);
    obj_init(&t->o, RM_TEXTURE, texture_vtbl);
    t->surf = surf;
    IDirectDrawSurface_AddRef(surf);
    IDirectDrawSurface_QueryInterface(surf, &IID_IDirect3DTexture2, (void **)&t->tex2);
    DDCOLORKEY ck;
    t->keyed = SUCCEEDED(IDirectDrawSurface_GetColorKey(surf, DDCKEY_SRCBLT, &ck));
    DDSURFACEDESC sd = { sizeof sd };
    IDirectDrawSurface_GetSurfaceDesc(surf, &sd);
    log_debug("d3drm: texture %p from surface %p %lux%lu%s", t, surf, sd.dwWidth, sd.dwHeight, t->keyed ? " color keyed" : "");
    return t;
}

static void texture_free_surface(Texture *t)
{
    if (t->o.ref > 0 || t->uses > 0 || !t->surf) return;
    if (t->tex2) IDirect3DTexture2_Release(t->tex2);
    IDirectDrawSurface_Release(t->surf);
    t->tex2 = NULL;
    t->surf = NULL;
    t->handle = 0;
}

void texture_use(Texture *t) { if (t) InterlockedIncrement(&t->uses); }
void texture_unuse(Texture *t)
{
    if (t && InterlockedDecrement(&t->uses) <= 0) { t->uses = 0; texture_free_surface(t); }
}
void texture_destroy(Texture *t) { texture_free_surface(t); }

STUB1(tex_InitFromFile)
STUB1(tex_InitFromSurface)
STUB1(tex_InitFromResource)
static HRESULT WINAPI tex_Changed(void *s, BOOL pixels, BOOL palette) { return S_OK; }
static HRESULT WINAPI tex_SetColors(void *s, DWORD n) { return S_OK; }
static HRESULT WINAPI tex_SetShades(void *s, DWORD n) { return S_OK; }
STUB2(tex_SetDecalSize)
STUB2(tex_SetDecalOrigin)
STUB1(tex_SetDecalScale)
STUB1(tex_SetDecalTransparency)
STUB1(tex_SetDecalTransparentColor)
STUB2(tex_GetDecalSize)
STUB2(tex_GetDecalOrigin)
STUB0(tex_GetImage)
STUB0(tex_GetShades)
STUB0(tex_GetColors)
STUB0(tex_GetDecalScale)
STUB0(tex_GetDecalTransparency)
STUB0(tex_GetDecalTransparentColor)
STUB2(tex_InitFromImage)
STUB2(tex_InitFromResource2)
STUB1(tex_GenerateMIPMap)

const void *const texture_vtbl[] = {
    OBJECT_METHODS,
    tex_InitFromFile, tex_InitFromSurface, tex_InitFromResource, tex_Changed, tex_SetColors, tex_SetShades,
    tex_SetDecalSize, tex_SetDecalOrigin, tex_SetDecalScale, tex_SetDecalTransparency, tex_SetDecalTransparentColor,
    tex_GetDecalSize, tex_GetDecalOrigin, tex_GetImage, tex_GetShades, tex_GetColors, tex_GetDecalScale,
    tex_GetDecalTransparency, tex_GetDecalTransparentColor, tex_InitFromImage, tex_InitFromResource2, tex_GenerateMIPMap,
};

/* ==== devices ==== */

#define DEV(p) ((Device *)(p))
void device_destroy(Device *d)
{
    if (d->target) IDirectDrawSurface_Release(d->target);
    IDirect3DDevice2_Release(d->dev);
    IDirect3D2_Release(d->d3d);
    free(d);
}
STUB2(dev_Init)
STUB2(dev_InitFromD3D)
STUB4(dev_InitFromClipper)
static HRESULT WINAPI dev_Update(void *s) { return S_OK; }
STUB2(dev_AddUpdateCallback)
STUB2(dev_DeleteUpdateCallback)
static HRESULT WINAPI dev_SetBufferCount(void *s, DWORD n) { return S_OK; }
static DWORD WINAPI dev_GetBufferCount(void *s) { return 1; }
static HRESULT WINAPI dev_SetDither(void *s, BOOL b) { DEV(s)->dither = b; return S_OK; }
static HRESULT WINAPI dev_SetShades(void *s, DWORD n) { return S_OK; }
static HRESULT WINAPI dev_SetQuality(void *s, D3DRMRENDERQUALITY q)
{
    if (DEV(s)->quality != q) log_debug("d3drm: device quality 0x%lx", q);
    DEV(s)->quality = q;
    return S_OK;
}
static HRESULT WINAPI dev_SetTextureQuality(void *s, DWORD q) { DEV(s)->texture_quality = q; return S_OK; }
STUB1(dev_GetViewports)
static BOOL WINAPI dev_GetDither(void *s) { return DEV(s)->dither; }
static DWORD WINAPI dev_GetShades(void *s) { return 32; }
static DWORD WINAPI dev_GetHeight(void *s) { return DEV(s)->height; }
static DWORD WINAPI dev_GetWidth(void *s) { return DEV(s)->width; }
static DWORD WINAPI dev_GetTrianglesDrawn(void *s) { return 0; }
static DWORD WINAPI dev_GetWireframeOptions(void *s) { return 0; }
static D3DRMRENDERQUALITY WINAPI dev_GetQuality(void *s) { return DEV(s)->quality; }
static DWORD WINAPI dev_GetColorModel(void *s) { return D3DCOLOR_RGB; }
static DWORD WINAPI dev_GetTextureQuality(void *s) { return DEV(s)->texture_quality; }
static HRESULT WINAPI dev_GetDirect3DDevice(void *s, void **out) { *out = NULL; return E_NOTIMPL; }
STUB2(dev_InitFromD3D2)
STUB3(dev_InitFromSurface)
static HRESULT WINAPI dev_SetRenderMode(void *s, DWORD mode) { DEV(s)->render_mode = mode; return S_OK; }
static DWORD WINAPI dev_GetRenderMode(void *s) { return DEV(s)->render_mode; }
static HRESULT WINAPI dev_GetDirect3DDevice2(void *s, IDirect3DDevice2 **out)
{
    *out = DEV(s)->dev;
    IDirect3DDevice2_AddRef(*out);
    return S_OK;
}

const void *const device_vtbl[] = {
    OBJECT_METHODS,
    dev_Init, dev_InitFromD3D, dev_InitFromClipper, dev_Update, dev_AddUpdateCallback, dev_DeleteUpdateCallback,
    dev_SetBufferCount, dev_GetBufferCount, dev_SetDither, dev_SetShades, dev_SetQuality, dev_SetTextureQuality,
    dev_GetViewports, dev_GetDither, dev_GetShades, dev_GetHeight, dev_GetWidth, dev_GetTrianglesDrawn,
    dev_GetWireframeOptions, dev_GetQuality, dev_GetColorModel, dev_GetTextureQuality, dev_GetDirect3DDevice,
    dev_InitFromD3D2, dev_InitFromSurface, dev_SetRenderMode, dev_GetRenderMode, dev_GetDirect3DDevice2,
};

/* ==== viewports ==== */

#define VP(p) ((Viewport *)(p))
void viewport_destroy(Viewport *v)
{
    if (v->bg) IDirect3DMaterial2_Release(v->bg);
    if (v->vp) {
        IDirect3DDevice2_DeleteViewport(v->dev->dev, v->vp);
        IDirect3DViewport2_Release(v->vp);
    }
    obj_release(&v->camera->o);
    obj_release(&v->dev->o);
    free(v);
}
STUB6(vp_Init)
static HRESULT WINAPI vp_Clear(void *s) { return viewport_clear(VP(s)); }
static HRESULT WINAPI vp_Render(void *s, void *frame)
{
    Frame *f = (Frame *)obj_from(frame);
    if (!f || f->o.kind != RM_FRAME) return D3DRMERR_BADOBJECT;
    return viewport_render(VP(s), f);
}
static HRESULT WINAPI vp_SetFront(void *s, D3DVALUE v) { if (v <= 0) return D3DRMERR_BADVALUE; VP(s)->front = v; return S_OK; }
static HRESULT WINAPI vp_SetBack(void *s, D3DVALUE v) { VP(s)->back = v * g_rm_distance; return S_OK; }
static HRESULT WINAPI vp_SetField(void *s, D3DVALUE v) { if (v <= 0) return D3DRMERR_BADVALUE; VP(s)->field = v; return S_OK; }
static HRESULT WINAPI vp_SetUniformScaling(void *s, BOOL b) { VP(s)->uniform = b; return S_OK; }
static HRESULT WINAPI vp_SetCamera(void *s, void *camera)
{
    Frame *c = (Frame *)obj_from(camera);
    if (!c || c->o.kind != RM_FRAME) return D3DRMERR_BADOBJECT;
    obj_addref(&c->o);
    obj_release(&VP(s)->camera->o);
    VP(s)->camera = c;
    return S_OK;
}
static HRESULT WINAPI vp_SetProjection(void *s, DWORD p) { VP(s)->projection = p; return S_OK; }
STUB2(vp_Transform)
STUB2(vp_InverseTransform)
STUB4(vp_Configure)
static HRESULT WINAPI vp_ForceUpdate(void *s, DWORD x1, DWORD y1, DWORD x2, DWORD y2) { return S_OK; }
STUB4(vp_SetPlane)
static HRESULT WINAPI vp_GetCamera(void *s, void **out)
{
    *out = VP(s)->camera;
    obj_addref(&VP(s)->camera->o);
    return S_OK;
}
static HRESULT WINAPI vp_GetDevice(void *s, void **out)
{
    *out = VP(s)->dev;
    obj_addref(&VP(s)->dev->o);
    return S_OK;
}
STUB4(vp_GetPlane)
STUB3(vp_Pick)
static BOOL WINAPI vp_GetUniformScaling(void *s) { return VP(s)->uniform; }
static LONG WINAPI vp_GetX(void *s) { return VP(s)->x; }
static LONG WINAPI vp_GetY(void *s) { return VP(s)->y; }
static DWORD WINAPI vp_GetWidth(void *s) { return VP(s)->w; }
static DWORD WINAPI vp_GetHeight(void *s) { return VP(s)->h; }
static D3DVALUE WINAPI vp_GetField(void *s) { return VP(s)->field; }
static D3DVALUE WINAPI vp_GetBack(void *s) { return VP(s)->back / g_rm_distance; }
static D3DVALUE WINAPI vp_GetFront(void *s) { return VP(s)->front; }
static DWORD WINAPI vp_GetProjection(void *s) { return VP(s)->projection; }
static HRESULT WINAPI vp_GetDirect3DViewport(void *s, IDirect3DViewport **out)
{
    return IDirect3DViewport2_QueryInterface(VP(s)->vp, &IID_IDirect3DViewport, (void **)out);
}

const void *const viewport_vtbl[] = {
    OBJECT_METHODS,
    vp_Init, vp_Clear, vp_Render, vp_SetFront, vp_SetBack, vp_SetField, vp_SetUniformScaling, vp_SetCamera,
    vp_SetProjection, vp_Transform, vp_InverseTransform, vp_Configure, vp_ForceUpdate, vp_SetPlane, vp_GetCamera,
    vp_GetDevice, vp_GetPlane, vp_Pick, vp_GetUniformScaling, vp_GetX, vp_GetY, vp_GetWidth, vp_GetHeight,
    vp_GetField, vp_GetBack, vp_GetFront, vp_GetProjection, vp_GetDirect3DViewport,
};

/* ==== exports ==== */

HRESULT WINAPI RM_Direct3DRMCreate(void **out)
{
    if (!rm2_vtbl[0]) {
        memcpy((void *)rm2_vtbl, rm_vtbl, sizeof rm2_vtbl);
        rm2_vtbl[0] = rm2_QueryInterface;
        rm2_vtbl[1] = rm2_AddRef;
        rm2_vtbl[2] = rm2_Release;
    }
    RM *rm = calloc(1, sizeof *rm);
    Obj *o = &rm->o;
    obj_init(o, RM_RM, rm_vtbl);
    rm->rm2.vtbl = rm2_vtbl;
    log_line("d3drm: Direct3DRMCreate = %p (our Retained Mode, shading %s, field %s, draw distance x%.2f)", o,
             g_rm_shading ? "smooth" : "as the game asks", g_rm_field_vertical ? "vertical" : "horizontal", g_rm_distance);
    *out = o;
    return S_OK;
}

D3DVECTOR *WINAPI RM_D3DRMVectorCrossProduct(D3DVECTOR *d, D3DVECTOR *a, D3DVECTOR *b)
{
    D3DVECTOR r = vec_cross(*a, *b);
    *d = r;
    return d;
}

D3DVECTOR *WINAPI RM_D3DRMVectorNormalize(D3DVECTOR *v)
{
    *v = vec_normalize(*v);
    return v;
}

D3DVALUE WINAPI RM_D3DRMVectorDotProduct(D3DVECTOR *a, D3DVECTOR *b) { return vec_dot(*a, *b); }
D3DVALUE WINAPI RM_D3DRMVectorModulus(D3DVECTOR *v) { return sqrtf(vec_dot(*v, *v)); }

/* rotates v around axis by theta radians. As d3drm (q v q^-1, see Wine's tests against it), axis is normalized
   in place and the result is normalized too. */
D3DVECTOR *WINAPI RM_D3DRMVectorRotate(D3DVECTOR *r, D3DVECTOR *v, D3DVECTOR *axis, D3DVALUE theta)
{
    *axis = vec_normalize(*axis);
    D3DVECTOR a = *axis, x = *v;
    D3DVALUE c = cosf(theta), s = sinf(theta), d = vec_dot(a, x);
    D3DVECTOR k = vec_cross(a, x);
    D3DVECTOR o;
    o.x = x.x * c + k.x * s + a.x * d * (1 - c);
    o.y = x.y * c + k.y * s + a.y * d * (1 - c);
    o.z = x.z * c + k.z * s + a.z * d * (1 - c);
    *r = vec_normalize(o);
    return r;
}

void rm_config(const char *ini)
{
    char buf[32];
    GetPrivateProfileStringA("display", "shading", "original", buf, sizeof buf, ini);
    g_rm_shading = !lstrcmpiA(buf, "smooth");
    g_rm_field_vertical = GetEnvironmentVariableA("STD_FIELD_VERTICAL", NULL, 0) != 0;
    GetPrivateProfileStringA("display", "draw_distance", "1", buf, sizeof buf, ini);
    if (GetEnvironmentVariableA("STD_DRAW_DISTANCE", buf, sizeof buf)) {}   /* tests */
    g_rm_distance = (float)atof(buf);
    if (g_rm_distance < 1) g_rm_distance = 1;
    if (g_rm_distance > 10) g_rm_distance = 10;
}
