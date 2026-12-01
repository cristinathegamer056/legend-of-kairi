// sora_labhorse_core.h (s291 labhorse): the pure parts of the LAB-ONLY `labhorse` live line (sora_labhorse.h): the line's
// parse, which actor names it takes, the spot at Link's side, the nearest horse, a request's wait. No game, no clock inside
// (times come in as ms): host-tested by runtime/test/labhorse_test.c.
// Why: nethorse's lab tests F2-F7 (sb/s289/objs/LAB_STEPS.md "F") need our Link on a horse; neither lab save owns one (s290 /
// s291 LAB_RESULTS: the Outskirt Stable stall horses are fenced Animal_Horse_A decor, wild ones need a sneak + mount by hand).
#pragma once
#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sora_net_objs_core.h"  // (nh_horse: the names nethorse sends as "the horse our Link rides")

#define LH_NAME_MAX 40           // a horse actor's name (the longest, GameRomHorseBone_AllDay, is 23)
#define LH_DEFAULT "GameRomHorse01"  // romfs bgparamlist: Nature 0, ASVariation Slow, HorseUnit CalmDownNum 10 (the lowest)
#define LH_NEAR_M 150.0f         // `labhorse near`: how far a loaded horse may be (default)
#define LH_NEAR_MAX 2000.0f
#define LH_SIDE_M 1.6f           // the spot: this far to the side of Link (+X of his yaw; which side that is = GUESS) ...
#define LH_FWD_M 0.4f            // ... this far ahead ...
#define LH_UP_M 0.3f             // ... and this high (it drops onto the ground: GUESS, no ground probe)
#define LH_SLOW_MS 15000         // a request still loading after this: said once
#define LH_FRAME_MS 3000         // a command that never met a game-thread frame in this long: refused

typedef enum { LH_NONE, LH_SPAWN, LH_HERE, LH_NEAR, LH_OFF, LH_STAM, LH_DIAG, LH_RIDE, LH_BAD } LhCmd;
static const char *const LH_CMD_TXT[] = {"none", "spawn", "here", "near", "off", "stam", "diag", "ride", "bad"};

// a horse nethorse counts (nh_horse: GameRomHorse* without Saddle / Reins, GameROMMotorcycle), plain letters only
static inline bool lh_name_ok(const char *n) {
    if (!n || !n[0] || strlen(n) >= LH_NAME_MAX) return false;
    for (const char *c = n; *c; c++)
        if (!isalnum((unsigned char)*c) && *c != '_') return false;
    return nh_horse(n);
}

// "labhorse ..." -> the command (LH_NONE = not this line). name gets the actor (LH_SPAWN), arg the number (LH_NEAR metres,
// LH_STAM 0 / 1). Unknown words / bad names / bad numbers = LH_BAD (said in the log, nothing done).
static inline LhCmd lh_parse(const char *ln, char name[LH_NAME_MAX], float *arg) {
    name[0] = 0, *arg = 0;
    if (!ln || strncmp(ln, "labhorse", 8) || (ln[8] && ln[8] != ' ')) return LH_NONE;
    const char *p = ln + 8;
    while (*p == ' ') p++;
    char w[64] = "", x[64] = "", extra[8] = "";
    int n = sscanf(p, "%63s %63s %7s", w, x, extra);
    if (n <= 0) return snprintf(name, LH_NAME_MAX, "%s", LH_DEFAULT), LH_SPAWN;
    if (n == 3) return LH_BAD;
    char *end = NULL;
    if (!strcmp(w, "here")) return n == 1 ? LH_HERE : LH_BAD;
    if (!strcmp(w, "off")) return n == 1 ? LH_OFF : LH_BAD;
    if (!strcmp(w, "diag")) return n == 1 ? LH_DIAG : LH_BAD;
    if (!strcmp(w, "ride")) return n == 1 ? LH_RIDE : LH_BAD;  // (s309 mount)
    if (!strcmp(w, "near")) {
        if (n == 1) return *arg = LH_NEAR_M, LH_NEAR;
        float m = strtof(x, &end);
        if (end == x || *end || !(m > 0) || m > LH_NEAR_MAX) return LH_BAD;
        return *arg = m, LH_NEAR;
    }
    if (!strcmp(w, "stam")) {
        if (n != 2 || (strcmp(x, "0") && strcmp(x, "1"))) return LH_BAD;
        return *arg = (float)(x[0] - '0'), LH_STAM;
    }
    if (n != 1 || !lh_name_ok(w)) return LH_BAD;
    return snprintf(name, LH_NAME_MAX, "%s", w), LH_SPAWN;
}

// the spot at Link's side from his 3x4 matrix (row-major, translation in m[3] m[7] m[11], as no_mtx reads +0x398): upright,
// facing his yaw (his forward = the matrix's 3rd column, flattened), LH_SIDE_M along the yaw's +X, LH_FWD_M ahead, LH_UP_M up
static inline void lh_side_mtx(const float lm[12], float out[12]) {
    float fx = lm[2], fz = lm[10], l = sqrtf(fx * fx + fz * fz);
    if (!(l > 1e-3f) || !isfinite(l)) fx = 0, fz = 1, l = 1;
    fx /= l, fz /= l;
    // columns: c0 = (fz, 0, -fx) (his yaw's +X), c1 = up, c2 = (fx, 0, fz) (his forward): a proper rotation (det 1)
    out[0] = fz, out[1] = 0, out[2] = fx;
    out[4] = 0, out[5] = 1, out[6] = 0;
    out[8] = -fx, out[9] = 0, out[10] = fz;
    out[3] = lm[3] + fz * LH_SIDE_M + fx * LH_FWD_M;
    out[7] = lm[7] + LH_UP_M;
    out[11] = lm[11] - fx * LH_SIDE_M + fz * LH_FWD_M;
}

// the nearest of n horses (pos, names; skip[i] = not this one: Link himself, being deleted, ...) within maxd of me. -1 = none
static inline int lh_nearest(const float me[3], const float (*pos)[3], const char *const *names, const bool *skip, int n, float maxd,
                             float *dist) {
    int bi = -1;
    float bd = maxd;
    for (int i = 0; i < n; i++) {
        if ((skip && skip[i]) || !names[i] || !nh_horse(names[i])) continue;
        float dx = pos[i][0] - me[0], dy = pos[i][1] - me[1], dz = pos[i][2] - me[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (isfinite(d) && d < bd) bd = d, bi = i;
    }
    if (dist) *dist = bi >= 0 ? bd : 0;
    return bi;
}

// a request's wait: the unit's state (-1 none yet, 2 ready, 3 / 5 failed: the PR's / loot's reading, VERIFIED in game for loot
// items s289-s290) and how long it has waited
typedef enum { LHW_WAIT, LHW_TAKE, LHW_FAILED, LHW_SLOW } LhWait;
static inline LhWait lh_wait(int unit_state, uint64_t waited_ms, bool said_slow) {
    if (unit_state == 2) return LHW_TAKE;
    if (unit_state == 3 || unit_state == 5) return LHW_FAILED;
    return waited_ms >= LH_SLOW_MS && !said_slow ? LHW_SLOW : LHW_WAIT;
}

// ---- (s309 mount) `labhorse ride`: the scripted mount, LAB-ONLY. Why: s309 R4's `input 0:X:12` did not mount on either copy
// (pc: the X became the no-wall pick-up try, but no ride; copy2: the X became a "Duel" ask toward pc 5.9 m away, so no horse
// was within duelhorse's 5 m by then = the made wild horse had walked off). The same X DID mount in s291d / s291e / s292a /
// s292h (all: the X's pick-up try = BotW's A with Link's pad open). So `ride` does that same A without the pad's X: each try
// puts the horse at Link's side again (it wanders), waits for it to land, opens Link's pad (the pick-up try's window: Sora's
// drive off) and holds BotW's A; up to LH_RIDE_TRIES tries until the riding bit shows. Steps are counted in presented frames.
#define LH_RIDE_TRIES 4          // tries before it gives up
#define LH_RIDE_SETTLE 20        // presents from a put to the A (the warped horse lands; GUESS: s291e m2/m3 pressed ~40 after a `here`)
#define LH_RIDE_A_AT 2           // A starts this many presents after the pad opens (BotW first sees a frame without A = a fresh press)
#define LH_RIDE_A_LEN 10         // presents of A (the s291-s292 mounts: X held 12 = about 10 presents of A with the pad open)
#define LH_RIDE_WATCH 60         // presents from the pad's opening for the riding bit, else the next try (the pick-up window is 30)
#define LH_RIDE_IDLE_MAX 300     // presents to wait for Sora standing idle on the ground before a try (else: refused)
#define LH_RIDE_MAX 1200         // presents for the whole ride command (20 s at 60), whatever happens
#define LH_RIDE_REPUT_M 2.5f     // a later try puts the horse again only when it is farther than this (the first try always does)

typedef enum { LR_OFF, LR_START, LR_SETTLE, LR_WATCH } LrPhase;
typedef enum { LRA_NONE, LRA_PUT, LRA_OPEN, LRA_RODE, LRA_NO_HORSE, LRA_NOT_IDLE, LRA_GAVE_UP } LrAct;
typedef struct {
    LrPhase ph;
    int tries;
    uint64_t t, begin;            // (presents: this phase's start, the command's start)
    uint64_t a_from, a_until;     // BotW's A is held in [a_from, a_until) (presents; 0 0 = none)
} LhRide;

static inline void lh_ride_begin(LhRide *r, uint64_t present) {
    memset(r, 0, sizeof *r);
    r->ph = LR_START, r->t = r->begin = present;
}
static inline void lh_ride_stop(LhRide *r) { r->ph = LR_OFF, r->a_from = r->a_until = 0; }
// one world frame. riding = Link's riding bit; idle = Sora stands idle on the ground, no climb / pick-up window open, not paused;
// horse_d = our horse's distance from Link (< 0 = no horse). -> what the glue does now (LRA_OPEN: open the pad, A per lh_ride_a)
static inline LrAct lh_ride_step(LhRide *r, uint64_t present, bool riding, bool idle, float horse_d) {
    if (r->ph == LR_OFF) return LRA_NONE;
    if (riding) return lh_ride_stop(r), LRA_RODE;
    if (!(horse_d >= 0)) return lh_ride_stop(r), LRA_NO_HORSE;
    if (present - r->begin >= LH_RIDE_MAX) return lh_ride_stop(r), LRA_GAVE_UP;
    switch (r->ph) {
    case LR_START:
        if (!idle) {
            if (present - r->t >= LH_RIDE_IDLE_MAX) return lh_ride_stop(r), LRA_NOT_IDLE;
            return LRA_NONE;
        }
        r->ph = LR_SETTLE, r->t = present;
        return r->tries == 0 || horse_d > LH_RIDE_REPUT_M ? LRA_PUT : LRA_NONE;
    case LR_SETTLE:
        if (present - r->t < LH_RIDE_SETTLE) return LRA_NONE;
        if (!idle) { r->ph = LR_START, r->t = present; return LRA_NONE; }  // (busy again: wait for idle, then put again if it walked)
        r->ph = LR_WATCH, r->t = present, r->tries++;
        r->a_from = present + LH_RIDE_A_AT, r->a_until = r->a_from + LH_RIDE_A_LEN;
        return LRA_OPEN;
    case LR_WATCH:
        if (present - r->t < LH_RIDE_WATCH) return LRA_NONE;
        r->a_from = r->a_until = 0;
        if (r->tries >= LH_RIDE_TRIES) return lh_ride_stop(r), LRA_GAVE_UP;
        r->ph = LR_START, r->t = present;
        return LRA_NONE;
    default: return LRA_NONE;
    }
}
// BotW's A this present? (any thread: the pad tap reads it)
static inline bool lh_ride_a(const LhRide *r, uint64_t present) { return r->ph == LR_WATCH && present >= r->a_from && present < r->a_until; }
// (s310 nits 4, review310 NIT 4) an unfocused copy: BotW's A by the exe's injection (input_inject_buttons: a new call replaces the
// old, counted from the next poll), a short slice per world frame instead of the whole LH_RIDE_A_LEN at once. lh_ride_tick runs on
// a world frame only (never paused), so a menu that opens stops the A within LH_INJ_SLICE presents (was up to LH_RIDE_A_LEN).
// GUESS: a world frame at least every LH_INJ_SLICE presents (else the A has a gap = a second press; the focused pad tap has none).
// -> presents of A to inject this world frame (0 = none): the window's rest, at most LH_INJ_SLICE
#define LH_INJ_SLICE 3
static inline int lh_inj_slice(const LhRide *r, uint64_t present) {
    if (!lh_ride_a(r, present)) return 0;
    uint64_t left = r->a_until - present;
    return left < LH_INJ_SLICE ? (int)left : LH_INJ_SLICE;
}
