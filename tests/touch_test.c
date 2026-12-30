/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* lib/touch.c's velocities, from presses recorded on an FM-1 (touch_presses.h): soft, normal and hard come out apart
 * and in the playable range, on the low keys and on the top row; the firm end follows a harder and a lighter hand, and
 * a long soft passage does not make soft notes loud; a top-row press waits for its first reading, no longer. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NKEYS 27u
#define PLAT_HOST 1
#define NB 14u
static uint32_t lit_btn, lit_keys;
static uint32_t t_ms, t_keys;
static uint32_t plat_ms(void) { return t_ms; }
static uint32_t plat_keys(void) { return t_keys; }
static uint32_t plat_remote_keys(void) { return 0; }
static uint32_t plat_analog_mask(void) { return 0xFFFFFu; }
static void plat_sense(int on) { (void)on; }
static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
#include "touch.h"
#include "touch.c"
#include "touch_presses.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s: ", #c); printf(__VA_ARGS__); printf("\n"); } } while (0)
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static int median(int *v, int n) { qsort(v, (size_t)n, sizeof *v, cmp); return v[n / 2]; }

static int land(uint32_t key, const uint16_t *v, int n)     /* one press and its release: its velocity, -1 when none */
{
    touch_ev_t e;
    int i, vel = -1;
    for (i = 0; i < n; i++)
        sense_sample(key, v[i] & 0x3FFu, (t_ms += 3) * 24000u, (v[i] & 0x400u) != 0);
    while (touch_take(&e))
        if (e.type == TOUCH_PRESS)
            vel = e.vel;
    for (i = 0; i < 3; i++)
        sense_sample(key, 1023u, (t_ms += 3) * 24000u, 0);
    while (touch_take(&e)) { }
    return vel;
}
static int flat(uint32_t key, uint32_t d)                   /* a press whose driven readings are all d */
{
    uint16_t v[6] = {300, (uint16_t)(d | 0x400u), 200, (uint16_t)(d | 0x400u), 180, (uint16_t)(d | 0x400u)};
    return land(key, v, 6);
}

int main(void)
{
    int got[3][64], n[3] = {0, 0, 0}, m[3], ones = 0, i, a, b;
    uint32_t k;
    touch_on(1);
    for (i = 0; i < (int)(sizeof LOW / sizeof *LOW); i++) {
        int v = land(LOW[i].key, LOW[i].v, 8);
        CHECK(v > 0, "low press %d plays no note", i);
        ones += v == 1;
        got[LOW[i].how][n[LOW[i].how]++] = v;
    }
    for (i = 0; i < 3; i++)
        m[i] = median(got[i], n[i]);
    printf("low keys: soft %d, normal %d, hard %d; %d at 1\n", m[0], m[1], m[2], ones);
    CHECK(ones == 0, "%d presses at velocity 1", ones);
    CHECK(m[0] >= 25 && m[0] <= 65, "soft %d", m[0]);
    CHECK(m[1] >= m[0] + 15, "normal %d, soft %d", m[1], m[0]);
    CHECK(m[2] >= m[1] + 8 && m[2] >= 95, "hard %d, normal %d", m[2], m[1]);

    /* a firm hand (landing at 560): not every press stays at 127 once the firm end has followed it */
    for (i = 0; i < 40; i++)
        (void)flat(5, 560u + (uint32_t)(i % 5) * 8u);
    a = flat(5, 660u);
    CHECK(a >= 80 && a <= 115, "a firm hand's lighter press: %d", a);
    /* a soft passage: 600 soft notes, and a soft note is still soft; a light hand's hard press reaches the top again */
    b = flat(5, 930u);
    for (i = 0; i < 600; i++)
        a = flat(5, 930u);
    CHECK(a <= 50 && a >= b, "soft before %d, after 600 soft notes %d", b, a);
    CHECK(flat(5, 700u) >= 110, "a light hand's hard press: %d", flat(5, 700u));

    /* the top row: the first reading after the press decides, and touch_keys waits for it alone */
    n[0] = n[1] = n[2] = 0;
    for (i = 0; i < (int)(sizeof TOP / sizeof *TOP); i++) {
        k = TOP[i].key;
        t_keys = 0;
        t_ms += 40;
        for (a = 0; a < 12; a++)
            sense_probe(k, 770u, 0);
        (void)touch_keys();
        t_keys = 1u << k;
        CHECK(!(touch_keys() >> k & 1u), "top press %d plays before its reading", i);
        t_ms += 3;
        sense_probe(k, 770u + TOP[i].v[0], 1);
        CHECK(touch_keys() >> k & 1u, "top press %d still waits after its first reading", i);
        a = touch_vel(k);
        for (b = 1; b < 4; b++) {
            t_ms += 3;
            sense_probe(k, 770u + TOP[i].v[b], 1);
            (void)touch_keys();
        }
        CHECK(touch_vel(k) == a, "top press %d: velocity moved from %d to %d", i, a, touch_vel(k));
        got[TOP[i].how][n[TOP[i].how]++] = a;
    }
    for (i = 0; i < 3; i++)
        m[i] = median(got[i], n[i]);
    printf("top row: soft %d, normal %d, hard %d\n", m[0], m[1], m[2]);
    CHECK(m[0] >= 25 && m[0] <= 65, "soft %d", m[0]);
    CHECK(m[1] >= m[0] + 15, "normal %d, soft %d", m[1], m[0]);
    CHECK(m[2] >= m[1] + 15 && m[2] >= 95, "hard %d, normal %d", m[2], m[1]);
    /* no reading at all: the press still plays, after the wait */
    t_keys = 0;
    sense_probe(20, 770u, 0);
    (void)touch_keys();
    t_keys = 1u << 20;
    (void)touch_keys();
    t_ms += 16;
    CHECK(touch_keys() >> 20 & 1u, "a press with no reading never plays");
    CHECK(touch_vel(20) == 100, "its velocity %d", touch_vel(20));
    printf(fails ? "%d checks failed\n" : "all passed\n", fails);
    return fails != 0;
}
