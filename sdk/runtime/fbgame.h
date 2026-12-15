// fbgame.h - reading and writing the game's memory, and which game build is running. Header-only: apps get it through
// phone.h (phone_game_read / _write / _version); a plain payload includes it and passes the game's pid itself.
//
// Link kwrap.c too (sdk/kwrap.mk; apps get it from app.mk): the payload SDK's kernel read/write primitive is shared by
// the whole process and not thread-safe. Two threads using it at once have left a payload stuck in the kernel and
// frozen the console. kwrap.c puts every kernel_* call behind one lock, so these calls and any direct
// kernel_proc_copyout / copyin in the same payload are safe from any thread.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#define FB_GAME_TITLE "PPSA38500"
#define FB_GAME_OK     0
#define FB_GAME_GONE  (-1)   // no game process (or the host hasn't said which one yet)
#define FB_GAME_FAULT (-2)   // the kernel copy failed: an unmapped address, or the game just exited
#define FB_GAME_WRONG (-3)   // writes only: the running game build isn't the one the app was made for
#define FB_GAME_BAD   (-4)   // bad arguments

#ifndef FB_GAME_NO_KERNEL
int kernel_proc_copyout(pid_t pid, intptr_t addr, void *buf, size_t n);
int kernel_proc_copyin(pid_t pid, const void *buf, intptr_t addr, size_t n);
#endif
void kwrap_enable(void);   // kwrap.c: call first thing in main (before any thread); apps: client.c does it

// The paths a game build's version can be read from, best first: the system's copy of the title's metadata (phoned
// reads this one), then the mounted game (with its patch, then without).
#ifndef FB_GAME_PARAMS
#define FB_GAME_PARAMS {"/system_data/priv/appmeta/" FB_GAME_TITLE "/param.json", \
                        "/mnt/sandbox/pfsmnt/" FB_GAME_TITLE "-app0-patch0-union/sce_sys/param.json", \
                        "/mnt/sandbox/pfsmnt/" FB_GAME_TITLE "-app0/sce_sys/param.json"}
#endif
static inline int fb_json_str_(const char *js, const char *key, char *out, size_t n) {
    char k[48]; snprintf(k, sizeof k, "\"%s\"", key);
    const char *p = strstr(js, k); if (!p) return -1;
    p = strchr(p + strlen(k), ':'); if (!p) return -1;
    p = strchr(p, '"'); if (!p) return -1;
    const char *e = strchr(++p, '"'); if (!e || (size_t)(e - p) >= n) return -1;
    memcpy(out, p, (size_t)(e - p)); out[e - p] = 0; return 0;
}
// The installed game's content version, e.g. "01.002.001", in out (at least 16 bytes). 0, or -1: not readable (out "").
static inline int fb_game_version(char *out, size_t n) {
    static const char *const P[] = FB_GAME_PARAMS;
    static char js[16384];   // (param.json is a few KB; static: no big stack frame on a worker thread)
    out[0] = 0;
    for (unsigned i = 0; i < sizeof P / sizeof *P; i++) {
        FILE *f = fopen(P[i], "rb"); if (!f) continue;
        size_t k = fread(js, 1, sizeof js - 1, f); fclose(f); js[k] = 0;
        char title[16] = "";
        if (!fb_json_str_(js, "contentVersion", out, n) && (fb_json_str_(js, "titleId", title, sizeof title) || !strcmp(title, FB_GAME_TITLE)))
            return 0;
        out[0] = 0;
    }
    return -1;
}
// n bytes of the game process pid at addr. FB_GAME_OK, _GONE, _FAULT or _BAD.
static inline int fb_game_read(int pid, uint64_t addr, void *buf, uint32_t n) {
    if (pid <= 0) return FB_GAME_GONE;
    if (!buf || !addr || !n) return FB_GAME_BAD;
    return kernel_proc_copyout(pid, (intptr_t)addr, buf, n) ? FB_GAME_FAULT : FB_GAME_OK;
}
// Writable game data only. Never code: the game's code is execute-only and shared with other mods (fbcode.h's
// fb_code_write has phoned write code for you).
static inline int fb_game_write(int pid, uint64_t addr, const void *buf, uint32_t n) {
    if (pid <= 0) return FB_GAME_GONE;
    if (!buf || !addr || !n) return FB_GAME_BAD;
    return kernel_proc_copyin(pid, buf, (intptr_t)addr, n) ? FB_GAME_FAULT : FB_GAME_OK;
}

// ---- the shared game addresses (sdk/game/<version>.txt): phoned checks each entry against the running game once per
// game process and writes the ones that match to its syms file (FruitBasket 0.2.9) ----
#ifndef FB_SYMS_PATH
#ifdef FB_ROOT
#define FB_SYMS_PATH FB_ROOT "/phoned/syms"            // (proto.h FB_SYMS_FILE)
#else
#define FB_SYMS_PATH "/data/fruitbasket/phoned/syms"
#endif
#endif
static inline int fb_syms_read_(int pid, char *buf, size_t n) {   // the file, if it is for game pid (0: any game)
    FILE *f = fopen(FB_SYMS_PATH, "rb"); if (!f) return -1;
    size_t k = fread(buf, 1, n - 1, f); fclose(f); buf[k] = 0;
    int p = 0; if (sscanf(buf, "game %d", &p) != 1 || p <= 0 || (pid > 0 && p != pid)) return -1;
    return 0;
}
// 1: phoned has checked game pid's addresses (fb_sym answers for it); 0: not yet (a game that just started), or no phoned
static inline int fb_syms_ready(int pid) { char b[64]; FILE *f = fopen(FB_SYMS_PATH, "rb"); if (!f) return 0;
    size_t k = fread(b, 1, sizeof b - 1, f); fclose(f); b[k] = 0; int p = 0; return sscanf(b, "game %d", &p) == 1 && p > 0 && p == pid; }
// The address of name in game pid (0: phoned hasn't checked that game yet, or name isn't in the table, or its bytes
// didn't match this game build: don't guess). Reads the file each time: look your names up once per game process.
static inline uint64_t fb_sym(int pid, const char *name) {
    char *b = (char *)malloc(65536); uint64_t a = 0; if (!b) return 0;
    if (name && name[0] && !fb_syms_read_(pid, b, 65536)) {
        size_t n = strlen(name);
        for (char *l = strchr(b, '\n'); l; l = strchr(l, '\n')) {
            l++; if (!strncmp(l, name, n) && l[n] == ' ') { a = strtoull(l + n + 1, NULL, 16); break; }
        }
    }
    free(b); return a;
}
