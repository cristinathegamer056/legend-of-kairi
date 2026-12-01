// sora_magslam_core.h (s292 magslam): the pure parts of the Magnesis slam + the Magnesis hold in co-op. No game, no clock,
// no socket inside (times come in as ms): host-tested by runtime/test/magslam_test.c. The glue: sora_net_objs.h (our held
// object, netmaghold, the push-out of our Link) and sora_magslam.h (the slammer's hit, in a duel only).
//   ms_*   the slammer's side: our Magnesis object (held now, or let go MS_AFTER_MS ago at most: a drop) moving fast through a
//          friend's drawn body = ONE hit per slam (then it must slow down / leave him for MS_REARM_MS) and at most one hit per
//          MS_COOL_MS whatever happens.
//   msp_*  the friend's side: our Link standing inside a friend's Magnesis object (followed here through its body) is pushed
//          out sideways, at most MS_PUSH_STEP a frame (netbump's step).
// Every number here is a GUESS (BotW has no Magnesis damage; KH2 has no Magnesis) unless marked.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MS_V_DEF 5          // m/s: faster than this = a slam (GUESS; the s292v lab's held block moved up to 13 m/s, 0.67 m a record)
#define MS_R_DEF 110        // cm: the object's reach from its matrix place (GUESS: FldObj_PushRockIron_A_M_01 is about 2 m across)
#define MS_WIN_MS 60        // the speed is the move over at least this long (frames come 16-33 ms apart)
#define MS_SPAN_MS 250      // ... and at most this long (older samples are not used)
#define MS_AFTER_MS 2000    // an object we let go of still slams this long (a drop: 9 m takes ~1.4 s to fall)
#define MS_COOL_MS 1500     // at most one hit this often (the rate limit)
#define MS_REARM_MS 400     // after a hit: calm (slow, or away from him) this long before the next slam can hit
#define MS_REARM_V 1.5f     // m/s: slower than this = calm
#define MS_NS 16            // samples kept
#define MS_PUSH_STEP 0.5f   // m a frame at most (netbump NB_STEP)
#define MS_PUSH_MARGIN 0.4f // m: our Link ends this far outside the object's reach (GUESS: half of netbump's 0.7 m capsule + a bit)
#define MS_PUSH_H 1.7f      // m: Link's height (netbump NB_H)

typedef struct { float p[3]; uint64_t t; } MsSamp;
typedef struct {
    uint32_t h;              // the object followed (its HashId; 0 = none)
    MsSamp s[MS_NS];
    int n, head;             // samples kept, the next slot
    bool armed;              // the next slam may hit
    uint64_t calm_since;     // calm since (after a hit), 0 = not calm
    uint64_t last_hit;       // the last hit (0 = none): the rate limit
    uint32_t hits, cooled, spent;  // (the lab's numbers)
} MsState;

// a new object (or none): its samples go, the slam is armed; the rate limit stays (it is ours, not the object's)
static inline void ms_reset(MsState *s, uint32_t h) {
    uint64_t last = s->last_hit;
    uint32_t hits = s->hits, cooled = s->cooled, spent = s->spent;
    memset(s, 0, sizeof *s);
    s->h = h, s->armed = true, s->last_hit = last, s->hits = hits, s->cooled = cooled, s->spent = spent;
}
static inline void ms_add(MsState *s, uint64_t now, const float p[3]) {
    if (!isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2])) return;
    if (s->n && s->s[(s->head + MS_NS - 1) % MS_NS].t >= now) {  // (two in one ms: the newer place wins)
        memcpy(s->s[(s->head + MS_NS - 1) % MS_NS].p, p, 12);
        return;
    }
    memcpy(s->s[s->head].p, p, 12), s->s[s->head].t = now;
    s->head = (s->head + 1) % MS_NS;
    if (s->n < MS_NS) s->n++;
}
// m/s from the newest sample to the newest one at least MS_WIN_MS older (and at most MS_SPAN_MS); -1 = not known yet.
// from (optional) = that older place (a hit's "from": where the object came from)
static inline float ms_speed(const MsState *s, float from[3]) {
    if (s->n < 2) return -1;
    const MsSamp *nw = &s->s[(s->head + MS_NS - 1) % MS_NS];
    for (int k = 2; k <= s->n; k++) {
        const MsSamp *o = &s->s[(s->head + MS_NS - k) % MS_NS];
        uint64_t dt = nw->t - o->t;
        if (dt > MS_SPAN_MS) return -1;
        if (dt < MS_WIN_MS) continue;
        float dx = nw->p[0] - o->p[0], dy = nw->p[1] - o->p[1], dz = nw->p[2] - o->p[2];
        if (from) memcpy(from, o->p, 12);
        return sqrtf(dx * dx + dy * dy + dz * dz) * 1000.0f / (float)dt;
    }
    return -1;
}
// the object (a ball of radius r around c) against a body: a cylinder of radius body_r, from feet y + y0 to feet y + y0 + h
static inline bool ms_touch(const float c[3], float r, const float feet[3], float body_r, float y0, float h) {
    if (!isfinite(c[0]) || !isfinite(c[1]) || !isfinite(c[2]) || !isfinite(feet[0]) || !isfinite(feet[1]) || !isfinite(feet[2])) return false;
    float dx = c[0] - feet[0], dz = c[2] - feet[2], R = r + body_r;
    if (dx * dx + dz * dz > R * R) return false;
    float lo = feet[1] + y0 - r, hi = feet[1] + y0 + h + r;
    return c[1] >= lo && c[1] <= hi;
}
// one frame of the slammer's side: speed (m/s, -1 not known), touch (ms_touch on the friend), v_min (m/s) -> MSD_*
enum { MSD_NONE = 0, MSD_HIT, MSD_COOL, MSD_SPENT };
static inline int ms_step(MsState *s, uint64_t now, float speed, bool touch, float v_min) {
    bool fast = speed >= v_min && speed >= 0;
    if (!s->armed) {
        bool calm = !touch || (speed >= 0 && speed < MS_REARM_V);
        if (!calm) s->calm_since = 0;
        else if (!s->calm_since) s->calm_since = now ? now : 1;
        if (calm && now - s->calm_since >= MS_REARM_MS) s->armed = true, s->calm_since = 0;
        if (!s->armed) {
            if (touch && fast) s->spent++;
            return touch && fast ? MSD_SPENT : MSD_NONE;
        }
    }
    if (!touch || !fast) return MSD_NONE;
    if (s->last_hit && now >= s->last_hit && now - s->last_hit < MS_COOL_MS) { s->cooled++; return MSD_COOL; }
    s->armed = false, s->calm_since = 0, s->last_hit = now ? now : 1, s->hits++;
    return MSD_HIT;
}
// the whole judgement of one frame: fight = a duel's FIGHT runs and the opponent's pose is known (touch is against him); outside
// a duel (fight false; touch = against any friend) nothing hits: MSD_NODUEL when it would have been a slam (the glue's line),
// the slam state untouched (the room's answer is "no PvP / friendly fire")
enum { MSD_NODUEL = 4 };
static inline int ms_judge(MsState *s, uint64_t now, float speed, bool fight, bool touch, float v_min) {
    if (!fight) return touch && speed >= 0 && speed >= v_min ? MSD_NODUEL : MSD_NONE;
    return ms_step(s, now, speed, touch, v_min);
}
// (magslamfree) outside a duel: the same slam rules (one hit per slam, the rate limit) against any friend
static inline int ms_judge_free(MsState *s, uint64_t now, float speed, bool touch, float v_min) { return ms_step(s, now, speed, touch, v_min); }

// ---- (magslamfree) the victim's side outside a duel: a knock-down + a little damage (the user, s292: "Knockdown + a little
// damage", like a falling rock, never a kill) ----
// damage = pct % of his max life (rounded, at least 1 when pct > 0; GUESS: 10 % = 2 of 16 at the lab's level, the same as the
// duel's slam there), never below 1 life left: -> the life after
static inline int ms_free_life(int life, int max, int pct) {
    if (life <= 1 || pct <= 0 || max <= 0) return life;
    int dmg = (max * pct + 50) / 100;
    if (dmg < 1) dmg = 1;
    int v = life - dmg;
    return v < 1 ? 1 : v;
}
// one slam = one hit even when a UDP room sends it more than once: the same (slot, hseq) within MS_SEEN_MS is a copy
#define MS_SEEN_MS 5000
#define MS_SEEN_SLOTS 8
typedef struct { uint16_t hseq[MS_SEEN_SLOTS]; uint64_t t[MS_SEEN_SLOTS]; } MsSeen;
static inline bool ms_seen_new(MsSeen *s, int slot, uint16_t hseq, uint64_t now) {
    if (slot < 0 || slot >= MS_SEEN_SLOTS) return false;
    if (s->t[slot] && s->hseq[slot] == hseq && now >= s->t[slot] && now - s->t[slot] < MS_SEEN_MS) return false;
    s->hseq[slot] = hseq, s->t[slot] = now ? now : 1;
    return true;
}
// (s300, review 3 S9) the victim's bounds before magslamfree goes on: a slam outside a duel is taken at most once per
// MS_FREE_GAP_MS per slot (his own side waits 1.5 s between hits; 1.4 s leaves room for a late packet: the S9 PoC's 24 HITs in
// one frame = 1 knock-down), and only while his believed Sora (sora_net_objs no_his_feet: S8 / L1's walkable track) stands
// within MS_FREE_NEAR_M of our Link (Magnesis reach about 20 m + the object + a margin: GUESS). -> 0 = take it, 1 = too soon,
// 2 = not near / his place or ours unknown. A refused one does not move the clock.
#define MS_FREE_GAP_MS 1400u
#define MS_FREE_NEAR_M 35.0f
typedef struct { uint64_t t[MS_SEEN_SLOTS]; } MsFreeRate;
static inline int ms_free_ok(MsFreeRate *r, int slot, uint64_t now, const float *his, const float *ours) {
    if (slot < 0 || slot >= MS_SEEN_SLOTS) return 2;
    if (r->t[slot] && now >= r->t[slot] && now - r->t[slot] < MS_FREE_GAP_MS) return 1;
    if (!his || !ours) return 2;
    float dx = his[0] - ours[0], dy = his[1] - ours[1], dz = his[2] - ours[2];
    if (!(dx * dx + dy * dy + dz * dz <= MS_FREE_NEAR_M * MS_FREE_NEAR_M)) return 2;  // (NaN = not near)
    r->t[slot] = now ? now : 1;
    return 0;
}

// an object let go of at `released` (ms; 0 = still held / never): -> it still counts now
static inline bool ms_after_ok(uint64_t released, uint64_t now) { return !released || (now >= released && now - released <= MS_AFTER_MS); }

// ---- the friend's side: our Link (feet L) inside a friend's object (centre c, reach r) -> out = this frame's push (x, z) ----
// Inside = L within r + MS_PUSH_MARGIN flat of c and Link's height band overlaps the object's (c y - r .. c y + r). The push goes
// straight away from c (a tie: +x), to r + MS_PUSH_MARGIN, at most MS_PUSH_STEP. -> false = not inside (no push)
static inline bool msp_push(const float L[3], const float c[3], float r, float out[2]) {
    out[0] = out[1] = 0;
    for (int k = 0; k < 3; k++)
        if (!isfinite(L[k]) || !isfinite(c[k])) return false;
    float want = r + MS_PUSH_MARGIN, dx = L[0] - c[0], dz = L[2] - c[2], d2 = dx * dx + dz * dz;
    if (d2 >= want * want) return false;
    if (L[1] + MS_PUSH_H < c[1] - r || L[1] > c[1] + r) return false;  // (under it / on top of it: not inside)
    float d = sqrtf(d2), go = want - d;
    if (go > MS_PUSH_STEP) go = MS_PUSH_STEP;
    if (d < 0.001f) { out[0] = go; return true; }
    out[0] = dx / d * go, out[1] = dz / d * go;
    return true;
}
