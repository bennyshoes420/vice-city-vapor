// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/*
 * gatt.h - a small GATT client over hci.h's L2CAP (CID 4).
 * Requests are retried when their response doesn't come (the kernel shares our ACL pipe and takes some packets).
 * While waiting, notifications go to their callbacks and the device's own requests get an answer (MTU, or "not
 * found"): left unanswered, a peripheral may drop the link after 30 s.
 */
#ifndef PUFFCO_GATT_H
#define PUFFCO_GATT_H
#include <stdint.h>
#include <stdbool.h>
#include "hci.h"

#define ATT_OP_ERROR_RSP          0x01
#define ATT_OP_MTU_REQ            0x02
#define ATT_OP_MTU_RSP            0x03
#define ATT_OP_FIND_INFO_REQ      0x04
#define ATT_OP_FIND_INFO_RSP      0x05
#define ATT_OP_FIND_BY_TYPE_REQ   0x06
#define ATT_OP_FIND_BY_TYPE_RSP   0x07
#define ATT_OP_READ_BY_TYPE_REQ   0x08
#define ATT_OP_READ_BY_TYPE_RSP   0x09
#define ATT_OP_READ_REQ           0x0A
#define ATT_OP_READ_RSP           0x0B
#define ATT_OP_READ_BY_GROUP_REQ  0x10
#define ATT_OP_READ_BY_GROUP_RSP  0x11
#define ATT_OP_WRITE_REQ          0x12
#define ATT_OP_WRITE_RSP          0x13
#define ATT_OP_HANDLE_NOTIFY      0x1B
#define ATT_OP_HANDLE_INDICATE    0x1D
#define ATT_OP_HANDLE_CONFIRM     0x1E
#define ATT_OP_WRITE_CMD          0x52

#define ATT_ERR_INVALID_HANDLE    0x01
#define ATT_ERR_INSUF_AUTHENTICATION 0x05
#define ATT_ERR_REQ_NOT_SUPP      0x06
#define ATT_ERR_ATTR_NOT_FOUND    0x0A
#define ATT_ERR_INSUF_ENCRYPTION  0x0F

/* results: 0, -errno (ETIMEDOUT, ENOTCONN), or an ATT error code from the device: */
#define GATT_ATT_ERR(e)    (-(1000 + (e)))
#define GATT_IS_ATT_ERR(r) ((r) <= -1000 && (r) > -1256)
#define GATT_ATT_CODE(r)   (-(r) - 1000)
#define GATT_NEEDS_PAIRING(r) ((r) == GATT_ATT_ERR(ATT_ERR_INSUF_AUTHENTICATION) || (r) == GATT_ATT_ERR(ATT_ERR_INSUF_ENCRYPTION))

#define GATT_UUID_PRIMARY_SERVICE 0x2800
#define GATT_UUID_CHARACTERISTIC  0x2803
#define GATT_UUID_CCCD            0x2902
#define GATT_PROP_READ            0x02
#define GATT_PROP_WRITE_NO_RSP    0x04
#define GATT_PROP_WRITE           0x08
#define GATT_PROP_NOTIFY          0x10
#define GATT_PROP_INDICATE        0x20

typedef struct { uint8_t bytes[16]; } uuid128_t;       /* little-endian, as in ATT */

typedef struct {
    uint16_t  decl_handle, value_handle, cccd_handle;  /* cccd 0: none */
    uint8_t   properties;
    uuid128_t uuid;
} gatt_char_t;

#define GATT_MAX_CHARS 24
typedef struct {
    uint16_t    start_handle, end_handle;
    uuid128_t   uuid;
    gatt_char_t chars[GATT_MAX_CHARS];
    int         char_count;
} gatt_service_t;

#define GATT_MAX_SERVICES  4
#define GATT_MAX_NOTIFY_CB 8
typedef void (*gatt_notify_cb_t)(uint16_t handle, const uint8_t *data, uint16_t len, void *user);
typedef struct { uint16_t handle; gatt_notify_cb_t cb; void *user; } gatt_notify_reg_t;

typedef struct {
    hci_state_t      *hci;
    ble_conn_t       *conn;
    uint16_t          mtu;
    gatt_service_t    services[GATT_MAX_SERVICES];
    int               service_count;
    gatt_notify_reg_t notify_regs[GATT_MAX_NOTIFY_CB];
    int               notify_count;
    uint32_t          n_retries;
} gatt_client_t;

int  gatt_init(gatt_client_t *gc, hci_state_t *hci, ble_conn_t *conn);
void gatt_close(gatt_client_t *gc);                     /* forgets the state; sends nothing */
int  gatt_exchange_mtu(gatt_client_t *gc, uint16_t mtu);
/* finds one primary service by UUID (Find By Type Value), then its characteristics and their CCCDs */
gatt_service_t *gatt_discover_service(gatt_client_t *gc, const uuid128_t *uuid);
gatt_char_t    *gatt_find_char(gatt_service_t *svc, const uuid128_t *uuid);
int  gatt_read(gatt_client_t *gc, uint16_t handle, uint8_t *buf, uint16_t buf_len, uint16_t *out_len);
int  gatt_write_req(gatt_client_t *gc, uint16_t handle, const uint8_t *data, uint16_t len);
int  gatt_write_cmd(gatt_client_t *gc, uint16_t handle, const uint8_t *data, uint16_t len);
int  gatt_subscribe_notify(gatt_client_t *gc, gatt_char_t *ch, gatt_notify_cb_t cb, void *user);
/* handle incoming PDUs for up to timeout_ms: >0 one was handled, 0 none came, <0 the link is down */
int  gatt_process_notifications(gatt_client_t *gc, int timeout_ms);
/* one unsolicited PDU from the link (L2CAP cid), e.g. while SMP is pairing */
void gatt_on_pdu(gatt_client_t *gc, uint16_t cid, const uint8_t *data, uint16_t len);

uuid128_t uuid128_from_str(const char *str);
bool uuid128_equal(const uuid128_t *a, const uuid128_t *b);
void uuid128_to_str(const uuid128_t *uuid, char *out, int out_len);
#endif
