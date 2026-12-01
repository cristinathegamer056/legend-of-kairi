// host test for runtime/sora_slamguard_core.h (s293 slamfix, live magslamguard): when the guard is on (key, a slam hit on us
// < SG_WIN_MS ago, our Link ragdolled), the nearness of a followed object's way to our Link's chest, the hold / follow-again /
// give-up machine, and the s292g take 1 launch replayed with its logged places (pc_s292g.log 9105-9179, copy2_s292g.log 10557-10581).
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/slamguard_test.c -o build_h/slamguard_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "sora_magslam_core.h"
#include "sora_slamguard_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define REACH (MS_R_DEF * 0.01f)  // (magslamr's default: 1.1 m)

static void on_tests(void) {
    CHECK(!sg_on(false, 1000, 1100, 0) && !sg_on(false, 1000, 1100, 1) && !sg_on(false, 0, 5, 2));  // (key 0: never)
    CHECK(!sg_on(true, 0, 5000, 0));                                                                 // (no hit, standing)
    CHECK(sg_on(true, 1000, 1000, 0) && sg_on(true, 1000, 1000 + SG_WIN_MS - 1, 0));                // (the window)
    CHECK(!sg_on(true, 1000, 1000 + SG_WIN_MS, 0) && !sg_on(true, 1000, 999, 0));                   // (over / a clock before it)
    CHECK(sg_on(true, 0, 5000, 1) && sg_on(true, 0, 5000, 2) && !sg_on(true, 0, 5000, -1));        // (ragdolled / dead; -1 = no Link)
    CHECK(sg_on(true, 1000, 90000, 1));                                                              // (ragdolled long after a hit)
}

static void near_tests(void) {
    float L[3] = {0, 0, 0}, far[3] = {10, 0, 0};
    float R = REACH + SG_MARGIN;  // 3.1 m from the chest (0, 0.9, 0)
    float a[3] = {R - 0.05f, SG_CHEST_Y, 0}, b[3] = {R + 0.05f, SG_CHEST_Y, 0};
    CHECK(sg_near(L, a, NULL, REACH) && !sg_near(L, b, NULL, REACH));          // (its place only: the edge)
    CHECK(sg_near(L, b, a, REACH) && sg_near(L, far, a, REACH));               // (his place near us: near)
    CHECK(!sg_near(L, b, far, REACH) && !sg_near(L, far, far, REACH));         // (both away on one side)
    float l[3] = {-10, SG_CHEST_Y, 0.5f}, r[3] = {10, SG_CHEST_Y, 0.5f};
    CHECK(sg_near(L, l, r, REACH));                                            // (its way this frame crosses us: a 20 m jump through Link)
    float hi1[3] = {-10, 10, 0}, hi2[3] = {10, 10, 0};
    CHECK(!sg_near(L, hi1, hi2, REACH));                                       // (well over us: 9 m over the chest)
    float above[3] = {0, SG_CHEST_Y + R - 0.05f, 0}, below[3] = {0, SG_CHEST_Y - R - 0.05f, 0};
    CHECK(sg_near(L, above, NULL, REACH) && !sg_near(L, below, NULL, REACH));  // (the chest is the centre, not the feet)
    float nan3[3] = {NAN, 0, 0}, inf3[3] = {0, INFINITY, 0};
    CHECK(!sg_near(nan3, a, NULL, REACH) && !sg_near(L, nan3, NULL, REACH) && !sg_near(L, inf3, a, REACH));
    CHECK(sg_near(L, a, nan3, REACH) && !sg_near(L, b, nan3, REACH));          // (his place not finite = its own place only)
    CHECK(sg_near(L, (float[3]){0.5f, 1.0f, 0}, NULL, 0) && sg_near(L, (float[3]){SG_MARGIN - 0.05f, SG_CHEST_Y, 0}, NULL, -5));  // (reach <= 0: the margin)
    CHECK(sg_near(L, a, a, REACH));                                            // (no way: a point)
}

static void step_tests(void) {
    SgObj g;
    memset(&g, 0, sizeof g);
    CHECK(sg_step(&g, false, false, 100) == SG_FOLLOW && sg_step(&g, true, false, 100) == SG_FOLLOW && sg_step(&g, false, true, 100) == SG_FOLLOW);
    CHECK(g.since == 0 && g.frames == 0);
    CHECK(sg_step(&g, true, true, 1000) == SG_START && g.since == 1000 && g.frames == 1);
    for (int f = 1; f < 10; f++) CHECK(sg_step(&g, true, true, 1000 + 16 * (uint64_t)f) == SG_HOLD);
    CHECK(g.frames == 10);
    CHECK(sg_step(&g, true, false, 1200) == SG_END && g.frames == 10 && g.since == 0);  // (clear of it: the line has the frames)
    CHECK(sg_step(&g, true, false, 1216) == SG_FOLLOW && g.frames == 0);
    CHECK(sg_step(&g, true, true, 2000) == SG_START);
    CHECK(sg_step(&g, false, true, 2016) == SG_END);                                     // (the guard is over)
    CHECK(sg_holds(SG_START) && sg_holds(SG_HOLD) && !sg_holds(SG_FOLLOW) && !sg_holds(SG_END) && !sg_holds(SG_GIVEUP));
    // the cap: a Link lying dead by it (ragdoll 2) for ever: held SG_MAX_MS, then followed, no new hold until he is clear / up
    memset(&g, 0, sizeof g);
    CHECK(sg_step(&g, true, true, 0) == SG_START && g.since == 1);  // (now 0: since 1, still held)
    int held = 0, gave = 0, after = 0;
    for (uint64_t t = 16; t < 20000; t += 16) {
        int d = sg_step(&g, true, true, t);
        if (sg_holds(d)) held++;
        if (d == SG_GIVEUP) gave++;
        if (gave && d == SG_FOLLOW) after++;
        CHECK(!(gave && sg_holds(d)));
    }
    CHECK(gave == 1 && held > 400 && held < 520 && after > 700);
    CHECK(sg_step(&g, true, false, 20000) == SG_FOLLOW && !g.gave_up);  // (clear of it: reset, no END line after a give-up)
    CHECK(sg_step(&g, true, true, 20016) == SG_START);                  // (a new go)
}

// The s292g take 1 launch, with its logged places. copy2's rock (his place) came to rest at -700.9 173.1 1548.8 ("at rest here",
// copy2 10581), pc's Link stood at -700.76 171.87 1549.57 when the slam hit came (pc 9116), pc's copy sat on him (up to 0.85 m
// over his place, pc 9168). objs_body_to sets the keyframe velocity (target - ours) / dt (s292 coopfix, VERIFIED): a target
// inside our Link is never reached, so every frame it got the whole gap. With the guard, the target is the place it had when the
// hold began: the drive is 0 from then on, until our Link (ragdoll path pc 9143-9160) is 3.1 m clear of the rock's way.
static void replay_s292g(void) {
    const float dt = 1.0f / 30;  // (GUESS: one physics step; any dt gives the same zero below)
    float his[3] = {-700.9f, 173.1f, 1548.8f}, ours[3] = {-700.9f, 173.95f, 1548.8f};
    float link_at_hit[3] = {-700.76f, 171.87f, 1549.57f};
    // the slam hit arrives (du_take_hit: ms_guard_hit), ragdoll 2 frames later
    uint64_t hit = 28780187;
    SgObj g;
    memset(&g, 0, sizeof g);
    bool on = sg_on(true, hit, hit, 0), close_by = sg_near(link_at_hit, ours, his, REACH);
    CHECK(on && close_by && sg_step(&g, on, close_by, hit) == SG_START);
    float hold_m[3] = {ours[0], ours[1], ours[2]};
    // before (key 0): the drive into our Link = the gap / dt every frame (the rock's 0.85 m over his place, which is in Link)
    float gap = sqrtf((his[0] - ours[0]) * (his[0] - ours[0]) + (his[1] - ours[1]) * (his[1] - ours[1]) + (his[2] - ours[2]) * (his[2] - ours[2]));
    CHECK(gap / dt > 20.0f);  // (25 m/s at 30 Hz; pc measured up to 0.794 m in one frame)
    // the guard: drive toward hold_m (its place at the hold) = 0 while it stays. The ragdoll's path: entries 0, 4-7 are pc's logged
    // places (9116, the state line after it, 9143, 9160, the state line at the forfeit); 1-3 are made up between them (a knock-down
    // flies ~6 m/s: the 2 earlier crate knock-downs), with the logged times / ragdoll states
    struct { float p[3]; int rag; uint64_t t; } path[] = {
        {{-700.76f, 171.87f, 1549.57f}, 0, 28780187 + 16}, {{-700.76f, 171.90f, 1549.60f}, 1, 28780187 + 33},
        {{-701.5f, 172.8f, 1551.0f}, 1, 28780187 + 200}, {{-702.6f, 172.5f, 1552.4f}, 1, 28780187 + 400},
        {{-715.1f, 172.6f, 1572.6f}, 1, 28780187 + 1000}, {{-720.012f, 171.688f, 1580.434f}, 1, 28781359},
        {{-731.724f, 172.286f, 1597.139f}, 1, 28782546}, {{-733.4f, 172.2f, 1599.3f}, 0, 28783200}};
    int n = (int)(sizeof path / sizeof path[0]), first_follow = -1;
    for (int i = 0; i < n; i++) {
        on = sg_on(true, hit, path[i].t, path[i].rag), close_by = sg_near(path[i].p, hold_m, his, REACH);
        int d = sg_step(&g, on, close_by, path[i].t);
        if (!sg_holds(d) && first_follow < 0) first_follow = i;
        if (sg_holds(d)) {  // (held: its target is hold_m, where it is: velocity 0, no shove)
            float v = sqrtf((hold_m[0] - ours[0]) * (hold_m[0] - ours[0]) + (hold_m[1] - ours[1]) * (hold_m[1] - ours[1])) / dt;
            CHECK(v == 0.0f);
        }
    }
    CHECK(first_follow == 3);  // (held while our Link is within 3.1 m of the rock's way: the first ~0.4 s; then followed again, 5 m clear)
    // the same take with the key 0: never held (today's calls)
    SgObj o;
    memset(&o, 0, sizeof o);
    for (int i = 0; i < n; i++) CHECK(!sg_holds(sg_step(&o, sg_on(false, hit, path[i].t, path[i].rag), sg_near(path[i].p, hold_m, his, REACH), path[i].t)));
    // the breakable crate's knock-downs (pc 5056 / 6200) had no object followed through its body: nothing to hold (the glue never asks)
}

int main(void) {
    on_tests();
    near_tests();
    step_tests();
    replay_s292g();
    printf("slamguard_test: %d / %d checks pass\n", runs - fails, runs);
    return fails ? 1 : 0;
}
