// Static home icons. Included by host.c. Only owntex.asm follows pointers into the
// gallery manager. The host sees a locked snapshot and never maps the GPU pixels.
#include <errno.h>
#define OT_FILE PDIR "/home-icons"
#define OT_LOG(fmt, ...) L("home icons: " fmt, ##__VA_ARGS__)
#define OT_MANAGER 0xc4710b0
#define OT_COMPANION 0xc71ecc0
#define OT_INVALID 0x3fffffu
#define OT_DDS 65664
enum { OT_SUBMIT, OT_RETIRE, OT_SNAPSHOT };

// app.icon_texture (the store's welcome logo, About pages) uses the same name as
// its tile. Resolve the SDK placeholder before the screen enters the screen cache.
// In legacy mode emit only TiledTextureId. A UIImage must never have both sources.
static int icon_fields(en *node, const char *name) {
    int found = 0;
    for (unsigned i = 0; i < node->nk; i++) {
        en *c = node->kid[i];
        if (!e_is(c, 'S', "TextureDictionary", 17) || !e_text_is(c, "fruitbasket_xx", 14) ||
            i + 1 == node->nk || !e_is(node->kid[i+1], 'S', "Texture", 7) || !e_text_is(node->kid[i+1], "fruitbasket_xx", 14)) {
            found |= icon_fields(c, name); continue;
        }
        found = 1;
        if (!g_icons) {
            c->name = "TiledTextureId"; c->nlen = 14;
            memmove(node->kid+i+1, node->kid+i+2, (node->nk-i-2)*sizeof(en *)); node->nk--;
        }
        for (int j = 0; j <= g_icons; j++) {
            en *b = node->kid[i+j]->kid[0];
            b->raw = (const uint8_t *)name; b->rawlen = strlen(name) + 1;
        }
    }
    return found;
}
static void icon_screen(struct app *a, int k) {
    if (!a->npics || !a->pic[a->npics-1].icon) return;
    const char *name = g_icons ? ICONS[k].name : GLYPH_NAMES[a->pic[a->npics-1].legacy];
    uint32_t lengths[PH_MAXPAGES], n = 0;
    uint8_t *out = malloc(a->ssize + 4096), *work = edit_workspace();
    if (!out || !work) goto fail;
    for (int i = 0; i < a->npages; i++) {
        int top;
        E.base = work; E.size = EDIT_WORK; E.used = 0; E.fail = 0;
        en *root = e_node('S');
        if (!root || e_parse(a->screen+a->poff[i], a->psz[i], root, &top)) goto fail;
        // The game caches layouts by root name. A different slot or the kill
        // switch can give the same build a different image source this session.
        if (icon_fields(root, name)) {
            en *screen = e_skid(root, "UIScreen", 8, -1);
            en *field = screen ? e_skid(screen, "Name", 4, -1) : NULL;
            en *b = field && field->nk == 1 ? field->kid[0] : NULL;
            if (!b || b->kind != 'B' || !b->rawlen || b->raw[b->rawlen-1]) goto fail;
            uint8_t *tag = e_alloc(b->rawlen + 2); if (!tag) goto fail;
            memcpy(tag, b->raw, b->rawlen-1);
            tag[b->rawlen-1] = 'i'; tag[b->rawlen] = g_icons ? '1'+k : '0'; tag[b->rawlen+1] = 0;
            b->raw = tag; b->rawlen += 2;
        }
        W.o = out + n; W.n = W.nn = 0; W.cap = a->ssize + 4096 - n;
        w_put(a->screen+a->poff[i], top < 0 ? 4 : 8);
        for (unsigned j = 0; j < root->nk; j++) w_node(root->kid[j], 0);
        if (E.fail) goto fail;
        lengths[i] = W.n; n += W.n;
    }
    free(a->screen); a->screen = out; a->ssize = a->sgot = n;
    n = 0;
    for (int i = 0; i < a->npages; i++) { a->poff[i] = n; a->psz[i] = lengths[i]; n += lengths[i]; }
    return;
fail:
    free(out); OT_LOG("%s: could not prepare the app logo", a->slug);
}

struct ot_record {
    uint64_t manager, entries, companion;
    uint32_t session, pid;
    uint64_t key;
    int32_t index;
    uint32_t handle;
    int32_t result, retired, snapshot;
    uint32_t serial;
    char name[16], slug[24];
    uint32_t crc, reserved[5];
};
struct ot_entry {
    uint32_t state, kind;
    uint64_t key;
    uint8_t member[16], pad20[0x70];
    uint32_t handle, pad94;
    uint64_t input;
    uint32_t size;
    uint8_t pada4[0x34];
    uint64_t texture;
    uint32_t format, width, height, mips, size2, offset, worker, index, pad100;
    uint8_t retire, borrowed, pad106[2];
};
struct ot_snapshot {
    struct ot_record r;             // index = active count
    struct ot_entry entry[64];
    uint32_t active[128];
};
struct ot_slot { struct ot_record r; uint8_t dds[OT_DDS]; };
struct ot_id { uint64_t arena, at; uint32_t session, pid; };
struct ot_area {
    struct ot_id id;
    uint32_t tile, reserved[9];
    struct ot_snapshot snap;
    struct ot_slot slot[PH_MAXAPPS];
};
_Static_assert(sizeof ICONS / sizeof *ICONS == PH_MAXAPPS && sizeof ICON_BLOCKS / sizeof *ICON_BLOCKS == 4096, "icon palette");
_Static_assert(sizeof(struct ot_record) == 128 && offsetof(struct ot_record, result) == 48 &&
               offsetof(struct ot_record, serial) == 60 && sizeof(struct ot_entry) == 0x108 &&
               offsetof(struct ot_entry, worker) == 0xf8 && offsetof(struct ot_entry, retire) == 0x104, "owntex.asm");

static char ot_owner[48];
static struct {
    struct ot_id id;
    uint64_t fn, manager, companion, entries;
    double next, grace, wait, refresh;
    int pending, blocked, stopping;
    uint32_t serial;
    struct ot_record r[PH_MAXAPPS];
    uint8_t ready[PH_MAXAPPS], closing[PH_MAXAPPS], failed[PH_MAXAPPS];
    uint8_t inherited[PH_MAXAPPS], lost[PH_MAXAPPS];
} ot;

// As in the single-picture test, gate process copies on both sides. Never fall
// back to the host's page-table walker for the arena or dictionary metadata.
static intptr_t ot_proc;    // the kernel's process for g_pid for this session
static int ot_game_ok(void) { return ot_proc != 0 && g_pid > 0 && kernel_get_proc(g_pid) == ot_proc; }
static int ot_piece(uint64_t a, void *b, size_t n, void *context) {
    int w = *(const int *)context;
    if (!ot_game_ok()) return -1;
    int result = w ? kernel_proc_copyin(g_pid, b, (intptr_t)a, n) : kernel_proc_copyout(g_pid, (intptr_t)a, b, n);
    return result || !ot_game_ok() ? -1 : 0;
}
static int ot_xfer(uint64_t a, void *b, size_t n, int w) { return fb_copy_bounded(a, b, n, ot_piece, &w); }
static int ot_dr(uint64_t a, void *b, size_t n) { return ot_xfer(a, b, n, 0); }
static int ot_dw(uint64_t a, const void *b, size_t n) { return ot_xfer(a, (void *)b, n, 1); }
// a picture's pixels in one go (as 0.2.4's dw_pixels / dr_pixels), gated before and after; pieces if that fails
static int ot_dw_pixels(uint64_t a, const void *b, size_t n) {
    if (!ot_game_ok()) return -1;
    if (kernel_proc_copyin(g_pid, (void *)b, (intptr_t)a, n)) return ot_dw(a, b, n);
    return ot_game_ok() ? 0 : -1;
}
static int ot_dr_pixels(uint64_t a, void *b, size_t n) {
    if (!ot_game_ok()) return -1;
    if (kernel_proc_copyout(g_pid, (intptr_t)a, b, n)) return ot_dr(a, b, n);
    return ot_game_ok() ? 0 : -1;
}
static uint64_t ot_rq(uint64_t a) { uint64_t v = 0; ot_dr(a, &v, 8); return v; }
static uint32_t ot_rdw(uint64_t a) { uint32_t v = 0; ot_dr(a, &v, 4); return v; }
static int ot_w32(uint64_t a, uint32_t v) { return ot_dw(a, &v, 4); }
static int ot_w64(uint64_t a, uint64_t v) { return ot_dw(a, &v, 8); }

// 0x6af6d4d, the global map. A failed read is never a miss.
static int ot_store(int k, uint32_t *handle) {
    uint32_t n, i, capacity;
    uint64_t heads = ot_rq(0xeb92438), nodes = ot_rq(0xeb92428);
    if (ot_dr(0xeb92430, &capacity, 4) || !capacity || capacity > OT_INVALID) return -1;
    if (!txp(heads) || !txp(nodes) || ot_dr(0xeb92440, &n, 4) || !n || ot_dr(heads + ICONS[k].key % n * 4, &i, 4)) return -1;
    for (int depth = 0; depth < 128; depth++) {
        struct { uint64_t key; uint32_t value, next; } row;
        if (i == UINT32_MAX) return 0;
        if (i >= capacity || ot_dr(nodes + 16ull * i, &row, sizeof row)) return -1;
        if (row.key == ICONS[k].key) {
            uint32_t type;
            if (ot_dr(0xeb923bc, &type, 4)) return -1;
            *handle = (type & 63) << 22 | (row.value & OT_INVALID);
            return 1;
        }
        i = row.next;
    }
    return -1;
}
static uint64_t ot_member(int k, uint32_t handle) {
    uint32_t h, stride;
    if ((handle & OT_INVALID) == OT_INVALID || ot_store(k, &h) != 1 || h != handle) return 0;
    uint64_t slots = ot_rq(0xeb923e8);
    if (!txp(slots) || ot_dr(0xeb923f0, &stride, 4) || stride < 8) return 0;
    uint64_t d = ot_rq(slots + (uint64_t)(h & OT_INVALID) * stride);
    uint16_t count;
    if (!txp(d) || ot_dr(d + 0x28, &count, 2) || count != 1) return 0;
    uint64_t keys = ot_rq(d + 0x20), members = ot_rq(d + 0x30);
    if (!txp(keys) || !txp(members) || ot_rdw(keys) != ICONS[k].member) return 0;
    return ot_rq(members);
}

static int ot_icon(const char *slug, uint64_t *key, uint32_t *member) {   // game toasts show it (only while it's in the gallery: ready)
    if (!g_icons) return 0;
    for (int k = 0; k < PH_MAXAPPS; k++)
        if (ot.ready[k] && !ot.closing[k] && !ot.failed[k] && !strncmp(ot.r[k].slug, slug, sizeof ot.r[k].slug)) {
            *key = ICONS[k].key; *member = ICONS[k].member; return 1;   // (the dictionary and the texture share the name)
        }
    return 0;
}
static uint64_t ot_slot(int k) { return ot.id.at + offsetof(struct ot_area, slot) + k * sizeof(struct ot_slot); }
static uint64_t ot_snap(void) { return ot.id.at + offsetof(struct ot_area, snap); }
static int ot_owner_ok(void) {
    char *owner = fb_slurp(OWNER, sizeof ot_owner, NULL);
    int ok = owner && !strcmp(owner, ot_owner); free(owner);
    return ok;
}
static void ot_show(int k, int show) {
    struct app *a = &A[k];
    if (!a->fallback) return;
    uint32_t id = show && g_icon_tile ? ICON_BASE + k : a->fallback;
    if (id == a->id) return;
    a->id = id; g_gdirty = 1;
    OT_LOG("%s: tile=%x (%s)", a->slug, id, show && g_icon_tile ? ICONS[k].name : "glyph");
}
static void ot_recheck(void) {
    for (int k = 0; k < PH_MAXAPPS; k++) { ot.ready[k] = 0; ot_show(k, 0); }
    ot.next = ot.refresh = 0;
}
static void ot_block(const char *why) {
    ot_recheck(); ot.blocked = 1;
    OT_LOG("%s, inputs pinned", why);
}
static void ot_game_gone(void) {
    if (ot.id.at) {
        OT_LOG("game gone, dropping session %x", ot.id.session);
        // A failed process listing can hide a running game for one poll.
        if (!ot_game_ok() && ot_owner_ok()) unlink(OT_FILE);
    }
    ot_recheck(); ot_proc = 0; memset(&ot, 0, sizeof ot);
    g_icon_tile = g_icon_edit = g_build_known = 0;
}
static void ot_handoff(void) {
    if (ot.id.at) OT_LOG("handover, leaving session %x to the new host", ot.id.session);
}
static void ot_tile_loaded(int owned) {
    g_icon_edit = 0; g_icon_tile = owned;
    if (ot.id.at && ot_w32(ot.id.at + offsetof(struct ot_area, tile), owned)) return ot_block("tile receipt failed");
    if (owned) OT_LOG("home tile layout loaded");
    ot.next = 0;
}

// One durable locator for the entire game session. The receipts in the reserved
// slice, not the last host's NCRET or its app registrations, own the requests.
static void ot_attach(void) {
    struct stat st;
    int missing = stat(OT_FILE, &st) && errno == ENOENT;
    if (missing && !g_icons) return;
    if (!g_build_known || !g_session || !(ot_proc = kernel_get_proc(g_pid))) return ot_block("game not confirmed");
    if (missing) return;
    struct ot_id id, check;
    int fd = open(OT_FILE, O_RDONLY);
    if (fd < 0) return ot_block("unreadable inventory");
    ssize_t n = read(fd, &id, sizeof id); close(fd);
    if (n != sizeof id) return ot_block("short inventory");
    if (id.pid != (uint32_t)g_pid || id.session != g_session) {
        if (!ot_owner_ok() || unlink(OT_FILE)) ot_block("previous inventory still present");
        return;
    }
    if (!txp(id.arena) || id.at < id.arena + TOTAL || id.at > id.arena + TOTAL + APPAREA - sizeof(struct ot_area) ||
        ot_dr(id.at, &check, sizeof check) || memcmp(&check, &id, sizeof id)) return ot_block("invalid inventory");
    ot.id = id;
    g_icon_tile = g_icons && ot_rdw(id.at + offsetof(struct ot_area, tile)) == 1;
    for (int k = 0; k < PH_MAXAPPS; k++) {
        struct ot_record *r = &ot.r[k];
        if (ot_dr(ot_slot(k), r, sizeof *r)) return ot_block("unreadable receipt");
        if (!r->serial) continue;
        if (r->session != id.session || r->pid != id.pid || r->key != ICONS[k].key ||
            memcmp(r->name, ICONS[k].name, 16) || !r->slug[0] || r->slug[23]) return ot_block("invalid receipt");
        ot.inherited[k] = 1;
        OT_LOG("%s: inherited %s index=%d", r->slug, r->name, r->index);
    }
    ot.grace = phone_now() + 2 * PH_TIMEOUT;   // allow clients to re-register
    OT_LOG("adopted session %x, tile=%d", id.session, g_icon_tile);
}
static void ot_reserve(void) {
    uint64_t arena = ot_rq(BUF);
    if (!txp(arena) || ot_rdw(READY) != 1 || !ot_owner_ok()) return;
    if (g_abump < TOTAL || g_abump + sizeof(struct ot_area) > TOTAL + APPAREA) return ot_block("arena full");
    struct ot_id id = {arena, arena + g_abump, g_session, (uint32_t)g_pid};
    g_abump += sizeof(struct ot_area);
    // Clear only the header and receipts. Each DDS is written and verified before use.
    struct ot_record empty = {0};
    if (ot_dw(id.at, &id, sizeof id) || ot_w32(id.at + offsetof(struct ot_area, tile), g_icon_tile))
        return ot_block("arena header failed");
    for (int k = 0; k < PH_MAXAPPS; k++)
        if (ot_dw(id.at + offsetof(struct ot_area, slot) + k * sizeof(struct ot_slot), &empty, sizeof empty))
            return ot_block("arena initialization failed");
    int fd = open(OT_FILE, O_WRONLY | O_CREAT | O_EXCL, 0666);   // /data does not support link()
    if (fd < 0) return ot_block("inventory exists or unavailable");
    int ok = write(fd, &id, sizeof id) == sizeof id && !fsync(fd);
    close(fd);
    if (!ok) { unlink(OT_FILE); return ot_block("inventory write failed"); }
    ot.id = id;
    OT_LOG("session %x, reserved %zu bytes", g_session, sizeof(struct ot_area));
}

// No script-owned resources: the same native lock and inline string as the
// phone path. Use the running, unfiltered script hook, never change a client's SID.
// A new picture is only ever asked for through the phone's own hook, with the phone open in play (the console-tested
// path). Asking on the always-on hook during the game's start (its save-slot scan) took the console down.
static int ot_channel(int op) {
    uint32_t req, sid, beat;
    if (g_warm.fn || ot_dr(CTL + FB_NC_REQ, &req, 4) || (req && req != 3)) return 0;
    if (op == OT_SUBMIT) return live() && g_phoneseen ? 1 : 0;
    // The always-on hook, also when an app has pinned its calls to a script (NC_SID, left as it is): the request then
    // runs on that script, which is fine for the gallery (no script-owned resources), as long as the script still
    // runs (seen by the hook). The phone's own hook is the fallback: it only runs while a phone page posts notices.
    uint32_t seen;
    if ((g_hmask & (1u << H_PP)) && !ot_dr(CTL + FB_NC_SID, &sid, 4) &&
        !ot_dr(CTL + FB_NC_BEAT, &beat, 4) && beat &&
        (!sid || (!ot_dr(CTL + FB_NC_SEEN + 4 * (sid & 7), &seen, 4) && seen == sid))) return 4;
    return live() && g_phoneseen ? 1 : 0;
}
static int ot_post(uint64_t at, uint32_t serial, int op) {
    if (!ot.fn) {
        uint8_t code[1024]; uint64_t fn;
        int n = hexb(OWNTEX_HEX, code, sizeof code);
        if (n <= 0 || cp_alloc("fb.icons.v1", n, 0, &fn) || cp_write("fb.icons.v1", 0, code, NULL, n, &fn)) {
            ot_block("gallery adapter unavailable"); return 0;
        }
        ot.fn = fn;
    }
    uint64_t args[] = {0, 1, at, 0x43494246, serial, op};
    if (!ot_owner_ok() || ot_rdw(SESSION) != g_session) return 0;
    int via = ot_channel(op);
    if (!via) return 0;
    if (ot_dw(CTL + FB_NC_ARGS, args, sizeof args) || ot_w32(CTL + FB_NC_ARGC, 6) ||
        ot_w64(CTL + FB_NC_FN, ot.fn) || ot_w32(CTL + FB_NC_REQ, via)) {
        ot_block("gallery post failed"); return 0;
    }
    ot.wait = phone_now();
    return via;
}

static void ot_dds(uint8_t *out, const uint8_t *pixels) {
    static const uint32_t header[32] = {
        0x20534444,124,0x81007,256,256,65536,0,1, [19]=32,4,0x20374342, [27]=0x1000
    };
    memcpy(out, header, sizeof header);
    for (int i = 0; i < 4096; i++) memcpy(out + 128 + 16*i, pixels + 16*ICON_BLOCKS[i], 16);
}
static struct pic *ot_picture(int k) {
    struct app *a = &A[k];
    if (!g_icons || ot.stopping || !a->used || !a->ready || !a->fallback || !a->npics) return NULL;
    struct pic *p = &a->pic[a->npics-1];
    return p->icon && p->done ? p : NULL;
}
// grid_tick (first_open.h): app k's painted icon is on its way, so its tile id is about to change from its glyph's to
// ICON_BASE + k. Only while the icon path works this game (the tile layout is ours, the manager is there, nothing
// blocked or failed); grid_tick waits FO_HOLD_MAX at most.
static int ot_icon_pending(int k) {   // game toasts: app k has a home icon that isn't in yet (its screen or pictures still arriving, or the icon being made)
    struct app *a = &A[k];
    if (!g_icons || !ot_proc || ot.blocked || ot.stopping || !ot.manager || !(g_icon_tile || g_icon_edit > 0)) return 0;
    if (!a->used || ot.failed[k] || ot.ready[k]) return 0;
    return !a->ready || (a->fallback && a->npics && a->pic[a->npics - 1].icon);
}
static int ot_icon_coming(int k) {
    if (!g_icons || !ot_proc || ot.blocked || ot.stopping || !ot.manager || !(g_icon_tile || g_icon_edit > 0)) return 0;
    if (ot.ready[k] || ot.failed[k] || ot.closing[k]) return 0;
    return ot_picture(k) != NULL && A[k].id != ICON_BASE + (uint32_t)k;
}
static void ot_start(int k, struct pic *p, const struct ot_record *snap) {
    static uint8_t dds[OT_DDS], check[OT_DDS];
    struct ot_record r = {.manager=snap->manager, .entries=snap->entries, .companion=snap->companion,
        .session=g_session, .pid=g_pid, .index=-1, .handle=OT_INVALID, .result=-1, .serial=session_new(),
        .key=ICONS[k].key, .crc=p->crc};
    memcpy(r.name, ICONS[k].name, 16); memcpy(r.slug, A[k].slug, 24);
    ot_dds(dds, p->data);
    uint64_t at = ot_slot(k);
    if (ot_dw_pixels(at+sizeof r, dds, sizeof dds) || ot_dr_pixels(at+sizeof r, check, sizeof check) ||
        memcmp(check, dds, sizeof dds) || ot_dw(at, &r, sizeof r)) return ot_block("staging failed");
    ot.r[k] = r;
    int via = ot_post(at, r.serial, OT_SUBMIT);
    if (via) OT_LOG("%s: submit %s NCREQ=%d", r.slug, r.name, via);
    else if (!ot.blocked) {   // busy before publishing: no call was posted
        if (ot_w32(at + offsetof(struct ot_record, serial), 0)) return ot_block("withdrawal failed");
        ot.r[k].serial = 0;
    }
}

static int ot_same(const struct ot_record *r, const struct ot_record *s) {
    return r->manager == s->manager && r->entries == s->entries && r->companion == s->companion;
}
static int ot_count(void) {
    int n = 0;
    for (int k = 0; k < PH_MAXAPPS; k++) n += ot.r[k].serial != 0;
    return n;
}
static void ot_clear(int k) {
    if (ot_w32(ot_slot(k) + offsetof(struct ot_record, serial), 0)) return ot_block("receipt clear failed");
    ot.r[k].serial = ot.ready[k] = ot.closing[k] = ot.inherited[k] = ot.lost[k] = 0;
    ot_show(k, 0);
}
static void ot_reconcile(const struct ot_snapshot *s, double t) {
    int available = 0, start = -1, retire = -1;
    for (int i = 0; i < 64; i++) available += s->entry[i].state == 10;
    if (ot.entries != s->r.entries) {
        ot_recheck(); ot.entries = s->r.entries;
        memset(ot.failed, 0, sizeof ot.failed);
        OT_LOG("manager=%lx free=%d/64 active=%d/128", (unsigned long)s->r.manager, available, s->r.index);
    }
    for (int k = 0; k < PH_MAXAPPS; k++) {
        struct ot_record *r = &ot.r[k];
        struct pic *p = ot_picture(k);
        uint64_t at = ot_slot(k);
        int queued = 0;
        for (int i = 0; i < 64; i++)
            queued |= s->entry[i].key == ICONS[k].key || s->entry[i].input == at + sizeof *r;
        uint32_t handle;
        if (!r->serial) {
            if (!p || ot.failed[k] || start >= 0 || !available || s->r.index >= 128 || queued || ot_store(k, &handle)) continue;
            start = k;
            continue;
        }

        // A shared native-call reply may already belong to another client. Use
        // the committed receipt only, including on takeover between post and pickup.
        struct ot_record cur;
        if (ot_dr(at, &cur, sizeof cur) || cur.serial != r->serial || memcmp(&cur, r, 40) ||
            (r->result == 4 && (cur.index != r->index || cur.result != 4)) ||
            (r->handle != OT_INVALID && cur.handle != r->handle)) return ot_block("receipt changed");
        *r = cur;
        if (r->result == -1) {
            // The predecessor can exit between staging and posting. This host's
            // snapshot has since passed through the same single request channel.
            if (!ot.inherited[k] || r->index != -1 || queued || ot_store(k, &handle))
                return ot_block("submission unconfirmed");
            ot_clear(k); if (ot.blocked) return;
            continue;
        }
        if (r->result != 4) {
            if (r->index != -1) return ot_block("unexpected queue result");
            OT_LOG("%s: submit refused (%d)", r->slug, r->result);
            ot.failed[k] = r->result != -2 && r->result != -7;
            ot_clear(k); if (ot.blocked) return;
            continue;
        }
        if ((unsigned)r->index >= 64) return ot_block("invalid queue index");
        const struct ot_entry *e = &s->entry[r->index];
        int same = ot_same(r, &s->r);
        if (!same || r->retired == 1 || !queued) {
            // The old worker and entries are destroyed before a new manager is
            // published. Never retire an index through its replacement. Even if
            // addresses were reused, require the input, key and tracking hold gone.
            ot_show(k, 0); ot.ready[k] = 0;
            if (queued) continue;
            int tracked = 0;
            for (int i = 0; i < s->r.index; i++) tracked |= s->active[i] == r->handle;
            if (tracked || ot_store(k, &handle)) continue;
            if (same && e->state == 10 && (e->input || e->key || e->worker || e->retire || e->borrowed ||
                e->index != UINT32_MAX || e->handle != OT_INVALID)) continue;
            if (same && r->retired != 1 && (!ot.lost[k] || e->state != 10)) continue;
            OT_LOG("%s: %s index=%d store=0 active=%d/128 tracked=0 free=%d/64 queued=0", r->slug,
                   r->retired == 1 ? "final" : "manager reset", r->index, s->r.index, available);
            ot_clear(k); if (ot.blocked) return;
            continue;
        }
        if (e->key != r->key || e->input != at + sizeof *r || e->index != (unsigned)r->index ||
            e->size != OT_DDS || e->borrowed != 1 || (r->handle != OT_INVALID && e->handle != r->handle) ||
            (e->state != 2 && (e->state < 5 || e->state > 9))) return ot_block("entry identity changed");
        if (r->retired == -10 && e->state == 9 && r->handle == OT_INVALID && e->handle != OT_INVALID) {
            // Registration completed between the snapshot and taking the lock.
            if (ot_w32(at + offsetof(struct ot_record, retired), 0)) return ot_block("receipt write failed");
            r->retired = 0;
        }
        if (r->retired < 0) return ot_block("retirement refused");
        if (e->state == 9 && r->handle == OT_INVALID) {
            if ((e->handle & OT_INVALID) == OT_INVALID || ot_w32(at + offsetof(struct ot_record, handle), e->handle))
                return ot_block("invalid handle");
            r->handle = e->handle;
        }
        if (e->state == 6 || e->state == 7) {
            if (!ot.failed[k]) OT_LOG("%s: decode failed, state=%u", r->slug, e->state);
            ot.failed[k] = ot.closing[k] = 1;
        }
        // A replacement registration can finish its screen before its icon.
        // Keep the old input until the new image arrives or the app disappears.
        if (ot.stopping || !g_icons) ot.closing[k] = 1;
        else if (A[k].used) {
            ot.inherited[k] = 0;
            if (!A[k].fallback || strcmp(A[k].slug, r->slug) || (p && p->crc != r->crc)) ot.closing[k] = 1;
        } else if (ft_holds(r->slug, t)) continue;   // gone, but a toast shows its icon: retired once the toast is
        else if (!ot.inherited[k] || t >= ot.grace) ot.closing[k] = 1;
        if (ot.closing[k]) {
            ot_show(k, 0); ot.ready[k] = 0;
            if (retire < 0 && e->state >= 6 && !e->worker && !e->retire) retire = k;
            continue;
        }
        if (!p || e->state != 9 || e->worker || e->retire) continue;
        if (!ot.ready[k]) {
            if (e->kind != 2 || e->format != 0x62 || e->width != 256 || e->height != 256 || e->mips != 1 ||
                !txp(e->texture) || ot_member(k, e->handle) != e->texture) {
                OT_LOG("%s: dictionary mismatch", r->slug);
                ot.failed[k] = ot.closing[k] = 1; continue;
            }
            ot.ready[k] = 1;
            OT_LOG("%s: ready %s index=%d state=9 handle=%#x", r->slug, r->name, r->index, r->handle);
        }
        ot_show(k, 1);
    }
    if (retire >= 0) {
        struct ot_record *r = &ot.r[retire];
        int via = ot_post(ot_slot(retire), r->serial, OT_RETIRE);
        if (via) OT_LOG("%s: retire index=%d NCREQ=%d", r->slug, r->index, via);
    } else if (start >= 0) {
        OT_LOG("%s: baseline free=%d/64 active=%d/128 store=0 queued=0", A[start].slug, available, s->r.index);
        ot_start(start, ot_picture(start), &s->r);
    }
}
static void ot_tick(double t) {
    if (!ot_proc || ot.blocked || t < ot.next) return;
    if (!ot_game_ok()) { ot_recheck(); ot_proc = 0; return; }
    ot.next = t + (ot.stopping ? .01 : .04);
    int need = ot.pending || t >= ot.refresh, wanted = 0;
    for (int k = 0; k < PH_MAXAPPS; k++) {
        struct pic *p = ot_picture(k);
        struct ot_record *r = &ot.r[k];
        if (!r->serial && !A[k].used) ot.failed[k] = 0;
        if (p && !ot.failed[k]) wanted = 1;
        if (r->serial) {
            if (!p || !ot.ready[k] || strcmp(A[k].slug, r->slug) || r->crc != p->crc) need = 1;
            else ot_show(k, 1);
        } else if (p && !ot.failed[k]) need = 1;
    }
    if (!wanted && !ot_count() && !ot.pending) return;
    uint64_t m, peer;
    if (ot_dr(OT_COMPANION, &peer, 8) || ot_dr(OT_MANAGER, &m, 8)) { ot_recheck(); return; }
    if (!txp(peer) || !txp(m)) {
        if (ot.manager) { OT_LOG("manager unavailable, using glyphs"); ot_recheck(); ot.manager = 0; }
        if (!peer || !m) for (int k = 0; k < PH_MAXAPPS; k++) if (ot.r[k].serial) ot.lost[k] = 1;
        return;
    }
    if (m != ot.manager || peer != ot.companion) {
        ot_recheck(); ot.manager = m; ot.companion = peer; ot.entries = 0;
        return;   // require the pair again on the next pass
    }
    if (!need) { ot.next = t + .25; return; }
    if (!g_phoneseen && !ot.stopping && !ot_count()) return;   // nothing new until the phone has been opened in play
    if (!ot_channel(OT_SNAPSHOT)) {
        if (ot.wait && t - ot.wait > 5) { OT_LOG("waiting for the script hook"); ot.wait = t; }
        return;
    }
    if (!ot_owner_ok()) return;
    if (!ot.id.at) { ot_reserve(); if (!ot.id.at) return; }
    if (!ot.pending) {
        struct ot_record q = {.session=g_session, .pid=g_pid, .manager=m, .companion=peer, .serial=session_new()};
        if (ot_dw(ot_snap(), &q, sizeof q)) return ot_block("snapshot setup failed");
        if (ot_post(ot_snap(), q.serial, OT_SNAPSHOT)) { ot.pending = 1; ot.serial = q.serial; }
        return;
    }
    static struct ot_snapshot s;
    ot.pending = 0; ot.wait = 0;
    if (ot_dr(ot_snap(), &s, sizeof s) || s.r.serial != ot.serial || s.r.snapshot != 1 ||
        s.r.manager != m || s.r.companion != peer || (unsigned)s.r.index > 128 || !txp(s.r.entries)) return;
    ot.refresh = t + 5;
    ot_reconcile(&s, t);
}
static void ot_stop(void) {
    if (!ot.id.at || !ot_owner_ok()) return;
    ot.stopping = 1; ot.next = 0;
    double until = phone_now() + 15;   // retirement rides the script hook: it can take a few seconds
    while ((ot_count() || ot.pending) && !ot.blocked && ot_game_ok() && phone_now() < until) {
        ot_tick(phone_now()); usleep(10000);
    }
    if (ot_count() || ot.pending) OT_LOG("stop before cleanup confirmed, keeping inventory");
    else OT_LOG("all requests released");
}
