/* puffco_link.c - see puffco_link.h */
#include "puffco_link.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <errno.h>

#define LOG(...) fprintf(stderr, "[link] " __VA_ARGS__)

static void status(puffco_link_t *L, const char *m) { LOG("%s\n", m); if (L->status) L->status(m, L->user); }

const char *pl_error_text(int e) {
    switch (e) {
    case PL_E_NOBT:          return "No Bluetooth access (see the log)";
    case PL_E_NOTFOUND:      return "No Puffco found. Wake it, then retry";
    case PL_E_CONNECT:       return "Couldn't connect to the Puffco";
    case PL_E_NEEDS_PAIRING: return "Pair it: hold its button till it pulses blue, retry";
    case PL_E_GATT:          return "Not a Peak Pro? (no Lorax service)";
    case PL_E_AUTH:          return "The Puffco refused the unlock";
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
typedef struct { bdaddr_t a; char name[32]; int8_t rssi; uint16_t company; bool has_company, lorax; int hits; } seen_t;
static void note_seen(seen_t *t, int *n, const ble_adv_report_t *r) {
    int i = 0;
    while (i < *n && memcmp(t[i].a.addr, r->addr.addr, 6)) i++;
    if (i == *n) { if (*n == SEEN_MAX) return; memset(&t[i], 0, sizeof t[i]); t[i].a = r->addr; t[i].rssi = r->rssi; (*n)++; }
    t[i].hits++;
    if (r->rssi > t[i].rssi) t[i].rssi = r->rssi;
    if (r->has_name) snprintf(t[i].name, sizeof t[i].name, "%s", r->name);
    if (r->has_company) { t[i].company = r->company_id; t[i].has_company = true; }
    if (r->has_lorax_uuid) t[i].lorax = true;
}
int pl_last_scan_devices;

static bool scan(puffco_link_t *L, bdaddr_t *a, uint8_t *t) {
    ble_adv_report_t r[BLE_MAX_ADV_REPORTS];
    if (ble_scan_start(&L->hci, BLE_SCAN_ACTIVE, 0x0060, 0x0030) < 0) return false;
    bool found = false;
    static seen_t seen[SEEN_MAX]; int nseen = 0, reports = 0;
    for (uint64_t end = hci_clock_ms() + 15000; !found && hci_clock_ms() < end; ) {
        int n = ble_scan_get_reports(&L->hci, r, BLE_MAX_ADV_REPORTS, 500);
        reports += n > 0 ? n : 0;
        for (int i = 0; i < n; i++) note_seen(seen, &nseen, &r[i]);
        for (int i = 0; i < n && !found; i++)
            if (looks_like_puffco(&r[i])) {
                *a = r[i].addr; *t = r[i].addr_type; found = true;
                LOG("found %s (rssi %d)\n", r[i].has_name ? r[i].name : "a Lorax device", r[i].rssi);
            }
    }
    ble_scan_stop(&L->hci);
    LOG("scan: %d reports from %d devices\n", reports, nseen);
    for (int i = 0; i < nseen; i++) {
        const uint8_t *b = seen[i].a.addr;
        LOG("  %02X:%02X:%02X:%02X:%02X:%02X rssi %d x%d name \"%s\"%s company %s%04x\n", b[5], b[4], b[3], b[2], b[1],
            b[0], seen[i].rssi, seen[i].hits, seen[i].name, seen[i].lorax ? " LORAX" : "",
            seen[i].has_company ? "0x" : "-", seen[i].has_company ? seen[i].company : 0);
    }
    pl_last_scan_devices = nseen;
    return found;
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

int pl_connect(puffco_link_t *L) {
    L->linked = false; L->bond_changed = false;
    if (!L->hci_ok) {
        status(L, "Opening Bluetooth...");
        if (hci_init(&L->hci) < 0) return PL_E_NOBT;
        L->hci_ok = true;
    }
    puffco_bond_t nb = L->bond;                                          /* committed only once unlocked */
    if (!nb.valid) {
        status(L, "Scanning... wake your Puffco");
        memset(&nb, 0, sizeof nb);
        if (!scan(L, &nb.addr, &nb.addr_type)) return PL_E_NOTFOUND;
        nb.valid = true;
        for (int i = 0; i < PL_KNOWN; i++)                               /* paired before: its keys and handles */
            if (L->known[i].valid && !memcmp(L->known[i].addr.addr, nb.addr.addr, 6)) {
                uint8_t t = nb.addr_type; nb = L->known[i]; nb.addr_type = t;
                LOG("paired before: using its stored key\n"); break;
            }
    }
    status(L, "Connecting...");
    if (ble_connect(&L->hci, &nb.addr, nb.addr_type, &L->conn, 8000) < 0) return PL_E_CONNECT;
    gatt_init(&L->gatt, &L->hci, &L->conn);

    bool secure = false, paired_now = false;
    if (nb.keys.have_ltk) {
        status(L, "Securing the link...");
        int r = ble_encrypt(&L->hci, &L->conn, nb.keys.ltk, nb.keys.ediv, nb.keys.rand, 4000);
        if (r >= 0) secure = true;                                       /* (1: its event was lost; Lorax will tell) */
        else if (!ble_link_up(&L->hci, &L->conn)) return fail(L, PL_E_CONNECT);
        else if (r != -0x05 && r != -0x06 && r != -ETIMEDOUT) {          /* 0x02 etc.: the link died under us, the key is fine */
            LOG("securing failed (%d), not a key problem: keeping the key, connecting again\n", r);
            return fail(L, PL_E_CONNECT);
        }
        else { LOG("the stored key was refused (%d): pairing again\n", r); nb.keys.have_ltk = false; }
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
