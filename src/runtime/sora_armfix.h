// sora_armfix.h (s293 armor): one worn mark per armor slot, the game half. Why + the rules: sora_armfix_core.h.
// Included by sora_wpn.h (needs rd_ok, sora_sites, LOG from sora.c above it).
//   armfix_equip(type, item, actor, eq)  a KH2 armor pick (pouch type 4..6): the slot's other worn marks off, then the same
//                                        equip call as before (eq = the exe's linkpos_pouch_equip), marks back if it fails.
//                                        Plain bug fix, always on (no key): the old call alone left every earlier mark.
//   armfix_repair(eq)                    the KH2 menu opens: a slot with 2+ marks (an old save) keeps one (core rules).
//                                        Live key "armfix" (default 1 = on, 0 = off = no repair, as before s293).
#pragma once
#include <stdint.h>
#include "sora_armfix_core.h"

static int g_armfix = 1;  // (s293) 1 = the KH2 menu open repairs a slot with several worn marks; live "set armfix 0|1"
#define ARMFIX_MAX 128    // pieces per slot read (the armor pouch holds 100 in all; s293 review F3: was 64)

// the pouch's items of one pouch type (any name, known to sora_armor_tab.h or not), in pouch order -> count
static int armfix_pouch_type(int type, uint64_t *item, uint8_t *eq, char (*actor)[40], int max) {
    uint64_t got = sora_sites()->pmdm_got;
    if (!got || !rd_ok(got, 8)) return -1;
    uint64_t pp = *(const uint64_t *)(uintptr_t)got;
    if (!rd_ok(pp, 8)) return -1;
    uint64_t mgr = *(const uint64_t *)(uintptr_t)pp;
    if (!rd_ok(mgr + 0x68, 0x18) || *(const int32_t *)(uintptr_t)(mgr + 0x7c) != 8) return -1;
    uint64_t head = mgr + 0x68, nd = *(const uint64_t *)(uintptr_t)(head + 8);
    int n = 0;
    for (int k = 0; k < 1000 && nd && nd != head && n < max; k++) {
        uint64_t it = nd - 8;
        if (!rd_ok(it, 0x90)) break;
        nd = *(const uint64_t *)(uintptr_t)(nd + 8);
        if (*(const int32_t *)(uintptr_t)(it + 0x18) != type) continue;
        uint64_t sp = *(const uint64_t *)(uintptr_t)(it + 0x30);
        int i = 0;
        if (rd_ok(sp, 1))
            for (; i < 39 && rd_ok(sp + (uint64_t)i, 1) && ((const char *)(uintptr_t)sp)[i]; i++) actor[n][i] = ((const char *)(uintptr_t)sp)[i];
        actor[n][i] = 0;
        item[n] = it, eq[n] = *(const uint8_t *)(uintptr_t)(it + 0x24) != 0;
        n++;
    }
    return n;
}
// the worn mark byte (+0x24) of a pouch item still of that type: the same write BotW's equip 0x7100d9a4e0 does for types < 4
static void armfix_set_mark_(uint64_t it, int type, uint8_t v) {
    if (rd_ok(it, 0x90) && *(const int32_t *)(uintptr_t)(it + 0x18) == type) *(volatile uint8_t *)(uintptr_t)(it + 0x24) = v;
}
// Link's drawn armor actors now (exe linkpos_link_armor, s120); 0 = old exe / nothing seen
static int armfix_drawn_(char (*out)[40], int max) {
    static int (*get)(char (*)[40], int);
    static int bound;
    if (!bound) bound = 1, get = (int (*)(char (*)[40], int))(void *)GetProcAddress(GetModuleHandleA(NULL), "linkpos_link_armor");
    int n = get ? get(out, max) : 0;
    return n < 0 ? 0 : n > max ? max : n;
}

typedef int (*ArmfixEquipFn)(uint64_t, const char *);
static int armfix_equip(int type, uint64_t item, const char *actor, ArmfixEquipFn eq_fn) {
    if (!eq_fn) return -9;
    static uint64_t it[ARMFIX_MAX];
    static uint8_t eq[ARMFIX_MAX];
    static char ac[ARMFIX_MAX][40];
    int clr[ARMFIX_MAX], nc = 0;
    int n = type >= 4 && type <= 6 ? armfix_pouch_type(type, it, eq, ac, ARMFIX_MAX) : 0;
    // (s293 review F4) clear other marks only when the picked item really is of the menu's slot type
    if (n > 0 && rd_ok(item, 0x90) && *(const int32_t *)(uintptr_t)(item + 0x18) == type)
        nc = armfix_plan_pick(it, eq, n, item, clr, ARMFIX_MAX);
    for (int i = 0; i < nc; i++) armfix_set_mark_(it[clr[i]], type, 0);
    int r = eq_fn(item, actor);
    if (nc && r != 1)
        for (int i = 0; i < nc; i++) armfix_set_mark_(it[clr[i]], type, 1);  // (not equipped: the old marks back, the retry redoes it)
    if (nc) LOG("[armor] armfix: %s: %d old worn mark%s of pouch type %d %s first (%s%s)\n", actor, nc, nc == 1 ? "" : "s", type,
                r == 1 ? "taken off" : "put back: the equip did not run", ac[clr[0]], nc > 1 ? ", ..." : "");
    return r;
}

static void armfix_repair(ArmfixEquipFn eq_fn) {
    if (!g_armfix || !eq_fn) return;
    static uint64_t it[ARMFIX_MAX];
    static uint8_t eq[ARMFIX_MAX];
    static char ac[ARMFIX_MAX][40], drawn[8][40];
    int nd = -1;
    for (int type = 4; type <= 6; type++) {
        int n = armfix_pouch_type(type, it, eq, ac, ARMFIX_MAX);
        int m = n > 0 ? armfix_marks(eq, n) : 0;
        if (m < 2) continue;
        if (nd < 0) nd = armfix_drawn_(drawn, 8);
        int keep = armfix_keep(eq, (const char (*)[40])ac, n, (const char (*)[40])drawn, nd);
        int clr[ARMFIX_MAX];
        int nc = armfix_plan_repair(eq, n, keep, clr, ARMFIX_MAX);
        if (!nc) continue;
        for (int i = 0; i < nc; i++) armfix_set_mark_(it[clr[i]], type, 0);
        int r = eq_fn(it[keep], ac[keep]);  // (BotW's equip: marks it again + refreshes the lists + requests that piece)
        if (r != 1)
            for (int i = 0; i < nc; i++) armfix_set_mark_(it[clr[i]], type, 1);
        int last = -1;
        for (int i = 0; i < n; i++) if (eq[i]) last = i;
        LOG("[armor] armfix repair: pouch type %d had %d worn marks: keep %s (%s), %d off -> %s\n", type, m, ac[keep],
            keep != last ? "the one Link draws" : "the last worn in pouch order = BotW's load rule", nc, r == 1 ? "done" : "not now (marks put back, next menu open)");
    }
}
