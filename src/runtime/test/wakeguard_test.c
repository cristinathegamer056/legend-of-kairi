// wakeguard_test.c (s293 lootcrash): sora_wake_guard.h, the rule for BotW's actor wake (objs_wake), on a fake guest memory
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/wakeguard_test.c -o build_h/wakeguard_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sora_wake_guard.h"

static int g_n, g_fail;
#define CHECK(c, ...) do { g_n++; if (!(c)) { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// fake guest memory: one page of "actor" + one of "root AI"; reads outside = false (as sw_api read)
#define BASE 0x7100000000ull
static uint8_t g_mem[0x2000];
static uint64_t g_hole_lo, g_hole_hi;  // (a range that reads as unreadable)
static bool fake_rd(uint64_t a, void *out, size_t n) {
    if (a < BASE || a + n > BASE + sizeof g_mem) return false;
    if (a < g_hole_hi && a + n > g_hole_lo) return false;
    memcpy(out, g_mem + (a - BASE), n);
    return true;
}
#define ACTOR (BASE + 0x0)
#define ROOT (BASE + 0x1000)
static void put8(uint64_t a, uint8_t v) { g_mem[a - BASE] = v; }
static void put32(uint64_t a, uint32_t v) { memcpy(g_mem + (a - BASE), &v, 4); }
static void put64(uint64_t a, uint64_t v) { memcpy(g_mem + (a - BASE), &v, 8); }
static void actor(int state, uint64_t root, uint32_t n, uint64_t tab) {
    memset(g_mem, 0, sizeof g_mem), g_hole_lo = g_hole_hi = 0;
    put8(ACTOR + SWG_STATE, (uint8_t)state), put64(ACTOR + SWG_ROOT_AI, root);
    put32(ROOT + SWG_AI_N, n), put64(ROOT + SWG_AI_TAB, tab);
}

int main(void) {
    int why;
    // ---- the pure rule ----
    CHECK(swg_rule(1, 0, false, 0, 0, &why) == SWG_AWAKE && why == SWGR_NONE, "awake: nothing to wake");
    CHECK(swg_rule(1, ROOT, true, 0, 0, &why) == SWG_AWAKE, "awake with an empty root AI: still nothing called (as today)");
    CHECK(swg_rule(2, 0, false, 0, 0, &why) == SWG_WAKE, "asleep, no root AI: the game's hook skips the AI: woken");
    CHECK(swg_rule(2, ROOT, true, 3, ROOT + 0x100, &why) == SWG_WAKE && why == SWGR_NONE, "asleep, AI built: woken");
    CHECK(swg_rule(0, ROOT, true, 3, ROOT + 0x100, &why) == SWG_REFUSE && why == SWGR_MAKING, "state 0 (still being made): refused");
    CHECK(swg_rule(0, 0, false, 0, 0, &why) == SWG_REFUSE && why == SWGR_MAKING, "state 0, no AI: refused");
    CHECK(swg_rule(3, 0, false, 0, 0, &why) == SWG_REFUSE && why == SWGR_DELETING, "state 3: refused (the game's wake returns at once anyway)");
    CHECK(swg_rule(-1, 0, false, 0, 0, &why) == SWG_REFUSE && why == SWGR_UNREAD, "unreadable: refused");
    for (int s = 4; s < 256; s++) CHECK(swg_rule(s, 0, false, 0, 0, &why) == SWG_REFUSE && why == SWGR_STATE, "unknown state %d: refused", s);
    CHECK(swg_rule(2, ROOT, true, 0, 0, &why) == SWG_REFUSE && why == SWGR_AI, "THE CRASH: asleep, root AI count 0 table NULL: refused");
    CHECK(swg_rule(2, ROOT, true, 0, ROOT + 0x100, &why) == SWG_REFUSE && why == SWGR_AI, "count 0, table set: refused");
    CHECK(swg_rule(2, ROOT, true, 2, 0, &why) == SWG_REFUSE && why == SWGR_AI, "count 2, table NULL: refused");
    CHECK(swg_rule(2, ROOT, false, 2, ROOT + 0x100, &why) == SWG_REFUSE && why == SWGR_AI, "root AI fields unreadable: refused");
    CHECK(swg_rule(2, 0, false, 0, 0, NULL) == SWG_WAKE, "why may be NULL");
    for (int w = SWGR_NONE; w <= SWGR_AI; w++) CHECK(swg_why_txt(w) && swg_why_txt(w)[0], "text %d", w);

    // ---- through the reader (the fields at the VERIFIED 1.9.0 offsets) ----
    actor(2, ROOT, 4, ROOT + 0x200);
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_WAKE, "asleep + AI built -> woken");
    actor(2, ROOT, 0, 0);
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_REFUSE && why == SWGR_AI, "the crash case through memory: refused");
    actor(0, ROOT, 0, 0);
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_REFUSE && why == SWGR_MAKING, "state 0 through memory: refused");
    actor(2, 0, 0, 0);
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_WAKE, "asleep, root AI pointer 0: woken (the game skips the AI part)");
    actor(1, ROOT, 0, 0);
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_AWAKE, "awake: nothing called");
    actor(3, ROOT, 4, ROOT + 0x200);
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_REFUSE && why == SWGR_DELETING, "deleting through memory: refused");
    actor(2, ROOT, 4, ROOT + 0x200);
    CHECK(swg_check(fake_rd, 0, &why) == SWG_REFUSE && why == SWGR_UNREAD, "actor 0: refused, nothing read");
    CHECK(swg_check(fake_rd, BASE + 0x10000, &why) == SWG_REFUSE && why == SWGR_UNREAD, "actor outside memory: refused");
    actor(2, BASE + 0x1ff8, 0, 0);  // (a root AI whose +0x28 lies outside the fake memory)
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_REFUSE && why == SWGR_AI, "root AI fields outside memory: refused");
    actor(2, ROOT, 4, ROOT + 0x200), g_hole_lo = ACTOR + SWG_ROOT_AI, g_hole_hi = ACTOR + SWG_ROOT_AI + 8;
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_REFUSE && why == SWGR_UNREAD, "the root AI pointer unreadable: refused");
    actor(2, ROOT, 4, ROOT + 0x200), g_hole_lo = ROOT + SWG_AI_TAB, g_hole_hi = ROOT + SWG_AI_TAB + 8;
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_REFUSE && why == SWGR_AI, "the children table unreadable: refused");
    actor(2, ROOT, 4, ROOT + 0x200), g_hole_lo = ACTOR + SWG_STATE, g_hole_hi = ACTOR + SWG_STATE + 1;
    CHECK(swg_check(fake_rd, ACTOR, &why) == SWG_REFUSE && why == SWGR_UNREAD, "the state byte unreadable: refused");
    // the offsets themselves (the 1.9.0 disassembly: wake 0x7001515988 reads +0x64 / +0x78, the hook reads +0x558, the AI +0x28 / +0x30)
    CHECK(SWG_STATE == 0x64 && SWG_ROOT_AI == 0x558 && SWG_AI_N == 0x28 && SWG_AI_TAB == 0x30, "offsets");

    printf("wakeguard_test: %d checks, %d failed: %s\n", g_n, g_fail, g_fail ? "FAIL" : "PASS");
    return g_fail != 0;
}
