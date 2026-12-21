// Puffco - control a Puffco Peak Pro from GTA VI's phone (FruitBasket app).
//
// Two threads:
//   main   (client.c's loop): app_init / app_tick / app_event. The only thread that calls phone_int / phone_text
//          (they aren't thread-safe). Turns presses into commands and shows the latest snapshot.
//   worker (ble_thread): owns the PS5's Bluetooth controller 0 through puffco_link (hci -> smp -> gatt -> lorax).
//          Connects, polls the device, runs commands, publishes a snapshot. BLE calls block for seconds.
//
// The paired Puffco (address, long-term key, Lorax handles) is kept in the app's settings: <phone_dir()>/settings.txt.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <pthread.h>
#include <errno.h>
#include "phone.h"
#include "app_gen.h"      // EV_PUFFCO_* (from the cells in layout.py)
#include "vcv_built.h"     // VCV_VERSION, VCV_BUILT (layout.py writes it): the logs say which build runs
#include "puffco_link.h"
#include "dial.h"         // Home's picture: the Peak Pro, or the heat screen (the live picture, PIC_DIAL)
#include <math.h>
#include <time.h>

enum cmd { C_NONE, C_CONNECT, C_DISCONNECT, C_FORGET, C_START, C_BOOST, C_STOP, C_PROF0, C_PROF1, C_PROF2, C_PROF3, C_SAVE,
           C_RELOAD_PROFILES,
           C_STEALTH, C_BRT_UP, C_BRT_DN, C_LANTERN, C_LANTERN_COLOR, C_POWEROFF,
           C_FORGET0, C_FORGET1, C_FORGET2, C_FORGET3, C_PAIR };   // C_FORGET: every Puffco; C_FORGETn: the Paired Puffcos page's row n
enum { PG_HOME, PG_PROFILES, PG_LIGHTING, PG_METRICS };   // the tabs' pages (layout.py); PAGE_COLOR from app_gen.h
enum link { L_IDLE, L_BUSY, L_ONLINE };

// ---- what the worker publishes, under g_mx ----
typedef struct {
    int    link;
    char   status[64], name[48];
    char   dev[PL_KNOWN][32]; int ndev, dev_on;   // the Puffcos paired with this PS5 (Paired Puffcos page); dev_on: the connected one, or -1
    puffco_state_t st;          // merged from polls: st.ok says which fields have been read since connecting
    int    lantern;
    puffco_profile_t prof[PUFFCO_PROFILES];  // the saved profiles (prof[i].ok == 0: not read yet)
    int    save_seq, save_err;               // the last C_SAVE: how many finished, and its result
    double active_t0; float active_len;   // when the cycle reached "active", and its length (the profile's time)
} snap_t;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static snap_t g_snap;
static unsigned g_ver;
#define QLEN 16
static int g_q[QLEN], g_qh, g_qt;
static volatile int g_shown;
// the profile editor's Save: what to write (under g_mx), taken by the worker
static struct { int slot; unsigned what; puffco_profile_t p; } g_save;
// the lantern's colour and animation to write (C_LANTERN_COLOR, under g_mx)
static struct { uint8_t rgb[3], anim; } g_ltrn;

#define EDIT(stmt) do { pthread_mutex_lock(&g_mx); { stmt; } g_ver++; pthread_mutex_unlock(&g_mx); } while (0)

static void push_cmd(int c) {
    pthread_mutex_lock(&g_mx);
    int n = (g_qt + 1) % QLEN;
    if (n != g_qh) { g_q[g_qt] = c; g_qt = n; }
    pthread_mutex_unlock(&g_mx);
}
static int pop_cmd(void) {
    int c = C_NONE;
    pthread_mutex_lock(&g_mx);
    if (g_qh != g_qt) { c = g_q[g_qh]; g_qh = (g_qh + 1) % QLEN; }
    pthread_mutex_unlock(&g_mx);
    return c;
}
static void drop_queued_connects(void) {          // Connect / Pair new Puffco pressed again while one was running
    pthread_mutex_lock(&g_mx);
    int q[QLEN], n = 0, dropped = 0;
    for (int i = g_qh; i != g_qt; i = (i + 1) % QLEN) { int c = g_q[i]; if (c == C_CONNECT || c == C_PAIR) dropped++; else q[n++] = c; }
    g_qh = g_qt = 0; for (int i = 0; i < n; i++) g_q[g_qt++] = q[i];
    pthread_mutex_unlock(&g_mx);
    if (dropped) phone_log("ignored %d Connect / Pair press(es) made while connecting", dropped);
}
static int cmd_waiting(void) {                    // puffco_yield: a press is queued, so the poll stops for it
    pthread_mutex_lock(&g_mx); int w = g_qh != g_qt; pthread_mutex_unlock(&g_mx); return w;
}
static void set_status(const char *s) { phone_log("%s", s); EDIT(snprintf(g_snap.status, sizeof g_snap.status, "%s", s)); }
static void on_status(const char *m, void *u) { (void)u; phone_log("%s", m); EDIT(snprintf(g_snap.status, sizeof g_snap.status, "%s", m); g_snap.link = L_BUSY); }

// ---- the bond, as hex in the settings: "1:" + the struct ----
static puffco_link_t L;
// "bond": the Puffco to reconnect to; "known0".."known3": every Puffco paired, "kname0".."kname3" their names (the
// Paired Puffcos page). Forget removes a Puffco from all of them: only this PS5's pairing; nothing on the Puffco changes,
// and the app's other settings (history, ...) stay. Connecting it again then needs its pairing mode.
static char g_kname[PL_KNOWN][32];
static void bond_get(const char *key, puffco_bond_t *bd) {
    char s[256]; phone_pref_text(key, s, sizeof s, "");
    memset(bd, 0, sizeof *bd);
    size_t n = sizeof *bd;
    if (strncmp(s, "1:", 2) || strlen(s) != 2 + 2 * n) return;
    uint8_t *b = (uint8_t *)bd;
    for (size_t i = 0; i < n; i++) { unsigned v; if (sscanf(s + 2 + 2 * i, "%2x", &v) != 1) { memset(bd, 0, n); return; } b[i] = (uint8_t)v; }
}
static void bond_put(const char *key, const puffco_bond_t *bd) {
    char s[256]; size_t n = sizeof *bd; const uint8_t *b = (const uint8_t *)bd;
    if (!bd->valid) { phone_pref_set_text(key, ""); return; }
    if (2 + 2 * n >= sizeof s) { phone_log("bond too big to save"); return; }
    strcpy(s, "1:");
    for (size_t i = 0; i < n; i++) snprintf(s + 2 + 2 * i, 3, "%02x", b[i]);
    phone_pref_set_text(key, s);
}
static void load_bond(void) {
    bond_get("bond", &L.bond);
    for (int i = 0; i < PL_KNOWN; i++) {
        char k[8]; snprintf(k, sizeof k, "known%d", i); bond_get(k, &L.known[i]);
        snprintf(k, sizeof k, "kname%d", i); phone_pref_text(k, g_kname[i], sizeof g_kname[i], "Puffco");
    }
}
static void put_known(void) {
    for (int i = 0; i < PL_KNOWN; i++) {
        char k[8]; snprintf(k, sizeof k, "known%d", i); bond_put(k, &L.known[i]);
        snprintf(k, sizeof k, "kname%d", i); phone_pref_set_text(k, L.known[i].valid ? g_kname[i] : "");
    }
}
static void publish_devices(bool up) {             // the Paired Puffcos page's rows, from the known list
    EDIT(g_snap.ndev = 0; g_snap.dev_on = -1;
         for (int i = 0; i < PL_KNOWN; i++) if (L.known[i].valid) {
             if (up && L.bond.valid && !memcmp(L.known[i].addr.addr, L.bond.addr.addr, 6)) g_snap.dev_on = g_snap.ndev;
             snprintf(g_snap.dev[g_snap.ndev++], sizeof g_snap.dev[0], "%s", g_kname[i]);
         });
}
static void save_bond(void) {
    bond_put("bond", &L.bond);
    if (L.bond.valid && L.bond.keys.have_ltk) {                    // into the known list (same address: replaced)
        int at = -1;
        for (int i = 0; i < PL_KNOWN && at < 0; i++) if (L.known[i].valid && !memcmp(L.known[i].addr.addr, L.bond.addr.addr, 6)) at = i;
        for (int i = 0; i < PL_KNOWN && at < 0; i++) if (!L.known[i].valid) at = i;
        if (at < 0) {                                                // full: the oldest goes
            memmove(&L.known[0], &L.known[1], sizeof L.known[0] * (PL_KNOWN - 1));
            memmove(g_kname[0], g_kname[1], sizeof g_kname[0] * (PL_KNOWN - 1)); at = PL_KNOWN - 1;
        }
        L.known[at] = L.bond;
        snprintf(g_kname[at], sizeof g_kname[at], "%s", L.name[0] ? L.name : "Puffco");
        put_known();
    }
    phone_pref_save();
}

// merge a poll into the snapshot (a fast poll reads only part)
static void publish(const puffco_state_t *s) {
    double now = phone_now();
    EDIT(
        puffco_state_t *o = &g_snap.st;
        if (s->ok & PF_STATE) {
            if (s->state == PUFFCO_ST_ACTIVE && (!(o->ok & PF_STATE) || o->state != PUFFCO_ST_ACTIVE)) {
                g_snap.active_t0 = now; g_snap.active_len = (o->ok & PF_PROF_TIME) ? o->prof_time_s : 0;
            }
            if (s->state != PUFFCO_ST_ACTIVE) g_snap.active_t0 = 0;
            o->state = s->state;
        }
        if (s->ok & PF_TEMP) o->temp_c = s->temp_c;
        if (s->ok & PF_TARGET) o->target_c = s->target_c;
        if (s->ok & PF_BATTERY) o->battery = s->battery;
        if (s->ok & PF_CHARGE) o->charge = s->charge;
        if (s->ok & PF_PROFILE) o->profile = s->profile;
        if (s->ok & PF_PROF_TEMP) o->prof_temp_c = s->prof_temp_c;
        if (s->ok & PF_PROF_TIME) o->prof_time_s = s->prof_time_s;
        if (s->ok & PF_PROF_NAME) memcpy(o->prof_name, s->prof_name, sizeof o->prof_name);
        if (s->ok & PF_STEALTH) o->stealth = s->stealth;
        if (s->ok & PF_BRIGHT) memcpy(o->bright, s->bright, 4);
        if (s->ok & PF_CHAMBER) o->chamber = s->chamber;
        if (s->ok & PF_DABS) o->dabs = s->dabs;
        if (s->ok & PF_COLOR) memcpy(o->color, s->color, 3);
        if (s->ok & PF_DABS_LEFT) o->dabs_left = s->dabs_left;
        if (s->ok & PF_DPD) o->dabs_per_day = s->dabs_per_day;
        if (s->ok & PF_LANTERN) { memcpy(o->lantern, s->lantern, 3); o->lantern_anim = s->lantern_anim; }
        o->ok |= s->ok);
}

// The Puffco answering nothing on a link the chip still calls up (seen after it went into pairing mode): after a few
// timeouts in a row, drop the link so the reconnect below brings it back, rather than show Connected while dead.
static int g_timeouts;
static void note_result(int r) { if (r == -ETIMEDOUT) g_timeouts++; else if (r == 0) g_timeouts = 0; }

static int check(int r, const char *what) {
    note_result(r);
    if (r == 0) return 0;
    char s[64]; snprintf(s, sizeof s, "%s didn't go through", what); set_status(s);
    phone_log("%s: %d", what, r);
    return r;
}

static void run_cmd(int c) {
    lorax_t *l = &L.lrx;
    snap_t s; pthread_mutex_lock(&g_mx); s = g_snap; pthread_mutex_unlock(&g_mx);
    switch (c) {
    case C_START: if (!check(puffco_mode(l, PUFFCO_MC_HEAT_START), "Start")) set_status("Heating up"); break;
    case C_BOOST: if (!check(puffco_mode(l, PUFFCO_MC_HEAT_BOOST), "Boost")) set_status("Boosted"); break;
    case C_STOP:  if (!check(puffco_mode(l, PUFFCO_MC_HEAT_ABORT), "Stop")) set_status("Stopped"); break;
    case C_PROF0: case C_PROF1: case C_PROF2: case C_PROF3: {
        int p = c - C_PROF0;
        if (!check(puffco_set_profile(l, p), "Profile")) { char m[40]; snprintf(m, sizeof m, "Profile %d selected", p + 1); set_status(m); }
        break;
    }
    case C_STEALTH: {
        int on = !((s.st.ok & PF_STEALTH) && s.st.stealth);
        if (!check(puffco_set_stealth(l, on), "Stealth")) { EDIT(g_snap.st.stealth = on; g_snap.st.ok |= PF_STEALTH); set_status(on ? "Stealth on" : "Stealth off"); }
        break;
    }
    case C_BRT_UP: case C_BRT_DN: {
        uint8_t b[4];
        if (s.st.ok & PF_BRIGHT) memcpy(b, s.st.bright, 4);
        else { uint16_t n = 0; if (lorax_read(l, PATH_BRIGHTNESS, b, 4, &n) || n != 4) memset(b, 200, 4); }
        for (int i = 0; i < 4; i++) {
            int v = b[i] + (c == C_BRT_UP ? 26 : -26);                 // 10% a press
            b[i] = (uint8_t)(v < 13 ? 13 : v > 255 ? 255 : v);
        }
        if (!check(puffco_set_brightness(l, b), "Brightness")) EDIT(memcpy(g_snap.st.bright, b, 4); g_snap.st.ok |= PF_BRIGHT);
        break;
    }
    case C_LANTERN: {
        int on = !s.lantern;
        if (!check(puffco_set_lantern(l, on), "Lantern")) { EDIT(g_snap.lantern = on); set_status(on ? "Lantern on" : "Lantern off"); }
        break;
    }
    case C_LANTERN_COLOR: {
        pthread_mutex_lock(&g_mx); uint8_t rgb[3] = { g_ltrn.rgb[0], g_ltrn.rgb[1], g_ltrn.rgb[2] }, a = g_ltrn.anim; pthread_mutex_unlock(&g_mx);
        if (!check(puffco_set_lantern_color(l, rgb, a), "Lantern color"))
            EDIT(memcpy(g_snap.st.lantern, rgb, 3); g_snap.st.lantern_anim = a; g_snap.st.ok |= PF_LANTERN);
        break;
    }
    case C_POWEROFF: puffco_mode(l, PUFFCO_MC_MASTER_OFF); break;            // the link drops right after
    case C_SAVE: {
        pthread_mutex_lock(&g_mx); int slot = g_save.slot; unsigned what = g_save.what; puffco_profile_t p = g_save.p; pthread_mutex_unlock(&g_mx);
        bool heating = (s.st.ok & PF_STATE) && (s.st.state == PUFFCO_ST_PREHEAT || s.st.state == PUFFCO_ST_ACTIVE);
        int r = heating ? -EBUSY : puffco_write_profile(l, slot, &p, what, (s.st.ok & PF_PROFILE) && s.st.profile == slot);
        phone_log("save profile %d (fields 0x%x): %d", slot + 1, what, r);
        puffco_profile_t q;
        if (puffco_read_profile(l, slot, &q) == 0) EDIT(g_snap.prof[slot] = q);
        EDIT(g_snap.save_err = r; g_snap.save_seq++);
        break;
    }
    }
}

// One app at a time on the PS5's Bluetooth chip (FruitBasket 0.3.7's phone_claim): taken before the chip is opened,
// given back (and the chip closed) when the app lets the Puffco go: Disconnect, Forget, Power off, or a connect that
// failed with no retry coming. Through a drop and its reconnects it stays ours. Exiting or crashing lets it go too.
static bool g_claimed;
static bool bt_claim(void) {
    if (g_claimed) return true;
    int r = phone_claim("bluetooth");
    if (r == 1) {
        char m[80]; snprintf(m, sizeof m, "Bluetooth in use by %.24s: disconnect it there", phone_holder("bluetooth"));
        set_status(m);
        return false;
    }
    if (r < 0) phone_log("bluetooth claim: error, going on without it");   // (never blocks the app)
    g_claimed = r == 0;
    return true;
}
static void bt_release(void) {
    pl_shutdown(&L);
    if (g_claimed) phone_release("bluetooth");
    g_claimed = false;
}

static void *ble_thread(void *arg) {
    (void)arg;
    double retry_at = 0, next_fast = 0, next_full = 0;
    int quick_tries = 0;                                            // fast reconnects left after a drop
    unsigned prof_todo = 0;                                         // slots still to read (bit i)
    int prof_tries[PUFFCO_PROFILES] = { 0 };                        // failed reads in a row, per slot
    bool prof_turn = false;                                         // one profile read after each poll, however long it took
    bool was_up = false, powered_off = false;
    L.status = on_status;
    if (freopen("/data/fruitbasket/apps/puffco/bt.log", "a", stderr)) {   // the Bluetooth steps, for diagnosis
        setvbuf(stderr, NULL, _IOLBF, 0);
        fprintf(stderr, "---- Vice City Vapor " VCV_VERSION " Bluetooth log (built " VCV_BUILT ")\n");
    }
    puffco_yield = cmd_waiting;
    load_bond(); publish_devices(false);
    if (L.bond.valid) { retry_at = phone_now(); quick_tries = 3; }  // reconnect to the paired Puffco on start (the first
                                                                    // try often failed to set up: a few quick ones)
    else set_status("No Puffco paired yet: Pair new Puffco");
    for (;;) {
        int c = pop_cmd();
        double now = phone_now();
        if (c == C_FORGET || (c >= C_FORGET0 && c <= C_FORGET3)) {
            // the n-th paired Puffco (the page lists the valid ones in order), or all of them
            int want = c == C_FORGET ? -1 : c - C_FORGET0, k = -1, n = 0;
            for (int i = 0; i < PL_KNOWN && k < 0; i++) if (L.known[i].valid && n++ == want) k = i;
            char who[40] = "every Puffco";
            bool cur = false;
            if (want >= 0 && k < 0) { set_status("That Puffco is already forgotten"); publish_devices(pl_up(&L)); continue; }
            if (k >= 0) {
                snprintf(who, sizeof who, "%s", g_kname[k]);
                cur = L.bond.valid && !memcmp(L.known[k].addr.addr, L.bond.addr.addr, 6);
                memmove(&L.known[k], &L.known[k + 1], sizeof L.known[0] * (PL_KNOWN - 1 - k)); memset(&L.known[PL_KNOWN - 1], 0, sizeof L.known[0]);
                memmove(g_kname[k], g_kname[k + 1], sizeof g_kname[0] * (PL_KNOWN - 1 - k)); g_kname[PL_KNOWN - 1][0] = 0;
            } else { memset(L.known, 0, sizeof L.known); memset(g_kname, 0, sizeof g_kname); cur = true; }
            if (cur) {
                bt_release(); memset(&L.bond, 0, sizeof L.bond); retry_at = 0; was_up = false;
                EDIT(g_snap.name[0] = 0; g_snap.link = L_IDLE; g_snap.st.ok = 0; memset(g_snap.prof, 0, sizeof g_snap.prof));
            }
            put_known(); save_bond();                                 // (save_bond writes "bond" and the file)
            publish_devices(pl_up(&L));
            char m[80]; snprintf(m, sizeof m, "Forgot %.40s. Use again: Pair new Puffco", who);
            set_status(m);
        } else if (c == C_PAIR && pl_up(&L)) {                      // Pair new Puffco while one is connected: let it go first
            pl_disconnect(&L); retry_at = 0; was_up = false;
            EDIT(g_snap.link = L_IDLE; g_snap.active_t0 = 0); publish_devices(false);
            push_cmd(C_PAIR); continue;
        } else if (c == C_DISCONNECT) {
            bt_release(); retry_at = 0; was_up = false;
            EDIT(g_snap.link = L_IDLE); set_status("Disconnected"); publish_devices(false);
        } else if (!pl_up(&L) || g_timeouts >= 3) {
            if (g_timeouts >= 3) {
                phone_log("the Puffco stopped answering (%d timeouts): reconnecting", g_timeouts);
                pl_stalled(&L); pl_disconnect(&L);
            }
            g_timeouts = 0;
            if (was_up) {                                           // dropped: out of range, powered off...
                was_up = false;
                EDIT(g_snap.link = L_IDLE; g_snap.active_t0 = 0);
                publish_devices(false);
                if (powered_off) { bt_release(); set_status("Powered off"); retry_at = 0; }
                else { set_status("Lost the Puffco, reconnecting"); retry_at = now + 2; quick_tries = 3; }
                powered_off = false;
            }
            if ((c == C_CONNECT || c == C_PAIR || (retry_at && now >= retry_at)) && !bt_claim()) {
                retry_at = 0; drop_queued_connects();                 // another app has the chip: Connect when it's free
                EDIT(g_snap.link = L_IDLE);
            } else if (c == C_CONNECT || c == C_PAIR || (retry_at && now >= retry_at)) {
                retry_at = 0;
                L.allow_new = c == C_PAIR;                          // only Pair new Puffco pairs one this PS5 doesn't know
                if (c == C_PAIR) set_status("Looking for a Puffco in pairing mode...");
                int r = pl_connect(&L);
                L.allow_new = false;
                drop_queued_connects();
                if (r == PL_OK) {
                    quick_tries = 0;
                    if (L.bond_changed) save_bond();
                    publish_devices(true);
                    was_up = true; next_fast = next_full = 0; prof_todo = (1u << PUFFCO_PROFILES) - 1; memset(prof_tries, 0, sizeof prof_tries);
                    EDIT(snprintf(g_snap.name, sizeof g_snap.name, "%s", L.name); g_snap.link = L_ONLINE; g_snap.st.ok = 0;
                         g_snap.active_t0 = 0);
                    set_status("Connected");
                } else {
                    EDIT(g_snap.link = L_IDLE);
                    if (r == PL_E_NOTFOUND) {
                        extern int pl_last_scan_devices;
                        char m[64];
                        if (pl_last_scan_devices == 0) snprintf(m, sizeof m, "Bluetooth heard no devices at all");
                        else snprintf(m, sizeof m, "No Puffco among %d devices. Wake it, retry", pl_last_scan_devices);
                        set_status(m);
                    } else set_status(pl_error_text(r));
                    // a paired Puffco that's just out of reach: keep trying quietly
                    if (L.bond.valid && r == PL_E_CONNECT) {
                        retry_at = phone_now() + (quick_tries > 0 ? 3 : 15);   // right after a drop: try again soon
                        if (quick_tries > 0) { quick_tries--; set_status("Lost the Puffco, reconnecting"); }
                    }
                    if (!retry_at) bt_release();                      // no retry coming: give the chip back
                }
            }
        } else {
            if (c == C_RELOAD_PROFILES) prof_todo = (1u << PUFFCO_PROFILES) - 1;
            else if (c != C_NONE && c != C_CONNECT) {
                if (c == C_POWEROFF) powered_off = true;
                run_cmd(c);
                next_fast = 0;
                if ((c >= C_PROF0 && c <= C_PROF3) || c == C_SAVE) next_full = 0;
            }
            if (pl_up(&L) && prof_todo && (now < next_fast || prof_turn)) {
                prof_turn = false;                                  // the saved profiles, one per pass, between polls
                int i = __builtin_ctz(prof_todo); puffco_profile_t q;
                int r = puffco_read_profile(&L.lrx, i, &q);
                note_result(q.ok ? 0 : r);
                if (r == 0) EDIT(g_snap.prof[i] = q);
                if (r == 0 && q.ok != (HP_NAME | HP_TEMP | HP_TIME | HP_VAPOR | HP_COLOR)) fprintf(stderr, "[app] profile %d: read only part of it (0x%x)\n", i + 1, q.ok);
                if (r == 0 || r == -ENOTCONN) prof_tries[i] = 0;
                if (r == 0) prof_todo &= ~(1u << i);
                else if (r != -ENOTCONN) {                          // a timeout most likely: again later, a few times
                    fprintf(stderr, "[app] profile %d: read failed (%d), try %d\n", i + 1, r, prof_tries[i] + 1);
                    if (++prof_tries[i] >= 5) { prof_todo &= ~(1u << i); prof_tries[i] = 0; }
                    next_fast = 0;                                  // a poll first, then the next try
                }
            }
            if (pl_up(&L) && now >= next_fast) {
                puffco_state_t s; memset(&s, 0, sizeof s);
                bool full = now >= next_full;
                int r = puffco_read_state(&L.lrx, &s, full);
                if (s.ok) publish(&s);
                note_result(s.ok && r == -ETIMEDOUT ? 0 : r);       // (some answers came: it's alive)
                if (r == -EINTR) continue;                          // a press is waiting: its command first, the poll after
                double end = phone_now();                           // (a poll can take over a second on a slow link)
                next_fast = end + (g_shown ? 1.0 : 5.0);
                if (full) next_full = end + (g_shown ? 10.0 : 30.0);
                prof_turn = true;
            }
        }
        usleep(50 * 1000);
    }
    return NULL;
}

// ---- main thread ----------------------------------------------------------------------------------------------
static unsigned g_seen = ~0u;
static double g_off_armed;
static double g_forget_armed; static int g_forget_which;    // Paired Puffcos: the first press asks (row n, or -1: all)

static const char *state_text(int s);
static void start_tick(double now);

static char g_tlast[PHONE_TEXTS][64];
static void text_if_changed(int i, const char *s) {          // texts that change at the tick rate: send only news
    char (*last)[64] = g_tlast;
    if (!strncmp(last[i], s, sizeof last[i] - 1)) return;
    snprintf(last[i], sizeof last[i], "%s", s); phone_text(i, s);
}

// The heat screen (layout.py: the dial picture, TEXT(0) big in its middle, TEXT(9) under it, TEXT(4) above it).
// The Puffco is polled about once a second; the shown temperature eases toward each reading so the arc moves smoothly.
static struct {
    int mode, was_heating; double t0, tlast, done_until, next_frame;
    float shown_f, start_f;
    bool fresh, pending;                 // fresh: encode every block; pending: a frame the host hasn't taken yet
} D = { .mode = -1, .fresh = true };
static uint8_t g_rgba[DIAL_N * DIAL_N * 4];     // (the colour page's wheel is drawn here too: never both on screen)
static uint8_t g_bc7[DIAL_BC7];
static uint32_t g_prev[DIAL_N * DIAL_N];

static void dial_tick(double now, const snap_t *s, bool on, unsigned ok) {
    const puffco_state_t *st = &s->st;
    double dt = now - D.tlast; D.tlast = now; if (dt < 0 || dt > 0.5) dt = 0.5;
    float temp_f = (ok & PF_TEMP) && st->temp_c > 1 ? c_to_f(st->temp_c) : 0;
    if (!temp_f) D.shown_f = 0;
    else if (D.shown_f <= 0) D.shown_f = temp_f;
    else D.shown_f += (temp_f - D.shown_f) * (float)fmin(1.0, dt * 2.5);
    int state = (ok & PF_STATE) ? st->state : -1;
    bool heating = state == PUFFCO_ST_PREHEAT || state == PUFFCO_ST_ACTIVE;
    if (D.was_heating && !heating && on) D.done_until = now + 4;      // a cycle just ended (or was stopped): DONE
    D.was_heating = heating;
    int mode = !on ? DIAL_OFFLINE : state == PUFFCO_ST_PREHEAT ? DIAL_PREHEAT : state == PUFFCO_ST_ACTIVE ? DIAL_ACTIVE
             : state == PUFFCO_ST_FADE || now < D.done_until ? DIAL_DONE : DIAL_IDLE;
    if (mode != D.mode) {
        if (mode == DIAL_PREHEAT) D.start_f = D.shown_f > 0 ? D.shown_f : 70;
        bool resting = (mode == DIAL_IDLE || mode == DIAL_OFFLINE) && (D.mode == DIAL_IDLE || D.mode == DIAL_OFFLINE);
        D.mode = mode; if (!resting) D.t0 = now;                 // the device stays put between offline and idle
    }
    float target_f = (ok & PF_TARGET) && st->target_c > 1 ? c_to_f(st->target_c)
                   : (ok & PF_PROF_TEMP) && st->prof_temp_c > 1 ? c_to_f(st->prof_temp_c) : 0;
    dial_state_t d = { .mode = mode, .since = (float)(now - D.t0) };
    if (target_f > D.start_f + 5) d.heat_frac = (D.shown_f - D.start_f) / (target_f - D.start_f);
    d.left_frac = 1;
    if (s->active_t0 && s->active_len > 0) d.left_frac = 1 - (float)((now - s->active_t0) / s->active_len);
    if (d.left_frac < 0) d.left_frac = 0;
    if (ok & PF_COLOR) memcpy(d.rgb, st->color, 3);
    else { d.rgb[0] = 235; d.rgb[1] = 235; d.rgb[2] = 240; }            // not read yet: white

    char big[24], sub[48];
    if (mode == DIAL_OFFLINE || mode == DIAL_IDLE) { big[0] = sub[0] = 0; }   // the Peak Pro's picture says it
    else if (mode == DIAL_DONE) { snprintf(big, sizeof big, "DONE"); sub[0] = 0; }
    else {
        if (D.shown_f > 0) snprintf(big, sizeof big, "%.0f°", D.shown_f); else snprintf(big, sizeof big, "--");
        if (mode == DIAL_PREHEAT) snprintf(sub, sizeof sub, "WARMING UP");
        else if (mode == DIAL_ACTIVE) {
            if (s->active_t0 && s->active_len > 0) {
                int left = (int)(s->active_len - (now - s->active_t0) + 0.5); if (left < 0) left = 0;
                snprintf(sub, sizeof sub, "%d:%02d LEFT", left / 60, left % 60);
            } else snprintf(sub, sizeof sub, "READY");
        } else if (state == PUFFCO_ST_IDLE) snprintf(sub, sizeof sub, "READY TO RIP");
        else if (state < 0) sub[0] = 0;
        else { const char *t = state_text(state); int i = 0; for (; t[i] && i < 40; i++) sub[i] = (char)(t[i] >= 'a' && t[i] <= 'z' ? t[i] - 32 : t[i]); sub[i] = 0; }
    }
    extern int g_page;
    if (g_page == PG_HOME) { text_if_changed(0, big[0] ? big : " "); text_if_changed(9, sub[0] ? sub : " "); }

    // the picture: only while its page is on screen, at up to 30 fps
    if (!phone_live_picture_supported() || !phone_live_picture_visible()) { D.fresh = true; D.pending = false; return; }
    // presses first: no new frame for 0.4 s after one (a frame is 64 KB through phoned to the game, and presses took
    // 1.4-2.4 s to answer while frames went at 30 fps, PS5 test 2026-12-16); 20 fps while it heats, 2 otherwise
    extern double g_last_press;
    if (now - g_last_press < 0.4) return;
    bool moving = mode == DIAL_PREHEAT || mode == DIAL_ACTIVE || d.since < 1.5;   // (a change fades in)
    if (now >= D.next_frame) {
        D.next_frame = now + (moving ? 1.0 / 20 : 0.5);
        if (D.fresh) { memset(g_prev, 0xff, sizeof g_prev); D.fresh = false; }   // no colour matches: all blocks redone
        dial_render(g_rgba, &d, now);
        if (dial_bc7(g_rgba, g_bc7, g_prev)) D.pending = true;
    }
    if (D.pending && phone_picture(PIC_DIAL, g_bc7, sizeof g_bc7) == 0) D.pending = false;
}

static const char *state_text(int s) {
    switch (s) {
    case PUFFCO_ST_MASTER_OFF: return "Off";
    case PUFFCO_ST_SLEEP: return "Asleep";
    case PUFFCO_ST_IDLE: return "Ready";
    case PUFFCO_ST_TEMP_SELECT: return "Choosing a profile";
    case PUFFCO_ST_PREHEAT: return "Heating up";
    case PUFFCO_ST_ACTIVE: return "Ready to dab";
    case PUFFCO_ST_FADE: return "Finishing";
    case 10: return "Showing version";
    case 11: return "Showing battery";
    case PUFFCO_ST_BLE_BONDING: return "Pairing mode";
    default: return "--";
    }
}

// ---- the Profiles tab: the list of the 4 profiles, and one profile's editor ------------------------------------------
static const struct { const char *name; uint8_t rgb[3]; } PALETTE[] = {
    { "Red", { 255, 0, 0 } }, { "Orange", { 255, 100, 0 } }, { "Yellow", { 255, 200, 0 } }, { "Green", { 0, 255, 60 } },
    { "Teal", { 0, 255, 200 } }, { "Blue", { 0, 80, 255 } }, { "Purple", { 180, 0, 255 } }, { "Pink", { 255, 0, 150 } },
    { "White", { 255, 255, 255 } } };
#define NPAL ((int)(sizeof PALETTE / sizeof PALETTE[0]))
static const char *VAPOR[4] = { "Smooth", "Bold", "Intense", "Extreme" };   // intn 0, 0.5, 1, 1.5
static int vapor_ix(float v) { int i = (int)(v * 2 + 0.5f); return i < 0 ? 0 : i > 3 ? 3 : i; }
enum { E_USE, E_NAME, E_TEMP, E_HOTTER, E_COOLER, E_TIME, E_LONGER, E_SHORTER, E_VAPOR, E_COLOR, E_SAVE, E_BACK, E_ROWS };

static struct {
    int open, slot;                 // open: editing prof[slot]
    puffco_profile_t p;             // the edit (starts as the device's)
    unsigned changed;               // HP_* the edit changed
    uint8_t orig_rgb[3];            // the profile's colour on the Puffco (HP_COLOR changed: the edit's differs)
    int kb;                         // the row whose keyboard is open, or -1
    int saving, save_seq;           // a Save on its way (the worker's save_seq to wait for)
    char note[64];                  // the Save row's second line
} E = { .kb = -1 };
static bool g_lists;
static uint8_t g_dot_rgb[4][3]; static bool g_dot_sent[4];
static uint8_t g_dot_bc7[DIAL_DOT_BC7];

static void color_name(const uint8_t rgb[3], char *out, size_t n) {
    for (int i = 0; i < NPAL; i++) if (!memcmp(PALETTE[i].rgb, rgb, 3)) { snprintf(out, n, "%s", PALETTE[i].name); return; }
    snprintf(out, n, "#%02X%02X%02X", rgb[0], rgb[1], rgb[2]);
}
static void dot(int slot, const uint8_t rgb[3]) {             // a list icon in this colour (sent when it changes)
    if (g_dot_sent[slot] && !memcmp(g_dot_rgb[slot], rgb, 3)) return;
    dial_dot_bc7(rgb, g_dot_bc7);
    if (phone_picture(PIC_DOT0 + slot, g_dot_bc7, sizeof g_dot_bc7) == 0) { memcpy(g_dot_rgb[slot], rgb, 3); g_dot_sent[slot] = true; }
}
static void prof_line(const puffco_profile_t *p, char *out, size_t n) {   // "485°F · 0:45 · Extreme"
    char t[16] = "", d[16] = "", v[16] = "";
    if (p->ok & HP_TEMP) snprintf(t, sizeof t, "%.0f°F", c_to_f(p->temp_c));
    if (p->ok & HP_TIME) snprintf(d, sizeof d, " · %d:%02d", (int)(p->time_s + 0.5f) / 60, (int)(p->time_s + 0.5f) % 60);
    if (p->ok & HP_VAPOR) snprintf(v, sizeof v, " · %s", VAPOR[vapor_ix(p->vapor)]);
    snprintf(out, n, "%s%s%s", t, d, v);
}

static void devices_values(const snap_t *s) {        // Paired Puffcos: INT(0) how many rows, TEXT(0) (1) (4) (5) their names
    static const int TX[4] = { 0, 1, 4, 5 };              // layout.py PLAIN_TEXTS
    phone_int(0, s->ndev);
    for (int i = 0; i < 4; i++) {
        char t[64];
        if (i >= s->ndev) snprintf(t, sizeof t, " ");
        else snprintf(t, sizeof t, "%.31s%s", s->dev[i], i == s->dev_on ? "  (connected)" : "");
        text_if_changed(TX[i], t);
    }
}

static void plain_profiles(const snap_t *s, bool on) {     // lists off: Profiles' plain rows, TEXT(0..3) "Name · 485°F"
    int sel = on && (s->st.ok & PF_PROFILE) ? s->st.profile : -1;
    for (int i = 0; i < PUFFCO_PROFILES && i < 4; i++) {
        const puffco_profile_t *p = &s->prof[i]; char t[160], sub[128];
        if (!on) snprintf(t, sizeof t, "--");
        else if (!p->ok) snprintf(t, sizeof t, "Reading...");
        else {
            sub[0] = 0; if (p->ok & HP_TEMP) snprintf(sub, sizeof sub, "%.0f°F", c_to_f(p->temp_c));
            snprintf(t, sizeof t, "%s%.24s  %s", i == sel ? "> " : "", p->name[0] ? p->name : "Profile", sub);
        }
        static const int TX[4] = { 0, 1, 4, 5 };              // layout.py PLAIN_TEXTS
        text_if_changed(TX[i], t);
    }
}

static void list_refresh(const snap_t *s) {
    if (!g_lists) return;
    bool on = s->link == L_ONLINE;
    int sel = on && (s->st.ok & PF_PROFILE) ? s->st.profile : -1;
    char t[96], sub[128];
    if (!on) { E.open = 0; phone_list_count(0, 0); return; }
    if (!E.open) {
        int n = 0;
        for (int i = 0; i < PUFFCO_PROFILES; i++) {
            const puffco_profile_t *p = &s->prof[i];
            if (!p->ok) { phone_list_row(0, i, 1 + i, "Reading...", " "); n = i + 1; continue; }
            snprintf(t, sizeof t, "%s%s", p->name[0] ? p->name : "Profile", i == sel ? "  (selected)" : "");
            prof_line(p, sub, sizeof sub);
            phone_list_row(0, i, 1 + i, t, sub);
            if (p->ok & HP_COLOR) dot(i, p->rgb);
            n = i + 1;
        }
        phone_list_count(0, n);
        return;
    }
    puffco_profile_t *p = &E.p; int k = 1 + E.slot;
    char c[24]; color_name(p->rgb, c, sizeof c);
    bool heating = (s->st.ok & PF_STATE) && (s->st.state == PUFFCO_ST_PREHEAT || s->st.state == PUFFCO_ST_ACTIVE);
    snprintf(t, sizeof t, "%s", E.slot == sel ? "Selected" : "Use this profile");
    snprintf(sub, sizeof sub, "Editing %s, profile %d of 4", s->prof[E.slot].name[0] ? s->prof[E.slot].name : "it", E.slot + 1);
    phone_list_row(0, E_USE, 0, t, sub);
    snprintf(sub, sizeof sub, "%s · X to type a new one", p->name);
    phone_list_row(0, E_NAME, 0, "Name", sub);
    snprintf(sub, sizeof sub, "%.0f°F · X to type it", c_to_f(p->temp_c));
    phone_list_row(0, E_TEMP, 0, "Temperature", sub);
    phone_list_row(0, E_HOTTER, 0, "Hotter", "+5°F");
    phone_list_row(0, E_COOLER, 0, "Cooler", "-5°F");
    int secs = (int)(p->time_s + 0.5f);
    snprintf(sub, sizeof sub, "%d:%02d · X to type it", secs / 60, secs % 60);
    phone_list_row(0, E_TIME, 0, "Duration", sub);
    phone_list_row(0, E_LONGER, 0, "Longer", "+5 seconds");
    phone_list_row(0, E_SHORTER, 0, "Shorter", "-5 seconds");
    if (p->ok & HP_VAPOR) snprintf(sub, sizeof sub, "%s · X for the next", VAPOR[vapor_ix(p->vapor)]);
    else snprintf(sub, sizeof sub, "This Puffco's firmware has none");
    phone_list_row(0, E_VAPOR, 0, "Vapor control", sub);
    if (p->ok & HP_COLOR) snprintf(sub, sizeof sub, "%s · X to pick a color", c);
    else snprintf(sub, sizeof sub, "Couldn't read this profile's color");
    phone_list_row(0, E_COLOR, k, "Color", sub);
    int nchg = __builtin_popcount(E.changed);
    if (E.note[0]) snprintf(sub, sizeof sub, "%s", E.note);
    else if (heating && nchg) snprintf(sub, sizeof sub, "Stop the heat cycle first");
    else if (nchg) snprintf(sub, sizeof sub, "%d change%s to send to the Puffco", nchg, nchg == 1 ? "" : "s");
    else snprintf(sub, sizeof sub, "No changes yet");
    phone_list_row(0, E_SAVE, 0, "Save", sub);
    phone_list_row(0, E_BACK, 0, "Back", E.changed ? "Leave without saving" : "To your profiles");
    phone_list_count(0, E_ROWS);
    if (p->ok & HP_COLOR) dot(E.slot, p->rgb);
}

static void edit_open(const snap_t *s, int slot) {
    if (!s->prof[slot].ok) return;
    E.open = 1; E.slot = slot; E.p = s->prof[slot]; E.changed = 0; E.kb = -1; E.saving = 0; E.note[0] = 0;
    memcpy(E.orig_rgb, E.p.rgb, 3);
    phone_list_focus(0, E_USE);
}
static void edit_close(int slot) { E.open = 0; E.kb = -1; g_dot_sent[slot] = false; phone_list_focus(0, slot); }

static void set_changed(unsigned bit, bool differs) { if (differs) E.changed |= bit; else E.changed &= ~bit; E.note[0] = 0; }
static void edit_temp_f(const snap_t *s, float f) {
    if (f < PUFFCO_TEMP_MIN_F) f = PUFFCO_TEMP_MIN_F;
    if (f > PUFFCO_TEMP_MAX_F) f = PUFFCO_TEMP_MAX_F;
    E.p.temp_c = (f - 32) / 1.8f;
    set_changed(HP_TEMP, (int)(c_to_f(s->prof[E.slot].temp_c) + 0.5f) != (int)(f + 0.5f));
}
static void edit_time(const snap_t *s, float t) {
    if (t < PUFFCO_TIME_MIN_S) t = PUFFCO_TIME_MIN_S;
    if (t > PUFFCO_TIME_MAX_S) t = PUFFCO_TIME_MAX_S;
    E.p.time_s = t;
    set_changed(HP_TIME, (int)(s->prof[E.slot].time_s + 0.5f) != (int)(t + 0.5f));
}

// ---- pictures the Color page and Metrics share: PIC_WHEEL0..3, 128 x 128 quarters of a 256 x 256 drawing ----------
static uint8_t g_quarter[4][DIAL_DOT_BC7];
static unsigned g_qpend;                           // quarters still to send (bit q)
static void quarters_set(int n) { for (int q = 0; q < n; q++) dial_bc7_quarter(g_rgba, q, g_quarter[q]); g_qpend = (1u << n) - 1; }
static void quarters_tick(void) {
    for (int q = 0; q < 4; q++)
        if ((g_qpend >> q & 1) && phone_picture(PIC_WHEEL0 + q, g_quarter[q], sizeof g_quarter[q]) == 0) g_qpend &= ~(1u << q);
}

// ---- the Color page (layout.py 'color', PAGE_COLOR): a profile's or the lantern's colour on a wheel ---------------
// Hue and Brightness rows (D-pad Left / Right), Presets (PALETTE), Save, Cancel or Circle. A profile's Save goes into
// the editor's edit, then the editor's Save; the lantern's is written at once. The wheel is drawn by dial_wheel.
int g_page;                                        // the page on screen (PHONE_EV_PAGE)
enum { K_PROFILE, K_LANTERN };
static struct {
    int open, target;                              // editing E.p's colour (K_PROFILE) or the lantern's
    float h, s, v;                                 // hue (degrees), saturation, brightness (0..1)
    int preset;                                    // Presets' place in PALETTE
    bool dirty;                                    // redraw the wheel
    uint8_t anim;                                  // the lantern's animation, kept as it was
} K;

static void color_rgb(uint8_t rgb[3]) { dial_hsv_rgb(K.h, K.s, K.v, rgb); }
static void color_open(int target, const uint8_t rgb[3]) {
    dial_rgb_hsv(rgb, &K.h, &K.s, &K.v);
    if (K.v < 0.05f) K.v = 1;
    K.preset = -1;
    for (int i = 0; i < NPAL; i++) if (!memcmp(PALETTE[i].rgb, rgb, 3)) K.preset = i;
    K.open = 1; K.target = target; K.dirty = true;
    phone_page(PAGE_COLOR);
}
static void color_texts(void) {                    // the page's labels (over the other pages' texts while it's up)
    char b[48]; int i = 0;
    const char *n = K.target == K_LANTERN ? "Lantern" : E.p.name[0] ? E.p.name : "Profile";
    for (; n[i] && i < 40; i++) b[i] = (char)(n[i] >= 'a' && n[i] <= 'z' ? n[i] - 32 : n[i]);
    b[i] = 0; phone_text(1, b);
    snprintf(b, sizeof b, "%d°", (int)(K.h + 0.5f) % 360); phone_text(6, b);
    snprintf(b, sizeof b, "%d%%", (int)(K.v * 100 + 0.5f)); phone_text(5, b);
}
static void color_tick(void) {
    if (!K.open || g_page != PAGE_COLOR || !K.dirty) return;
    uint8_t rgb[3]; color_rgb(rgb);
    dial_wheel(g_rgba, K.h, K.s, rgb);
    quarters_set(4); K.dirty = false;
}
static void color_close(void) { K.open = 0; phone_page(K.target == K_LANTERN ? PG_LIGHTING : PG_PROFILES); }
static void edit_row(const snap_t *s, int row);
static void color_event(int base, int dir) {        // a press on the Color page: base = its EV_PUFFCO_*, dir -1 / +1
    int rep = phone_repeat(); float fast = rep > 8 ? 4 : rep > 3 ? 2 : 1;
    switch (base) {
    case EV_PUFFCO_HUE: K.h = fmodf(K.h + dir * 5 * fast + 360, 360); if (K.s < 0.05f) K.s = 1; break;   // (off White: a colour)
    case EV_PUFFCO_BRI: K.v = fminf(1, fmaxf(0.05f, K.v + dir * 0.05f * fast)); break;
    case EV_PUFFCO_PRESET:
        K.preset = K.preset < 0 ? (dir > 0 ? 0 : NPAL - 1) : (K.preset + dir + NPAL) % NPAL;
        dial_rgb_hsv(PALETTE[K.preset].rgb, &K.h, &K.s, &K.v);
        break;
    case EV_PUFFCO_COLOR_SAVE: {
        static snap_t s; pthread_mutex_lock(&g_mx); s = g_snap; pthread_mutex_unlock(&g_mx);
        if (K.target == K_LANTERN) {
            pthread_mutex_lock(&g_mx); color_rgb(g_ltrn.rgb); g_ltrn.anim = K.anim; pthread_mutex_unlock(&g_mx);
            push_cmd(C_LANTERN_COLOR); color_close();
        } else {
            color_rgb(E.p.rgb);
            set_changed(HP_COLOR, memcmp(E.p.rgb, E.orig_rgb, 3) != 0);
            color_close();
            if (s.link == L_ONLINE && E.open) { edit_row(&s, E_SAVE); phone_list_focus(0, E_SAVE); }
        }
        g_seen = ~0u;
        return;
    }
    case EV_PUFFCO_COLOR_CANCEL: color_close(); g_seen = ~0u; return;
    default: return;
    }
    K.dirty = true;
    color_texts();
}

static void edit_row(const snap_t *s, int row) {
    puffco_profile_t *p = &E.p; char b[32];
    bool heating = (s->st.ok & PF_STATE) && (s->st.state == PUFFCO_ST_PREHEAT || s->st.state == PUFFCO_ST_ACTIVE);
    switch (row) {
    case E_USE: push_cmd(C_PROF0 + E.slot); break;
    case E_NAME:
        if (phone_text_input("Profile name", p->name, PUFFCO_NAME_MAX) == 0) E.kb = E_NAME;
        else snprintf(E.note, sizeof E.note, "The keyboard isn't available here");
        break;
    case E_TEMP:
        snprintf(b, sizeof b, "%.0f", c_to_f(p->temp_c));
        if (phone_text_input("Temperature, 400 to 644 °F", b, 3) == 0) E.kb = E_TEMP;
        else snprintf(E.note, sizeof E.note, "The keyboard isn't available: use Hotter / Cooler");
        break;
    case E_HOTTER: case E_COOLER: {
        float f = (float)(int)(c_to_f(p->temp_c) + 0.5f) + (row == E_HOTTER ? 5 : -5);
        edit_temp_f(s, f); break;
    }
    case E_TIME:
        snprintf(b, sizeof b, "%d:%02d", (int)(p->time_s + 0.5f) / 60, (int)(p->time_s + 0.5f) % 60);
        if (phone_text_input("Duration (m:ss or seconds)", b, 5) == 0) E.kb = E_TIME;
        else snprintf(E.note, sizeof E.note, "The keyboard isn't available: use Longer / Shorter");
        break;
    case E_LONGER: case E_SHORTER: edit_time(s, (float)(int)(p->time_s + 0.5f) + (row == E_LONGER ? 5 : -5)); break;
    case E_VAPOR:
        if (!(p->ok & HP_VAPOR)) break;
        p->vapor = (float)((vapor_ix(p->vapor) + 1) % 4) / 2;
        set_changed(HP_VAPOR, vapor_ix(p->vapor) != vapor_ix(s->prof[E.slot].vapor));
        break;
    case E_COLOR: if (p->ok & HP_COLOR) color_open(K_PROFILE, p->rgb); break;
    case E_SAVE:
        if (!E.changed) { snprintf(E.note, sizeof E.note, "No changes to save"); break; }
        if (heating) { snprintf(E.note, sizeof E.note, "Stop the heat cycle first"); break; }
        if (E.saving) break;
        pthread_mutex_lock(&g_mx); g_save.slot = E.slot; g_save.what = E.changed; g_save.p = E.p; pthread_mutex_unlock(&g_mx);
        E.saving = 1; E.save_seq = s->save_seq + 1; snprintf(E.note, sizeof E.note, "Saving to the Puffco...");
        push_cmd(C_SAVE);
        break;
    case E_BACK: edit_close(E.slot); break;
    }
}

static void edit_keyboard(const snap_t *s) {
    char out[64]; int r = phone_text_input_result(out, sizeof out), row = E.kb;
    E.kb = -1;
    if (r != PHONE_TEXT_OK || !E.open) return;
    if (row == E_NAME) {
        size_t n = strlen(out); while (n && out[n - 1] == ' ') out[--n] = 0;
        char *t = out; while (*t == ' ') t++;
        if (!*t) { snprintf(E.note, sizeof E.note, "A name can't be empty"); return; }
        for (char *c = t; *c; c++) if (*c == '~') *c = '-';          // '~' starts the phone's text codes
        snprintf(E.p.name, sizeof E.p.name, "%.*s", PUFFCO_NAME_MAX, t);
        set_changed(HP_NAME, strcmp(E.p.name, s->prof[E.slot].name) != 0);
    } else if (row == E_TEMP) {
        char *end; double f = strtod(out, &end);
        if (end == out || f < PUFFCO_TEMP_MIN_F || f > PUFFCO_TEMP_MAX_F) { snprintf(E.note, sizeof E.note, "Pick %d to %d°F", PUFFCO_TEMP_MIN_F, PUFFCO_TEMP_MAX_F); return; }
        edit_temp_f(s, (float)f);
    } else if (row == E_TIME) {
        int m = 0, sec = 0; char extra;
        if (sscanf(out, "%d:%d%c", &m, &sec, &extra) == 2) sec += 60 * m;
        else if (sscanf(out, "%d%c", &sec, &extra) != 1) sec = -1;
        if (sec < PUFFCO_TIME_MIN_S || sec > PUFFCO_TIME_MAX_S) { snprintf(E.note, sizeof E.note, "Pick 0:05 to 3:00"); return; }
        edit_time(s, (float)sec);
    }
}

static void snap_copy(snap_t *s) { pthread_mutex_lock(&g_mx); *s = g_snap; pthread_mutex_unlock(&g_mx); }
static void fmt_count(char *b, size_t n, unsigned x) { if (x >= 1000) snprintf(b, n, "%u,%03u", x / 1000, x % 1000); else snprintf(b, n, "%u", x); }

// ---- Metrics: dabs a day, from the odometer on the days the app sees the Puffco (the Puffco app's come from its cloud) --
// The settings keep "hist": up to HMAX "day:odometer" pairs (day = days since 1970, local time), oldest first, and
// "best": the longest streak seen. A day's dabs = its last odometer reading minus the one of the day before it that
// has one (days between them that the app didn't see count as none).
#define HMAX 60
static struct { int day; unsigned odo; } H[HMAX]; static int g_hn; static bool g_hloaded, g_chart_dirty = true;
static int today(void) {
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    int y = tm.tm_year + 1900, m = tm.tm_mon + 1, d = tm.tm_mday;           // days from civil (H. Hinnant's)
    y -= m <= 2; int era = (y >= 0 ? y : y - 399) / 400; unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int)doe - 719468;
}
static void hist_load(void) {
    char b[1024]; phone_pref_text("hist", b, sizeof b, ""); g_hn = 0;
    for (char *p = b; *p && g_hn < HMAX; ) {
        int d; unsigned o; int n = 0;
        if (sscanf(p, "%d:%u%n", &d, &o, &n) != 2) break;
        H[g_hn].day = d; H[g_hn].odo = o; g_hn++; p += n; if (*p == ',') p++;
    }
    g_hloaded = true;
}
static void hist_note(unsigned odo) {               // the odometer now: today's entry (a new day: a new one)
    if (!g_hloaded) hist_load();
    int d = today();
    if (g_hn && H[g_hn - 1].day == d) { if (H[g_hn - 1].odo == odo) return; H[g_hn - 1].odo = odo; }
    else {
        if (g_hn == HMAX) { memmove(H, H + 1, sizeof H[0] * (HMAX - 1)); g_hn--; }
        H[g_hn].day = d; H[g_hn].odo = odo; g_hn++;
    }
    char b[1024]; size_t n = 0; b[0] = 0;
    for (int i = 0; i < g_hn && n < sizeof b - 24; i++) n += (size_t)snprintf(b + n, sizeof b - n, "%s%d:%u", i ? "," : "", H[i].day, H[i].odo);
    phone_pref_set_text("hist", b); phone_pref_save();
    g_chart_dirty = true;
}
static int day_dabs(int d) {                       // dabs on day d (0: none, or not seen)
    for (int i = g_hn - 1; i > 0; i--) if (H[i].day == d) return H[i].odo > H[i - 1].odo ? (int)(H[i].odo - H[i - 1].odo) : 0;
    return 0;
}
static void metrics_values(const snap_t *s, unsigned ok) {
    if (!g_hloaded) hist_load();
    char b[48]; int d = today();
    if (ok & PF_DABS) fmt_count(b, sizeof b, s->st.dabs);
    else if (g_hn) fmt_count(b, sizeof b, H[g_hn - 1].odo);
    else snprintf(b, sizeof b, "--");
    phone_text(0, b);
    float avg = 0;
    if (ok & PF_DPD) avg = s->st.dabs_per_day;
    else { int n = 0, t = 0; for (int k = 0; k < 14; k++) { int v = day_dabs(d - k); t += v; n += v > 0; } avg = n ? (float)t / 14 : 0; }
    if (avg > 0) snprintf(b, sizeof b, "%.1f", avg); else snprintf(b, sizeof b, "--");
    phone_text(9, b);
    snprintf(b, sizeof b, "%d", day_dabs(d)); phone_text(6, g_hn ? b : "--");
    int streak = 0; for (int k = day_dabs(d) > 0 ? 0 : 1; day_dabs(d - k) > 0; k++) streak++;   // (today may not have one yet)
    int best = phone_pref_int("best", 0);
    if (streak > best) { best = streak; phone_pref_set_int("best", best); phone_pref_save(); }
    snprintf(b, sizeof b, "%d DAY%s", streak, streak == 1 ? "" : "S"); phone_text(7, b);
    snprintf(b, sizeof b, "%d DAY%s", best, best == 1 ? "" : "S"); phone_text(1, b);
    if (g_chart_dirty) {
        int v[14]; for (int k = 0; k < 14; k++) v[k] = day_dabs(d - 13 + k);
        dial_chart(g_rgba, v, 14, avg);
        quarters_set(2); g_chart_dirty = false;
    }
}

// ---- Home and Lighting ----------------------------------------------------------------------------------------------
static const struct { uint8_t id; const char *name; } ANIMS[] = {
    { PUFFCO_ANIM_STATIC, "Static" }, { PUFFCO_ANIM_BREATHING, "Breathing" }, { PUFFCO_ANIM_RISING, "Rising" },
    { PUFFCO_ANIM_CIRCLING, "Circling" }, { PUFFCO_ANIM_CIRCLING_SLOW, "Circling slow" } };
#define NANIM ((int)(sizeof ANIMS / sizeof ANIMS[0]))
static int anim_ix(uint8_t id) { for (int i = 0; i < NANIM; i++) if (ANIMS[i].id == id) return i; return -1; }

static void caps(char *out, size_t n, const char *s) {
    size_t i = 0; for (; s[i] && i + 1 < n; i++) out[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]); out[i] = 0;
}
static void home_values(const snap_t *s, bool on, unsigned ok) {
    const puffco_state_t *st = &s->st; char b[96];
    int state = (ok & PF_STATE) ? st->state : -1;
    // the pill under the name
    if (!on) snprintf(b, sizeof b, s->link == L_BUSY ? "CONNECTING" : "NOT CONNECTED");
    else if (state == PUFFCO_ST_IDLE) snprintf(b, sizeof b, "READY TO RIP");
    else if (state == PUFFCO_ST_PREHEAT) snprintf(b, sizeof b, "HEATING UP");
    else if (state == PUFFCO_ST_ACTIVE) snprintf(b, sizeof b, "READY");
    else if (state < 0) snprintf(b, sizeof b, "CONNECTED");
    else caps(b, sizeof b, state_text(state));
    phone_text(5, b);
    // the profile card: name, then "562° | 1:09 | Extreme"
    if (ok & PF_PROFILE) {
        char nm[40], t[16] = "", d[16] = "", v[16] = "";
        const puffco_profile_t *p = st->profile < PUFFCO_PROFILES ? &s->prof[st->profile] : NULL;
        caps(nm, sizeof nm, (ok & PF_PROF_NAME) && st->prof_name[0] ? st->prof_name : "Profile");
        if (ok & PF_PROF_TEMP) snprintf(t, sizeof t, "%.0f°", c_to_f(st->prof_temp_c));
        if (ok & PF_PROF_TIME) snprintf(d, sizeof d, " | %d:%02d", (int)(st->prof_time_s + 0.5f) / 60, (int)(st->prof_time_s + 0.5f) % 60);
        if (p && (p->ok & HP_VAPOR)) snprintf(v, sizeof v, " | %s", VAPOR[vapor_ix(p->vapor)]);
        snprintf(b, sizeof b, "%s~n~%s%s%s", nm, t, d, v);
    } else snprintf(b, sizeof b, on ? "Reading..." : "No profile");
    phone_text(8, b);
    // Battery
    phone_int(0, (ok & PF_BATTERY) ? (int)(st->battery + 0.5f) : 0);
    if (ok & PF_BATTERY) snprintf(b, sizeof b, "%.0f%%", st->battery); else snprintf(b, sizeof b, "--");
    phone_text(6, b);
    if ((ok & PF_CHARGE) && st->charge <= 1) snprintf(b, sizeof b, "Charging");
    else if ((ok & PF_CHARGE) && st->charge == 2) snprintf(b, sizeof b, "Full");
    else if (ok & PF_DABS_LEFT) {
        int lo = (int)st->dabs_left / 5 * 5;
        if (lo < 5) snprintf(b, sizeof b, "Under 5 dabs"); else snprintf(b, sizeof b, "%d-%d dabs", lo, lo + 5);
    } else snprintf(b, sizeof b, " ");
    phone_text(1, b);
    // Bowl Temp: the chamber's temperature, a bar (INT(4): <= 8 is "Safe to touch", under 120°F)
    float f = (ok & PF_TEMP) && st->temp_c > 1 ? c_to_f(st->temp_c) : 0;
    if (f > 0) snprintf(b, sizeof b, "%.0f°", f); else snprintf(b, sizeof b, "--");
    phone_text(7, b);
    int heat = f > 0 ? (int)((f - 70) / (600 - 70) * 100) : 0;
    heat = heat < 0 ? 0 : heat > 100 ? 100 : heat;
    if (f >= 120 && heat < 9) heat = 9;
    if (f < 120 && heat > 8) heat = 8;
    phone_int(4, heat);
    // Total Device Dabs
    if (ok & PF_DABS) fmt_count(b, sizeof b, st->dabs);
    else snprintf(b, sizeof b, "--");
    phone_text(4, b);
}
static void lighting_values(const snap_t *s, unsigned ok) {
    const puffco_state_t *st = &s->st; char b[48];
    phone_int(0, (s->lantern ? 1 : 0) | ((ok & PF_STEALTH) && st->stealth ? 2 : 0));
    if (ok & PF_LANTERN) color_name(st->lantern, b, sizeof b); else snprintf(b, sizeof b, "--");
    phone_text(6, b);
    int a = (ok & PF_LANTERN) ? anim_ix(st->lantern_anim) : -2;
    phone_text(7, a >= 0 ? ANIMS[a].name : a == -1 ? "Custom" : "--");
    if (ok & PF_BRIGHT) { int m = 0; for (int i = 0; i < 4; i++) if (st->bright[i] > m) m = st->bright[i]; snprintf(b, sizeof b, "%d%%", (m * 100 + 127) / 255); }
    else snprintf(b, sizeof b, "--");
    phone_text(1, b);
}
static void lighting_event(int base, int dir) {
    static snap_t s; snap_copy(&s);
    if (s.link != L_ONLINE) return;
    unsigned ok = s.st.ok;
    if (base == EV_PUFFCO_LCOLOR) {
        uint8_t white[3] = { 255, 255, 255 };
        K.anim = (ok & PF_LANTERN) && anim_ix(s.st.lantern_anim) >= 0 ? s.st.lantern_anim : PUFFCO_ANIM_STATIC;
        color_open(K_LANTERN, (ok & PF_LANTERN) ? s.st.lantern : white);
    } else if (base == EV_PUFFCO_LANIM) {
        int i = (ok & PF_LANTERN) ? anim_ix(s.st.lantern_anim) : -1;
        i = i < 0 ? 0 : (i + dir + NANIM) % NANIM;
        pthread_mutex_lock(&g_mx);
        if (ok & PF_LANTERN) memcpy(g_ltrn.rgb, s.st.lantern, 3); else memset(g_ltrn.rgb, 255, 3);
        g_ltrn.anim = ANIMS[i].id;
        g_snap.st.lantern_anim = ANIMS[i].id; memcpy(g_snap.st.lantern, g_ltrn.rgb, 3); g_snap.st.ok |= PF_LANTERN; g_ver++;   // shown at once
        pthread_mutex_unlock(&g_mx);
        push_cmd(C_LANTERN_COLOR);
    } else if (base == EV_PUFFCO_LBRI) push_cmd(dir > 0 ? C_BRT_UP : C_BRT_DN);
}

void app_init(void) {
    phone_int(0, 0); phone_int(1, 100); phone_int(2, 0); phone_int(4, 0); phone_int(5, 0); phone_int(6, 0);
    for (int i = 0; i < 10; i++) phone_text(i, i == 3 ? "" : "--");
    phone_text(2, "No Puffco"); phone_text(3, "Starting..."); phone_text(0, " "); phone_text(9, " ");
    g_lists = phone_lists_supported();
    pthread_t t;
    if (pthread_create(&t, NULL, ble_thread, NULL) != 0) { phone_text(3, "Couldn't start the Bluetooth thread"); return; }
    pthread_detach(t);
    phone_log("Vice City Vapor " VCV_VERSION " started (built " VCV_BUILT ")");
}

void app_tick(double now) {
    snap_t s; unsigned v;
    pthread_mutex_lock(&g_mx); s = g_snap; v = g_ver; pthread_mutex_unlock(&g_mx);
    static int drawn_page = -1;
    if (g_off_armed && now - g_off_armed > 3) { g_off_armed = 0; g_seen = ~0u; }
    if (g_forget_armed && now - g_forget_armed > 4) { g_forget_armed = 0; g_seen = ~0u; }
    bool on = s.link == L_ONLINE; unsigned ok = on ? s.st.ok : 0;
    if (on && (ok & PF_DABS) && s.st.dabs) hist_note(s.st.dabs);
    if (g_page != drawn_page) { memset(g_tlast, 0, sizeof g_tlast); g_seen = ~0u; }   // the page's own texts again
    start_tick(now);
    dial_tick(now, &s, on, ok);
    color_tick();
    quarters_tick();
    static bool lists_was;
    g_lists = phone_lists_supported();
    if (g_lists != lists_was) { lists_was = g_lists; g_seen = ~0u; for (int i = 0; i < 4; i++) g_dot_sent[i] = false; }
    if (E.saving && s.save_seq >= E.save_seq) {
        E.saving = 0;
        if (s.save_err == 0) {
            snprintf(E.note, sizeof E.note, "Saved to the Puffco");
            E.p = s.prof[E.slot]; E.changed = 0; memcpy(E.orig_rgb, E.p.rgb, 3);
        } else snprintf(E.note, sizeof E.note, s.save_err == -EBUSY ? "Stop the heat cycle first" : "Couldn't save (%d), try again", s.save_err);
        g_seen = ~0u;
    }
    if (v == g_seen) return;
    g_seen = v; drawn_page = g_page;

    phone_int(2, on); phone_int(6, on);                       // layout.py: one copy for Home and Profiles, one for the rest
    phone_int(5, on && (ok & PF_PROFILE) && s.st.profile < 4 ? s.st.profile + 1 : 0);
    phone_text(2, s.name[0] ? s.name : "No Puffco");
    char ask[80] = "";
    if (g_forget_armed) {
        if (g_forget_which < 0) snprintf(ask, sizeof ask, "Press again to forget every Puffco");
        else snprintf(ask, sizeof ask, "Press again to forget %.40s", g_forget_which < s.ndev ? s.dev[g_forget_which] : "it");
    }
    phone_text(3, g_off_armed ? "Press Power off again to confirm" : ask[0] ? ask : s.status);
    if (on && (ok & PF_PROFILE) && s.st.profile < 4 && s.prof[s.st.profile].ok & HP_COLOR) dot(s.st.profile, s.prof[s.st.profile].rgb);
    switch (g_page) {
    case PG_HOME: home_values(&s, on, ok); break;
    case PG_LIGHTING: lighting_values(&s, ok); break;
    case PG_METRICS: metrics_values(&s, ok); break;
    case PAGE_COLOR: if (K.open) color_texts(); break;
    case PG_PROFILES: phone_int(0, !g_lists); if (!g_lists) plain_profiles(&s, on); break;
    case PAGE_DEVICES: devices_values(&s); break;
    }
    list_refresh(&s);
}

static int event_page(int ev) {
    if (ev == EV_PUFFCO_FORGET || ev == EV_PUFFCO_DEV0 || ev == EV_PUFFCO_DEV1 || ev == EV_PUFFCO_DEV2 || ev == EV_PUFFCO_DEV3)
        return PAGE_DEVICES;                    // the page an app event's button is on (-1: any)
    if (ev == EV_PUFFCO_START || ev == EV_PUFFCO_BOOST || ev == EV_PUFFCO_STOP || ev == EV_PUFFCO_CONNECT
        || ev == EV_PUFFCO_DISCONNECT || ev == EV_PUFFCO_POWEROFF || ev == EV_PUFFCO_DEVICES || ev == EV_PUFFCO_PAIR) return PG_HOME;
    if (ev == EV_PUFFCO_PROF0 || ev == EV_PUFFCO_PROF1 || ev == EV_PUFFCO_PROF2 || ev == EV_PUFFCO_PROF3) return PG_PROFILES;
    if (ev == EV_PUFFCO_LANTERN || ev == EV_PUFFCO_LCOLOR || ev == EV_PUFFCO_LANIM || ev == EV_PUFFCO_LBRI || ev == EV_PUFFCO_STEALTH) return PG_LIGHTING;
    if (ev >= EV_PUFFCO_HUE && ev <= EV_PUFFCO_COLOR_CANCEL) return PAGE_COLOR;
    return -1;
}
// Start is held for a moment before it heats: the hidden copy of Home under the app's pages keeps its focus on the
// Start card, and the game sends that card's Cross along with whatever was really pressed (PS5 log, 2026-12-16: every
// list row, Stop and Disconnect came as Start + the real event, so the Puffco heated while moving through the menus).
// Another event within START_HOLD_S means the Start was that echo: it is dropped (not LOOK_NOP: Home's first focus,
// the heat screen, now does nothing, so that is the echo a real Start comes with).
// A press shows on the phone at once ("Stopping..."): the Puffco's answer can take a moment over Bluetooth
static void pending(int c) {
    const char *t = c == C_START ? "Starting..." : c == C_BOOST ? "Boosting..." : c == C_STOP ? "Stopping..."
                  : c == C_CONNECT ? "Connecting..." : c == C_PAIR ? "Pairing a new Puffco..." : c == C_DISCONNECT ? "Disconnecting..." : c >= C_PROF0 && c <= C_PROF3 ? "Selecting the profile..."
                  : c == C_STEALTH ? "Stealth..." : c == C_LANTERN ? "Lantern..." : NULL;
    if (t) set_status(t);
}
#define START_HOLD_S 0.35
static double g_start_at;
static void start_tick(double now) {
    if (g_start_at && now - g_start_at >= START_HOLD_S) { g_start_at = 0; phone_log("Start -> cmd %d", C_START); push_cmd(C_START); pending(C_START); }
}
double g_last_press;
void app_event(int ev) {
    g_last_press = phone_now();
    if (ev == EV_PUFFCO_START) { if (g_page == PG_HOME) g_start_at = phone_now(); else phone_log("Start ignored: not on Home (page %d)", g_page); return; }
    if (g_start_at && ev != EV_LOOK_NOP && ev != PHONE_EV_SHOWN && ev != PHONE_EV_HIDDEN) { g_start_at = 0; phone_log("Start dropped: event %d came with it", ev); }
    if (ev >= PHONE_EV_PAGE(0) && ev < PHONE_EV_PAGE(16)) {
        int was = g_page; g_page = ev - PHONE_EV_PAGE(0);
        if (g_page == PAGE_COLOR) {
            if (!K.open) { phone_page(PG_HOME); return; }            // nothing to edit (e.g. the app came back here)
            K.dirty = true;
        } else if (was == PAGE_COLOR) K.open = 0;                    // Circle: Cancel
        if (g_page == PG_METRICS) g_chart_dirty = true;              // (the Color page draws over its pictures)
        if (g_page == PG_PROFILES && !E.open) push_cmd(C_RELOAD_PROFILES);   // fresh profiles each visit
        g_seen = ~0u;
    }
    if (PHONE_EV_IS_ROW(ev) || ev == PHONE_EV_TEXT) {
        static snap_t s; snap_copy(&s);
        if (s.link != L_ONLINE) return;
        if (ev == PHONE_EV_TEXT) { if (E.kb >= 0) edit_keyboard(&s); }
        else if (!E.open) edit_open(&s, PHONE_EV_ROW_OF(ev));
        else edit_row(&s, PHONE_EV_ROW_OF(ev));
        list_refresh(&s);
        return;
    }
    if (ev == PHONE_EV_SHOWN || ev == PHONE_EV_PAGE(PG_HOME)) D.fresh = true;   // the host may show the built-in still again
    if (ev == PHONE_EV_SHOWN) { g_shown = 1; return; }
    if (ev == PHONE_EV_HIDDEN) { g_shown = 0; return; }
    bool left = PHONE_EV_IS_LEFT(ev); int base = left ? ev & ~PHONE_EV_LEFT : ev, dir = left ? -1 : 1;
    // Home stays loaded under the other pages and its focused button still takes Cross there: Cross on a Profiles row
    // also sent Start (PS5 test, 2026-12-16: the Puffco heated while moving through the menus). A page's events count
    // only while that page is on screen.
    int want = event_page(base);
    if (want >= 0 && want != g_page) { phone_log("event %d ignored: its page %d isn't on screen (page %d)", ev, want, g_page); return; }
    if (base >= EV_PUFFCO_HUE && base <= EV_PUFFCO_COLOR_CANCEL) { if (K.open) color_event(base, dir); return; }
    if (base == EV_PUFFCO_LCOLOR || base == EV_PUFFCO_LANIM || base == EV_PUFFCO_LBRI) { lighting_event(base, dir); g_seen = ~0u; return; }
    if (left) return;
    if (ev == EV_PUFFCO_POWEROFF) {
        if (!g_off_armed) { g_off_armed = phone_now(); g_seen = ~0u; return; }   // first press: ask to confirm
        g_off_armed = 0;
    }
    if (ev == EV_PUFFCO_DEVICES) { phone_page(PAGE_DEVICES); return; }
    int dev = ev == EV_PUFFCO_DEV0 ? 0 : ev == EV_PUFFCO_DEV1 ? 1 : ev == EV_PUFFCO_DEV2 ? 2 : ev == EV_PUFFCO_DEV3 ? 3 : -2;
    if (ev == EV_PUFFCO_FORGET || dev >= 0) {                     // Paired Puffcos: press twice
        int which = dev >= 0 ? dev : -1;
        if (!g_forget_armed || g_forget_which != which) { g_forget_armed = phone_now(); g_forget_which = which; g_seen = ~0u; return; }
        g_forget_armed = 0; g_seen = ~0u;
        int c = which < 0 ? C_FORGET : C_FORGET0 + which;
        phone_log("forget %d -> cmd %d", which, c); push_cmd(c); set_status("Forgetting..."); return;
    }
    int c = ev == EV_PUFFCO_CONNECT ? C_CONNECT : ev == EV_PUFFCO_DISCONNECT ? C_DISCONNECT
          : ev == EV_PUFFCO_START ? C_START : ev == EV_PUFFCO_BOOST ? C_BOOST : ev == EV_PUFFCO_STOP ? C_STOP
          : ev == EV_PUFFCO_STEALTH ? C_STEALTH : ev == EV_PUFFCO_LANTERN ? C_LANTERN
          : ev == EV_PUFFCO_POWEROFF ? C_POWEROFF : ev == EV_PUFFCO_PAIR ? C_PAIR
          : ev == EV_PUFFCO_PROF0 ? C_PROF0 : ev == EV_PUFFCO_PROF1 ? C_PROF1 : ev == EV_PUFFCO_PROF2 ? C_PROF2
          : ev == EV_PUFFCO_PROF3 ? C_PROF3 : C_NONE;
    if (c != C_NONE) { phone_log("event %d -> cmd %d", ev, c); push_cmd(c); pending(c); }
}
