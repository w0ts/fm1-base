/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 w0ts */
/* The USB trace, its taking (fm1.toml usb_trace = true, FM1B_USB_TRACE; the readout: usb_trace.c): what EP1 IN, the MIDI
 * to the computer, was given and when. For a USB MIDI that goes silent while the FM-1 plays on: did the FM-1 stop
 * sending, or the computer stop taking? Included before felucca-bsp's usb.c, which calls the two hooks from the TIMER5
 * interrupt (and from the main loop with the interrupts off). They touch RAM only: one more SIE access would move the
 * very timing looked at. */
#pragma once

#define UT_N 16u                                /* the packets kept, the newest over the oldest */

typedef struct {
    uint32_t t;                                 /* fm1_ticks (24 a microsecond) as TxPktRdy was set */
    uint8_t src;                                /* 1 the poll or the mirror's pump, 2 the clock's own path (usb_midi_rt) */
    uint8_t n;                                  /* bytes */
    uint8_t was, now;                           /* TXCSR1 at the look before the packet was made, and just before TxPktRdy */
    uint8_t b[4];                               /* its first USB-MIDI event */
} ut_ev_t;

static struct {
    ut_ev_t ev[UT_N], kept[UT_N];               /* the ring, and the ring as the computer stopped taking (the last time) */
    uint32_t w, kept_w;                         /* packets since the start; that count at the stop */
    uint32_t sent[3];                           /* by src */
    uint32_t both;                              /* TxPktRdy already up as a packet was loaded: two on one endpoint */
    uint32_t gap_min;                           /* the least ticks between two packets */
    uint32_t stops;                             /* times the computer stopped taking (usb.c tx_deaf) */
    uint32_t stop_ms, back_ms;                  /* the last stop, and the first packet taken after it (fm1_ms) */
    uint8_t stopped;
} ut;

static inline void ut_note(uint32_t src, const uint8_t *p, uint32_t n, uint32_t was, uint32_t now)
{
    const uint32_t t = fm1_ticks();
    ut_ev_t *e = &ut.ev[ut.w % UT_N];
    if (ut.w) {
        const uint32_t gap = t - ut.ev[(ut.w - 1u) % UT_N].t;
        if (ut.w == 1u || gap < ut.gap_min)
            ut.gap_min = gap;
    }
    e->t = t, e->src = (uint8_t)src, e->n = (uint8_t)n, e->was = (uint8_t)was, e->now = (uint8_t)now;
    e->b[0] = p[0], e->b[1] = p[1], e->b[2] = p[2], e->b[3] = p[3];
    ut.w++;
    ut.sent[src < 3u ? src : 0u]++;
    ut.both += now & 1u;
    if (ut.stopped)
        ut.stopped = 0, ut.back_ms = fm1_ms;
}

static inline void ut_stop(void)                /* a packet untaken for FELUCCA_MIDI_TX_STALL_POLLS polls */
{
    uint32_t i;
    if (ut.stopped)
        return;
    for (i = 0; i < UT_N; i++)
        ut.kept[i] = ut.ev[i];
    ut.kept_w = ut.w;
    ut.stopped = 1, ut.stop_ms = fm1_ms, ut.stops++;
}

#define FELUCCA_EP1_NOTE(src, p, n, was, now) ut_note(src, p, n, was, now)
#define FELUCCA_EP1_STOP() ut_stop()
