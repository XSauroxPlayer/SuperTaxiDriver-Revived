/* Super Taxi Driver: what the port changes in the game (STDriver.exe), without touching the files on disk.

   - Build: STDriver.exe of 2 November 1999 (PE time stamp 0x38270ef0), loaded at its fixed base 0x400000.
   - The game reads and writes its files in its own folder (Data\Options.cfg, Data\HighScore.scr).
   - Window: in front with the keyboard focus when it is created.
   - Languages (lang.c): the files the exe opens come from lang\<code>\ when the language has its own copy.
*/
#include "dd.h"
#include "game.h"
#include "present.h"
#include "cdaudio.h"
#include "gpu.h"
void dsound_install(HMODULE game);    /* dsound_fix.c */

static char g_dir[MAX_PATH];            /* the game folder */

static HANDLE (WINAPI *real_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static HWND (WINAPI *real_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);

static HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                    DWORD flags, HANDLE tmpl)
{
    char alt[MAX_PATH];
    if (!(access & GENERIC_WRITE) && disp == OPEN_EXISTING && lang_path(name, alt, sizeof alt)) {
        log_trace("open %s: %s", name, alt);
        name = alt;
    }
    HANDLE h = real_CreateFileA(name, access, share, sa, disp, flags, tmpl);
    if (h == INVALID_HANDLE_VALUE) log_debug("open %s failed: %lu", name, GetLastError());
    else log_trace("open %s", name);
    return h;
}

static HANDLE (WINAPI *real_LoadImageA)(HINSTANCE, LPCSTR, UINT, int, int, UINT);
static HANDLE (WINAPI *real_FindFirstFileA)(LPCSTR, WIN32_FIND_DATAA *);

static HANDLE WINAPI my_LoadImageA(HINSTANCE inst, LPCSTR name, UINT type, int w, int h, UINT load)
{
    char alt[MAX_PATH];
    if ((load & LR_LOADFROMFILE) && lang_path(name, alt, sizeof alt)) name = alt;
    return real_LoadImageA(inst, name, type, w, h, load);
}

static HANDLE WINAPI my_FindFirstFileA(LPCSTR name, WIN32_FIND_DATAA *fd)
{
    char alt[MAX_PATH];
    if (lang_path(name, alt, sizeof alt)) name = alt;
    return real_FindFirstFileA(name, fd);
}

/* ---- window ---- */

static void bring_to_front(HWND hwnd)
{
    HWND fg = GetForegroundWindow();
    DWORD fg_thread = fg ? GetWindowThreadProcessId(fg, NULL) : 0, me = GetCurrentThreadId();
    /* Windows lets a process take the foreground only in some cases: sharing the input state of the thread that
       has it lifts the restriction */
    BOOL attached = fg_thread && fg_thread != me && AttachThreadInput(me, fg_thread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    if (attached) AttachThreadInput(me, fg_thread, FALSE);
}

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                     HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    HWND hwnd = real_CreateWindowExA(ex, cls, title, style, x, y, w, h, parent, menu, inst, param);
    log_debug("CreateWindowExA(ex 0x%lx, %s, \"%s\", style 0x%lx, %d,%d %dx%d) = %p, error %lu", ex,
              HIWORD(cls) ? cls : "#atom", HIWORD(title) ? title : "", style, x, y, w, h, hwnd, hwnd ? 0 : GetLastError());
    if (hwnd && !(style & WS_CHILD)) bring_to_front(hwnd);
    return hwnd;
}

/* ---- code replaced by ours (1999 build) ---- */

/* writes a jump to fn over the start of the game function at addr, if its first bytes are as expected */
BOOL patch_jump(DWORD addr, const BYTE *expect, int n, void *fn)
{
    BYTE *p = (BYTE *)addr;
    if (memcmp(p, expect, n)) {
        log_line("patch at %08lx: unexpected bytes, left alone", addr);
        return FALSE;
    }
    DWORD old;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE9;
    *(DWORD *)(p + 1) = (DWORD)((BYTE *)fn - (p + 5));
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return TRUE;
}

static int mask_bits(DWORD m, int *shift)
{
    int s = 0, n = 0;
    if (m) while (!((m >> s) & 1)) s++;
    while ((m >> (s + n)) & 1) n++;
    *shift = s;
    return n;
}

/* FUN_0040ae90, "DDColorMatch": the surface's pixel value for an RGB color. The game finds it by writing the color
   with GDI at (0,0) of the surface and reading it back with Lock: on the 3D picture that read the GPU picture back
   every frame (and the 3D then stayed at 640x480). The value only depends on the pixel format: computed here. */
static DWORD __cdecl color_match(void *iface, COLORREF c)
{
    Surface *s = surface_from(iface);
    if (!s || c == CLR_INVALID || s->bpp < 16) {
        log_once("color match on %p (%u bits, color %08lx): done as black", iface, s ? s->bpp : 0, c);
        return 0;
    }
    const DDPIXELFORMAT *pf = &s->pf;
    DWORD m[3] = { pf->dwRBitMask, pf->dwGBitMask, pf->dwBBitMask }, v = 0;
    BYTE ch[3] = { GetRValue(c), GetGValue(c), GetBValue(c) };
    for (int i = 0; i < 3; i++) {
        int sh, n = mask_bits(m[i], &sh);
        if (n) v |= ((DWORD)ch[i] >> (8 - min(n, 8))) << sh;
    }
    return v;
}

/* FUN_0040dac0 / FUN_0040de30: a sprite laid half see-through over the picture, (picture + sprite) / 2 per channel,
   on the CPU through Lock of both. Done on the GPU when the picture is there (the dashboard over the 3D).
   keyed: the sprite's pixels of value 0 are left out (FUN_0040dac0). */
static void half_blend(short index, short x, short y, BOOL keyed)
{
    if (*(int *)0x426044 != 0 && *(int *)0x426070 == 0) return;  /* the game's own condition */
    Surface *src = surface_from(*(void **)(0x480270 + index * 4));
    Surface *dst = surface_from(*(void **)0x430944);
    if (!src || !dst || src->bpp != 16 || dst->bpp != 16) return;
    int w = src->w, h = src->h;
    RECT dr = { x, y, x + w, y + h }, sr = { 0, 0, w, h };
    if (dr.right <= 0 || dr.bottom <= 0 || x >= dst->w || y >= dst->h) return;
    stat_2d_write(dst);
    if (gpu_blit(dst, dr, src, sr, keyed, 0, 0, 128)) {
        dst->version++;
        return;
    }
    surface_lowres(dst);
    surface_lowres(src);
    DWORD rm = dst->pf.dwRBitMask, gm = dst->pf.dwGBitMask, bm = dst->pf.dwBBitMask;
    for (int j = max(0, -y); j < h && y + j < dst->h; j++) {
        const WORD *sp = (const WORD *)(src->buf.bits + (size_t)j * src->pitch);
        WORD *dp = (WORD *)(dst->buf.bits + (size_t)(y + j) * dst->pitch);
        for (int i = max(0, -x); i < w && x + i < dst->w; i++) {
            DWORD a = sp[i], b = dp[x + i];
            if (keyed && a == 0) continue;
            dp[x + i] = (WORD)((((a & rm) + (b & rm)) >> 1 & rm) | (((a & gm) + (b & gm)) >> 1 & gm) | (((a & bm) + (b & bm)) >> 1 & bm));
        }
    }
    dst->version++;
}

static void __cdecl blend_keyed(short index, short x, short y) { half_blend(index, x, y, TRUE); }
static void __cdecl blend_all(short index, short x, short y) { half_blend(index, x, y, FALSE); }

static void install_patches(void)
{
    static const BYTE colormatch[] = { 0x83, 0xEC, 0x74, 0x53, 0x56 };
    static const BYTE blend[] = { 0x83, 0xEC, 0x3C, 0x83, 0x3D, 0x44, 0x60, 0x42, 0x00 };
    patch_jump(0x40ae90, colormatch, sizeof colormatch, color_match);
    patch_jump(0x40dac0, blend, sizeof blend, blend_keyed);
    patch_jump(0x40de30, blend, sizeof blend, blend_all);
    g_text_overlay_caller = 0x40ec26;   /* FUN_0040ebd0: the game's DC of the back buffer, taken every frame */
}

void game_init(HMODULE game, const char *dir, const char *ini)
{
    lstrcpynA(g_dir, dir, sizeof g_dir);
    BYTE *base = (BYTE *)game;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    DWORD ts = nt->FileHeader.TimeDateStamp;
    if (ts == 0x38270ef0) log_line("Super Taxi Driver, STDriver.exe of 1999-11-02 (Italian, music from the CD)");
    else log_line("unknown game executable (time stamp 0x%08lx)", ts);
    if (ts == 0x38270ef0) cdaudio_install(game, dir, GetPrivateProfileIntA("audio", "music_volume", 100, ini));

    hook_iat(game, "KERNEL32.dll", "CreateFileA", my_CreateFileA, (void **)&real_CreateFileA);
    hook_iat(game, "USER32.dll", "CreateWindowExA", my_CreateWindowExA, (void **)&real_CreateWindowExA);
    if (ts == 0x38270ef0) {
        dsound_install(game);
        install_patches();
        lang_install(dir, ini);
        hook_iat(game, "USER32.dll", "LoadImageA", my_LoadImageA, (void **)&real_LoadImageA);
        hook_iat(game, "KERNEL32.dll", "FindFirstFileA", my_FindFirstFileA, (void **)&real_FindFirstFileA);
    }
}
