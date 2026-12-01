// sora_net_magbody_core.h (s311 magbody): netmagbody, the pure part (host test runtime/test/maglife_test.c).
// Why: with netmagbrk 1 a friend's Magnesis-held breakable (Obj_BreakBoxIron) is WARPED to his place every frame (no_warp:
// Actor::setMtx, vtable slot 85, its body's queued transform, NO velocity). To Havok a body that teleports does not move: our
// Link standing on it is not carried (he falls through it when it moves) and a warp that lands it inside our Link is resolved by
// depenetration, which pushed him under the ground (lab fix311lab round 2, the user by hand in room A, pc log: walk-off at y
// 171.378 / 170.870 under a 171.829 floor, then floor ray NO HIT, swim latch, stuck 0.6 m under). netmagbody drives it instead
// through its body every frame: objs_body_to (0x70012d4e18, BotW's keyframed-motion setter, VERIFIED s292 coopfix: the velocity
// that takes the body to the matrix in one step, v = gap / (dt x timescale)), as our non-breakable path (the metal rock) and
// PR #294 (byluki, MIT: sb/s289/pr294/ONLINE.md "Magnesis": "its rigid body gets the velocities that take it to his matrix in a
// step (0x70012d4e18 ...): it moves there with its physics, pushes what it meets"; and "Moved every 3 frames, the client's crate
// overshot and broke": so EVERY frame, never skipped while it follows) do. A moving body is a moving platform for the character
// controller (GUESS: BotW's ride path) and pushes our Link sideways instead of resolving an overlap.
// Only while netmaglife guards that crate (its life NML_BIG): a 10 t body with velocity gets contact impulses over its break
// threshold (s300: broke at 2.4 m a frame). Not guarded (netmaglife 0, its write refused, the table full) = the warp, as before.
// The speed cap: objs_body_to's speed is the gap over ONE physics step, whatever made the gap (a stall of ours, records of his
// lost or bunched); a gap over the jump (netmagbodycm, default NMG_JUMP_CM_DEF) is ONE warp instead (the old path) and the next
// frame drives from there. Why 1 m: his records come at 20 Hz (NO_SAMPLE_MS), so 1 m a frame = 20 m/s of his carry, faster than
// a Magnesis swing should be (GUESS: not measured), while the lab's bad frames were 2.5-2.9 m (fix311lab: "his biggest step
// 2.54 m", "ours moved at most 2.848 m in a frame": records refused as a jump in his stream, pc at ~30 fps). At 1 m and a 1/30 s
// physics step (GUESS) the crate's speed for that one step is <= 30 m/s.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define NMG_JUMP_CM_DEF 100   // netmagbodycm default (cm): a gap over this in one frame = one warp
#define NMG_JUMP_CM_MIN 10
#define NMG_JUMP_CM_MAX 1000

enum { NMG_WARP = 0, NMG_BODY = 1, NMG_JUMP = 2 };
// one frame of a friend's Magnesis-held breakable we follow (netmagbrk 1): key = netmagbody, guarded = netmaglife guards this
// actor now, gap = metres from our copy to his place (NaN = ours unreadable). -> NMG_WARP (the old path: today's warp), NMG_BODY
// (objs_body_to to his place, every frame, also when already there: it hangs where he holds it), NMG_JUMP (one warp: too far)
static inline int nmg_pick(bool key, bool guarded, float gap, float jump_m) {
    if (!key || !guarded) return NMG_WARP;
    if (!(gap <= jump_m)) return NMG_JUMP;  // (NaN = not known: no velocity from it)
    return NMG_BODY;
}
// netmagbodycm -> metres (clamped)
static inline float nmg_jump_m(int cm) {
    if (cm < NMG_JUMP_CM_MIN) cm = NMG_JUMP_CM_MIN;
    if (cm > NMG_JUMP_CM_MAX) cm = NMG_JUMP_CM_MAX;
    return (float)cm * 0.01f;
}
static inline int nmg_clamp_cm(int cm) { return cm < NMG_JUMP_CM_MIN ? NMG_JUMP_CM_MIN : cm > NMG_JUMP_CM_MAX ? NMG_JUMP_CM_MAX : cm; }
// magslamguard holds it near our Link (no_sg_frame): the warp path leaves it where it is (as before); the body path drives it
// to the held place (sg_m) through its body, as the non-breakable path's guard does (else it would drop: no velocity set)
static inline bool nmg_guard_drive(int mode) { return mode != NMG_WARP; }
// the follow's once-per-mode log line: bit per mode said (NMG_WARP 1, NMG_BODY 2; a jump says its own) -> true = say it now
static inline bool nmg_say(uint8_t *said, int mode) {
    uint8_t b = mode == NMG_BODY ? 2 : mode == NMG_WARP ? 1 : 0;
    if (!b || (*said & b)) return false;
    *said |= b;
    return true;
}
// the rx path's first line of a friend's breakable (sora_net_objs.h no_rx: was "ours stays, put there once his rests" also with
// netmagbrk 1, s311 fix311lab log-only bug)
static inline const char *nmg_rx_txt(bool put_kind, bool fragile, bool magbrk, bool magbody) {
    if (!put_kind) return fragile ? "a breakable, ours follows (netobjsbrkfol 1)" : "ours follows";
    if (!magbrk) return "a breakable: ours stays, put there once his rests";
    return magbody ? "a breakable: while he holds it with Magnesis ours goes to his place every frame through its body (netmagbody, "
                     "with netmaglife's guard; else warped, netmagbrk), put there once his rests"
                   : "a breakable: while he holds it with Magnesis ours is warped to his place every frame (netmagbrk), put there once his rests";
}
