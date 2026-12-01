// host test for runtime/sora_net_movers_core.h (s290 labfix, netmovers: the end of a friend's stream). The pure parts only (no
// game, no socket, no exe): the scene-driven names left out, our place kept when his stream begins (once: a new stream on the way
// back keeps the first), the way back (ride / near / at once steps, never past our place, its body stopped there NM_SETTLE_N
// frames, then nothing more written), the wait while our Link stands where it goes back to, the give-up after NM_BACK_MS, and the
// lab's E3 case (his elevator ride stops in the middle: ours goes back to the bottom and stops there).
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/net_movers_test.c -o build_h/net_movers_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "sora_net_proto.h"
#include "sora_net_objs_core.h"
#include "sora_net_movers_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b) (fabs((double)(a) - (double)(b)) < 1e-3)

static void at(float m[12], float x, float y, float z) {
    memset(m, 0, sizeof(float) * 12);
    m[0] = m[5] = m[10] = 1, m[3] = x, m[7] = y, m[11] = z;
}
static float dist(const float a[12], const float b[12]) {
    float dx = a[3] - b[3], dy = a[7] - b[7], dz = a[11] - b[11];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void test_names(void) {
    // (1.9.0 ActorInfo: the shrine's entrance elevator + shutter, both kinds) left out; the rest of the movers stay
    CHECK(nm_scene_driven("DgnObj_EntranceElevator_A_01") && nm_scene_driven("DgnObj_EntranceElevatorSP"));
    CHECK(nm_scene_driven("DgnObj_EntranceShutter_A_01") && nm_scene_driven("DgnObj_EntranceShutterSP"));
    CHECK(nm_kind("DgnObj_EntranceElevator_A_01") && nm_kind("DgnObj_EntranceShutter_A_01"));  // (they were movers before s290)
    CHECK(!nm_scene_driven("DgnObj_RailLift_A_01") && !nm_scene_driven("DgnObj_MagneGear_A_01") && !nm_scene_driven("Obj_GerdoElevatorStep_A"));
    CHECK(!nm_scene_driven("RemainsWind_Barrier") && !nm_scene_driven("") && !nm_scene_driven(NULL) && !nm_scene_driven("DgnObj_Entranc"));
}

static void test_keep(void) {
    NmBack b;
    memset(&b, 0, sizeof b);
    float a[12], c[12];
    at(a, 4, 8.3f, 24), at(c, 4, 30, 24);
    nm_back_his(&b, a, true);  // (his stream begins: ours at the bottom kept)
    CHECK(b.have && !b.on && NEAR(b.own[7], 8.3f));
    CHECK(nm_back_start(&b, 1000) && b.on && b.since == 1000);  // (his over: back)
    nm_back_his(&b, c, true);  // (his again on the way back: the way back stops, our first place kept)
    CHECK(!b.on && b.have && NEAR(b.own[7], 8.3f));
    CHECK(nm_back_start(&b, 2000) && b.on && NEAR(b.own[7], 8.3f));
    memset(&b, 0, sizeof b);
    nm_back_his(&b, a, false);  // (our place unreadable: nothing kept, no way back: the glue stops it where it is)
    CHECK(!b.have && !nm_back_start(&b, 10) && !b.on);
    float out[12];
    CHECK(nm_back_step(&b, a, false, false, false, 20, out) == NMB_NONE);  // (not on its way back: nothing)
}

// the lab's E3 (s290 test 6): pc's elevator at the bottom (4.0 8.3 24.0), PC2's leave shown through its body up to 18 m, his
// records end there; pc's Link 12 m away on the shrine floor (near, not at it). Ours: back to the bottom in 0.2 m steps, never past
// it, then NM_SETTLE_N frames of objs_body_to to the bottom (velocity 0), then nothing written.
static void test_e3(void) {
    NmBack b;
    memset(&b, 0, sizeof b);
    float own[12], cur[12], out[12];
    at(own, 4, 8.3f, 24);
    nm_back_his(&b, own, true);
    at(cur, 4, 18.28f, 24);
    CHECK(nm_back_start(&b, 5000));
    float L[3] = {4, 8.3f, 12};
    int frames = 0, both = 0, body = 0, settle = 0, w;
    uint64_t now = 5000;
    float last_d = dist(cur, own);
    bool past = false, grew = false;
    while ((w = nm_back_step(&b, cur, nm_link_at(L, cur, false), nm_link_at(L, own, false), nm_link_near(L, cur, own), now, out)) != NMB_DONE && frames < 1000) {
        frames++, now += 16;
        if (w == NMB_BOTH) both++;
        if (w == NMB_BODY) body++;
        float d = dist(out, own);
        if (out[7] < own[7] - 1e-4f) past = true;
        if (d > last_d + 1e-4f) grew = true;
        if (d < 1e-4f) settle++;
        CHECK(dist(out, cur) <= NM_NEAR_STEP + 1e-4f);  // (never a jump: Link is 12 m off, within 30 m)
        memcpy(cur, out, sizeof cur), last_d = d;
    }
    CHECK(w == NMB_DONE && !b.on && !b.have);
    CHECK(!past && !grew && body == 0 && both == frames);  // (down only, body + matrix as his near moves)
    CHECK(frames == 49 + NM_SETTLE_N);  // (9.98 m: 49 steps of 0.2 m, the 50th reaches it = the 1st of NM_SETTLE_N there)
    CHECK(settle >= NM_SETTLE_N && NEAR(cur[7], 8.3f));
    CHECK(nm_back_step(&b, cur, false, false, true, now + 16, out) == NMB_NONE);  // (then nothing more written: ours)
    // the same far from our Link (> 30 m): there at once, then the settle
    memset(&b, 0, sizeof b);
    nm_back_his(&b, own, true);
    at(cur, 4, 53.28f, 24);
    nm_back_start(&b, 0);
    CHECK(nm_back_step(&b, cur, false, false, false, 16, out) == NMB_BOTH && NEAR(out[7], 8.3f));
    memcpy(cur, out, sizeof cur);
    int n = 1;
    while ((w = nm_back_step(&b, cur, false, false, false, 16 + 16 * n, out)) == NMB_BOTH) {
        n++;
        CHECK(NEAR(out[7], 8.3f));
    }
    CHECK(w == NMB_DONE && n == NM_SETTLE_N);
}

static void test_ride_wait_cap(void) {
    NmBack b;
    float own[12], cur[12], out[12];
    // our Link ON it (at it where it is): ride steps through its body only (5 cm a frame), it carries him back
    memset(&b, 0, sizeof b);
    at(own, 0, 0, 0), nm_back_his(&b, own, true), at(cur, 0, 3, 0), nm_back_start(&b, 0);
    CHECK(nm_back_step(&b, cur, true, false, true, 16, out) == NMB_BODY && NEAR(out[7], 3 - NM_RIDE_STEP));
    // our Link stands where it goes back to (under it): it waits, stopped where it is once (out = cur), then nothing
    memset(&b, 0, sizeof b);
    at(own, 4, 8.3f, 24), nm_back_his(&b, own, true), at(cur, 4, 20, 24), nm_back_start(&b, 0);
    CHECK(nm_back_step(&b, cur, false, true, true, 16, out) == NMB_HOLD && NEAR(out[7], 20) && b.waiting);
    CHECK(nm_back_step(&b, cur, false, true, true, 32, out) == NMB_NONE);
    CHECK(nm_back_step(&b, cur, false, true, true, 60000, out) == NMB_NONE && b.on);  // (waits as long as he stands there: no give-up)
    CHECK(nm_back_step(&b, cur, false, false, true, 60016, out) == NMB_BOTH && !b.waiting && NEAR(out[7], 20 - NM_NEAR_STEP));  // (he left)
    // its own logic keeps it away (each frame back where it was): given up after NM_BACK_MS, stopped where it is
    memset(&b, 0, sizeof b);
    at(own, 0, 0, 0), nm_back_his(&b, own, true), at(cur, 0, 10, 0), nm_back_start(&b, 100);
    int w = 0, k;
    uint64_t now = 100;
    for (; now <= 100 + NM_BACK_MS; now += 16) CHECK((w = nm_back_step(&b, cur, false, false, true, now, out)) == NMB_BOTH);
    CHECK(nm_back_step(&b, cur, false, false, true, now, out) == NMB_STOP && NEAR(out[7], 10) && !b.on && !b.have);
    // (s291 review 2) a menu / load of 20 s in the middle (no way-back frames): not counted, the give-up still comes after
    // NM_BACK_MS of way-back frames
    memset(&b, 0, sizeof b);
    at(own, 0, 0, 0), nm_back_his(&b, own, true), at(cur, 0, 10, 0), nm_back_start(&b, 100);
    for (now = 100; now <= 100 + NM_BACK_MS / 2; now += 16) CHECK(nm_back_step(&b, cur, false, false, true, now, out) == NMB_BOTH);
    now += 20000;
    CHECK(nm_back_step(&b, cur, false, false, true, now, out) == NMB_BOTH && b.on);  // (the first frame after the menu: on)
    for (now += 16; now <= 20100 + NM_BACK_MS; now += 16) CHECK((w = nm_back_step(&b, cur, false, false, true, now, out)) == NMB_BOTH);
    CHECK(nm_back_step(&b, cur, false, false, true, now + 16, out) == NMB_STOP && !b.on);
    // its own logic sends it away (a lift going up by itself, 3 cm a frame past our steps): let go after NM_AWAY_N frames, nothing written
    memset(&b, 0, sizeof b);
    at(own, 0, 0, 0), nm_back_his(&b, own, true), at(cur, 0, 5, 0), nm_back_start(&b, 0);
    for (k = 0; k < 100; k++) {
        w = nm_back_step(&b, cur, false, false, true, 16 * (k + 1), out);
        if (w != NMB_BOTH) break;
        cur[7] = out[7] + NM_NEAR_STEP + 0.03f;  // (our step down undone, and 3 cm more up: its own)
    }
    CHECK(w == NMB_OWN && k == NM_AWAY_N && !b.on && !b.have);
    CHECK(nm_back_step(&b, cur, false, false, true, 99999, out) == NMB_NONE);
    // a lag of a few frames (the physics step after our write; a velocity still on it) is not its own logic
    memset(&b, 0, sizeof b);
    at(own, 0, 0, 0), nm_back_his(&b, own, true), at(cur, 0, 5, 0), nm_back_start(&b, 0);
    for (k = 0; k < 200; k++) {
        w = nm_back_step(&b, cur, false, false, true, 16 * (k + 1), out);
        if (w != NMB_BOTH) break;
        if (k < NM_AWAY_N - 2) cur[7] += 0.05f;  // (still rising a little, the first frames)
        else memcpy(cur, out, sizeof cur);
    }
    CHECK(w == NMB_DONE && NEAR(cur[7], 0));
    CHECK(nm_back_off(own, own) < 1e-3f && NEAR(nm_back_off(cur, own), 0));
    // a turn back too (a gear his moves turned): at most NM_NEAR_RAD a frame, then there
    memset(&b, 0, sizeof b);
    at(own, 0, 0, 0), nm_back_his(&b, own, true);
    at(cur, 0, 0, 0);
    float a = 0.3f;  // (0.3 rad about y)
    cur[0] = cosf(a), cur[2] = sinf(a), cur[8] = -sinf(a), cur[10] = cosf(a);
    nm_back_start(&b, 0);
    k = 0;
    while ((w = nm_back_step(&b, cur, false, false, true, 16 * (k + 1), out)) == NMB_BOTH && k < 100) memcpy(cur, out, sizeof cur), k++;
    CHECK(w == NMB_DONE && NEAR(cur[0], 1) && NEAR(cur[2], 0) && k >= 6 + NM_SETTLE_N - 1 && k <= 7 + NM_SETTLE_N);
}

// (s309 elev) netmoverelev 2: an entrance elevator whose way back would wait for our Link on its pad is put back at once under him
static void test_snap_names(void) {
    CHECK(nm_snap_back("DgnObj_EntranceElevator_A_01") && nm_snap_back("DgnObj_EntranceElevatorSP"));
    CHECK(!nm_snap_back("DgnObj_EntranceShutter_A_01") && !nm_snap_back("DgnObj_EntranceShutterSP"));  // (a shutter still waits)
    CHECK(!nm_snap_back("DgnObj_RailLift_A_01") && !nm_snap_back("Obj_GerdoElevatorStep_A") && !nm_snap_back("") && !nm_snap_back(NULL));
    CHECK(!nm_snap_back("DgnObj_EntranceElevato"));
    for (int k = -1; k <= 5; k++) CHECK(nm_back_snap_on(k, "DgnObj_EntranceElevator_A_01") == (k == 2));  // (only the key value 2)
    CHECK(!nm_back_snap_on(2, "DgnObj_EntranceShutter_A_01") && !nm_back_snap_on(2, "DgnObj_RailLift_A_01") && !nm_back_snap_on(2, NULL));
}

// one way back driven to the end with the real "at" / "near" rules; L = our Link (stays put). -> frames before the end (or max)
static int run_back(NmBack *b, float cur[12], const float own[12], const float L[3], bool snap, uint64_t *now, int max, int *last_w,
                    float *max_jump) {
    int k = 0, w = NMB_NONE;
    float out[12];
    *max_jump = 0;
    for (; k < max; k++) {
        *now += 16;
        w = nm_back_step2(b, cur, nm_link_at(L, cur, false), nm_link_at(L, own, false), nm_link_near(L, cur, own), snap, *now, out);
        if (w == NMB_DONE || w == NMB_STOP || w == NMB_OWN) break;
        if (w == NMB_BOTH || w == NMB_BODY || w == NMB_HOLD) {
            float j = dist(out, cur);
            if (j > *max_jump) *max_jump = j;
            memcpy(cur, out, sizeof(float) * 12);
        }
    }
    *last_w = w;
    return k;
}

static void test_snap(void) {
    NmBack b;
    float own[12], cur[12], out[12], jump;
    uint64_t now;
    int w, k;
    at(own, 4, 8.35f, 24);  // (Dungeon027's elevator at the bottom, s293 u2lab pc_u1.log)
    // (1) s291a (d): our elevator 32.8 m under its place, our Link on its pad (4.0 8.3 22.5). Today (snap off): it waits, stopped
    // once, then nothing for 60 s: no platform under him, no "Examine"
    float Lpad[3] = {4, 8.3f, 22.5f};
    memset(&b, 0, sizeof b), nm_back_his(&b, own, true), at(cur, 4, -24.5f, 24), now = 1000, nm_back_start(&b, now);
    k = run_back(&b, cur, own, Lpad, false, &now, 3750, &w, &jump);  // (60 s)
    CHECK(k == 3750 && b.on && b.waiting && NEAR(cur[7], -24.5f) && !b.snapped);
    CHECK(b.since == now);  // (the wait resets its clock each frame: it never gives up)
    // the same with snap: put back there at once (1 frame), then NM_SETTLE_N frames at its place, ours again
    memset(&b, 0, sizeof b), nm_back_his(&b, own, true), at(cur, 4, -24.5f, 24), now = 1000, nm_back_start(&b, now);
    CHECK(nm_back_step2(&b, cur, false, true, true, true, now + 16, out) == NMB_BOTH && b.snapped && !b.waiting);
    CHECK(dist(out, own) < 1e-4f);
    memcpy(cur, out, sizeof cur), now += 16;
    k = run_back(&b, cur, own, Lpad, true, &now, 100, &w, &jump);
    CHECK(w == NMB_DONE && k == NM_SETTLE_N - 1 && !b.on && !b.have && dist(cur, own) < 1e-4f && jump < 1e-4f);
    // (2) the friend's LEAVE seen from the floor, then our Link runs onto the pad while it is still up (his last record: 17.8, the
    // top; 9.5 m over Link = not "at it"). Today: waits there for good. snap: at its place in 1 frame + NM_SETTLE_N, never a wait
    memset(&b, 0, sizeof b), nm_back_his(&b, own, true), at(cur, 4, 17.8f, 24), now = 5000, nm_back_start(&b, now);
    float Lon[3] = {4, 8.3f, 22.9f};
    CHECK(!nm_link_at(Lon, cur, false) && nm_link_at(Lon, own, false));
    k = run_back(&b, cur, own, Lon, false, &now, 2000, &w, &jump);
    CHECK(k == 2000 && b.waiting && NEAR(cur[7], 17.8f));
    memset(&b, 0, sizeof b), nm_back_his(&b, own, true), at(cur, 4, 17.8f, 24), now = 5000, nm_back_start(&b, now);
    k = run_back(&b, cur, own, Lon, true, &now, 2000, &w, &jump);
    CHECK(w == NMB_DONE && k == NM_SETTLE_N && b.snapped && dist(cur, own) < 1e-4f && NEAR(jump, 9.45f));
    // (3) snap on, our Link NOT on the pad (12 m off on the floor, the s290 E3 spot): exactly the near steps as without it
    float Lfloor[3] = {4, 8.3f, 12};
    NmBack b2;
    float cur2[12];
    uint64_t now2;
    int w2, k2;
    memset(&b, 0, sizeof b), nm_back_his(&b, own, true), at(cur, 4, 18.28f, 24), now = 5000, nm_back_start(&b, now);
    memcpy(&b2, &b, sizeof b), memcpy(cur2, cur, sizeof cur), now2 = now;
    k = run_back(&b, cur, own, Lfloor, true, &now, 1000, &w, &jump);
    k2 = run_back(&b2, cur2, own, Lfloor, false, &now2, 1000, &w2, &jump);
    CHECK(k == k2 && w == w2 && w == NMB_DONE && !b.snapped && !memcmp(cur, cur2, sizeof cur) && k == 49 + NM_SETTLE_N);
    // (4) our Link ON it where it is (it sank 1 m, he went down with it): the ride steps carry him up as before, no snap
    float Lride[3] = {4, 7.3f, 23};
    memset(&b, 0, sizeof b), nm_back_his(&b, own, true), at(cur, 4, 7.35f, 24), now = 0, nm_back_start(&b, now);
    CHECK(nm_link_at(Lride, cur, false) && nm_link_at(Lride, own, false));
    CHECK(nm_back_step2(&b, cur, true, true, true, true, 16, out) == NMB_BODY && NEAR(out[7], 7.35f + NM_RIDE_STEP) && !b.snapped);
    // (5) snap but the game does not take it (each frame it is back up): it ends after NM_SETTLE_N + 1 tries, not a wait for good
    memset(&b, 0, sizeof b), nm_back_his(&b, own, true), at(cur, 4, 17.8f, 24), nm_back_start(&b, 0);
    for (k = 0; k < 100; k++)
        if ((w = nm_back_step2(&b, cur, false, true, true, true, 16 * (k + 1), out)) != NMB_BOTH) break;
    CHECK(w == NMB_DONE && k == NM_SETTLE_N && !b.on);
    // (6) a wait from before (key 1), then the key goes 2 with Link still on the pad: put back the next frame
    memset(&b, 0, sizeof b), nm_back_his(&b, own, true), at(cur, 4, 17.8f, 24), nm_back_start(&b, 0);
    CHECK(nm_back_step2(&b, cur, false, true, true, false, 16, out) == NMB_HOLD && b.waiting);
    CHECK(nm_back_step2(&b, cur, false, true, true, false, 32, out) == NMB_NONE);
    CHECK(nm_back_step2(&b, cur, false, true, true, true, 48, out) == NMB_BOTH && !b.waiting && b.snapped && dist(out, own) < 1e-4f);
    // (7) a new way back clears snapped
    CHECK(nm_back_start(&b, 100) == b.have);
    CHECK(!b.snapped);
}

// (s309 elev) the s308 nm_back_step, copied verbatim (sora-a41 5c15b138), to prove snap off = the old way back
static int old_back_step(NmBack *b, const float cur[12], bool at_cur, bool at_own, bool nearby, uint64_t now, float out[12]) {
    if (!b->on) return NMB_NONE;
    if (b->last && now > b->last && now - b->last > NM_GAP_MS) b->since += now - b->last;  // (s291) menu time is not way-back time
    b->last = now;
    if (at_own && !at_cur) {
        b->since = now, b->settle = b->away = 0, b->off_was = -1;
        if (b->waiting) return NMB_NONE;
        b->waiting = true;
        memcpy(out, cur, sizeof(float) * 12);
        return NMB_HOLD;
    }
    b->waiting = false;
    float off = nm_back_off(cur, b->own);
    b->away = b->off_was >= 0 && off > b->off_was + NM_AWAY_M ? b->away + 1 : 0, b->off_was = off;
    if (b->away >= NM_AWAY_N) {
        b->on = b->have = false;
        return NMB_OWN;
    }
    if (now - b->since > NM_BACK_MS) {
        memcpy(out, cur, sizeof(float) * 12);
        b->on = b->have = false;
        return NMB_STOP;
    }
    bool held;
    if (at_cur) held = nm_step(cur, b->own, NM_RIDE_STEP, NM_RIDE_RAD, out);
    else if (nearby) held = nm_step(cur, b->own, NM_NEAR_STEP, NM_NEAR_RAD, out);
    else memcpy(out, b->own, sizeof(float) * 12), held = false;
    if (held) b->settle = 0;
    else if (++b->settle > NM_SETTLE_N) {
        b->on = b->have = false;
        return NMB_DONE;
    }
    return at_cur ? NMB_BODY : NMB_BOTH;
}

static uint32_t rnd16(uint32_t *s) { *s = *s * 1103515245u + 12345u; return (*s >> 8) & 0xffff; }
// (s309 elev) snap off (the key 0 / 1 path, and nm_back_step) = the s308 way back: random states and Link flags, the old copy and
// nm_back_step2(snap false) on copies of the same state, every frame compared (return, state, out)
static void test_snap_off_same(void) {
    uint32_t s = 12345;
#define RND() rnd16(&s)
    int same = 0, frames = 0;
    for (int i = 0; i < 4000; i++) {
        NmBack a, c;
        float own[12], cur[12], oa[12], oc[12];
        float ox = (float)(RND() % 20) - 10, oy = (float)(RND() % 20) - 10, oz = (float)(RND() % 20) - 10;
        at(own, ox, oy, oz);
        float cx = (float)(RND() % 400) / 10 - 20, cy = (float)(RND() % 400) / 10 - 20;
        at(cur, own[3] + cx, own[7] + cy, own[11]);
        memset(&a, 0, sizeof a), nm_back_his(&a, own, true);
        uint64_t now = RND();
        nm_back_start(&a, now);
        for (int f = 0; f < 30; f++) {
            bool ac = RND() & 1;
            bool ao = RND() & 1;
            bool nb = RND() & 1;
            uint64_t t = now + 16 * (f + 1) + (RND() % 50 == 0 ? 400 : 0);
            memcpy(&c, &a, sizeof a);
            memset(oa, 0, sizeof oa), memset(oc, 0, sizeof oc);
            float od[12] = {0};
            NmBack d;
            memcpy(&d, &a, sizeof a);
            int wa = old_back_step(&a, cur, ac, ao, nb, t, oa), wc = nm_back_step2(&c, cur, ac, ao, nb, false, t, oc);
            int wd = nm_back_step(&d, cur, ac, ao, nb, t, od);
            frames++;
            same += wa == wc && wa == wd && !memcmp(&a, &c, sizeof a) && !memcmp(&a, &d, sizeof a) && !memcmp(oa, oc, sizeof oa) && !memcmp(oa, od, sizeof oa);
            if (wa == NMB_BOTH || wa == NMB_BODY) memcpy(cur, oa, sizeof cur);
            if (!a.on) break;
        }
    }
#undef RND
    CHECK(frames > 4000 && same == frames);
    printf("  snap off = nm_back_step: %d of %d frames identical\n", same, frames);
}

int main(void) {
    test_names();
    test_keep();
    test_e3();
    test_ride_wait_cap();
    test_snap_names();
    test_snap();
    test_snap_off_same();
    printf("net_movers_test: %d checks, %d failed: %s\n", runs, fails, fails ? "FAIL" : "PASS");
    return fails != 0;
}
