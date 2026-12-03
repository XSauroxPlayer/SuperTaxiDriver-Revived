/* Languages: the Italian exe of 1999 speaks the languages of the 2000 European editions (Aludra: English, Spanish,
   French, German, Dutch). Those editions are other builds of the same game, with the art at half the resolution;
   their language parts are taken over instead:

   - Texts: the 1999 exe copies its Italian texts into a table of 255-byte slots at 0x42a667 (FUN_0041c8e0); slot i is
     line i of the 2000 editions' Data\Messages.txt, so the table is filled from lang\<code>\Messages.txt. Five more
     texts are pushed straight from the code (Speed, Accel., Grip, + Extra Money, - No Bonus -): those pushes get ours.
   - Letters: FUN_004035f0 gives a character's glyph in the bitmap font and knows ASCII only (see glyph() below).
     The Spanish and French Font2.bmp have five more glyphs after '>', for the accented letters their texts use;
     ours draws them there, and any other accented letter as its plain one (the 1999 exe draws a blank).
   - Files: a file the game opens (CreateFileA, LoadImageA, FindFirstFileA) is taken from lang\<code>\ when it is there
     (voices, pictures and textures with writing, made by tools/build.py).

   [game] language = it (the exe as it is), en, es, fr, de, nl. STD_LANGUAGE overrides it in tests. */
#include "dd.h"
#include "game.h"
#include "present.h"

enum { MESSAGES = 92, SLOT = 0xff };
#define TEXT_TABLE 0x42a667u

static char g_dir[MAX_PATH];          /* the game folder */
static char g_lang[MAX_PATH];         /* lang\<code>\ in it, with the backslash; "" = Italian */
static char g_msg[MESSAGES][SLOT];

/* the Italian texts of FUN_0041c8e0: slot, string in the exe */
static const struct { BYTE slot; DWORD text; } g_table[] = {
    { 0, 0x428ba4 }, { 1, 0x428b94 }, { 2, 0x428b84 }, { 3, 0x428b74 }, { 4, 0x428b64 }, { 5, 0x428b58 }, { 7, 0x428b4c },
    { 8, 0x428b44 }, { 9, 0x428b38 }, { 10, 0x428b2c }, { 11, 0x428b1c }, { 12, 0x428b10 }, { 13, 0x428b04 },
    { 14, 0x428af8 }, { 15, 0x428aec }, { 16, 0x428ae0 }, { 17, 0x428ad0 }, { 18, 0x428ac8 }, { 19, 0x428abc },
    { 20, 0x428ab0 }, { 21, 0x428aa4 }, { 22, 0x428ae0 }, { 29, 0x428a8c }, { 30, 0x428a78 }, { 31, 0x428a5c },
    { 32, 0x428a44 }, { 33, 0x428a2c }, { 34, 0x428a18 }, { 49, 0x4289fc }, { 50, 0x428ac8 }, { 59, 0x4289ec },
    { 60, 0x4289d4 }, { 61, 0x4289c4 }, { 64, 0x4289bc }, { 65, 0x4289b4 }, { 66, 0x4289ac }, { 67, 0x4289a4 },
    { 68, 0x42899c }, { 69, 0x428984 },
};

/* texts pushed by the code: push imm32 at addr (the opcode byte), the exe's string, the message */
static const struct { DWORD addr, text; BYTE slot; } g_pushes[] = {
    { 0x41a9a5, 0x42868c, 79 }, { 0x41a9bb, 0x428684, 80 }, { 0x41a9d1, 0x42867c, 81 },
    { 0x40e68e, 0x427cec, 89 }, { 0x40e6c5, 0x427cdc, 90 },
};

BOOL lang_path(const char *name, char *out, int size)
{
    if (!g_lang[0] || !name) return FALSE;
    const char *rel = name;
    int n = lstrlenA(g_dir);
    if (name[0] && name[1] == ':') { /* absolute: only inside the game folder */
        if (CompareStringA(LOCALE_INVARIANT, NORM_IGNORECASE, name, n, g_dir, n) != CSTR_EQUAL || name[n] != '\\') return FALSE;
        rel = name + n + 1;
    } else if (name[0] == '\\' || name[0] == '/') {
        return FALSE;
    }
    while (rel[0] == '.' && (rel[1] == '\\' || rel[1] == '/')) rel += 2;
    if (lstrlenA(g_lang) + lstrlenA(rel) >= size) return FALSE;
    wsprintfA(out, "%s%s", g_lang, rel);
    DWORD a = GetFileAttributesA(out);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* ---- texts ---- */

static void __cdecl fill_texts(void)
{
    for (int i = 0; i < ARRAYSIZE(g_table); i++) {
        int s = g_table[i].slot;
        const char *t = g_msg[s][0] ? g_msg[s] : (const char *)(ULONG_PTR)g_table[i].text;
        lstrcpynA((char *)(ULONG_PTR)(TEXT_TABLE + s * SLOT), t, SLOT);
    }
}

static BOOL read_messages(const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    char buf[16384];
    DWORD got = 0;
    ReadFile(h, buf, sizeof buf - 1, &got, NULL);
    CloseHandle(h);
    buf[got] = 0;
    int line = 0, col = 0;
    for (DWORD i = 0; i < got && line < MESSAGES; i++) {
        char c = buf[i];
        if (c == '\r') continue;
        if (c == '\n') { line++; col = 0; continue; }
        if (c == '<') c = '(';      /* the font draws < and > as a dot and a plus: "Quitter le jeu? <O/N>" */
        else if (c == '>') c = ')';
        if (col < SLOT - 1) g_msg[line][col++] = c;
    }
    return TRUE;
}

/* ---- letters ---- */

/* The game asks for the glyph of a character + 1 and numbers the glyphs from 1 (the font's cells, 15 to a row, cut
   by FUN_0040fa00), so its table is ASCII - 0x20 on that argument. The Spanish and French Font2.bmp (font 1) have five
   more cells after '>': e acute, e grave, a grave, u acute, o acute; the 2000 exes ask for them with those letters
   + 1 too. g_accents: the language's Font2.bmp has them. */
static BOOL g_accents;
enum { FONT2 = 1, E_ACUTE = 0x5f, E_GRAVE, A_GRAVE, U_ACUTE, O_ACUTE }; /* glyph numbers (cell + 1) */

/* an accented Latin-1 letter -> the plain one; 0: none */
static char plain(BYTE c)
{
    static const struct { BYTE lo, hi; char to; } ranges[] = {
        { 0xc0, 0xc5, 'A' }, { 0xc7, 0xc7, 'C' }, { 0xc8, 0xcb, 'E' }, { 0xcc, 0xcf, 'I' }, { 0xd1, 0xd1, 'N' },
        { 0xd2, 0xd6, 'O' }, { 0xd9, 0xdc, 'U' }, { 0xe0, 0xe5, 'a' }, { 0xe7, 0xe7, 'c' }, { 0xe8, 0xeb, 'e' },
        { 0xec, 0xef, 'i' }, { 0xf1, 0xf1, 'n' }, { 0xf2, 0xf6, 'o' }, { 0xf9, 0xfc, 'u' }, { 0xfd, 0xfd, 'y' }, { 0xff, 0xff, 'y' },
    };
    for (int i = 0; i < ARRAYSIZE(ranges); i++)
        if (c >= ranges[i].lo && c <= ranges[i].hi) return ranges[i].to;
    return 0;
}

/* the 1999 table, on the argument (character + 1) */
static short ascii_glyph(BYTE a)
{
    if (a == 0xa3) return 3;
    if (a == '\\') return 0x40;
    return a >= 0x20 && a <= 0x7d && a != '#' && a != '`' ? a - 0x20 : 0;
}

static short __cdecl glyph(char arg)
{
    BYTE a = (BYTE)arg, c = (BYTE)(a - 1);
    if (c < 0x80) return ascii_glyph(a);
    if (g_accents && *(short *)0x4260b4 == FONT2) {
        int g = c == 0xe9 ? E_ACUTE : c == 0xe8 ? E_GRAVE : c == 0xe0 ? A_GRAVE : c == 0xfa ? U_ACUTE : c == 0xf3 ? O_ACUTE : 0;
        if (g) return (short)g;
    }
    char p = plain(c);
    return p ? ascii_glyph((BYTE)(p + 1)) : ascii_glyph(a);
}

/* ---- install ---- */

static BOOL patch_push(DWORD addr, DWORD expect, const char *text)
{
    BYTE *p = (BYTE *)(ULONG_PTR)addr;
    if (p[0] != 0x68 || *(DWORD *)(p + 1) != expect) {
        log_line("lang: push at %08lx: unexpected bytes, left alone", addr);
        return FALSE;
    }
    DWORD old;
    VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD *)(p + 1) = (DWORD)(ULONG_PTR)text;
    VirtualProtect(p + 1, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return TRUE;
}

void lang_install(const char *dir, const char *ini)
{
    lstrcpynA(g_dir, dir, sizeof g_dir);
    char code[16];
    GetPrivateProfileStringA("game", "language", "it", code, sizeof code, ini);
    GetEnvironmentVariableA("STD_LANGUAGE", code, sizeof code);
    /* the glyphs: also for the Italian name entry, which types a grave and o grave */
    static const BYTE glyph_start[] = { 0x8A, 0x44, 0x24, 0x04, 0x3C };
    patch_jump(0x4035f0, glyph_start, sizeof glyph_start, glyph);
    if (!lstrcmpiA(code, "it")) {
        log_line("language: Italian (the exe's own)");
        return;
    }
    char path[MAX_PATH];
    wsprintfA(g_lang, "%s\\lang\\%s\\", dir, code);
    wsprintfA(path, "%sMessages.txt", g_lang);
    if (!read_messages(path)) {
        log_line("language %s: %s not found, the game stays Italian", code, path);
        g_lang[0] = 0;
        return;
    }
    wsprintfA(path, "%sPICS\\Font2.bmp", g_lang);
    g_accents = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    log_line("language: %s (%s)%s", code, g_lang, g_accents ? ", accented letters in the font" : "");
    static const BYTE table_start[] = { 0x56, 0xB9, 0xFF, 0xFF, 0xFF, 0xFF, 0x57 };
    patch_jump(0x41c8e0, table_start, sizeof table_start, fill_texts);
    for (int i = 0; i < ARRAYSIZE(g_pushes); i++) {
        const char *t = g_msg[g_pushes[i].slot];
        if (t[0]) patch_push(g_pushes[i].addr, g_pushes[i].text, t);
    }
    /* The yes/no questions (FUN_00401040) take Y or S (Si) for yes, N for no: S becomes the language's own letter.
       push imm8 of the S scan code at 0x40116a. */
    static const struct { const char *code; BYTE scan; } yes[] = { { "fr", 0x18 }, { "de", 0x24 }, { "nl", 0x24 } };
    BYTE *push_s = (BYTE *)0x40116a;
    for (int i = 0; i < ARRAYSIZE(yes); i++) {
        if (lstrcmpiA(code, yes[i].code)) continue;
        if (push_s[0] != 0x6A || push_s[1] != 0x1F) {
            log_line("lang: yes key at %p: unexpected bytes, left alone", push_s);
            break;
        }
        DWORD old;
        VirtualProtect(push_s, 2, PAGE_EXECUTE_READWRITE, &old);
        push_s[1] = yes[i].scan;
        VirtualProtect(push_s, 2, old, &old);
        FlushInstructionCache(GetCurrentProcess(), push_s, 2);
    }
}
