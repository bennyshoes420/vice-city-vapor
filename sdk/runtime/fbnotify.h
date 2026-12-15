// PS5 popups for plain payloads. Phone apps use phone_notify().
#pragma once
#include <stdint.h>
#include <string.h>
#include <time.h>

struct notify_req { char pad[45]; char message[3075]; };
int sceKernelSendNotificationRequest(int, struct notify_req *, size_t, int);

// phoned and installers send their own status messages outside the app limit.
static inline int fb_notify_send(const char *message) {
    struct notify_req r = {0};
    size_t n = 0;
    while (n < sizeof r.message - 1 && message[n]) n++;
    while (n && (message[n] & 0xc0) == 0x80) n--;   // cut before the whole UTF-8 character
    memcpy(r.message, message, n);
    return sceKernelSendNotificationRequest(0, &r, sizeof r, 0);
}

// One deadline per payload, even when several source files include this header.
__attribute__((weak, visibility("hidden"))) int64_t fb_notify_next_ns;
#define FB_NOTIFY_LIMITED (-2)
static inline int fb_notify(const char *message) {
    struct timespec t;
    if (!message || !*message || clock_gettime(CLOCK_MONOTONIC, &t)) return -1;
    int64_t now = (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
    int64_t next = __atomic_load_n(&fb_notify_next_ns, __ATOMIC_RELAXED);
    if (now < next || !__atomic_compare_exchange_n(&fb_notify_next_ns, &next, now + 3000000000LL,
                                                  0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return FB_NOTIFY_LIMITED;
    return fb_notify_send(message);
}
