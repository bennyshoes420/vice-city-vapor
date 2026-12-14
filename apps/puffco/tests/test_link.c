/*
 * test_link.c - the whole host stack (hci, smp, gatt, lorax, puffco_link) against tests/sim.c.
 * Scenarios: first pairing, reconnect with the stored key, every control, lost Connection Complete, a stale link
 * from an earlier run, the device forgetting us, a device that refuses pairing, power-off, and many runs with the
 * kernel taking 20 % / 35 % of everything.
 */
#include "puffco_link.h"
#include "sim.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static int quiet;
static void st(const char *m, void *u) { (void)u; if (!quiet) printf("    status: %s\n", m); }

static void fresh(puffco_link_t *L, bool keep_bond) {
    puffco_bond_t b = L->bond;
    memset(L, 0, sizeof *L); L->status = st;
    if (keep_bond) L->bond = b;
}
static void sim_defaults(void) {
    bool bonded = sim.dev_bonded; uint8_t ltk[16], r[8]; uint16_t ediv = sim.dev_ediv;
    memcpy(ltk, sim.dev_ltk, 16); memcpy(r, sim.dev_rand, 8);
    memset(&sim, 0, sizeof sim);
    sim.in_range = sim.pairable = true;
    sim.dev_bonded = bonded; memcpy(sim.dev_ltk, ltk, 16); memcpy(sim.dev_rand, r, 8); sim.dev_ediv = ediv;
    sim_reset_device();
}

/* every control, checked against the device */
static void exercise(puffco_link_t *L) {
    puffco_state_t s; memset(&s, 0, sizeof s);
    int r = puffco_read_state(&L->lrx, &s, true);
    CHECK(r == 0, "full poll %d", r);
    CHECK((s.ok & (PF_BATTERY | PF_STATE | PF_TEMP | PF_PROFILE | PF_PROF_TEMP | PF_PROF_TIME | PF_BRIGHT | PF_PROF_NAME)) ==
          (PF_BATTERY | PF_STATE | PF_TEMP | PF_PROFILE | PF_PROF_TEMP | PF_PROF_TIME | PF_BRIGHT | PF_PROF_NAME), "fields 0x%x", s.ok);
    CHECK(s.battery > 81 && s.battery < 82, "battery %.1f", s.battery);
    CHECK((int)(c_to_f(s.prof_temp_c) + 0.5f) == 485, "profile temp %.1f F", c_to_f(s.prof_temp_c));
    CHECK(!strcmp(s.prof_name, "Cloud"), "profile name '%s'", s.prof_name);
    CHECK(s.state == PUFFCO_ST_IDLE, "state %d", s.state);

    CHECK(puffco_mode(&L->lrx, PUFFCO_MC_HEAT_START) == 0, "start heat");
    CHECK(sim.last_mc == 7, "device mc %d", sim.last_mc);
    sim_advance(4000);
    memset(&s, 0, sizeof s); puffco_read_state(&L->lrx, &s, false);
    CHECK(s.state == PUFFCO_ST_ACTIVE, "after preheat: state %d", s.state);
    CHECK((int)(c_to_f(s.temp_c) + 0.5f) == 485, "heater %.1f F", c_to_f(s.temp_c));
    int boosts = sim.boosts;
    CHECK(puffco_mode(&L->lrx, PUFFCO_MC_HEAT_BOOST) == 0 || sim.boosts == boosts + 1, "boost");
    CHECK(sim.boosts == boosts + 1, "boosted once, not %d times", sim.boosts - boosts);
    CHECK(puffco_mode(&L->lrx, PUFFCO_MC_HEAT_ABORT) == 0, "stop");
    memset(&s, 0, sizeof s); puffco_read_state(&L->lrx, &s, false);
    CHECK(s.state == PUFFCO_ST_IDLE, "after stop: state %d", s.state);

    CHECK(puffco_set_profile(&L->lrx, 1) == 0, "profile 2");
    CHECK(puffco_set_stealth(&L->lrx, true) == 0, "stealth");
    CHECK(puffco_set_lantern(&L->lrx, true) == 0, "lantern");
    uint8_t b[4] = { 60, 60, 60, 60 };
    CHECK(puffco_set_brightness(&L->lrx, b) == 0, "brightness");
    memset(&s, 0, sizeof s); puffco_read_state(&L->lrx, &s, true);
    CHECK(s.profile == 1 && !strcmp(s.prof_name, "Sunset"), "profile now %d '%s'", s.profile, s.prof_name);
    CHECK(s.stealth == 1, "stealth read back %d", s.stealth);
    CHECK(s.bright[0] == 60 && s.bright[3] == 60, "brightness read back %d", s.bright[0]);
    puffco_set_profile(&L->lrx, 0); puffco_set_stealth(&L->lrx, false);
}

static void scenario_first_pairing(puffco_link_t *L) {
    printf("first pairing (scan, pair, bond, unlock, every control)\n");
    sim_defaults(); sim.dev_bonded = false; fresh(L, false);
    int r = pl_connect(L);
    CHECK(r == PL_OK, "connect %d (%s)", r, pl_error_text(r));
    if (r) return;
    CHECK(sim.pair_requests == 1, "pairing requests %d", sim.pair_requests);
    CHECK(sim_link_encrypted(), "link encrypted");
    CHECK(L->bond.valid && L->bond.keys.have_ltk && L->bond_changed, "bond with LTK");
    CHECK(!memcmp(L->bond.keys.ltk, sim.dev_ltk, 16) && L->bond.keys.ediv == sim.dev_ediv, "LTK matches the device's");
    CHECK(!strcmp(L->name, "Peak Pro Sim") && !strcmp(L->fw, "1.2.3"), "name '%s' fw '%s'", L->name, L->fw);
    exercise(L);
    CHECK(sim.oversize_acl == 0, "%d ACL packets over the 27-byte buffer", sim.oversize_acl);
    CHECK(sim.bad_pb == 0, "%d ACL packets with PB 0b10 from the host", sim.bad_pb);
    sim_advance(31000); puffco_state_t s; puffco_read_state(&L->lrx, &s, false);
    CHECK(sim.att_timeouts == 0 && pl_up(L), "the device's own MTU request went unanswered");
    pl_disconnect(L);
}

static void scenario_reconnect(puffco_link_t *L) {
    printf("reconnect with the stored key (no pairing, no scan)\n");
    sim_defaults(); fresh(L, true);
    int r = pl_connect(L);
    CHECK(r == PL_OK, "connect %d", r);
    CHECK(sim.pair_requests == 0, "paired again (%d requests)", sim.pair_requests);
    CHECK(sim_link_encrypted() && sim.encryptions == 1, "encrypted with the LTK");
    CHECK(!L->bond_changed, "bond unchanged");
    pl_disconnect(L);
}

static void scenario_lost_conn_complete(puffco_link_t *L) {
    printf("the kernel takes the LE Connection Complete\n");
    sim_defaults(); sim.drop_conn_complete = 1; fresh(L, true);
    int r = pl_connect(L);
    CHECK(r == PL_OK, "connect %d", r);
    CHECK(sim.rssi_probes > 0, "recovered the handle by probing");
    pl_disconnect(L);
}

static void scenario_stale_link(puffco_link_t *L) {
    printf("a link left over from an earlier run (payload restarted)\n");
    sim_defaults(); fresh(L, true);
    CHECK(pl_connect(L) == PL_OK, "first connect");
    fresh(L, true);                                  /* the app restarts: forgets the link, the controller keeps it */
    sim.conn_exists_in_cs = true;
    int r = pl_connect(L);
    CHECK(r == PL_OK, "connect over a stale link %d", r);
    CHECK(sim.disconnects >= 1, "dropped the old link");
    pl_disconnect(L);
}

static void scenario_forgotten(puffco_link_t *L) {
    printf("the Puffco forgot us (factory reset / paired elsewhere)\n");
    sim_defaults(); sim_forget_bond(); fresh(L, true);
    int r = pl_connect(L);
    CHECK(r == PL_OK, "connect %d", r);
    CHECK(sim.pair_requests == 1, "paired again (%d)", sim.pair_requests);
    CHECK(L->bond_changed && L->bond.keys.have_ltk, "new key saved");
    pl_disconnect(L);
}

static void scenario_refuses_pairing(puffco_link_t *L) {
    printf("not in pairing mode, no bond: tells the player to press the button\n");
    sim_defaults(); sim.dev_bonded = false; sim.pairable = false; fresh(L, false);
    int r = pl_connect(L);
    CHECK(r == PL_E_NEEDS_PAIRING, "got %d (%s)", r, pl_error_text(r));
    CHECK(!L->bond.valid, "no bond saved for a failed device");
    sim.pairable = true;
}

static void scenario_power_off(puffco_link_t *L) {
    printf("power off from the phone, and out of range\n");
    sim_defaults(); fresh(L, true);
    CHECK(pl_connect(L) == PL_OK, "connect");
    puffco_mode(&L->lrx, PUFFCO_MC_MASTER_OFF);
    puffco_state_t s; int r = 0;
    for (int i = 0; i < 5 && pl_up(L); i++) r = puffco_read_state(&L->lrx, &s, false);
    CHECK(!pl_up(L), "link noticed as down (last read %d)", r);
    sim.in_range = false; fresh(L, true);
    r = pl_connect(L);
    CHECK(r == PL_E_CONNECT, "out of range: %d", r);
}

static void lossy_runs(puffco_link_t *L, double loss, int runs) {
    int ok = 0, ok_cmds = 0, pair_ok = 0;
    printf("%d runs, %.0f%% of events and ACL taken: ", runs, loss * 100);
    fflush(stdout); quiet = 1;
    for (int i = 0; i < runs; i++) {
        srand(1000 + i);
        sim_defaults(); sim.loss_evt = sim.loss_acl = loss;
        bool pair = i % 2 == 0;
        if (pair) { sim.dev_bonded = false; fresh(L, false); } else fresh(L, true);
        int r = pl_connect(L);
        if (r == PL_OK) {
            ok++;
            if (pair && L->bond.keys.have_ltk) pair_ok++;
            puffco_state_t s; memset(&s, 0, sizeof s);
            int good = puffco_read_state(&L->lrx, &s, true) == 0 && (s.ok & PF_BATTERY) &&
                       puffco_mode(&L->lrx, PUFFCO_MC_HEAT_START) == 0 && puffco_mode(&L->lrx, PUFFCO_MC_HEAT_ABORT) == 0 &&
                       puffco_set_stealth(&L->lrx, true) == 0;
            ok_cmds += good;
            pl_disconnect(L);
        }
        if (!pair) {} /* bond carried to the next odd run from the previous even one */
    }
    quiet = 0;
    printf("%d/%d connected, %d/%d paired+bonded, %d/%d did poll + 3 commands\n", ok, runs, pair_ok, (runs + 1) / 2, ok_cmds, ok);
    CHECK(ok >= runs * (loss < 0.3 ? 0.95 : 0.80), "too many failed connects at %.0f%% loss", loss * 100);
}

int main(void) {
    static puffco_link_t L;
    srand(7);
    scenario_first_pairing(&L);
    scenario_reconnect(&L);
    scenario_lost_conn_complete(&L);
    scenario_stale_link(&L);
    scenario_forgotten(&L);
    scenario_reconnect(&L);
    scenario_refuses_pairing(&L);
    scenario_first_pairing(&L);
    scenario_power_off(&L);
    lossy_runs(&L, 0.20, 40);
    lossy_runs(&L, 0.35, 40);
    printf(failures ? "\n%d CHECKS FAILED\n" : "\nall link tests passed\n", failures);
    return failures ? 1 : 0;
}
