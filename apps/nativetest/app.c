// Native Test - console checks for phoned's native-call queue and the game address table (FruitBasket 0.2.9).
// Two worker threads call PLAYER_PED_ID through phone_native (phone closed too) every 2 s at the same time, and the
// main loop logs if a tick stalls. Triggers (create the file in /data/fruitbasket/apps/nativetest/):
//   phoneonly  one phone-only call with a 2 s limit: with the phone away it should come back TIMEOUT, then calls go on
//   noscript   one call pinned to a script id that doesn't exist (2 s): never taken, so phoned withdraws it
//   long       one call with a 60 s limit while you restart the game: it should come back NOGAME
//   burst      30 calls back to back (worker 2 waits): how long one call takes, as an app making many in a row sees it
// Read-only: PLAYER_PED_ID only returns the player's handle. Results go to nativetest.log and the screen.
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "phone.h"
#include "app_gen.h"

static const char *rc_name(int rc) {
    static const char *n[] = {"OK", "BUSY", "TIMEOUT", "NOGAME", "BAD", "OLDHOST", "?", "WRONG_GAME"};
    return rc >= 0 && rc < 8 ? n[rc] : "?";
}
static volatile int g_ok[2], g_fail[2], g_quit; static volatile uint64_t g_ped;
static volatile int g_once;   // 1: phone-only test, 2: long test, 3: no such script, 4: burst (taken by worker 0)
static volatile int g_burst;  // worker 2 holds off meanwhile

static int call(int w, unsigned flags, const char *what) {
    uint64_t fn = phone_sym("PLAYER_PED_ID"), ret[3] = {0};
    if (!fn) { phone_log("worker %d %s: PLAYER_PED_ID not in the table yet", w, what); return -1; }
    double t0 = phone_now(); int rc = phone_native(fn, NULL, 0, ret, flags);
    double ms = (phone_now() - t0) * 1000;
    if (rc == PHONE_NATIVE_OK) { g_ped = ret[0]; if (w < 2) g_ok[w]++; } else if (w < 2) g_fail[w]++;
    phone_log("worker %d %s: %s in %.0f ms, ped %#llx", w, what, rc_name(rc), ms, (unsigned long long)ret[0]);
    return rc;
}
static void *worker(void *arg) {
    int w = (int)(intptr_t)arg;
    usleep(w ? 300000 : 0);
    while (!g_quit) {
        if (w == 0 && g_once == 1) { g_once = 0; call(w, PHONE_NATIVE_WAIT(2), "phone-only, 2 s"); }
        else if (w == 0 && g_once == 3) { g_once = 0; call(w, PHONE_NATIVE_ANY_TIME | PHONE_NATIVE_SCRIPT(0xfffe) | PHONE_NATIVE_WAIT(2), "no such script, 2 s"); }
        else if (w == 0 && g_once == 4) {
            g_once = 0; g_burst = 1; usleep(300000);
            uint64_t fn = phone_sym("PLAYER_PED_ID"), ret[3]; double lo = 1e9, hi = 0, sum = 0; int ok = 0;
            double t0 = phone_now();
            for (int i = 0; i < 30 && fn; i++) {
                double a = phone_now(); int rc = phone_native(fn, NULL, 0, ret, PHONE_NATIVE_ANY_TIME | PHONE_NATIVE_WAIT(5)); double ms = (phone_now() - a) * 1000;
                if (rc == PHONE_NATIVE_OK) ok++;
                sum += ms; if (ms < lo) lo = ms; if (ms > hi) hi = ms;
            }
            phone_log("burst: %d of 30 ok in %.0f ms: %.1f ms a call (min %.1f, max %.1f)", ok, (phone_now() - t0) * 1000, sum / 30, lo, hi);
            g_burst = 0;
        }
        else if (g_burst) ;
        else if (w == 0 && g_once == 2) { g_once = 0; call(w, PHONE_NATIVE_ANY_TIME | PHONE_NATIVE_WAIT(60), "long, 60 s"); }
        else if (phone_syms_ready()) call(w, PHONE_NATIVE_ANY_TIME | PHONE_NATIVE_WAIT(5), "any time");
        for (int i = 0; i < 20 && !g_quit && !g_once; i++) usleep(100000);
    }
    return NULL;
}
static pthread_t g_th[2];
void app_init(void) {
    for (int i = 0; i < 2; i++) pthread_create(&g_th[i], NULL, worker, (void *)(intptr_t)i);
}
void app_tick(double now) {
    static double last, tshow, tsyms; static int said;
    if (last && now - last > 0.5) phone_log("tick stalled %.0f ms", (now - last) * 1000);
    last = now;
    if (phone_trigger("phoneonly")) { g_once = 1; phone_log("phone-only test asked"); }
    if (phone_trigger("noscript")) { g_once = 3; phone_log("no-such-script test asked"); }
    if (phone_trigger("burst")) { g_once = 4; phone_log("burst test asked"); }
    if (phone_trigger("long")) { g_once = 2; phone_log("long test asked: restart the game now"); }
    if (phone_syms_ready() != said || now - tsyms > 30) {
        said = phone_syms_ready(); tsyms = now;
        phone_log("syms ready %d, game %s (supported %d), caps %#x, PLAYER_PED_ID %#llx, RADIO_PTR-like entries checked by phoned",
                  said, phone_game_version(), phone_game_supported(), phone_host_caps(), (unsigned long long)phone_sym("PLAYER_PED_ID"));
    }
    if (now - tshow > 0.5) {
        tshow = now; char b[256];
        snprintf(b, sizeof b, "Game %s, table %s~n~Worker 1: %d ok, %d failed~n~Worker 2: %d ok, %d failed~n~Player ped %#llx",
                 phone_game_version()[0] ? phone_game_version() : "-", phone_syms_ready() ? "ready" : "not yet",
                 g_ok[0], g_fail[0], g_ok[1], g_fail[1], (unsigned long long)g_ped);
        phone_text(0, b);
    }
}
void app_event(int ev) { (void)ev; }
