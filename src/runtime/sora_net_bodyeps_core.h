// sora_net_bodyeps_core.h (s293 elev): netbodyeps, the epsilon our objs_body_to calls pass. Pure (no game): host-tested by
// runtime/test/net_bodyeps_test.c. The glue: sora_net_objs.h no_body_to (netobjs) and sora_net_movers.h (netmovers).
//
// VERIFIED (1.9.0, Ghidra main190_flat.bin, s293 elev: sb/s293/elev/gh):
//   objs_body_to 0x71012d4e18 is (RigidBody*, const Matrix34f*, float eps): s0 is kept in s8 at 0x71012d4e34 and handed back as
//     s0 to BOTH velocity setters of the body's motion accessor (+0xb8): vt+0x50 at 0x71012d5100, vt+0x68 at 0x71012d5114.
//   The game's own caller passes FLT_EPSILON: 0x7101212658 `movi v0.2s, #0x34, lsl #24` (0x34000000 = 1.1920929e-7), then the
//     tail call to 0x71012d4e18.
//   The setters (the accessor vtable at 0x7101d39ad0: +0x50 = 0x71012e224c linear, +0x68 = 0x71012e241c angular; +0x58 =
//     0x71012e22f8 reads the linear one) compare the new velocity with the one the body has (+0xe0 / +0xf0 of its motion):
//     `fabd`, `fcmge eps >= |new - now|` per axis; EVERY axis within eps = NOT taken (returns 0, nothing written).
//   Ours (no_call, sw_api call with nv 0) never set s0: the exe loads only s0..s(nv-1) (linkpos_api_block.inc swa_invoke), so
//     the epsilon is whatever float the game left in v0 where our frame hook runs (GUESS: its size; it changes with the frame).
// What that does (the numbers: S293_HELPER_ELEV.md): a "stop" (objs_body_to to the place it is at = velocity 0) is not taken
//   while the velocity it has is within that epsilon in every axis, so a keyframed body (no gravity, no damping) keeps it for
//   good: s290 E3 our shrine elevator rose 0.40 - 0.46 m/s (9.4 -> 53.3 m in 98 s), s291a (d) it sank 0.33 - 0.38 m/s
//   (8.4 -> -15.4 m), a steady speed, past both ends, AS ConstantColor throughout (= s292 coopfix guess (a); not (b) gravity,
//   not (c) its own logic). s292b: 3 runs still (0.00 m/s): the leftover velocity there happened to be ~0 (GUESS).
// netbodyeps 0 (default): as before (s0 left as it is). 1: netmovers' calls pass the game's epsilon. 2: every objs_body_to
//   call of ours does (netmovers + netobjs' follow / holds).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define NBE_EPS_BITS 0x34000000u  // FLT_EPSILON (1.1920929e-7), what 1.9.0's own caller passes (0x7101212658)
#define NBE_EPS_F 1.1920929e-7f
enum { NBE_OFF = 0, NBE_MOVERS = 1, NBE_ALL = 2 };
#define NBE_SLOT_LINVEL_GET 11    // the motion accessor's vt+0x58 = 0x71012e22f8 (accessor, Vector3f *out): the linear velocity

static inline int nbe_key(int v) { return v < NBE_OFF ? NBE_OFF : v > NBE_ALL ? NBE_ALL : v; }
// does this objs_body_to call pass the game's epsilon? mover = a netmovers call (else netobjs')
static inline bool nbe_on(int key, bool mover) { return key >= NBE_ALL || (key == NBE_MOVERS && mover); }
// the setters' rule (0x71012e224c / 0x71012e241c): the new velocity is taken unless EVERY axis is within eps of the one it has
// (a NaN eps or a NaN difference: taken, as `fcmge` is false for NaN)
static inline bool nbe_taken(const float now[3], const float want[3], float eps) {
    for (int k = 0; k < 3; k++) {
        float d = want[k] - now[k];
        if (d < 0) d = -d;
        if (!(eps >= d)) return true;
    }
    return false;
}
