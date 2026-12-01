// host test for runtime/sora_net_maglife_core.h (s311 sync311, netmaglife): a friend's breakable we follow gets a big life
// once, its own back at the end; a hit in between only lowers the big one; his break (or ours: life 0) leaves it alone; a gone
// actor / a load writes nothing; a new actor at the same address is not put back; the table's limit.
// (s311 magbody) + runtime/sora_net_magbody_core.h (netmagbody): which frames go through the body, which warp; key 0 = always the
// warp (today); the jump cap; the once-per-mode log line; the rx text (fix311lab log-only bug).
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/maglife_test.c -o build_h/maglife_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "sora_net_maglife_core.h"
#include "sora_net_magbody_core.h"
#include <math.h>

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

// a fake game: 16 actors at 0x1000 * (i + 1), each with a life; writes counted, a refusing write per actor
#define NA 16
static int32_t life[NA];
static bool readable[NA] = {0}, wr_refuse[NA];
static int writes;
static int ix(uint64_t a) { return a && a % 0x1000 == 0 && a / 0x1000 <= NA ? (int)(a / 0x1000) - 1 : -1; }
static bool rd(uint64_t a, int32_t *v) { int i = ix(a); if (i < 0 || !readable[i]) return false; *v = life[i]; return true; }
static bool wr(uint64_t a, int32_t v) { int i = ix(a); if (i < 0 || wr_refuse[i]) return false; life[i] = v, writes++; return true; }
static uint64_t A(int i) { return 0x1000ull * (uint64_t)(i + 1); }
static void reset(void) {
    for (int i = 0; i < NA; i++) life[i] = 20, readable[i] = true, wr_refuse[i] = false;
    writes = 0;
}

static void basic(void) {
    NmlTab t; memset(&t, 0, sizeof t); reset();
    CHECK(nml_begin(&t, A(0), 7, 11, rd, wr) == NML_BEGUN);
    CHECK(life[0] == NML_BIG && nml_has(&t, A(0)) && nml_count(&t) == 1 && t.begun == 1);
    CHECK(nml_begin(&t, A(0), 7, 11, rd, wr) == NML_ALREADY && writes == 1);  // (once, never every frame)
    life[0] -= 20;  // (the s300 lift: one impulse hit of 20 in our world)
    CHECK(life[0] > 0);  // (not broken)
    CHECK(nml_end(&t, A(0), true, rd, wr) == NML_RESTORED && life[0] == 20 && !nml_has(&t, A(0)) && t.restored == 1);
    CHECK(nml_end(&t, A(0), true, rd, wr) == NML_NONE);  // (not guarded any more)
}

static void his_break(void) {  // his NET_OBJEV BREAK: the guard ends first, then linkpos_break_hit(life) breaks ours
    NmlTab t; memset(&t, 0, sizeof t); reset();
    life[1] = 40;
    nml_begin(&t, A(1), 7, 12, rd, wr);
    CHECK(nml_end(&t, A(1), true, rd, wr) == NML_RESTORED && life[1] == 40);
    int n = 40; life[1] = life[1] > n ? life[1] - n : 0;  // (linkpos_break_hit(actor, e->life))
    CHECK(life[1] == 0);
    // the near list may have seen the big life: break_hit(NML_BIG) after the end still gives 0
    reset(); life[1] = 40; nml_begin(&t, A(1), 7, 12, rd, wr);
    nml_end(&t, A(1), true, rd, wr);
    n = NML_BIG; life[1] = life[1] > n ? life[1] - n : 0;
    CHECK(life[1] == 0);
}

static void edges(void) {
    NmlTab t; memset(&t, 0, sizeof t); reset();
    life[2] = 0;  // (breaking already)
    CHECK(nml_begin(&t, A(2), 1, 1, rd, wr) == NML_REFUSED && writes == 0);
    life[2] = NML_BIG;  // (not a crate's life)
    CHECK(nml_begin(&t, A(2), 1, 1, rd, wr) == NML_REFUSED);
    readable[3] = false;
    CHECK(nml_begin(&t, A(3), 1, 1, rd, wr) == NML_REFUSED);
    wr_refuse[4] = true;
    CHECK(nml_begin(&t, A(4), 1, 1, rd, wr) == NML_REFUSED && !nml_has(&t, A(4)));
    CHECK(nml_begin(&t, 0, 1, 1, rd, wr) == NML_REFUSED);
    CHECK(t.refused == 5);
    // broke in our world anyway (life 0 at the end): nothing written
    reset(); memset(&t, 0, sizeof t);
    nml_begin(&t, A(5), 1, 5, rd, wr);
    life[5] = 0; writes = 0;
    CHECK(nml_end(&t, A(5), true, rd, wr) == NML_BROKE && life[5] == 0 && writes == 0 && t.broke == 1);
    // someone wrote a low value in between: never raised back to its own
    nml_begin(&t, A(6), 1, 6, rd, wr);
    life[6] = 3;
    CHECK(nml_end(&t, A(6), true, rd, wr) == NML_RESTORED && life[6] == 3);
    CHECK(nml_back(20, NML_BIG - 20) == 20 && nml_back(20, 5) == 5 && nml_back(20, 0) == 0 && nml_back(20, -4) == 0);
    // gone (deleted / another proc unit): nothing written
    nml_begin(&t, A(7), 1, 7, rd, wr);
    writes = 0;
    CHECK(nml_end(&t, A(7), false, rd, wr) == NML_GONE && writes == 0 && life[7] == NML_BIG && t.gone == 1);
    // a new actor at the same address (another id): the stale entry dropped unwritten, the new one guarded with its own life
    nml_begin(&t, A(8), 1, 8, rd, wr);
    life[8] = 30;  // (the new actor's own life)
    CHECK(nml_begin(&t, A(8), 1, 9, rd, wr) == NML_BEGUN && life[8] == NML_BIG);
    CHECK(nml_end(&t, A(8), true, rd, wr) == NML_RESTORED && life[8] == 30);
    // a load: every guard dropped, nothing written
    nml_begin(&t, A(9), 1, 9, rd, wr), nml_begin(&t, A(10), 1, 10, rd, wr);
    writes = 0;
    nml_drop_all(&t);
    CHECK(nml_count(&t) == 0 && writes == 0);
}

static void full(void) {
    NmlTab t; memset(&t, 0, sizeof t); reset();
    for (int i = 0; i < NML_N; i++) CHECK(nml_begin(&t, A(i), 1, (uint32_t)i, rd, wr) == NML_BEGUN);
    CHECK(nml_begin(&t, A(NML_N), 1, 99, rd, wr) == NML_REFUSED && t.full == 1 && life[NML_N] == 20);
    CHECK(nml_end(&t, A(3), true, rd, wr) == NML_RESTORED);
    CHECK(nml_begin(&t, A(NML_N), 1, 99, rd, wr) == NML_BEGUN && nml_count(&t) == NML_N);
    for (int i = 0; i <= NML_N; i++) nml_end(&t, A(i), true, rd, wr);
    for (int i = 0; i <= NML_N; i++) CHECK(life[i] == 20);
}

// (s311 magbody) netmagbody's pick
static void body_pick(void) {
    float j = nmg_jump_m(NMG_JUMP_CM_DEF);
    CHECK(fabsf(j - 1.0f) < 1e-6f);
    // key 0 = the warp, whatever else (today's path: same calls)
    float gaps[] = {0.0f, 0.005f, 0.5f, 1.0f, 2.85f, 100.0f, NAN, INFINITY};
    for (size_t i = 0; i < sizeof gaps / sizeof *gaps; i++) {
        CHECK(nmg_pick(false, true, gaps[i], j) == NMG_WARP);
        CHECK(nmg_pick(false, false, gaps[i], j) == NMG_WARP);
        CHECK(nmg_pick(true, false, gaps[i], j) == NMG_WARP);  // (not guarded by netmaglife: a velocity could break it: the warp)
    }
    // key 1 + guarded: through its body, also when already there (it hangs where he holds it)
    CHECK(nmg_pick(true, true, 0.0f, j) == NMG_BODY);
    CHECK(nmg_pick(true, true, 0.005f, j) == NMG_BODY);
    CHECK(nmg_pick(true, true, 0.5f, j) == NMG_BODY);
    CHECK(nmg_pick(true, true, 1.0f, j) == NMG_BODY);           // (the cap itself: still a velocity)
    CHECK(nmg_pick(true, true, 1.0001f, j) == NMG_JUMP);
    CHECK(nmg_pick(true, true, 2.848f, j) == NMG_JUMP);         // (fix311lab's biggest frame)
    CHECK(nmg_pick(true, true, NAN, j) == NMG_JUMP);            // (ours unreadable: no velocity from it)
    CHECK(nmg_pick(true, true, INFINITY, j) == NMG_JUMP);
    // the cap's key, clamped
    CHECK(nmg_jump_m(0) == nmg_jump_m(NMG_JUMP_CM_MIN) && nmg_jump_m(-5) == nmg_jump_m(NMG_JUMP_CM_MIN));
    CHECK(nmg_jump_m(99999) == nmg_jump_m(NMG_JUMP_CM_MAX));
    CHECK(nmg_clamp_cm(5) == NMG_JUMP_CM_MIN && nmg_clamp_cm(250) == 250 && nmg_clamp_cm(5000) == NMG_JUMP_CM_MAX);
    CHECK(nmg_pick(true, true, 2.0f, nmg_jump_m(250)) == NMG_BODY && nmg_pick(true, true, 0.2f, nmg_jump_m(10)) == NMG_JUMP);
    // magslamguard's hold: the body path drives to the held place, the warp path leaves it (as before)
    CHECK(nmg_guard_drive(NMG_BODY) && nmg_guard_drive(NMG_JUMP) && !nmg_guard_drive(NMG_WARP));
}
// (s311 magbody) a follow replayed: a swing at 20 Hz records into a 60 fps follower (the target steps every 3 frames), one
// bunched frame (2 records), one stream jump (lost records), then the guard ends (his break): body, body, ..., one warp, body, warp
static void body_replay(void) {
    float j = nmg_jump_m(NMG_JUMP_CM_DEF);
    // gap per frame: our copy reaches the target in one step, so the gap is his step at a new record and ~0 between
    float gap[] = {0.0f, 0.35f, 0.0f, 0.0f, 0.4f, 0.0f, 0.0f, 0.8f /* bunched */, 0.0f, 2.54f /* jump */, 0.3f, 0.0f, 0.2f};
    int n = (int)(sizeof gap / sizeof *gap), body = 0, jumps = 0, warps = 0;
    for (int i = 0; i < n; i++) {
        bool guarded = i < n - 1;  // (the last frame: his break ended the guard)
        int how = nmg_pick(true, guarded, gap[i], j);
        body += how == NMG_BODY, jumps += how == NMG_JUMP, warps += how == NMG_WARP;
    }
    CHECK(body == 11 && jumps == 1 && warps == 1);
    // key 0, the same frames: the old warp every frame it is off his place (the glue's > 1 cm test, unchanged)
    int old = 0;
    for (int i = 0; i < n; i++) old += nmg_pick(false, true, gap[i], j) == NMG_WARP && gap[i] > 0.01f;
    CHECK(old == 6);
}
// (s311 magbody) the follow's line: once per mode per follow (the PASS line prints even after the rx line)
static void body_say(void) {
    uint8_t said = 0;
    CHECK(nmg_say(&said, NMG_WARP) && !nmg_say(&said, NMG_WARP));
    CHECK(nmg_say(&said, NMG_BODY) && !nmg_say(&said, NMG_BODY));
    CHECK(!nmg_say(&said, NMG_JUMP));  // (a jump says its own line)
    said = 0;
    CHECK(!nmg_say(&said, NMG_JUMP) && said == 0 && nmg_say(&said, NMG_BODY) && said == 2);
}
static void body_rx_txt(void) {
    CHECK(!strcmp(nmg_rx_txt(true, true, false, false), "a breakable: ours stays, put there once his rests"));  // (netmagbrk 0: as before)
    CHECK(!strcmp(nmg_rx_txt(false, true, true, true), "a breakable, ours follows (netobjsbrkfol 1)"));
    CHECK(!strcmp(nmg_rx_txt(false, false, true, true), "ours follows"));
    CHECK(strstr(nmg_rx_txt(true, true, true, false), "warped to his place every frame (netmagbrk)") != NULL);
    CHECK(strstr(nmg_rx_txt(true, true, true, true), "through its body (netmagbody") != NULL);
    CHECK(strstr(nmg_rx_txt(true, true, true, false), "ours stays") == NULL);  // (fix311lab: the wrong text with netmagbrk 1)
}

int main(void) {
    basic(), his_break(), edges(), full();
    body_pick(), body_replay(), body_say(), body_rx_txt();
    printf("maglife_test: %d/%d passed%s\n", runs - fails, runs, fails ? " - FAILED" : "");
    return fails ? 1 : 0;
}
