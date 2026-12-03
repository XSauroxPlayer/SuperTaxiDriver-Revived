/* The game's DirectSound.

   - Fix: after loading a sound (FUN_004163e0) the game locks the whole buffer once more (Lock(0, 0,
     DSBLOCK_ENTIREBUFFER) at 0x4164a4) and never unlocks it; it keeps no use of the pointer. Harmless on Windows 98;
     here that lock is undone at once, so the buffer is never played while locked.
   - Diagnostics: with the log at level 2, logs buffer creation, Lock / Unlock, Play, Stop, volume, frequency. */
#include <windows.h>
#include <mmreg.h>
#include <stdlib.h>
#include "log.h"
#include "present.h"

typedef HRESULT (WINAPI *Fn)();
static Fn real_ds[7], real_buf[21];

static void patch(void **vtbl, int i, void *fn, Fn *orig)
{
    if (*orig) return;                  /* every object of a kind shares its vtable: patched once */
    DWORD old;
    VirtualProtect(&vtbl[i], sizeof(void *), PAGE_READWRITE, &old);
    *orig = (Fn)vtbl[i];
    vtbl[i] = fn;
    VirtualProtect(&vtbl[i], sizeof(void *), old, &old);
}

static HRESULT WINAPI buf_Play(void *b, DWORD r1, DWORD prio, DWORD flags)
{
    HRESULT hr = real_buf[12](b, r1, prio, flags);
    log_debug("dsound: buffer %p Play(flags 0x%lx) = 0x%08lx", b, flags, hr);
    return hr;
}
static HRESULT WINAPI buf_Stop(void *b) { HRESULT hr = real_buf[18](b); log_debug("dsound: buffer %p Stop = 0x%08lx", b, hr); return hr; }
static HRESULT WINAPI buf_SetVolume(void *b, LONG v)
{
    HRESULT hr = real_buf[15](b, v);
    log_debug("dsound: buffer %p SetVolume(%ld) = 0x%08lx", b, v, hr);
    return hr;
}
static HRESULT WINAPI buf_SetPan(void *b, LONG v)
{
    HRESULT hr = real_buf[16](b, v);
    log_trace("dsound: buffer %p SetPan(%ld) = 0x%08lx", b, v, hr);
    return hr;
}
static HRESULT WINAPI buf_SetFrequency(void *b, DWORD v)
{
    HRESULT hr = real_buf[17](b, v);
    log_debug("dsound: buffer %p SetFrequency(%lu) = 0x%08lx", b, v, hr);
    return hr;
}
static HRESULT WINAPI buf_SetFormat(void *b, const WAVEFORMATEX *f)
{
    HRESULT hr = real_buf[14](b, f);
    log_debug("dsound: buffer %p SetFormat(%u ch %lu Hz %u bits) = 0x%08lx", b, f->nChannels, f->nSamplesPerSec, f->wBitsPerSample, hr);
    return hr;
}

#include <intrin.h>
#define LOCK_AFTER_LOAD ((void *)0x4164a7)  /* return address of the stray lock in FUN_004163e0 */

static HRESULT WINAPI buf_Lock(void *b, DWORD off, DWORD bytes, void **p1, DWORD *n1, void **p2, DWORD *n2, DWORD flags)
{
    HRESULT hr = real_buf[11](b, off, bytes, p1, n1, p2, n2, flags);
    if (SUCCEEDED(hr) && _ReturnAddress() == LOCK_AFTER_LOAD) {
        ((Fn)(*(void ***)b)[19])(b, *p1, *n1, p2 ? *p2 : NULL, n2 ? *n2 : 0);   /* Unlock */
        log_debug("dsound: buffer %p: the lock after loading it is undone", b);
        return hr;
    }
    log_debug("dsound: buffer %p Lock(%lu, %lu, flags 0x%lx) = 0x%08lx: %p %lu, %p %lu", b, off, bytes, flags, hr,
              p1 ? *p1 : 0, n1 ? *n1 : 0, p2 ? *p2 : 0, n2 ? *n2 : 0);
    return hr;
}

static HRESULT WINAPI buf_Unlock(void *b, void *p1, DWORD n1, void *p2, DWORD n2)
{
    int peak = 0;
    for (DWORD i = 0; p1 && i + 1 < n1; i += 2) { int v = abs(((short *)p1)[i / 2]); if (v > peak) peak = v; }
    HRESULT hr = real_buf[19](b, p1, n1, p2, n2);
    log_debug("dsound: buffer %p Unlock(%p %lu, %p %lu) = 0x%08lx, peak %d", b, p1, n1, p2, n2, hr, peak);
    return hr;
}

static HRESULT WINAPI buf_GetCurrentPosition(void *b, DWORD *play, DWORD *write)
{
    HRESULT hr = real_buf[4](b, play, write);
    log_trace("dsound: buffer %p GetCurrentPosition = %lu %lu", b, play ? *play : 0, write ? *write : 0);
    return hr;
}

typedef struct { DWORD size, flags, bytes, reserved; WAVEFORMATEX *fmt; } BufDesc;

static HRESULT WINAPI ds_CreateSoundBuffer(void *ds, const BufDesc *d, void **out, void *outer)
{
    HRESULT hr = real_ds[3](ds, d, out, outer);
    const WAVEFORMATEX *f = d->fmt;
    log_debug("dsound: CreateSoundBuffer(flags 0x%lx, %lu bytes, %u ch %lu Hz %u bits) = 0x%08lx %p", d->flags, d->bytes,
              f ? f->nChannels : 0, f ? f->nSamplesPerSec : 0, f ? f->wBitsPerSample : 0, hr, SUCCEEDED(hr) ? *out : NULL);
    if (SUCCEEDED(hr) && *out) {
        void **vt = *(void ***)*out;
        patch(vt, 11, buf_Lock, &real_buf[11]);
        if (g_log_level < 2) return hr;
        patch(vt, 4, buf_GetCurrentPosition, &real_buf[4]);
        patch(vt, 19, buf_Unlock, &real_buf[19]);
        patch(vt, 12, buf_Play, &real_buf[12]);
        patch(vt, 14, buf_SetFormat, &real_buf[14]);
        patch(vt, 15, buf_SetVolume, &real_buf[15]);
        patch(vt, 16, buf_SetPan, &real_buf[16]);
        patch(vt, 17, buf_SetFrequency, &real_buf[17]);
        patch(vt, 18, buf_Stop, &real_buf[18]);
    }
    return hr;
}

static HRESULT WINAPI ds_SetCooperativeLevel(void *ds, HWND h, DWORD level)
{
    HRESULT hr = real_ds[6](ds, h, level);
    log_debug("dsound: SetCooperativeLevel(%p, %lu) = 0x%08lx", h, level, hr);
    return hr;
}

static HRESULT (WINAPI *real_DirectSoundCreate)(const GUID *, void **, void *);

static HRESULT WINAPI my_DirectSoundCreate(const GUID *g, void **out, void *outer)
{
    HRESULT hr = real_DirectSoundCreate(g, out, outer);
    log_debug("dsound: DirectSoundCreate = 0x%08lx", hr);
    if (SUCCEEDED(hr) && *out) {
        void **vt = *(void ***)*out;
        patch(vt, 3, ds_CreateSoundBuffer, &real_ds[3]);
        patch(vt, 6, ds_SetCooperativeLevel, &real_ds[6]);
    }
    return hr;
}

void dsound_install(HMODULE game)
{
    hook_iat(game, "DSOUND.dll", "DirectSoundCreate", my_DirectSoundCreate, (void **)&real_DirectSoundCreate);
}
