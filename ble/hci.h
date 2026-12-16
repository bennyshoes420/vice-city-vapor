// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/*
 * hci.h - Bluetooth LE host on the PS5's own Bluetooth chip, over raw USB HCI.
 *
 * The PS5's wireless chip is one USB device (/dev/ugen0.2) with two Bluetooth controllers:
 *   function 0  events 0x82 (interrupt IN), ACL in 0x81, ACL out 0x01   <- ours
 *   function 1  events 0x85, ACL in 0x84, ACL out 0x04                  <- the DualSense: never touched
 * Commands go out on the control pipe (class request, bRequest 0). The kernel driver stays attached and keeps polling
 * the same endpoints, so it "steals" some of our events and ACL packets. To cope we keep many reads queued, retry
 * commands and requests, and never rely on any single event arriving.
 * Rules from the GhostTooth notes: never send HCI_Reset, never detach or unbind an interface (DualSense dies).
 * Only one payload may drive controller 0 at a time.
 *
 * Layers: hci_usb.c (the USB pipes; replaced by tests/sim.c on a PC) -> hci.c (events, commands, ACL, LE link).
 * Everything here runs on one thread (the app's Bluetooth worker).
 */
#ifndef PUFFCO_HCI_H
#define PUFFCO_HCI_H

#include <stdint.h>
#include <stdbool.h>

/* ---- HCI opcodes (OGF << 10 | OCF) ---- */
#define HCI_OPCODE(ogf, ocf)          ((uint16_t)(((ogf) << 10) | (ocf)))
#define HCI_OP_DISCONNECT             HCI_OPCODE(0x01, 0x0006)
#define HCI_OP_SET_EVENT_MASK         HCI_OPCODE(0x03, 0x0001)
#define HCI_OP_READ_BUFFER_SIZE       HCI_OPCODE(0x04, 0x0005)
#define HCI_OP_READ_BD_ADDR           HCI_OPCODE(0x04, 0x0009)
#define HCI_OP_READ_RSSI              HCI_OPCODE(0x05, 0x0005)
#define HCI_OP_LE_SET_EVENT_MASK      HCI_OPCODE(0x08, 0x0001)
#define HCI_OP_LE_READ_BUFFER_SIZE    HCI_OPCODE(0x08, 0x0002)
#define HCI_OP_LE_SET_SCAN_PARAM      HCI_OPCODE(0x08, 0x000B)
#define HCI_OP_LE_SET_SCAN_EN         HCI_OPCODE(0x08, 0x000C)
#define HCI_OP_LE_CREATE_CONN         HCI_OPCODE(0x08, 0x000D)
#define HCI_OP_LE_CREATE_CONN_CANCEL  HCI_OPCODE(0x08, 0x000E)
#define HCI_OP_LE_START_ENCRYPTION    HCI_OPCODE(0x08, 0x0019)
#define HCI_OP_LE_CONN_UPDATE         HCI_OPCODE(0x08, 0x0013)

/* ---- events ---- */
#define HCI_EVT_DISCONNECT_COMPLETE   0x05
#define HCI_EVT_ENCRYPTION_CHANGE     0x08
#define HCI_EVT_CMD_COMPLETE          0x0E
#define HCI_EVT_CMD_STATUS            0x0F
#define HCI_EVT_HARDWARE_ERROR        0x10
#define HCI_EVT_NUM_COMP_PKTS         0x13
#define HCI_EVT_ENC_KEY_REFRESH       0x30
#define HCI_EVT_LE_META               0x3E
#define HCI_LE_CONN_COMPLETE          0x01
#define HCI_LE_ADV_REPORT             0x02
#define HCI_LE_ENHANCED_CONN_COMPLETE 0x0A

/* ---- status codes ---- */
#define HCI_SUCCESS                   0x00
#define HCI_ERR_UNKNOWN_CONN          0x02
#define HCI_ERR_KEY_MISSING           0x06
#define HCI_ERR_CONN_EXISTS           0x0B
#define HCI_ERR_CMD_DISALLOWED        0x0C
#define HCI_ERR_CONN_TIMEOUT          0x08
#define HCI_ERR_REMOTE_USER_TERM      0x13
#define HCI_ERR_UNKNOWN_CONN_ID       0x02

#define BLE_ADDR_PUBLIC     0x00
#define BLE_ADDR_RANDOM     0x01
#define BLE_SCAN_PASSIVE    0x00
#define BLE_SCAN_ACTIVE     0x01

#define L2CAP_CID_ATT       0x0004
#define L2CAP_CID_SMP       0x0006
#define L2CAP_CID_LE_SIG    0x0005

#define HCI_MAX_EVT_LEN     (2 + 255)
#define HCI_MAX_PDU         600          /* L2CAP PDU (ATT MTU 517 + header) */
#define HCI_EVQ_LEN         48
#define HCI_PDUQ_LEN        24
#define BLE_MAX_ADV_REPORTS 8

typedef struct { uint8_t addr[6]; } __attribute__((packed)) bdaddr_t;   /* little-endian, as in HCI */

typedef struct {
    uint8_t   evt_type, addr_type;
    bdaddr_t  addr;
    uint8_t   data_len, data[31];
    int8_t    rssi;
    char      name[32];                 /* parsed */
    uint16_t  company_id;
    uint8_t   flags, mfg_len, mfg[24];  /* AD flags (0x01 limited / 0x02 general discoverable...); manufacturer data after the company id */
    bool      has_name, has_company, has_lorax_uuid;
} ble_adv_report_t;

typedef struct {
    uint16_t  handle;
    bdaddr_t  peer;
    uint8_t   peer_type;
    bool      connected, encrypted;
    uint16_t  interval, latency, timeout;   /* the link's parameters now (1.25 ms, events, 10 ms units) */
} ble_conn_t;

typedef struct { uint16_t len; uint8_t data[HCI_MAX_EVT_LEN]; } hci_evt_t;
typedef struct { uint16_t handle, cid, len; uint8_t data[HCI_MAX_PDU]; } l2cap_pdu_t;

typedef struct {
    /* transport (hci_usb.c / sim.c) */
    int       fd;
    uint16_t  iface;                    /* function 0's interface number (control request wIndex) */
    bool      initialized;
    /* controller */
    bdaddr_t  own_addr;
    uint16_t  acl_len;                  /* max ACL payload per packet to the controller (LE buffers) */
    /* received events, oldest first */
    hci_evt_t evq[HCI_EVQ_LEN]; int evq_h, evq_n;
    /* received L2CAP PDUs, oldest first */
    l2cap_pdu_t pq[HCI_PDUQ_LEN]; int pq_h, pq_n;
    /* L2CAP reassembly of one PDU at a time */
    uint8_t   ra_buf[4 + HCI_MAX_PDU]; uint16_t ra_len, ra_need, ra_handle; bool ra_busy;
    /* ACL flow control: packets handed to the controller and not yet reported done (Number of Completed Packets) */
    int       acl_inflight, acl_max_inflight;
    /* a Disconnection Complete seen for this handle (any time, even when nobody was waiting for it) */
    bool      disc_seen; uint16_t disc_handle; uint8_t disc_reason;
    /* counters, for the log */
    uint32_t  n_evt, n_acl, n_evt_dropped, n_pdu_dropped, n_frag_lost;
} hci_state_t;

/* ---- transport, hci_usb.c (tests/sim.c on a PC) ---- */
int  hci_usb_open(hci_state_t *h);                                  /* 0 or -errno */
void hci_usb_close(hci_state_t *h);
int  hci_usb_cmd(hci_state_t *h, const uint8_t *cmd, int len);      /* opcode(2) len(1) params; 0 or -errno */
int  hci_usb_acl_out(hci_state_t *h, const uint8_t *pkt, int len); /* one ACL packet (header + data); 0 or -errno */
void hci_usb_queued(int *evt, int *acl);                            /* reads queued now (for the log) */
int  hci_usb_pump(hci_state_t *h, int timeout_ms);                  /* waits for transfers, feeds hci_on_*; >0 got data */
uint64_t hci_clock_ms(void);                                        /* monotonic milliseconds (virtual in the simulator) */
/* called by the transport with each received transfer */
void hci_on_evt_buf(hci_state_t *h, const uint8_t *buf, int len);
void hci_on_acl_buf(hci_state_t *h, const uint8_t *buf, int len);

/* ---- host ---- */
int  hci_init(hci_state_t *h);          /* open + read the address and buffer sizes; no reset */
void hci_close(hci_state_t *h);
/* send a command and wait for its Command Complete / Status, resending it if the answer was lost.
   ret: the return parameters after the status (Command Complete), may be NULL. Returns the status (0 = success),
   or -ETIMEDOUT when no answer came (it may still have run). retries: extra sends (0 for commands that mustn't repeat) */
int  hci_cmd(hci_state_t *h, uint16_t op, const void *params, uint8_t plen, uint8_t *ret, int ret_max,
             int timeout_ms, int retries);
/* the first queued (or arriving) event for which match() returns true, removed from the queue; its length or -ETIMEDOUT */
typedef bool (*hci_evt_match_t)(const uint8_t *evt, int len, void *ctx);
int  hci_wait_evt(hci_state_t *h, hci_evt_match_t match, void *ctx, uint8_t *out, int out_max, int timeout_ms);
/* L2CAP: send one PDU (fragmented to the controller's buffer size); receive the next whole PDU */
int  hci_send_acl(hci_state_t *h, uint16_t handle, uint16_t cid, const uint8_t *data, uint16_t len);
int  hci_recv_acl(hci_state_t *h, uint16_t *handle, uint16_t *cid, uint8_t *data, uint16_t *len, int timeout_ms);

/* ---- LE ---- */
int  ble_scan_start(hci_state_t *h, uint8_t scan_type, uint16_t interval, uint16_t window);
int  ble_scan_stop(hci_state_t *h);
int  ble_scan_get_reports(hci_state_t *h, ble_adv_report_t *reports, int max_reports, int timeout_ms);
void ble_parse_adv(ble_adv_report_t *r);
/* the interface of function 0 in a configuration descriptor: 0x82 interrupt IN, 0x81 bulk IN, 0x01 bulk OUT together,
   and function 1's 0x85 elsewhere (so this is the PS5's two-controller chip). -1 if this isn't it */
int  hci_find_function0(const uint8_t *cfg, int len);
int  ble_connect(hci_state_t *h, const bdaddr_t *addr, uint8_t addr_type, ble_conn_t *conn, int timeout_ms);
int  ble_disconnect(hci_state_t *h, ble_conn_t *conn);
bool ble_link_up(hci_state_t *h, ble_conn_t *conn);
int  ble_read_rssi(hci_state_t *h, ble_conn_t *conn, int8_t *rssi);   /* 0, or the HCI status (0x02: no such link) */   /* false once a Disconnection Complete for it came in */
/* LE Start Encryption with this key: 0 = on, 1 = probably on (the event was lost), <0 = failed (-HCI status) */
int  ble_encrypt(hci_state_t *h, ble_conn_t *conn, const uint8_t ltk[16], uint16_t ediv, const uint8_t rand[8],
                 int timeout_ms);

#endif /* PUFFCO_HCI_H */
