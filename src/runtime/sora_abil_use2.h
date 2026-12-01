// sora_abil_use2.h (s293 abil2, GLITCHES line 56 batch 2): six more KH2 abilities Sora can learn + equip (AP paid) that did
// nothing. Each rule = KH2 FM's own code + data (VERIFIED s293 from the KH2 FM PC exe, Ghidra, + 03system.bin):
//   FUN_140401730 = KH2's "apply one equipped ability" (callers FUN_1404014a0 <- FUN_1403c1d90, the player status init): it adds
//   an sstm constant to the ability block (status + 0x1d0, FUN_1403d7470 = obj+0x5c0 -> +0x1d0; its defaults: FUN_1404016b0).
//   sstm = 03system.bin's sstm record, data at file 0x1839C (sb/s293/abil2/sstm.py prints it).
//   Defender        414: block+0x34 (u8, default 0) += sstm+0x148 = 3. FUN_1403c12f0 (the damage function): V = Str - Def, then
//                        "if (HP cur <= HP max / 4) V -= that byte" before the Max / Min clamp = Defense +3 while HP <= 1/4.
//   Damage Control  542: block+0x78 (float, default 0) += sstm+0x174 = 0.25. FUN_1403c12f0's last step: "if (HP cur <= (int)(HP max *
//                        that)) dmg = (sstm+0x178 = 50 * dmg + 99) / 100" = half damage while HP <= 1/4 (two equipped: 1/2).
//   Draw            405: block+0x38 (float, default 0) += sstm+0x12c = 125.0. FUN_1403dc500 (the prize "in reach of Sora" test,
//                        called by the prize code FUN_1403f7df0 / FUN_1403f8400 before FUN_1403f8770 draws it in): radius =
//                        DAT_1405b5330 120.0 + that (+ status+0x1c4) KH2 cm, height window DAT_140623bcc 30.0.
//   Jackpot         406: block+0x68 (float, default 0) += sstm+0x15c = 0.5. FUN_1403aba40: rate = DAT_142a11418 (1.0, written by
//                        FUN_1403abab0) + the block+0x68 of each party member; FUN_1403dc170 (the prize drop) gives each of the
//                        9 przt kinds FUN_1403ecef0 = ceilf(przt count x rate) orbs (HP, munny, MP AND Drive: the code scales all
//                        nine; the text names munny, HP and MP). Sora alone (the mod's Donald / Goofy have no abilities) = x1.5.
//   Item Boost      411: block+0x54 (u16, default 0) += sstm+0x164 = 50. FUN_1403f6d00 (the item task's end) passes 100 + that to
//                        FUN_1403c4ab0 -> FUN_1403c4b80: HP / MP heal = (max x item% x pct + 9999) / 10000 (Potion / Ether /
//                        Elixir kinds; the Drive Recovery cases 0x112.. ignore it) = x1.5, rounded up.
//   Combination Boost 400: block+0x64 (float, default 1.0) *= sstm+0x158 = 0.8. FUN_1403d9130 / FUN_1403d9b90: the Limit timer
//                        counts down by dt x that = the Limit's time lasts 1 / 0.8 = 1.25x.
// How each maps into BotW (GUESS where marked):
//   Defender / Damage Control: HP = Link's life in quarter hearts, max = g_hud_life_max (BotW's hearts). Defender adds 3 to Sora's
//     Def in sora_levels.h sl_def_tick (the s109 KH2 Defense on incoming hits; like KH2 it only shows once Str - Def is under the
//     enemy's MaxStr). Damage Control halves the incoming percent that sl_def_tick hands linkpos_hurt_scale_set (every player
//     addDamage but falls; also with khdef 0). GUESS: one copy only (the mod has one row per ability), 1/4 of BotW's max hearts.
//   Draw: the KH2 orbs of sora_orbs.h (s131): their magnet radius (orbmag, our GUESS 4 m) + KH2's 125 cm (x 0.01 x g_k u).
//   Jackpot: sora_orbs.h orb_kill's orb counts (our GUESS tiers; munny only with orbmunny) -> ceil(count x 1.5), all four kinds.
//   Item Boost: the KH2 items = BotW dishes used from the Items page (sora_meals.h / sora_items.h): the HP healed (the dish's own
//     CookEffect0, or the KH2 item percent with kh2itemhp 1) and an Ether's MP -> ceil(x 1.5). Drive Recovery: unchanged (KH2 too).
//   Combination Boost: the party Limits of sora_plimit.h (Comet's hover 300 frames = cmd Time, Duck Flare's lpdftime 300): the
//     time limit / 0.8. GUESS: only the party Limits (the summons' own Limit timers are not touched).
// Live keys, all default OFF (off = exactly the old path: each hook returns its input unchanged, nothing read):
//   defender 1  dmgctl 1  drawab 1  jackpot 1  itemboost 1  combiboost 1   (each needs its ability equipped; debugall / All Abilities = equipped)
//   pablog 1    one line per event ([abil] defender / damage control / draw / jackpot / item boost / combination boost)
// Single player / local only: none of this crosses the net (orbs, items, Limits and the damage scale are all per game).
// The pure part has a host test: runtime/test/abil_use_test.c (-DSORA_PAB_TEST).
#pragma once
#include <math.h>

enum { PAB_COMBINATION_BOOST = 400, PAB_DRAW = 405, PAB_JACKPOT = 406, PAB_ITEM_BOOST = 411, PAB_DEFENDER = 414, PAB_DAMAGE_CONTROL = 542 };
#define PAB_DEFENDER_DEF 3      // sstm+0x148 (VERIFIED)
#define PAB_DMGCTL_FRAC 0.25f   // sstm+0x174 (VERIFIED)
#define PAB_DMGCTL_PCT 50       // sstm+0x178 (VERIFIED)
#define PAB_DRAW_CM 125.0f      // sstm+0x12c (VERIFIED); KH2's own base reach 120 cm (DAT_1405b5330) is NOT used: our base = orbmag
#define PAB_JACKPOT_RATE 1.5f   // 1.0 (DAT_142a11418) + sstm+0x15c 0.5 (VERIFIED), Sora alone
#define PAB_ITEM_PCT 150        // 100 + sstm+0x164 50 (VERIFIED)
#define PAB_COMBI_RATE 0.8f     // sstm+0x158 (VERIFIED)

static int g_defender = 1, g_dmgctl = 1, g_drawab = 1, g_jackpot = 1,  /* (s295: his play + log VERIFIED, default ON) */ g_itemboost = 1 /* (s296: his Roasted Bass 6 -> 9, default ON) */, g_combiboost = 1;  /* (s295: his Comet, log 300 -> 375 frames, default ON) */

// Defender: the Def added for this hit (KH2: HP cur <= HP max / 4, int division)
static int pab_def_add(bool gate, bool eq, int life, int max) { return gate && eq && max > 0 && life > 0 && life <= max / 4 ? PAB_DEFENDER_DEF : 0; }
// Damage Control: the incoming percent (KH2: HP cur <= (int)(HP max x 0.25) -> (50 x dmg + 99) / 100)
static int pab_dmgctl(bool gate, bool eq, int life, int max, int pct) {
    if (!gate || !eq || max <= 0 || life <= 0 || life > (int)((float)max * PAB_DMGCTL_FRAC)) return pct;
    return (PAB_DMGCTL_PCT * pct + 99) / 100;
}
// Draw: metres added to the orb magnet (k = g_k: KH cm -> u is 0.01 x g_k)
static float pab_draw_add(bool gate, bool eq, float k) { return gate && eq ? PAB_DRAW_CM * 0.01f * k : 0.0f; }
// Jackpot: one kind's orb count (KH2 FUN_1403ecef0: ceilf(count x rate))
static int pab_jackpot_n(bool gate, bool eq, int n) { return gate && eq && n > 0 ? (int)ceilf((float)n * PAB_JACKPOT_RATE) : n; }
// Item Boost: a heal amount (quarter hearts or MP), rounded up as FUN_1403c4b80's + 9999
static int pab_item_amt(bool gate, bool eq, int v) { return gate && eq && v > 0 ? (v * PAB_ITEM_PCT + 99) / 100 : v; }
// Combination Boost: a Limit's time limit in frames (the timer runs at 0.8)
static float pab_limit_f(bool gate, bool eq, float f) { return gate && eq && f > 0 ? f / PAB_COMBI_RATE : f; }

#ifndef SORA_PAB_TEST
// ---- the game side (included from sora_abil_use.h after pab_has; needs IN_MICKEY, linkpos_link_life, g_hud_life_max, g_k, LOG)
static bool pab2_has(int id) { return !IN_MICKEY && pab_has(id); }  // (KH2 Mickey has no Abilities page)

// sora_levels.h sl_def_tick: Sora's Def bonus for the nearest enemy's hit (0 = none)
static int pab_def_bonus(void) {
    if (!g_defender) return 0;
    extern int g_hud_life_max;
    static int said = -1;
    int b = pab_def_add(true, pab2_has(PAB_DEFENDER), linkpos_link_life(), g_hud_life_max);
    if (g_pablog && b != said) said = b, LOG("[abil] defender: Def +%d (life %d / %d)\n", b, linkpos_link_life(), g_hud_life_max);
    return b;
}
// sora_levels.h sl_def_tick: the incoming percent after Damage Control
static int pab_dmgctl_pct(int pct) {
    if (!g_dmgctl) return pct;
    extern int g_hud_life_max;
    static int said = -1;
    int life = linkpos_link_life(), r = pab_dmgctl(true, pab2_has(PAB_DAMAGE_CONTROL), life, g_hud_life_max, pct);
    if (g_pablog && (r != pct) != said) said = r != pct, LOG("[abil] damage control: %s (life %d / %d, incoming x%d%% -> x%d%%)\n",
                                                            r != pct ? "ON, damage halved" : "off", life, g_hud_life_max, pct, r);
    return r;
}
// sora_orbs.h orb_tick: metres added to the orb magnet radius
static float pab_draw_m(void) {
    if (!g_drawab) return 0.0f;
    static int said = -1;
    float m = pab_draw_add(true, pab2_has(PAB_DRAW), g_k);
    if (g_pablog && (m > 0) != said) said = m > 0, LOG("[abil] draw: orb magnet +%.2f m\n", m);
    return m;
}
// sora_orbs.h orb_kill: the kill's orb counts
static void pab_jackpot(int *hp, int *mp, int *dr, int *mu) {
    if (!g_jackpot) return;
    bool eq = pab2_has(PAB_JACKPOT);
    int a = *hp, b = *mp, c = *dr, d = *mu;
    *hp = pab_jackpot_n(true, eq, a), *mp = pab_jackpot_n(true, eq, b), *dr = pab_jackpot_n(true, eq, c), *mu = pab_jackpot_n(true, eq, d);
    if (g_pablog && eq) LOG("[abil] jackpot: orbs HP %d->%d MP %d->%d Drive %d->%d munny %d->%d (x%.1f, rounded up)\n", a, *hp, b, *mp, c, *dr, d, *mu, PAB_JACKPOT_RATE);
}
// sora_meals.h / sora_items.h: an item's HP heal (quarter hearts) or MP gain
static int pab_item(int v, const char *what) {
    if (!g_itemboost) return v;
    int r = pab_item_amt(true, pab2_has(PAB_ITEM_BOOST), v);
    if (g_pablog && r != v) LOG("[abil] item boost: %s %d -> %d\n", what, v, r);
    return r;
}
// sora_plimit.h: a party Limit's time limit (frames)
static float pab_limit_time(float f) {
    if (!g_combiboost) return f;
    static int said = -1;
    bool eq = pab2_has(PAB_COMBINATION_BOOST);
    float r = pab_limit_f(true, eq, f);
    if (g_pablog && (int)eq != said) said = eq, LOG("[abil] combination boost: Limit time %.0f -> %.0f frames\n", f, r);
    return r;
}

static bool pab2_live_key(const char *key, int v) {
    if (!strcmp(key, "defender")) g_defender = v != 0, LOG("[abil] defender %d (%s)\n", g_defender, g_defender ? "Defender equipped: Def +3 while life <= 1/4 (KH2 FUN_1403c12f0)" : "no Defender effect, as before");
    else if (!strcmp(key, "dmgctl")) g_dmgctl = v != 0, LOG("[abil] dmgctl %d (%s)\n", g_dmgctl, g_dmgctl ? "Damage Control equipped: hits halved while life <= 1/4" : "no Damage Control effect, as before");
    else if (!strcmp(key, "drawab")) g_drawab = v != 0, LOG("[abil] drawab %d (%s)\n", g_drawab, g_drawab ? "Draw equipped: orb magnet + 125 KH2 cm" : "orb magnet = orbmag, as before");
    else if (!strcmp(key, "jackpot")) g_jackpot = v != 0, LOG("[abil] jackpot %d (%s)\n", g_jackpot, g_jackpot ? "Jackpot equipped: a kill's orbs x1.5, rounded up" : "orb counts as before");
    else if (!strcmp(key, "itemboost")) g_itemboost = v != 0, LOG("[abil] itemboost %d (%s)\n", g_itemboost, g_itemboost ? "Item Boost equipped: items heal HP / MP x1.5, rounded up" : "item heals as before");
    else if (!strcmp(key, "combiboost")) g_combiboost = v != 0, LOG("[abil] combiboost %d (%s)\n", g_combiboost, g_combiboost ? "Combination Boost equipped: party Limits last x1.25" : "Limit times as before");
    else return false;
    return true;
}
#endif
