// sora_net_magfake_core.h (s311 magcarry): "magfake", a LAB-ONLY stand-in for our Magnesis grab, the pure part (host test
// runtime/test/magfake_test.c). The game half is sora_net_magfake.h.
// Why: the crate labs (netmagbrk / netmaglife / netmagbody, GLITCHES 199 rockhit) need copy2 to grab + lift + carry an iron crate
// with Magnesis, and the scripted pad replay could not do it reliably: an "input" line only reaches the FOCUSED window (sora.c
// pad_tap comment, s188), the Magnesis aim has no live line (s297 lab297: crate lit yellow, the A then grabbed nothing; s311
// fix311lab: the A came after the mod's 60 s Slate timeout = a Keyblade swing; r13: 6 blind tries), so the user had to grab it by
// hand twice in s311. magfake skips the rune: with live "set magfake 1", "mag grab <hashid>" makes OUR Magnesis read (no_our_mag)
// return that crate, so everything downstream runs as for a real hold (netmaghold: ours + HELD records at 20 Hz, the friend's
// netmagbrk / netmaglife / netmagbody follow, magfx beam, magslam's watch), and "mag move / mag to" carry it along a straight
// line at a set speed through its body (objs_body_to every frame: the velocity that takes it to the next point, as the friend's
// netmagbody follow and PR #294 drive a held object). NOT the game's own Magnesis on this copy (no rune, no beam of ours, no
// pad): what it proves is the FRIEND's side, and that our records of a held crate go out.
// Key 0 (the default) = nothing: no_our_mag unchanged, "mag ..." lines ignored with one line. Dev live file only: no debug-menu row.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define NMF_SPEED_MPS 2.0f     // "mag move / to" without a time: this fast (GUESS: a calm Magnesis carry; the friend's netmagbody cap is 20 m/s)
#define NMF_MIN_MS 200
#define NMF_MAX_MOVE_MS 30000
#define NMF_MAX_HOLD_MS 180000 // a hold left on is let go after 3 min (a driver that died mid-run)
#define NMF_REACH_M 30.0f      // grab / move only within this of our Link (= NO_HELD_REACH_M: the friend drops HELD past it, s298 S2)
#define NMF_NAME 48

enum { NMF_BAD = 0, NMF_GRAB, NMF_MOVE, NMF_TO, NMF_DROP, NMF_DIAG };
typedef struct {
    int op;
    uint32_t h;               // grab: the HashId (0 = the nearest by name)
    char name[NMF_NAME];      // grab near: actor name ("" = Obj_BreakBoxIron)
    float v[3];               // move: dx dy dz; to: x y z
    int ms;                   // move / to: the time (0 = at NMF_SPEED_MPS)
} NmfCmd;

static inline const char *nmf_skip(const char *s) { while (*s == ' ' || *s == '\t') s++; return s; }
static inline bool nmf_end(const char *s) { s = nmf_skip(s); return !*s || *s == '\r' || *s == '\n'; }
// one live line -> c->op (NMF_BAD = not ours / malformed). Lines:
//   mag grab <hashid hex>        mag grab near [<actor name>]      mag move <dx> <dy> <dz> [ms]
//   mag to <x> <y> <z> [ms]      mag drop                          mag diag
static inline int nmf_parse(const char *ln, NmfCmd *c) {
    memset(c, 0, sizeof *c);
    if (strncmp(ln, "mag ", 4)) return NMF_BAD;
    const char *a = nmf_skip(ln + 4);
    char *e;
    if (!strncmp(a, "grab ", 5)) {
        a = nmf_skip(a + 5);
        if (!strncmp(a, "near", 4) && (a[4] == 0 || a[4] == ' ' || a[4] == '\r' || a[4] == '\n')) {
            a = nmf_skip(a + 4);
            int n = 0;
            while (a[n] && a[n] != ' ' && a[n] != '\r' && a[n] != '\n' && n < NMF_NAME - 1) c->name[n] = a[n], n++;
            c->name[n] = 0;
            if (!nmf_end(a + n)) return NMF_BAD;
            if (!n) snprintf(c->name, sizeof c->name, "Obj_BreakBoxIron");
            return c->op = NMF_GRAB;
        }
        unsigned long h = strtoul(a, &e, 16);
        if (e == a || !h || h > 0xFFFFFFFEul || !nmf_end(e)) return NMF_BAD;
        c->h = (uint32_t)h;
        return c->op = NMF_GRAB;
    }
    bool mv = !strncmp(a, "move ", 5), to = !strncmp(a, "to ", 3);
    if (mv || to) {
        a += mv ? 5 : 3;
        for (int i = 0; i < 3; i++) {
            c->v[i] = strtof(a, &e);
            if (e == a || !isfinite(c->v[i])) return NMF_BAD;
            a = e;
        }
        a = nmf_skip(a);
        if (!nmf_end(a)) {
            long ms = strtol(a, &e, 10);
            if (e == a || ms < 0 || ms > NMF_MAX_MOVE_MS || !nmf_end(e)) return NMF_BAD;
            c->ms = (int)ms;
        }
        return c->op = mv ? NMF_MOVE : NMF_TO;
    }
    if (!strncmp(a, "drop", 4) && nmf_end(a + 4)) return c->op = NMF_DROP;
    if (!strncmp(a, "diag", 4) && nmf_end(a + 4)) return c->op = NMF_DIAG;
    return NMF_BAD;
}

static inline float nmf_d3(const float a[3], const float b[3]) {
    float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}
// the move's time: ms given (clamped), else dist at NMF_SPEED_MPS; never under NMF_MIN_MS
static inline uint32_t nmf_dur_ms(float dist, int ms) {
    float t = ms > 0 ? (float)ms : dist / NMF_SPEED_MPS * 1000.0f;
    if (!(t >= NMF_MIN_MS)) t = NMF_MIN_MS;
    if (t > NMF_MAX_MOVE_MS) t = NMF_MAX_MOVE_MS;
    return (uint32_t)t;
}

// one hold: the crate's own rotation kept (base), its point goes from -> to over [t0, t0 + dur]
typedef struct {
    bool on;
    uint32_t h, id;
    uint64_t actor, unit;
    float base[12];             // its matrix at the grab (row-major 3x4: translation in [3], [7], [11])
    float from[3], to[3];
    uint64_t t0, grab_ms;
    uint32_t dur;
    bool moving, arrived_said;
    uint32_t frames, driven;    // frames held, frames objs_body_to took
} NmfHold;

static inline void nmf_begin(NmfHold *s, uint32_t h, uint64_t actor, uint64_t unit, uint32_t id, const float m[12], uint64_t now) {
    memset(s, 0, sizeof *s);
    s->on = true, s->h = h, s->actor = actor, s->unit = unit, s->id = id, s->grab_ms = now, s->t0 = now;
    memcpy(s->base, m, sizeof s->base);
    s->from[0] = s->to[0] = m[3], s->from[1] = s->to[1] = m[7], s->from[2] = s->to[2] = m[11];
    s->arrived_said = true;  // (nothing to arrive at yet)
}
// the point now (linear, from -> to)
static inline void nmf_point(const NmfHold *s, uint64_t now, float out[3]) {
    float k = !s->dur || now >= s->t0 + s->dur ? 1.0f : now <= s->t0 ? 0.0f : (float)(now - s->t0) / (float)s->dur;
    for (int i = 0; i < 3; i++) out[i] = s->from[i] + (s->to[i] - s->from[i]) * k;
}
// a new move from where the line is now (a move during a move starts from its current point). link = our Link (NULL = not
// known: no reach check). -> false = refused (the end is out of NMF_REACH_M of our Link): nothing changed
static inline bool nmf_move(NmfHold *s, const NmfCmd *c, const float *link, uint64_t now) {
    float p[3], to[3];
    nmf_point(s, now, p);
    for (int i = 0; i < 3; i++) to[i] = c->op == NMF_MOVE ? p[i] + c->v[i] : c->v[i];
    if (link && !(nmf_d3(link, to) <= NMF_REACH_M)) return false;
    memcpy(s->from, p, sizeof p), memcpy(s->to, to, sizeof to);
    s->t0 = now, s->dur = nmf_dur_ms(nmf_d3(p, to), c->ms), s->moving = true, s->arrived_said = false;
    return true;
}
// -> true once when the current move's time is over (the "arrived" line)
static inline bool nmf_arrived(NmfHold *s, uint64_t now) {
    if (s->arrived_said || now < s->t0 + s->dur) return false;
    s->arrived_said = true, s->moving = false;
    return true;
}
// the matrix to drive to now: base rotation, the point now
static inline void nmf_target(const NmfHold *s, uint64_t now, float m[12]) {
    float p[3];
    nmf_point(s, now, p);
    memcpy(m, s->base, 12 * sizeof(float));
    m[3] = p[0], m[7] = p[1], m[11] = p[2];
}
static inline bool nmf_expired(const NmfHold *s, uint64_t now) { return s->on && now - s->grab_ms > NMF_MAX_HOLD_MS; }
