/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 w0ts */
/* The USB trace's readout (usb_trace.h; fm1.toml usb_trace = true): tools/fm1_usbtrace.py. Main loop only.
 *   F0 7D 4C 54 F7                 ("LT") asks: text lines, F0 7D 4C 54 <ASCII> F7 each, "end" last
 *   F0 7D 4C 54 op k1..k8 F7       acts on EP1 IN, the key in nibbles (high first):
 *     1  the packet waiting thrown away (FlushFIFO)      2  the same, and the data toggle back to DATA0
 *     3  the packet waiting offered again (TxPktRdy)
 * Over USB, and with the own Wi-Fi stack on UDP port UT_PORT too, a computer on USB or not: the way in left when USB MIDI
 * is silent. Over the network anyone may read; the key is told over USB only, so acting needs the cable first. */
#pragma once

#define UT_PORT 21929u
#if FM1B_WIFI && FM1B_WIFI_OWN
#define UT_NET 1
#else
#define UT_NET 0
#endif

static uint32_t ut_key;                         /* made at the first readout over USB; 0: none yet, no action taken */

#if UT_NET
static struct {
    uint32_t ip, n;
    uint16_t port;
    uint8_t opened, route, req_n;               /* route: the answer in hand goes to the network */
    uint8_t req[16];
    uint8_t out[480];
} ut_net;

static void ut_net_flush(void)
{
    if (ut_net.n)
        (void)plat_net_udp_send((uint16_t)UT_PORT, ut_net.ip, ut_net.port, ut_net.out, ut_net.n);
    ut_net.n = 0;
}
static void ut_net_rx(void *ctx, uint32_t ip, uint16_t port, const uint8_t *p, uint32_t n, int64_t at_us)
{
    (void)ctx, (void)at_us;
    if (ut_net.req_n || n < 5u || n - 2u > sizeof ut_net.req || p[0] != 0xF0u || p[n - 1u] != 0xF7u)
        return;                                 /* (the last one not answered yet: asked again) */
    ut_net.ip = ip, ut_net.port = port;
    memcpy(ut_net.req, p + 1, n - 2u);
    ut_net.req_n = (uint8_t)(n - 2u);
}
#endif

static char *ut_txt(char *q, const char *t)
{
    while (*t)
        *q++ = *t++;
    return q;
}
static char *ut_dec(char *q, const char *name, uint32_t v) { return log_dec(ut_txt(q, name), v); }
static char *ut_hex(char *q, const char *name, uint32_t v)
{
    q = ut_txt(q, name);
    hexs(q, v);
    return q + 8;
}
static void ut_line(char *b, char *end)
{
    uint8_t f[100];
    uint32_t n = 4, k = (uint32_t)(end - b);
    f[0] = 0xF0, f[1] = 0x7D, f[2] = 0x4C, f[3] = 0x54;
    if (k > sizeof f - 5u)
        k = sizeof f - 5u;
    memcpy(f + n, b, k);
    n += k;
    f[n++] = 0xF7;
#if UT_NET
    if (ut_net.route) {
        if (ut_net.n + n > sizeof ut_net.out)
            ut_net_flush();
        memcpy(ut_net.out + ut_net.n, f, n);
        ut_net.n += n;
        return;
    }
#endif
    ota_wire_send(f, n);
}

static void ut_events(const char *name, const ut_ev_t *ev, uint32_t w)
{
    uint32_t i, k = w < UT_N ? w : UT_N;
    for (i = w - k; i != w; i++) {
        const ut_ev_t *e = &ev[i % UT_N];
        char b[96], *q = ut_txt(b, name);
        q = ut_dec(q, " ", i);
        q = ut_dec(q, " t ", e->t);
        q = ut_dec(q, " src ", e->src);
        q = ut_dec(q, " n ", e->n);
        q = ut_hex(q, " csr ", (uint32_t)e->was << 8 | e->now);
        q = ut_hex(q, " ev ", (uint32_t)e->b[0] << 24 | (uint32_t)e->b[1] << 16 | (uint32_t)e->b[2] << 8 | e->b[3]);
        ut_line(b, q);
    }
}

/* the port a host (a Launchpad, a Digitone): EP1 is the hosted device's then, not looked at and not acted on */
static int ut_host(void)
{
#if FELUCCA_USB_HOST
    return usb_host_active() != 0;
#else
    return 0;
#endif
}

static void ut_print(int usb_side)
{
    static ut_ev_t ev[UT_N], kept[UT_N];        /* (copied with the interrupts off, sent with them on) */
    char b[96], *q;
    uint32_t f, w, kept_w, csr1, csr2, t;
    f = irq_save();
    memcpy(ev, ut.ev, sizeof ev);
    memcpy(kept, ut.kept, sizeof kept);
    w = ut.w, kept_w = ut.kept_w;
    csr1 = csr2 = 0;
    if (!ut_host()) {
        sie_wr(S_INDEX, 1);
        csr1 = sie_rd(S_TXCSR1), csr2 = sie_rd(S_TXCSR2);
    }
    t = fm1_ticks();
    irq_restore(f);
    q = ut_dec(b, "now ms ", fm1_ms);
    q = ut_dec(q, " t ", t);
    q = ut_hex(q, " csr ", csr1 << 8 | csr2);
    q = ut_dec(q, " deaf ", tx_deaf);
    q = ut_dec(q, " wait ", tx_wait);
    ut_line(b, q);
    q = ut_dec(b, "usb host ", (uint32_t)ut_host());
    q = ut_dec(q, " config ", usb.config);
    q = ut_dec(q, " suspended ", usb.suspended);
    q = ut_dec(q, " resets ", usb.resets);
    q = ut_dec(q, " setups ", usb.setups);
    q = ut_dec(q, " sof ", usb.sof_seen);
    q = ut_dec(q, " rx ", usb.rx_pkts);
    ut_line(b, q);
    q = ut_dec(b, "queues sysex ", so_w - so_r);
    q = ut_dec(q, " busy ", sx_busy);
    q = ut_dec(q, " midi ", mo_w - mo_r);
    ut_line(b, q);
    q = ut_dec(b, "sent poll ", ut.sent[1]);
    q = ut_dec(q, " clock ", ut.sent[2]);
    q = ut_dec(q, " both ", ut.both);
    q = ut_dec(q, " gapmin ", ut.gap_min);
    ut_line(b, q);
    q = ut_dec(b, "stops ", ut.stops);
    q = ut_dec(q, " at ms ", ut.stop_ms);
    q = ut_dec(q, " back ms ", ut.back_ms);
    ut_line(b, q);
#if FELUCCA_UAC
    {                                           /* the recording's stream (felucca-bsp uac): told to run, read, fed, sent */
        uint32_t c4 = 0;
        f = irq_save();
        if (!ut_host()) {
            sie_wr(S_INDEX, 4);
            c4 = (uint32_t)sie_rd(S_TXCSR1) << 8 | sie_rd(S_TXCSR2);
        }
        irq_restore(f);
        q = ut_dec(b, "rec alt ", uac.alt);
        q = ut_dec(q, " go ", uac.go);
        q = ut_dec(q, " flow ", uac.flowing);
        q = ut_dec(q, " feed ", uac.feed);
        q = ut_dec(q, " queued ", uac.queued);
        q = ut_dec(q, " wait ", uac.wait);
#if FELUCCA_UAC_MEM
        q = ut_dec(q, " mem ", ua_mem != 0);
#endif
        q = ut_hex(q, " csr ", c4);
        ut_line(b, q);
        q = ut_dec(b, "rec packets ", uac.pkts);
        q = ut_dec(q, " missed ", uac.missed);
        q = ut_dec(q, " under ", uac.underruns);
        q = ut_dec(q, " over ", uac.overruns);
        q = ut_dec(q, " stalls ", uac.stalls);
        q = ut_dec(q, " starts ", uac.starts);
        ut_line(b, q);
    }
#endif
    if (usb_side) {
        if (!ut_key)
            ut_key = (t * 2654435761u ^ fm1_ms) | 1u;
        ut_line(b, ut_hex(b, "key ", ut_key));
    }
    ut_events("ring", ev, w);
    if (ut.stops)
        ut_events("stop", kept, kept_w);
    ut_line(b, ut_txt(b, "end"));
}

static void ut_act(uint32_t op)
{
    char b[48], *q;
    uint32_t f = irq_save(), was, now;
    sie_wr(S_INDEX, 1);
    was = sie_rd(S_TXCSR1);
    if (op == 1u || op == 2u)
        sie_wr(S_TXCSR1, op == 2u ? 0x48u : 0x08u);
    else if (op == 3u)
        sie_wr(S_TXCSR1, was | 0x01u);
    now = sie_rd(S_TXCSR1);
    irq_restore(f);
    q = ut_dec(b, "act ", op);
    q = ut_hex(q, " csr ", was << 8 | now);
    ut_line(b, q);
    ut_line(b, ut_txt(b, "end"));
}

static int ut_frame(const uint8_t *p, uint32_t n, int usb_side)   /* the bytes between F0 and F7; 1 taken */
{
    uint32_t i, key = 0;
    if (n < 3u || p[0] != 0x7Du || p[1] != 0x4Cu || p[2] != 0x54u)
        return 0;
    if (n == 3u) {
        ut_print(usb_side);
    } else if (n == 12u) {
        for (i = 4; i < 12u; i++)
            key = key << 4 | (p[i] & 15u);
        if (ut_key && key == ut_key && p[3] >= 1u && p[3] <= 3u && !ut_host())
            ut_act(p[3]);
    }
    return 1;
}

static void ut_poll(void)                       /* main loop: the network's request, answered to the one who asked */
{
#if UT_NET
    if (!ut_net.opened && plat_net_udp_open((uint16_t)UT_PORT, ut_net_rx, 0) == 0)
        ut_net.opened = 1;
    if (!ut_net.req_n)
        return;
    ut_net.route = 1;
    (void)ut_frame(ut_net.req, ut_net.req_n, 0);
    ut_net_flush();
    ut_net.route = 0;
    ut_net.req_n = 0;
#endif
}
