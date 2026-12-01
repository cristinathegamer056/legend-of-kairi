// host test for runtime/sora_net_bodyeps_core.h (s293 elev, netbodyeps): the epsilon our objs_body_to calls pass. The pure parts
// only (no game, no exe): the key, which calls get the game's epsilon, the velocity setters' rule (VERIFIED 0x71012e224c /
// 0x71012e241c: a new velocity within eps of the one it has in EVERY axis is not taken), and a model of the lab's shrine
// elevator (a keyframed body: no gravity, no damping; objs_body_to = the velocity that reaches the place in one step, through
// that setter) driven the way sora_net_movers.h drives it: his moves shown, held at his last place, the way back
// (nm_back_step) with its NM_SETTLE_N stopped frames, then let go for 60 s. With a leftover epsilon (GUESS 0.5: today's s0 is
// whatever the game left in v0) some of those runs keep a velocity and drift (s290 E3 rose 0.40 - 0.46 m/s, s291a sank 0.33 -
// 0.38 m/s); with the game's FLT_EPSILON (netbodyeps 1) every run stays put.
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/net_bodyeps_test.c -o build_h/net_bodyeps_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "sora_net_proto.h"
#include "sora_net_objs_core.h"
#include "sora_net_movers_core.h"
#include "sora_net_bodyeps_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void at(float m[12], float x, float y, float z) {
    memset(m, 0, sizeof(float) * 12);
    m[0] = m[5] = m[10] = 1, m[3] = x, m[7] = y, m[11] = z;
}

static void test_key(void) {
    CHECK(nbe_key(-3) == NBE_OFF && nbe_key(0) == NBE_OFF && nbe_key(1) == NBE_MOVERS && nbe_key(2) == NBE_ALL && nbe_key(9) == NBE_ALL);
    // key 0 = no call passes it (as before); 1 = netmovers' only; 2 = every one (netobjs' follow / holds too)
    CHECK(!nbe_on(NBE_OFF, true) && !nbe_on(NBE_OFF, false));
    CHECK(nbe_on(NBE_MOVERS, true) && !nbe_on(NBE_MOVERS, false));
    CHECK(nbe_on(NBE_ALL, true) && nbe_on(NBE_ALL, false));
    float e;
    uint32_t bits = NBE_EPS_BITS;
    memcpy(&e, &bits, 4);
    CHECK(e == NBE_EPS_F && e > 1.19e-7f && e < 1.2e-7f);  // (0x34000000 = FLT_EPSILON, 1.9.0's caller 0x7101212658)
}

static void test_setter_rule(void) {
    float now[3] = {0, -0.35f, 0}, zero[3] = {0, 0, 0}, up[3] = {0, 0.6f, 0}, side[3] = {0.51f, -0.35f, 0};
    CHECK(!nbe_taken(now, zero, 0.5f));      // (a stop within eps in every axis: NOT taken, the 0.35 m/s sink stays)
    CHECK(nbe_taken(now, zero, NBE_EPS_F));  // (the game's epsilon: taken)
    CHECK(nbe_taken(now, up, 0.5f));         // (0.95 off in y: taken)
    CHECK(nbe_taken(now, side, 0.5f));       // (one axis out is enough)
    CHECK(!nbe_taken(now, now, 0.0f));       // (the same: not taken, even with eps 0)
    CHECK(nbe_taken(now, zero, NAN) && nbe_taken(now, zero, -1.0f));  // (fcmge false for NaN / a negative eps: taken)
    float nan3[3] = {0, NAN, 0};
    CHECK(nbe_taken(now, nan3, 0.5f));
    CHECK(!nbe_taken(now, zero, 1e30f));     // (a huge leftover eps: nothing taken at all)
}

// ---- the elevator model ----
#define DT (1.0f / 60.0f)
typedef struct { float y, v; float eps; int taken, ignored; } Body;
// objs_body_to(body, target): the velocity to reach target in one step (0x71012d4e18: (target - now) / (dt * timescale)),
// handed to the setter with eps
static void body_to(Body *b, float target) {
    float now[3] = {0, b->v, 0}, want[3] = {0, (target - b->y) / DT, 0};
    if (nbe_taken(now, want, b->eps)) b->v = want[1], b->taken++;
    else b->ignored++;
}
static void step(Body *b) { b->y += b->v * DT; }  // (keyframed: its velocity, nothing else)

// his elevator from y0 to y1 in `secs` (ease out, as the vanilla descent: 15.4 -> 12.2 -> 9.7 -> 8.4 m in ~2.4 s, s292b pc
// log lines 9950-9970); `cut` (0..1) = his records stop there (s290 E3: his leave shown only to ~9.4 m, then his scene changed).
// Ours follows his records each frame (the "at once" / near branch: objs_body_to + objs_set_mtx; set_mtx writes the actor's
// +0x398 only, the body is unchanged), is held at his last place NM_HOLD_MS, goes back to our place (nm_back_step), is let go,
// then runs 60 s on its own. -> how far it went in those 60 s; *v_end = its velocity then
static float run(float eps, float y_own, float y0, float y1, float secs, float cut, int phase, float *v_end) {
    Body b = {y_own, 0, eps, 0, 0};
    NmBack back;
    memset(&back, 0, sizeof back);
    float own[12], cur[12], out[12];
    at(own, 4, y_own, 24);
    nm_back_his(&back, own, true);  // (his stream begins: our place kept)
    int n = (int)(secs * 60) + phase, last = (int)(n * cut);
    float his = y0;
    for (int i = 0; i <= last; i++) {  // (his records, shown)
        float t = (float)i / (float)n, e = 1 - (1 - t) * (1 - t);
        his = y0 + (y1 - y0) * e;
        body_to(&b, his), step(&b);
    }
    for (int i = 0; i < NM_HOLD_MS * 60 / 1000; i++) body_to(&b, his), step(&b);  // (held at his last place)
    uint64_t now = 100000;
    nm_back_start(&back, now);
    float L[3] = {4, 8.0f, 20.5f};  // (pc's Link in s291a / s292b: 3.5 m off its pad, "at" it while it is at the bottom)
    int w, k = 0;
    for (;;) {  // (the way back, as nm_back_frame: out through its body (BODY) / body + matrix (BOTH))
        at(cur, 4, b.y, 24);
        w = nm_back_step(&back, cur, nm_link_at(L, cur, false), nm_link_at(L, own, false), nm_link_near(L, cur, own), now, out);
        if (w == NMB_DONE || w == NMB_OWN || w == NMB_NONE || ++k > 5000) break;
        if (w == NMB_HOLD || w == NMB_STOP) { body_to(&b, b.y), step(&b); break; }  // (nm_stop_body: to the place it is at)
        body_to(&b, out[7]), step(&b);
        now += 16;
    }
    float from = b.y;
    for (int i = 0; i < 60 * 60; i++) step(&b);  // (let go: nothing written for 60 s)
    *v_end = b.v;
    return b.y - from;
}

static void test_elevator(void) {
    int drift_old = 0, drift_new = 0, runs_n = 0, up_old = 0, down_old = 0;
    float worst_old = 0, worst_new = 0, vmax_old = 0;
    for (int phase = 0; phase < 12; phase++)
        for (int s = 0; s < 6; s++) {
            float secs = 2.0f + 0.5f * (float)s, v;
            // (1) s291a (d): his ENTER shown (his descent 17.8 -> 8.35, all of it), ours at the bottom already
            // (2) s290 E3: his LEAVE shown only to ~1 m up (his records end there), ours at the bottom
            for (int c = 0; c < 2; c++) {
                float y0 = c ? 8.35f : 17.8f, y1 = c ? 17.8f : 8.35f, cut = c ? 0.12f : 1.0f;
                runs_n++;
                float d_old = run(0.5f, 8.35f, y0, y1, secs, cut, phase, &v);
                if (fabsf(d_old) > 1.0f) drift_old++, up_old += d_old > 0, down_old += d_old < 0;
                if (fabsf(d_old) > fabsf(worst_old)) worst_old = d_old;
                if (fabsf(v) > vmax_old) vmax_old = fabsf(v);
                CHECK(fabsf(v) <= 0.5f + 1e-4f);  // (a leftover is never more than eps: a bigger one would be replaced)
                float d_new = run(NBE_EPS_F, 8.35f, y0, y1, secs, cut, phase, &v);
                if (fabsf(d_new) > 0.02f) drift_new++;
                if (fabsf(d_new) > fabsf(worst_new)) worst_new = d_new;
                CHECK(fabsf(v) < 1e-3f && fabsf(d_new) < 0.02f);  // (netbodyeps 1: still, 60 s after the let-go)
            }
        }
    printf("  elevator model, %d runs (his enter shown / his leave cut short; 6 speeds x 12 frame phases):\n", runs_n);
    printf("    eps 0.5 (GUESS leftover, today): %d drift > 1 m in 60 s (%d up, %d down), worst %+.2f m, fastest left %.3f m/s\n",
           drift_old, up_old, down_old, worst_old, vmax_old);
    printf("    eps FLT_EPSILON (netbodyeps 1):  %d drift > 2 cm, worst %+.4f m\n", drift_new, worst_new);
    CHECK(drift_old > 0);   // (today's way can leave a velocity: the lab's rise / sink)
    CHECK(drift_new == 0);  // (the game's epsilon: never)
    // the stop the way back ends with, alone: a body sinking 0.35 m/s (s291a) at our place, NM_SETTLE_N frames of objs_body_to there
    Body b = {8.35f, -0.35f, 0.5f, 0, 0};
    for (int i = 0; i < NM_SETTLE_N; i++) body_to(&b, 8.35f), step(&b);
    CHECK(fabsf(fabsf(b.v) - 0.35f) < 1e-3f && b.ignored >= NM_SETTLE_N / 2);  // (eps 0.5: the stops within it ignored: still 0.35 m/s at the let-go)
    b = (Body){8.35f, -0.35f, NBE_EPS_F, 0, 0};
    for (int i = 0; i < NM_SETTLE_N; i++) body_to(&b, 8.35f), step(&b);
    CHECK(fabsf(b.v) < 1e-3f && fabsf(b.y - 8.35f) < 1e-3f && b.taken >= 1);  // (FLT_EPSILON: back there and still)
}

int main(void) {
    test_key();
    test_setter_rule();
    test_elevator();
    printf("net_bodyeps_test: %d checks, %d failed: %s\n", runs, fails, fails ? "FAIL" : "PASS");
    return fails != 0;
}
