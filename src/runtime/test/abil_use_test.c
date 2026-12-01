// host test for runtime/sora_abil_use.h (s293 polish1): the pure rules of Scan / Leaf Bracer / Magic Lock-On; + sora_abil_use2.h (s293 abil2).
//   clang -O1 -g -Wall -Wextra -DSORA_PAB_TEST -Iruntime runtime/test/abil_use_test.c -o build_h/abil_use_test.exe
#include <stdio.h>
#include "sora_abil_use.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) fails++, printf("FAIL line %d: %s\n", __LINE__, #c); } while (0)

int main(void) {
    // the ability ids = the 03system.bin item records (KH2 FM, s293 abdesc.py)
    CHECK(PAB_SCAN == 138 && PAB_LEAF_BRACER == 402 && PAB_MAGIC_LOCKON == 403);
    CHECK(PAB_SP_FIRE == 0 && PAB_SP_BLIZZARD == 1 && PAB_SP_THUNDER == 2 && PAB_SP_CURE == 3 && PAB_SP_MAGNET == 4 && PAB_SP_REFLECT == 5);
    // the keys default OFF
    CHECK(g_scangate == 0 && g_leafbracer == 0 && g_maglockon == 0 && g_pablog == 0);

    // bosses = MK_BOSSES (sora_mickey.h): every Lynel / Hinox / Stalnox / Talus / Molduga / Blight, never the Pebblits
    CHECK(pab_is_boss("Enemy_Lynel_Junior") && pab_is_boss("Enemy_Lynel_Gold"));
    CHECK(pab_is_boss("Enemy_Giant_Junior") && pab_is_boss("Enemy_Giant_Bone"));
    CHECK(pab_is_boss("Enemy_Golem_Senior") && pab_is_boss("Enemy_Golem_Fire_R"));
    CHECK(!pab_is_boss("Enemy_Golem_Little") && !pab_is_boss("Enemy_Golem_Little_Fire"));
    CHECK(pab_is_boss("Enemy_Sandworm") && pab_is_boss("Enemy_SandwormR"));
    CHECK(pab_is_boss("Enemy_SiteBoss_Bow") && pab_is_boss("Enemy_SiteBoss_Spear"));
    CHECK(!pab_is_boss("Enemy_Bokoblin_Junior") && !pab_is_boss("Enemy_Moblin_Dark") && !pab_is_boss("Enemy_Guardian_A"));
    CHECK(!pab_is_boss("") && !pab_is_boss(NULL) && !pab_is_boss("Enemy_Lyne"));

    // Scan: key off = always as before; on = only with Scan, a boss, a duel or as Mickey
    for (int s = 0; s < 2; s++) for (int d = 0; d < 2; d++) for (int b = 0; b < 2; b++) for (int m = 0; m < 2; m++) {
        CHECK(pab_gauge_ok(false, s, d, b, m));
        CHECK(pab_gauge_ok(true, s, d, b, m) == (s || d || b || m));
    }

    // Leaf Bracer: only key + equipped + a Cure cast + no ragdoll
    CHECK(pab_cure_keeps(true, true, true, 0));
    CHECK(pab_cure_keeps(true, true, true, -1));
    CHECK(!pab_cure_keeps(true, true, true, 1));   // a ragdoll still knocks him down
    CHECK(!pab_cure_keeps(false, true, true, 0));  // key off
    CHECK(!pab_cure_keeps(true, false, true, 0));  // not equipped
    CHECK(!pab_cure_keeps(true, true, false, 0));  // another spell / not casting

    // Magic Lock-On: Fire / Blizzard / Thunder / Magnet only, never while locked, never with the key off / not equipped
    int aimed[] = {PAB_SP_FIRE, PAB_SP_BLIZZARD, PAB_SP_THUNDER, PAB_SP_MAGNET}, other[] = {PAB_SP_CURE, PAB_SP_REFLECT, -1, 6};
    for (int i = 0; i < 4; i++) {
        CHECK(pab_maglock_ok(true, true, false, aimed[i]));
        CHECK(!pab_maglock_ok(true, true, true, aimed[i]));
        CHECK(!pab_maglock_ok(false, true, false, aimed[i]));
        CHECK(!pab_maglock_ok(true, false, false, aimed[i]));
        CHECK(!pab_maglock_ok(true, true, false, other[i]));
    }

    // ---- (s293 abil2) batch 2: ids = 03system.bin item records, numbers = sstm (03system.bin+0x1839C) as FUN_140401730 adds them
    CHECK(PAB_COMBINATION_BOOST == 400 && PAB_DRAW == 405 && PAB_JACKPOT == 406 && PAB_ITEM_BOOST == 411 && PAB_DEFENDER == 414 && PAB_DAMAGE_CONTROL == 542);
    CHECK(PAB_DEFENDER_DEF == 3 && PAB_DMGCTL_PCT == 50 && PAB_DMGCTL_FRAC == 0.25f && PAB_DRAW_CM == 125.0f && PAB_JACKPOT_RATE == 1.5f &&
          PAB_ITEM_PCT == 150 && PAB_COMBI_RATE == 0.8f);
    CHECK(g_defender == 1 && g_dmgctl == 1 && g_drawab == 1 && g_jackpot == 1 && g_itemboost == 1 && g_combiboost == 1);  // (s295 + s296: all 6 he verified ON)
    // the key or the ability missing = the input unchanged, for every input
    for (int life = -1; life <= 41; life++)
        for (int pct = 0; pct <= 300; pct += 7) {
            CHECK(pab_def_add(false, true, life, 40) == 0 && pab_def_add(true, false, life, 40) == 0);
            CHECK(pab_dmgctl(false, true, life, 40, pct) == pct && pab_dmgctl(true, false, life, 40, pct) == pct);
        }
    for (int n = -1; n <= 9; n++) {
        CHECK(pab_jackpot_n(false, true, n) == n && pab_jackpot_n(true, false, n) == n);
        CHECK(pab_item_amt(false, true, n) == n && pab_item_amt(true, false, n) == n);
    }
    CHECK(pab_draw_add(false, true, 1.3f) == 0.0f && pab_draw_add(true, false, 1.3f) == 0.0f);
    CHECK(pab_limit_f(false, true, 300.0f) == 300.0f && pab_limit_f(true, false, 300.0f) == 300.0f);

    // Defender: Def +3 while HP cur <= max / 4 (KH2 int division), never at 0 life / no max
    CHECK(pab_def_add(true, true, 10, 40) == 3 && pab_def_add(true, true, 11, 40) == 0 && pab_def_add(true, true, 1, 40) == 3);
    CHECK(pab_def_add(true, true, 3, 13) == 3 && pab_def_add(true, true, 4, 13) == 0);  // 13 / 4 = 3
    CHECK(pab_def_add(true, true, 0, 40) == 0 && pab_def_add(true, true, 1, 0) == 0 && pab_def_add(true, true, 1, 3) == 0);  // 3 / 4 = 0: never
    // Damage Control: (50 x pct + 99) / 100 while HP cur <= (int)(max x 0.25)
    CHECK(pab_dmgctl(true, true, 10, 40, 100) == 50 && pab_dmgctl(true, true, 11, 40, 100) == 100);
    CHECK(pab_dmgctl(true, true, 5, 40, 125) == 63 && pab_dmgctl(true, true, 5, 40, 1) == 1 && pab_dmgctl(true, true, 5, 40, 200) == 100);
    CHECK(pab_dmgctl(true, true, 3, 14, 100) == 50 && pab_dmgctl(true, true, 4, 14, 100) == 100);  // (int)(14 x 0.25) = 3
    CHECK(pab_dmgctl(true, true, 0, 40, 100) == 100 && pab_dmgctl(true, true, 1, 0, 100) == 100);
    // Draw: 125 KH2 cm = 1.25 x g_k u
    CHECK(fabsf(pab_draw_add(true, true, 1.0f) - 1.25f) < 1e-6f && fabsf(pab_draw_add(true, true, 0.8f) - 1.0f) < 1e-6f);
    // Jackpot: ceilf(n x 1.5)
    CHECK(pab_jackpot_n(true, true, 0) == 0 && pab_jackpot_n(true, true, 1) == 2 && pab_jackpot_n(true, true, 2) == 3);
    CHECK(pab_jackpot_n(true, true, 3) == 5 && pab_jackpot_n(true, true, 4) == 6 && pab_jackpot_n(true, true, -2) == -2);
    // Item Boost: ceil(v x 1.5) (FUN_1403c4b80's + 9999), 0 / negative unchanged
    CHECK(pab_item_amt(true, true, 1) == 2 && pab_item_amt(true, true, 2) == 3 && pab_item_amt(true, true, 8) == 12 && pab_item_amt(true, true, 25) == 38);
    CHECK(pab_item_amt(true, true, 0) == 0 && pab_item_amt(true, true, -4) == -4);
    // Combination Boost: the time limit / 0.8
    CHECK(fabsf(pab_limit_f(true, true, 300.0f) - 375.0f) < 0.01f && pab_limit_f(true, true, 0.0f) == 0.0f);

    printf("abil_use: %d checks, %d failed\n", runs, fails);
    return fails != 0;
}
