/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 w0ts */
/* device/usb_trace.h on the host: the ring keeps the last UT_N packets in order, the least gap (the tick counter's wrap
 * included), what each path sent, a packet loaded over one not gone yet; the ring kept at a stop stays as it was while
 * later packets go, a stop counts once until a packet is taken again */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static uint32_t ticks, fm1_ms;
static uint32_t fm1_ticks(void) { return ticks; }
#include "../device/usb_trace.h"

static void send(uint32_t src, uint8_t b, uint32_t gap, uint32_t now)
{
    const uint8_t p[4] = {0x0F, b, 0, 0};
    ticks += gap;
    ut_note(src, p, 4, 0, now);
}
int main(void)
{
    uint32_t i;
    ticks = 0xFFFFFF00u;                            /* (wraps between the first packets) */
    for (i = 0; i < 40u; i++)
        send(1u + (i & 1u), (uint8_t)i, i == 20u ? 300u : 1000u, 0);
    assert(ut.w == 40u && ut.sent[1] == 20u && ut.sent[2] == 20u && ut.both == 0u);
    assert(ut.gap_min == 300u);
    for (i = 24u; i < 40u; i++)
        assert(ut.ev[i % UT_N].b[1] == i);
    fm1_ms = 500;
    ut_stop();
    fm1_ms = 600;
    ut_stop();                                      /* (each poll says so while nothing is taken) */
    assert(ut.stops == 1u && ut.stop_ms == 500u && ut.kept_w == 40u);
    fm1_ms = 900;
    send(2, 99, 5000, 1);
    assert(ut.back_ms == 900u && ut.both == 1u && !ut.stopped);
    assert(ut.ev[40u % UT_N].b[1] == 99u && ut.kept[40u % UT_N].b[1] == 24u);
    ut_stop();
    assert(ut.stops == 2u && ut.kept_w == 41u && ut.kept[40u % UT_N].b[1] == 99u);
    puts("usb trace: OK");
    return 0;
}
