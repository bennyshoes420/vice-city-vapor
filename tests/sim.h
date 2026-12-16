// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
#ifndef PUFFCO_SIM_H
#define PUFFCO_SIM_H
#include <stdint.h>
#include <stdbool.h>
typedef struct {
    /* knobs */
    double loss_evt, loss_acl;          /* chance each transfer to the host is lost */
    bool   in_range, pairable, no_controller, conn_exists_in_cs;
    int    drop_conn_complete;          /* drop the next LE Connection Complete */
    const char *adv_name;               /* the advertised name (NULL: "Peak Pro") */
    bool   adv_no_uuid, puffco_oui;     /* leave the Lorax UUID out of the advert; use a Puffco address range */
    /* device bond */
    bool   dev_bonded; uint8_t dev_ltk[16], dev_rand[8]; uint16_t dev_ediv;
    /* counters */
    int cmds, acl_out, oversize_acl, bad_pb, lost, pair_requests, host_identity, confirm_failures, encryptions, refused_unencrypted,
        lorax_cmds, writes, rssi_probes, disconnects, att_timeouts, boosts, last_mc;
} sim_t;
extern sim_t sim;
void sim_reset_device(void);
void sim_power_off(void);
void sim_advance(int ms);
int  sim_state(void);
bool sim_link_encrypted(void);
void sim_forget_bond(void);
#endif
