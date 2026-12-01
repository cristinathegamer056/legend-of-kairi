// sora_abil_use.h (s293 polish1, GLITCHES line 56 "only Guard has an effect so far"): three KH2 abilities that could be
// learned + equipped (AP paid) but did nothing. The rule of each = its own KH2 FM description (03system.bin item record ->
// msg/us/sys.bar, decoded with tools/sorabuild/hud/text/kh2_levels.py; VERIFIED s293, sb/s293/polish1/abdesc.py):
//   Scan          138 (03system.bin+0x1233c, AP 2): "Inspects the target's current HP."
//   Leaf Bracer   402 (03system.bin+0x124d4, AP 1): "Casting Cure on yourself will continue even when attacked."
//   Magic Lock-On 403 (03system.bin+0x124ec, AP 2): "Automatically locks on to a target when casting Fire, Blizzard,
//                                                    Thunder, or Magnet."
// Live keys, all default OFF (off = exactly the old behaviour: the same calls, nothing read):
//   scangate 1    the locked target's KH2 HP gauge shows only with Scan equipped. Always shown without it: a boss (GUESS:
//                 KH2 shows a boss's gauge without Scan; the boss list = sora_mickey.h MK_BOSSES, copied below), a duel
//                 opponent (his HP %), Mickey (KH2 Mickey has no Abilities page). Debug Menu All Abilities / debugall = equipped.
//   leafbracer 1  with Leaf Bracer equipped, a hit while Sora's Cure cast plays keeps the cast (no flinch motion, the heal
//                 still fires; BotW takes the life as before). A ragdoll (BotW's big hit) still knocks him down (GUESS: KH2
//                 has no ragdoll; a body flying with BotW's physics cannot keep casting).
//   maglockon 1   with Magic Lock-On equipped, casting Fire / Blizzard / Thunder / Magnet while not locked locks on (as R1:
//                 the auto target, else the nearest part within reach; lock_on sound + the lock-on camera). GUESS: KH2's
//                 pick is the same as its R1 lock.
//   pablog 1      one line per event (gauge hidden / shown per target, cast kept, lock by the ability)
// Batch 2 (s293 abil2): Defender, Damage Control, Draw, Jackpot, Item Boost, Combination Boost = sora_abil_use2.h (included below).
// The pure part (pab_*_ok, pab_is_boss) has a host test: runtime/test/abil_use_test.c (-DSORA_PAB_TEST).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { PAB_SCAN = 138, PAB_LEAF_BRACER = 402, PAB_MAGIC_LOCKON = 403 };
// sora.c's KH_SPELLS order (enum SPELL_FIRE ..): checked against it below in the game part
enum { PAB_SP_FIRE, PAB_SP_BLIZZARD, PAB_SP_THUNDER, PAB_SP_CURE, PAB_SP_MAGNET, PAB_SP_REFLECT };

static int g_scangate = 0, g_leafbracer = 0, g_maglockon = 0, g_pablog = 0;

// BotW boss classes = sora_mickey.h MK_BOSSES (s110, the main session's pick): Lynel, Hinox + Stalnox, Talus (not the Pebblits),
// Molduga, the four Blights. A copy, not a call: mk_is_boss answers true for everything while the Mickey test switch mkany is on.
static const char *const PAB_BOSSES[] = {"Enemy_Lynel", "Enemy_Giant_", "Enemy_Golem_", "Enemy_Sandworm", "Enemy_SiteBoss_"};
static bool pab_is_boss(const char *n) {
    if (!n || !*n || !strncmp(n, "Enemy_Golem_Little", 18)) return false;
    for (size_t i = 0; i < sizeof PAB_BOSSES / sizeof *PAB_BOSSES; i++)
        if (!strncmp(n, PAB_BOSSES[i], strlen(PAB_BOSSES[i]))) return true;
    return false;
}
// Scan: may the locked target's gauge show? (gate = scangate)
static bool pab_gauge_ok(bool gate, bool scan, bool duel, bool boss, bool mickey) { return !gate || scan || duel || boss || mickey; }
// Leaf Bracer: does this hit keep the Cure cast? (casting_cure = SP_MAGIC with Cure; ragdoll = linkpos_link_ragdoll())
static bool pab_cure_keeps(bool gate, bool leaf, bool casting_cure, int ragdoll) { return gate && leaf && casting_cure && ragdoll <= 0; }
// Magic Lock-On: does this cast lock on? (locked = the R1 lock is already on)
static bool pab_maglock_ok(bool gate, bool equipped, bool locked, int spell) {
    return gate && equipped && !locked && (spell == PAB_SP_FIRE || spell == PAB_SP_BLIZZARD || spell == PAB_SP_THUNDER || spell == PAB_SP_MAGNET);
}

#ifdef SORA_PAB_TEST
#include "sora_abil_use2.h"  // (s293 abil2: Defender / Damage Control / Draw / Jackpot / Item Boost / Combination Boost, its pure part)
#endif

#ifndef SORA_PAB_TEST
// ---- the game side (included from sora.c after the cast state C; needs AB / ab_on / ab_all, g_abilfix, IN_MICKEY, Target,
// target_of / target_lock, g_lock, g_targets_on, linkpos_enemy_name, sora_sfx_event, LOG)
_Static_assert(PAB_SP_FIRE == SPELL_FIRE && PAB_SP_THUNDER == SPELL_THUNDER && PAB_SP_CURE == SPELL_CURE && PAB_SP_MAGNET == SPELL_MAGNET,
               "pab spell ids = KH_SPELLS order");
static bool pab_has(int id) { return ab_all() || ab_on(AB.on, id); }  // (ab_on: an appended row with abilfix 0 = not there)
#include "sora_abil_use2.h"  // (s293 abil2: batch 2, keys defender / dmgctl / drawab / jackpot / itemboost / combiboost)

// The gauge's max life for the locked target: lmax as it is, or 0 (hidden) when scangate wants Scan and it is not equipped.
static int32_t pab_gauge_max(uint64_t actor, bool duel, int32_t lmax) {
    if (!g_scangate || lmax <= 0) return lmax;
    static uint64_t last;      // the target of the last answer (the name is read once per new target)
    static bool last_boss;
    static int said = -1;      // pablog: the last logged answer (per target)
    bool scan = pab_has(PAB_SCAN);
    if (actor != last) {
        char nm[64] = {0};
        last = actor, last_boss = !duel && linkpos_enemy_name(actor, nm, (int)sizeof nm) && pab_is_boss(nm), said = -1;
        if (g_pablog) LOG("[abil] scan: target %llx %s%s\n", (unsigned long long)actor, nm[0] ? nm : duel ? "(duel)" : "(no name)", last_boss ? " = boss" : "");
    }
    bool ok = pab_gauge_ok(true, scan, duel, last_boss, IN_MICKEY);
    if (g_pablog && said != (int)ok) said = ok, LOG("[abil] scan: gauge %s (Scan %s%s%s)\n", ok ? "shown" : "HIDDEN", scan ? "equipped" : "not equipped",
                                           last_boss ? ", boss" : "", duel ? ", duel" : "");
    return ok ? lmax : 0;
}

// Leaf Bracer: true = this hit's flinch is skipped (the caller still counts the hit)
static bool pab_cure_hit_kept(bool casting_cure, int ragdoll) {
    if (!pab_cure_keeps(g_leafbracer != 0, g_leafbracer && pab_has(PAB_LEAF_BRACER), casting_cure, ragdoll)) return false;
    if (g_pablog) LOG("[abil] leaf bracer: hit during Cure, the cast goes on\n");
    return true;
}

// Magic Lock-On: at the cast start (before turn_to_lock_once), lock on as R1 would
static void pab_cast_lock(const Target *t, int n, int spell) {
    if (!pab_maglock_ok(g_maglockon != 0, g_maglockon && g_targets_on && pab_has(PAB_MAGIC_LOCKON), g_lock.locked, spell)) return;
    const Target *cur = g_lock.actor ? target_of(t, n, g_lock.actor) : NULL;
    const Target *p = cur ? cur : target_lock(t, n);
    if (!p) { if (g_pablog) LOG("[abil] magic lock-on: no target in reach\n"); return; }
    g_lock.actor = p->actor, g_lock.locked = true, g_lock.timer = 0;
    sora_sfx_event("lock_on", 1);
    LOG("[sora] lock-on %llx (%.0f cm surface, Magic Lock-On, %s)\n", (unsigned long long)p->actor, target_surface(p), cur ? "auto target" : "search");
}

// live keys (sora.c's set handler): true = taken
static bool pab_live_key(const char *key, int v) {
    if (!strcmp(key, "scangate")) g_scangate = v != 0, LOG("[abil] scangate %d (%s)\n", g_scangate, g_scangate ? "the target's HP gauge needs Scan equipped (bosses, duels, Mickey: always)" : "the gauge always shows, as before");
    else if (!strcmp(key, "leafbracer")) g_leafbracer = v != 0, LOG("[abil] leafbracer %d (%s)\n", g_leafbracer, g_leafbracer ? "Leaf Bracer equipped: a hit does not stop Cure (a ragdoll still does)" : "a hit stops Cure, as before");
    else if (!strcmp(key, "maglockon")) g_maglockon = v != 0, LOG("[abil] maglockon %d (%s)\n", g_maglockon, g_maglockon ? "Magic Lock-On equipped: Fire / Blizzard / Thunder / Magnet lock on" : "casting never locks on, as before");
    else if (!strcmp(key, "pablog")) g_pablog = v != 0, LOG("[abil] pablog %d\n", g_pablog);
    else if (pab2_live_key(key, v)) {}  // (s293 abil2)
    else return false;
    return true;
}
#endif
