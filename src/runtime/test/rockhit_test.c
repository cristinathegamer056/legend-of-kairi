// host test for runtime/sora_rockhit_core.h (s300 rockhit, magslamrock): which friend's objects are protected and for how long
// (held, the NO_HELD_MS tail, rest here, the 10 s cap), the list pick (newest first, at most RH_PUB_N), the seqlock list the hook
// reads (also with a writer thread hammering it), the hook's decision (stale list, not our Link, unknown source, on the list),
// the hook's record ring (order, lapping, a writer mid-record) and the log's once-a-second source line.
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/rockhit_test.c -o build_h/rockhit_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <pthread.h>
#include "sora_rockhit_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define HELD 4000  // NO_HELD_MS

static void ent_tests(void) {
    RhEnt e;
    rh_ent_init(&e, 0x73d193e2u, 0x7100001000ull, 0x7100002000ull, 77, 2, "FldObj_PushRockIron_A_M_01");
    CHECK(e.used && !e.on && e.v < 0 && !strcmp(e.name, "FldObj_PushRockIron_A_M_01"));
    CHECK(!rh_ent_protect(&e, 1000));  // (no HELD record yet)
    // his HELD records at 20 Hz from t = 10000 to 12000 (his_until = record + 4 s), the object hangs still in the air
    float p[3] = {0, 20, 0};
    for (uint64_t t = 10000; t <= 12000; t += 50) {
        rh_ent_held(&e, t + HELD, HELD);
        rh_ent_move(&e, t, p);
        CHECK(rh_ent_protect(&e, t));
    }
    CHECK(e.last_held == 12000 && e.his_until == 16000);
    CHECK(rh_ent_rested(&e, 12000));  // (still for 2 s: "rested", but his hold keeps it on)
    rh_ent_held(&e, 15000, HELD);     // (an older his_until never moves it back)
    CHECK(e.his_until == 16000 && e.last_held == 12000);
    rh_ent_held(&e, 0, HELD);         // (we took it: his_until 0 = no change here)
    CHECK(e.his_until == 16000);
    // let go at 12000: it falls 20 m in ~2 s, then lies still from 14000
    float y = 20, v = 0;
    uint64_t t = 12016;
    for (; y > 0; t += 16) {
        v += 9.8f * 0.016f, y -= v * 0.016f;
        if (y < 0) y = 0;
        p[1] = y;
        rh_ent_move(&e, t, p);
        CHECK(rh_ent_protect(&e, t));
        CHECK(e.v < RH_REST_V || !rh_ent_rested(&e, t));  // (its first 3 frames are still slow: the hang's rest clock runs on, his_until covers it)
        if (t > 12100) CHECK(!rh_ent_rested(&e, t));
    }
    uint64_t land = t;
    for (; t < land + 3000; t += 16) {
        rh_ent_move(&e, t, p);
        CHECK(rh_ent_protect(&e, t) == (t < 16000 || !rh_ent_rested(&e, t)));
    }
    CHECK(rh_ent_rested(&e, land + 600));
    // rests before his_until (16000): still on until 16000, off after
    CHECK(land + 600 < 16000 && rh_ent_protect(&e, 15999) && !rh_ent_protect(&e, 16000));
    // a boulder that keeps rolling after his 4 s: on until it rests, at most 10 s after his last HELD record
    RhEnt r;
    rh_ent_init(&r, 1, 0x7100003000ull, 0x7100004000ull, 5, 1, "Rock");
    rh_ent_held(&r, 20000 + HELD, HELD);
    float q[3] = {0, 0, 0};
    for (uint64_t u = 20000; u < 31000; u += 20) {
        q[0] += 0.05f;  // (2.5 m/s)
        rh_ent_move(&r, u, q);
        CHECK(rh_ent_protect(&r, u) == (u < 30000));
    }
    // a rest of only 0.4 s does not count; a NaN place stops the rest clock
    RhEnt s;
    rh_ent_init(&s, 2, 0x7100005000ull, 0x7100006000ull, 6, 1, "Crate");
    rh_ent_held(&s, 40000 + HELD, HELD);
    float c[3] = {0, 0, 0};
    uint64_t u = 44000;
    rh_ent_move(&s, u, c);
    for (u += 20; u < 44400; u += 20) rh_ent_move(&s, u, c);
    CHECK(!rh_ent_rested(&s, u) && rh_ent_protect(&s, u));
    float bad[3] = {NAN, 0, 0};
    rh_ent_move(&s, u, bad);
    CHECK(s.slow_since == 0 && s.v < 0);
    rh_ent_move(&s, u + 20, c);  // (two samples in one ms keep the first: u + 20 vs the last good one)
    CHECK(!rh_ent_rested(&s, u + 20));
    // rh_held_recent: a new row only for a HELD record within 10 s
    CHECK(rh_held_recent(50000 + HELD, HELD, 59999) && !rh_held_recent(50000 + HELD, HELD, 60000) && !rh_held_recent(0, HELD, 1));
    // the burst: one hit per second of blocks
    RhEnt b;
    rh_ent_init(&b, 3, 1, 2, 3, 0, NULL);
    CHECK(rh_ent_block(&b, 1000) && !rh_ent_block(&b, 1016) && !rh_ent_block(&b, 1900) && !rh_ent_block(&b, 2800));
    CHECK(rh_ent_block(&b, 3900) && b.blocks == 5 && b.hits == 2);
    CHECK(b.name[0] == 0);
    // a long name is cut, not overrun
    RhEnt l;
    rh_ent_init(&l, 4, 1, 2, 3, 0, "Obj_A_very_long_actor_name_that_goes_on_and_on_and_on");
    CHECK(strlen(l.name) == sizeof l.name - 1);
}

static void table_tests(void) {
    RhEnt t[RH_TRK_N];
    memset(t, 0, sizeof t);
    CHECK(rh_ent_find(t, RH_TRK_N, 1, 2, 3) < 0 && rh_ent_slot(t, RH_TRK_N) == 0);
    for (int i = 0; i < RH_TRK_N; i++) rh_ent_init(&t[i], 100 + i, 0x7100000000ull + i, 0x7200000000ull + i, i, 1, "x"), t[i].last_held = 1000 + i, t[i].on = true;
    CHECK(rh_ent_find(t, RH_TRK_N, 105, 0x7200000005ull, 5) == 5);
    CHECK(rh_ent_find(t, RH_TRK_N, 105, 0x7200000005ull, 6) < 0);  // (same HashId, another id: another object)
    CHECK(rh_ent_slot(t, RH_TRK_N) < 0);                              // (all protected: no row)
    t[7].on = false, t[3].on = false;
    CHECK(rh_ent_slot(t, RH_TRK_N) == 3);                             // (the off row with the oldest HELD)
    // pick: newest first, at most RH_PUB_N, only the on ones
    int idx[RH_PUB_N];
    int n = rh_pick(t, RH_TRK_N, idx, RH_PUB_N);
    CHECK(n == RH_PUB_N);
    CHECK(idx[0] == 23 && idx[1] == 22 && idx[7] == 16);
    for (int i = 0; i < n; i++) CHECK(t[idx[i]].on);
    for (int i = 1; i < n; i++) CHECK(t[idx[i - 1]].last_held >= t[idx[i]].last_held);
    // fewer than RH_PUB_N on, in a shuffled order
    RhEnt v[5];
    memset(v, 0, sizeof v);
    uint64_t lh[5] = {500, 900, 100, 700, 300};
    for (int i = 0; i < 5; i++) rh_ent_init(&v[i], i + 1, 1, 10 + i, i, 0, "y"), v[i].last_held = lh[i], v[i].on = i != 3;
    n = rh_pick(v, 5, idx, RH_PUB_N);
    CHECK(n == 4 && idx[0] == 1 && idx[1] == 0 && idx[2] == 4 && idx[3] == 2);
    // max 2 of those: the two newest
    n = rh_pick(v, 5, idx, 2);
    CHECK(n == 2 && idx[0] == 1 && idx[1] == 0);
}

static void judge_tests(void) {
    RhPub p;
    memset(&p, 0, sizeof p);
    RhSnap s, r;
    memset(&s, 0, sizeof s);
    CHECK(rh_pub_read(&p, &r) && rh_judge(&r, 100, 0x7100000010ull, 0x7200000020ull, 9) == RHJ_STALE);  // (never written)
    s.frame = 100, s.link = 0x7100000010ull, s.n = 2;
    s.unit[0] = 0x7200000020ull, s.id[0] = 9, s.row[0] = 4;
    s.unit[1] = 0x7200000030ull, s.id[1] = 11, s.row[1] = 7;
    rh_pub_write(&p, &s);
    CHECK((p.seq & 1) == 0 && p.seq == 2);
    CHECK(rh_pub_read(&p, &r) && !memcmp(&r, &s, sizeof s));
    CHECK(rh_judge(&r, 100, 0x7100000010ull, 0x7200000020ull, 9) == 0);
    CHECK(rh_judge(&r, 103, 0x7100000010ull, 0x7200000030ull, 11) == 1);              // (3 frames old: still fresh)
    CHECK(rh_judge(&r, 104, 0x7100000010ull, 0x7200000030ull, 11) == RHJ_STALE);      // (4: stale)
    CHECK(rh_judge(&r, 99, 0x7100000010ull, 0x7200000030ull, 11) == RHJ_STALE);       // (a frame id from before a reboot)
    CHECK(rh_judge(&r, 101, 0x7100000099ull, 0x7200000020ull, 9) == RHJ_NOT_LINK);    // (another actor's damage manager)
    CHECK(rh_judge(&r, 101, 0x7100000010ull, 0, 0) == RHJ_NO_SRC);
    CHECK(rh_judge(&r, 101, 0x7100000010ull, 0x7200000020ull, 10) == RHJ_OTHER);      // (the unit was reused by another actor: id differs)
    CHECK(rh_judge(&r, 101, 0x7100000010ull, 0x7200000040ull, 9) == RHJ_OTHER);
    s.n = 0, s.frame = 200;
    rh_pub_write(&p, &s);
    CHECK(rh_pub_read(&p, &r) && rh_judge(&r, 200, 0x7100000010ull, 0x7200000020ull, 9) == RHJ_OTHER);  // (an empty list)
    s.n = 200;  // (a bad count never reads past the list)
    rh_pub_write(&p, &s);
    CHECK(rh_pub_read(&p, &r) && rh_judge(&r, 200, 0x7100000010ull, 0x7200000099ull, 9) == RHJ_OTHER);
    RhSnap z;
    memset(&z, 0, sizeof z);
    rh_pub_write(&p, &z);  // (rh_list_clear: frame 0 = stale)
    CHECK(rh_pub_read(&p, &r) && rh_judge(&r, 200, 0x7100000010ull, 0x7200000020ull, 9) == RHJ_STALE);
    // a write running (odd seq) every try: the read gives up, the caller passes the hit through
    p.seq = 7;
    CHECK(!rh_pub_read(&p, &r));
}

// the seqlock under a writer thread: every snapshot read is one the writer wrote whole (unit[i] = frame * 16 + i, id[i] = frame)
static RhPub g_p;
static volatile int g_stop;
static void *writer(void *u) {
    (void)u;
    RhSnap s;
    memset(&s, 0, sizeof s);
    for (uint64_t f = 1; !g_stop; f++) {
        s.frame = f, s.link = f ^ 0x5555, s.n = RH_PUB_N;
        for (int i = 0; i < RH_PUB_N; i++) s.unit[i] = f * 16 + i, s.id[i] = (uint32_t)f, s.row[i] = (uint8_t)(f + i);
        rh_pub_write(&g_p, &s);
    }
    return NULL;
}
static void seqlock_thread_test(void) {
    pthread_t th;
    memset(&g_p, 0, sizeof g_p);
    g_stop = 0;
    pthread_create(&th, NULL, writer, NULL);
    long good = 0, torn = 0, busy = 0;
    for (int k = 0; k < 400000; k++) {
        RhSnap r;
        if (!rh_pub_read(&g_p, &r)) { busy++; continue; }
        if (!r.frame) continue;
        bool ok = r.link == (r.frame ^ 0x5555) && r.n == RH_PUB_N;
        for (int i = 0; i < RH_PUB_N; i++) ok = ok && r.unit[i] == r.frame * 16 + i && r.id[i] == (uint32_t)r.frame && r.row[i] == (uint8_t)(r.frame + i);
        if (ok) good++;
        else torn++;
    }
    g_stop = 1;
    pthread_join(th, NULL);
    printf("  seqlock: %ld whole reads, %ld torn, %ld gave up (writer busy)\n", good, torn, busy);
    CHECK(torn == 0 && good > 0);
}

static void ring_tests(void) {
    static RhRing g;
    memset(&g, 0, sizeof g);
    uint32_t rd = 0, lost = 0;
    RhRec o;
    CHECK(!rh_ring_get(&g, &rd, &o, &lost));
    for (int i = 0; i < 5; i++) {
        RhRec r = {.unit = 0x7200000000ull + i, .frame = 100 + i, .id = i, .why = (int8_t)(i == 2 ? 0 : RHJ_OTHER), .row = (uint8_t)(i == 2 ? 6 : 0xff)};
        rh_ring_put(&g, &r);
    }
    for (int i = 0; i < 5; i++) {
        CHECK(rh_ring_get(&g, &rd, &o, &lost));
        CHECK(o.unit == 0x7200000000ull + i && o.frame == 100u + i && o.id == (uint32_t)i);
        CHECK(o.why == (i == 2 ? 0 : RHJ_OTHER) && o.row == (i == 2 ? 6 : 0xff));
    }
    CHECK(!rh_ring_get(&g, &rd, &o, &lost) && lost == 0);
    // lapped: 200 puts while the reader slept = the newest RH_RING_N read, the rest counted lost
    for (int i = 0; i < 200; i++) { RhRec r = {.unit = (uint64_t)i, .frame = 1, .id = (uint32_t)i, .why = RHJ_OTHER}; rh_ring_put(&g, &r); }
    int got = 0;
    uint32_t first = 0;
    while (rh_ring_get(&g, &rd, &o, &lost)) { if (!got) first = o.id; got++; }
    CHECK(got == RH_RING_N && lost == 200 - RH_RING_N && first == 200 - RH_RING_N);
    // a writer mid-record (seq 0): the read stops there and takes it once written
    uint32_t w = g.w;
    g.w = w + 1;
    g.e[w % RH_RING_N].seq = 0;
    CHECK(!rh_ring_get(&g, &rd, &o, &lost) && rd == w);
    g.e[w % RH_RING_N].r.id = 4242, g.e[w % RH_RING_N].seq = w + 1;
    CHECK(rh_ring_get(&g, &rd, &o, &lost) && o.id == 4242 && rd == w + 1);
}

static void srclog_tests(void) {
    RhSrcLog l;
    memset(&l, 0, sizeof l);
    CHECK(rh_srclog_new(&l, 10, 1, 5000));
    CHECK(!rh_srclog_new(&l, 10, 1, 5016) && !rh_srclog_new(&l, 10, 1, 5999));
    CHECK(rh_srclog_new(&l, 10, 1, 6000));  // (the same source a second later)
    CHECK(rh_srclog_new(&l, 11, 1, 6001));  // (another source at once)
    CHECK(rh_srclog_new(&l, 11, 2, 6002));
    CHECK(rh_srclog_new(&l, 11, 2, 100));   // (the clock went back)
}

int main(void) {
    ent_tests();
    table_tests();
    judge_tests();
    seqlock_thread_test();
    ring_tests();
    srclog_tests();
    printf("rockhit_test: %d / %d checks pass%s\n", runs - fails, runs, fails ? "  FAILED" : "");
    return fails != 0;
}
