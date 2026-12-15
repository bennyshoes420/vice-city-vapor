/*
 * lorax.h - Puffco's Lorax protocol (Peak Pro), over gatt.h.
 *
 * Paths, units and framing follow PuffcoBLE (github.com/Fr0st3h/PuffcoBLE), a working client:
 *   command = seq u16 LE, opcode u8, body; reply notification = seq u16 LE, status u8, data
 *   ReadShort body: offset u16, max length u16, path        WriteShort body: offset u16, flags u8, path, 0, data
 *   unlock: SHA-256(16-byte "lorax" key || 16-byte seed), first 16 bytes
 * Temperatures on the device are degrees Celsius.
 * Paths marked (*) are not in PuffcoBLE: from magikh0e's puffco-peak-control; reads of them may fail on some firmware.
 */
#ifndef PUFFCO_LORAX_H
#define PUFFCO_LORAX_H
#include <stdint.h>
#include <stdbool.h>
#include "gatt.h"

#define LORAX_SVC_UUID     "e276967f-ea8a-478a-a92e-d78f5dd15dd5"
#define LORAX_VER_UUID     "05434bca-cc7f-4ef6-bbb3-b1c520b9800c"
#define LORAX_CMD_UUID     "60133d5c-5727-4f2c-9697-d842c5292a3c"
#define LORAX_REPLY_UUID   "8dc5ec05-8f7d-45ad-99db-3fbde65dbd9c"
#define LORAX_EVENT_UUID   "43312cd1-7d34-46ce-a7d3-0a98fd9b4cb8"

#define LRX_OP_GET_ACCESS_SEED 0x00
#define LRX_OP_UNLOCK_ACCESS   0x01
#define LRX_OP_GET_LIMITS      0x02
#define LRX_OP_READ_SHORT      0x10
#define LRX_OP_WRITE_SHORT     0x11

/* results: 0, -errno, a GATT_ATT_ERR, or a Lorax status from the device: */
#define LORAX_ERR(s)       (-(2000 + (s)))
#define LORAX_IS_ERR(r)    ((r) <= -2000 && (r) > -2256)

/* mode commands, written to /p/app/mc */
#define PUFFCO_MC_MASTER_OFF  0
#define PUFFCO_MC_SLEEP       1
#define PUFFCO_MC_HEAT_START  7
#define PUFFCO_MC_HEAT_ABORT  8
#define PUFFCO_MC_HEAT_BOOST  9
/* operating states, read from /p/app/stat/id */
#define PUFFCO_ST_MASTER_OFF  3
#define PUFFCO_ST_SLEEP       4
#define PUFFCO_ST_IDLE        5
#define PUFFCO_ST_TEMP_SELECT 6
#define PUFFCO_ST_PREHEAT     7
#define PUFFCO_ST_ACTIVE      8
#define PUFFCO_ST_FADE        9
#define PUFFCO_ST_BLE_BONDING 13

#define PATH_DEVICE_NAME   "/u/sys/name"
#define PATH_FW_VER        "/p/sys/fw/ver"
#define PATH_BATTERY       "/p/bat/cap"         /* float32, percent */
#define PATH_CHARGE_STATE  "/p/bat/chg/stat"    /* u8: 0 bulk, 1 top-up, 2 full, 3 temp stop, 4 done */
#define PATH_STATE         "/p/app/stat/id"     /* u8, PUFFCO_ST_* */
#define PATH_MODE_CMD      "/p/app/mc"          /* u8, PUFFCO_MC_* */
#define PATH_PROFILE       "/p/app/hcs"         /* u8 0..3 */
#define PATH_PROFILE_NAME  "/p/app/thc/name"
#define PATH_PROFILE_TEMP  "/p/app/thc/temp"    /* float32 C */
#define PATH_PROFILE_TIME  "/p/app/thc/time"    /* float32 s */
#define PATH_HEATER_TEMP   "/p/app/htr/temp"    /* float32 C (*) */
#define PATH_HEATER_TARGET "/p/app/htr/tcmd"    /* float32 C (*) */
#define PATH_LANTERN_CMD   "/p/app/ltrn/cmd"    /* u8 1 / 0 */
#define PATH_BRIGHTNESS    "/u/app/ui/lbrt"     /* 4 x u8: base, mid, glass, logo */
#define PATH_STEALTH       "/u/app/ui/stlm"     /* u8 */

typedef struct {
    gatt_client_t *gatt;
    gatt_char_t   *cmd_char, *reply_char, *event_char, *ver_char;
    uint16_t seq, max_payload;
    bool     authenticated;
    uint8_t  reply_buf[256]; uint16_t reply_len, reply_seq; uint8_t reply_status; bool reply_ready;
    uint32_t n_resends;
} lorax_t;

/* what a poll read; each field's bit in .ok says it came back */
enum { PF_BATTERY = 1, PF_CHARGE = 2, PF_STATE = 4, PF_TEMP = 8, PF_TARGET = 16, PF_PROFILE = 32, PF_PROF_TEMP = 64,
       PF_PROF_TIME = 128, PF_STEALTH = 256, PF_BRIGHT = 512, PF_PROF_NAME = 1024 };
typedef struct {
    unsigned ok;
    float    battery, temp_c, target_c, prof_temp_c, prof_time_s;
    uint8_t  charge, state, profile, stealth, bright[4];
    char     prof_name[32];
} puffco_state_t;

/* The service's handles, kept with the bond so a reconnect skips discovery (its long, multi-packet responses are
   the likeliest to lose a fragment). cmd == 0: none yet. */
typedef struct { uint16_t cmd, reply, reply_cccd, event, event_cccd, ver; } lorax_handles_t;

/* finds the service (or uses *cache), subscribes, reads the version characteristic (the "bonding trigger": it needs
   an encrypted link). Fills *cache after a discovery. GATT_NEEDS_PAIRING(r): the link isn't encrypted and the device
   wants it. */
int  lorax_init(lorax_t *lrx, gatt_client_t *gatt, lorax_handles_t *cache);
int  lorax_authenticate(lorax_t *lrx);
/* one command; resends (with a new sequence number) when no reply comes, up to `resends` times */
int  lorax_cmd(lorax_t *lrx, uint8_t op, const uint8_t *body, uint16_t blen, int resends);
int  lorax_read(lorax_t *lrx, const char *path, uint8_t *buf, uint16_t max, uint16_t *got);
int  lorax_write(lorax_t *lrx, const char *path, const uint8_t *data, uint16_t len, int resends);
int  lorax_read_f32(lorax_t *lrx, const char *path, float *out);
int  lorax_read_u8(lorax_t *lrx, const char *path, uint8_t *out);
int  lorax_read_str(lorax_t *lrx, const char *path, char *out, int max);
int  lorax_write_u8(lorax_t *lrx, const char *path, uint8_t v);

/* the device */
int  puffco_read_state(lorax_t *lrx, puffco_state_t *st, bool full);   /* full: everything; else the fast-changing part */
int  puffco_mode(lorax_t *lrx, uint8_t mc);                           /* boost isn't resent (it would boost twice) */
int  puffco_set_profile(lorax_t *lrx, int index);
int  puffco_set_stealth(lorax_t *lrx, bool on);
int  puffco_set_lantern(lorax_t *lrx, bool on);
int  puffco_set_brightness(lorax_t *lrx, const uint8_t b[4]);
static inline float c_to_f(float c) { return c * 1.8f + 32.0f; }
#endif
