// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/* puffco_link.c - see puffco_link.h */
#include "puffco_link.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <unistd.h>

#define LOG(...) fprintf(stderr, "[link] " __VA_ARGS__)

static void status(puffco_link_t *L, const char *m) { LOG("%s\n", m); if (L->status) L->status(m, L->user); }

const char *pl_error_text(int e) {
    switch (e) {
    case PL_E_NOBT:          return "No Bluetooth access (see the log)";
    case PL_E_NOTFOUND:      return "No Puffco found. Wake it, then retry";
    case PL_E_CONNECT:       return "Couldn't connect to the Puffco";
    case PL_E_NEEDS_PAIRING: return "Pairing mode (button till blue), then Pair new Puffco";
    case PL_E_GATT:          return "Not a Peak Pro? (no Lorax service)";
    case PL_E_AUTH:          return "The Puffco refused the unlock";
    case PL_E_NOT_PAIRED:    return "No paired Puffco nearby. New one? Pair new Puffco";
    default:                 return "Connected";
    }
}

static bool has_word(const char *s, const char *w) {
    for (size_t n = strlen(w); *s; s++) if (!strncasecmp(s, w, n)) return true;
    return false;
}
/* A Puffco is found by any of: Puffco's Lorax service in its advert (a renamed one keeps it), Puffco's company id in
   its advert, Puffco's Bluetooth address range (a renamed one keeps that too), or a name with peak / puffco / proxy / pivot in it. Extra names (one
   per line, any part of the name, any case) can go in name.txt next to the app, for anything those miss. */
static const uint8_t PUFFCO_OUI[][3] = { { 0x84, 0x2E, 0x14 }, { 0x84, 0xFD, 0x27 }, { 0x0C, 0x43, 0x14 }, { 0xF7, 0x11, 0x95 } };
static bool puffco_address(const bdaddr_t *a) {                       /* little-endian: addr[5] is the first byte */
    for (unsigned i = 0; i < sizeof PUFFCO_OUI / sizeof PUFFCO_OUI[0]; i++)
        if (a->addr[5] == PUFFCO_OUI[i][0] && a->addr[4] == PUFFCO_OUI[i][1] && a->addr[3] == PUFFCO_OUI[i][2]) return true;
    return false;
}
static char g_names[8][32]; static int g_nnames = -1;
static void load_names(void) {
    if (g_nnames >= 0) return;
    g_nnames = 0;
    FILE *f = fopen("/data/fruitbasket/apps/puffco/name.txt", "r");
    if (!f) return;
    char line[64];
    while (g_nnames < 8 && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) { snprintf(g_names[g_nnames++], 32, "%.31s", line); LOG("name.txt: \"%s\"\n", line); }
    }
    fclose(f);
}
/* Puffco's Bluetooth company id in its adverts' manufacturer data (a Peak Pro: 0x0c03, PS5 scan
   2026-12-16): it stays whatever the Puffco is named */
#define PUFFCO_COMPANY 0x0c03
static bool looks_like_puffco(const ble_adv_report_t *r) {
    if (r->has_lorax_uuid || puffco_address(&r->addr) || (r->has_company && r->company_id == PUFFCO_COMPANY)) return true;
    if (!r->has_name) return false;
    if (has_word(r->name, "peak") || has_word(r->name, "puffco") || has_word(r->name, "proxy") || has_word(r->name, "pivot"))
        return true;
    load_names();
    for (int i = 0; i < g_nnames; i++) if (has_word(r->name, g_names[i])) return true;
    return false;
}

/* every device one scan heard, for the log */
#define SEEN_MAX 40
typedef struct { bdaddr_t a; char name[32]; int8_t rssi; uint16_t company; bool has_company, lorax; int hits;
                 uint8_t flags, mfg_len, mfg[24]; } seen_t;
static void note_seen(seen_t *t, int *n, const ble_adv_report_t *r) {
    int i = 0;
    while (i < *n && memcmp(t[i].a.addr, r->addr.addr, 6)) i++;
    if (i == *n) { if (*n == SEEN_MAX) return; memset(&t[i], 0, sizeof t[i]); t[i].a = r->addr; t[i].rssi = r->rssi; (*n)++; }
    t[i].hits++;
    if (r->rssi > t[i].rssi) t[i].rssi = r->rssi;
    if (r->has_name) snprintf(t[i].name, sizeof t[i].name, "%s", r->name);
    if (r->has_company) { t[i].company = r->company_id; t[i].has_company = true; t[i].mfg_len = r->mfg_len; memcpy(t[i].mfg, r->mfg, r->mfg_len); }
    if (r->flags) t[i].flags = r->flags;
    if (r->has_lorax_uuid) t[i].lorax = true;
}
int pl_last_scan_devices;

/* every Puffco one scan heard: it listens 2 s more after the first, so with several Puffcos around each gets a turn */
#define CAND_MAX 4
typedef struct { bdaddr_t a; uint8_t type; int8_t rssi; bool pairing; } cand_t;
static int scan(puffco_link_t *L, cand_t *c) {
    ble_adv_report_t r[BLE_MAX_ADV_REPORTS];
    if (ble_scan_start(&L->hci, BLE_SCAN_ACTIVE, 0x0060, 0x0030) < 0) return false;
    int nc = 0;
    static seen_t seen[SEEN_MAX]; int nseen = 0, reports = 0;
    for (uint64_t end = hci_clock_ms() + 15000; hci_clock_ms() < end; ) {
        int n = ble_scan_get_reports(&L->hci, r, BLE_MAX_ADV_REPORTS, 500);
        reports += n > 0 ? n : 0;
        for (int i = 0; i < n; i++) note_seen(seen, &nseen, &r[i]);
        for (int i = 0; i < n; i++)
            if (looks_like_puffco(&r[i])) {
                int k = 0;
                while (k < nc && memcmp(c[k].a.addr, r[i].addr.addr, 6)) k++;
                /* pairing mode: a Peak Pro's advert data went from 02 01 .. to 02 02 .. when it was put in pairing
                   mode (a Peak Pro, PS5 log 2026-12-16); one not in it showed 01 01 19 */
                bool pm = r[i].has_company && r[i].company_id == PUFFCO_COMPANY && r[i].mfg_len >= 2 && r[i].mfg[1] == 0x02;
                if (k < nc) { if (r[i].rssi > c[k].rssi) c[k].rssi = r[i].rssi; if (pm) c[k].pairing = true; continue; }
                if (nc == CAND_MAX) continue;
                c[nc].a = r[i].addr; c[nc].type = r[i].addr_type; c[nc].rssi = r[i].rssi; c[nc].pairing = pm; nc++;
                LOG("found %s (rssi %d)\n", r[i].has_name ? r[i].name : "a Lorax device", r[i].rssi);
                if (nc == 1 && end > hci_clock_ms() + 2000) end = hci_clock_ms() + 2000;   /* any others: 2 s more */
            }
    }
    ble_scan_stop(&L->hci);
    LOG("scan: %d reports from %d devices\n", reports, nseen);
    for (int i = 0; i < nseen; i++) {
        const uint8_t *b = seen[i].a.addr;
        LOG("  %02X:%02X:%02X:%02X:%02X:%02X rssi %d x%d name \"%s\"%s company %s%04x\n", b[5], b[4], b[3], b[2], b[1],
            b[0], seen[i].rssi, seen[i].hits, seen[i].name, seen[i].lorax ? " LORAX" : "",
            seen[i].has_company ? "0x" : "-", seen[i].has_company ? seen[i].company : 0);
        if (seen[i].has_company && seen[i].company == PUFFCO_COMPANY) {       /* (to find what pairing mode looks like) */
            char hx[3 * 24 + 1] = ""; for (int k = 0; k < seen[i].mfg_len; k++) snprintf(hx + 3 * k, 4, " %02x", seen[i].mfg[k]);
            LOG("    flags 0x%02x, its data:%s\n", seen[i].flags, hx);
        }
    }
    pl_last_scan_devices = nseen;
    return nc;
}

static void other_pdu(uint16_t cid, const uint8_t *d, uint16_t len, void *user) { gatt_on_pdu(user, cid, d, len); }

static int fail(puffco_link_t *L, int e) {
    if ((e == PL_E_AUTH || e == PL_E_GATT || e == PL_E_NEEDS_PAIRING) && !ble_link_up(&L->hci, &L->conn)) {
        LOG("the link dropped mid-way: a connection problem, not a refusal\n");
        e = PL_E_CONNECT;                                                /* the app tries again by itself */
    }
    if (L->conn.connected) ble_disconnect(&L->hci, &L->conn);
    gatt_close(&L->gatt);
    L->linked = false;
    return e;
}

static int connect_to(puffco_link_t *L, puffco_bond_t nb);

/* A link that drops while it is being set up (0x3e "failed to be established", or gone before encryption starts with
   0x02 "unknown connection") is the radio, not the Puffco: connect again at once rather than report a failure. */
static int connect_retry(puffco_link_t *L, puffco_bond_t nb) {
    int r = PL_E_CONNECT;
    for (int t = 0; t < 3; t++) {
        L->made_link = false;
        r = connect_to(L, nb);
        if (r != PL_E_CONNECT || !L->made_link) break;
        if (t < 2) { LOG("the link dropped while it was being set up: connecting again\n"); usleep(1000 * 1000); }
    }
    return r;
}

int pl_connect(puffco_link_t *L) {
    L->linked = false; L->bond_changed = false;
    if (!L->hci_ok) {
        status(L, "Opening Bluetooth...");
        if (hci_init(&L->hci) < 0) return PL_E_NOBT;
        L->hci_ok = true;
    }
    if (L->bond.valid && !L->allow_new) return connect_retry(L, L->bond);
    status(L, "Scanning... wake your Puffco");
    cand_t c[CAND_MAX];
    int nc = scan(L, c);
    /* Pair new Puffco: give the Puffco a few seconds to show its pairing mode (button held till blue) before trying one
       that doesn't (a Puffco not in pairing mode costs ~20 s of failed pairing) */
    for (int t = 0; L->allow_new && nc && t < 3; t++) {
        bool any = false;
        for (int k = 0; k < nc; k++) any |= c[k].pairing;
        if (any) break;
        LOG("no Puffco in pairing mode yet: looking again\n");
        status(L, "Hold the Puffco's button till it pulses blue...");
        int n2 = scan(L, c);
        if (n2) nc = n2;
    }
    if (!nc) return PL_E_NOTFOUND;
    puffco_bond_t nb[CAND_MAX];
    int known[CAND_MAX];                                                 /* 2 paired before, 1 new, 0 turned us away */
    for (int k = 0; k < nc; k++) {
        memset(&nb[k], 0, sizeof nb[k]);
        nb[k].valid = true; nb[k].addr = c[k].a; nb[k].addr_type = c[k].type; known[k] = 1;
        for (int i = 0; i < L->nrefused; i++) if (!memcmp(L->refused[i], c[k].a.addr, 6)) known[k] = 0;
        for (int i = 0; i < PL_KNOWN; i++)                               /* paired before: its keys and handles */
            if (L->known[i].valid && !memcmp(L->known[i].addr.addr, c[k].a.addr, 6)) {
                nb[k] = L->known[i]; nb[k].addr_type = c[k].type; known[k] = 2; break;
            }
    }
    /* a plain Connect reconnects only to a Puffco paired with this PS5; a new one (or a forgotten one) only from Pair new
       Puffco, which asks for its pairing mode first (a Peak Pro pairs again outside it, so Forget alone didn't stick) */
    if (!L->allow_new) {
        int m = 0;
        for (int k = 0; k < nc; k++) if (known[k] == 2) { c[m] = c[k]; nb[m] = nb[k]; known[m] = known[k]; m++; }
        if (!m) { LOG("none of the %d Puffco(s) heard is paired with this PS5\n", nc); return PL_E_NOT_PAIRED; }
        nc = m;
    }
    if (L->allow_new) {                                                  /* some in pairing mode: only those */
        int m = 0;
        for (int k = 0; k < nc; k++) if (c[k].pairing) { c[m] = c[k]; nb[m] = nb[k]; known[m] = known[k]; m++; }
        if (m) nc = m;
    }
    /* the order to try them: one paired before first (no pairing mode needed), one that turned us away this run last
       (a Puffco not in pairing mode costs ~6 s), then the strongest signal */
    int order[CAND_MAX];
    for (int k = 0; k < nc; k++) order[k] = k;
    for (int i = 1; i < nc; i++)
        for (int j = i; j > 0; j--) {
            int a = order[j - 1], b = order[j];
            int ka = known[a], kb = known[b];
            if (L->allow_new) {                                          /* pairing: one in pairing mode, then new ones */
                ka = c[a].pairing ? 4 : ka == 1 ? 3 : ka; kb = c[b].pairing ? 4 : kb == 1 ? 3 : kb;
            }
            if (kb > ka || (kb == ka && c[b].rssi > c[a].rssi)) { order[j - 1] = b; order[j] = a; }
            else break;
        }
    int r = PL_E_NOTFOUND;
    for (int i = 0; i < nc; i++) {
        const uint8_t *b = c[order[i]].a.addr;
        if (nc > 1) LOG("trying %02X:%02X:%02X:%02X:%02X:%02X (%d of %d%s%s)\n", b[5], b[4], b[3], b[2], b[1], b[0], i + 1, nc,
                        known[order[i]] == 2 ? ", paired before" : known[order[i]] == 0 ? ", turned us away before" : "",
                        c[order[i]].pairing ? ", in pairing mode" : "");
        if (known[order[i]] == 2) LOG("paired before: using its stored key\n");
        r = connect_retry(L, nb[order[i]]);
        int at = -1;
        for (int j = 0; j < L->nrefused; j++) if (!memcmp(L->refused[j], b, 6)) at = j;
        if (r == PL_OK && at >= 0) { L->nrefused--; memcpy(L->refused[at], L->refused[L->nrefused], 6); }   /* paired now */
        if ((r == PL_E_NEEDS_PAIRING || r == PL_E_AUTH) && at < 0) {
            if (L->nrefused == 4) { memmove(L->refused[0], L->refused[1], 18); L->nrefused = 3; }
            memcpy(L->refused[L->nrefused++], b, 6);
        }
        /* the next one only when this one turned us away (not in pairing mode, say); a lost link is just retried */
        if (r == PL_OK || (r != PL_E_NEEDS_PAIRING && r != PL_E_AUTH)) break;
        if (i + 1 < nc) LOG("that one refused: trying the next Puffco\n");
    }
    return r;
}

static int connect_to(puffco_link_t *L, puffco_bond_t nb) {               /* committed to L->bond only once unlocked */
    status(L, "Connecting...");
    if (ble_connect(&L->hci, &nb.addr, nb.addr_type, &L->conn, 8000) < 0) return PL_E_CONNECT;
    L->made_link = true;
    gatt_init(&L->gatt, &L->hci, &L->conn);

    bool secure = false, paired_now = false;
    if (memcmp(L->key_fail_addr, nb.addr.addr, 6)) { memcpy(L->key_fail_addr, nb.addr.addr, 6); L->key_fails = 0; }
    if (nb.keys.have_ltk && L->key_fails >= 2) {   /* its stored key failed twice: it may have dropped it, pair fresh
                                                      (the old key stays saved until the new pairing unlocks) */
        LOG("the stored key failed %d times: pairing fresh\n", L->key_fails);
        nb.keys.have_ltk = false; L->key_fails = 0;
    }
    if (nb.keys.have_ltk) {
        status(L, "Securing the link...");
        int r = ble_encrypt(&L->hci, &L->conn, nb.keys.ltk, nb.keys.ediv, nb.keys.rand, 4000);
        if (r >= 0) secure = true;                                       /* (1: its event was lost; Lorax will tell) */
        else if (!ble_link_up(&L->hci, &L->conn) || (r != -0x05 && r != -0x06 && r != -ETIMEDOUT)) {
            /* 0x02 etc.: the link died under us, the key is fine (and this doesn't count against it) */
            LOG("securing failed (%d), not a key problem: keeping the key, connecting again\n", r);
            return fail(L, PL_E_CONNECT);
        }
        else { L->key_fails++; LOG("the stored key was refused (%d): pairing again\n", r); nb.keys.have_ltk = false; }
    }
    for (int round = 0; round < 2; round++) {
        if (!secure) {
            status(L, "Pairing...");
            smp_keys_t k;
            int r = smp_pair(&L->hci, &L->conn, &k, other_pdu, &L->gatt);
            if (r == -ETIMEDOUT && ble_link_up(&L->hci, &L->conn)) {     /* every resend lost: once more, from the top */
                LOG("pairing timed out: starting it again\n");
                r = smp_pair(&L->hci, &L->conn, &k, other_pdu, &L->gatt);
            }
            paired_now = true;
            if (r == 0) { secure = true; nb.keys = k; }
            else if (!ble_link_up(&L->hci, &L->conn)) return fail(L, PL_E_CONNECT);
            else LOG("pairing failed (%d%s%s): trying without it\n", r, r < 0 && r > -15 ? ", " : "", r < 0 && r > -15 ? smp_reason(-r) : "");
        }
        if (round == 0) gatt_exchange_mtu(&L->gatt, 185);
        status(L, "Opening Lorax...");
        int r = lorax_init(&L->lrx, &L->gatt, &nb.handles);
        if (GATT_NEEDS_PAIRING(r) && !paired_now && ble_link_up(&L->hci, &L->conn)) {
            LOG("the device wants a pairing after all\n");             /* the key's refusal was lost on the way */
            secure = false; nb.keys.have_ltk = false;
            continue;
        }
        if (GATT_NEEDS_PAIRING(r)) return fail(L, PL_E_NEEDS_PAIRING);
        if (r == -ENOTCONN) return fail(L, PL_E_CONNECT);
        if (r < 0) return fail(L, PL_E_GATT);
        break;
    }
    if (!L->gatt.notify_count) return fail(L, PL_E_GATT);
    status(L, "Unlocking...");
    int r = lorax_authenticate(&L->lrx);
    if (GATT_NEEDS_PAIRING(r)) return fail(L, PL_E_NEEDS_PAIRING);
    if (r == -ENOTCONN) return fail(L, PL_E_CONNECT);
    /* (no encrypted link: a Peak Pro that still holds an older pairing answers "pairing not supported" and then never
       answers the unlock; in pairing mode it pairs again) */
    if (r < 0) return fail(L, secure ? PL_E_AUTH : PL_E_NEEDS_PAIRING);

    if (lorax_read_str(&L->lrx, PATH_DEVICE_NAME, L->name, sizeof L->name) < 0 || !L->name[0]) snprintf(L->name, sizeof L->name, "Puffco");
    if (lorax_read_str(&L->lrx, PATH_FW_VER, L->fw, sizeof L->fw) < 0) L->fw[0] = 0;
    L->key_fails = 0;
    L->bond_changed = memcmp(&nb, &L->bond, sizeof nb) != 0;
    L->bond = nb;
    L->linked = true;
    LOG("ready: %s, firmware %s, %s link\n", L->name, L->fw[0] ? L->fw : "?", secure ? "encrypted" : "plain");
    status(L, "Connected");
    return PL_OK;
}

bool pl_up(puffco_link_t *L) {
    if (L->linked && !ble_link_up(&L->hci, &L->conn)) { L->linked = false; gatt_close(&L->gatt); }
    return L->linked;
}

/* The Puffco stopped answering on a link the chip still calls up: log what the chip says before it is dropped */
void pl_stalled(puffco_link_t *L) {
    int8_t rssi = 0; int e, a;
    int st = L->conn.connected ? ble_read_rssi(&L->hci, &L->conn, &rssi) : -1;
    hci_usb_queued(&e, &a);
    if (st == 0) LOG("no answers, but the chip still has the link (rssi %d); %d event and %d ACL reads queued\n", rssi, e, a);
    else LOG("no answers; the chip says %d about the link; %d event and %d ACL reads queued\n", st, e, a);
}

void pl_disconnect(puffco_link_t *L) {
    if (L->conn.connected) ble_disconnect(&L->hci, &L->conn);
    gatt_close(&L->gatt);
    L->linked = false;
}

void pl_shutdown(puffco_link_t *L) {
    pl_disconnect(L);
    if (L->hci_ok) hci_close(&L->hci);
    L->hci_ok = false;
}
