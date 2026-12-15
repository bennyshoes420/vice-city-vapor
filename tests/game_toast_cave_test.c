/* game_toast_cave_test.c - the game toasts cave (sdk/runtime/fs.asm) run on this PC: the control block, phoned's code
 * space (nt.bin for save / restore, fs.bin) and stand-ins for the game functions it calls are mapped at their real
 * addresses. Each stand-in is entered through a stub that checks the stack is aligned as the game expects (rsp 8 mod 16
 * at a function's entry) and then jumps to the C fake, which checks its arguments and the item as the cave built it.
 * usage: game_toast_cave_test <nt.bin> <fs.bin> (tests/game_toast_test.py) */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)
#define CTL     0x8073e000ull
#define NT_BODY 0x805ae200ull
#define FS_BODY 0x805afa00ull
#define FREQ  (CTL + 0x1800)
#define FKIND (CTL + 0x1804)
#define FRES  (CTL + 0x1808)
#define FDONE (CTL + 0x180c)
#define FBAD  (CTL + 0x1814)
#define FMGR  (CTL + 0x1818)
#define FDUR  (CTL + 0x1820)
#define FCAT  (CTL + 0x1824)
#define FTXT  (CTL + 0x1900)
#define MGRP  0xc71f9c0ull
#define MGR   0xb38e960ull
#define U32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define U64(a) (*(volatile uint64_t *)(uintptr_t)(a))

static void map(uint64_t a, size_t n) {
    void *p = mmap((void *)(a & ~0xfffull), n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap"); exit(2); }
}
static size_t load(const char *f, uint64_t at, size_t max) {
    FILE *fp = fopen(f, "rb"); if (!fp) { perror(f); exit(2); }
    size_t n = fread((void *)(uintptr_t)at, 1, max, fp); fclose(fp); return n;
}
static void stub(uint64_t at, void *fn) {   // mov rax, rsp; and eax, 15; cmp eax, 8; je +2; ud2; movabs rax, fn; jmp rax
    uint8_t s[] = {0x48, 0x89, 0xe0, 0x83, 0xe0, 0x0f, 0x83, 0xf8, 0x08, 0x74, 0x02, 0x0f, 0x0b, 0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    uint64_t f = (uint64_t)(uintptr_t)fn; memcpy(s + 15, &f, 8); memcpy((void *)(uintptr_t)at, s, sizeof s);
}

// ---- the game, faked ----
static int n_new, n_ctor, n_str, n_post; static size_t last_size; static uint8_t *last_item; static uint32_t post_ret = 41;
static int new_fails;
static void *fake_new(size_t n) {
    n_new++; last_size = n; if (new_fails) return NULL;
    uint8_t *p = malloc(n); memset(p, 0xab, n); return p;   // (garbage: the cave and the constructor must set every field the game sets)
}
static void fake_ctor(uint8_t *it, int ch, const uint64_t *rdx, const void *cls) {   // 0x25cb260 with no class: what it stores
    n_ctor++; CHECK(cls == NULL); CHECK(rdx && *rdx == 0);
    memset(it, 0, 0x18); memset(it + 0x18, 0, 8); memset(it + 0x20, 0, 5); memset(it + 0x28, 0, 0x10); memset(it + 0x35, 0, 8);
    uint64_t v1 = 0xa4fb4b0, v2 = 0xa4ccf00; memcpy(it, &v1, 8); memcpy(it + 0x10, &v2, 8);
    memcpy(it + 0x40, &ch, 4); memset(it + 0x44, 0, 4); memset(it + 0x48, 0, 2); it[0x4a] = 1;
}
static void fake_str(char **dst, const char *src) {   // 0x25fe9b0: the game's string assign
    n_str++; CHECK(src && *src); CHECK(strlen(src) < 0x100);
    free(*dst); *dst = strdup(src);
}
static uint32_t fake_post(uint64_t mgr, int ch, uint8_t *item) {
    n_post++; CHECK(mgr == MGR); last_item = item;
    int32_t at40; memcpy(&at40, item + 0x40, 4); CHECK(at40 == ch);
    return post_ret;
}
static uint64_t q(const uint8_t *p, int off) { uint64_t v; memcpy(&v, p + off, 8); return v; }
static uint32_t d(const uint8_t *p, int off) { uint32_t v; memcpy(&v, p + off, 4); return v; }

static void reset(void) { n_new = n_ctor = n_str = n_post = 0; last_item = NULL; last_size = 0; post_ret = 41; new_fails = 0; }
static void ask(uint32_t kind, const char *a, const char *b) {
    memset((void *)(uintptr_t)FTXT, 0, 0x200);
    if (a) strcpy((char *)(uintptr_t)FTXT, a);
    if (b) strcpy((char *)(uintptr_t)(FTXT + 0x100), b);
    float dur = 5.0f; uint32_t fd; memcpy(&fd, &dur, 4);
    U32(FKIND) = kind; U32(FDUR) = fd; U32(FCAT) = kind == 12 ? 0x33104e7c : 0; U64(FMGR) = MGR; U32(FRES) = 0xdead; U32(FREQ) = 1;
}
static uint64_t kept[11];
static void run(void) {   // fsvc as the always-on hook calls it, checking it keeps the registers it says it keeps
    uint64_t *v = kept;
    __asm__ volatile(
        "push %%rbx\n push %%r12\n push %%r13\n push %%r14\n push %%r15\n push %%rbp\n"
        "mov %0, %%r15\n"
        "mov $1, %%rdi\n mov $2, %%rsi\n mov $3, %%rdx\n mov $4, %%rcx\n mov $5, %%r8\n mov $6, %%r9\n"
        "mov $7, %%rax\n mov $8, %%rbx\n mov $9, %%r12\n mov $10, %%r13\n mov $11, %%r14\n"
        "mov %%rsp, %%rbp\n and $-16, %%rsp\n"
        "mov $0x805afa00, %%r10\n call *%%r10\n"
        "mov %%rbp, %%rsp\n"
        "mov %%rdi, 0(%%r15)\n mov %%rsi, 8(%%r15)\n mov %%rdx, 16(%%r15)\n mov %%rcx, 24(%%r15)\n mov %%r8, 32(%%r15)\n"
        "mov %%r9, 40(%%r15)\n mov %%rax, 48(%%r15)\n mov %%rbx, 56(%%r15)\n mov %%r12, 64(%%r15)\n mov %%r13, 72(%%r15)\n mov %%r14, 80(%%r15)\n"
        "pop %%rbp\n pop %%r15\n pop %%r14\n pop %%r13\n pop %%r12\n pop %%rbx\n"
        : : "r"(v) : "memory", "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "cc");
    for (int i = 0; i < 11; i++) CHECK(kept[i] == (uint64_t)i + 1);
}

int main(int argc, char **argv) {
    if (argc != 3) { fprintf(stderr, "usage: %s nt.bin fs.bin\n", argv[0]); return 2; }
    map(CTL, 0x2000); map(0x805ae000, 0x2000);
    map(0x46b000, 0x1000); map(0x25cb000, 0x2000); map(0x25fe000, 0x1000); map(0xc71f000, 0x1000);
    CHECK(load(argv[1], NT_BODY, 0x770) > 0x100);
    size_t fn = load(argv[2], FS_BODY, 0x200); CHECK(fn > 0x100 && fn <= 0x200);
    stub(0x46b700, (void *)fake_new); stub(0x25cb260, (void *)fake_ctor); stub(0x25fe9b0, (void *)fake_str); stub(0x25cc510, (void *)fake_post);
    U64(MGRP) = MGR;

    // a toast: item, fields, both strings, posted on channel 12
    reset(); ask(12, "FruitBasket", "Hello from the phone"); run();
    CHECK(U32(FREQ) == 0 && U32(FDONE) == 1 && U32(FRES) == 41 && U32(FBAD) == 0);
    CHECK(n_new == 1 && last_size == 0xc0 && n_ctor == 1 && n_str == 2 && n_post == 1);
    uint8_t *it = last_item;
    CHECK(q(it, 0) == 0xa4fb3d0 && q(it, 0x10) == 0xa4e36d0);
    CHECK(d(it, 0x2c) == 0x33104e7c && d(it, 0x40) == 12 && d(it, 0x44) == 0x40a00000 && it[0x4a] == 1);
    for (int o = 0x50; o < 0xc0; o++) if (o != 0x7d && (o < 0x80 || o >= 0x88) && (o < 0x90 || o >= 0x98) && (o < 0xa0 || o >= 0xa8)) CHECK(it[o] == 0);
    CHECK(it[0x7d] == 1 && d(it, 0x80) == 0x0fffffff);
    { float w; memcpy(&w, it + 0x84, 4); CHECK(w == 3.0f); }   // the icon wait already over: no 3 s delay
    CHECK(!strcmp((char *)(uintptr_t)q(it, 0x90), "FruitBasket") && !strcmp((char *)(uintptr_t)q(it, 0xa0), "Hello from the phone"));

    // no body: DescriptionRaw stays 0 (the game's own "no text"), one string assign
    reset(); ask(12, "Title only", ""); run();
    CHECK(U32(FDONE) == 2 && n_str == 1 && q(last_item, 0xa0) == 0 && !strcmp((char *)(uintptr_t)q(last_item, 0x90), "Title only"));

    // the longest text phoned sends (255 bytes)
    char big[256]; memset(big, 'x', 255); big[255] = 0;
    reset(); ask(12, big, big); run();
    CHECK(strlen((char *)(uintptr_t)q(last_item, 0x90)) == 255 && strlen((char *)(uintptr_t)q(last_item, 0xa0)) == 255);

    // a help text: 0x58 bytes, help vtables, BodyRaw at +0x50, channel 4, category 0
    reset(); ask(4, "Help me", "ignored"); run();
    CHECK(U32(FREQ) == 0 && U32(FDONE) == 4 && U32(FRES) == 41 && U32(FBAD) == 0);
    CHECK(n_new == 1 && last_size == 0x58 && n_str == 1 && n_post == 1);
    it = last_item;
    CHECK(q(it, 0) == 0xa4e5e90 && q(it, 0x10) == 0xa4e5d70 && d(it, 0x40) == 4 && d(it, 0x2c) == 0 && d(it, 0x44) == 0x40a00000 && d(it, 0x4c) == 0);
    CHECK(!strcmp((char *)(uintptr_t)q(it, 0x50), "Help me"));

    // the game's feed refuses it: answer 0, not counted as ours
    reset(); post_ret = 0; ask(12, "a", "b"); run();
    CHECK(U32(FREQ) == 0 && U32(FDONE) == 5 && U32(FRES) == 0 && U32(FBAD) == 0 && n_post == 1);

    // fail safe: the manager pointer isn't the one phoned checked, or is 0: nothing is allocated
    reset(); U64(MGRP) = MGR + 0x10; ask(12, "a", "b"); run();
    CHECK(U32(FREQ) == 0 && U32(FDONE) == 6 && U32(FRES) == 0 && U32(FBAD) == 1 && n_new == 0 && n_post == 0);
    reset(); U64(MGRP) = 0; ask(12, "a", "b"); run();
    CHECK(U32(FDONE) == 7 && U32(FBAD) == 2 && n_new == 0);
    U64(MGRP) = MGR;
    reset(); ask(12, "a", "b"); U64(FMGR) = 0; run();   // (phoned's copy missing)
    CHECK(U32(FDONE) == 8 && U32(FBAD) == 3 && n_new == 0);
    // a kind that isn't 12 or 4
    reset(); ask(7, "a", "b"); run();
    CHECK(U32(FDONE) == 9 && U32(FBAD) == 4 && n_new == 0);
    // no memory
    reset(); new_fails = 1; ask(12, "a", "b"); run();
    CHECK(U32(FDONE) == 10 && U32(FBAD) == 5 && n_new == 1 && n_ctor == 0 && n_post == 0);

    // no request (0), or one another thread already took (2): nothing at all
    reset(); ask(12, "a", "b"); U32(FREQ) = 0; run();
    CHECK(U32(FDONE) == 10 && U32(FRES) == 0xdead && n_new == 0);
    reset(); ask(12, "a", "b"); U32(FREQ) = 2; run();
    CHECK(U32(FREQ) == 2 && U32(FDONE) == 10 && n_new == 0);

    printf("game toasts (cave): ok\n");
    return 0;
}
