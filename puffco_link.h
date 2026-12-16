// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/* puffco_link.h - one Puffco over the PS5's Bluetooth: find it, connect, secure the link, unlock Lorax.
   No FruitBasket calls in here, so tests/sim.c can run it on a PC. Single thread. */
#ifndef PUFFCO_LINK_H
#define PUFFCO_LINK_H
#include "hci.h"
#include "gatt.h"
#include "smp.h"
#include "lorax.h"

typedef struct {
    bool       valid;
    bdaddr_t   addr;
    uint8_t    addr_type;
    smp_keys_t keys;          /* keys.have_ltk: reconnect by encrypting with the stored key, no pairing */
    lorax_handles_t handles;  /* the Lorax service's handles: reconnect without discovery */
} puffco_bond_t;

enum { PL_OK = 0, PL_E_NOBT = -1, PL_E_NOTFOUND = -2, PL_E_CONNECT = -3, PL_E_NEEDS_PAIRING = -4, PL_E_GATT = -5,
       PL_E_AUTH = -6, PL_E_NOT_PAIRED = -7 };

typedef void (*pl_status_cb)(const char *msg, void *user);

typedef struct {
    hci_state_t   hci;
    ble_conn_t    conn;
    gatt_client_t gatt;
    lorax_t       lrx;
    bool          hci_ok, linked;
    puffco_bond_t bond;       /* in: the Puffco paired before (if any); out: updated when bond_changed */
    /* every Puffco paired before (the app's "known" list): a scan that finds one of them reuses its keys. A Peak Pro
       keeps its pairing and answers a new one with "pairing not supported", so a forgotten key couldn't be redone. */
#define PL_KNOWN 4
    puffco_bond_t known[PL_KNOWN];
    bool          bond_changed;
    uint8_t       refused[4][6];  /* Puffcos that turned us away this run (not in pairing mode): tried last */
    int           nrefused;
    bool          allow_new;      /* in: pair a Puffco not paired with this PS5 (Pair new Puffco); else only saved ones */
    int           key_fails;      /* stored key failed this many times in a row on key_fail_addr: at 2, pair fresh */
    uint8_t       key_fail_addr[6];
    bool          made_link;      /* (internal) the last connect_to got a link before it failed */
    char          name[48], fw[32];
    pl_status_cb  status; void *user;
} puffco_link_t;

int  pl_connect(puffco_link_t *L);     /* PL_* */
void pl_disconnect(puffco_link_t *L);
void pl_shutdown(puffco_link_t *L);    /* also lets go of the Bluetooth controller */
bool pl_up(puffco_link_t *L);
void pl_stalled(puffco_link_t *L);    /* logs the link's state when the Puffco stops answering */
const char *pl_error_text(int e);
#endif
