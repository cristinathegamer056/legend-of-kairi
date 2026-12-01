// sora_net_magfx_core.h (s292 magfx): the pure parts of "see a friend's Magnesis": BotW's own Magnesis beam ("MagneConnect")
// from the friend's hand to the object he holds, and the Magnesis glow on our copy of that object. No game, no clock, no
// socket inside (times come in as ms): host-tested by runtime/test/magfx_test.c. The glue: sora_net_magfx.h.
//
// BotW 1.9.0 (Ghidra headless, main190_flat.bin; runtime = Ghidra - 0x100000000), VERIFIED static:
//   the Magnesis manager g = *(0x7101e15f18) (the same g no_our_mag reads); its beam handle {inst, id} at g+0x48 / +0x50.
//   0x7100d40b4c(g): if the handle is not live, ELink emit "MagneConnect" (0x7101100bd0, x8 = handle out) on the system actor
//                    *(*(*0x7101d66ab8) + 0x30) and keep it at g+0x48.
//   0x7100d40bb8(s0 len, x0 g, x1 Matrix34f*): a live handle: inst+0xc0 = the matrix, +0xb4..0xbc = 1 (scale), +0x180 |= 8,
//                    +0x110 = len, +0x10c = 1, +0x180 |= 0x400, *(inst+0x190)+0x18 = g+0x13c (the strain, 0..1).
//   0x7100d40c60(g): a live handle: 0x710056d010(&g+0x48) = kill.
//   The game's caller (0x71005e89cc, the AppearMagneForce action's callback on Item_Magnetglove) builds the matrix with
//   0x7101547100(out, dir, ref, pos): col 2 = dir (start -> target, unit), col 0 = |ref x dir|, col 1 = |dir x col0|,
//   col 3 = start; start = the glove actor's place + 0.5 x its up axis, ref = its z axis, len = |target - start|.
//   g+0x13c (0x7100d40b24 from 0x71005e761c) = max of 0..1 strains; one is (horizontal distance - 10 m) / 10 m, clamped.
//   The glow: 0x710152a08c(actor, bits) sets actor+0x710 |= bits (+0x518 |= 0x400000 when it changes), 0x710152a0b4 clears
//   them. The Magnesis part (0x7100b98ab8) sets bit 2 on a magnetic object while the rune aims; Stasis' code sets bit 8.
// The friend's hand and every number marked GUESS are ours.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define NMFX_STALE_MS 400     // his HELD records come every 50 ms (20 Hz) while he holds it: none for this long = he let go (GUESS)
#define NMFX_EMIT_RETRY_MS 500  // a failed emit is tried again this late at most
#define NMFX_FAR_M 120.0f     // a friend farther than this from our Link: no beam (GUESS; BotW's own range is 20 m from him)
#define NMFX_MIN_LEN 0.3f     // a beam shorter than this: none (degenerate)
#define NMFX_MAX_LEN 40.0f    // ... longer than this: none (BotW holds within MaxMagneForceRange 20 m; twice that = a stale place)
#define NMFX_HAND_UP 1.1f     // GUESS: the Slate in his hand, above his feet (m) when his wrist is not known ...
#define NMFX_HAND_FWD 0.35f   // ... and in front of him (m)
#define NMFX_WRIST_R 11       // NET_BONE_LINK index of Link's Wrist_R (bone 34): his Slate hand (GUESS: the right one)
#define NMFX_GLOW_MAG 2u      // actor+0x710 bit: the Magnesis highlight (VERIFIED static: the Magnesis part sets it)
#define NMFX_GLOW_STOP 8u     // actor+0x710 bit: the Stasis look (VERIFIED static: written by 0x7100b3e150's code; GUESS: Stasis)

// one friend's held object as heard (per peer slot)
typedef struct {
    uint32_t h;          // its HashId (0 = none)
    uint64_t actor, unit; uint32_t id;  // our copy of it
    uint64_t held_at;    // his last HELD record of it (ms), 0 = none
} NmfxHeld;

// a HELD record of his that netobjs took (we follow it): remembered. A record of another object = he holds that one now.
static inline void nmfx_heard_core(NmfxHeld *s, uint32_t h, uint64_t actor, uint64_t unit, uint32_t id, uint64_t now) {
    if (!h || !actor) return;
    s->h = h, s->actor = actor, s->unit = unit, s->id = id, s->held_at = now ? now : 1;
}
// he holds it now (a HELD record NMFX_STALE_MS ago at most)
static inline bool nmfx_holds(const NmfxHeld *s, uint64_t now) {
    return s->h && s->held_at && now >= s->held_at && now - s->held_at <= NMFX_STALE_MS;
}

static inline float nmfx_len3(const float v[3]) { return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
static inline bool nmfx_fin3(const float v[3]) { return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]); }

// his Slate hand in the world: his wrist (wrist_cm: model space of his SNAP, x left / y up / z forward, KH cm; NULL = not known)
// or NMFX_HAND_UP / NMFX_HAND_FWD before his feet. to_u = BotW units per KH cm (0.01 * g_k). net_from_local's frame.
static inline void nmfx_hand(const float feet[3], float yaw, const float *wrist_cm, float to_u, float out[3]) {
    float l[3];
    if (wrist_cm && nmfx_fin3(wrist_cm)) l[0] = wrist_cm[0] * to_u, l[1] = wrist_cm[1] * to_u, l[2] = wrist_cm[2] * to_u;
    else l[0] = 0, l[1] = NMFX_HAND_UP, l[2] = NMFX_HAND_FWD;
    float c = cosf(yaw), s = sinf(yaw);
    out[0] = feet[0] + l[0] * c + l[2] * s, out[1] = feet[1] + l[1], out[2] = feet[2] - l[0] * s + l[2] * c;
}

// BotW's beam matrix (0x7101547100's math, row-major 3x4 = sead::Matrix34f: m[r*4+c]) from `from` toward `to`, ref = his
// facing (any axis not along the beam; world up when it is). -> false = no beam (too short / long / not finite); *len = metres
static inline bool nmfx_beam_mtx(const float from[3], const float to[3], const float ref_in[3], float m[12], float *len) {
    if (!nmfx_fin3(from) || !nmfx_fin3(to)) return false;
    float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]}, n = nmfx_len3(d);
    if (!isfinite(n) || n < NMFX_MIN_LEN || n > NMFX_MAX_LEN) return false;
    d[0] /= n, d[1] /= n, d[2] /= n;
    float ref[3] = {ref_in ? ref_in[0] : 0, ref_in ? ref_in[1] : 1, ref_in ? ref_in[2] : 0};
    float x[3] = {d[1] * ref[2] - d[2] * ref[1], d[2] * ref[0] - d[0] * ref[2], d[0] * ref[1] - d[1] * ref[0]}, xl = nmfx_len3(x);
    if (!(xl > 1e-3f)) {  // (ref along the beam: world up instead, then world x)
        float up[3] = {0, 1, 0}, wx[3] = {1, 0, 0};
        const float *r2 = fabsf(d[1]) < 0.99f ? up : wx;
        x[0] = d[1] * r2[2] - d[2] * r2[1], x[1] = d[2] * r2[0] - d[0] * r2[2], x[2] = d[0] * r2[1] - d[1] * r2[0], xl = nmfx_len3(x);
        if (!(xl > 1e-3f)) return false;
    }
    x[0] /= -xl, x[1] /= -xl, x[2] /= -xl;  // (= ref x dir, as the game: d x ref computed above, negated)
    float y[3] = {d[1] * x[2] - d[2] * x[1], d[2] * x[0] - d[0] * x[2], d[0] * x[1] - d[1] * x[0]}, yl = nmfx_len3(y);
    if (!(yl > 1e-3f)) return false;
    y[0] /= yl, y[1] /= yl, y[2] /= yl;
    for (int r = 0; r < 3; r++) m[r * 4 + 0] = x[r], m[r * 4 + 1] = y[r], m[r * 4 + 2] = d[r], m[r * 4 + 3] = from[r];
    if (len) *len = n;
    return true;
}

// the beam's strain (g+0x13c): BotW's distance part, (horizontal distance him -> object - 10 m) / 10 m in 0..1 (VERIFIED static);
// its height / angle parts are not known here (GUESS: 0)
static inline float nmfx_strain(const float him[3], const float obj[3]) {
    float dx = obj[0] - him[0], dz = obj[2] - him[2], h = sqrtf(dx * dx + dz * dz);
    if (!isfinite(h) || h <= 10.0f) return 0;
    float s = (h - 10.0f) / 10.0f;
    return s > 1 ? 1 : s;
}

// the fake manager the three game functions take: {+0x48 inst, +0x50 id, +0x13c strain}, then (place) the matrix at +0x140
#define NMFX_MGR_LEN 0x140
#define NMFX_SCRATCH (NMFX_MGR_LEN + 48)
static inline void nmfx_mgr_fill(uint8_t buf[NMFX_SCRATCH], uint64_t inst, uint32_t id, float strain, const float *m12) {
    memset(buf, 0, NMFX_SCRATCH);
    memcpy(buf + 0x48, &inst, 8), memcpy(buf + 0x50, &id, 4), memcpy(buf + 0x13c, &strain, 4);
    if (m12) memcpy(buf + NMFX_MGR_LEN, m12, 48);
}
