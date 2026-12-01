// host test for runtime/sora_magslam_core.h (s292 magslam) + sora_net_objs_core.h no_mine_held (netmaghold) + a src 8 HIT on the
// wire: the slam's speed, its reach against a player body, ONE hit per slam, the rate limit, duel vs no duel, the drop window,
// the push-out of our Link, and the s292v lab's tug of war replayed on two NoOwn states (before: the friend claims the object we
// hold still in the air; after: HELD records keep it his, ours never stops sending, he never claims it).
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/magslam_test.c -o build_h/magslam_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "sora_net_proto.h"
#include "sora_net_objs_core.h"
#include "sora_duel_core.h"
#include "sora_magslam_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, e) (fabs((double)(a) - (double)(b)) < (e))

// the duel's body at g_k 1: 55 cm round, 15..125 cm above the feet
#define BR 0.55f
#define BY0 0.15f
#define BH 1.10f

static void speed_tests(void) {
    MsState s;
    memset(&s, 0, sizeof s);
    ms_reset(&s, 0x73d193e2u);
    CHECK(s.h == 0x73d193e2u && s.armed && s.n == 0);
    CHECK(ms_speed(&s, NULL) < 0);  // (nothing yet)
    float p[3] = {0, 10, 0};
    ms_add(&s, 1000, p);
    CHECK(ms_speed(&s, NULL) < 0);  // (one sample)
    p[1] -= 0.1f, ms_add(&s, 1016, p);
    p[1] -= 0.1f, ms_add(&s, 1032, p);
    p[1] -= 0.1f, ms_add(&s, 1048, p);
    CHECK(ms_speed(&s, NULL) < 0);  // (48 ms: under MS_WIN_MS)
    p[1] -= 0.1f, ms_add(&s, 1064, p);
    float from[3] = {0, 0, 0}, v = ms_speed(&s, from);
    CHECK(NEAR(v, 0.4f / 0.064f, 0.01) && NEAR(from[1], 10.0f, 1e-4));  // (6.25 m/s down; from = where it came from)
    // a gap: the newest sample far after the last ones -> not known (MS_SPAN_MS)
    p[1] -= 0.1f, ms_add(&s, 1400, p);
    CHECK(ms_speed(&s, NULL) < 0);
    // two in one ms: the newer place, no division by 0
    p[1] -= 0.5f, ms_add(&s, 1400, p);
    CHECK(s.s[(s.head + MS_NS - 1) % MS_NS].p[1] == p[1] && s.s[(s.head + MS_NS - 1) % MS_NS].t == 1400);
    // a NaN place is not taken
    int n0 = s.n;
    float bad[3] = {NAN, 0, 0};
    ms_add(&s, 1500, bad);
    CHECK(s.n == n0);
    // a held block swung sideways at 13 m/s (the s292v lab: 0.67 m a 50 ms record), frames 16.7 ms apart
    ms_reset(&s, 1);
    float q[3] = {0, 0, 0};
    for (int f = 0; f < 10; f++) q[0] += 13.0f * 0.0167f, ms_add(&s, 2000 + (uint64_t)(f * 16.7), q);
    v = ms_speed(&s, NULL);
    CHECK(v > 12.0f && v < 14.5f);
    // 16 samples kept: a long still hold, then the speed is the last window's
    ms_reset(&s, 2);
    for (int f = 0; f < 40; f++) ms_add(&s, 3000 + 16 * (uint64_t)f, q);
    CHECK(s.n == MS_NS && ms_speed(&s, NULL) == 0.0f);
    // reset keeps the rate limit
    s.last_hit = 4444, s.hits = 3;
    ms_reset(&s, 9);
    CHECK(s.last_hit == 4444 && s.hits == 3 && s.n == 0 && s.h == 9 && s.armed);
}

static void touch_tests(void) {
    float f[3] = {-701.3f, 171.2f, 1549.0f}, r = 1.10f;  // (copy2's feet in the s292v lab; the block's reach GUESS 110 cm)
    float c[3] = {f[0], f[1] + 1.0f, f[2]};
    CHECK(ms_touch(c, r, f, BR, BY0, BH));               // (on his chest)
    c[1] = f[1] + BY0 + BH + r - 0.01f;
    CHECK(ms_touch(c, r, f, BR, BY0, BH));               // (just touching his head from above)
    c[1] = f[1] + BY0 + BH + r + 0.05f;
    CHECK(!ms_touch(c, r, f, BR, BY0, BH));              // (over his head)
    c[1] = f[1] + BY0 - r - 0.05f;
    CHECK(!ms_touch(c, r, f, BR, BY0, BH));              // (under his feet: the ground)
    c[1] = f[1] + 1.0f, c[0] = f[0] + r + BR - 0.02f;
    CHECK(ms_touch(c, r, f, BR, BY0, BH));               // (1.63 m to the side: touches)
    c[0] = f[0] + r + BR + 0.02f;
    CHECK(!ms_touch(c, r, f, BR, BY0, BH));              // (1.67 m: misses)
    c[0] = f[0] + 1.2f, c[2] = f[2] + 1.2f;
    CHECK(!ms_touch(c, r, f, BR, BY0, BH));              // (1.70 m on the diagonal: misses)
    c[0] = NAN;
    CHECK(!ms_touch(c, r, f, BR, BY0, BH));
    float nf[3] = {NAN, 0, 0}, c2[3] = {0, 1, 0};
    CHECK(!ms_touch(c2, r, nf, BR, BY0, BH));            // (no pose of him)
}

static void step_tests(void) {
    MsState s;
    memset(&s, 0, sizeof s);
    ms_reset(&s, 7);
    const float V = 5.0f;
    // slow through him: no hit
    CHECK(ms_step(&s, 1000, 4.9f, true, V) == MSD_NONE && s.armed);
    // fast, not touching: nothing
    CHECK(ms_step(&s, 1016, 9.0f, false, V) == MSD_NONE && s.armed);
    // not known yet (-1) through him: nothing
    CHECK(ms_step(&s, 1020, -1, true, V) == MSD_NONE);
    // the slam: ONE hit, then every frame of it after = spent
    int hits = 0, spent = 0;
    for (int f = 0; f < 30; f++) {
        int d = ms_step(&s, 1032 + 16 * (uint64_t)f, 9.0f, true, V);
        hits += d == MSD_HIT, spent += d == MSD_SPENT;
    }
    CHECK(hits == 1 && spent == 29 && s.hits == 1 && !s.armed && s.last_hit == 1032);
    // it rests on him (slow, touching): calm; 0.4 s later armed again, but still slow = nothing
    uint64_t t = 1600;
    for (int f = 0; f < 30; f++, t += 16) CHECK(ms_step(&s, t, 0.2f, true, V) == MSD_NONE);
    CHECK(s.armed);
    // lifted and slammed again 1.5 s after the first hit or later: a 2nd hit
    CHECK(ms_step(&s, 2540, 8.0f, true, V) == MSD_HIT && s.hits == 2);
    // calm too short (< 0.4 s) between two slams: the 2nd is spent, not a hit
    for (int f = 0; f < 10; f++) CHECK(ms_step(&s, 2560 + 16 * (uint64_t)f, 0.5f, true, V) == MSD_NONE);  // (160 ms calm)
    CHECK(ms_step(&s, 2730, 8.0f, true, V) == MSD_SPENT && !s.armed);
    // the rate limit: re-armed by going away (not touching) 0.4 s, but only 1.0 s after the last hit -> COOL, no hit
    for (uint64_t u = 2750; u <= 3160; u += 16) ms_step(&s, u, 9.0f, false, V);
    CHECK(s.armed);
    CHECK(ms_step(&s, 3200, 9.0f, true, V) == MSD_COOL && s.cooled == 1 && s.hits == 2 && s.armed);
    // 1.5 s after the last hit: the hit
    CHECK(ms_step(&s, 2540 + MS_COOL_MS, 9.0f, true, V) == MSD_HIT && s.hits == 3);
    // a hit right at the threshold
    MsState z;
    memset(&z, 0, sizeof z);
    ms_reset(&z, 1);
    CHECK(ms_step(&z, 500, 5.0f, true, V) == MSD_HIT);
    // the clock at 0 is no "never hit" (now ? now : 1)
    MsState y;
    memset(&y, 0, sizeof y);
    ms_reset(&y, 1);
    CHECK(ms_step(&y, 0, 9.0f, true, V) == MSD_HIT && y.last_hit == 1);
    CHECK(ms_step(&y, 10, 9.0f, true, V) == MSD_SPENT);
}

// duel vs no duel: outside a duel nothing hits and the slam state is not touched; in a duel the same frames hit once
static void judge_tests(void) {
    MsState s;
    memset(&s, 0, sizeof s);
    ms_reset(&s, 3);
    int nod = 0, hit = 0;
    for (int f = 0; f < 20; f++) {
        int d = ms_judge(&s, 100 + 16 * (uint64_t)f, 10.0f, false, true, 5.0f);
        nod += d == MSD_NODUEL, hit += d == MSD_HIT;
    }
    CHECK(nod == 20 && hit == 0 && s.armed && s.hits == 0 && s.last_hit == 0);
    CHECK(ms_judge(&s, 500, 4.0f, false, true, 5.0f) == MSD_NONE && ms_judge(&s, 516, 10.0f, false, false, 5.0f) == MSD_NONE);
    CHECK(ms_judge(&s, 532, -1, false, true, 5.0f) == MSD_NONE);
    for (int f = 0; f < 20; f++) hit += ms_judge(&s, 600 + 16 * (uint64_t)f, 10.0f, true, true, 5.0f) == MSD_HIT;
    CHECK(hit == 1 && s.hits == 1);
    // the drop window
    CHECK(ms_after_ok(0, 123456) && ms_after_ok(1000, 1000) && ms_after_ok(1000, 1000 + MS_AFTER_MS) && !ms_after_ok(1000, 1001 + MS_AFTER_MS));
    CHECK(!ms_after_ok(5000, 4000));  // (a clock that went back: not)
}

static void push_tests(void) {
    float c[3] = {0, 10, 0}, r = 1.1f, out[2];
    float L[3] = {0.5f, 9.5f, 0};  // (feet 0.5 m below its centre, 0.5 m off: inside)
    CHECK(msp_push(L, c, r, out) && NEAR(out[0], MS_PUSH_STEP, 1e-5) && out[1] == 0);  // (at most a step, straight away)
    // repeated: out in a few frames, then no more
    int n = 0;
    while (msp_push(L, c, r, out) && n < 20) L[0] += out[0], L[2] += out[1], n++;
    CHECK(n == 2 && NEAR(L[0], r + MS_PUSH_MARGIN, 1e-4));
    // the last step is only what is left
    float L2[3] = {1.3f, 10, 0};
    CHECK(msp_push(L2, c, r, out) && NEAR(out[0], r + MS_PUSH_MARGIN - 1.3f, 1e-5));
    // on top of it / under it: not inside
    float top[3] = {0.2f, 10 + r + 0.01f, 0}, under[3] = {0.2f, 10 - r - MS_PUSH_H - 0.01f, 0};
    CHECK(!msp_push(top, c, r, out) && !msp_push(under, c, r, out) && out[0] == 0 && out[1] == 0);
    // its centre at our feet: a tie goes +x
    float tie[3] = {0, 10, 0};
    CHECK(msp_push(tie, c, r, out) && out[0] == MS_PUSH_STEP && out[1] == 0);
    // diagonal: along the line from its centre
    float dg[3] = {-0.3f, 10, -0.4f};
    CHECK(msp_push(dg, c, r, out) && NEAR(out[0], -0.3f, 1e-5) && NEAR(out[1], -0.4f, 1e-5));  // (0.5 m away -> 0.5 m step: -0.3, -0.4)
    // outside / NaN: nothing
    float far[3] = {2.0f, 10, 0}, nn[3] = {NAN, 10, 0};
    CHECK(!msp_push(far, c, r, out) && !msp_push(nn, c, r, out));
}

static void mine_tests(void) {
    NoOwn o;
    memset(&o, 0, sizeof o);
    float m[12] = {1, 0, 0, 5, 0, 1, 0, 6, 0, 0, 1, 7};
    CHECK(no_his(&o, 1000, 1, 2, false, m) && o.hold == NO_HOLD);  // (we follow his)
    CHECK(no_mine_held(&o, 1050) && o.hold == 0 && o.his_until == 0 && o.quiet_until == 0 && o.sending && o.send_t == 1050 && o.still == 0);
    CHECK(!no_mine_held(&o, 1100) && o.send_t == 1050);  // (ours already: no line, the stream goes on)
    NoOwn h;
    memset(&h, 0, sizeof h);
    CHECK(no_his(&h, 1000, 1, 2, true, m) && h.his_until == 1000 + NO_HELD_MS);
    CHECK(no_mine_held(&h, 2000) && h.his_until == 0);  // (his held time ran: ours now)
    // our held one sent still: no_ours would stop after NO_STILL still samples; no_mine_held never stops (still stays 0)
    NoOwn s;
    memset(&s, 0, sizeof s);
    for (int i = 0; i < 100; i++) no_mine_held(&s, 3000 + 50 * (uint64_t)i);
    CHECK(s.sending && s.still == 0);
}

// the s292v lab replayed: pc holds the iron block, lifts it 9 m, holds it STILL; then lets go (it falls 9 m)
// pc = the slammer (player id 1), c2 = the friend (player id 2). 20 Hz samples, 60 fps frames; a record takes one sample to arrive.
typedef struct { bool claimed; int claim_at; bool fell; int pc_follow; bool c2_lost; } TugOut;
static TugOut tug(bool fixed) {
    TugOut out = {false, -1, false, 0, false};
    NoOwn pc, c2;
    memset(&pc, 0, sizeof pc), memset(&c2, 0, sizeof c2);
    float pc_y = 173.1f, c2_y = 173.1f, c2_prev = c2_y, pc_prev = pc_y, c2_vy = 0, pc_vy = 0;
    float m[12] = {1, 0, 0, -700.6f, 0, 1, 0, 0, 0, 0, 1, 1547.6f};
    bool pc_rec = false, pc_rec_held = false, c2_rec = false;  // (a record on the way, one sample)
    float pc_rec_y = 0, c2_rec_y = 0;
    for (int smp = 0; smp < 240; smp++) {  // (12 s)
        uint64_t now = 10000 + 50 * (uint64_t)smp;
        bool held = smp < 160;                                     // (pc lets go at 8 s)
        if (smp < 60) pc_y = 173.1f + 9.0f * (float)smp / 60.0f;  // (3 s up)
        else if (!held && pc_y > 173.1f) pc_vy += 9.8f * 0.05f, pc_y = fmaxf(173.1f, pc_y - pc_vy * 0.05f);  // (the fall)
        // deliveries (sent last sample)
        if (pc_rec) {
            m[7] = pc_rec_y;
            if (no_his(&c2, now, 2, 1, fixed && pc_rec_held, m)) c2_y = pc_rec_y;  // (his place, taken through its body)
        }
        if (c2_rec) {
            m[7] = c2_rec_y;
            bool refuse = fixed && held;  // (glue: his records of the one our Magnesis holds are refused)
            if (!refuse && no_his(&pc, now, 1, 2, false, m)) pc_y = held ? pc_y : c2_rec_y, out.pc_follow++;
        }
        pc_rec = c2_rec = false;
        // 3 frames a sample on c2: its follow runs out 90 frames after his last record; then the block falls there
        for (int f = 0; f < 3; f++) {
            if (no_follow(&c2, now + 16 * (uint64_t)f) == 0 && c2_y > 173.1f)  // (a free fall: 9 m takes 1.36 s)
                c2_vy += 9.8f * 0.0167f, c2_y = fmaxf(173.1f, c2_y - c2_vy * 0.0167f), out.fell = out.fell || held;
            else c2_vy = 0;
        }
        // samples: pc
        float pc_moved = fabsf(pc_y - pc_prev), c2_moved = fabsf(c2_y - c2_prev);
        pc_prev = pc_y, c2_prev = c2_y;
        bool send;
        if (fixed && held) send = (no_mine_held(&pc, now), true);
        else send = no_ours(&pc, now, pc_moved, false);
        if (send) pc_rec = true, pc_rec_held = fixed && held, pc_rec_y = pc_y;
        // c2 (netshots_friend_holds = 0: the runes' drawn bit 2 had dropped in the lab)
        bool was = c2.sending;
        if (no_ours(&c2, now, c2_moved, false)) {
            c2_rec = true, c2_rec_y = c2_y;
            if (!was && held && !out.claimed) out.claimed = true, out.claim_at = smp;
        }
        if (held && smp > 60 && fabsf(c2_y - pc_y) > 0.5f) out.c2_lost = true;
    }
    return out;
}
static void tug_tests(void) {
    TugOut old = tug(false), fix = tug(true);
    printf("  tug before: claimed %d (sample %d), fell while held %d, pc followed c2 %d records, c2 off pc's place %d\n", old.claimed, old.claim_at, old.fell,
           old.pc_follow, old.c2_lost);
    printf("  tug after:  claimed %d, fell while held %d, pc followed c2 %d records, c2 off pc's place %d\n", fix.claimed, fix.fell, fix.pc_follow, fix.c2_lost);
    CHECK(old.claimed && old.fell && old.c2_lost && old.pc_follow > 0);  // (the lab's bug, as it was)
    CHECK(!fix.claimed && !fix.fell && !fix.c2_lost && fix.pc_follow == 0);
}

static void wire_tests(void) {
    NetDuelMsg m, r;
    memset(&m, 0, sizeof m), memset(&r, 0, sizeof r);
    m.op = NDO_HIT, m.id = 0xC0FFEE, m.hseq = 9, m.power = 100, m.stat = 23, m.src = DU_SRC_MAGNESIS, m.flags = NDH_FINISH, m.react = 3, m.atkp = 0;
    m.from[0] = -700.6f, m.from[1] = 182.2f, m.from[2] = 1547.6f, m.at[0] = -701.3f, m.at[1] = 172.1f, m.at[2] = 1549.0f;
    uint8_t b[NET_PKT_MAX];
    uint8_t pl = 0;
    uint16_t sq = 0;
    int n = net_pack_duel(2, 77, &m, b, NET_PKT_MAX);
    CHECK(n == NET_DUEL_HIT_LEN && net_unpack_duel(b, n, &pl, &sq, &r));
    CHECK(pl == 2 && sq == 77 && r.src == 8 && r.flags == NDH_FINISH && r.power == 100 && r.stat == 23 && r.hseq == 9 && r.id == 0xC0FFEE);
    CHECK(r.from[1] == 182.2f && r.at[2] == 1549.0f && !strcmp(du_src_name(r.src), "Magnesis") && !strcmp(du_src_kind(r.src), "Magnesis"));
    CHECK(DU_SRC_MAGNESIS == 8 && DU_SRC_REFLECT == 7);  // (5 stays reserved: BotW weapon throw)
    // a HELD record of the iron block on the wire (NORF_HELD: no proto change)
    NetObjRec o[1], q[NET_OBJS_N];
    memset(o, 0, sizeof o);
    o[0].kind = NOR_OBJ, o[0].flags = NORF_HELD, o[0].h = 0x73d193e2u;
    float mm[12] = {1, 0, 0, -700.6f, 0, 1, 0, 182.2f, 0, 0, 1, 1547.6f};
    memcpy(o[0].m, mm, sizeof mm);
    int nq = 0;
    n = net_pack_objs(1, 5, o, 1, b, NET_PKT_MAX);
    CHECK(n > 0 && net_unpack_objs(b, n, &pl, &sq, q, &nq) && nq == 1 && q[0].flags == NORF_HELD && q[0].h == 0x73d193e2u && NEAR(q[0].m[7], 182.2f, 0.01));
}

// (s292 magslamfree) outside a duel: the slam rules, the victim's damage (never a kill), one hit per (slot, hseq), the wire id
static void free_tests(void) {
    // damage: 10 % of max, rounded, at least 1, never below 1 left
    CHECK(ms_free_life(16, 16, 10) == 14 && ms_free_life(14, 16, 10) == 12);  // (the lab's level: 2 of 16, as the duel's slam there)
    CHECK(ms_free_life(2, 16, 10) == 1 && ms_free_life(1, 16, 10) == 1 && ms_free_life(3, 16, 10) == 1);  // (never a kill)
    CHECK(ms_free_life(100, 100, 10) == 90 && ms_free_life(40, 48, 10) == 35 && ms_free_life(9, 9, 10) == 8);  // (rounding; at least 1)
    CHECK(ms_free_life(16, 16, 0) == 16 && ms_free_life(16, 0, 10) == 16 && ms_free_life(0, 16, 10) == 0 && ms_free_life(-3, 16, 10) == -3);
    CHECK(ms_free_life(100, 100, 50) == 50 && ms_free_life(16, 16, 200) == 1);
    for (int life = 1; life <= 200; life++)
        for (int pct = 0; pct <= 50; pct += 5) {
            int a = ms_free_life(life, 200, pct);
            CHECK(a >= 1 && a <= life);
        }
    // one slam outside a duel: ms_judge_free runs the same machine as a duel (one hit, the rate limit), ms_judge says NODUEL
    MsState s;
    memset(&s, 0, sizeof s);
    ms_reset(&s, 9);
    int hits = 0;
    for (int f = 0; f < 20; f++) hits += ms_judge_free(&s, 1000 + 16 * (uint64_t)f, 12.0f, true, 5.0f) == MSD_HIT;
    CHECK(hits == 1);
    for (uint64_t t = 1400; t < 2000; t += 16) ms_judge_free(&s, t, 0.3f, false, 5.0f);  // (away, calm: re-armed)
    CHECK(s.armed && ms_judge_free(&s, 2100, 12.0f, true, 5.0f) == MSD_COOL);       // (1.1 s after the hit: the rate limit)
    CHECK(ms_judge_free(&s, 2600, 12.0f, true, 5.0f) == MSD_HIT);
    MsState q;
    memset(&q, 0, sizeof q);
    ms_reset(&q, 9);
    CHECK(ms_judge(&q, 1000, 12.0f, false, true, 5.0f) == MSD_NODUEL && q.hits == 0);  // (magslamfree 0: as before)
    // the victim: one hit per (slot, hseq); a UDP copy within 5 s is dropped; another slot / hseq is new
    MsSeen v;
    memset(&v, 0, sizeof v);
    CHECK(ms_seen_new(&v, 0, 1, 5000) && !ms_seen_new(&v, 0, 1, 5100) && !ms_seen_new(&v, 0, 1, 9999));
    CHECK(ms_seen_new(&v, 1, 1, 5100) && ms_seen_new(&v, 0, 2, 5200) && ms_seen_new(&v, 0, 1, 5300));
    CHECK(ms_seen_new(&v, 0, 1, 5300 + MS_SEEN_MS));  // (his game restarted: hseq 1 again much later)
    CHECK(!ms_seen_new(&v, -1, 1, 1) && !ms_seen_new(&v, MS_SEEN_SLOTS, 1, 1));
    // the wire: id "MSLM" (net_unpack_duel refuses id 0), src 8, a finisher
    NetDuelMsg m, r;
    memset(&m, 0, sizeof m), memset(&r, 0, sizeof r);
    m.op = NDO_HIT, m.id = 0x4D534C4Du, m.hseq = 3, m.power = 100, m.src = DU_SRC_MAGNESIS, m.flags = NDH_FINISH, m.react = 3, m.target = 2;
    uint8_t b[NET_PKT_MAX];
    uint8_t pl = 0;
    uint16_t sq = 0;
    int n = net_pack_duel(1, 9, &m, b, NET_PKT_MAX);
    CHECK(n == NET_DUEL_HIT_LEN && net_unpack_duel(b, n, &pl, &sq, &r) && r.id == 0x4D534C4Du && r.src == 8 && r.hseq == 3 && r.flags == NDH_FINISH);
    m.id = 0;
    n = net_pack_duel(1, 10, &m, b, NET_PKT_MAX);
    CHECK(n <= 0 || !net_unpack_duel(b, n, &pl, &sq, &r));  // (why the free hit has an id at all)
}

// (s292 netmagbrk) how a friend's object follows here
static void fol_mode_tests(void) {
    CHECK(no_fol_mode(false, false, false, false) == NOFM_BODY && no_fol_mode(false, false, true, true) == NOFM_BODY);  // (not a breakable: as always)
    CHECK(no_fol_mode(true, false, false, true) == NOFM_PUT);                                                         // (netmagbrk 0: as before)
    CHECK(no_fol_mode(true, false, true, false) == NOFM_PUT);                                                         // (not held: put at rest)
    CHECK(no_fol_mode(true, false, true, true) == NOFM_WARP);                                                         // (the s292g crate)
    CHECK(no_fol_mode(true, true, true, true) == NOFM_BODY && no_fol_mode(true, true, false, false) == NOFM_BODY);    // (netobjsbrkfol 1 lab key)
    // his held window: a HELD record makes his_until = now + NO_HELD_MS (no_his), so the warp also follows the drop for 4 s
    NoOwn o;
    memset(&o, 0, sizeof o);
    float mm[12] = {1, 0, 0, 0, 0, 1, 0, 9, 0, 0, 1, 0};
    no_his(&o, 1000, 1, 2, true, mm);
    CHECK(no_fol_mode(true, false, true, 1500 < o.his_until) == NOFM_WARP && no_fol_mode(true, false, true, 1000 + NO_HELD_MS < o.his_until) == NOFM_PUT);
}

// (s300 review 3 S9) the victim's bounds: once per 1.4 s per slot, only from a friend near our Link
static void free_rate_tests(void) {
    MsFreeRate r;
    memset(&r, 0, sizeof r);
    float ours[3] = {0, 0, 0}, near[3] = {20, 2, 5}, far[3] = {500, 0, 0}, nanp[3] = {NAN, 0, 0};
    int took = 0;
    for (int i = 0; i < 24; i++) took += ms_free_ok(&r, 1, 10000, near, ours) == 0;  // (the S9 PoC: 24 HITs in one frame)
    CHECK(took == 1);
    CHECK(ms_free_ok(&r, 1, 10000 + MS_FREE_GAP_MS - 1, near, ours) == 1 && ms_free_ok(&r, 1, 10000 + MS_FREE_GAP_MS, near, ours) == 0);
    CHECK(ms_free_ok(&r, 2, 10000, near, ours) == 0);  // (another friend: his own clock)
    CHECK(ms_free_ok(&r, 3, 20000, far, ours) == 2 && ms_free_ok(&r, 3, 20000, NULL, ours) == 2 && ms_free_ok(&r, 3, 20000, near, NULL) == 2);
    CHECK(ms_free_ok(&r, 3, 20000, nanp, ours) == 2 && ms_free_ok(&r, 3, 20001, near, ours) == 0);  // (a refused one does not move the clock)
    CHECK(ms_free_ok(&r, -1, 1, near, ours) == 2 && ms_free_ok(&r, MS_SEEN_SLOTS, 1, near, ours) == 2);
    int life = 16, n = 0;  // (10 s of a HIT every frame: about 8 knock-downs, life never below 1)
    for (uint64_t t = 30000; t < 40000; t += 16)
        if (ms_free_ok(&r, 4, t, near, ours) == 0) n++, life = ms_free_life(life, 16, 10);
    CHECK(n >= 7 && n <= 8 && life == 1);
}

int main(void) {
    free_tests();
    free_rate_tests();
    fol_mode_tests();
    speed_tests();
    touch_tests();
    step_tests();
    judge_tests();
    push_tests();
    mine_tests();
    tug_tests();
    wire_tests();
    printf("magslam_test: %d / %d checks pass\n", runs - fails, runs);
    return fails ? 1 : 0;
}
