/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (C) 2026 Charles Vestal */
/* Bluetooth audio at its true rate. The FM-1's I2S clock is 24 MHz / 544 = 44,117.647 Hz, the stream is 44,100: sent as it
 * is, the device gets 17.6 frames a second too many, its buffer fills and it skips, every few minutes or so (a TMA-2,
 * 2026-12-14: every packet sent in time, USB audio whole). 44,100 / 44,117.647 is 2499 / 2500: of 2500 frames 2499, each
 * 1/2499 of a frame later in the input than the one before, by a 12-tap windowed sinc. 2499 is 49 x 51: 49 steps of the
 * filter a round, its taps moved to the next step's in 51 equal parts. The table holds the first 25 of its 50 rows: row
 * 49 - i is row i backwards (br_tap). Pure, host-tested by tests/bt/bt_rate_test.c */
static const int16_t BR_TAPS[25][12] = {
    {0, 0, 0, 0, 0, 32767, 0, 0, 0, 0, 0, 0},
    {-15, 47, -113, 248, -609, 32747, 638, -256, 117, -49, 16, -3},
    {-30, 92, -222, 487, -1189, 32680, 1305, -519, 237, -100, 33, -6},
    {-43, 136, -327, 716, -1738, 32564, 1998, -789, 361, -152, 51, -9},
    {-56, 176, -427, 935, -2256, 32404, 2718, -1064, 487, -206, 70, -13},
    {-68, 215, -521, 1143, -2742, 32197, 3462, -1343, 614, -261, 89, -17},
    {-78, 251, -611, 1339, -3196, 31945, 4230, -1626, 744, -317, 108, -21},
    {-88, 284, -695, 1524, -3617, 31647, 5020, -1911, 874, -374, 129, -25},
    {-97, 315, -773, 1697, -4006, 31308, 5830, -2198, 1004, -431, 149, -30},
    {-104, 343, -845, 1857, -4362, 30922, 6659, -2484, 1135, -488, 170, -35},
    {-111, 368, -911, 2003, -4686, 30499, 7505, -2769, 1264, -545, 191, -40},
    {-117, 391, -970, 2137, -4977, 30032, 8367, -3052, 1392, -602, 212, -45},
    {-122, 411, -1024, 2258, -5235, 29522, 9243, -3330, 1519, -658, 234, -50},
    {-126, 428, -1071, 2365, -5461, 28980, 10130, -3604, 1642, -714, 255, -56},
    {-129, 443, -1113, 2458, -5655, 28399, 11027, -3871, 1762, -768, 276, -61},
    {-131, 455, -1147, 2538, -5818, 27782, 11932, -4130, 1878, -820, 296, -67},
    {-132, 464, -1176, 2605, -5951, 27134, 12843, -4381, 1990, -871, 316, -73},
    {-133, 471, -1199, 2658, -6053, 26454, 13757, -4620, 2096, -920, 336, -79},
    {-133, 475, -1215, 2699, -6125, 25739, 14674, -4848, 2197, -966, 355, -84},
    {-132, 477, -1226, 2726, -6170, 25001, 15589, -5062, 2291, -1009, 373, -90},
    {-130, 477, -1231, 2742, -6186, 24233, 16502, -5262, 2378, -1050, 390, -95},
    {-128, 475, -1230, 2744, -6176, 23444, 17410, -5446, 2457, -1087, 405, -100},
    {-126, 470, -1224, 2735, -6140, 22632, 18311, -5612, 2527, -1120, 420, -105},
    {-122, 464, -1212, 2715, -6079, 21798, 19202, -5760, 2589, -1150, 433, -110},
    {-119, 455, -1196, 2683, -5995, 20950, 20082, -5888, 2641, -1175, 445, -115},
};
#define BR_N 12u
struct bt_rate {
    float l[2u * BR_N], r[2u * BR_N];              /* the last 12 frames, each written twice, 12 apart: from at on they lie
                                                    * in a row, the oldest first */
    uint32_t at;
    uint8_t step, part;                            /* 0..48, 0..50: the next output's place between two frames */
    float c[BR_N], d[BR_N];                        /* its taps, and their change in 4 outputs (moved every fourth: a
                                                    * residue at -64 dB at 10 kHz) */
};
static inline int br_tap(uint32_t row, uint32_t t)
{
    return row < 25u ? BR_TAPS[row][t] : BR_TAPS[49u - row][BR_N - 1u - t];
}
static void bt_rate_step(struct bt_rate *s)
{
    for (uint32_t t = 0; t < BR_N; t++) {
        int h = br_tap(s->step, t);
        s->c[t] = (float)h * (1.0f / 32768.0f);
        s->d[t] = (float)(br_tap(s->step + 1u, t) - h) * (4.0f / (32768.0f * 51.0f));
    }
}
static void bt_rate_init(struct bt_rate *s)
{
    for (uint32_t t = 0; t < 2u * BR_N; t++)
        s->l[t] = s->r[t] = 0.0f;
    s->at = 0;
    s->step = s->part = 0;
    bt_rate_step(s);
}
static inline int16_t br_16(float v)
{
    return (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)(v + (v < 0.0f ? -0.5f : 0.5f)));
}
/* a frame in: 1 and the next one out, or 0 (one in 2500: none). ~90 instructions: it runs in the audio interrupt */
static int bt_rate_put(struct bt_rate *s, int l, int r, int16_t out[2])
{
    const float *pl, *pr, *c = s->c;
    float yl, yr;
    uint32_t k = s->at;
    s->l[k] = s->l[k + BR_N] = (float)l;
    s->r[k] = s->r[k + BR_N] = (float)r;
    s->at = k = k + 1u == BR_N ? 0u : k + 1u;
    if (s->step == 49u) {                          /* the round's end: a whole frame further, this one passed over */
        s->step = 0;
        bt_rate_step(s);
        return 0;
    }
    pl = s->l + k, pr = s->r + k;
#define BR_T(t) yl += c[t] * pl[t], yr += c[t] * pr[t]
    yl = c[0] * pl[0], yr = c[0] * pr[0];
    BR_T(1), BR_T(2), BR_T(3), BR_T(4), BR_T(5), BR_T(6), BR_T(7), BR_T(8), BR_T(9), BR_T(10), BR_T(11);
#undef BR_T
    out[0] = br_16(yl);
    out[1] = br_16(yr);
    if (++s->part == 51u) {
        s->part = 0;
        if (++s->step < 49u)
            bt_rate_step(s);
    } else if (!(s->part & 3u))
        for (uint32_t t = 0; t < BR_N; t++)
            s->c[t] += s->d[t];
    return 1;
}
