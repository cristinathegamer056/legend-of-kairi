// sora_armfix_core.h (s293 armor): one worn mark per armor slot, the pure half (host-tested in runtime/test/armor_test.c).
// The game half is sora_armfix.h (pouch walk, the byte write, the exe calls).
//
// The bug (user's 0.2.4 play test "it showed all botw armor equipped in the botw menu"; lab s293 splab item 3: three KH2 Head
// picks = "worn marks 3 1 1"): the KH2 Equipment picker equips with BotW's PauseMenuDataMgr equip(mgr, item) 1.9.0
// 0x7100d9a4e0. VERIFIED (headless Ghidra, sb/s293/armor/ghidra/out/eq.c): it clears +0x24 (worn) on the items of the
// same type ONLY while its pouch walk sees types < 4 (it stops at the first item of type >= 4), then sets the item's +0x24
// and refreshes the lists (0x7100d92954). Weapons 0 / bows 1 / arrows 2 / shields 3 are cleared; armor 4 / 5 / 6 never is
// (BotW's quick selector, its only caller, never equips armor). So every KH2 armor pick added a mark.
// The fix: clear the other marks of that armor type first (the same byte write BotW's walk does for types < 4), then the
// same equip call (which marks the piece + refreshes the lists, under the pouch lock), and put the marks back if it fails.
//
// Which piece to keep when a save already has several marks in one slot: BotW's apply-from-save 1.9.0 0x7100d969d0
// ("PauseMenuDataMgr_FromSaveData", sb/s293/armor/ghidra/out/menu.c) walks the pouch and stores each worn item in its
// slot, so the LAST worn piece in pouch order is the one it requests (requestCreateArmor) = draws after a load. VERIFIED
// static. The KH2 menu's Head / Body / Legs rows show that same piece (sora_camp.h: the last worn one). If exactly one worn
// piece is the one Link draws right now (exe linkpos_link_armor), keep that one instead (= what the player sees).
// What BotW's Defense counts with several marks was not measured (GUESS: it may count them all).
#pragma once
#include <stdint.h>
#include <string.h>

// worn marks among n pieces
static int armfix_marks(const uint8_t *eq, int n) {
    int m = 0;
    for (int i = 0; i < n; i++) m += eq[i] != 0;
    return m;
}

// A slot with several marks: the index to keep. drawn[0..nd) = actor names Link draws now (any slot, any order).
// Exactly one worn piece drawn -> that one; else the last worn piece in pouch order (BotW's 0x7100d969d0 rule). -1 = none worn.
static int armfix_keep(const uint8_t *eq, const char (*actor)[40], int n, const char (*drawn)[40], int nd) {
    int last = -1, hit = -1, nhit = 0;
    for (int i = 0; i < n; i++) {
        if (!eq[i]) continue;
        last = i;
        for (int d = 0; d < nd; d++)
            if (actor[i][0] && !strcmp(actor[i], drawn[d])) { if (hit != i) nhit++; hit = i; break; }
    }
    return nhit == 1 ? hit : last;
}

// A KH2 pick of piece `target` (pouch item address): the indices whose mark must go first (worn, not the target). -> count.
static int armfix_plan_pick(const uint64_t *item, const uint8_t *eq, int n, uint64_t target, int *clear, int max) {
    int c = 0;
    for (int i = 0; i < n && c < max; i++)
        if (eq[i] && item[i] != target) clear[c++] = i;
    return c;
}

// A slot to repair: the indices whose mark must go (worn, not keep). -> count (0 when the slot has 0 / 1 marks).
static int armfix_plan_repair(const uint8_t *eq, int n, int keep, int *clear, int max) {
    if (armfix_marks(eq, n) < 2 || keep < 0 || keep >= n) return 0;
    int c = 0;
    for (int i = 0; i < n && c < max; i++)
        if (eq[i] && i != keep) clear[c++] = i;
    return c;
}
