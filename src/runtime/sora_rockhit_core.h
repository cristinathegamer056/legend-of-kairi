// sora_rockhit_core.h (s300 rockhit, design recon/s297/S297_HELPER_ROCKHIT.md section 5): the pure parts of "a friend's Magnesis
// object falling on us does not ALSO deal BotW's own impulse damage" (only our slam counts: sora_magslam.h ms_free_take).
// No game, no clock, no socket inside (times come in as ms / linkpos frame ids): host-tested by runtime/test/rockhit_test.c.
// The glue: sora_rockhit.h (the vslot 53 hook, the frame side).
//   rh_ent_*   one object a friend holds (his HELD records: NoOwn.his_until), followed on the game thread: protected while he holds
//              it or let go of it < NO_HELD_MS ago, and after that until it rests here (local speed < RH_REST_V for RH_REST_MS),
//              at most RH_CAP_MS after his last HELD record.
//   rh_pub_*   the protected list the hook reads on ANY thread: a seqlock (the frame writes, hook threads read; no lock, no
//              allocation), stale RH_STALE_FRAMES linkpos frames after its last write.
//   rh_judge   the hook's decision: the damage manager's actor is our Link, its impulse record's source (unit, id) is on a fresh list.
//   rh_ring_*  what the hook saw (for the frame's log lines): a lock-free ring, entries dropped when it laps.
// Numbers: RH_REST_V / RH_REST_MS / RH_CAP_MS / RH_STALE_FRAMES are the design's (GUESS: no BotW number behind them).
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define RH_TRK_N 24          // objects followed (NO_TRK_N: one per watched object)
#define RH_PUB_N 8           // protected sources published at most
#define RH_STALE_FRAMES 3    // a list older than this many linkpos frames is not used (the hook passes the hit through)
#define RH_CAP_MS 10000      // protected at most this long after his last HELD record
#define RH_REST_V 0.5f       // m/s (BotW units / s): slower than this = at rest
#define RH_REST_MS 500       // ... for this long = it rests here
#define RH_BURST_MS 1000     // blocks of one source closer than this = one hit (one log line)
#define RH_RING_N 64

// ---- one followed object ----
typedef struct {
    bool used, on;
    uint32_t h;                // its HashId
    uint64_t actor, unit;      // the actor, its proc unit (actor +0x68 = BaseProcLink's linkdata, GUESS: R+0 holds this)
    uint32_t id;               // actor +0x60 (BaseProcLink's id, R+8)
    uint8_t his_id;            // whose (NoOwn.his_id)
    uint64_t his_until;        // his hold counts until (ms): NoOwn.his_until, the newest seen
    uint64_t last_held;        // his last HELD record (ms) = his_until - NO_HELD_MS
    float prev[3]; uint64_t prev_t; bool has_prev;
    uint64_t slow_since;       // slower than RH_REST_V since (ms), 0 = moving
    float v;                   // the last speed (m/s, -1 = not known)
    uint64_t last_block;       // the last hook block of it (ms, frame side), 0 = none
    uint32_t blocks, hits;     // hook blocks / hits (bursts) counted
    char name[40];
} RhEnt;

static inline int rh_ent_find(const RhEnt *t, int n, uint32_t h, uint64_t unit, uint32_t id) {
    for (int i = 0; i < n; i++)
        if (t[i].used && t[i].h == h && t[i].unit == unit && t[i].id == id) return i;
    return -1;
}
// a row for a new object: a free one, else the off row with the oldest HELD record; -1 = all rows are protected now
static inline int rh_ent_slot(const RhEnt *t, int n) {
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (!t[i].used) return i;
        if (!t[i].on && (best < 0 || t[i].last_held < t[best].last_held)) best = i;
    }
    return best;
}
static inline void rh_ent_init(RhEnt *e, uint32_t h, uint64_t actor, uint64_t unit, uint32_t id, uint8_t his_id, const char *name) {
    memset(e, 0, sizeof *e);
    e->used = true, e->h = h, e->actor = actor, e->unit = unit, e->id = id, e->his_id = his_id, e->v = -1;
    if (name) { strncpy(e->name, name, sizeof e->name - 1); e->name[sizeof e->name - 1] = 0; }
}
// his hold state this frame: his_until (NoOwn.his_until; 0 = none / we took it), held_ms = NO_HELD_MS
static inline void rh_ent_held(RhEnt *e, uint64_t his_until, uint64_t held_ms) {
    if (!his_until || his_until <= e->his_until) return;
    e->his_until = his_until;
    uint64_t lh = his_until > held_ms ? his_until - held_ms : 1;
    if (lh > e->last_held) e->last_held = lh;
}
// worth a new row: a HELD record within RH_CAP_MS
static inline bool rh_held_recent(uint64_t his_until, uint64_t held_ms, uint64_t now) {
    if (!his_until) return false;
    uint64_t lh = his_until > held_ms ? his_until - held_ms : 1;
    return now < lh + RH_CAP_MS;
}
// its place here this frame (BotW units = m), now ms: the speed + the rest clock
static inline void rh_ent_move(RhEnt *e, uint64_t now, const float p[3]) {
    if (!isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2])) { e->slow_since = 0, e->v = -1; return; }
    if (e->has_prev && now > e->prev_t) {
        float dx = p[0] - e->prev[0], dy = p[1] - e->prev[1], dz = p[2] - e->prev[2];
        e->v = sqrtf(dx * dx + dy * dy + dz * dz) * 1000.0f / (float)(now - e->prev_t);
        if (e->v < RH_REST_V) { if (!e->slow_since) e->slow_since = now ? now : 1; }
        else e->slow_since = 0;
    } else if (e->has_prev) return;  // (two samples in one ms: keep the first)
    memcpy(e->prev, p, 12), e->prev_t = now, e->has_prev = true;
}
static inline bool rh_ent_rested(const RhEnt *e, uint64_t now) { return e->slow_since && now >= e->slow_since && now - e->slow_since >= RH_REST_MS; }
// protected now: a HELD record within RH_CAP_MS, and (still his: now < his_until) or not at rest yet
static inline bool rh_ent_protect(const RhEnt *e, uint64_t now) {
    if (!e->used || !e->last_held || now < e->last_held || now - e->last_held >= RH_CAP_MS) return false;
    return now < e->his_until || !rh_ent_rested(e, now);
}
// the protected rows, newest HELD record first, at most max -> idx[] (row numbers), how many
static inline int rh_pick(const RhEnt *t, int n, int *idx, int max) {
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (!t[i].used || !t[i].on) continue;
        int j = k < max ? k++ : max;  // (full: only a newer one replaces the oldest kept)
        if (j == max) {
            if (t[i].last_held <= t[idx[max - 1]].last_held) continue;
            j = max - 1;
        }
        while (j > 0 && t[idx[j - 1]].last_held < t[i].last_held) idx[j] = idx[j - 1], j--;
        idx[j] = i;
    }
    return k;
}
// one block from the hook (frame side, now ms): -> true = a new hit (its log line), false = the same hit's next frame
static inline bool rh_ent_block(RhEnt *e, uint64_t now) {
    bool fresh = !e->last_block || now < e->last_block || now - e->last_block >= RH_BURST_MS;
    e->last_block = now ? now : 1, e->blocks++;
    if (fresh) e->hits++;
    return fresh;
}

// ---- the published list (frame writes, hook threads read) ----
typedef struct {
    uint64_t frame, link;           // linkpos frame of the write, our Link's actor
    uint32_t n;
    uint64_t unit[RH_PUB_N];
    uint32_t id[RH_PUB_N];
    uint8_t row[RH_PUB_N];          // the RhEnt row (for the frame's log line)
} RhSnap;
typedef struct {
    uint32_t seq;                   // odd = being written
    RhSnap s;
} RhPub;
static inline void rh_pub_write(RhPub *p, const RhSnap *s) {
    uint32_t q = __atomic_load_n(&p->seq, __ATOMIC_RELAXED);
    __atomic_store_n(&p->seq, q + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    const uint64_t *src = (const uint64_t *)(const void *)s;
    uint64_t *dst = (uint64_t *)(void *)&p->s;
    for (size_t i = 0; i < sizeof(RhSnap) / 8; i++) __atomic_store_n(&dst[i], src[i], __ATOMIC_RELAXED);
    __atomic_store_n(&p->seq, q + 2, __ATOMIC_RELEASE);
}
// -> false = a write was running every try (the caller passes the hit through)
static inline bool rh_pub_read(const RhPub *p, RhSnap *out) {
    for (int tries = 0; tries < 4; tries++) {
        uint32_t a = __atomic_load_n(&p->seq, __ATOMIC_ACQUIRE);
        if (a & 1) continue;
        const uint64_t *src = (const uint64_t *)(const void *)&p->s;
        uint64_t *dst = (uint64_t *)(void *)out;
        for (size_t i = 0; i < sizeof(RhSnap) / 8; i++) dst[i] = __atomic_load_n(&src[i], __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&p->seq, __ATOMIC_RELAXED) == a) return true;
    }
    return false;
}
_Static_assert(sizeof(RhSnap) % 8 == 0, "RhSnap is copied in 8-byte words");

// the hook's decision. now_frame = linkpos frame now; dm_actor = the damage manager's actor (dm +0x18); unit / id = its impulse
// record's source (R+0 / R+8). -> the list position (>= 0) = drop the hit, or a RHJ_* pass reason (< 0)
enum { RHJ_STALE = -1, RHJ_NOT_LINK = -2, RHJ_NO_SRC = -3, RHJ_OTHER = -4 };
static inline int rh_judge(const RhSnap *s, uint64_t now_frame, uint64_t dm_actor, uint64_t unit, uint32_t id) {
    if (!s->frame || s->frame > now_frame || now_frame - s->frame > RH_STALE_FRAMES) return RHJ_STALE;  // (a frame id from before a reboot = stale)
    if (!s->link || dm_actor != s->link) return RHJ_NOT_LINK;
    if (!unit) return RHJ_NO_SRC;
    uint32_t n = s->n < RH_PUB_N ? s->n : RH_PUB_N;
    for (uint32_t i = 0; i < n; i++)
        if (s->unit[i] == unit && s->id[i] == id) return (int)i;
    return RHJ_OTHER;
}

// ---- what the hook saw (hook threads put, the frame takes) ----
typedef struct {
    uint64_t unit, frame;
    uint32_t id;
    int8_t why;       // rh_judge's result (>= 0 = dropped: its list position)
    uint8_t row;      // the RhEnt row when dropped
} RhRec;
typedef struct {
    uint32_t w;                     // next write (ever counting)
    struct { uint32_t seq; RhRec r; } e[RH_RING_N];
} RhRing;
static inline void rh_ring_put(RhRing *g, const RhRec *r) {
    uint32_t i = __atomic_fetch_add(&g->w, 1, __ATOMIC_RELAXED);
    __typeof__(g->e[0]) *e = &g->e[i % RH_RING_N];
    __atomic_store_n(&e->seq, 0, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&e->r.unit, r->unit, __ATOMIC_RELAXED);
    __atomic_store_n(&e->r.frame, r->frame, __ATOMIC_RELAXED);
    __atomic_store_n(&e->r.id, r->id, __ATOMIC_RELAXED);
    __atomic_store_n(&e->r.why, r->why, __ATOMIC_RELAXED);
    __atomic_store_n(&e->r.row, r->row, __ATOMIC_RELAXED);
    __atomic_store_n(&e->seq, i + 1, __ATOMIC_RELEASE);
}
// the next record after *rd (the reader's own counter) -> true + *out. A lapped ring skips ahead (*lost counts the dropped ones);
// a record still being written stops the read (taken next frame)
static inline bool rh_ring_get(RhRing *g, uint32_t *rd, RhRec *out, uint32_t *lost) {
    uint32_t w = __atomic_load_n(&g->w, __ATOMIC_ACQUIRE);
    if (w - *rd > RH_RING_N) { if (lost) *lost += w - *rd - RH_RING_N; *rd = w - RH_RING_N; }
    while (*rd != w) {
        __typeof__(g->e[0]) *e = &g->e[*rd % RH_RING_N];
        uint32_t s = __atomic_load_n(&e->seq, __ATOMIC_ACQUIRE);
        if (s == 0 || s - 1 < *rd) return false;  // (not written yet)
        if (s - 1 > *rd) { if (lost) (*lost)++; (*rd)++; continue; }  // (lapped while we looked)
        out->unit = __atomic_load_n(&e->r.unit, __ATOMIC_RELAXED);
        out->frame = __atomic_load_n(&e->r.frame, __ATOMIC_RELAXED);
        out->id = __atomic_load_n(&e->r.id, __ATOMIC_RELAXED);
        out->why = __atomic_load_n(&e->r.why, __ATOMIC_RELAXED);
        out->row = __atomic_load_n(&e->r.row, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        bool same = __atomic_load_n(&e->seq, __ATOMIC_RELAXED) == s;
        (*rd)++;
        if (same) return true;
        if (lost) (*lost)++;
    }
    return false;
}

// (rockhitlog) one line per source: a new source, or the same one again RH_BURST_MS later
typedef struct { uint64_t unit, t; uint32_t id; } RhSrcLog;
static inline bool rh_srclog_new(RhSrcLog *l, uint64_t unit, uint32_t id, uint64_t now) {
    if (l->t && l->unit == unit && l->id == id && now >= l->t && now - l->t < RH_BURST_MS) return false;
    l->unit = unit, l->id = id, l->t = now ? now : 1;
    return true;
}
