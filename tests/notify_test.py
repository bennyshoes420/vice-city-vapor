"""Exercise the app wrapper and plain payload with a fake clock and PS5 call."""
from pathlib import Path
import subprocess
import tempfile

client = Path('sdk/runtime/client.c').read_text()
start = client.index('int phone_notify(')
wrapper = client[start:client.index('\n}', start) + 2]
source = r'''
#include <assert.h>
#include <time.h>
static struct timespec now;
static int fake_time(clockid_t clock, struct timespec *t) {
    assert(clock == CLOCK_MONOTONIC);
    *t = now;
    return 0;
}
#define clock_gettime fake_time
#include "fbnotify.h"
static int calls, drops, result;
static struct notify_req last;
int sceKernelSendNotificationRequest(int user, struct notify_req *r, size_t n, int flags) {
    assert(!user && !flags && n == 3120 && sizeof *r == n);
    assert((char *)r->message - (char *)r == 45);
    last = *r;
    calls++;
    return result;
}
#define L(...) drops++
/* wrapper */
int main(void) {
    assert(phone_notify(NULL) == -1 && phone_notify("") == -1 && !calls);
    assert(phone_notify("Hi") == 0 && calls == 1);
    struct notify_req expected = { .message = "Hi" };
    assert(!memcmp(&last, &expected, sizeof last));
    now = (struct timespec){2, 999999999};
    assert(phone_notify("early") == FB_NOTIFY_LIMITED && drops == 1 && calls == 1);
    now = (struct timespec){3, 0};
    result = -42;
    assert(fb_notify("ready") == -42 && calls == 2);
    char msg[3080];
    for (int i = 0; i <= 4; i++) {
        memset(msg, 'a', 3074);
        strcpy(msg + 3074 - i, "🍎!");
        now.tv_sec += 3;
        assert(phone_notify(msg) == -42);
        size_t keep = i == 4 ? 3074 : 3074 - i;
        assert(strlen(last.message) == keep && !memcmp(last.message, msg, keep));
    }
}
'''
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / 'notify'
    subprocess.run(['cc', '-Wall', '-Werror', '-Isdk/runtime', '-x', 'c', '-', '-o', exe],
                   input=source.replace('/* wrapper */', wrapper), text=True, check=True)
    subprocess.run([exe], check=True)
