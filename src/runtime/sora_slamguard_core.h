// sora_slamguard_core.h (s293 slamfix): the pure parts of live "set magslamguard 0|1" (default 0). No game, no clock, no socket
// inside (times come in as ms): host-tested by runtime/test/slamguard_test.c. The glue: sora_net_objs.h no_moves_follow (the
// follow of a friend's object) + no_sg_hit (a slam hit on us: sora_duel.h du_take_hit, sora_magslam.h ms_free_take).
//
// Why (lab s292g take 1, pc_s292g.log 9071-9179, copy2_s292g.log 10490-10581): copy2 dropped FldObj_PushRockIron_A_M_01 0x73d193e2
// onto pc's drawn Sora (a duel slam, 11.3 m/s, +2.15 m over his feet). copy2 has no body for pc's Sora, so its rock came to rest
// at -700.9 173.1 1548.8: where pc's Link stood in pc's world (-700.76 171.87 1549.57: 0.8 m flat, 1.2 m over his feet). pc
// follows that rock through its body (not a breakable): objs_body_to every frame = a keyframe velocity set, (his place - ours) /
// (dt x timescale) (VERIFIED s292 coopfix, Ghidra 0x71012d4e18). A place inside our Link can never be reached, so the heavy rock
// got gap / dt every frame (that follow: ours moved up to 0.794 m in one frame, about 45 m/s) into pc's ragdoll: life 16 -> 14
// (the slam), then pc flew 59.5 m (out of the 20 m ring: forfeit) and took 3 x 1 HP more while he slid (37-57 m from the rock,
// GUESS: BotW's own ragdoll impact damage at that speed). The same knock-down from the breakable crate (pc never drives it
// through its body) ragdolled 115 and 4 frames, no launch, no extra damage (pc_s292g.log 5056-5096, 6200-6216).
//
// The guard: while it is on (a slam hit on us within SG_WIN_MS, or our Link ragdolled: linkpos_link_ragdoll 1 tumbling / 2 dead),
// a friend's object we follow through its body whose way this frame (our copy's place -> his place) comes within its reach +
// SG_MARGIN of our Link's chest is HELD: objs_body_to to the place it had when the hold began (a fixed place, as the follow holds
// his last place: no velocity into our ragdoll, VERIFIED stable in s292g: 188.04 vs 188.06 m; a netmagbrk warp is skipped), and
// the follow's last frame waits. Once our Link is clear of it (or the
// guard is over) it follows his place again, the same calls as always. One object is held at most SG_MAX_MS in one go (a Link
// lying dead there: followed again after that). Every number here is a GUESS unless marked.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define SG_WIN_MS 1000     // a slam hit on us: the guard runs this long after it (GUESS; s292g: the ragdoll began 2 frames after the hit,
                           // a knock-down without duelrag flies ~10 m/s for well under 1 s)
#define SG_CHEST_Y 0.9f    // m over our Link's feet: where the distance is measured from (the slam's own "at", sora_magslam.h)
#define SG_MARGIN 2.0f     // m past the object's reach (magslamr) (GUESS: a ragdoll's limbs reach ~1 m from its root, + a fast frame)
#define SG_MAX_MS 8000     // one object held at most this long in one go, then followed as before

// the guard is on now: the key, a slam hit on us at hit_at (ms, 0 = none) within SG_WIN_MS, or ragdoll > 0 (1 tumbling, 2 dead)
static inline bool sg_on(bool key, uint64_t hit_at, uint64_t now, int ragdoll) {
    if (!key) return false;
    if (ragdoll > 0) return true;
    return hit_at && now >= hit_at && now - hit_at < SG_WIN_MS;
}
// the object's way this frame, from c (our copy) to `to` (his place; NULL / not finite = c only), within reach + SG_MARGIN of
// our Link's chest (feet L + SG_CHEST_Y): the nearest point of the segment. Not finite L / c = false (nothing to judge)
static inline bool sg_near(const float L[3], const float c[3], const float *to, float reach) {
    for (int k = 0; k < 3; k++)
        if (!isfinite(L[k]) || !isfinite(c[k])) return false;
    float b[3] = {c[0], c[1], c[2]};
    if (to && isfinite(to[0]) && isfinite(to[1]) && isfinite(to[2])) b[0] = to[0], b[1] = to[1], b[2] = to[2];
    float p[3] = {L[0], L[1] + SG_CHEST_Y, L[2]}, d[3] = {b[0] - c[0], b[1] - c[1], b[2] - c[2]};
    float dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], t = 0;
    if (dd > 1e-12f) {
        t = ((p[0] - c[0]) * d[0] + (p[1] - c[1]) * d[1] + (p[2] - c[2]) * d[2]) / dd;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
    }
    float q[3] = {c[0] + t * d[0] - p[0], c[1] + t * d[1] - p[1], c[2] + t * d[2] - p[2]}, R = (reach > 0 ? reach : 0) + SG_MARGIN;
    return q[0] * q[0] + q[1] * q[1] + q[2] * q[2] < R * R;
}

// one followed object's guard state (per HashId, in its NoTrk)
typedef struct {
    uint64_t since;   // held since (0 = not held now)
    uint32_t frames;  // frames held in this go
    bool gave_up;     // held SG_MAX_MS: followed again until the guard / the nearness ends
} SgObj;
enum { SG_FOLLOW = 0, SG_START, SG_HOLD, SG_END, SG_GIVEUP };
// one frame: on = sg_on, close_by = sg_near (not `near`: a Windows macro). -> SG_START / SG_HOLD = hold it, SG_FOLLOW = as always,
// SG_END = as always, a hold just ended (g->frames = how long, for the glue's line; reset at the next call), SG_GIVEUP = as
// always, SG_MAX_MS ran out (one line)
static inline int sg_step(SgObj *g, bool on, bool close_by, uint64_t now) {
    if (!on || !close_by) {
        bool was = g->since && !g->gave_up;
        uint32_t fr = g->frames;
        memset(g, 0, sizeof *g);
        if (was) { g->frames = fr; return SG_END; }
        return SG_FOLLOW;
    }
    if (g->gave_up) return SG_FOLLOW;
    if (!g->since) { g->since = now ? now : 1, g->frames = 1; return SG_START; }
    if (now - g->since >= SG_MAX_MS) { g->gave_up = true; return SG_GIVEUP; }
    g->frames++;
    return SG_HOLD;
}
// held = SG_START / SG_HOLD (the glue's one test)
static inline bool sg_holds(int d) { return d == SG_START || d == SG_HOLD; }
