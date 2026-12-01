// sora_gotosafe_core.h (s307 gotosafe): the pure parts of the "safe goto" (sora_gotosafe.h, behind live "set gotosafe 1"):
// the ring of spots tested around a goto target, whether one spot is safe from its ray samples, the order the safe ones
// are tried in, and the stay check after the drop. No game, no clock, no rays inside (samples + times come in):
// host-tested by runtime/test/gotosafe_test.c.
// Why (user s307): "Both the soras keep ending up under the ground in water how can we do the teleporting better". The
// live goto put Sora on the first ground ray hit whatever its slope (camp E: normal y 0.78) and never looked again: both
// lab copies ended at the pond level (y ~171.1) with the swim latch on.
// Units: BotW u (= m). All numbers here are GUESSES (made live keys in sora_gotosafe.h) until a lab round says otherwise.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GSF_MAX_RINGS 8
#define GSF_MAX_DIRS 16
#define GSF_MAX_CANDS (1 + GSF_MAX_RINGS * GSF_MAX_DIRS)
#define GSF_MAX_FAILS 8
#define GSF_FP_N 4  // footprint rays per spot (+x, -x, +z, -z)
#define GSF_EXT0 5  // radii[GSF_EXT0..] = the drop-only rings (gotosafer6..8): at most 5 normal rings
#define GSF_PUT_UP 0.1f  // goto_tick puts him at the ray hit + this

typedef struct {
    float n_min;               // a spot's ground normal y must be >= this (0.90 = about 26 deg)
    float radii[GSF_MAX_RINGS];  // ring radii (m), nearest first: [0, nr) the normal rings, [GSF_EXT0, GSF_EXT0 + nr_ext) the
                               // extra rings searched only after a drop through the ground
    int nr, nr_ext, dirs;      // rings used, drop-only rings, directions per ring
    float fp_r, fp_step;       // footprint: rays this far around the spot (0 = off); each within fp_step of its height
    float max_dy;              // a ring spot's ground at most this far above / below the target's (m)
    uint32_t mat_mask;         // ray materials (low 6 bits of the raw value) that are never safe: bit m = material m
    float drift_h, drift_down; // stay check: moved more than this horizontally / dropped more than this = failed
    float wet_depth;           // stay check: Link's water depth above this = failed (the swim latch always fails)
    int stay_ms, tries;        // stay check length, retries after a failed stay
    int judge_ms;              // stay check: nothing is judged before this (ms after the drop; the water depth needs a moment)
    float sep, sep_drop;       // a retry skips spots this close (horizontally) to a spot that already failed (after a drop)
    float dry_up;              // a retry after a swim needs ground at least this far above the water surface met
    float drop_dy;             // a retry after a drop skips spots whose ground is within this of the ground he fell through
    int wet_frames;            // held-in-water: counted after this many frames over the held spot (or after a dry reading)
    float wet_below;           // held-in-water: not counted when the surface read is more than this below the body (stale)
    int wet_word_dry;          // (s310 gotobug, live gotosafewword, default 1 since s311) 1 = the swim word alone (depth <= 0.02, no surface
                               // read) is not a wet reading while held: it lags the depth (see gsf_held_wet_reading)
    int land_ms, land_min_ms, land_frames;  // landing settle after the drop: at most / at least ms, ground frames in a row (0 = off)
    float land_v;              // landing settle: the slow fall (u/s down) while it lasts
} GsfCfg;

static inline void gsf_cfg_default(GsfCfg *c) {
    static const float R[] = {1.5f, 3.0f, 5.0f, 8.0f, 12.0f};
    memset(c, 0, sizeof *c);
    c->n_min = 0.90f;
    c->nr = 5;
    for (int i = 0; i < 5; i++) c->radii[i] = R[i];
    c->nr_ext = 3, c->radii[GSF_EXT0] = 20.0f, c->radii[GSF_EXT0 + 1] = 30.0f, c->radii[GSF_EXT0 + 2] = 45.0f;  // (coordinator s307)
    c->dirs = 8;
    c->fp_r = 0.6f, c->fp_step = 0.5f;
    c->max_dy = 8.0f;
    c->mat_mask = (1u << 8) | (1u << 11);  // Water, Lava (BotW MaterialMask material ids; Water 8 = the s288 steps table)
    c->drift_h = 2.0f, c->drift_down = 1.5f;
    c->wet_depth = 0.6f;
    c->wet_word_dry = 1;  // (s311 default ON: lab311 round 2 PASS, recon/s311/S311_HELPER_LAB311.md)
    c->stay_ms = 2000, c->tries = 3, c->judge_ms = 300;  // (judge_ms: coordinator s307, "wait ~300 ms before judging")
    c->sep = 3.0f, c->sep_drop = 10.0f, c->dry_up = 0.3f;  // (sep_drop: a surface he fell through is suspect all around: GUESS)
    c->drop_dy = 0.3f;
    c->wet_frames = 15, c->wet_below = 1.0f;
    c->land_ms = 1000, c->land_min_ms = 250, c->land_frames = 3, c->land_v = 2.0f;  // (GUESSES: s307 lab round 3 judges them)
}

// one ray sample straight down at a spot: hit?, the hit height, the normal's y, the raw material (0 = unknown)
typedef struct { bool hit; float y, ny; uint32_t mat; } GsfSample;

// why a spot is not safe (bits); 0 = safe
enum { GSF_NOHIT = 1, GSF_SLOPE = 2, GSF_MAT = 4, GSF_EDGE = 8, GSF_DY = 16, GSF_WET = 32 };
// stay check results
enum { GSF_STAY_WAIT = 0, GSF_STAY_OK, GSF_STAY_SWIM, GSF_STAY_WATER, GSF_STAY_DRIFT, GSF_STAY_DROP };

static inline const char *gsf_why_txt(int why, char *buf, size_t n) {
    static const char *const T[] = {"no ground", "slope", "material", "edge", "height", "water"};
    size_t o = 0;
    buf[0] = 0;
    for (int b = 0; b < 6; b++)
        if (why & (1 << b)) o += (size_t)snprintf(buf + o, o < n ? n - o : 0, "%s%s", o ? "+" : "", T[b]);
    if (!o) snprintf(buf, n, "safe");
    return buf;
}
static inline const char *gsf_stay_txt(int r) {
    static const char *const T[] = {"wait", "ok", "swim", "water", "drift", "drop"};
    return r >= 0 && r <= GSF_STAY_DROP ? T[r] : "?";
}

// spot k of the search around the target: 0 = the target itself, then ring (k-1)/dirs, direction (k-1)%dirs
// (dir 0 = +x, counter-clockwise seen from above in x/z; deg = dir * 360 / dirs). Ring r < nr = radii[r]; the drop-only
// rings come after them (r >= nr = radii[GSF_EXT0 + r - nr]), only in a search with ext set (gsf_nspots_ext).
static inline int gsf_nspots(const GsfCfg *c) { return 1 + c->nr * c->dirs; }
static inline int gsf_nspots_ext(const GsfCfg *c, bool ext) { return 1 + (c->nr + (ext ? c->nr_ext : 0)) * c->dirs; }
static inline float gsf_ring_r(const GsfCfg *c, int r) {
    return r < 0 ? 0.0f : r < c->nr ? c->radii[r] : r - c->nr < c->nr_ext ? c->radii[GSF_EXT0 + r - c->nr] : 0.0f;
}
static inline void gsf_spot(const GsfCfg *c, const float tgt[3], int k, float *x, float *z, int *ring, int *deg) {
    if (k <= 0) { *x = tgt[0], *z = tgt[2], *ring = -1, *deg = 0; return; }
    int r = (k - 1) / c->dirs, d = (k - 1) % c->dirs;
    float a = 6.28318531f * (float)d / (float)c->dirs, rr = gsf_ring_r(c, r);
    *x = tgt[0] + rr * cosf(a), *z = tgt[2] + rr * sinf(a);
    *ring = r, *deg = d * 360 / c->dirs;
}

// is the spot safe? centre = the ray at the spot, fp = the GSF_FP_N footprint rays (NULL / nfp 0 = not cast), ref_y = the
// target's ground (or the goto's y when the target had no hit); check_dy = 0 for the target itself
static inline int gsf_classify(const GsfCfg *c, const GsfSample *centre, const GsfSample *fp, int nfp, float ref_y, bool check_dy) {
    if (!centre->hit || !(centre->y == centre->y)) return GSF_NOHIT;
    int why = 0;
    if (!(centre->ny >= c->n_min)) why |= GSF_SLOPE;
    if (centre->mat && (c->mat_mask >> (centre->mat & 63u) & 1u)) why |= GSF_MAT;
    if (check_dy && fabsf(centre->y - ref_y) > c->max_dy) why |= GSF_DY;
    if (c->fp_r > 0 && fp)
        for (int i = 0; i < nfp; i++)
            if (!fp[i].hit || fabsf(fp[i].y - centre->y) > c->fp_step) { why |= GSF_EDGE; break; }
    return why;
}

// a ray straight down from (x, top, z) to (x, bot, z): the game's ground ray in sora_gotosafe.h, a fake world in the test
typedef GsfSample (*GsfRayFn)(void *ctx, float x, float top, float bot, float z);

// the full test of one spot: its centre sample + (when the centre passes slope) the footprint rays around it
static inline int gsf_test_spot(const GsfCfg *c, GsfRayFn ray, void *ctx, float x, float z, const GsfSample *centre, float ref_y, bool check_dy) {
    GsfSample fp[GSF_FP_N];
    int nfp = 0;
    if (c->fp_r > 0 && centre->hit && centre->ny >= c->n_min) {
        static const float D[GSF_FP_N][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int i = 0; i < GSF_FP_N; i++)
            fp[nfp++] = ray(ctx, x + D[i][0] * c->fp_r, centre->y + 1.5f, centre->y - 3.0f, z + D[i][1] * c->fp_r);
    }
    return gsf_classify(c, centre, nfp ? fp : NULL, nfp, ref_y, check_dy);
}

typedef struct {
    float x, y, z;   // the spot (y = its ground)
    float d;         // 3D distance to the target's ground
    float ny;
    uint32_t mat;
    int ring, deg, why;
    float rr;        // the ring's radius (m)
} GsfCand;

// ring spot k (>= 1) around tgt as a candidate: its ray from top to bot, the test (with the height limit), the distance
static inline GsfCand gsf_eval_spot(const GsfCfg *c, GsfRayFn ray, void *ctx, const float tgt[3], float ref_y, int k, float top, float bot,
                                    GsfSample *s_out) {
    GsfCand o;
    memset(&o, 0, sizeof o);
    gsf_spot(c, tgt, k, &o.x, &o.z, &o.ring, &o.deg);
    o.rr = gsf_ring_r(c, o.ring);
    GsfSample s = ray(ctx, o.x, top, bot, o.z);
    o.why = gsf_test_spot(c, ray, ctx, o.x, o.z, &s, ref_y, true);
    o.y = s.hit ? s.y : ref_y, o.ny = s.ny, o.mat = s.mat;
    float dx = o.x - tgt[0], dy = o.y - ref_y, dz = o.z - tgt[2];
    o.d = sqrtf(dx * dx + dy * dy + dz * dz);
    if (s_out) *s_out = s;
    return o;
}

// moving the goto's hold over a ring spot: the new held spot (above its ground) and the body move that gets him there NOW.
// (s307 lab bug: only the hold point was changed; goto_tick's own correction never fires - its "2 world frames since the
// last move" test reads linkpos_world_frame(), which is the frame Link first stood in the world, a constant - so the body
// stayed over the target, its ray kept hitting the target's slope, 20 s TIMEOUT.)
static inline void gsf_hold_move(const float body[3], const GsfCand *c, float above, float hold[3], float move[3]) {
    hold[0] = c->x, hold[1] = c->y + above, hold[2] = c->z;
    for (int i = 0; i < 3; i++) move[i] = hold[i] - body[i];
}
// the body is over the held spot (horizontally within r): only then is the ray under him the ring spot's ground
static inline bool gsf_over(const float body[3], const float hold[3], float r) {
    float dx = body[0] - hold[0], dz = body[2] - hold[2];
    return dx * dx + dz * dz <= r * r;
}

// order: safe first, then nearest (3D), then the flatter one
static inline bool gsf_before(const GsfCand *a, const GsfCand *b) {
    if ((a->why == 0) != (b->why == 0)) return a->why == 0;
    if (fabsf(a->d - b->d) > 1e-3f) return a->d < b->d;
    return a->ny > b->ny;
}
static inline void gsf_sort(GsfCand *c, int n) {  // insertion sort (n <= GSF_MAX_CANDS), stable
    for (int i = 1; i < n; i++) {
        GsfCand t = c[i];
        int j = i - 1;
        while (j >= 0 && gsf_before(&t, &c[j])) c[j + 1] = c[j], j--;
        c[j + 1] = t;
    }
}

// what the failed stays taught: the failed spots (a retry keeps away from each by its radius: sep, or sep_drop after a drop
// through the ground), the highest water surface he ended in (a retry needs ground at least dry_up above it: a pond's flat bed
// looks safe to the ground ray, which does not see water) and the grounds he fell through (a retry skips every spot whose ground
// is within drop_dy of one: the same surface further on)
typedef struct { float x, z, r; } GsfFail;
typedef struct { GsfFail f[GSF_MAX_FAILS]; int n; float wet_y; float drop_y[GSF_MAX_FAILS]; int ndrop; } GsfMemo;
static inline void gsf_memo_init(GsfMemo *m) { memset(m, 0, sizeof *m), m->wet_y = -1e9f; }
static inline void gsf_memo_add(GsfMemo *m, const GsfCfg *c, const float placed[3], int stay, float water_y) {
    if (m->n < GSF_MAX_FAILS) m->f[m->n].x = placed[0], m->f[m->n].z = placed[2], m->f[m->n].r = stay == GSF_STAY_DROP ? c->sep_drop : c->sep, m->n++;
    if (water_y > -9999.0f && water_y > m->wet_y) m->wet_y = water_y;  // (any failure that ended in water: a drop into a pond too)
    if (stay == GSF_STAY_DROP && m->ndrop < GSF_MAX_FAILS) m->drop_y[m->ndrop++] = placed[1] - GSF_PUT_UP;
}
static inline bool gsf_memo_skip(const GsfMemo *m, const GsfCfg *c, const GsfCand *k) {
    if (k->y < m->wet_y + c->dry_up) return true;
    for (int d = 0; d < m->ndrop; d++)
        if (fabsf(k->y - m->drop_y[d]) < c->drop_dy) return true;
    for (int f = 0; f < m->n; f++) {
        float dx = k->x - m->f[f].x, dz = k->z - m->f[f].z;
        if (dx * dx + dz * dz < m->f[f].r * m->f[f].r) return true;
    }
    return false;
}
// the next safe candidate from *ci on that the memo does not rule out; -1 = none
static inline int gsf_next(const GsfCand *c, int n, int *ci, const GsfMemo *m, const GsfCfg *cfg) {
    for (; *ci < n; (*ci)++) {
        if (c[*ci].why) return -1;  // (sorted: the safe ones come first)
        if (!gsf_memo_skip(m, cfg, &c[*ci])) return (*ci)++;
    }
    return -1;
}

// stay check, one sample: placed = where he was put (ground + 0.1; its x z = the body's at the drop: goto_tick puts him
// straight down), p = the body now, swim = the swim latch / swim word, depth = Link's water depth, ms = time since the drop.
// A drop is judged first: the move lands a frame later from ABOVE (the held spot), so a body below the spot is a real fall,
// and a fall through the ground into water (camp E) must count as a drop (its keep-away is wider), not as a swim.
// gsf_stay_raw = what this sample shows; gsf_stay_eval = the verdict: no failure before judge_ms (round 2: every failure was
// judged on the FIRST sample, 0-63 ms after the drop, with the water depth still 0.00; the sample at judge_ms decides, so a
// body that comes back up is fine and one that ended in water has its depth / surface read by then)
static inline int gsf_stay_raw(const GsfCfg *c, const float placed[3], const float p[3], bool swim, float depth) {
    if (placed[1] - p[1] > c->drift_down) return GSF_STAY_DROP;
    if (swim) return GSF_STAY_SWIM;
    if (depth > c->wet_depth) return GSF_STAY_WATER;
    float dx = p[0] - placed[0], dz = p[2] - placed[2];
    if (dx * dx + dz * dz > c->drift_h * c->drift_h) return GSF_STAY_DRIFT;
    return GSF_STAY_WAIT;
}
static inline int gsf_stay_eval(const GsfCfg *c, const float placed[3], const float p[3], bool swim, float depth, int ms) {
    int r = gsf_stay_raw(c, placed, p, swim, depth);
    if (r != GSF_STAY_WAIT) return ms >= c->judge_ms ? r : GSF_STAY_WAIT;
    return ms >= c->stay_ms ? GSF_STAY_OK : GSF_STAY_WAIT;
}

// one held-in-water reading (Link's depth > 0.02 or the swim word, while held over the target / a ring spot): does it count?
// (s307 lab round 2, copy2: a goto started while swimming read the pond's depth 0.84 on the first held frame, 67 m above the pond:
// the dry loot spot was called "water", 3 retries, 12 m off.) wet = the reading, surf = Link's water surface read (-10000 = none:
// only the swim word), body_y = the body now, over = the body is over the held spot. Counted only when the surface read is not
// more than wet_below under the body (a held body in water has the surface above it; a stale one is the old pond's), and the
// body has been over the held spot for wet_frames frames in a row or a dry reading came once since the goto started.
// (s310 gotobug) one held frame's raw reading: Link's water depth wd, the swim state word (0x410) seen, the surface read surf
// (-10000 = none). Key off (wet_word_dry 0) = exactly s307's "wd > 0.02 || swim word". Key on: the swim word with depth <= 0.02 AND
// no surface read is not wet. Why (s310 lab r11, pc + copy2, 4 of 4 gotos to -641.7 128.8 1422.0, a 2.9 m deep river): the stay
// check failed on a swim, the retry held him 4 m over a DRY ring spot (ground 129.34, surface met 128.77); the first held frame read
// depth 1.00 surface 128.77 (stale, ignored), 3 frames later depth 0.00 surface -10000 (fresh: no water) but the state word still
// 0x410 -> "held in water", the dry spot was refused (the "dry seen" from the hold BEFORE the swim made it count at once).
// VERIFIED from those logs: depth + surface refresh while held, the state word lags them. GUESS: a body held IN water always reads
// a depth > 0.02 (s307 round 2's real held-in-water lines all had depth 0.78-0.99).
static inline bool gsf_held_wet_reading(const GsfCfg *c, float wd, bool swim_word, float surf) {
    if (wd > 0.02f) return true;
    if (!swim_word) return false;
    return !(c->wet_word_dry && surf <= -9999.0f);
}

typedef struct { int over; bool dry_seen; } GsfWet;
static inline void gsf_wet_reset(GsfWet *w, bool new_goto) {
    w->over = 0;
    if (new_goto) w->dry_seen = false;
}
static inline bool gsf_wet_gate(GsfWet *w, const GsfCfg *c, bool over, bool wet, float surf, float body_y) {
    w->over = over ? w->over + 1 : 0;
    if (!wet) { w->dry_seen = true; return false; }
    if (surf > -9999.0f && surf < body_y - c->wet_below) return false;
    return w->dry_seen || w->over >= c->wet_frames;
}

// landing settle after the drop (s307 lab round 2: every failed stay was a "drop" of 1.6-2.2 m in the FIRST frame after DONE,
// ~50 u/s, all 10 in gotos that started in water; the old goto's camp E falls (copy2 log: 177.91 -> 176.0 -> pond 170.7) start
// with the same dip; on camp E's 178.15 ground, where pc stood fine from a dry start, that speed carries him into the pond under it): for a while after the drop the body falls at land_v u/s only (x/z held), until the
// game says ground for land_frames frames in a row (after land_min_ms) or land_ms is over. *ground = the frames in a row so far.
enum { GSF_LAND_ON = 0, GSF_LAND_DONE, GSF_LAND_TIMEOUT };
static inline int gsf_land_step(int *ground, const GsfCfg *c, bool on_ground, int ms) {
    *ground = on_ground ? *ground + 1 : 0;
    if (ms >= c->land_min_ms && *ground >= c->land_frames) return GSF_LAND_DONE;
    return ms >= c->land_ms ? GSF_LAND_TIMEOUT : GSF_LAND_ON;
}
