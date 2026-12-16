// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/*
 * hci_usb.c - the PS5's Bluetooth controller 0 over FreeBSD's ugen "USB FS" ioctls (what libusb uses there).
 *
 * /dev/ugen0.2, function 0: events on 0x82, ACL in on 0x81, ACL out on 0x01; commands on the control pipe.
 * The kernel driver stays attached (detaching it kills the DualSense) and polls the same IN endpoints, so we keep
 * many reads queued to get most of the traffic. No HCI_Reset, no interface detach, no claim.
 *
 * Before sending anything, the device's configuration descriptor must show the two-controller layout (function 0's
 * 0x82/0x81/0x01 and function 1's 0x85). Any other device is left alone.
 */
#include "hci.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <dev/usb/usb.h>
#include <dev/usb/usb_ioctl.h>

#define LOG(...) fprintf(stderr, "[usb] " __VA_ARGS__)

#define EP_EVT   0x82
#define EP_AIN   0x81
#define EP_AOUT  0x01
#define N_EVT    48              /* queued event reads (as GhostTooth) */
#define N_AIN    16              /* queued ACL reads */
#define S_OUT    (N_EVT + N_AIN) /* the one ACL-out slot */
#define N_SLOT   (S_OUT + 1)
#define BUFSZ    1024
#define ERR_STALLED 22           /* USB_ERR_STALLED (dev/usb/usbdi.h) */

static struct usb_fs_endpoint g_ep[N_SLOT];
static void    *g_pp[N_SLOT];
static uint32_t g_len[N_SLOT];
static uint8_t  g_buf[N_SLOT][BUFSZ];
static bool     g_busy[N_SLOT], g_stall[N_SLOT];
static int      g_opened;

uint64_t hci_clock_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int submit(hci_state_t *h, int i, uint32_t len, uint16_t flags, uint16_t timeout) {
    g_pp[i] = g_buf[i]; g_len[i] = len;
    g_ep[i].ppBuffer = &g_pp[i]; g_ep[i].pLength = &g_len[i];
    g_ep[i].nFrames = 1; g_ep[i].aFrames = 0; g_ep[i].status = 0;
    g_ep[i].flags = flags | (g_stall[i] ? USB_FS_FLAG_CLEAR_STALL : 0); g_ep[i].timeout = timeout;
    struct usb_fs_start st = { .ep_index = (uint8_t)i };
    if (ioctl(h->fd, USB_FS_START, &st) < 0) return -errno;
    g_busy[i] = true; g_stall[i] = false;
    return 0;
}
static int submit_in(hci_state_t *h, int i) {
    return submit(h, i, BUFSZ, USB_FS_FLAG_SINGLE_SHORT_OK | USB_FS_FLAG_MULTI_SHORT_OK, 0);
}

static int reap(hci_state_t *h) {
    int n = 0; struct usb_fs_complete c;
    while (ioctl(h->fd, USB_FS_COMPLETE, &c) == 0) {
        int i = c.ep_index;
        if (i >= N_SLOT) continue;
        g_busy[i] = false; n++;
        int status = g_ep[i].status;
        if (status == ERR_STALLED) g_stall[i] = true;
        if (i == S_OUT) continue;
        if (status == 0 && g_len[i] > 0) {
            if (i < N_EVT) hci_on_evt_buf(h, g_buf[i], (int)g_len[i]);
            else hci_on_acl_buf(h, g_buf[i], (int)g_len[i]);
        }
        if (h->initialized || h->fd >= 0) submit_in(h, i);               /* keep it queued */
    }
    return n;
}

/* A read whose resubmit failed would stay off the queue for good, and the kernel (which polls the same endpoints)
   would then get more and more of our traffic: put any idle one back. */
static int g_resubmit_fails;
static void refill(hci_state_t *h) {
    for (int i = 0; i < S_OUT; i++)
        if (!g_busy[i] && submit_in(h, i) < 0 && g_resubmit_fails++ < 5) LOG("read %d could not be queued again\n", i);
}

void hci_usb_queued(int *evt, int *acl) {
    int e = 0, a = 0;
    for (int i = 0; i < S_OUT; i++) if (g_busy[i]) { if (i < N_EVT) e++; else a++; }
    *evt = e; *acl = a;
}

int hci_usb_pump(hci_state_t *h, int timeout_ms) {
    if (h->initialized) refill(h);
    int n = reap(h);
    if (n) return n;
    struct pollfd p = { .fd = h->fd, .events = POLLIN | POLLRDNORM | POLLOUT | POLLWRNORM };
    int r = poll(&p, 1, timeout_ms);
    if (r < 0 && errno != EINTR) return -errno;
    return reap(h);
}

int hci_usb_cmd(hci_state_t *h, const uint8_t *cmd, int len) {
    struct usb_ctl_request r;
    memset(&r, 0, sizeof r);
    r.ucr_data = (void *)cmd;
    r.ucr_request.bmRequestType = UT_WRITE_CLASS_DEVICE;    /* 0x20: class request to the device */
    r.ucr_request.bRequest = 0;
    USETW(r.ucr_request.wValue, 0);
    USETW(r.ucr_request.wIndex, h->iface);
    USETW(r.ucr_request.wLength, len);
    return ioctl(h->fd, USB_DO_REQUEST, &r) < 0 ? -errno : 0;
}

int hci_usb_acl_out(hci_state_t *h, const uint8_t *pkt, int len) {
    uint64_t end = hci_clock_ms() + 2000;
    while (g_busy[S_OUT]) {                                              /* the previous one first */
        uint64_t now = hci_clock_ms();
        if (now >= end) return -ETIMEDOUT;
        hci_usb_pump(h, (int)(end - now));
    }
    if (len > BUFSZ) return -EMSGSIZE;
    memcpy(g_buf[S_OUT], pkt, len);
    int r = submit(h, S_OUT, (uint32_t)len, 0, 2000);
    if (r < 0) return r;
    while (g_busy[S_OUT]) {
        uint64_t now = hci_clock_ms();
        if (now >= end) return -ETIMEDOUT;
        hci_usb_pump(h, (int)(end - now));
    }
    return g_ep[S_OUT].status == 0 ? 0 : -EIO;
}

/* The candidates: GhostTooth's /dev/ugen0.2 first. Others only if their descriptor is the same two-controller chip. */
static const char *PATHS[] = { "/dev/ugen0.2", "/dev/ugen0.3", "/dev/ugen0.4", "/dev/ugen1.2", "/dev/ugen1.3", NULL };

static int probe(const char *path, uint16_t *iface) {
    int fd = open(path, O_RDWR);
    if (fd < 0) return -errno;
    static uint8_t cfg[2048];
    struct usb_gen_descriptor d;
    memset(&d, 0, sizeof d);
    d.ugd_data = cfg; d.ugd_maxlen = sizeof cfg; d.ugd_config_index = USB_UNCONFIG_INDEX;   /* the current one */
    if (ioctl(fd, USB_GET_FULL_DESC, &d) < 0) { int e = errno; close(fd); return -e; }
    int f0 = hci_find_function0(cfg, d.ugd_actlen);
    if (f0 < 0) { close(fd); return -ENODEV; }
    *iface = (uint16_t)f0;
    return fd;
}

int hci_usb_open(hci_state_t *h) {
    int fd = -ENODEV;
    for (int i = 0; PATHS[i]; i++) {
        fd = probe(PATHS[i], &h->iface);
        if (fd >= 0) { LOG("Bluetooth chip at %s (function 0 = interface %u)\n", PATHS[i], h->iface); break; }
        if (i == 0) LOG("%s: %s\n", PATHS[i], fd == -ENODEV ? "not the two-controller Bluetooth chip" : strerror(-fd));
    }
    if (fd < 0) return fd;
    h->fd = fd;
    memset(g_ep, 0, sizeof g_ep);
    struct usb_fs_init fi = { .pEndpoints = g_ep, .ep_index_max = N_SLOT };
    if (ioctl(fd, USB_FS_INIT, &fi) < 0) { int e = errno; LOG("USB_FS_INIT: %s\n", strerror(e)); close(fd); h->fd = -1; return -e; }
    for (g_opened = 0; g_opened < N_SLOT; g_opened++) {
        int i = g_opened;
        struct usb_fs_open fo;
        memset(&fo, 0, sizeof fo);
        fo.max_bufsize = BUFSZ; fo.max_frames = 1; fo.ep_index = (uint8_t)i;
        fo.ep_no = i < N_EVT ? EP_EVT : i < S_OUT ? EP_AIN : EP_AOUT;
        if (ioctl(fd, USB_FS_OPEN, &fo) < 0) {
            int e = errno; LOG("USB_FS_OPEN 0x%02x: %s\n", fo.ep_no, strerror(e)); hci_usb_close(h); return -e;
        }
        g_busy[i] = g_stall[i] = false;
    }
    for (int i = 0; i < S_OUT; i++) {
        int r = submit_in(h, i);
        if (r < 0) { LOG("USB_FS_START: %s\n", strerror(-r)); hci_usb_close(h); return r; }
    }
    LOG("%d event reads and %d ACL reads queued\n", N_EVT, N_AIN);
    return 0;
}

void hci_usb_close(hci_state_t *h) {
    if (h->fd < 0) return;
    int fd = h->fd;
    h->fd = -1; h->initialized = false;                                  /* reap() stops resubmitting */
    struct usb_fs_uninit u = { 0 };
    ioctl(fd, USB_FS_UNINIT, &u);                                        /* stops and frees every transfer */
    close(fd);
    memset(g_busy, 0, sizeof g_busy); g_opened = 0;
}
