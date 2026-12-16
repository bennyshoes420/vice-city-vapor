// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/* gatt.c - GATT client: discovery, read / write, notifications, with retries for responses the kernel took. */
#include "gatt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#define LOG(...) fprintf(stderr, "[gatt] " __VA_ARGS__)
#define REQ_TIMEOUT_MS 1500
#define REQ_ATTEMPTS   5
#define OUR_MTU        185

/* ---- UUIDs ---- */
uuid128_t uuid128_from_str(const char *s) {
    uuid128_t u; uint8_t raw[16]; int n = 0;
    memset(&u, 0, sizeof u);
    for (int i = 0; s[i] && s[i + 1] && n < 16; ) {
        if (s[i] == '-') { i++; continue; }
        char hx[3] = { s[i], s[i + 1], 0 };
        raw[n++] = (uint8_t)strtoul(hx, NULL, 16); i += 2;
    }
    for (int i = 0; i < 16; i++) u.bytes[15 - i] = raw[i];
    return u;
}
bool uuid128_equal(const uuid128_t *a, const uuid128_t *b) { return !memcmp(a->bytes, b->bytes, 16); }
void uuid128_to_str(const uuid128_t *u, char *out, int n) {
    const uint8_t *b = u->bytes;
    snprintf(out, n, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             b[15], b[14], b[13], b[12], b[11], b[10], b[9], b[8], b[7], b[6], b[5], b[4], b[3], b[2], b[1], b[0]);
}
static void uuid_from_att(uuid128_t *u, const uint8_t *p, int len) {   /* 2 or 16 bytes */
    static const uint8_t base[16] = { 0xFB, 0x34, 0x9B, 0x5F, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00, 0, 0, 0, 0 };
    if (len == 16) { memcpy(u->bytes, p, 16); return; }
    memcpy(u->bytes, base, 16); u->bytes[12] = p[0]; u->bytes[13] = p[1];
}

/* ---- sending and the unsolicited side ---- */
static int att_send(gatt_client_t *gc, const uint8_t *d, uint16_t len) {
    return hci_send_acl(gc->hci, gc->conn->handle, L2CAP_CID_ATT, d, len);
}

static void att_error(gatt_client_t *gc, uint8_t op, uint16_t handle, uint8_t err) {
    uint8_t e[5] = { ATT_OP_ERROR_RSP, op, handle & 0xFF, handle >> 8, err };
    att_send(gc, e, 5);
}

/* L2CAP LE signalling: the device asking for other connection parameters (Connection Parameter Update Request). Left
   unanswered, a Peak Pro (PS5 test 2026-12-16) dropped the link 30 s after every connect with reason
   0x3b (unacceptable connection parameters). Accept and apply them; reject anything out of the spec's ranges. */
static void le_signal(gatt_client_t *gc, const uint8_t *d, uint16_t len) {
    uint8_t code = d[0], id = d[1]; uint16_t dl = d[2] | (d[3] << 8);
    if (code == 0x12 && dl >= 8 && len >= 12) {
        uint16_t imin = d[4] | (d[5] << 8), imax = d[6] | (d[7] << 8), lat = d[8] | (d[9] << 8), to = d[10] | (d[11] << 8);
        bool ok = imin >= 6 && imin <= imax && imax <= 3200 && lat <= 499 && to >= 10 && to <= 3200
                  && to * 10u > (1u + lat) * imax * 1.25 * 2;
        /* EXPERIMENT: turn down anything faster than 30 ms. At 15 ms the PS5's chip (shared with the DualSense) lost
           the link every few seconds at times (41 drops in 6 min); 1.0.1 at 30-50 ms never dropped */
        if (ok && imax < 24) ok = false;
        uint8_t rsp[6] = { 0x13, id, 2, 0, ok ? 0 : 1, 0 };
        hci_send_acl(gc->hci, gc->conn->handle, L2CAP_CID_LE_SIG, rsp, sizeof rsp);
        LOG("connection parameters asked: interval %.2f-%.2f ms, latency %u, timeout %u ms: %s\n", imin * 1.25, imax * 1.25, lat, to * 10u,
            ok ? "accepted" : "rejected");
        /* exactly what it asked: a Peak Pro checks the timeout too, and asked again and again while it was another
           (test12 gave it 6 s); and no update when the link already has them (each one is a chance to lose the link) */
        ble_conn_t *cn = gc->conn;
        if (ok && cn->interval >= imin && cn->interval <= imax && cn->latency == lat && cn->timeout == to) {
            LOG("the link already has them\n");
        } else if (ok) {
            uint16_t h = gc->conn->handle;
            uint8_t p[14] = { h & 0xFF, h >> 8, imin & 0xFF, imin >> 8, imax & 0xFF, imax >> 8, lat & 0xFF, lat >> 8,
                              to & 0xFF, to >> 8, 0, 0, 0, 0 };
            int r = hci_cmd(gc->hci, HCI_OP_LE_CONN_UPDATE, p, sizeof p, NULL, 0, 300, 1);
            if (r) LOG("connection update: status %d\n", r);
            else { cn->interval = imax; cn->latency = lat; cn->timeout = to; }   /* (its completion isn't waited for) */
        }
    } else if (code == 0x12 || code == 0x14 || code == 0x16 || code == 0x17) {   /* other requests we don't serve */
        uint8_t rej[6] = { 0x01, id, 2, 0, 0, 0 };                                /* Command Reject: not understood */
        hci_send_acl(gc->hci, gc->conn->handle, L2CAP_CID_LE_SIG, rej, sizeof rej);
    }
}

void gatt_on_pdu(gatt_client_t *gc, uint16_t cid, const uint8_t *d, uint16_t len) {
    if (cid == L2CAP_CID_LE_SIG && len >= 4) { le_signal(gc, d, len); return; }
    if (cid != L2CAP_CID_ATT || len < 1) return;                         /* SMP outside pairing: ignored */
    uint8_t op = d[0];
    if ((op == ATT_OP_HANDLE_NOTIFY || op == ATT_OP_HANDLE_INDICATE) && len >= 3) {
        uint16_t h = d[1] | (d[2] << 8);
        if (op == ATT_OP_HANDLE_INDICATE) { uint8_t c = ATT_OP_HANDLE_CONFIRM; att_send(gc, &c, 1); }
        for (int i = 0; i < gc->notify_count; i++)
            if (gc->notify_regs[i].handle == h) { gc->notify_regs[i].cb(h, d + 3, len - 3, gc->notify_regs[i].user); break; }
        return;
    }
    /* the device asking us (we have no attributes) */
    if (op == ATT_OP_MTU_REQ && len >= 3) {
        uint16_t theirs = d[1] | (d[2] << 8);
        uint8_t r[3] = { ATT_OP_MTU_RSP, OUR_MTU & 0xFF, OUR_MTU >> 8 };
        att_send(gc, r, 3);
        uint16_t m = theirs < OUR_MTU ? theirs : OUR_MTU;
        if (m >= 23) gc->mtu = m;
        return;
    }
    uint16_t h = len >= 3 ? (d[1] | (d[2] << 8)) : 0;
    switch (op) {
    case ATT_OP_FIND_INFO_REQ: case ATT_OP_FIND_BY_TYPE_REQ: case ATT_OP_READ_BY_TYPE_REQ: case ATT_OP_READ_BY_GROUP_REQ:
        att_error(gc, op, h, ATT_ERR_ATTR_NOT_FOUND); break;
    case ATT_OP_READ_REQ: case 0x0C: case ATT_OP_WRITE_REQ: case 0x16:
        att_error(gc, op, h, ATT_ERR_INVALID_HANDLE); break;
    case 0x0E: case 0x18: case 0x20:
        att_error(gc, op, 0, ATT_ERR_REQ_NOT_SUPP); break;
    default: break;                                                      /* commands, confirmations: nothing */
    }
}

/* Send a request and wait for its response (or an Error Response to it). Lost: send it again. */
static int att_request(gatt_client_t *gc, const uint8_t *req, uint16_t req_len, uint8_t *rsp, uint16_t *rsp_len) {
    uint16_t cap = *rsp_len;
    for (int attempt = 0; attempt < REQ_ATTEMPTS; attempt++) {
        if (!ble_link_up(gc->hci, gc->conn)) return -ENOTCONN;
        if (attempt) gc->n_retries++;
        int r = att_send(gc, req, req_len);
        if (r < 0) return r;
        uint64_t end = hci_clock_ms() + REQ_TIMEOUT_MS;
        for (;;) {
            uint64_t now = hci_clock_ms();
            if (now >= end) break;
            if (!ble_link_up(gc->hci, gc->conn)) return -ENOTCONN;
            uint16_t handle, cid, len = cap;
            if (hci_recv_acl(gc->hci, &handle, &cid, rsp, &len, (int)(end - now)) < 0) continue;
            if (handle != gc->conn->handle) continue;
            if (cid == L2CAP_CID_ATT && len >= 1) {
                if (rsp[0] == req[0] + 1) { *rsp_len = len; return 0; }
                if (rsp[0] == ATT_OP_ERROR_RSP && len >= 5 && rsp[1] == req[0]) return GATT_ATT_ERR(rsp[4]);
            }
            gatt_on_pdu(gc, cid, rsp, len);
        }
    }
    return -ETIMEDOUT;
}

/* ---- API ---- */
int gatt_init(gatt_client_t *gc, hci_state_t *hci, ble_conn_t *conn) {
    memset(gc, 0, sizeof *gc);
    gc->hci = hci; gc->conn = conn; gc->mtu = 23;
    return 0;
}
void gatt_close(gatt_client_t *gc) { hci_state_t *h = gc->hci; ble_conn_t *c = gc->conn; gatt_init(gc, h, c); }

int gatt_exchange_mtu(gatt_client_t *gc, uint16_t mtu) {
    uint8_t req[3] = { ATT_OP_MTU_REQ, mtu & 0xFF, mtu >> 8 }, rsp[HCI_MAX_PDU]; uint16_t n = sizeof rsp;
    int r = att_request(gc, req, 3, rsp, &n);
    if (r < 0) return r;
    if (n >= 3) { uint16_t s = rsp[1] | (rsp[2] << 8); gc->mtu = s < mtu ? s : mtu; if (gc->mtu < 23) gc->mtu = 23; }
    LOG("MTU %u\n", gc->mtu);
    return 0;
}

static void discover_cccds(gatt_client_t *gc, gatt_service_t *svc) {
    for (int i = 0; i < svc->char_count; i++) {
        gatt_char_t *ch = &svc->chars[i];
        if (!(ch->properties & (GATT_PROP_NOTIFY | GATT_PROP_INDICATE))) continue;
        uint16_t start = ch->value_handle + 1;
        uint16_t end = i + 1 < svc->char_count ? svc->chars[i + 1].decl_handle - 1 : svc->end_handle;
        while (start && start <= end && !ch->cccd_handle) {
            uint8_t req[5] = { ATT_OP_FIND_INFO_REQ, start & 0xFF, start >> 8, end & 0xFF, end >> 8 }, rsp[HCI_MAX_PDU];
            uint16_t n = sizeof rsp;
            if (att_request(gc, req, 5, rsp, &n) < 0 || n < 2) break;
            int step = rsp[1] == 1 ? 4 : 18, last = 0;
            for (int off = 2; off + step <= n; off += step) {
                uint16_t h = rsp[off] | (rsp[off + 1] << 8); last = h;
                if (rsp[1] == 1 && (rsp[off + 2] | (rsp[off + 3] << 8)) == GATT_UUID_CCCD) { ch->cccd_handle = h; break; }
            }
            if (!last || last >= end) break;
            start = (uint16_t)(last + 1);
        }
    }
}

static int discover_chars(gatt_client_t *gc, gatt_service_t *svc) {
    svc->char_count = 0;
    uint16_t start = svc->start_handle;
    while (start && start <= svc->end_handle && svc->char_count < GATT_MAX_CHARS) {
        uint8_t req[7] = { ATT_OP_READ_BY_TYPE_REQ, start & 0xFF, start >> 8, svc->end_handle & 0xFF, svc->end_handle >> 8,
                           GATT_UUID_CHARACTERISTIC & 0xFF, GATT_UUID_CHARACTERISTIC >> 8 }, rsp[HCI_MAX_PDU];
        uint16_t n = sizeof rsp;
        int r = att_request(gc, req, 7, rsp, &n);
        if (r == GATT_ATT_ERR(ATT_ERR_ATTR_NOT_FOUND)) break;                /* the end */
        if (r < 0) return r;
        int alen = rsp[1];
        if (alen != 7 && alen != 21) break;
        uint16_t last = 0;
        for (int off = 2; off + alen <= n && svc->char_count < GATT_MAX_CHARS; off += alen) {
            gatt_char_t *ch = &svc->chars[svc->char_count++];
            memset(ch, 0, sizeof *ch);
            ch->decl_handle = rsp[off] | (rsp[off + 1] << 8);
            ch->properties = rsp[off + 2];
            ch->value_handle = rsp[off + 3] | (rsp[off + 4] << 8);
            uuid_from_att(&ch->uuid, rsp + off + 5, alen - 5);
            last = ch->decl_handle;
        }
        if (!last) break;
        start = (uint16_t)(last + 1);
    }
    discover_cccds(gc, svc);
    return svc->char_count;
}

gatt_service_t *gatt_discover_service(gatt_client_t *gc, const uuid128_t *uuid) {
    uint8_t req[7 + 16] = { ATT_OP_FIND_BY_TYPE_REQ, 0x01, 0x00, 0xFF, 0xFF,
                            GATT_UUID_PRIMARY_SERVICE & 0xFF, GATT_UUID_PRIMARY_SERVICE >> 8 }, rsp[HCI_MAX_PDU];
    memcpy(req + 7, uuid->bytes, 16);
    uint16_t n = sizeof rsp;
    int r = att_request(gc, req, sizeof req, rsp, &n);
    if (r < 0 || n < 5) { LOG("service not found (%d)\n", r); return NULL; }
    if (gc->service_count >= GATT_MAX_SERVICES) gc->service_count = 0;
    gatt_service_t *svc = &gc->services[gc->service_count++];
    memset(svc, 0, sizeof *svc);
    svc->uuid = *uuid;
    svc->start_handle = rsp[1] | (rsp[2] << 8); svc->end_handle = rsp[3] | (rsp[4] << 8);
    if (discover_chars(gc, svc) <= 0) { LOG("no characteristics in 0x%04x..0x%04x\n", svc->start_handle, svc->end_handle); return NULL; }
    LOG("service 0x%04x..0x%04x: %d characteristics\n", svc->start_handle, svc->end_handle, svc->char_count);
    return svc;
}

gatt_char_t *gatt_find_char(gatt_service_t *svc, const uuid128_t *uuid) {
    for (int i = 0; svc && i < svc->char_count; i++) if (uuid128_equal(&svc->chars[i].uuid, uuid)) return &svc->chars[i];
    return NULL;
}

int gatt_read(gatt_client_t *gc, uint16_t handle, uint8_t *buf, uint16_t buf_len, uint16_t *out_len) {
    uint8_t req[3] = { ATT_OP_READ_REQ, handle & 0xFF, handle >> 8 }, rsp[HCI_MAX_PDU]; uint16_t n = sizeof rsp;
    int r = att_request(gc, req, 3, rsp, &n);
    if (r < 0) return r;
    uint16_t d = n - 1 < buf_len ? n - 1 : buf_len;
    memcpy(buf, rsp + 1, d); *out_len = d;
    return 0;
}

int gatt_write_req(gatt_client_t *gc, uint16_t handle, const uint8_t *data, uint16_t len) {
    uint8_t req[3 + HCI_MAX_PDU], rsp[HCI_MAX_PDU]; uint16_t n = sizeof rsp;
    if (len + 3 > gc->mtu) return -EMSGSIZE;
    req[0] = ATT_OP_WRITE_REQ; req[1] = handle & 0xFF; req[2] = handle >> 8; memcpy(req + 3, data, len);
    return att_request(gc, req, 3 + len, rsp, &n);
}

int gatt_write_cmd(gatt_client_t *gc, uint16_t handle, const uint8_t *data, uint16_t len) {
    uint8_t req[3 + HCI_MAX_PDU];
    if (len + 3 > gc->mtu) return -EMSGSIZE;
    if (!ble_link_up(gc->hci, gc->conn)) return -ENOTCONN;
    req[0] = ATT_OP_WRITE_CMD; req[1] = handle & 0xFF; req[2] = handle >> 8; memcpy(req + 3, data, len);
    return att_send(gc, req, 3 + len);
}

int gatt_subscribe_notify(gatt_client_t *gc, gatt_char_t *ch, gatt_notify_cb_t cb, void *user) {
    if (!ch->cccd_handle) { LOG("no CCCD for 0x%04x\n", ch->value_handle); return -ENOENT; }
    uint8_t val[2] = { (ch->properties & GATT_PROP_NOTIFY) ? 0x01 : 0x02, 0x00 };
    int r = gatt_write_req(gc, ch->cccd_handle, val, 2);
    if (r < 0) return r;
    for (int i = 0; i < gc->notify_count; i++)
        if (gc->notify_regs[i].handle == ch->value_handle) { gc->notify_regs[i].cb = cb; gc->notify_regs[i].user = user; return 0; }
    if (gc->notify_count < GATT_MAX_NOTIFY_CB)
        gc->notify_regs[gc->notify_count++] = (gatt_notify_reg_t){ ch->value_handle, cb, user };
    return 0;
}

int gatt_process_notifications(gatt_client_t *gc, int timeout_ms) {
    if (!ble_link_up(gc->hci, gc->conn)) return -ENOTCONN;
    uint8_t d[HCI_MAX_PDU]; uint16_t handle, cid, len = sizeof d;
    if (hci_recv_acl(gc->hci, &handle, &cid, d, &len, timeout_ms) < 0) return ble_link_up(gc->hci, gc->conn) ? 0 : -ENOTCONN;
    if (handle == gc->conn->handle) gatt_on_pdu(gc, cid, d, len);
    return 1;
}
