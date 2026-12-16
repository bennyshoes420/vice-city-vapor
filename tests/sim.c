// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/*
 * sim.c - a PC stand-in for the PS5's Bluetooth controller 0 and a Puffco Peak Pro, behind hci_usb_*.
 * Virtual time: hci_clock_ms() only moves when the host waits, so timeouts cost nothing to run.
 *
 * Controller: scanning, LE connections, LE encryption, 27-byte ACL buffers (forces L2CAP fragmentation both ways),
 *   Number of Completed Packets. Loss: each event / ACL transfer to the host is dropped with sim.loss_evt / loss_acl,
 *   like the kernel taking it; sim.drop_conn_complete drops the next LE Connection Complete on purpose.
 * Device: GATT table with the Lorax service; reads / CCCD writes need encryption; legacy Just Works SMP responder
 *   that distributes an LTK; Lorax server (SHA-256 unlock, ReadShort / WriteShort, heat cycle preheat -> active ->
 *   fade); sends its own ATT MTU request and an SMP Security Request after connecting, and drops the link if the MTU
 *   request isn't answered within 30 s.
 */
#include "sim.h"
#include "hci.h"
#include "smp.h"
#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

sim_t sim;
static uint64_t vclock = 1000;
uint64_t hci_clock_ms(void) { return vclock; }

/* ---- delivery queue (controller -> host) ---- */
typedef struct { uint64_t t; int acl; int len; uint8_t d[300]; } dl_t;
static dl_t q[1024]; static int qn;
static void sched(int acl, const uint8_t *d, int len, int delay) {
    if (qn == 1024) { fprintf(stderr, "sim: queue full\n"); exit(2); }
    dl_t *x = &q[qn++]; x->t = vclock + delay; x->acl = acl; x->len = len; memcpy(x->d, d, len);
}
static double rnd(void) { return (double)rand() / RAND_MAX; }

/* ---- events ---- */
static void evt(const uint8_t *e, int len, int delay) { sched(0, e, len, delay); }
static void cc(uint16_t op, uint8_t st, const uint8_t *ret, int n) {
    uint8_t e[64] = { 0x0E, (uint8_t)(4 + n), 1, op & 0xFF, op >> 8, st }; if (n) memcpy(e + 6, ret, n); evt(e, 6 + n, 2);
}
static void cs(uint16_t op, uint8_t st) { uint8_t e[6] = { 0x0F, 4, st, 1, op & 0xFF, op >> 8 }; evt(e, 6, 2); }

/* ---- the device ---- */
#define H 0x0040
static uint8_t DEV_ADDR[6] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0xC6 };
static const uint8_t HOST_ADDR[6] = { 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6 };
static struct {
    bool connected, pending, enc, scanning, notify_reply, notify_event, authed, mtu_answered;
    uint64_t conn_at, adv_next, mtu_deadline;
    uint8_t preq[7], pres[7], mconfirm[16], srand[16], stk[16]; int smp_step;
    uint8_t seed[16];
    /* host -> device reassembly */
    uint8_t rx[700]; int rx_len, rx_need;
    /* Lorax data */
    float bat, temp, tcmd, ptemp, ptime; uint8_t state, profile, stealth, lantern, bright[4], ltrn[8];
    uint64_t heat_t0; float heat_len; int boosts;
} D;

static void dev_send(uint16_t cid, const uint8_t *pdu, int len) {           /* fragment to 27-byte ACL packets */
    uint8_t l2[700]; l2[0] = len & 0xFF; l2[1] = len >> 8; l2[2] = cid & 0xFF; l2[3] = cid >> 8; memcpy(l2 + 4, pdu, len);
    int total = 4 + len;
    for (int off = 0, i = 0; off < total; i++) {
        int n = total - off < 27 ? total - off : 27;
        uint16_t hf = H | (off ? 0x1000 : 0x2000);
        uint8_t p[40] = { hf & 0xFF, hf >> 8, (uint8_t)n, 0 }; memcpy(p + 4, l2 + off, n);
        sched(1, p, 4 + n, 20 + i); off += n;
    }
}
static void dev_disconnect(uint8_t reason) {
    if (!D.connected) return;
    uint8_t e[6] = { 0x05, 4, 0, H & 0xFF, H >> 8, reason }; evt(e, 6, 5);
    D.connected = D.enc = D.notify_reply = D.notify_event = D.authed = false; D.smp_step = 0; sim.disconnects++;
}

/* heat cycle, from virtual time */
static void heat_update(void) {
    if (!D.heat_t0) return;
    double t = (vclock - D.heat_t0) / 1000.0;
    if (t < 3) { D.state = 7; D.temp = 25 + (D.ptemp - 25) * (float)(t / 3); D.tcmd = D.ptemp; }
    else if (t < 3 + D.heat_len) { D.state = 8; D.temp = D.ptemp; D.tcmd = D.ptemp; }
    else if (t < 6 + D.heat_len) { D.state = 9; D.temp = D.ptemp - 20; D.tcmd = 0; }
    else { D.state = 5; D.temp = 30; D.tcmd = 0; D.heat_t0 = 0; }
}

static void lorax_reply(uint16_t seq, uint8_t status, const void *data, int n) {
    uint8_t p[3 + 3 + 200] = { 0x1B, 0x16, 0x00, seq & 0xFF, seq >> 8, status };
    if (n) memcpy(p + 6, data, n);
    if (D.notify_reply) dev_send(4, p, 6 + n);
}

/* a heat profile's lamp as the Peak Pro keeps it: CBOR {"note": <100 chars>, "lamp": {"name": "solid", "param":
   {"color": h'e61919', "colorLen": 1}}}. The note pushes the colour past the first 125-byte read. Profile 1: purple,
   as a "#b700ff" text in an array (how puffcoble writes one) */
static int colr_blob(uint8_t *o, int profile) {
    int n = 0;
    o[n++] = 0xA2;
    o[n++] = 0x64; memcpy(o + n, "note", 4); n += 4;
    o[n++] = 0x78; o[n++] = 100; memset(o + n, 'x', 100); n += 100;
    o[n++] = 0x64; memcpy(o + n, "lamp", 4); n += 4;
    o[n++] = 0xA2;
    o[n++] = 0x64; memcpy(o + n, "name", 4); n += 4;
    o[n++] = 0x65; memcpy(o + n, "solid", 5); n += 5;
    o[n++] = 0x65; memcpy(o + n, "param", 5); n += 5;
    o[n++] = 0xA2;
    o[n++] = 0x65; memcpy(o + n, "color", 5); n += 5;
    if (profile == 1) { o[n++] = 0x81; o[n++] = 0x67; memcpy(o + n, "#b700ff", 7); n += 7; }
    else { o[n++] = 0x43; o[n++] = 0xe6; o[n++] = 0x19; o[n++] = 0x19; }
    o[n++] = 0x68; memcpy(o + n, "colorLen", 8); n += 8;
    o[n++] = 0x01;
    return n;
}

/* the 4 saved heat profiles (/u/app/hc/<slot>/...); /p/app/thc/... is the selected one's */
static struct { char name[24]; float temp, time, intn; uint8_t colr[256]; int colr_len; } HC[4];
static void hc_reset(void) {
    static const char *names[4] = { "Cloud", "Sunset", "Flavor", "Hot" };
    static const float temps[4] = { 251.67f, 260, 232, 290 }, times[4] = { 45, 60, 30, 50 }, vap[4] = { 1.5f, 1.0f, 0, 0.5f };
    for (int i = 0; i < 4; i++) {
        snprintf(HC[i].name, sizeof HC[i].name, "%s", names[i]); HC[i].temp = temps[i]; HC[i].time = times[i]; HC[i].intn = vap[i];
        HC[i].colr_len = colr_blob(HC[i].colr, i == 1);
    }
}
static int hc_slot(const char *path, const char **leaf) {
    if (strncmp(path, "/u/app/hc/", 10) || path[10] < '0' || path[10] > '3' || path[11] != '/') return -1;
    *leaf = path + 12; return path[10] - '0';
}

static int path_read(const char *path, uint8_t *out) {
    heat_update();
    const char *leaf; int slot = hc_slot(path, &leaf);
    if (slot >= 0) {
        if (!strcmp(leaf, "name")) { strcpy((char *)out, HC[slot].name); return (int)strlen(HC[slot].name) + 1; }
        if (!strcmp(leaf, "temp")) { memcpy(out, &HC[slot].temp, 4); return 4; }
        if (!strcmp(leaf, "time")) { memcpy(out, &HC[slot].time, 4); return 4; }
        if (!strcmp(leaf, "intn")) { memcpy(out, &HC[slot].intn, 4); return 4; }
        if (!strcmp(leaf, "colr")) { memcpy(out, HC[slot].colr, HC[slot].colr_len); return HC[slot].colr_len; }
        return -1;
    }
    if (!strcmp(path, "/p/app/thc/colr")) { memcpy(out, HC[D.profile].colr, HC[D.profile].colr_len); return HC[D.profile].colr_len; }
#define F(p, v) if (!strcmp(path, p)) { float _f = (v); memcpy(out, &_f, 4); return 4; }
#define B(p, v) if (!strcmp(path, p)) { out[0] = (v); return 1; }
#define S(p, v) if (!strcmp(path, p)) { strcpy((char *)out, v); return (int)strlen(v); }
    F("/p/bat/soc", D.bat) F("/p/bat/cap", 3000.0f) F("/p/app/htr/temp", D.temp) F("/p/app/htr/tcmd", D.tcmd)
    F("/p/app/thc/temp", D.ptemp) F("/p/app/thc/time", D.ptime)
    B("/p/bat/chg/stat", 0) B("/p/app/stat/id", D.state) B("/p/app/hcs", D.profile) B("/u/app/ui/stlm", D.stealth)
    B("/p/app/ltrn/cmd", D.lantern) B("/p/htr/chmt", 3) F("/p/app/odom/0/nc", 1234.0f)
    S("/u/sys/name", "Peak Pro Sim") S("/p/sys/fw/ver", "1.2.3") S("/p/app/thc/name", HC[D.profile].name)
    if (!strcmp(path, "/u/app/ui/lbrt")) { memcpy(out, D.bright, 4); return 4; }
    F("/p/app/info/drem", 17.6f) F("/p/app/info/dpd", 7.2f)
    if (!strcmp(path, "/p/app/ltrn/colr")) { memcpy(out, D.ltrn, 8); return 8; }
#undef F
#undef B
#undef S
    return -1;
}

static void lorax_cmd(const uint8_t *c, int n) {
    if (n < 3) return;
    uint16_t seq = c[0] | (c[1] << 8); uint8_t op = c[2]; const uint8_t *b = c + 3; int bl = n - 3;
    sim.lorax_cmds++;
    if (getenv("SIMTRACE")) fprintf(stderr, "  sim t=%llu lorax op 0x%02x seq %u authed %d notify %d enc %d\n", (unsigned long long)vclock, op, seq, D.authed, D.notify_reply, D.enc);
    if (op == 0x00) { for (int i = 0; i < 16; i++) D.seed[i] = (uint8_t)rand(); lorax_reply(seq, 0, D.seed, 16); return; }
    if (op == 0x01) {
        static const uint8_t K[16] = { 0x64, 0xC6, 0x45, 0x62, 0x56, 0xF2, 0x6F, 0x5B, 0x1C, 0xA1, 0x27, 0x37, 0xA5, 0xDD, 0x71, 0xFB };
        uint8_t in[32], h[32]; memcpy(in, K, 16); memcpy(in + 16, D.seed, 16); sha256(in, 32, h);
        D.authed = bl == 16 && !memcmp(b, h, 16); lorax_reply(seq, D.authed ? 0 : 0x05, NULL, 0); return;
    }
    if (!D.authed) { lorax_reply(seq, 0x0A, NULL, 0); return; }
    if (op == 0x02) { uint8_t l[6] = { 125, 0, 4, 0, 4, 0 }; lorax_reply(seq, 0, l, 6); return; }
    if (op == 0x10 && bl >= 4) {
        char path[128]; int pl = bl - 4 < 127 ? bl - 4 : 127; memcpy(path, b + 4, pl); path[pl] = 0;
        int off = b[0] | (b[1] << 8), maxl = b[2] | (b[3] << 8); uint8_t v[512];
        int got = path_read(path, v);
        if (got < 0) { lorax_reply(seq, 0x02, NULL, 0); return; }
        got = got > off ? got - off : 0;
        lorax_reply(seq, 0, v + off, got < maxl ? got : maxl); return;
    }
    if (op == 0x11 && bl >= 4) {
        const char *path = (const char *)b + 3; int pl = (int)strnlen(path, bl - 3); const uint8_t *v = b + 3 + pl + 1;
        int vl = bl - 3 - pl - 1, off = b[0] | (b[1] << 8);
        if (vl < 1) { lorax_reply(seq, 0x03, NULL, 0); return; }
        const char *leaf; int slot = hc_slot(path, &leaf);
        sim.writes++;
        if (slot >= 0) {
            float f = 0; if (vl >= 4) memcpy(&f, v, 4);
            if (!strcmp(leaf, "name") && !off) { int n = vl < 23 ? vl : 23; memcpy(HC[slot].name, v, n); HC[slot].name[n] = 0; }
            else if (!strcmp(leaf, "temp") && vl == 4) HC[slot].temp = f;
            else if (!strcmp(leaf, "time") && vl == 4) HC[slot].time = f;
            else if (!strcmp(leaf, "intn") && vl == 4) HC[slot].intn = f;
            else if (!strcmp(leaf, "colr") && off + vl <= (int)sizeof HC[slot].colr) {
                memcpy(HC[slot].colr + off, v, vl); if (off + vl > HC[slot].colr_len) HC[slot].colr_len = off + vl;
            } else { lorax_reply(seq, 0x03, NULL, 0); return; }
            lorax_reply(seq, 0, NULL, 0); return;
        }
        if (!strcmp(path, "/p/app/mc")) {
            sim.last_mc = v[0];
            if (v[0] == 7) { D.heat_t0 = vclock; D.heat_len = D.ptime; D.boosts = 0; }
            if (v[0] == 8) { D.heat_t0 = 0; D.state = 5; D.tcmd = 0; }
            if (v[0] == 9) { D.heat_len += 15; sim.boosts++; }
            if (v[0] == 0) { lorax_reply(seq, 0, NULL, 0); dev_disconnect(0x13); return; }
        } else if (!strcmp(path, "/p/app/hcs") && v[0] < 4) { D.profile = v[0]; D.ptemp = HC[v[0]].temp; D.ptime = HC[v[0]].time; }
        else if (!strcmp(path, "/u/app/ui/stlm")) D.stealth = v[0];
        else if (!strcmp(path, "/p/app/ltrn/cmd")) D.lantern = v[0];
        else if (!strcmp(path, "/u/app/ui/lbrt") && vl >= 4) memcpy(D.bright, v, 4);
        else if (!strcmp(path, "/p/app/ltrn/colr") && vl >= 8) memcpy(D.ltrn, v, 8);
        else { lorax_reply(seq, 0x02, NULL, 0); return; }
        lorax_reply(seq, 0, NULL, 0); return;
    }
    lorax_reply(seq, 0x01, NULL, 0);
}

/* ATT: GAP 0x01..0x05, Lorax 0x10..0x1F, another service 0x20..0x25 */
static const char *SVC = "e276967f-ea8a-478a-a92e-d78f5dd15dd5";
static void uuid_le(const char *s, uint8_t *o) { uint8_t r[16]; int n = 0; for (int i = 0; s[i] && n < 16; ) { if (s[i] == '-') { i++; continue; } sscanf(s + i, "%2hhx", &r[n++]); i += 2; } for (int i = 0; i < 16; i++) o[i] = r[15 - i]; }
static struct { uint16_t decl, val; uint8_t props; const char *uuid; } CH[] = {
    { 0x11, 0x12, 0x02, "05434bca-cc7f-4ef6-bbb3-b1c520b9800c" },   /* version: read, encrypted */
    { 0x13, 0x14, 0x04, "60133d5c-5727-4f2c-9697-d842c5292a3c" },   /* command: write without response */
    { 0x15, 0x16, 0x10, "8dc5ec05-8f7d-45ad-99db-3fbde65dbd9c" },   /* reply: notify, CCCD 0x17 */
    { 0x18, 0x19, 0x10, "43312cd1-7d34-46ce-a7d3-0a98fd9b4cb8" } }; /* event: notify, CCCD 0x1A */

static void att_err(uint8_t op, uint16_t h, uint8_t e) { uint8_t p[5] = { 1, op, h & 0xFF, h >> 8, e }; dev_send(4, p, 5); }

static void att_rx(const uint8_t *d, int n) {
    uint8_t op = d[0], r[200];
    if (op == 0x03) { D.mtu_answered = true; return; }                  /* our own MTU request was answered */
    if (op == 0x01) return;
    if (op == 0x02) { uint8_t m[3] = { 0x03, 247, 0 }; dev_send(4, m, 3); return; }
    if (op == 0x06 && n >= 23) {                                       /* find primary service by UUID */
        uint8_t u[16]; uuid_le(SVC, u);
        if (!memcmp(d + 7, u, 16)) { uint8_t p[5] = { 0x07, 0x10, 0, 0x1F, 0 }; dev_send(4, p, 5); }
        else att_err(op, 1, 0x0A);
        return;
    }
    if (op == 0x08 && n >= 7) {                                        /* characteristics: two per response */
        uint16_t s = d[1] | (d[2] << 8), e = d[3] | (d[4] << 8); int k = 2, cnt = 0;
        r[0] = 0x09; r[1] = 21;
        for (unsigned i = 0; i < 4 && cnt < 2; i++)
            if (CH[i].decl >= s && CH[i].decl <= e) {
                r[k] = CH[i].decl; r[k + 1] = 0; r[k + 2] = CH[i].props; r[k + 3] = CH[i].val; r[k + 4] = 0;
                uuid_le(CH[i].uuid, r + k + 5); k += 21; cnt++;
            }
        if (!cnt) att_err(op, s, 0x0A); else dev_send(4, r, k);
        return;
    }
    if (op == 0x04 && n >= 5) {                                        /* find information: the CCCDs */
        uint16_t s = d[1] | (d[2] << 8), e = d[3] | (d[4] << 8); int k = 2;
        r[0] = 0x05; r[1] = 1;
        uint16_t cccd[2] = { 0x17, 0x1A };
        for (int i = 0; i < 2; i++) if (cccd[i] >= s && cccd[i] <= e) { r[k] = (uint8_t)cccd[i]; r[k + 1] = 0; r[k + 2] = 0x02; r[k + 3] = 0x29; k += 4; }
        if (k == 2) att_err(op, s, 0x0A); else dev_send(4, r, k);
        return;
    }
    if (op == 0x0A && n >= 3) {
        uint16_t h = d[1] | (d[2] << 8);
        if (h == 0x12) { if (!D.enc) { att_err(op, h, 0x0F); sim.refused_unencrypted++; return; } uint8_t p[3] = { 0x0B, 2, 0 }; dev_send(4, p, 3); }
        else att_err(op, h, 0x01);
        return;
    }
    if (op == 0x12 && n >= 5) {
        uint16_t h = d[1] | (d[2] << 8);
        if (h != 0x17 && h != 0x1A) { att_err(op, h, 0x03); return; }
        if (!D.enc) { att_err(op, h, 0x0F); sim.refused_unencrypted++; return; }
        if (h == 0x17) D.notify_reply = d[3] & 1; else D.notify_event = d[3] & 1;
        uint8_t p[1] = { 0x13 }; dev_send(4, p, 1);
        return;
    }
    if (op == 0x52 && n >= 3) {
        uint16_t h = d[1] | (d[2] << 8);
        if (h == 0x14 && D.enc) lorax_cmd(d + 3, n - 3);
        return;
    }
}

/* SMP responder: legacy Just Works */
static void smp_send(const uint8_t *p, int n) { dev_send(6, p, n); }
static void smp_rx(const uint8_t *d, int n) {
    if (d[0] == 0x08 && n >= 17 && D.smp_step == 5) return;            /* the host's IRK */
    if (d[0] == 0x09 && n >= 8 && D.smp_step == 5) { if (!memcmp(d + 2, HOST_ADDR, 6)) sim.host_identity++; return; }
    if (d[0] == 0x01 && n >= 7) {                                      /* Pairing Request */
        sim.pair_requests++;
        if (!sim.pairable) { uint8_t f[2] = { 0x05, 0x05 }; smp_send(f, 2); return; }
        memcpy(D.preq, d, 7);
        uint8_t p[7] = { 0x02, 0x03, 0x00, 0x09 /* bonding + SC: legacy is still chosen, we didn't ask for SC */,
                         16, (uint8_t)(d[5] & 0x02), (uint8_t)(d[6] & 0x03) };   /* like a Peak Pro: ids both ways */
        memcpy(D.pres, p, 7); smp_send(p, 7); D.smp_step = 1; return;
    }
    if (d[0] == 0x03 && n >= 17 && D.smp_step >= 1) {                 /* the host's confirm: answer with ours */
        memcpy(D.mconfirm, d + 1, 16);
        if (D.smp_step == 1) for (int i = 0; i < 16; i++) D.srand[i] = (uint8_t)rand();
        uint8_t tk[16] = { 0 }, sc[17] = { 0x03 };
        smp_c1(tk, D.srand, D.preq, D.pres, 0, HOST_ADDR, 1, DEV_ADDR, sc + 1);
        smp_send(sc, 17); D.smp_step = 2; return;
    }
    if (d[0] == 0x04 && n >= 17 && D.smp_step >= 2) {                 /* the host's random: check, answer with ours */
        uint8_t tk[16] = { 0 }, chk[16];
        smp_c1(tk, d + 1, D.preq, D.pres, 0, HOST_ADDR, 1, DEV_ADDR, chk);
        if (memcmp(chk, D.mconfirm, 16)) { uint8_t f[2] = { 0x05, 0x04 }; smp_send(f, 2); sim.confirm_failures++; return; }
        smp_s1(tk, D.srand, d + 1, D.stk);
        uint8_t sr[17] = { 0x04 }; memcpy(sr + 1, D.srand, 16); smp_send(sr, 17); D.smp_step = 3; return;
    }
}

static void dev_rx(uint16_t cid, const uint8_t *d, int n) {
    if (!D.connected || n < 1) return;
    if (cid == 4) att_rx(d, n); else if (cid == 6) smp_rx(d, n);
}

/* ---- controller commands ---- */
int hci_usb_cmd(hci_state_t *h, const uint8_t *c, int len) {
    (void)h;
    uint16_t op = c[0] | (c[1] << 8); const uint8_t *p = c + 3; (void)len;
    sim.cmds++;
    switch (op) {
    case HCI_OP_READ_BD_ADDR: cc(op, 0, HOST_ADDR, 6); break;
    case HCI_OP_SET_EVENT_MASK: case HCI_OP_LE_SET_EVENT_MASK: cc(op, 0, NULL, 0); break;
    case HCI_OP_LE_READ_BUFFER_SIZE: { uint8_t r[3] = { 27, 0, 4 }; cc(op, 0, r, 3); break; }
    case HCI_OP_LE_SET_SCAN_PARAM: cc(op, D.scanning ? 0x0C : 0, NULL, 0); break;
    case HCI_OP_LE_SET_SCAN_EN: D.scanning = p[0]; D.adv_next = vclock + 30; cc(op, 0, NULL, 0); break;
    case HCI_OP_LE_CREATE_CONN:
        if (D.connected) { cs(op, sim.conn_exists_in_cs ? 0x0B : 0); if (!sim.conn_exists_in_cs) { uint8_t e[21] = { 0x3E, 19, 0x01, 0x0B }; evt(e, 21, 30); } break; }
        if (D.pending) { cs(op, 0x0C); break; }
        if (!sim.in_range || memcmp(p + 6, DEV_ADDR, 6)) { cs(op, 0); D.pending = true; break; }   /* never completes */
        cs(op, 0); D.pending = false; D.connected = true; D.enc = false; D.conn_at = vclock; D.mtu_answered = false;
        D.mtu_deadline = vclock + 30000; D.rx_len = 0; D.smp_step = 0;
        if (!sim.drop_conn_complete) {
            uint8_t e[21] = { 0x3E, 19, 0x01, 0, H & 0xFF, H >> 8, 0, 1 }; memcpy(e + 8, DEV_ADDR, 6); evt(e, 21, 80);
        } else sim.drop_conn_complete = 0;
        { uint8_t m[3] = { 0x02, 247, 0 }; dev_send(4, m, 3); }          /* the device's MTU request */
        { uint8_t s[2] = { 0x0B, 0x01 }; dev_send(6, s, 2); }            /* and a Security Request */
        break;
    case HCI_OP_LE_CREATE_CONN_CANCEL:
        if (D.pending) { D.pending = false; cc(op, 0, NULL, 0); uint8_t e[21] = { 0x3E, 19, 0x01, 0x02 }; evt(e, 21, 10); }
        else cc(op, 0x0C, NULL, 0);
        break;
    case HCI_OP_READ_RSSI: { uint16_t hd = p[0] | (p[1] << 8); uint8_t r[3] = { p[0], p[1], (uint8_t)-60 };
        sim.rssi_probes++; cc(op, D.connected && hd == H ? 0 : 0x02, r, 3); break; }
    case HCI_OP_DISCONNECT: { uint16_t hd = (p[0] | (p[1] << 8)) & 0x0FFF; bool ours = D.connected && hd == H;
        cs(op, ours ? 0 : 0x02); if (ours) dev_disconnect(0x16); break; }
    case HCI_OP_LE_START_ENCRYPTION: {
        cs(op, D.connected ? 0 : 0x02);
        const uint8_t *rand8 = p + 2, *ltk = p + 12; uint16_t ediv = p[10] | (p[11] << 8);
        bool ok = false;
        if (D.smp_step == 3 && !memcmp(ltk, D.stk, 16)) {             /* STK during pairing: then key distribution */
            ok = true; D.smp_step = 4;
            for (int i = 0; i < 16; i++) sim.dev_ltk[i] = (uint8_t)rand();
            for (int i = 0; i < 8; i++) sim.dev_rand[i] = (uint8_t)rand();
            sim.dev_ediv = (uint16_t)rand(); sim.dev_bonded = true;
        } else if (sim.dev_bonded && !memcmp(ltk, sim.dev_ltk, 16) && ediv == sim.dev_ediv && !memcmp(rand8, sim.dev_rand, 8)) ok = true;
        uint8_t e[6] = { 0x08, 4, ok ? 0 : 0x06, H & 0xFF, H >> 8, ok ? 1 : 0 }; evt(e, 6, 60);
        if (ok) { D.enc = true; sim.encryptions++; }
        if (ok && D.smp_step == 4) {
            uint8_t ei[17] = { 0x06 }; memcpy(ei + 1, sim.dev_ltk, 16); smp_send(ei, 17);
            uint8_t mi[11] = { 0x07, sim.dev_ediv & 0xFF, sim.dev_ediv >> 8 }; memcpy(mi + 3, sim.dev_rand, 8); smp_send(mi, 11);
            if (D.pres[6] & 0x02) {
                uint8_t ii[17] = { 0x08 }; memset(ii + 1, 0x42, 16); smp_send(ii, 17);
                uint8_t ia[8] = { 0x09, 1 }; memcpy(ia + 2, DEV_ADDR, 6); smp_send(ia, 8);
            }
            D.smp_step = 5;
        }
        break; }
    default: cc(op, 0x01, NULL, 0); break;
    }
    return 0;
}

int hci_usb_acl_out(hci_state_t *h, const uint8_t *pkt, int len) {
    (void)h;
    if (len < 4) return -EINVAL;
    uint16_t hf = pkt[0] | (pkt[1] << 8); int n = pkt[2] | (pkt[3] << 8), pb = (hf >> 12) & 3;
    sim.acl_out++;
    if (n > 27) { sim.oversize_acl++; }
    if (pb == 2) sim.bad_pb++;                                          /* hosts must use 0b00 on LE */
    { uint8_t e[7] = { 0x13, 5, 1, H & 0xFF, H >> 8, 1, 0 }; evt(e, 7, 10); }
    if (!D.connected || (hf & 0x0FFF) != H) return 0;
    if (pb == 0) { D.rx_len = 0; D.rx_need = 4 + (pkt[4] | (pkt[5] << 8)); }
    if (D.rx_len + n > (int)sizeof D.rx) { D.rx_len = 0; return 0; }
    memcpy(D.rx + D.rx_len, pkt + 4, n); D.rx_len += n;
    if (D.rx_len == D.rx_need) { dev_rx(D.rx[2] | (D.rx[3] << 8), D.rx + 4, D.rx_need - 4); D.rx_len = 0; }
    return 0;
}

static void tick(void) {
    if (D.scanning && vclock >= D.adv_next && sim.in_range && !D.connected) {
        /* an advertisement with the name and, in the same report for brevity, the Lorax service UUID */
        uint8_t e[64] = { 0x3E, 0, 0x02, 1, 0x04, 1 }; memcpy(e + 6, DEV_ADDR, 6);
        uint8_t ad[48]; int k = 0;
        const char *nm = sim.adv_name ? sim.adv_name : "Peak Pro"; int nl = (int)strlen(nm); if (nl > 11) nl = 11;
        static int alt;
        if (!sim.adv_no_uuid && (alt++ & 1)) {
            /* every other report, a scan response with Puffco's manufacturer data: 02 02 .. in pairing mode (an unpaired
               sim device is held there), 02 01 .. otherwise */
            uint8_t m[] = { 6, 0xFF, 0x03, 0x0C, 0x02, (uint8_t)(sim.dev_bonded ? 0x01 : 0x02), 0x4E }; memcpy(ad, m, 7); k = 7;
            e[4] = 0x04;
        } else {
            ad[k++] = (uint8_t)(nl + 1); ad[k++] = 0x09; memcpy(ad + k, nm, nl); k += nl;
            if (!sim.adv_no_uuid) { ad[k++] = 17; ad[k++] = 0x07; uuid_le(SVC, ad + k); k += 16; }
        }
        if (sim.puffco_oui) { DEV_ADDR[5] = 0x84; DEV_ADDR[4] = 0x2E; DEV_ADDR[3] = 0x14; }
        else { DEV_ADDR[5] = 0xC6; DEV_ADDR[4] = 0x55; DEV_ADDR[3] = 0x44; }
        memcpy(e + 6, DEV_ADDR, 6);
        e[12] = (uint8_t)k; memcpy(e + 13, ad, k); e[13 + k] = (uint8_t)-55; e[1] = (uint8_t)(12 + k);
        evt(e, 14 + k, 0); D.adv_next = vclock + 100;
        /* and a TV nobody wants */
        uint8_t t[32] = { 0x3E, 18, 0x02, 1, 0, 0, 1, 2, 3, 4, 5, 6, 6, 5, 0x09, 'B', 'R', 'A', 'V', (uint8_t)-70 };
        evt(t, 20, 1);
    }
    if (D.connected && !D.mtu_answered && vclock > D.mtu_deadline) { sim.att_timeouts++; dev_disconnect(0x22); }
}

void hci_usb_queued(int *evt, int *acl) { *evt = 48; *acl = 16; }

int hci_usb_pump(hci_state_t *h, int timeout_ms) {
    if (timeout_ms < 0) timeout_ms = 0;
    uint64_t limit = vclock + timeout_ms;
    for (;;) {
        tick();
        uint64_t tmin = UINT64_MAX; for (int i = 0; i < qn; i++) if (q[i].t < tmin) tmin = q[i].t;
        uint64_t next_tick = D.scanning ? D.adv_next : UINT64_MAX;
        uint64_t next = tmin < next_tick ? tmin : next_tick;
        if (next > limit) { vclock = limit; tick(); return 0; }
        if (next > vclock) vclock = next;
        tick();
        int n = 0;
        for (int i = 0; i < qn; ) {
            if (q[i].t > vclock) { i++; continue; }
            dl_t x = q[i]; memmove(&q[i], &q[i + 1], (qn - i - 1) * sizeof q[0]); qn--;
            bool lost = x.acl ? rnd() < sim.loss_acl : rnd() < sim.loss_evt;
            if (getenv("SIMTRACE") && x.acl) fprintf(stderr, "  sim t=%llu acl->host %d bytes cid %u op 0x%02x%s\n", (unsigned long long)vclock, x.len, x.d[6] | (x.d[7] << 8), x.len > 8 ? x.d[8] : 0, lost ? " LOST" : "");
            if (lost) { sim.lost++; continue; }
            if (x.acl) hci_on_acl_buf(h, x.d, x.len); else hci_on_evt_buf(h, x.d, x.len);
            n++;
        }
        if (n) return n;
    }
}

int hci_usb_open(hci_state_t *h) { h->fd = 3; return sim.no_controller ? -ENODEV : 0; }
void hci_usb_close(hci_state_t *h) { h->fd = -1; }

void sim_reset_device(void) {
    memset(&D, 0, sizeof D);
    D.bat = 81.5f; D.temp = 25; D.state = 5; D.ptemp = 251.67f; D.ptime = 45; memset(D.bright, 200, 4); hc_reset();
    qn = 0;
}
void sim_power_off(void) { dev_disconnect(0x13); }
void sim_advance(int ms) { vclock += ms; }
int sim_state(void) { heat_update(); return D.state; }
bool sim_link_encrypted(void) { return D.connected && D.enc; }
void sim_forget_bond(void) { sim.dev_bonded = false; }
