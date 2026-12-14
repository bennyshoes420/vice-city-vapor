// Text input (FruitBasket 0.2.9): the PS5 keyboard over the game. Included by client.c.
// A payload's own sceImeDialogInit succeeds but nothing shows: the system draws the keyboard for the app in front, the
// game. So a 28-byte thunk in the app's code space calls the game's own sceImeDialog import stubs (the address table:
// IME_DIALOG_*), through phone_native; the parameters and the text live in the app's game data space. A worker thread
// does the calls (phone_native blocks) and app_event(PHONE_EV_TEXT) comes from the main loop once the keyboard closes.
// The game's scripts don't run while the keyboard is up, so the status polls time out until it closes: they're retried.
#include <pthread.h>
int sceUserServiceGetForegroundUser(int32_t *id); int sceUserServiceGetInitialUser(int32_t *id);

// thunk: ctx in rdi = {u64 *args, u64 *ret}; calls args[0](args[1], args[2]) and stores its int result, sign-extended,
// in ret[0]. Execute-only code space: no data in it (args[0] is read from the args, in data memory).
//   push rbx / mov rbx, rdi / mov rax, [rbx] / mov rdi, [rax+8] / mov rsi, [rax+16] / call [rax]
//   mov rcx, [rbx+8] / cdqe / mov [rcx], rax / pop rbx / ret
static const uint8_t TI_THUNK[] = {0x53,0x48,0x89,0xfb,0x48,0x8b,0x03,0x48,0x8b,0x78,0x08,0x48,0x8b,0x70,0x10,0xff,0x10,
                                   0x48,0x8b,0x4b,0x08,0x48,0x98,0x48,0x89,0x01,0x5b,0xc3};
#define TI_TAG    APP_SLUG ".ime"     // (code and data tags are game-wide: the app's own)
#define TI_DTAG   APP_SLUG ".ime.d"
#define TI_PARAM  0x000          // sceImeDialog's parameter block (96 bytes)
#define TI_TEXT   0x080          // UTF-16, PHONE_TEXT_MAX + 1 units: the initial text in, the typed text out
#define TI_TITLE  0x300          // UTF-16, 127 units + NUL
#define TI_RES    0x400          // GetResult's 16 bytes: outcome (0 accepted, 1 cancelled, 2 aborted) first
#define TI_SIZE   0x420
_Static_assert(TI_TEXT + 2 * (PHONE_TEXT_MAX + 1) <= TI_TITLE && TI_TITLE + 256 <= TI_RES, "text input layout");
// type 0: the default keyboard (every language and symbol; 1 is basic Latin only, the game's own choice)
struct ti_param { int32_t user, type; uint64_t langs; int32_t enter, method; uint64_t filter; uint32_t flags, max;
                  uint64_t text; float x, y; int32_t ha, va; uint64_t placeholder, title; uint8_t reserved[16]; };
_Static_assert(sizeof(struct ti_param) == 96, "sceImeDialog's parameter block");

static pthread_mutex_t ti_lock = PTHREAD_MUTEX_INITIALIZER;
static int ti_busy, ti_done, ti_result = PHONE_TEXT_FAILED;   // ti_done: the event is due (main loop)
static char ti_out[PHONE_TEXT_MAX * 3 + 1], ti_title[128 * 3], ti_init[PHONE_TEXT_MAX * 3 + 1];
static unsigned ti_max;

static size_t ti_to16(uint16_t *o, size_t cap, const char *s) {   // UTF-8 -> UTF-16 (at most cap units, whole characters)
    size_t n = 0; const uint8_t *p = (const uint8_t *)(s ? s : "");
    while (*p) {
        uint32_t c = *p++; int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
        if (more) { c &= 0x3f >> more; for (int i = 0; i < more && (*p & 0xc0) == 0x80; i++) c = c << 6 | (*p++ & 0x3f); }
        if (c >= 0x10000) { if (n + 2 > cap) break; c -= 0x10000; o[n++] = (uint16_t)(0xd800 | c >> 10); o[n++] = (uint16_t)(0xdc00 | (c & 0x3ff)); }
        else { if (n + 1 > cap) break; o[n++] = (uint16_t)c; }
    }
    return n;
}
static void ti_to8(char *o, size_t cap, const uint16_t *s, size_t n) {   // UTF-16 -> UTF-8 (NUL-terminated, whole characters)
    size_t k = 0;
    for (size_t i = 0; i < n && s[i]; i++) {
        uint32_t c = s[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < n && s[i + 1] >= 0xdc00 && s[i + 1] < 0xe000) c = 0x10000 + ((c - 0xd800) << 10) + (s[++i] - 0xdc00);
        int len = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if (k + len >= cap) break;
        if (len == 1) o[k++] = (char)c;
        else if (len == 2) { o[k++] = (char)(0xc0 | c >> 6); o[k++] = (char)(0x80 | (c & 0x3f)); }
        else if (len == 3) { o[k++] = (char)(0xe0 | c >> 12); o[k++] = (char)(0x80 | (c >> 6 & 0x3f)); o[k++] = (char)(0x80 | (c & 0x3f)); }
        else { o[k++] = (char)(0xf0 | c >> 18); o[k++] = (char)(0x80 | (c >> 12 & 0x3f)); o[k++] = (char)(0x80 | (c >> 6 & 0x3f)); o[k++] = (char)(0x80 | (c & 0x3f)); }
    }
    o[k] = 0;
}
static int ti_call(uint64_t code, uint64_t fn, uint64_t a, uint64_t b, unsigned wait, int64_t *out) {
    uint64_t args[3] = {fn, a, b}, ret[3] = {0, 0, 0};
    int rc = phone_native(code, args, 3, ret, PHONE_NATIVE_ANY_TIME | PHONE_NATIVE_WAIT(wait));
    *out = (int64_t)ret[0]; return rc;
}
static void ti_finish(int result, const char *text) {
    pthread_mutex_lock(&ti_lock);
    ti_result = result; snprintf(ti_out, sizeof ti_out, "%s", text ? text : ""); ti_busy = 0; ti_done = 1;
    pthread_mutex_unlock(&ti_lock);
}
static void *ti_run(void *arg) {
    (void)arg;
    uint64_t fi = phone_sym("IME_DIALOG_INIT"), fs = phone_sym("IME_DIALOG_GET_STATUS"),
             fr = phone_sym("IME_DIALOG_GET_RESULT"), ft = phone_sym("IME_DIALOG_TERM");
    if (!fi || !fs || !fr || !ft) { L("text input: the game's keyboard functions aren't known for this game"); ti_finish(PHONE_TEXT_NOGAME, NULL); return NULL; }
    uint64_t code = phone_code_alloc(TI_TAG, sizeof TI_THUNK, 0), data = code ? phone_data_alloc(TI_DTAG, TI_SIZE) : 0;
    if (!code || !data || phone_code_write(TI_TAG, 0, TI_THUNK, sizeof TI_THUNK, NULL)) {
        L("text input: no game space for it (%d)", phone_code_status()); ti_finish(PHONE_TEXT_FAILED, NULL); return NULL; }
    static uint8_t buf[TI_SIZE]; memset(buf, 0, sizeof buf);
    ti_to16((uint16_t *)(buf + TI_TEXT), ti_max, ti_init);
    ti_to16((uint16_t *)(buf + TI_TITLE), 127, ti_title);
    int32_t user = -1; sceUserServiceInitialize(0);
    if (sceUserServiceGetForegroundUser(&user)) sceUserServiceGetInitialUser(&user);
    struct ti_param p = {.user = user, .type = 0, .max = ti_max, .text = data + TI_TEXT, .x = 960, .y = 1040, .ha = 1, .va = 2,
                         .title = ti_title[0] ? data + TI_TITLE : 0};   // bottom centre of the 1920 x 1080 screen
    memcpy(buf + TI_PARAM, &p, sizeof p);
    if (phone_game_write(data, buf, sizeof buf)) { L("text input: writing its data failed"); ti_finish(PHONE_TEXT_FAILED, NULL); return NULL; }
    int64_t r = 0; int rc = ti_call(code, fi, data + TI_PARAM, 0, 5, &r);
    if (rc) { L("text input: the game didn't take the call (%d)", rc); ti_finish(rc == PHONE_NATIVE_NOGAME || rc == PHONE_NATIVE_WRONG_GAME ? PHONE_TEXT_NOGAME : PHONE_TEXT_FAILED, NULL); return NULL; }
    if (r) { L("text input: the keyboard didn't open (%#llx)", (unsigned long long)r); ti_finish(PHONE_TEXT_BUSY, NULL); return NULL; }
    L("text input: keyboard open");
    int64_t s = 1; int game = phone_game_pid();
    for (double t0 = phone_now(); s == 1 && phone_now() - t0 < 1800; ) {   // (polls time out while it's up: scripts stop)
        usleep(250000);
        if (phone_game_pid() != game) { L("text input: the game closed"); ti_finish(PHONE_TEXT_NOGAME, NULL); return NULL; }
        g_native_quiet = 1; if (ti_call(code, fs, 0, 0, 2, &s)) s = 1; g_native_quiet = 0;
    }
    int result = PHONE_TEXT_FAILED; char text[sizeof ti_out] = "";
    if (s == 2 && !ti_call(code, fr, data + TI_RES, 0, 5, &r) && !r) {
        int32_t outcome = -1; static uint16_t t[PHONE_TEXT_MAX + 1];
        if (!phone_game_read(data + TI_RES, &outcome, 4) && !phone_game_read(data + TI_TEXT, t, sizeof t)) {
            result = outcome == 0 ? PHONE_TEXT_OK : PHONE_TEXT_CANCELLED;
            if (outcome == 0) ti_to8(text, sizeof text, t, PHONE_TEXT_MAX);
        }
    } else L("text input: status %lld", (long long)s);
    ti_call(code, ft, 0, 0, 5, &r);
    L("text input: %s", result == PHONE_TEXT_OK ? "accepted" : result == PHONE_TEXT_CANCELLED ? "cancelled" : "failed");
    ti_finish(result, text); return NULL;
}
int phone_text_input(const char *title, const char *initial, unsigned max_chars) {
    pthread_mutex_lock(&ti_lock);
    if (ti_busy) { pthread_mutex_unlock(&ti_lock); return PHONE_TEXT_BUSY; }
    ti_busy = 1; ti_done = 0; ti_result = PHONE_TEXT_PENDING; ti_out[0] = 0;
    ti_max = max_chars && max_chars < PHONE_TEXT_MAX ? max_chars : PHONE_TEXT_MAX;
    snprintf(ti_title, sizeof ti_title, "%s", title ? title : ""); snprintf(ti_init, sizeof ti_init, "%s", initial ? initial : "");
    pthread_t th; int e = pthread_create(&th, NULL, ti_run, NULL);
    if (e) { ti_busy = 0; ti_result = PHONE_TEXT_FAILED; } else pthread_detach(th);
    pthread_mutex_unlock(&ti_lock);
    return e ? PHONE_TEXT_FAILED : 0;
}
int phone_text_input_result(char *out, unsigned size) {
    pthread_mutex_lock(&ti_lock);
    int r = ti_result; if (out && size) snprintf(out, size, "%s", r == PHONE_TEXT_OK ? ti_out : "");
    pthread_mutex_unlock(&ti_lock);
    return r;
}
static int ti_tick(void) {   // main loop: the keyboard closed -> app_event(PHONE_EV_TEXT); 1 if it went out
    pthread_mutex_lock(&ti_lock); int due = ti_done; ti_done = 0; pthread_mutex_unlock(&ti_lock);
    if (due) { L("event: text input closed"); app_event(PHONE_EV_TEXT); }
    return due;
}
