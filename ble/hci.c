// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/*
 * hci.c - the HCI host: event queue, commands with retries, L2CAP reassembly / fragmentation with flow control,
 * LE scanning, connecting (with recovery of a link whose Connection Complete was lost), encryption.
 * Portable: the USB side is hci_usb.c on the PS5 and tests/sim.c on a PC.
 */
#include "hci.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>

#define LOG(...) fprintf(stderr, "[hci] " __VA_ARGS__)

/* ======================================================================== received data ======================== */

static void evq_push(hci_state_t *h, const uint8_t *e, int len) {
    if (h->evq_n == HCI_EVQ_LEN) { h->evq_h = (h->evq_h + 1) % HCI_EVQ_LEN; h->evq_n--; h->n_evt_dropped++; }
    hci_evt_t *q = &h->evq[(h->evq_h + h->evq_n) % HCI_EVQ_LEN];
    q->len = (uint16_t)len; memcpy(q->data, e, len);
    h->evq_n++;
}

/* One USB transfer can hold several events (an event whose length is a whole number of packets has no short packet
   to end the transfer, so the next event follows it in the same buffer). */
void hci_on_evt_buf(hci_state_t *h, const uint8_t *b, int len) {
    int off = 0;
    while (off + 2 <= len) {
        int elen = 2 + b[off + 1];
        if (off + elen > len) { h->n_evt_dropped++; return; }        /* cut short: the rest went to the kernel */
        const uint8_t *e = b + off;
        h->n_evt++;
        if (e[0] == HCI_EVT_NUM_COMP_PKTS && elen >= 3) {             /* ACL credits back; never queued */
            int n = e[2];
            for (int i = 0; i < n && 3 + i * 4 + 3 < elen; i++) {
                int done = e[3 + i * 4 + 2] | (e[3 + i * 4 + 3] << 8);
                h->acl_inflight -= done; if (h->acl_inflight < 0) h->acl_inflight = 0;
            }
        } else {
            if (e[0] == HCI_EVT_DISCONNECT_COMPLETE && elen >= 6 && e[2] == 0) {
                h->disc_seen = true; h->disc_handle = (e[3] | (e[4] << 8)) & 0x0FFF; h->disc_reason = e[5];
            }
            if (e[0] == HCI_EVT_HARDWARE_ERROR) LOG("controller reports a hardware error 0x%02x\n", elen > 2 ? e[2] : 0);
            evq_push(h, e, elen);
        }
        off += elen;
    }
}

static void pdu_deliver(hci_state_t *h) {
    uint16_t l2len = h->ra_buf[0] | (h->ra_buf[1] << 8);
    if (h->pq_n == HCI_PDUQ_LEN) { h->pq_h = (h->pq_h + 1) % HCI_PDUQ_LEN; h->pq_n--; h->n_pdu_dropped++; }
    l2cap_pdu_t *p = &h->pq[(h->pq_h + h->pq_n) % HCI_PDUQ_LEN];
    p->handle = h->ra_handle; p->cid = h->ra_buf[2] | (h->ra_buf[3] << 8); p->len = l2len;
    memcpy(p->data, h->ra_buf + 4, l2len);
    h->pq_n++;
    h->ra_busy = false; h->ra_len = 0;
}

/* ACL packets: handle + PB flag (2), length (2), data. A PDU may span packets: a start (PB 0b10 / 0b00) and
   continuations (PB 0b01). A lost fragment drops that PDU (the request above it is retried). */
void hci_on_acl_buf(hci_state_t *h, const uint8_t *b, int len) {
    int off = 0;
    while (off + 4 <= len) {
        uint16_t hf = b[off] | (b[off + 1] << 8), dlen = b[off + 2] | (b[off + 3] << 8);
        if (off + 4 + dlen > len) { h->ra_busy = false; h->n_frag_lost++; return; }
        const uint8_t *d = b + off + 4;
        uint16_t handle = hf & 0x0FFF; int pb = (hf >> 12) & 3;
        h->n_acl++;
        if (pb != 1) {                                                   /* start of a PDU */
            if (h->ra_busy) h->n_frag_lost++;
            h->ra_busy = false;
            if (dlen >= 4) {
                uint16_t need = 4 + (d[0] | (d[1] << 8));
                if (need <= sizeof h->ra_buf && dlen <= need) {
                    memcpy(h->ra_buf, d, dlen); h->ra_len = dlen; h->ra_need = need; h->ra_handle = handle;
                    h->ra_busy = true;
                } else h->n_frag_lost++;
            } else h->n_frag_lost++;
        } else if (h->ra_busy && handle == h->ra_handle && h->ra_len + dlen <= h->ra_need) {
            memcpy(h->ra_buf + h->ra_len, d, dlen); h->ra_len += dlen;
        } else { h->ra_busy = false; h->n_frag_lost++; }
        if (h->ra_busy && h->ra_len == h->ra_need) pdu_deliver(h);
        off += 4 + dlen;
    }
}

/* ======================================================================== events and commands ================== */

int hci_wait_evt(hci_state_t *h, hci_evt_match_t match, void *ctx, uint8_t *out, int out_max, int timeout_ms) {
    uint64_t end = hci_clock_ms() + (timeout_ms > 0 ? timeout_ms : 0);
    for (;;) {
        for (int i = 0; i < h->evq_n; i++) {
            hci_evt_t *e = &h->evq[(h->evq_h + i) % HCI_EVQ_LEN];
            if (!match(e->data, e->len, ctx)) continue;
            int n = e->len < out_max ? e->len : out_max;
            if (out) memcpy(out, e->data, n);
            int len = e->len;
            for (int j = i; j > 0; j--)                                  /* remove: shift the older ones up */
                h->evq[(h->evq_h + j) % HCI_EVQ_LEN] = h->evq[(h->evq_h + j - 1) % HCI_EVQ_LEN];
            h->evq_h = (h->evq_h + 1) % HCI_EVQ_LEN; h->evq_n--;
            return len;
        }
        uint64_t now = hci_clock_ms();
        if (now >= end) return -ETIMEDOUT;
        if (hci_usb_pump(h, (int)(end - now)) < 0) return -EIO;
    }
}

typedef struct { uint16_t op; } cmd_ctx_t;
static bool match_cmd(const uint8_t *e, int len, void *c) {
    uint16_t op = ((cmd_ctx_t *)c)->op;
    if (e[0] == HCI_EVT_CMD_COMPLETE && len >= 6) return (e[3] | (e[4] << 8)) == op;
    if (e[0] == HCI_EVT_CMD_STATUS && len >= 6) return (e[4] | (e[5] << 8)) == op;
    return false;
}

int hci_cmd(hci_state_t *h, uint16_t op, const void *params, uint8_t plen, uint8_t *ret, int ret_max,
            int timeout_ms, int retries) {
    uint8_t cmd[3 + 255];
    cmd[0] = op & 0xFF; cmd[1] = op >> 8; cmd[2] = plen;
    if (plen) memcpy(cmd + 3, params, plen);
    cmd_ctx_t ctx = { op };
    for (int attempt = 0; attempt <= retries; attempt++) {
        int r = hci_usb_cmd(h, cmd, 3 + plen);
        if (r < 0) { LOG("command 0x%04x: write failed (%d)\n", op, r); return r; }
        uint8_t e[HCI_MAX_EVT_LEN];
        int n = hci_wait_evt(h, match_cmd, &ctx, e, sizeof e, timeout_ms);
        if (n < 0) continue;                                             /* lost (or slow): send again */
        if (e[0] == HCI_EVT_CMD_STATUS) return e[2];
        int status = e[5];
        if (ret && n > 6) memcpy(ret, e + 6, (n - 6) < ret_max ? (n - 6) : ret_max);
        return status;
    }
    return -ETIMEDOUT;
}

/* ======================================================================== ACL ================================== */

int hci_send_acl(hci_state_t *h, uint16_t handle, uint16_t cid, const uint8_t *data, uint16_t len) {
    uint8_t pdu[4 + HCI_MAX_PDU];
    if (len > HCI_MAX_PDU) return -EMSGSIZE;
    pdu[0] = len & 0xFF; pdu[1] = len >> 8; pdu[2] = cid & 0xFF; pdu[3] = cid >> 8;
    memcpy(pdu + 4, data, len);
    int total = 4 + len, off = 0, frag = h->acl_len ? h->acl_len : 27;
    while (off < total) {
        int n = total - off < frag ? total - off : frag;
        /* flow control: at most acl_max_inflight packets in the controller. Its Number of Completed Packets events
           can be stolen too, so a credit we're still waiting for after 100 ms is assumed done (sent long ago). */
        uint64_t give_up = hci_clock_ms() + 100;
        while (h->acl_inflight >= h->acl_max_inflight) {
            uint64_t now = hci_clock_ms();
            if (now >= give_up) { h->acl_inflight--; break; }
            hci_usb_pump(h, (int)(give_up - now));
        }
        uint8_t pkt[4 + 512];
        uint16_t hf = (handle & 0x0FFF) | (off == 0 ? 0x0000 : 0x1000);   /* PB 0b00 first (LE), 0b01 continuation */
        pkt[0] = hf & 0xFF; pkt[1] = hf >> 8; pkt[2] = n & 0xFF; pkt[3] = n >> 8;
        memcpy(pkt + 4, pdu + off, n);
        int r = hci_usb_acl_out(h, pkt, 4 + n);
        if (r < 0) return r;
        h->acl_inflight++;
        off += n;
    }
    return 0;
}

int hci_recv_acl(hci_state_t *h, uint16_t *handle, uint16_t *cid, uint8_t *data, uint16_t *len, int timeout_ms) {
    uint64_t end = hci_clock_ms() + (timeout_ms > 0 ? timeout_ms : 0);
    for (;;) {
        if (h->pq_n) {
            l2cap_pdu_t *p = &h->pq[h->pq_h];
            uint16_t n = p->len < *len ? p->len : *len;
            *handle = p->handle; *cid = p->cid; memcpy(data, p->data, n); *len = n;
            h->pq_h = (h->pq_h + 1) % HCI_PDUQ_LEN; h->pq_n--;
            return 0;
        }
        uint64_t now = hci_clock_ms();
        if (now >= end) return -ETIMEDOUT;
        if (hci_usb_pump(h, (int)(end - now)) < 0) return -EIO;
    }
}

/* ======================================================================== setup ================================ */

int hci_find_function0(const uint8_t *cfg, int len) {
    int iface = -1, cur = -1, alt = 0, has82 = 0, has81 = 0, has01 = 0, found = -1, has85 = 0;
    for (int off = 0; off + 2 <= len && cfg[off] >= 2; off += cfg[off]) {
        const uint8_t *d = cfg + off;
        if (off + d[0] > len) break;
        if (d[1] == 4 && d[0] >= 9) {                                     /* interface */
            if (cur >= 0 && alt == 0 && has82 && has81 && has01) found = cur;
            cur = d[2]; alt = d[3]; has82 = has81 = has01 = 0;
        } else if (d[1] == 5 && d[0] >= 7 && cur >= 0) {                  /* endpoint */
            uint8_t a = d[2], t = d[3] & 3;
            if (a == 0x82 && t == 3) has82 = 1;
            if (a == 0x81 && t == 2) has81 = 1;
            if (a == 0x01 && t == 2) has01 = 1;
            if (a == 0x85 && t == 3) has85 = 1;
        }
    }
    if (cur >= 0 && alt == 0 && has82 && has81 && has01) found = cur;
    if (found >= 0 && has85) iface = found;
    return iface;
}

int hci_init(hci_state_t *h) {
    memset(h, 0, sizeof *h);
    h->fd = -1;
    int r = hci_usb_open(h);
    if (r < 0) return r;
    h->acl_len = 27; h->acl_max_inflight = 3;
    /* Never HCI_Reset here (the kernel shares this controller). Only what we need, and nothing fatal if an answer
       is lost: */
    uint8_t ret[16];
    if (hci_cmd(h, HCI_OP_READ_BD_ADDR, NULL, 0, ret, sizeof ret, 300, 4) == 0) memcpy(h->own_addr.addr, ret, 6);
    else LOG("couldn't read the controller's address\n");
    /* the default event mask plus LE Meta (bit 61): scan reports, connections */
    uint8_t mask[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x1F, 0x00, 0x20 };
    hci_cmd(h, HCI_OP_SET_EVENT_MASK, mask, 8, NULL, 0, 300, 3);
    uint8_t lemask[8] = { 0x1F, 0, 0, 0, 0, 0, 0, 0 };   /* conn complete, adv report, conn update, features, LTK req */
    hci_cmd(h, HCI_OP_LE_SET_EVENT_MASK, lemask, 8, NULL, 0, 300, 3);
    if (hci_cmd(h, HCI_OP_LE_READ_BUFFER_SIZE, NULL, 0, ret, sizeof ret, 300, 3) == 0) {
        uint16_t l = ret[0] | (ret[1] << 8); uint8_t n = ret[2];
        if (l) { h->acl_len = l; if (n && n < 3) h->acl_max_inflight = n; }
        else if (hci_cmd(h, HCI_OP_READ_BUFFER_SIZE, NULL, 0, ret, sizeof ret, 300, 3) == 0) {
            l = ret[0] | (ret[1] << 8); if (l) h->acl_len = l;
        }
    }
    if (h->acl_len > 251) h->acl_len = 251;
    h->initialized = true;
    LOG("ready: address %02X:%02X:%02X:%02X:%02X:%02X, ACL %u bytes x %d in flight, interface %u\n",
        h->own_addr.addr[5], h->own_addr.addr[4], h->own_addr.addr[3], h->own_addr.addr[2], h->own_addr.addr[1],
        h->own_addr.addr[0], h->acl_len, h->acl_max_inflight, h->iface);
    return 0;
}

void hci_close(hci_state_t *h) {
    if (h->fd >= 0 || h->initialized) hci_usb_close(h);
    h->initialized = false; h->fd = -1;
}

/* ======================================================================== scanning ============================= */

int ble_scan_start(hci_state_t *h, uint8_t scan_type, uint16_t interval, uint16_t window) {
    uint8_t off[2] = { 0, 0 };
    hci_cmd(h, HCI_OP_LE_SET_SCAN_EN, off, 2, NULL, 0, 300, 2);         /* parameters can't change while scanning */
    uint8_t p[7] = { scan_type, interval & 0xFF, interval >> 8, window & 0xFF, window >> 8, BLE_ADDR_PUBLIC, 0 };
    int r = hci_cmd(h, HCI_OP_LE_SET_SCAN_PARAM, p, 7, NULL, 0, 300, 3);
    if (r > 0) LOG("scan parameters: status 0x%02x\n", r);
    uint8_t on[2] = { 1, 0 };                                            /* enable, no duplicate filter */
    r = hci_cmd(h, HCI_OP_LE_SET_SCAN_EN, on, 2, NULL, 0, 300, 3);
    if (r > 0 && r != HCI_ERR_CMD_DISALLOWED) { LOG("scan enable: status 0x%02x\n", r); return -r; }
    return 0;                                                            /* (a lost answer: reports will tell) */
}

int ble_scan_stop(hci_state_t *h) {
    uint8_t off[2] = { 0, 0 };
    hci_cmd(h, HCI_OP_LE_SET_SCAN_EN, off, 2, NULL, 0, 300, 3);
    return 0;
}

/* the Lorax service, as it appears in advertising data (little-endian) */
static const uint8_t LORAX_SVC_LE[16] = { 0xd5, 0x5d, 0xd1, 0x5d, 0x8f, 0xd7, 0x2e, 0xa9,
                                          0x8a, 0x47, 0x8a, 0xea, 0x7f, 0x96, 0x76, 0xe2 };

void ble_parse_adv(ble_adv_report_t *r) {
    r->has_name = r->has_company = r->has_lorax_uuid = false; r->name[0] = 0; r->flags = 0; r->mfg_len = 0;
    for (int i = 0; i < r->data_len; ) {
        int len = r->data[i];
        if (len == 0 || i + 1 + len > r->data_len) break;             /* an AD structure: length, type, value */
        uint8_t type = r->data[i + 1]; const uint8_t *v = r->data + i + 2; int vlen = len - 1;
        if ((type == 0x08 || type == 0x09) && vlen > 0) {
            int n = vlen < 31 ? vlen : 31; memcpy(r->name, v, n); r->name[n] = 0; r->has_name = true;
        } else if (type == 0xFF && vlen >= 2) {
            r->company_id = v[0] | (v[1] << 8); r->has_company = true;
            r->mfg_len = (uint8_t)(vlen - 2 < (int)sizeof r->mfg ? vlen - 2 : (int)sizeof r->mfg); memcpy(r->mfg, v + 2, r->mfg_len);
        } else if (type == 0x01 && vlen >= 1) {
            r->flags = v[0];
        } else if ((type == 0x06 || type == 0x07) && vlen >= 16) {
            for (int k = 0; k + 16 <= vlen; k += 16) if (!memcmp(v + k, LORAX_SVC_LE, 16)) r->has_lorax_uuid = true;
        }
        i += 1 + len;
    }
}

static bool match_adv(const uint8_t *e, int len, void *c) {
    (void)c; return e[0] == HCI_EVT_LE_META && len >= 4 && e[2] == HCI_LE_ADV_REPORT;
}

static int parse_adv_event(const uint8_t *e, int len, ble_adv_report_t *out, int max) {
    int n = e[3], off = 4, count = 0;
    for (int i = 0; i < n && count < max; i++) {
        if (off + 9 > len) break;
        ble_adv_report_t *r = &out[count];
        memset(r, 0, sizeof *r);
        r->evt_type = e[off]; r->addr_type = e[off + 1]; memcpy(r->addr.addr, e + off + 2, 6);
        int dl = e[off + 8]; off += 9;
        if (off + dl + 1 > len) break;
        r->data_len = dl > 31 ? 31 : dl; memcpy(r->data, e + off, r->data_len);
        off += dl; r->rssi = (int8_t)e[off++];
        ble_parse_adv(r);
        count++;
    }
    return count;
}

int ble_scan_get_reports(hci_state_t *h, ble_adv_report_t *reports, int max_reports, int timeout_ms) {
    uint8_t e[HCI_MAX_EVT_LEN];
    int count = 0, n = hci_wait_evt(h, match_adv, NULL, e, sizeof e, timeout_ms);
    while (n > 0 && count < max_reports) {
        count += parse_adv_event(e, n, reports + count, max_reports - count);
        n = hci_wait_evt(h, match_adv, NULL, e, sizeof e, 0);              /* whatever else is already here */
    }
    return count;
}

/* ======================================================================== connections ========================== */

typedef struct { const bdaddr_t *peer; } conn_ctx_t;
static bool match_conn(const uint8_t *e, int len, void *c) {
    if (e[0] != HCI_EVT_LE_META || len < 14) return false;
    if (e[2] != HCI_LE_CONN_COMPLETE && e[2] != HCI_LE_ENHANCED_CONN_COMPLETE) return false;
    const bdaddr_t *p = ((conn_ctx_t *)c)->peer;
    return e[3] != 0 || !memcmp(e + 8, p->addr, 6);                      /* a failure, or our peer */
}

/* A link the controller has but whose Connection Complete we never saw: try likely handles with Read RSSI (answers
   "unknown connection" for a handle that isn't in use). Controllers number LE links from 0x0000, 0x0040, 0x0080... */
static int find_lost_link(hci_state_t *h) {
    static const uint16_t base[] = { 0x0000, 0x0040, 0x0080, 0x0100, 0x0200, 0x0800, 0x0E00 };
    for (unsigned b = 0; b < sizeof base / sizeof base[0]; b++)
        for (uint16_t k = 0; k < 8; k++) {
            uint16_t hd = base[b] + k; uint8_t p[2] = { hd & 0xFF, hd >> 8 }, ret[4];
            int r = hci_cmd(h, HCI_OP_READ_RSSI, p, 2, ret, sizeof ret, 150, 2);
            if (r == 0) { LOG("found a link we lost track of: handle 0x%04x\n", hd); return hd; }
        }
    return -1;
}

static void drop_link(hci_state_t *h, uint16_t handle) {
    ble_conn_t c = { .handle = handle, .connected = true };
    ble_disconnect(h, &c);
}

int ble_connect(hci_state_t *h, const bdaddr_t *addr, uint8_t addr_type, ble_conn_t *conn, int timeout_ms) {
    uint8_t p[25] = {
        0x60, 0x00, 0x30, 0x00,               /* scan interval 60 ms, window 30 ms */
        0x00, addr_type, 0, 0, 0, 0, 0, 0,    /* no filter list; peer type + address (below) */
        BLE_ADDR_PUBLIC,
        0x18, 0x00, 0x28, 0x00,               /* connection interval 30..50 ms (1.0.1's: steady with the DualSense) */
        0x00, 0x00, 0x58, 0x02,               /* latency 0, supervision timeout 6 s */
        0x00, 0x00, 0x00, 0x00 };
    memcpy(p + 6, addr->addr, 6);
    memset(conn, 0, sizeof *conn);
    conn_ctx_t ctx = { addr };
    for (int attempt = 0; attempt < 2; attempt++) {
        uint8_t e[HCI_MAX_EVT_LEN];
        bool got = false;
        int st = hci_cmd(h, HCI_OP_LE_CREATE_CONN, p, sizeof p, NULL, 0, 500, 2);
        if (st == HCI_ERR_CMD_DISALLOWED) {                             /* one is already pending: ours, resent */
            if (hci_wait_evt(h, match_conn, &ctx, e, sizeof e, timeout_ms) > 0 && e[3] == 0) got = true;
            else { hci_cmd(h, HCI_OP_LE_CREATE_CONN_CANCEL, NULL, 0, NULL, 0, 300, 2); continue; }
        } else if (st == HCI_ERR_CONN_EXISTS) {                          /* a link from an earlier run */
            int hd = find_lost_link(h);
            if (hd >= 0) drop_link(h, (uint16_t)hd);
            continue;
        } else if (st > 0) { LOG("create connection: status 0x%02x\n", st); return -st; }
        if (got || hci_wait_evt(h, match_conn, &ctx, e, sizeof e, timeout_ms) > 0) {
            if (e[3] != 0) {
                if (e[3] == HCI_ERR_CONN_EXISTS) { int hd = find_lost_link(h); if (hd >= 0) drop_link(h, (uint16_t)hd); continue; }
                LOG("connection failed: 0x%02x\n", e[3]); return -e[3];
            }
            conn->handle = (e[4] | (e[5] << 8)) & 0x0FFF;
            int o = e[2] == HCI_LE_ENHANCED_CONN_COMPLETE ? 26 : 14;     /* (the enhanced one has two more addresses first) */
            conn->interval = e[o] | (e[o + 1] << 8); conn->latency = e[o + 2] | (e[o + 3] << 8); conn->timeout = e[o + 4] | (e[o + 5] << 8);
        } else {
            /* nothing: out of range, or the Connection Complete went to the kernel. Cancel tells them apart. */
            int st2 = hci_cmd(h, HCI_OP_LE_CREATE_CONN_CANCEL, NULL, 0, NULL, 0, 300, 3);
            if (st2 != HCI_ERR_CMD_DISALLOWED) {                         /* cancelled: it really didn't connect */
                hci_wait_evt(h, match_conn, &ctx, e, sizeof e, 500);     /* the "cancelled" completion */
                if (st2 == 0) { LOG("no answer from the device\n"); return -ETIMEDOUT; }
            }
            int hd = find_lost_link(h);                                  /* it connected; we missed the event */
            if (hd < 0) { LOG("connected, but the link's handle is unknown\n"); return -ETIMEDOUT; }
            conn->handle = (uint16_t)hd;
        }
        memcpy(conn->peer.addr, addr->addr, 6); conn->peer_type = addr_type;
        conn->connected = true; conn->encrypted = false;
        if (h->disc_seen && h->disc_handle == conn->handle) h->disc_seen = false;
        h->acl_inflight = 0;   /* (queued PDUs stay: on USB the device's first ATT packet can beat this event) */
        LOG("connected: handle 0x%04x, interval %.2f ms, latency %u, timeout %u ms\n", conn->handle, conn->interval * 1.25,
            conn->latency, conn->timeout * 10u);
        return 0;
    }
    return -ETIMEDOUT;
}

typedef struct { uint16_t handle; } h_ctx_t;
static bool match_disc(const uint8_t *e, int len, void *c) {
    return e[0] == HCI_EVT_DISCONNECT_COMPLETE && len >= 6 && ((e[3] | (e[4] << 8)) & 0x0FFF) == ((h_ctx_t *)c)->handle;
}

int ble_disconnect(hci_state_t *h, ble_conn_t *conn) {
    if (!conn->connected) return 0;
    uint8_t p[3] = { conn->handle & 0xFF, conn->handle >> 8, HCI_ERR_REMOTE_USER_TERM };
    int st = hci_cmd(h, HCI_OP_DISCONNECT, p, 3, NULL, 0, 500, 2);
    if (st == 0 || st == -ETIMEDOUT) { h_ctx_t c = { conn->handle }; hci_wait_evt(h, match_disc, &c, NULL, 0, 2000); }
    conn->connected = false; conn->encrypted = false;
    return 0;
}

bool ble_link_up(hci_state_t *h, ble_conn_t *conn) {
    if (conn->connected && h->disc_seen && h->disc_handle == conn->handle) {
        LOG("link lost: reason 0x%02x\n", h->disc_reason);
        conn->connected = false; conn->encrypted = false;
    }
    return conn->connected;
}

int ble_read_rssi(hci_state_t *h, ble_conn_t *conn, int8_t *rssi) {
    uint8_t p[2] = { conn->handle & 0xFF, conn->handle >> 8 }, ret[4] = { 0 };
    int st = hci_cmd(h, HCI_OP_READ_RSSI, p, 2, ret, sizeof ret, 300, 2);
    if (st == 0) *rssi = (int8_t)ret[2];
    return st;
}

static bool match_enc(const uint8_t *e, int len, void *c) {
    uint16_t hd = ((h_ctx_t *)c)->handle;
    if (e[0] == HCI_EVT_ENCRYPTION_CHANGE && len >= 6) return ((e[3] | (e[4] << 8)) & 0x0FFF) == hd;
    if (e[0] == HCI_EVT_ENC_KEY_REFRESH && len >= 5) return ((e[3] | (e[4] << 8)) & 0x0FFF) == hd;
    return false;
}

int ble_encrypt(hci_state_t *h, ble_conn_t *conn, const uint8_t ltk[16], uint16_t ediv, const uint8_t rand[8],
                int timeout_ms) {
    uint8_t p[28];
    p[0] = conn->handle & 0xFF; p[1] = conn->handle >> 8;
    memcpy(p + 2, rand, 8); p[10] = ediv & 0xFF; p[11] = ediv >> 8; memcpy(p + 12, ltk, 16);
    int st = hci_cmd(h, HCI_OP_LE_START_ENCRYPTION, p, sizeof p, NULL, 0, 500, 1);
    if (st > 0) { LOG("start encryption: status 0x%02x\n", st); return -st; }
    h_ctx_t c = { conn->handle }; uint8_t e[HCI_MAX_EVT_LEN];
    if (hci_wait_evt(h, match_enc, &c, e, sizeof e, timeout_ms) < 0) {
        if (!ble_link_up(h, conn)) return -HCI_ERR_CONN_TIMEOUT;
        return 1;                                                        /* no event: lost, most likely */
    }
    if (e[2] != 0) { LOG("encryption failed: 0x%02x\n", e[2]); return -e[2]; }
    if (e[0] == HCI_EVT_ENCRYPTION_CHANGE && e[5] == 0) return -HCI_ERR_KEY_MISSING;
    conn->encrypted = true;
    return 0;
}
