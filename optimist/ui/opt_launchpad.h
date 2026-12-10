/* SPDX-License-Identifier: GPL-3.0-only */
/* A Launchpad on Optimist's USB host (LAUNCHPAD, under USB_HOST: Optimist's io/launchpad/, jank's app in third_party/jank). While the
 * device on the port is a Launchpad (its product name: lp_name_ok), the port's packets come raw (plat_usb_host_raw: every
 * cable, SysEx too) to the app instead of the tracks' MIDI input, and the app's packets (its mode's SysEx, the lights) go
 * out on TO_USB; the sequencer's own MIDI out to the port (opt_core.c's drain: notes, CLOCK OUT) is held back meanwhile,
 * so the Launchpad hears only the app. Main loop (app_loop), every pass: attach / detach, the packets in, the app's
 * step, the packets out while fm1-base's ring has room. Included by ui/opt_ui.c after Optimist's UI (the app selects
 * tracks and says things through it). */
#pragma once
#if FELUCCA_LAUNCHPAD && FELUCCA_USB_HOST
#include "io/launchpad/launchpad.c"             /* Optimist's: the FM-1 as the app's unit, jank's app, the packets */
#define OLP_OUT_KEEP 8u                          /* slots of fm1-base's out ring left for everything else */
#ifdef APP_USB_HOST_DEVS
/* Two devices on the hub (APP_USB_HOST_DEVS 2, the User 2026-12-04): a Launchpad and a Digitone II at once. The Launchpad
 * gets its packets on its own ring (plat_usb_host_dev_tx); the Digitone gets the sequencer's MIDI out (TO_USB:
 * plat_usb_host_midi_to) and the clock, whatever CLOCK OUT says (opt_ui_clock_host), as soon as it is seen. Without a
 * Digitone the Launchpad is the port's only listener and the sequencer's out is held back from it, as with one device. */
static int8_t olp_dev = -1, olp_dn2 = -1;        /* the device index of each, -1 none */
static int olp_find(int (*is)(const char *))
{
    int i;
    for (i = 0; i < APP_USB_HOST_DEVS; i++)
        if (plat_usb_host_dev_up(i) && is(plat_usb_host_dev_name(i)))
            return i;
    return -1;
}
static int olp_is_dn2(const char *name)         /* its product string names it ("Digitone II"; jank's jlx_has) */
{
    static const char want[] = "Digitone";
    uint32_t i, k;
    for (i = 0; name[i]; i++) {
        for (k = 0; want[k] && name[i + k] == want[k]; k++)
            ;
        if (!want[k])
            return 1;
    }
    return 0;
}
static int olp_is_lp(const char *name) { return lp_name_ok(name); }
/* a device found or gone on the hub: the big message in the middle, as the panel's own (ui_say with toast_next) */
static void olp_toast(const char *a, const char *b)
{
    ui.toast_next = 1;
    ui_say(a, b);
    ui.toast_next = 0;
}
#ifdef APP_USB_HOST_AUDIO
/* The Digitone's live control (dn2-wishes, jank's core/jank_dn2live.c): LIVE ON (cmd 44, sub 1) with the DAC role (what
 * 2: the FM-1 plays its audio, no notes pushed), again every OLP_LIVE_MS while it is on the hub (the lease is 10 s); its
 * USB pair then carries its cue mix (picked on the Digitone: FUNC + a track). Its answers are read by olp_dn2_rx (LIVE STATUS, below). A request: F0 00 20 3C 7D 01, then {seq hi, seq lo, cmd, args} packed 7 bit (a header byte of the bytes'
 * top bits, then 7 bytes), F7 */
#define OLP_LIVE_MS 4000u
static uint16_t olp_seq;
static uint32_t olp_live_ms, olp_live_n, olp_live_full;   /* LIVE ON frames sent; not sent (the device's ring full) */
static uint8_t olp_live_sent;
static uint32_t olp_sx_frame(uint8_t cmd, const uint8_t *args, uint32_t nargs, uint8_t *o)
{
    uint8_t body[7];
    uint32_t i, n = 6, hdr = 0;
    static const uint8_t head[6] = {0xF0, 0x00, 0x20, 0x3C, 0x7D, 0x01};
    olp_seq = (uint16_t)(olp_seq + 1u == 0x4000u ? 1u : olp_seq + 1u);
    body[0] = (uint8_t)(olp_seq >> 8), body[1] = (uint8_t)olp_seq, body[2] = cmd;
    for (i = 0; i < nargs && i < 4u; i++)
        body[3 + i] = args[i];
    for (i = 0; i < 6u; i++)
        o[i] = head[i];
    for (i = 0; i < 3u + nargs && i < 7u; i++)
        if (body[i] & 0x80u)
            hdr |= 1u << (6u - i);
    o[n++] = (uint8_t)hdr;
    for (i = 0; i < 3u + nargs && i < 7u; i++)
        o[n++] = body[i] & 0x7Fu;
    o[n++] = 0xF7;
    return n;
}
/* a SysEx frame as USB-MIDI packets (cable 0: CIN 4 for three bytes going on, 5 / 6 / 7 for the last one to three) on
 * the device's own ring; 0 = no room (nothing sent) */
static int olp_sx_send(int dev, const uint8_t *f, uint32_t n)
{
    uint32_t i;
    if (plat_usb_host_dev_room(dev) < (int)((n + 2u) / 3u) + 1)
        return 0;
    for (i = 0; i < n; i += 3u) {
        uint32_t k = n - i < 3u ? n - i : 3u, cin = n - i > 3u ? 4u : 4u + k;
        uint32_t pkt = cin | (uint32_t)f[i] << 8 | (k > 1u ? (uint32_t)f[i + 1] << 16 : 0u) | (k > 2u ? (uint32_t)f[i + 2] << 24 : 0u);
        (void)plat_usb_host_dev_tx(dev, pkt);
    }
    return 1;
}
/* LIVE STATUS (cmd 44, sub 0; dn2-wishes live.c lc_rx, live-control.md "44 LIVE"): asked every OLP_STAT_MS, the
 * answer's SysEx taken raw (plat_usb_host_dev_raw 2), unpacked; status data byte 0 = the protocol (16), 125 cue mode,
 * 126 0 / 1 DIM / 2 BRIGHT, 127-128 the mask (high byte first). Every change of those is logged with its time, for
 * dn2-wishes' cue test (a cue that falls back to 0 on its own: the DAC check, cue.c cue_poll, a guess of theirs) */
#define OLP_STAT_MS 250u
#define OLP_SX_MAX 200u
#define OLP_CUE_LOG 64u
static uint8_t olp_sx[OLP_SX_MAX], olp_sx_on;
static uint32_t olp_sx_n, olp_stat_ms, olp_stat_asked, olp_stat_replies, olp_stat_bad;
static uint32_t olp_cue_log[OLP_CUE_LOG][2];     /* {ms, 125 << 24 | 126 << 16 | mask} */
static uint32_t olp_cue_n, olp_cue_last = 0xFFFFFFFFu;
static void olp_stat_frame(const uint8_t *f, uint32_t n, uint32_t now)
{
    static const uint8_t head[6] = {0xF0, 0x00, 0x20, 0x3C, 0x7D, 0x01};
    uint8_t b[OLP_SX_MAX];
    uint32_t i, m = 0, v;
    for (i = 0; i < 6u; i++)
        if (i >= n || f[i] != head[i])
            return;                              /* (not the live channel's) */
    for (i = 6; i < n && f[i] != 0xF7; ) {      /* a header byte of the top bits, then up to 7 bytes */
        const uint8_t hdr = f[i++];
        uint32_t k;
        for (k = 0; k < 7u && i < n && f[i] != 0xF7 && m < sizeof b; k++)
            b[m++] = (uint8_t)(f[i++] | ((hdr >> (6u - k)) & 1u) << 7);
    }
    if (m < 4u + 129u || b[2] != (44u | 0x80u) || b[4] != 16u) {   /* (an answer: the command | 0x80, dn2-wishes
                                                 * protocol.py; b[3] the status, 0 OK) */
        olp_stat_bad++;                          /* (another command's answer, or not the protocol this reads) */
        return;
    }
    olp_stat_replies++;
    v = (uint32_t)b[4 + 125] << 24 | (uint32_t)b[4 + 126] << 16 | (uint32_t)b[4 + 127] << 8 | b[4 + 128];
    if (v != olp_cue_last && olp_cue_n < OLP_CUE_LOG) {
        olp_cue_log[olp_cue_n][0] = now, olp_cue_log[olp_cue_n][1] = v;
        olp_cue_n++;
    }
    olp_cue_last = v;
}
static void olp_dn2_rx(int dn2, uint32_t now)
{
    uint32_t pkt;
    while (plat_usb_host_dev_rx(dn2, &pkt)) {
        const uint32_t cin = pkt & 15u, k = cin == 5u ? 1u : cin == 6u ? 2u : 3u;
        uint32_t j;
        for (j = 0; j < k; j++) {
            const uint8_t c = (uint8_t)(pkt >> (8u + 8u * j));
            if (c == 0xF0)
                olp_sx_on = 1, olp_sx_n = 0;
            if (!olp_sx_on)
                continue;
            if (olp_sx_n < OLP_SX_MAX)
                olp_sx[olp_sx_n++] = c;
            if (c == 0xF7) {
                olp_sx_on = 0;
                olp_stat_frame(olp_sx, olp_sx_n, now);
            }
        }
    }
}
static void olp_dn2_stat(int dn2, uint32_t now)
{
    static const uint8_t st[1] = {0};            /* sub STATUS */
    uint8_t f[16];
    if (now - olp_stat_ms < OLP_STAT_MS)
        return;
    if (olp_sx_send(dn2, f, olp_sx_frame(44, st, sizeof st, f)))
        olp_stat_ms = now, olp_stat_asked++;
}
static void olp_dn2_live(int dn2, uint32_t now)
{
    static const uint8_t on[2] = {1, 2};         /* sub ON, what 2: the DAC role */
    uint8_t f[16];
    if (dn2 < 0) {
        olp_live_sent = 0;
        return;
    }
    if (olp_live_sent && now - olp_live_ms < OLP_LIVE_MS)
        return;
    if (olp_sx_send(dn2, f, olp_sx_frame(44, on, sizeof on, f)))
        olp_live_ms = now, olp_live_sent = 1, olp_live_n++;
    else
        olp_live_full++;
}
#endif
/* the console's usbh cue: k < 0 the counts {asked, replies, bad, entries}; else entry k {ms, 125 << 24 | 126 << 16 |
 * mask}; 0 past the end. A negative k below -1 starts the log again */
int opt_lp_cue(int k, uint32_t e[4])
{
#ifdef APP_USB_HOST_AUDIO
    if (k < -1) {
        olp_cue_n = 0, olp_cue_last = 0xFFFFFFFFu;
        return 0;
    }
    if (k < 0) {
        e[0] = olp_stat_asked, e[1] = olp_stat_replies, e[2] = olp_stat_bad, e[3] = olp_cue_n;
        return 1;
    }
    if ((uint32_t)k >= olp_cue_n)
        return 0;
    e[0] = olp_cue_log[k][0], e[1] = olp_cue_log[k][1];
    return 1;
#else
    (void)k, (void)e;
    return 0;
#endif
}
/* the console's usbh (opt_console.h): d[0] the Launchpad's device, d[1] the Digitone's (-1 none), d[2] LIVE ON frames
 * sent, d[3] not sent (ring full), d[4] the longest gap between two polls in ms and d[5] the polls, since the last read */
static uint32_t olp_poll_ms, olp_gap_max, olp_polls;   /* the main loop's pace here: the longest gap between two polls */
void opt_lp_diag(int32_t d[6])
{
    d[0] = olp_dev, d[1] = olp_dn2;
    d[4] = (int32_t)olp_gap_max, d[5] = (int32_t)olp_polls;
    olp_gap_max = olp_polls = 0;                 /* (since the last read) */
#if FELUCCA_LAUNCHPAD_DN2
    d[2] = -1, d[3] = (int32_t)lp_switch_diag();   /* (no LIVE ON of its own here: jank's; d[3] the switch, launchpad.c) */
#elif defined APP_USB_HOST_AUDIO
    d[2] = (int32_t)olp_live_n, d[3] = (int32_t)olp_live_full;
#else
    d[2] = d[3] = 0;
#endif
}
#if FELUCCA_LAUNCHPAD_DN2
static int lp_dn2_room(void) { return olp_dn2 >= 0 ? plat_usb_host_dev_room(olp_dn2) : 0; }
static void lp_dn2_tx(uint32_t pkt)
{
    if (olp_dn2 >= 0)
        (void)plat_usb_host_dev_tx(olp_dn2, pkt);
}
static int64_t lp_link_phase(int64_t ub, int64_t q)   /* ub modulo q, in [0, q) (jank_fm1.h JDM_PHASE): Link's own division, no 64-bit % */
{
#if defined(WIFI_ON_FM1B) && FELUCCA_LINK
    return plat_link_phase(ub, q);
#else
    (void)ub, (void)q;
    return 0;                          /* (never asked: without Link lp_link_beat says not running) */
#endif
}
static int lp_link_beat(int64_t *ub, int32_t *mpb)   /* LINK MODE's time to the bar line (launchpad.c): Link's beat now and tempo; 0 not running */
{
#if defined(WIFI_ON_FM1B) && FELUCCA_LINK
    int64_t b = plat_link_on() ? plat_link_beat_at(plat_link_now()) : -1;
    if (b < 0)
        return 0;
    *ub = b;
    *mpb = plat_link_mpb();
    return 1;
#else
    (void)ub, (void)mpb;
    return 0;
#endif
}
#endif
void opt_lp_poll(uint32_t now)
{
    uint32_t pkt;
    int lp = olp_find(olp_is_lp), dn2 = olp_find(olp_is_dn2);
    if (olp_polls++ && now - olp_poll_ms > olp_gap_max)
        olp_gap_max = now - olp_poll_ms;
    olp_poll_ms = now;
    if (dn2 != olp_dn2) {
        olp_dn2 = (int8_t)dn2;
#ifdef APP_USB_HOST_AUDIO
        if (dn2 >= 0)
            plat_usb_host_dev_raw(dn2, 2);       /* (its SysEx to olp_dn2_rx: the live channel's answers) */
        olp_sx_on = 0;
#endif
        opt_ui_clock_host(dn2 >= 0);
        olp_toast("DIGITONE ", dn2 >= 0 ? "ON USB" : "GONE");
#if FELUCCA_LAUNCHPAD_DN2
        lp_dn2_present(dn2 >= 0);                /* (the Launchpad's switch: Session + scene 2 drives it) */
#endif
    }
#if FELUCCA_LAUNCHPAD_DN2                        /* the Digitone's live control is jank's (jank_lpdn2: the lease, the Launchpad's reads) */
    if (dn2 >= 0) {
        while (plat_usb_host_dev_rx(dn2, &pkt))
            lp_dn2_rx(pkt);
        if (lp < 0)
            lp_step(now);                        /* (its live control runs without the Launchpad too) */
    }
#elif defined APP_USB_HOST_AUDIO
    olp_dn2_live(dn2, now);
    if (dn2 >= 0) {
        olp_dn2_rx(dn2, now);
        olp_dn2_stat(dn2, now);
    }
#endif
    if (lp != olp_dev) {
        if (olp_dev >= 0) {
            plat_usb_host_dev_raw(olp_dev, 0);
            lp_detach();
        }
        olp_dev = (int8_t)lp;
        if (lp >= 0) {
            plat_usb_host_dev_raw(lp, 1);
            lp_attach(plat_usb_host_dev_name(lp));
        }
        olp_toast("LAUNCHPAD ", lp >= 0 ? "ON USB" : "GONE");
    }
    plat_usb_host_midi_to(dn2 >= 0 ? dn2 : lp >= 0 ? lp : 0);
    opt_lp_on = (uint8_t)(lp >= 0 && dn2 < 0);  /* (held back from the Launchpad only when it is the port's listener) */
    if (lp < 0)
        return;
    while (plat_usb_host_dev_rx(lp, &pkt))
        lp_in(pkt);
    lp_step(now);
    while (plat_usb_host_dev_room(lp) > 0 && lp_out(&pkt))
        if (!plat_usb_host_dev_tx(lp, pkt))
            break;                               /* (lp_out's packet is lost: the next full refresh puts the lights right) */
}
#else
void opt_lp_poll(uint32_t now)
{
    uint32_t pkt;
    int up = plat_usb_host_state() == USBH_CONNECTED && lp_name_ok(plat_usb_host_name());
    if (up != (int)opt_lp_on) {
        opt_lp_on = (uint8_t)up;
        plat_usb_host_raw(up);
        if (up)
            lp_attach(plat_usb_host_name());
        else
            lp_detach();
    }
    if (!opt_lp_on)
        return;
    while (plat_usb_host_rx(&pkt))
        lp_in(pkt);
    lp_step(now);
    while (plat_midi_out_room(TO_USB) > OLP_OUT_KEEP && lp_out(&pkt))
        plat_midi_send(pkt, TO_USB);
}
#endif
#else
void opt_lp_poll(uint32_t now) { (void)now; }
#endif
