// fbutil.h - small helpers shared by phoned and the FruitBasket app: versions, app.json fields, safe file writes.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

// versions: dotted numbers ("0.10" > "0.9"); other characters compare as text
static int fb_vercmp(const char *a, const char *b) {
    while (*a || *b) {
        if ((*a >= '0' && *a <= '9') && (*b >= '0' && *b <= '9')) {
            long x = strtol(a, (char **)&a, 10), y = strtol(b, (char **)&b, 10); if (x != y) return x < y ? -1 : 1;
        } else { if (*a != *b) return (unsigned char)*a < (unsigned char)*b ? -1 : 1; a++; b++; }
    }
    return 0;
}
// "key": "value" from an app.json (flat, as phonekit and FruitBasket write it); "" if absent or not a string
static void fb_json_str(const char *j, const char *key, char *out, size_t n) {
    char k[40]; snprintf(k, sizeof k, "\"%s\"", key); out[0] = 0;
    const char *p = j ? strstr(j, k) : NULL; if (!p) return;
    p += strlen(k); while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ':') p++;
    if (*p != '"') return; p++;   // (not a string, e.g. "depends": []: "", not the next key's name)
    size_t m = 0; for (; *p && *p != '"' && m < n - 1; p++) { if (*p == '\\' && p[1]) p++; out[m++] = *p; } out[m] = 0;
}
// a whole file, NUL-terminated (NULL: missing); *n its size
static char *fb_slurp(const char *path, size_t max, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    char *b = malloc(max + 1); size_t k = b ? fread(b, 1, max, f) : 0; fclose(f);
    if (b) b[k] = 0; if (n) *n = k; return b;
}
// the console's boot time (seconds, wall clock): equal for every run within one boot (a payload's <dir>/booted)
static long fb_boot_time(void) { struct timespec m; clock_gettime(CLOCK_MONOTONIC, &m); return (long)time(NULL) - (long)m.tv_sec; }
// write a temporary file, then rename it over the old one (an interrupted write leaves the old file whole)
static int fb_put(const char *path, const void *b, size_t n) {
    char tmp[256]; snprintf(tmp, sizeof tmp, "%s.%d.tmp", path, (int)getpid());   // (its own: phoned and FruitBasket can write one file at once)
    FILE *f = fopen(tmp, "wb"); if (!f) return -1;
    int ok = fwrite(b, 1, n, f) == n; ok &= fflush(f) == 0; fsync(fileno(f)); ok &= fclose(f) == 0;
    if (!ok || rename(tmp, path)) { unlink(tmp); return -1; }
    return 0;
}

// A payload already running (repo Running:, app.json "running"): one or more checks, ";" between, any one is enough -
//   name <n>   a process named <n> (ki_comm or its thread's name, the first 16 characters: payloads that name themselves)
//   udp <port> / tcp <port>   its single-instance port on 127.0.0.1 is taken (tested by binding: the payload never sees it)
//   lock <path>   "<pid> [<start>]": that pid runs (and, with a start, started then: kinfo_proc ki_start in microseconds)
// 1 running, 0 not (or no checks). Lets phoned and FruitBasket skip sending a payload someone already sent.
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <netinet/in.h>
static int fb_port_taken(int tcp, int port) {
    int s = socket(AF_INET, tcp ? SOCK_STREAM : SOCK_DGRAM, 0); if (s < 0) return 0;
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_len = sizeof a; a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(0x7f000001);
    int r = bind(s, (struct sockaddr *)&a, sizeof a), e = errno; close(s);
    return r && e == EADDRINUSE;
}
static int fb_proc_named(const char *name) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t len = 0; int hit = 0;
    if (sysctl(mib, 4, NULL, &len, NULL, 0) || !len) return 0;
    len += len / 4; unsigned char *b = malloc(len);
    if (!b || sysctl(mib, 4, b, &len, NULL, 0)) { free(b); return 0; }
    for (unsigned char *p = b; p + sizeof(int) <= b + len && !hit;) {
        const struct kinfo_proc *k = (const struct kinfo_proc *)p; if (k->ki_structsize <= 0) break;
        hit = k->ki_pid != getpid() && (!strncmp(k->ki_comm, name, 16) || !strncmp(k->ki_tdname, name, 16));
        p += k->ki_structsize;
    }
    free(b); return hit;
}
static int fb_lock_live(const char *path) {
    char *t = fb_slurp(path, 64, NULL); long long pid = 0, start = 0; if (!t) return 0;
    int n = sscanf(t, "%lld %lld", &pid, &start); free(t); if (n < 1 || pid <= 0) return 0;
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid}; unsigned char b[8192]; size_t len = sizeof b;
    if (sysctl(mib, 4, b, &len, NULL, 0) || len < sizeof(struct kinfo_proc)) return 0;   // not running
    if (n < 2) return 1;
    const struct kinfo_proc *k = (const struct kinfo_proc *)b;
    return (long long)k->ki_start.tv_sec * 1000000 + k->ki_start.tv_usec == start;   // (a reused pid after a restart: not it)
}
static int fb_running(const char *spec) {
    char s[256]; snprintf(s, sizeof s, "%s", spec ? spec : "");
    for (char *sv = NULL, *c = strtok_r(s, ";", &sv); c; c = strtok_r(NULL, ";", &sv)) {
        while (*c == ' ') c++;
        char *a = strchr(c, ' '); if (!a) continue; *a++ = 0; while (*a == ' ') a++;
        for (char *e = a + strlen(a); e > a && e[-1] == ' '; ) *--e = 0;
        if (!*a) continue;
        if (!strcmp(c, "name") ? fb_proc_named(a) : !strcmp(c, "udp") || !strcmp(c, "tcp") ? fb_port_taken(c[0] == 't', atoi(a)) :
            !strcmp(c, "lock") ? fb_lock_live(a) : 0) return 1;
    }
    return 0;
}
// End a payload by its running checks' "name <n>" (repo Stop: kill - payloads that name themselves, as ps5-mvfg's do:
// "a payload manager ... can end them from that list"). Returns how many processes were ended.
static int fb_kill(const char *spec) {
    char s[256]; snprintf(s, sizeof s, "%s", spec ? spec : ""); int n = 0;
    for (char *sv = NULL, *c = strtok_r(s, ";", &sv); c; c = strtok_r(NULL, ";", &sv)) {
        while (*c == ' ') c++; if (strncmp(c, "name ", 5)) continue;
        char *a = c + 5; while (*a == ' ') a++; for (char *e = a + strlen(a); e > a && e[-1] == ' '; ) *--e = 0; if (!*a) continue;
        int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t len = 0;
        if (sysctl(mib, 4, NULL, &len, NULL, 0) || !len) continue;
        len += len / 4; unsigned char *b = malloc(len); if (!b || sysctl(mib, 4, b, &len, NULL, 0)) { free(b); continue; }
        for (unsigned char *p = b; p + sizeof(int) <= b + len;) {
            const struct kinfo_proc *k = (const struct kinfo_proc *)p; if (k->ki_structsize <= 0) break;
            if (k->ki_pid > 0 && k->ki_pid != getpid() && (!strncmp(k->ki_comm, a, 16) || !strncmp(k->ki_tdname, a, 16)) && !kill(k->ki_pid, SIGKILL)) n++;
            p += k->ki_structsize;
        }
        free(b);
    }
    return n;
}

// <dir>/started: "<mtime> <size> <sha256>" of the payload ELF last sent from dir (phoned, or the store's install): phoned
// sees app.elf change under the running copy and restarts it (host.c payload_update)
static void fb_started_put(const char *dir, const char *elf, const char *sha) {
    struct stat st; char p[256], t[128]; if (stat(elf, &st)) return;
    int n = snprintf(t, sizeof t, "%lld %lld %s\n", (long long)st.st_mtime, (long long)st.st_size, sha && *sha ? sha : "-");
    snprintf(p, sizeof p, "%s/started", dir); fb_put(p, t, (size_t)n);
}

// Build stamps: two builds of the same version (every release is 0.1) told apart. A build made with -DFB_STAMP=
// '"<tag><16 hex: its inputs' hash>:<the newest input's mtime>"' carries it (tag: "FBSTAMP:" the FruitBasket app, "PHSTAMP:"
// phoned: phoned holds both); fb_stamp_time finds a tag's stamp in an ELF (0: none)
#ifdef FB_STAMP
__attribute__((used)) static const char fb_stamp[] = FB_STAMP;
#endif
static long fb_stamp_time(const char *b, size_t n, const char *tag) {
    for (size_t i = 0; b && i + 27 < n; i++) {
        if (memcmp(b + i, tag, 8)) continue;
        size_t k = i + 8; while (k < i + 24 && k < n && ((b[k] >= '0' && b[k] <= '9') || (b[k] >= 'a' && b[k] <= 'f'))) k++;
        if (k != i + 24 || k >= n || b[k] != ':') continue;   // (the search needle itself: no hex after it)
        long t = 0; for (k++; k < n && b[k] >= '0' && b[k] <= '9'; k++) t = t * 10 + (b[k] - '0');
        if (t) return t;
    }
    return 0;
}
