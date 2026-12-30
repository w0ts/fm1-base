/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Joining over a lossy air: two Link nodes (link/link.c), each datagram lost with a chance of LOSS % and 2 to 6 ms late; the seconds until both
 * are in one session, 200 runs. At 20 % (measured beside a jank joined to a router, 2026-12-30: 15 to 30 %) every run joins, 9 of 10 in 5 s */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../link/link.c"
struct dg { int used, to; int64_t at; uint32_t ip, n; uint16_t port; uint8_t b[512]; };
static struct dg q[256]; static struct lk_node nd[2]; static int64_t T; static int loss;
static int snd(void *c, uint32_t ip, uint16_t port, const uint8_t *d, uint32_t n)
{
    int me = (int)(long)c, i; (void)ip;
    if (rand() % 100 < loss) return 0;
    for (i = 0; i < 256; i++) if (!q[i].used) { q[i].used = 1; q[i].to = !me; q[i].at = T + 2000 + rand() % 4000; q[i].ip = 0xA9FE0101u + (uint32_t)me; q[i].port = LK_MCAST_PORT; q[i].n = n; memcpy(q[i].b, d, n); break; }
    (void)port; return 0;
}
static int cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
int main(int ac, char **av)
{
    static double r[200]; int run, i, never = 0; loss = ac > 1 ? atoi(av[1]) : 20;
    for (run = 0; run < 200; run++) {
        srand((unsigned)run + 1u); memset(q, 0, sizeof q); T = 0;
        for (i = 0; i < 2; i++) { struct lk_cfg c; memset(&c, 0, sizeof c); c.send = snd; c.ctx = (void *)(long)i; lk_init(&nd[i], &c, 77u + (unsigned)(run * 2 + i) * 7919u, 500000); lk_set_addr(&nd[i], 0xA9FE0101u + (uint32_t)i, LK_MCAST_PORT); }
        lk_enable(&nd[0], 1, 0);
        for (r[run] = 300; T < 300000000; T += 500) {
            if (T == 5000000) lk_enable(&nd[1], 1, T);
            for (i = 0; i < 256; i++) if (q[i].used && q[i].at <= T) { q[i].used = 0; lk_rx(&nd[q[i].to], T, q[i].ip, q[i].port, q[i].b, q[i].n); }
            lk_poll(&nd[0], T); if (T >= 5000000) lk_poll(&nd[1], T);
            if (T > 5000000 && !memcmp(nd[0].sess, nd[1].sess, 8) && lk_peers(&nd[0]) && lk_peers(&nd[1])) { r[run] = (double)(T - 5000000) / 1e6; break; }
        }
        never += r[run] >= 300;
    }
    qsort(r, 200, sizeof *r, cmp); printf("loss %2d%%: median %.1f s, 90%% within %.1f s, worst %.1f s, not joined in 295 s: %d of 200\n", loss, r[100], r[180], r[199], never);
    return never || r[180] > 5.0;
}
