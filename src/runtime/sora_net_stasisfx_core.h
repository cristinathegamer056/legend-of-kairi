// sora_net_stasisfx_core.h (s311 stasisfx): the pure parts of "see a friend's Stasis": BotW's own Stasis look on our copy of
// the object a friend stopped (his NET_RUNES NRF_STOP): the stopped look, the chains as it starts, the countdown blinks and the
// end burst. No game, no clock, no socket inside (times come in as ms): host-tested by runtime/test/stasisfx_test.c. The glue:
// sora_net_stasisfx.h. User (s311): "the same way the magnesis visual effect shows, can we have the stasis visual effect show too".
//
// BotW 1.9.0 (Ghidra headless on main190_flat.bin, runtime = Ghidra - 0x100000000), VERIFIED static (sb/s311/stasisfx/gh/out):
//   start (the Stasis rune, 0x7100b3e100..0x7100b3e15c): 0x710124ca00(x0 *(0x7101e43940), x1 the actor's model (+0x4e0), w2 0,
//         s0 *(0x71016a1250) = 0.01): every model unit's uk_special_effect_A = fmod(s0, T), negated when w2 & 1; then +0x710 |= 8.
//   the chains (0x71011f58ac(x0 sub, x1 {inst, id} out, x2 a record), called by 0x7101526374 with sub = *(*0x7101e3f2b0 + 0xa0)
//         while *0x7101e3f2b0 + 0xb0 != 0): ELink emit "BitaLocked_Start" on the record's actor (+0xb8), else on sub+0x38; placed at
//         the record's matrix (+0x00, Matrix34f) scaled by the actor model's largest box extent; xlink property 4 = record +0x54 (0).
//   the countdown (0x7100b3cb60, the rune's per-frame): rem = frames left; below 264 a blink starts each time rem crosses a multiple
//         of the step (24 from 144 on, 12 from 48 on, else 6) and ends half a step later; blink on = message 0x300000a, off = 0x300000b
//         to the stopped actor, whose handler (0x7101523d58) does 0x710124ca00(.., w2 0 / 1, s0 max(0.01, its damage manager's
//         getStasisBlowPowerRatio)) + 0x710124cb38(.., 0 / 1) (the deferred material's const_color2 alpha 0.25 / 0.05).
//   the duration (0x7100b3e054..0x7100b3e0fc): tag StopTimerShort (0x710120c740) -> Player param +0x1b0, StopTimerMiddle
//         (0x710120c720) -> +0x190, else +0x170 = StopTimerShortTime 60 / MiddleTime 150 / LongTime 300 frames
//         (Player_Link.bgparamlist of our romfs; the +0x170/190/1b0 -> Long/Middle/Short order = the param file's order, GUESS).
//   the end (0x7100b3de80..): 0x710124ca00(.., s0 0) + clear +0x710 bit 8 (and 0x10); burst 0x71011f4bd0(x0 sub, x1 actor,
//         x2 Matrix34f*, s0 launch): s0 0 = ELink "BitaLocked_End" on the actor (else sub+0x38) placed + scaled as the chains;
//         s0 != 0 = "BitaLocked_End_FlyOut" (not used here: his launch is not sent, GUESS-free choice).
// Not done (the friend's data is not sent, NET_RUNES has no room): the hit arrow (BitaLocked_Vector, his StasisInfo +0x280),
// the blink strength from his hits, the "BitaLock_CountDown1" tick effect (its emit 0x7101395548 needs x8, SwArgs has none).
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define NSFX_FRAME_MS (1000.0f / 30.0f)  // GUESS: the rune's countdown counts 30 fps game frames
#define NSFX_LONG_F 300.0f    // StopTimerLongTime (frames; no tag / StopTimerLong)
#define NSFX_MIDDLE_F 150.0f  // StopTimerMiddleTime (tag StopTimerMiddle)
#define NSFX_SHORT_F 60.0f    // StopTimerShortTime (tag StopTimerShort)
#define NSFX_TICK_FROM 264.0f // the countdown blinks below this many frames left
#define NSFX_A_ON 0.01f       // *(0x71016a1250): uk_special_effect_A's value as Stasis starts / blinks (no hits known here)
#define NSFX_REC_LEN 0xd0     // the chains' record (0x710058194c fills 0xc8 bytes)
#define NSFX_REC_ACTOR 0xb8
#define NSFX_REC_PROP4 0x54

enum { NSFX_CLASS_LONG = 0, NSFX_CLASS_MIDDLE = 1, NSFX_CLASS_SHORT = 2 };
static inline float nsfx_class_frames(int cls) {
    return cls == NSFX_CLASS_SHORT ? NSFX_SHORT_F : cls == NSFX_CLASS_MIDDLE ? NSFX_MIDDLE_F : NSFX_LONG_F;
}
// frames left: total - elapsed (ms since we first heard his stop), not below 0
static inline float nsfx_rem(float total_f, uint64_t start_ms, uint64_t now_ms) {
    if (!start_ms || now_ms <= start_ms) return total_f;
    float r = total_f - (float)(now_ms - start_ms) / NSFX_FRAME_MS;
    return r > 0 ? r : 0;
}

// the countdown's step (frames between two blinks) and the blink-off margin (0x7100b3cb60: fVar12 / fVar11)
static inline void nsfx_steps(float rem, float *step, float *off) {
    float s_hi = rem >= 144.0f ? 12.0f : 6.0f, l_hi = rem >= 144.0f ? 24.0f : 12.0f;
    *step = rem >= 48.0f ? l_hi : 6.0f;
    *off = rem >= 48.0f ? s_hi : 3.0f;
}
// one countdown frame (prev -> rem frames left of total, *blink = a blink is on): 1 = a blink starts (0x300000a), 2 = it ends
// (0x300000b), 0 = nothing. rem <= 0, not below NSFX_TICK_FROM, or the first frame (prev = total: the game's +0x50 test): nothing
// (the end is the caller's). Same tests as the game's.
static inline int nsfx_tick(float total, float prev, float rem, bool *blink) {
    if (!(rem > 0) || !(rem < NSFX_TICK_FROM) || prev == rem || (int)prev == (int)total) return 0;
    float step, off;
    nsfx_steps(rem, &step, &off);
    if ((int)(prev / step) == (int)(rem / step)) {
        if (!*blink || off + step * (float)(int)(prev / step) <= rem) return 0;
        *blink = false;
        return 2;
    }
    if (*blink) return 0;
    *blink = true;
    return 1;
}

// the record 0x71011f58ac takes (as 0x710058194c + 0x7101526374 fill it for a Stasis'd actor): the actor's matrix at +0, the defaults,
// the actor at +0xb8. Its +0x54 (xlink property 4) stays 0 (the Stasis branch leaves 0x710058194c's 0).
static inline void nsfx_rec_fill(uint8_t rec[NSFX_REC_LEN], const float m12[12], uint64_t actor) {
    memset(rec, 0, NSFX_REC_LEN);
    memcpy(rec, m12, 48);
    const uint64_t d30 = 0x3f80000000000000ull, d40 = 0x3f8000003f800000ull;
    memcpy(rec + 0x30, &d30, 8), memcpy(rec + 0x38, &d30, 8), memcpy(rec + 0x40, &d40, 8);
    const uint32_t k2 = 2;
    memcpy(rec + 0xc0, &k2, 4), rec[0xc4] = 6;
    memcpy(rec + NSFX_REC_ACTOR, &actor, 8);
}

// the chains' translation in the effect (inst +0xc0 Matrix34f: +0xcc x, +0xdc y, +0xec z), as 0x71011f58ac writes it; the glue
// rewrites only these each frame (our copy may drift a little while netobjs holds it where his is)
#define NSFX_FX_MTX 0xc0
static inline uint32_t nsfx_fx_t_off(int axis) { return NSFX_FX_MTX + 12u + 16u * (uint32_t)axis; }
