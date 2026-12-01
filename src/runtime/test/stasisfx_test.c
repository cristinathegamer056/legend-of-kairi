// host test for runtime/sora_net_stasisfx_core.h (s311 stasisfx): a friend's Stasis look here: the countdown blinks against the
// game's own loop (0x7100b3cb60 as decompiled, written out again below), the clock, the duration classes and the chains' record.
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/stasisfx_test.c -o build_h/stasisfx_test.exe
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sora_net_stasisfx_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

// the game's countdown frame (0x7100b3cb60, the branch with rem = fVar13, prev = fVar10, blink = +0x41): 1 = message 0x300000a,
// 2 = 0x300000b, 0 = none. (The game also skips the first frame: +0x50 = (int)start; the glue starts with prev = total = the same.)
static int game_tick(float prev, float rem, bool *blink, int start_int) {
    if (rem <= 0.0f) return 0;
    if (!(rem < 264.0f) || (int)prev == start_int) return 0;
    float f14 = 6.0f, f11, f12;
    if (144.0f <= rem) f14 = 12.0f;
    f11 = 12.0f;
    if (144.0f <= rem) f11 = 24.0f;
    f12 = 6.0f;
    if (48.0f <= rem) f12 = f11;
    f11 = 3.0f;
    if (48.0f <= rem) f11 = f14;
    if ((int)(prev / f12) == (int)(rem / f12)) {
        if (!*blink || f11 + f12 * (float)(int)(prev / f12) + 0.0f <= rem) return 0;
        *blink = false;
        return 2;
    }
    if (*blink) return 0;
    *blink = true;
    return 1;
}

static void countdown_tests(void) {
    const float totals[3] = {NSFX_LONG_F, NSFX_MIDDLE_F, NSFX_SHORT_F};
    for (int t = 0; t < 3; t++) {
        float total = totals[t], prev_g = total, prev_o = total;
        bool bg = false, bo = false;
        int ons = 0, offs = 0, same = 1;
        for (int f = 1; f <= (int)total + 2; f++) {
            float rem = total - (float)f;
            if (rem < 0) rem = 0;
            int eg = game_tick(prev_g, rem, &bg, (int)total), eo = nsfx_tick(total, prev_o, rem, &bo);
            same &= eg == eo && bg == bo;
            ons += eo == 1, offs += eo == 2;
            prev_g = rem, prev_o = rem;
        }
        CHECK(same);
        CHECK(ons > 0 && (ons == offs || ons == offs + 1));
        if (t == 0) printf("  long countdown: %d blinks (%d off)\n", ons, offs);
    }
    // the Long countdown: steps of 24 from 264 on, 12 from 144, 6 from 48: count them
    {
        float prev = NSFX_LONG_F;
        bool b = false;
        int ons = 0;
        for (int f = 1; f <= 300; f++) {
            float rem = NSFX_LONG_F - (float)f;
            ons += nsfx_tick(NSFX_LONG_F, prev, rem, &b) == 1;
            prev = rem;
        }
        CHECK(ons == 21);  // (= the game loop above, frame by frame: 10 s of Stasis, 21 blinks)
    }
    // a blink ends half a step after it starts (24 -> 12 frames on)
    {
        bool b = false;
        CHECK(nsfx_tick(300, 241, 239, &b) == 1 && b);
        CHECK(nsfx_tick(300, 239, 230, &b) == 0 && b);
        CHECK(nsfx_tick(300, 230, 227, &b) == 2 && !b);
        CHECK(nsfx_tick(300, 227, 226, &b) == 0);
    }
    // nothing at 264 or above, at 0, or when nothing moved
    {
        bool b = false;
        CHECK(nsfx_tick(300, 300, 270, &b) == 0 && !b);
        CHECK(nsfx_tick(300, 10, 0, &b) == 0);
        CHECK(nsfx_tick(300, 100, 100, &b) == 0);
    }
    // ms clock: big frame gaps still give one event per call (a blink start, then its end)
    {
        float prev = NSFX_LONG_F;
        bool b = false;
        int ev[8] = {0}, n = 0;
        for (uint64_t ms = 1000; ms <= 1000 + 10000 && n < 8; ms += 500) {
            float rem = nsfx_rem(NSFX_LONG_F, 1000, ms);
            int e = nsfx_tick(NSFX_LONG_F, prev, rem, &b);
            if (e) ev[n++] = e;
            prev = rem;
        }
        CHECK(n >= 2 && ev[0] == 1 && ev[1] == 2);
    }
}

static void clock_tests(void) {
    CHECK(nsfx_rem(300, 0, 5000) == 300);       // (not started: all of it)
    CHECK(nsfx_rem(300, 1000, 1000) == 300);
    CHECK(fabsf(nsfx_rem(300, 1000, 2000) - 270.0f) < 0.01f);  // 1 s = 30 frames
    CHECK(nsfx_rem(300, 1000, 1000 + 20000) == 0);
    CHECK(nsfx_class_frames(NSFX_CLASS_LONG) == 300 && nsfx_class_frames(NSFX_CLASS_MIDDLE) == 150 && nsfx_class_frames(NSFX_CLASS_SHORT) == 60);
    CHECK(nsfx_class_frames(7) == 300);  // (anything else = no tag = long)
}

static void rec_tests(void) {
    uint8_t rec[NSFX_REC_LEN];
    float m[12] = {1, 0, 0, 10, 0, 1, 0, 20, 0, 0, 1, 30};
    nsfx_rec_fill(rec, m, 0x7012345678ull);
    float x, y, z, p4;
    memcpy(&x, rec + 0xc, 4), memcpy(&y, rec + 0x1c, 4), memcpy(&z, rec + 0x2c, 4), memcpy(&p4, rec + NSFX_REC_PROP4, 4);
    CHECK(x == 10 && y == 20 && z == 30);  // (0x71011f58ac reads the place at +0xc / +0x1c / +0x2c)
    CHECK(p4 == 0);                        // (xlink property 4 = 0, as the Stasis branch)
    uint64_t a;
    memcpy(&a, rec + NSFX_REC_ACTOR, 8);
    CHECK(a == 0x7012345678ull);
    uint32_t k2;
    memcpy(&k2, rec + 0xc0, 4);
    CHECK(k2 == 2 && rec[0xc4] == 6);      // (0x710058194c's defaults)
    float d[4];
    memcpy(d, rec + 0x30, 16);
    CHECK(d[0] == 0 && d[1] == 1 && d[2] == 0 && d[3] == 1);
    CHECK(NSFX_REC_ACTOR + 8 <= NSFX_REC_LEN);
    CHECK(nsfx_fx_t_off(0) == 0xcc && nsfx_fx_t_off(1) == 0xdc && nsfx_fx_t_off(2) == 0xec);  // (the chains' place, as the game writes)
}

int main(void) {
    countdown_tests();
    clock_tests();
    rec_tests();
    printf("stasisfx_test: %d/%d passed\n", runs - fails, runs);
    return fails ? 1 : 0;
}
