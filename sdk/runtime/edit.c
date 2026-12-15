// edit.c - runs an edit program (phonekit/edits.py) on a game UI file: parse the RBF0 original, find elements by name,
// change them, write the result. The same interpreter as edits.apply() in Python; any lookup that doesn't find what
// it expects fails the run (the caller then leaves the game its own file). Included by host.c, and by the PC test.
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

typedef struct en en;
struct en {                       // a node: 'S' (element: hdr + children), 'A' (attribute: type + raw), 'B' (bytes)
    uint8_t kind, atype; uint16_t nlen; const char *name;
    uint8_t hdr[6]; const uint8_t *raw; uint32_t rawlen;
    en **kid; uint32_t nk, cap;
};
static struct { uint8_t *base; size_t used, size; int fail; char why[96]; } E;

static void *e_alloc(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (E.used + n > E.size) { E.fail = 1; return 0; }
    void *p = E.base + E.used; E.used += n; return p;
}
static void e_fail(const char *what, const char *name, int nlen) {
    if (E.fail) return;
    E.fail = 1; size_t k = strlen(what); if (k > 60) k = 60; memcpy(E.why, what, k);
    if (name && nlen > 0) { if (nlen > 30) nlen = 30; E.why[k++] = ' '; memcpy(E.why + k, name, nlen); k += nlen; }
    E.why[k] = 0;
}
static en *e_node(uint8_t kind) { en *n = e_alloc(sizeof *n); if (n) { memset(n, 0, sizeof *n); n->kind = kind; } return n; }
static void e_push(en *p, en *c) {
    if (!p || !c) { E.fail = 1; return; }
    if (p->nk == p->cap) {
        uint32_t cap = p->cap ? p->cap * 2 : 4; en **k = e_alloc(cap * sizeof *k); if (!k) return;
        if (p->nk) memcpy(k, p->kid, p->nk * sizeof *k);
        p->kid = k; p->cap = cap;
    }
    p->kid[p->nk++] = c;
}
static void e_insert(en *p, uint32_t i, en *c) {
    e_push(p, c); if (E.fail) return;
    memmove(p->kid + i + 1, p->kid + i, (p->nk - 1 - i) * sizeof *p->kid); p->kid[i] = c;
}
static inline uint16_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static inline uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// RBF0 -> tree under root (top: the 0xfb record, -1 if none)
static int e_parse(const uint8_t *b, uint32_t n, en *root, int *top) {
    if (n < 4 || memcmp(b, "RBF0", 4)) { e_fail("not RBF0", 0, 0); return -1; }
    const char *names[256]; uint16_t nl[256]; int nn = 0; en *st[256]; int sp = 0; st[0] = root; uint32_t p = 4; *top = -1;
    while (p < n && !E.fail) {
        if (p + 2 > n) goto bad;
        uint8_t i = b[p], t = b[p + 1]; p += 2;
        if (i == 0xff && t == 0xff) { if (sp == 0) goto bad; sp--; continue; }
        if (i == 0xfd && t == 0xff) {
            if (p + 4 > n) goto bad;
            uint32_t k = rd32(b + p); p += 4; if (p + k > n) goto bad;
            en *c = e_node('B'); if (!c) return -1; c->raw = b + p; c->rawlen = k; p += k; e_push(st[sp], c); continue;
        }
        if (i == 0xfb && t == 0xff) { if (p + 2 > n) goto bad; *top = rd16(b + p); p += 2; continue; }
        if (i == nn) {
            if (nn == 256 || p + 2 > n) goto bad;
            uint16_t k = rd16(b + p); p += 2; if (p + k > n) goto bad;
            names[nn] = (const char *)b + p; nl[nn++] = k; p += k;
        } else if (i > nn) goto bad;
        en *c = e_node(t == 0 ? 'S' : 'A'); if (!c) return -1;
        c->name = names[i]; c->nlen = nl[i];
        if (t == 0) {
            if (p + 6 > n || sp == 255) goto bad;
            memcpy(c->hdr, b + p, 6); p += 6; e_push(st[sp], c); st[++sp] = c; continue;
        }
        uint32_t k;
        if (t == 0x60) { if (p + 2 > n) goto bad; k = 2 + rd16(b + p); }
        else if (t == 0x10 || t == 0x40) k = 8;
        else if (t == 0x50) k = 24;
        else if (t == 0x20 || t == 0x30) k = 0;
        else goto bad;
        if (p + k > n) goto bad;
        c->atype = t; c->raw = b + p; c->rawlen = k; p += k; e_push(st[sp], c);
    }
    return E.fail ? -1 : 0;
bad:
    e_fail("bad RBF0", 0, 0); return -1;
}

static struct { uint8_t *o; uint32_t n, cap; const char *nm[0xfb]; uint16_t nl[0xfb]; int nn; } W;
static void w_put(const void *s, uint32_t k) {
    if (W.n + k > W.cap) { e_fail("output too big", 0, 0); return; }
    memcpy(W.o + W.n, s, k); W.n += k;
}
static void w_ref(const en *c, uint8_t t) {
    for (int i = 0; i < W.nn; i++)
        if (W.nl[i] == c->nlen && !memcmp(W.nm[i], c->name, c->nlen)) { uint8_t h[2] = {(uint8_t)i, t}; w_put(h, 2); return; }
    if (W.nn == 0xfb) { e_fail("too many names", 0, 0); return; }
    W.nm[W.nn] = c->name; W.nl[W.nn] = c->nlen; uint8_t h[4] = {(uint8_t)W.nn++, t, (uint8_t)c->nlen, (uint8_t)(c->nlen >> 8)};
    w_put(h, 4); w_put(c->name, c->nlen);
}
static void w_node(const en *c, int depth) {
    if (E.fail) return;
    if (depth > 200) { e_fail("too deep", 0, 0); return; }
    if (c->kind == 'S') {
        w_ref(c, 0); w_put(c->hdr, 6);
        for (uint32_t i = 0; i < c->nk; i++) w_node(c->kid[i], depth + 1);
        w_put("\xff\xff", 2);
    } else if (c->kind == 'A') { w_ref(c, c->atype); w_put(c->raw, c->rawlen); }
    else { uint8_t h[6] = {0xfd, 0xff, (uint8_t)c->rawlen, (uint8_t)(c->rawlen >> 8), (uint8_t)(c->rawlen >> 16), (uint8_t)(c->rawlen >> 24)}; w_put(h, 6); w_put(c->raw, c->rawlen); }
}

static int e_is(const en *c, uint8_t kind, const char *s, uint16_t k) { return c->kind == kind && c->nlen == k && !memcmp(c->name, s, k); }
static const en *e_text(const en *n) { for (uint32_t i = 0; i < n->nk; i++) if (n->kid[i]->kind == 'B') return n->kid[i]; return 0; }
static int e_text_is(const en *n, const char *s, uint16_t k) {     // text(n) == s (the bytes up to the first trailing NULs)
    const en *b = e_text(n); if (!b) return 0;
    uint32_t m = b->rawlen; while (m && b->raw[m - 1] == 0) m--;
    return m == k && !memcmp(b->raw, s, k);
}
static int e_has(const en *n, const char *child, uint16_t cl, const char *val, uint16_t vl) {
    for (uint32_t i = 0; i < n->nk; i++) if (e_is(n->kid[i], 'S', child, cl) && e_text_is(n->kid[i], val, vl)) return 1;
    return 0;
}
static void e_find(en *n, const char *child, uint16_t cl, const char *val, uint16_t vl, en **hit, int *cnt, int depth) {
    if (n->kind != 'S' || depth > 200) return;
    if (e_is(n, 'S', "Item", 4) && e_has(n, child, cl, val, vl)) { if (!*cnt) *hit = n; ++*cnt; }
    for (uint32_t i = 0; i < n->nk; i++) e_find(n->kid[i], child, cl, val, vl, hit, cnt, depth + 1);
}
static en *e_root_find(en *n, const char *child, uint16_t cl, const char *val, uint16_t vl) {   // e_find from n; root's name is NULL
    en *hit = 0; int cnt = 0;
    if (n->name == 0) { for (uint32_t i = 0; i < n->nk; i++) e_find(n->kid[i], child, cl, val, vl, &hit, &cnt, 0); }
    else e_find(n, child, cl, val, vl, &hit, &cnt, 0);
    if (cnt != 1) { e_fail(cnt ? "found twice:" : "not found:", val, vl); return 0; }
    return hit;
}
static en *e_skid(en *n, const char *s, uint16_t k, int idx) {    // idx < 0: the only one
    en *hit = 0; int cnt = 0;
    for (uint32_t i = 0; i < n->nk; i++) if (e_is(n->kid[i], 'S', s, k)) { if (cnt == idx || (idx < 0 && !cnt)) hit = n->kid[i]; cnt++; }
    if ((idx < 0 && cnt != 1) || (idx >= 0 && !hit)) { e_fail("no single child", s, k); return 0; }
    return hit;
}
static en *e_clone(const en *n, int depth) {
    if (depth > 200) { e_fail("too deep", 0, 0); return 0; }
    en *c = e_node(n->kind); if (!c) return 0;
    en **k = c->kid; *c = *n; c->kid = k; c->nk = c->cap = 0;
    for (uint32_t i = 0; i < n->nk && !E.fail; i++) e_push(c, e_clone(n->kid[i], depth + 1));
    return c;
}

enum { EO_NAMED = 1, EO_BYID, EO_KID, EO_KIDN, EO_GETA, EO_BEH, EO_CLONE, EO_SETTEXT = 0x10, EO_SETA, EO_SETA_ALL, EO_SETATYPE_ALL, EO_SETBOOL,
       EO_RENAME, EO_SETRAW, EO_DROP = 0x20, EO_DROPA, EO_KEEPNAMED, EO_APPEND = 0x30, EO_INSERT, EO_INSBEFORE, EO_INSAFTER, EO_REPLACEOP,
       EO_REPLACEKID, EO_SETKIDS, EO_CHECKTEXT = 0x40 };

// edit_run: out (cap bytes) = prog run on orig; returns the size, or -1 (edit_why() says why). work: scratch memory.
static int edit_run(const uint8_t *prog, uint32_t plen, const uint8_t *orig, uint32_t olen, uint8_t *out, uint32_t cap, void *work, size_t wsize) {
    E.base = work; E.size = wsize; E.used = 0; E.fail = 0; E.why[0] = 0;
    en *root = e_node('S'); int top; en *R[256] = {0};
    if (!root || e_parse(orig, olen, root, &top)) return -1;
    if (plen < 8 || memcmp(prog, "FBE1", 4) || rd32(prog + 4) > plen - 8) { e_fail("not an edit program", 0, 0); return -1; }
    const uint8_t *c = prog + 8, *end = c + rd32(prog + 4); R[0] = root;
#define NEED(k) do { if (c + (k) > end) { e_fail("program truncated", 0, 0); return -1; } } while (0)
#define U8(v) do { NEED(1); v = *c++; } while (0)
#define U16(v) do { NEED(2); v = rd16(c); c += 2; } while (0)
#define STR(s, k) do { U16(k); NEED(k); s = (const char *)c; c += k; } while (0)
#define REG(v) do { uint8_t r_; U8(r_); v = R[r_]; if (!v) { e_fail("empty register", 0, 0); return -1; } } while (0)
    while (c < end && !E.fail) {
        uint8_t op; U8(op);
        if (op >= EO_NAMED && op <= EO_CLONE) {
            uint8_t d; en *s; const char *str = 0; uint16_t k = 0; U8(d); REG(s);
            if (op != EO_CLONE) STR(str, k);
            en *r = 0;
            switch (op) {
            case EO_NAMED: r = e_root_find(s, "Name", 4, str, k); break;
            case EO_BYID: r = e_root_find(s, "ID", 2, str, k); break;
            case EO_KID: r = e_skid(s, str, k, -1); break;
            case EO_KIDN: { uint16_t i; U16(i); r = e_skid(s, str, k, i); break; }
            case EO_GETA: for (uint32_t i = 0; i < s->nk && !r; i++) if (e_is(s->kid[i], 'A', str, k)) r = s->kid[i];
                         if (!r) { e_fail("no attribute", str, k); } break;
            case EO_BEH: { en *bs = e_skid(s, "BehaviorSet", 11, -1); en *b = bs ? e_skid(bs, "Behaviors", 9, -1) : 0; int cnt = 0;
                          if (b) for (uint32_t i = 0; i < b->nk; i++) if (e_is(b->kid[i], 'S', "Item", 4) && e_has(b->kid[i], "Name", 4, str, k)) { if (!cnt) r = b->kid[i]; cnt++; }
                          if (b && cnt != 1) { r = 0; e_fail("no single behavior", str, k); } break; }
            case EO_CLONE: r = e_clone(s, 0); break;
            }
            R[d] = r; continue;
        }
        en *n; REG(n);
        const char *s; uint16_t k;
        // X: a register, or a fragment parsed into a fresh node
#define X(v) do { uint8_t t_; U8(t_); if (t_ == 0) { REG(v); } else { NEED(4); uint32_t fl = rd32(c); c += 4; NEED(fl); \
                  en fr; memset(&fr, 0, sizeof fr); int tp; if (e_parse(c, fl, &fr, &tp) || fr.nk != 1) { e_fail("bad fragment", 0, 0); return -1; } \
                  c += fl; v = fr.kid[0]; } } while (0)
        switch (op) {
        case EO_SETTEXT: { STR(s, k); en *b = 0; for (uint32_t i = 0; i < n->nk && !b; i++) if (n->kid[i]->kind == 'B') b = n->kid[i];
                          if (!b) { e_fail("no text", 0, 0); break; }
                          uint8_t *t = e_alloc(k + 1); if (!t) break; memcpy(t, s, k); t[k] = 0; b->raw = t; b->rawlen = k + 1; break; }
        case EO_SETA: case EO_SETA_ALL: { const char *v; uint16_t vl; STR(s, k); STR(v, vl); int hit = 0;
                          for (uint32_t i = 0; i < n->nk; i++) if (e_is(n->kid[i], 'A', s, k)) { n->kid[i]->raw = (const uint8_t *)v; n->kid[i]->rawlen = vl; hit = 1; if (op == EO_SETA) break; }
                          if (op == EO_SETA && !hit) { e_fail("no attribute", s, k); } break; }
        case EO_SETATYPE_ALL: { uint8_t t; STR(s, k); U8(t); for (uint32_t i = 0; i < n->nk; i++) if (e_is(n->kid[i], 'A', s, k)) n->kid[i]->atype = t; break; }
        case EO_SETBOOL: { uint8_t v; STR(s, k); U8(v); uint8_t t = v ? 0x20 : 0x30; int done = 0;
                          for (uint32_t i = 0; i < n->nk && !done; i++) if (e_is(n->kid[i], 'A', s, k)) { n->kid[i]->atype = t; done = 1; }
                          if (done) break;
                          for (uint32_t i = 0; i < n->nk; i++) if (n->kid[i]->kind != 'B' && n->kid[i]->nlen == 4 && !memcmp(n->kid[i]->name, "Name", 4)) {
                              en *a = e_node('A'); if (!a) break; a->name = s; a->nlen = k; a->atype = t; e_insert(n, i, a); done = 1; break; }
                          if (!done) { e_fail("no Name to insert before", s, k); } break; }
        case EO_RENAME: STR(s, k); n->name = s; n->nlen = k; break;
        case EO_SETRAW: STR(s, k); n->raw = (const uint8_t *)s; n->rawlen = k; break;
        case EO_DROP: case EO_DROPA: case EO_KEEPNAMED: { STR(s, k); uint32_t j = 0;
                          for (uint32_t i = 0; i < n->nk; i++) {
                              en *x = n->kid[i]; int keep = op == EO_DROP ? !e_is(x, 'S', s, k) : op == EO_DROPA ? !e_is(x, 'A', s, k)
                                                              : (x->kind == 'S' && e_has(x, "Name", 4, s, k));
                              if (keep) n->kid[j++] = x;
                          }
                          n->nk = j; break; }
        case EO_APPEND: { en *x; X(x); e_push(n, x); break; }
        case EO_INSERT: { uint16_t i; en *x; U16(i); X(x); if (i > n->nk) { e_fail("insert past the end", 0, 0); break; } e_insert(n, i, x); break; }
        case EO_INSBEFORE: { en *x; STR(s, k); X(x); uint32_t i = 0;
                          for (; i < n->nk; i++) if (n->kid[i]->kind != 'B' && n->kid[i]->nlen == k && !memcmp(n->kid[i]->name, s, k)) break;
                          if (i == n->nk) { e_fail("nothing to insert before:", s, k); break; } e_insert(n, i, x); break; }
        case EO_INSAFTER: { en *ref, *x; REG(ref); X(x); uint32_t i = 0; for (; i < n->nk; i++) if (n->kid[i] == ref) break;
                          if (i == n->nk) { e_fail("insert after: not a child", 0, 0); break; } e_insert(n, i + 1, x); break; }
        case EO_REPLACEOP: { en *x; X(x); uint32_t i = 0;
                          for (; i < n->nk; i++) if (e_is(n->kid[i], 'S', "ScriptEventOp", 13) || e_is(n->kid[i], 'S', "FlowOp", 6)) break;
                          if (i == n->nk) { e_fail("no op to replace", 0, 0); break; } n->kid[i] = x; break; }
        case EO_REPLACEKID: { STR(s, k); const uint8_t *q = c; en *x; X(x); const uint8_t *after = c;
                          for (uint32_t i = 0; i < n->nk; i++) if (e_is(n->kid[i], 'S', s, k)) { n->kid[i] = x; c = q; X(x); }
                          c = after; break; }
        case EO_SETKIDS: { uint8_t m; U8(m); en *xs[256]; for (int i = 0; i < m; i++) X(xs[i]);
                          n->nk = 0; for (int i = 0; i < m; i++) e_push(n, xs[i]); break; }
        case EO_CHECKTEXT: STR(s, k); if (!e_text_is(n, s, k)) e_fail("unexpected text, wanted", s, k); break;
        default: e_fail("unknown op", 0, 0); break;
        }
    }
    if (E.fail) return -1;
    W.o = out; W.n = 0; W.cap = cap; W.nn = 0;
    w_put("RBF0", 4);
    if (top >= 0) { uint8_t h[4] = {0xfb, 0xff, (uint8_t)top, (uint8_t)(top >> 8)}; w_put(h, 4); }
    for (uint32_t i = 0; i < root->nk; i++) w_node(root->kid[i], 0);
    return E.fail ? -1 : (int)W.n;
#undef NEED
#undef U8
#undef U16
#undef STR
#undef REG
#undef X
}
static const char *edit_why(void) { return E.why[0] ? E.why : "out of work memory"; }
