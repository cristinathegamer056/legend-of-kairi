// host test for runtime/sora_net_edcarry.h (s292 edmgcarry): the ledger of our hits queued for the exe that did not land yet.
// No NET, no game. The glue (sora_net_edmg.h net_edmg_pump / net_edmg_on_yield, sora.c's wrapper) is built by the DLL compile.
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/edcarry_test.c -o build_h/edcarry_test.exe
#include <stdio.h>
#include "sora_net_edcarry.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static EdcTab T;
#define A1 0x7f0000001000ull
#define A2 0x7f0000002000ull
#define H1 0xc93b49c1u  // (room s292c x3's Bokoblin)
#define H2 0x12345678u

#define TS 300  // (the core tests run at a 300 ms threshold; the DLL uses EDC_STUCK_MS)
static void test_x3(void) {
    // room s292c x3: pc hit it for 3 while it owned it; the claim went to copy2 before the 3 rode; copy2 killed it (pc: the 3 rode
    // with the remote kill, drop 13 = all echo: dealt 0, so the exe ring had nothing). With the ledger: the 3 goes at the yield.
    memset(&T, 0, sizeof T);
    uint64_t t = 100000;
    CHECK(edc_note(&T, A1, H1, 3, 0x10, 0, t));
    int n = -1, f54 = -1, f40 = -1;
    CHECK(edc_yield(&T, H1, t + 2900, &n, &f54, &f40) == 1 && n == 3 && f54 == 0x10 && f40 == 0);
    CHECK(T.st.carried_hits == 1 && T.st.carried_dmg == 3);
    CHECK(edc_yield(&T, H1, t + 2950, &n, &f54, &f40) == 0);  // (sent once)
    // the 3 rides here later alone (a capture of 3): the credit eats it, nothing more goes to the room
    CHECK(edc_capture(&T, A1, H1, 3, t + 4000) == 0 && T.st.credit_used == 3);
    CHECK(edc_capture(&T, A1, H1, 5, t + 4100) == 5);  // (a later hit: all of it)
}

static void test_ride_first(void) {
    memset(&T, 0, sizeof T);
    uint64_t t = 5000;
    // the normal case: the hit rides (captured), then a yield: nothing to send, the capture went as ever
    CHECK(edc_note(&T, A1, H1, 7, 0x20, 1, t));
    CHECK(edc_capture(&T, A1, H1, 7, t + 16) == 7 && T.st.rides == 1);
    int n = 0, f54 = 0, f40 = 0;
    CHECK(edc_yield(&T, H1, t + 100, &n, &f54, &f40) == 0);
    // hits add up on one actor until they ride; the highest f54 is kept with its f40
    CHECK(edc_note(&T, A1, H1, 2, 0x10, 2, t + 200) && edc_note(&T, A1, H1, 4, 0x30, 3, t + 210) && edc_note(&T, A1, H1, 1, 0x20, 1, t + 220));
    CHECK(edc_yield(&T, H1, t + 300, &n, &f54, &f40) == 1 && n == 7 && f54 == 0x30 && f40 == 3);
    // a capture bigger than the credit: the rest goes (another hit of ours rode in the same call)
    CHECK(edc_capture(&T, A1, H1, 10, t + 400) == 3 && T.st.credit_used == 7);
    // a capture smaller than the credit: all eaten, the rest of the credit stays for the next one
    CHECK(edc_note(&T, A1, H1, 8, 0x10, 0, t + 500) && edc_yield(&T, H1, t + 510, &n, &f54, &f40) == 1 && n == 8);
    CHECK(edc_capture(&T, A1, H1, 5, t + 600) == 0 && edc_capture(&T, A1, H1, 5, t + 610) == 2);
}

static void test_ttl_and_misc(void) {
    memset(&T, 0, sizeof T);
    uint64_t t = 1000;
    int n = 0, f54 = 0, f40 = 0;
    // a pending hit that never rode and was never yielded: gone after EDC_TTL_MS
    CHECK(edc_note(&T, A1, H1, 4, 0x10, 0, t));
    CHECK(edc_yield(&T, H1, t + EDC_TTL_MS + 1, &n, &f54, &f40) == 0 && T.st.expired == 1);
    // a credit that no capture used: gone after EDC_TTL_MS (a later genuine hit is never eaten)
    CHECK(edc_note(&T, A1, H1, 4, 0x10, 0, t + 20000) && edc_yield(&T, H1, t + 20001, &n, &f54, &f40) == 1);
    CHECK(edc_capture(&T, A1, H1, 4, t + 20002 + EDC_TTL_MS + 1) == 4);
    // hid 0 (a spawned enemy): not kept; actor 0 / n <= 0: not kept
    CHECK(!edc_note(&T, A1, 0, 3, 0, 0, t) && T.st.nohid == 1 && !edc_note(&T, 0, H1, 3, 0, 0, t) && !edc_note(&T, A1, H1, 0, 0, 0, t));
    // another enemy in that actor's memory now (same actor, another HashId): the old entry goes
    memset(&T, 0, sizeof T);
    CHECK(edc_note(&T, A1, H1, 3, 0, 0, t) && edc_note(&T, A1, H2, 5, 0, 0, t + 1));
    CHECK(edc_yield(&T, H1, t + 2, &n, &f54, &f40) == 0 && edc_yield(&T, H2, t + 3, &n, &f54, &f40) == 1 && n == 5);
    // a capture of another actor / another hid: untouched
    memset(&T, 0, sizeof T);
    CHECK(edc_note(&T, A1, H1, 3, 0, 0, t));
    CHECK(edc_capture(&T, A2, H2, 9, t + 1) == 9 && edc_capture(&T, A1, H2, 9, t + 2) == 9);
    CHECK(edc_yield(&T, H1, t + 3, &n, &f54, &f40) == 1 && n == 3);
    // the table full: refused, counted, nothing broken
    memset(&T, 0, sizeof T);
    for (int i = 0; i < EDC_MAX; i++) CHECK(edc_note(&T, A1 + (uint64_t)i * 16, H1 + (uint32_t)i, 1, 0, 0, t));
    CHECK(!edc_note(&T, A2 + 0x100000, H2 + 0x1000, 1, 0, 0, t) && T.st.full == 1);
    CHECK(edc_capture(&T, A1, H1, 1, t + 1) == 1);  // (rides: the slot is free again)
    CHECK(edc_note(&T, A2 + 0x100000, H2 + 0x1000, 1, 0, 0, t + 2));
    // big numbers saturate at 65535
    memset(&T, 0, sizeof T);
    CHECK(edc_note(&T, A1, H1, 60000, 0, 0, t) && edc_note(&T, A1, H1, 60000, 0, 0, t));
    CHECK(edc_yield(&T, H1, t + 1, &n, &f54, &f40) == 1 && n == 65535);
    // a clock that went back (now < t): nothing expires on it
    memset(&T, 0, sizeof T);
    CHECK(edc_note(&T, A1, H1, 3, 0, 0, 50000) && edc_yield(&T, H1, 100, &n, &f54, &f40) == 1 && n == 3);
}

// ---- (s292 losthit) edmgsend: edc_stuck / edc_remote / edc_forget ----
#define H3 0x7a9884b2u  // (room s292d B round 3's Bokoblin Junior, life 13)

static void test_round3(void) {
    // pc_s292d.log 48317 / 48406: pc's 5, then 0.9 s later its 16 (both "queued", life 13), on a copy that got no damage call for
    // ~2.5 s ("actor fixed 1"): nothing rode, nothing was captured, nothing was sent. With edmgsend each goes once, 300 ms after it.
    memset(&T, 0, sizeof T);
    uint64_t t = 200000;
    uint32_t hid = 0;
    int n = 0, f54 = 0, f40 = 0, kill = -1, est = 0;
    CHECK(edc_note_l(&T, A1, H3, 5, 0x7, 0, 13, t));
    CHECK(edc_stuck(&T, t + TS - 1, TS, &hid, &n, &f54, &f40, &kill, &est) == 0);  // (a normal ride has 300 ms)
    CHECK(edc_stuck(&T, t + TS, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(hid == H3 && n == 5 && f54 == 0x7 && f40 == 0 && kill == 0 && est == 13);              // (5 of 13: no kill)
    CHECK(edc_stuck(&T, t + 600, TS, &hid, &n, &f54, &f40, &kill, &est) == 0);       // (sent once)
    CHECK(edc_note_l(&T, A1, H3, 16, 0x7, 0, 13, t + 900));                                    // (life still 13 here: nothing rode)
    CHECK(edc_stuck(&T, t + 1100, TS, &hid, &n, &f54, &f40, &kill, &est) == 0);      // (300 ms from ITS queueing)
    CHECK(edc_stuck(&T, t + 1200, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(n == 16 && kill == 1 && est == 8);                                                   // (13 - our 5 sent = 8: 16 kills)
    CHECK(T.st.stuck_hits == 2 && T.st.stuck_dmg == 21 && T.st.stuck_kills == 1);
    // the claim then went to pc and back (s292d: "hit: claim", later "claim: yield"): nothing is pending, so a yield sends nothing
    CHECK(edc_yield(&T, H3, t + 1300, &n, &f54, &f40) == 0 && T.st.carried_hits == 0);
    // the stall ends 2.5 s later: everything rides here at once; what the exe captures is ours, all of it sent already
    CHECK(edc_capture(&T, A1, H3, 13, t + 2750) == 0 && T.st.credit_used == 13);
    edc_forget(&T, A1, H3);                                                                    // (that capture was the kill)
    CHECK(edc_capture(&T, A1, H3, 5, t + 2800) == 5);                                          // (nothing left to eat a later hit)
}

static void test_no_double(void) {
    uint32_t hid = 0;
    int n = 0, f54 = 0, f40 = 0, kill = 0, est = 0;
    uint64_t t = 300000;
    // 1. the normal case: it rides in the next frames (captured, sent by the pump as ever): never "stuck"
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 5, 0x7, 0, 13, t) && edc_capture(&T, A1, H1, 5, t + 30) == 5);
    CHECK(edc_stuck(&T, t + 400, TS, &hid, &n, &f54, &f40, &kill, &est) == 0 && T.st.stuck_hits == 0);
    // 2. the yield came first (edmgcarry): the stuck test finds nothing more to send; the ride is eaten by the yield's credit
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 5, 0x7, 0, 13, t) && edc_yield(&T, H1, t + 100, &n, &f54, &f40) == 1 && n == 5);
    CHECK(edc_stuck(&T, t + 400, TS, &hid, &n, &f54, &f40, &kill, &est) == 0);
    CHECK(edc_capture(&T, A1, H1, 5, t + 3000) == 0);
    // 3. stuck first, then the claim comes to US (no yield) and the hit rides here at last: not sent again
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 5, 0x7, 0, 13, t) && edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(edc_capture(&T, A1, H1, 5, t + 2000) == 0);
    CHECK(edc_capture(&T, A1, H1, 7, t + 2500) == 7);                                          // (our next hit: all of it)
    // 4. stuck first, then the claim goes to a friend (a yield): nothing pending, nothing sent twice
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 5, 0x7, 0, 13, t) && edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(edc_yield(&T, H1, t + 500, &n, &f54, &f40) == 0);
    // ... but a NEW hit after the stuck send still goes at the yield, and only it
    CHECK(edc_note_l(&T, A1, H1, 3, 0x7, 0, 13, t + 600) && edc_yield(&T, H1, t + 700, &n, &f54, &f40) == 1 && n == 3);
    CHECK(edc_capture(&T, A1, H1, 8, t + 3000) == 0 && edc_capture(&T, A1, H1, 2, t + 3100) == 2);
    // 5. a stall longer than the yield credit's 10 s: the stuck credit lives EDC_STUCK_TTL_MS
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 5, 0x7, 0, 13, t) && edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(edc_capture(&T, A1, H1, 5, t + 300 + EDC_TTL_MS + 5000) == 0);
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 5, 0x7, 0, 13, t) && edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(edc_capture(&T, A1, H1, 5, t + 300 + EDC_STUCK_TTL_MS + 1) == 5 && T.st.expired == 1);  // (then it expires as any credit)
}

static void test_kill_estimate(void) {
    uint32_t hid = 0;
    int n = 0, f54 = 0, f40 = 0, kill = 0, est = 0;
    uint64_t t = 400000;
    // a friend's EDMG hits received while ours were stuck did not ride here either: the life we know is lower by them
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 5, 0x7, 0, 13, t));
    edc_remote(&T, H1, 6);
    CHECK(edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1 && n == 5 && est == 7 && kill == 0);
    CHECK(edc_note_l(&T, A1, H1, 2, 0x7, 0, 13, t + 400) && edc_stuck(&T, t + 700, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(n == 2 && est == 2 && kill == 1);                                                    // (13 - 5 - 6 = 2: the 2 kills)
    // a ride clears what was received (it rode in the same call): the next hit reads a fresh life
    CHECK(edc_capture(&T, A1, H1, 1, t + 800) == 0);
    CHECK(edc_note_l(&T, A1, H1, 4, 0x7, 0, 9, t + 900) && edc_stuck(&T, t + 1200, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(n == 4 && est == 9 - 6 && kill == 1);                                                 // (credit 6 of 7 left: 9 - 6 = 3 <= 4)
    // life not read (-1): never a kill flag; a friend's hit for an enemy we have no entry for: nothing kept
    memset(&T, 0, sizeof T);
    edc_remote(&T, H1, 50);
    CHECK(T.e[0].actor == 0);
    CHECK(edc_note_l(&T, A1, H1, 99, 0x7, 0, -1, t) && edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(n == 99 && kill == 0 && est == -1);
    // a hit that does not reach the life: no kill (the owner caps it at life - 1, as any hit that did not kill)
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 12, 0x7, 0, 13, t) && edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    CHECK(n == 12 && kill == 0 && est == 13);
    // edc_forget of another hid: untouched
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 3, 0x7, 0, 13, t));
    edc_forget(&T, A1, H2);
    CHECK(T.e[0].actor == A1);
    // old callers: a plain edc_note keeps life -1 (never a kill flag)
    memset(&T, 0, sizeof T);
    CHECK(edc_note(&T, A1, H1, 3, 0x7, 0, t) && T.e[0].life == -1 && T.e[0].t0 == t);
}

static void test_dead(void) {
    // room s292f r1: both copies stalled on b632842c; copy2's stuck 10 went WITH THE KILL (seq 937), pc got it, then pc's own stuck
    // 10 went with the kill too (seq 33103): each game then took the other for the killer ("a friend's kill": both removed the drops).
    // Now: once a kill went round the room, no stuck hit of that enemy is sent again; it is kept as a credit (its ride here: not sent).
    uint32_t hid = 0;
    int n = 0, f54 = 0, f40 = 0, kill = 0, est = 0;
    uint64_t t = 500000;
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 9, 0x7, 0, 13, t) && edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1 && !kill);
    edc_remote(&T, H1, 15);
    edc_mark_dead(&T, H1, t + 400);                                                            // (his kill arrived)
    CHECK(edc_is_dead(&T, H1, t + 400) && !edc_is_dead(&T, H2, t + 400));
    CHECK(edc_note_l(&T, A1, H1, 10, 0x7, 0, 13, t + 500));
    CHECK(edc_stuck(&T, t + 900, TS, &hid, &n, &f54, &f40, &kill, &est) == 0 && T.st.stuck_dead == 1 && T.st.stuck_kills == 0);
    CHECK(edc_capture(&T, A1, H1, 13, t + 2000) == 0);                                         // (9 + 10 credit: its ride here is not sent)
    // our own kill sent: the same (the s292f "our 9 damage ... WITH THE KILL (life known here -8)" after the kill went)
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 16, 0x7, 0, 13, t) && edc_stuck(&T, t + 300, TS, &hid, &n, &f54, &f40, &kill, &est) == 1 && kill);
    edc_mark_dead(&T, H1, t + 300);
    CHECK(edc_note_l(&T, A1, H1, 9, 0x7, 0, 13, t + 400) && edc_stuck(&T, t + 800, TS, &hid, &n, &f54, &f40, &kill, &est) == 0);
    // after EDC_DEAD_MS it counts again (a Blood Moon respawn under the same HashId)
    CHECK(edc_note_l(&T, A1, H1, 4, 0x7, 0, 13, t + 300 + EDC_DEAD_MS) && edc_stuck(&T, t + 600 + EDC_DEAD_MS, TS, &hid, &n, &f54, &f40, &kill, &est) == 1);
    // the ring: 32 kills, the oldest gives way; marking one again refreshes it
    memset(&T, 0, sizeof T);
    for (uint32_t i = 1; i <= EDC_DEAD_N; i++) edc_mark_dead(&T, 0x1000 + i, t);
    CHECK(edc_is_dead(&T, 0x1001, t + 1) && edc_is_dead(&T, 0x1000 + EDC_DEAD_N, t + 1));
    edc_mark_dead(&T, 0x2000, t + 2);
    CHECK(!edc_is_dead(&T, 0x1001, t + 3) && edc_is_dead(&T, 0x2000, t + 3) && edc_is_dead(&T, 0x1002, t + 3));
    edc_mark_dead(&T, 0, t);
    CHECK(!edc_is_dead(&T, 0, t));
}

static int g_q;
static int q_stub(uint64_t actor) { (void)actor; return g_q; }
static void test_queued(void) {
    // room s292f2 r7: pc hit a goat (Animal_Goat_A, life 100) 7 times: each "damage N ... applied to 72ec7bb118 (life 100 before)", so the
    // hits rode, but BotW took no life, so no capture came, and edmgsend sent them all (12 + 26 + 9 + 16). Now edc_stuck_q asks the exe queue.
    uint32_t hid = 0;
    int n = 0, f54 = 0, f40 = 0, kill = 0, est = 0;
    uint64_t t = 700000;
    memset(&T, 0, sizeof T);
    g_q = 0;
    CHECK(edc_note_l(&T, A1, H1, 12, 0x7, 0, 100, t));
    CHECK(edc_stuck_q(&T, t + 400, TS, q_stub, &hid, &n, &f54, &f40, &kill, &est) == 0 && T.st.stuck_rode == 1 && T.st.stuck_hits == 0);
    CHECK(edc_by_actor(&T, A1)->n == 0 && edc_by_actor(&T, A1)->carried == 0);   // (no credit: a later real capture is sent in full)
    CHECK(edc_capture(&T, A1, H1, 5, t + 500) == 5);
    // still queued (the stall): sent in full
    memset(&T, 0, sizeof T);
    g_q = 21;
    CHECK(edc_note_l(&T, A1, H1, 5, 0x7, 0, 13, t) && edc_note_l(&T, A1, H1, 16, 0x7, 0, 13, t + 100));
    CHECK(edc_stuck_q(&T, t + 400, TS, q_stub, &hid, &n, &f54, &f40, &kill, &est) == 1 && n == 21 && kill && T.st.stuck_rode == 0);
    // partly queued: only that part (and the dropped part is no credit)
    memset(&T, 0, sizeof T);
    g_q = 3;
    CHECK(edc_note_l(&T, A1, H1, 4, 0x7, 0, 13, t) && edc_note_l(&T, A1, H1, 3, 0x7, 0, 13, t + 50));
    CHECK(edc_stuck_q(&T, t + 400, TS, q_stub, &hid, &n, &f54, &f40, &kill, &est) == 0 && T.st.stuck_rode == 1);  // (its clock starts again)
    CHECK(edc_by_actor(&T, A1)->n == 3 && edc_stuck_q(&T, t + 699, TS, q_stub, &hid, &n, &f54, &f40, &kill, &est) == 0);
    CHECK(edc_stuck_q(&T, t + 700, TS, q_stub, &hid, &n, &f54, &f40, &kill, &est) == 1 && n == 3 && !kill && T.st.stuck_rode == 1);
    CHECK(edc_by_actor(&T, A1)->carried == 3);
    // s292f4: a goat's 11 rode (no life), a 26 queued later: at the 11's window only the 26 is left and it is NOT sent then
    memset(&T, 0, sizeof T);
    g_q = 26;
    CHECK(edc_note_l(&T, A1, H1, 11, 0x7, 0, 100, t) && edc_note_l(&T, A1, H1, 26, 0x7, 0, 100, t + 250));
    CHECK(edc_stuck_q(&T, t + 300, TS, q_stub, &hid, &n, &f54, &f40, &kill, &est) == 0 && edc_by_actor(&T, A1)->n == 26);
    g_q = 0;  // (the 26 rides in the next frame)
    CHECK(edc_stuck_q(&T, t + 600, TS, q_stub, &hid, &n, &f54, &f40, &kill, &est) == 0 && T.st.stuck_hits == 0);
    // NULL = the ledger alone (as edc_stuck)
    memset(&T, 0, sizeof T);
    CHECK(edc_note_l(&T, A1, H1, 4, 0x7, 0, 13, t) && edc_stuck_q(&T, t + 400, TS, NULL, &hid, &n, &f54, &f40, &kill, &est) == 1 && n == 4);
}

int main(void) {
    test_x3();
    test_queued();
    test_ride_first();
    test_ttl_and_misc();
    test_round3();
    test_no_double();
    test_kill_estimate();
    test_dead();
    printf("edcarry_test: %d/%d passed\n", runs - fails, runs);
    return fails ? 1 : 0;
}
