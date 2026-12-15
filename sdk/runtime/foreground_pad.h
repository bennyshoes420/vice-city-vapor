// Controller feed for the active live page. Included by host.c.
#pragma once

static void foreground_pad_send(const struct app *a, int active, uint16_t held) {
    static uint32_t sequence;
    struct ph_pad packet = {
        .h = { .type = PH_PAD, .ver = PH_VER, .len = sizeof packet, .token = a->token },
        .sequence = ++sequence,
        .held = active ? held : 0,
        .active = !!active,
    };
    memcpy(packet.h.slug, a->slug, sizeof packet.h.slug);
    sendto(g_sock, &packet, sizeof packet, 0, (const struct sockaddr *)&a->addr, sizeof a->addr);
}

static uint64_t options_sample;
static double options_at;
static int options_owned;

static void options_release(void) {
    if (g_options && options_owned) w64(OPT_CTL, 0);
    options_owned = 0;
    options_at = 0;
}

// Wait for a new producer sample after every handoff. Never renew a dead feed.
static int options_tick(double now, uint32_t *raw) {
    uint64_t sample;
    if (dr(OPT_CTL + 8, &sample, sizeof sample)) { options_release(); return 0; }
    if (!options_at || now < options_at || now - options_at > .12) {
        options_release();
        options_sample = sample;
        options_at = now;
        return 0;
    }
    int tap = 0;
    if (sample >> 32 != options_sample >> 32) {
        tap = options_owned && (uint16_t)(sample >> 16) != (uint16_t)(options_sample >> 16);
        options_sample = sample;
        options_at = now;
    } else if (!options_owned) return 0;
    if (!options_owned && (uint16_t)(sample | *raw)) return 0;
    *raw = (*raw & ~0x800u) | (sample & 0x800);
    if (w64(OPT_CTL, __builtin_ia32_rdtsc())) options_release();
    else options_owned = 1;
    return tap;
}

static void foreground_pad_tick(void) {
    static int previous = -1, previous_game, armed;
    static uint32_t token;
    static double last_sample;
    int index = !g_held && g_active >= 0 && g_active < PH_MAXAPPS && A[g_active].live_pad &&
                live_page_visible(&A[g_active]) ? g_active : -1;
    if (index != previous || g_pid != previous_game || (index >= 0 && token != A[index].token)) {
        if (previous >= 0 && A[previous].used && A[previous].token == token)
            foreground_pad_send(&A[previous], 0, 0);
        options_release();
        previous = index;
        previous_game = g_pid;
        token = index >= 0 ? A[index].token : 0;
        armed = 0;
        last_sample = 0;
    }
    if (index < 0) return;
    const double now = phone_now();
    if (now >= last_sample && now - last_sample < .004) return;
    last_sample = now;

    // The 01.002.001 controller word already used by the compatibility host.
    // Live-page negotiation requires the active, supported game session.
    uint32_t raw = 0;
    if (dr(UINT64_C(0xE463660), &raw, sizeof raw)) {
        foreground_pad_send(&A[index], 0, 0);
        options_release();
        armed = 0;
        return;
    }
    int tap = 0;
    if (g_options && A[index].live_options && g_focus == 1 && now >= A[index].heard && now - A[index].heard < .35)
        tap = options_tick(now, &raw);
    else options_release();
    const uint16_t held = (uint16_t)(((raw >> 8) & 0xffu) | ((raw & 0xffu) << 8));
    // Ignore the Cross press that opened the page until the controller is neutral.
    if (!held) armed = 1;
    const uint16_t options = 0x0008;  // PHONE_PAD_OPTIONS in phone.h
    if (armed && tap && !(held & options))
        foreground_pad_send(&A[index], 1, held | options);
    foreground_pad_send(&A[index], 1, armed ? held : 0);
}
