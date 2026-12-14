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
#include "phone.h"
#include "app_gen.h"      // EV_PUFFCO_* (from the cells in layout.py)
#include "puffco_link.h"

enum cmd { C_NONE, C_CONNECT, C_DISCONNECT, C_FORGET, C_START, C_BOOST, C_STOP, C_PROF0, C_PROF1, C_PROF2, C_PROF3,
           C_STEALTH, C_BRT_UP, C_BRT_DN, C_LANTERN, C_POWEROFF };
enum link { L_IDLE, L_BUSY, L_ONLINE };

// ---- what the worker publishes, under g_mx ----
typedef struct {
    int    link;
    char   status[64], name[48];
    puffco_state_t st;          // merged from polls: st.ok says which fields have been read since connecting
    int    lantern;
    double active_t0; float active_len;   // when the cycle reached "active", and its length (the profile's time)
} snap_t;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static snap_t g_snap;
static unsigned g_ver;
#define QLEN 16
static int g_q[QLEN], g_qh, g_qt;
static volatile int g_shown;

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
static void set_status(const char *s) { phone_log("%s", s); EDIT(snprintf(g_snap.status, sizeof g_snap.status, "%s", s)); }
static void on_status(const char *m, void *u) { (void)u; phone_log("%s", m); EDIT(snprintf(g_snap.status, sizeof g_snap.status, "%s", m); g_snap.link = L_BUSY); }

// ---- the bond, as hex in the settings: "1:" + the struct ----
static puffco_link_t L;
static void load_bond(void) {
    char s[256]; phone_pref_text("bond", s, sizeof s, "");
    memset(&L.bond, 0, sizeof L.bond);
    size_t n = sizeof L.bond;
    if (strncmp(s, "1:", 2) || strlen(s) != 2 + 2 * n) return;
    uint8_t *b = (uint8_t *)&L.bond;
    for (size_t i = 0; i < n; i++) { unsigned v; if (sscanf(s + 2 + 2 * i, "%2x", &v) != 1) { memset(&L.bond, 0, n); return; } b[i] = (uint8_t)v; }
}
static void save_bond(void) {
    char s[256]; size_t n = sizeof L.bond; const uint8_t *b = (const uint8_t *)&L.bond;
    if (!L.bond.valid) { phone_pref_set_text("bond", ""); phone_pref_save(); return; }
    if (2 + 2 * n >= sizeof s) { phone_log("bond too big to save"); return; }
    strcpy(s, "1:");
    for (size_t i = 0; i < n; i++) snprintf(s + 2 + 2 * i, 3, "%02x", b[i]);
    phone_pref_set_text("bond", s); phone_pref_save();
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
        o->ok |= s->ok);
}

static int check(int r, const char *what) {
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
            int v = b[i] + (c == C_BRT_UP ? 51 : -51);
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
    case C_POWEROFF: puffco_mode(l, PUFFCO_MC_MASTER_OFF); break;            // the link drops right after
    }
}

static void *ble_thread(void *arg) {
    (void)arg;
    double retry_at = 0, next_fast = 0, next_full = 0;
    bool was_up = false, powered_off = false;
    L.status = on_status;
    if (freopen("/data/fruitbasket/apps/puffco/bt.log", "a", stderr)) {   // the Bluetooth steps, for diagnosis
        setvbuf(stderr, NULL, _IOLBF, 0);
        fprintf(stderr, "---- Puffco 1.0.1 Bluetooth log\n");
    }
    load_bond();
    if (L.bond.valid) retry_at = phone_now();                       // reconnect to the paired Puffco on start
    else set_status("Not paired. Press Scan & connect");
    for (;;) {
        int c = pop_cmd();
        double now = phone_now();
        if (c == C_FORGET) {
            pl_disconnect(&L); memset(&L.bond, 0, sizeof L.bond); save_bond(); retry_at = 0; was_up = false;
            EDIT(g_snap.name[0] = 0; g_snap.link = L_IDLE; g_snap.st.ok = 0);
            set_status("Forgotten. Scan & connect to pair again");
        } else if (c == C_DISCONNECT) {
            pl_disconnect(&L); retry_at = 0; was_up = false;
            EDIT(g_snap.link = L_IDLE); set_status("Disconnected");
        } else if (!pl_up(&L)) {
            if (was_up) {                                           // dropped: out of range, powered off...
                was_up = false;
                EDIT(g_snap.link = L_IDLE; g_snap.active_t0 = 0);
                if (powered_off) { set_status("Powered off"); retry_at = 0; }
                else { set_status("Lost the Puffco, reconnecting"); retry_at = now + 5; }
                powered_off = false;
            }
            if (c == C_CONNECT || (retry_at && now >= retry_at)) {
                retry_at = 0;
                int r = pl_connect(&L);
                if (r == PL_OK) {
                    if (L.bond_changed) save_bond();
                    was_up = true; next_fast = next_full = 0;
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
                    if (L.bond.valid && r == PL_E_CONNECT) retry_at = phone_now() + 15;
                }
            }
        } else {
            if (c != C_NONE && c != C_CONNECT) {
                if (c == C_POWEROFF) powered_off = true;
                run_cmd(c);
                next_fast = 0;
                if (c >= C_PROF0 && c <= C_PROF3) next_full = 0;
            }
            if (pl_up(&L) && now >= next_fast) {
                puffco_state_t s; memset(&s, 0, sizeof s);
                bool full = now >= next_full;
                puffco_read_state(&L.lrx, &s, full);
                if (s.ok) publish(&s);
                next_fast = now + (g_shown ? 1.0 : 5.0);
                if (full) next_full = now + (g_shown ? 10.0 : 30.0);
            }
        }
        usleep(50 * 1000);
    }
    return NULL;
}

// ---- main thread ----------------------------------------------------------------------------------------------
static unsigned g_seen = ~0u;
static double g_off_armed;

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
static void temp_text(char *b, size_t n, float c, bool ok) { if (ok && c > 1) snprintf(b, n, "%.0f°F", c_to_f(c)); else snprintf(b, n, "--"); }

void app_init(void) {
    phone_int(0, 0); phone_int(1, 100); phone_int(2, 0); phone_int(4, 0); phone_int(5, 0); phone_int(6, 0);
    for (int i = 0; i < 10; i++) phone_text(i, i == 3 ? "" : "--");
    phone_text(2, "None"); phone_text(5, "Starting...");
    pthread_t t;
    if (pthread_create(&t, NULL, ble_thread, NULL) != 0) { phone_text(5, "Couldn't start the Bluetooth thread"); return; }
    pthread_detach(t);
    phone_log("puffco app started");
}

void app_tick(double now) {
    snap_t s; unsigned v;
    pthread_mutex_lock(&g_mx); s = g_snap; v = g_ver; pthread_mutex_unlock(&g_mx);
    if (g_off_armed && now - g_off_armed > 3) { g_off_armed = 0; g_seen = ~0u; }
    char b[96];
    bool on = s.link == L_ONLINE; unsigned ok = on ? s.st.ok : 0;
    if (on && s.active_t0 && s.active_len > 0) {                 // an estimate: the device doesn't report it
        int left = (int)(s.active_len - (now - s.active_t0) + 0.5);
        if (left >= 0) { snprintf(b, sizeof b, "%d:%02d est.", left / 60, left % 60); phone_text(4, b); }
        else phone_text(4, "any moment");
    } else phone_text(4, "--");
    if (v == g_seen) return;
    g_seen = v;

    phone_int(2, on); phone_int(4, on); phone_int(5, on); phone_int(6, on);   // layout.py: one copy per group
    phone_text(5, g_off_armed ? "Press Power off again to confirm" : s.status);
    phone_text(2, s.name[0] ? s.name : "None");
    phone_int(0, (ok & PF_BATTERY) ? (int)(s.st.battery + 0.5f) : 0);
    if (ok & PF_BATTERY) snprintf(b, sizeof b, "%.0f%%%s", s.st.battery,
                                  (ok & PF_CHARGE) ? (s.st.charge <= 1 ? " charging" : s.st.charge == 2 ? " full" : "") : "");
    else snprintf(b, sizeof b, "--");
    phone_text(6, b);
    phone_text(9, (ok & PF_STATE) ? state_text(s.st.state) : "--");
    temp_text(b, sizeof b, s.st.temp_c, ok & PF_TEMP); phone_text(0, b);
    bool heating = (ok & PF_STATE) && (s.st.state == PUFFCO_ST_PREHEAT || s.st.state == PUFFCO_ST_ACTIVE);
    temp_text(b, sizeof b, heating ? s.st.target_c : s.st.prof_temp_c, heating ? (ok & PF_TARGET) : (ok & PF_PROF_TEMP));
    phone_text(1, b);
    if (ok & PF_PROFILE) {
        char t[16] = "", d[16] = "";
        if (ok & PF_PROF_TEMP) snprintf(t, sizeof t, ", %.0f°F", c_to_f(s.st.prof_temp_c));
        if (ok & PF_PROF_TIME) snprintf(d, sizeof d, ", %d:%02d", (int)s.st.prof_time_s / 60, (int)s.st.prof_time_s % 60);
        if ((ok & PF_PROF_NAME) && s.st.prof_name[0]) snprintf(b, sizeof b, "%.24s%s%s", s.st.prof_name, t, d);
        else snprintf(b, sizeof b, "Profile %d%s%s", s.st.profile + 1, t, d);
    } else snprintf(b, sizeof b, "--");
    phone_text(8, b);
    if (ok & PF_BRIGHT) {
        int m = 0; for (int i = 0; i < 4; i++) if (s.st.bright[i] > m) m = s.st.bright[i];
        snprintf(b, sizeof b, "Brightness %d%%%s%s", (m * 100 + 127) / 255,
                 (ok & PF_STEALTH) && s.st.stealth ? ", stealth on" : "", s.lantern ? ", lantern on" : "");
    } else if (ok & PF_STEALTH) snprintf(b, sizeof b, "%s", s.st.stealth ? "Stealth on" : "Stealth off");
    else snprintf(b, sizeof b, "--");
    phone_text(7, b);
}

void app_event(int ev) {
    if (ev == PHONE_EV_SHOWN) { g_shown = 1; return; }
    if (ev == PHONE_EV_HIDDEN) { g_shown = 0; return; }
    if (ev == EV_PUFFCO_POWEROFF) {
        if (!g_off_armed) { g_off_armed = phone_now(); g_seen = ~0u; return; }   // first press: ask to confirm
        g_off_armed = 0;
    }
    int c = ev == EV_PUFFCO_CONNECT ? C_CONNECT : ev == EV_PUFFCO_DISCONNECT ? C_DISCONNECT : ev == EV_PUFFCO_FORGET ? C_FORGET
          : ev == EV_PUFFCO_START ? C_START : ev == EV_PUFFCO_BOOST ? C_BOOST : ev == EV_PUFFCO_STOP ? C_STOP
          : ev == EV_PUFFCO_PROF0 ? C_PROF0 : ev == EV_PUFFCO_PROF1 ? C_PROF1 : ev == EV_PUFFCO_PROF2 ? C_PROF2 : ev == EV_PUFFCO_PROF3 ? C_PROF3
          : ev == EV_PUFFCO_STEALTH ? C_STEALTH : ev == EV_PUFFCO_BRT_UP ? C_BRT_UP : ev == EV_PUFFCO_BRT_DN ? C_BRT_DN
          : ev == EV_PUFFCO_LANTERN ? C_LANTERN : ev == EV_PUFFCO_POWEROFF ? C_POWEROFF : C_NONE;
    if (c != C_NONE) { phone_log("event %d -> cmd %d", ev, c); push_cmd(c); }
}
