#pragma once
#include <windows.h>
/* game.c: Super Taxi Driver (STDriver.exe) hooks */
void game_init(HMODULE game, const char *dir, const char *ini);
/* writes a jump to fn over the first bytes at addr when they are expect (n bytes, at least 5) */
BOOL patch_jump(DWORD addr, const BYTE *expect, int n, void *fn);
/* lang.c: the language of [game] language; lang_path gives the language's copy of a game file if there is one */
void lang_install(const char *dir, const char *ini);
BOOL lang_path(const char *name, char *out, int size);
