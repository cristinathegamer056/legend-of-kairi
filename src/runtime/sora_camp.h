// sora_camp.h: the KH2 pause menu (camp) glue, slice 1 (docs/plans/2026-10-30-kh2-pause-menu-slice1.md Task 7).
// + from a running world opens KH2's top page over BotW's own pause (BotW still gets the +, the opaque backdrop hides
// its screen); B / + closes it (the camp pulses + until BotW unpauses), "BotW Menu" hands the pause to BotW's menu.
// The page / state machine is pure (sora_camp_page.h, host-tested); this file feeds it the pad, PAUSE_STATE and the
// values, plays its SEs and sends its quads to the exe (sora_hud_quads, by GetProcAddress: an older exe = camp off).
// Included by sora.c after sora_form.h (needs SL / sl_lv, P.m / PARTY, GO, SLX, kh_axis).
#pragma once
#include <sys/stat.h>  // (dbgtext: stat)
#include "sora_camp_page.h"
#include "sora_camp_pic.h"  // (s120 itempic) the Equipment page's Keyblade picture quad
#include "sora_shield_tab.h"  // (eqshield) the Shield row
#include "sora_armor.h"     // (s120) Link's worn armor for the Equipment page's Armor rows

#define CAMP_QUADS 2048
static struct {
    bool tried, ok;  // camp_seq.bin + sora_hud_quads looked for (once per DLL copy); ok = both there
    void (*quads)(const SoraHudQuad *, int);
    void (*quads2)(const SoraHudQuad *, int, int);  // (s94) sora_hud_quads2 (NULL before the s94 exe)
    uint8_t *buf;
    CampSeq seq;
    CampPage page;
    CpVals v;
    bool drew, db_stale;
    int log;
} CAMP = {.log = 1};
static SoraHudQuad g_camp_q[CAMP_QUADS];
static int dbm_set(int row, int val, const char *why);
static int dbm_state(int row);  // (s140 dbgmenu, sora_dbgmenu.h)
#if SORA_COOPDBG
static void dbc_menu_vals(CpVals *v);                       // (s293 dbgcoop, sora_dbgcoop.h) the Co-op Tests rows' values + friend names
static int dbc_menu_set(int i, int val, const char *why);  // (s293 dbgcoop) apply co-op row i; returns what is in force
static void dbc_menu_tick(CampPage *pg, CpVals *v);         // (s293 dbgcoop) an open Debug page: the status rows read again, quietly
#endif

static void camp_load(void) {
    CAMP.tried = true;
    CAMP.quads = (void (*)(const SoraHudQuad *, int))(void *)GetProcAddress(GetModuleHandleA(NULL), "sora_hud_quads");
    if (!CAMP.quads) { LOG("[sora] camp: sora_hud_quads not in this exe, + stays BotW's\n"); return; }
    CAMP.quads2 = (void (*)(const SoraHudQuad *, int, int))(void *)GetProcAddress(GetModuleHandleA(NULL), "sora_hud_quads2");
    const char *path = getenv("SAVAGEWIND_SORA_CAMPSEQ");
    if (path && !strcmp(path, "0")) { LOG("[sora] camp: off (SAVAGEWIND_SORA_CAMPSEQ=0)\n"); return; }
    if (!path || !*path) path = "D:/SoraBotW/data/hud/camp_seq.bin";
    path = sora_path(path);
    FILE *f = fopen(path, "rb");
    if (!f) { LOG("[sora] camp: %s missing, + stays BotW's\n", path); return; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    CAMP.buf = n > 0 ? malloc((size_t)n) : NULL;
    bool ok = CAMP.buf && fread(CAMP.buf, 1, (size_t)n, f) == (size_t)n && cs_load(&CAMP.seq, CAMP.buf, (size_t)n);
    fclose(f);
    if (!ok) { free(CAMP.buf), CAMP.buf = NULL; LOG("[sora] camp: %s bad, + stays BotW's\n", path); return; }
    CAMP.ok = true;
    LOG("[sora] camp: %s loaded (%ld bytes)\n", path, n);
}

// the page's values, snapshotted at open (cp_tick rebuilds the tree on a row change from them)
// (eqarmor) the armor pouch: pieces of pouch type 4 / 5 / 6 (Head / Upper / Lower) that sora_armor_tab.h knows (BotW name +
// Defense), in pouch order, read like sora_wpn.h wpn_pouch_list. -> count for that slot.
// (s288 port, folds #57) *unk = 1 when a WORN piece of that slot is not in the list (not in sora_armor_tab.h, past max, or the
// pouch could not be read): the picker then refuses None (BotW's unequip takes off whatever is worn there). unk may be NULL.
static int armor_pouch_list(int slot, uint64_t *item, uint8_t *def, uint8_t *eq, char (*name)[24], char (*actor)[24], int max, uint8_t *unk) {
    uint64_t got = sora_sites()->pmdm_got;
    if (unk) *unk = 1;  // (until the pouch is read)
    if (!got || !rd_ok(got, 8)) return 0;
    uint64_t pp = *(const uint64_t *)(uintptr_t)got;
    if (!rd_ok(pp, 8)) return 0;
    uint64_t mgr = *(const uint64_t *)(uintptr_t)pp;
    if (!rd_ok(mgr + 0x68, 0x18) || *(const int32_t *)(uintptr_t)(mgr + 0x7c) != 8) return 0;
    uint64_t head = mgr + 0x68, nd = *(const uint64_t *)(uintptr_t)(head + 8);
    int n = 0;
    if (unk) *unk = 0;
    for (int k = 0; k < 1000 && nd && nd != head; k++) {
        uint64_t it = nd - 8;
        if (!rd_ok(it, 0x90)) break;
        nd = *(const uint64_t *)(uintptr_t)(nd + 8);
        if (*(const int32_t *)(uintptr_t)(it + 0x18) != 4 + slot) continue;
        uint64_t sp = *(const uint64_t *)(uintptr_t)(it + 0x30);
        char a[40];
        int i;
        if (!rd_ok(sp, 1)) continue;
        for (i = 0; i < (int)sizeof a - 1 && rd_ok(sp + (uint64_t)i, 1) && ((const char *)(uintptr_t)sp)[i]; i++) a[i] = ((const char *)(uintptr_t)sp)[i];
        a[i] = 0;
        const SoraArmor *d = i ? armor_find(a) : NULL;
        bool worn = *(const uint8_t *)(uintptr_t)(it + 0x24) != 0;
        if (!d || n >= max) {
            if (worn && unk) *unk = 1, LOG("[armor] pouch: worn %s (type %d) %s: its None is refused\n", a, 4 + slot, d ? "past the list" : "not in the armor table");
            continue;
        }
        item[n] = it, def[n] = d->def, eq[n] = worn;
        snprintf(name[n], 24, "%s", d->name), snprintf(actor[n], 24, "%s", d->actor);
        n++;
    }
    return n;
}
// (eqarmor) every hit Sora takes: Link's life before / after, the KH2 Defense percent and the armor Defense worn, so a hit
// with and without armor can be compared (user's choice: BotW keeps applying the armor; this log checks that it does).
// (eqshield) the shield pouch: items of pouch type 3 that sora_shield_tab.h knows, in pouch order. *cur = the equipped one
// (-1 = none). -> count.
// (s288 port) v->sh_unk = 1 when the WORN shield is not in the list (unknown, past CP_SH_MAX, or the pouch unread): None refused.
static int shield_pouch_list(CpVals *v, int *cur) {
    uint64_t got = sora_sites()->pmdm_got;
    *cur = -1, v->sh_unk = 1;
    if (!got || !rd_ok(got, 8)) return 0;
    uint64_t pp = *(const uint64_t *)(uintptr_t)got;
    if (!rd_ok(pp, 8)) return 0;
    uint64_t mgr = *(const uint64_t *)(uintptr_t)pp;
    if (!rd_ok(mgr + 0x68, 0x18) || *(const int32_t *)(uintptr_t)(mgr + 0x7c) != 8) return 0;
    uint64_t head = mgr + 0x68, nd = *(const uint64_t *)(uintptr_t)(head + 8);
    int n = 0;
    v->sh_unk = 0;
    for (int k = 0; k < 1000 && nd && nd != head; k++) {
        uint64_t it = nd - 8;
        if (!rd_ok(it, 0x90)) break;
        nd = *(const uint64_t *)(uintptr_t)(nd + 8);
        if (*(const int32_t *)(uintptr_t)(it + 0x18) != 3) continue;
        uint64_t sp = *(const uint64_t *)(uintptr_t)(it + 0x30);
        char a[40];
        int i;
        if (!rd_ok(sp, 1)) continue;
        for (i = 0; i < (int)sizeof a - 1 && rd_ok(sp + (uint64_t)i, 1) && ((const char *)(uintptr_t)sp)[i]; i++) a[i] = ((const char *)(uintptr_t)sp)[i];
        a[i] = 0;
        const ShieldGuard *d = NULL;
        for (int t = 0; t < SHIELD_GUARD_N; t++) if (!strcmp(SHIELD_GUARD[t].name, a)) d = &SHIELD_GUARD[t];
        bool worn = *(const uint8_t *)(uintptr_t)(it + 0x24) != 0;
        if (!d || n >= CP_SH_MAX) {
            LOG("[sora] camp: Shield row: pouch shield %s %s%s\n", a, d ? "past the list" : "not in the table", worn ? " (WORN: its None is refused)" : "");
            if (worn) v->sh_unk = 1;
            continue;
        }
        v->sh_item[n] = it, v->sh_guard[n] = d->guard;
        if (*(const uint32_t *)(uintptr_t)(it + 0x88) & SHIELD_GUARD_UP_FLAG) v->sh_guard[n] += (int)*(const uint32_t *)(uintptr_t)(it + 0x80);
        // (CsDesc text = 23 chars: "Shield of the Mind's Eye" -> "Mind's Eye")
        snprintf(v->sh_name[n], sizeof v->sh_name[n], "%s", strlen(d->disp) > 23 && !strncmp(d->disp, "Shield of the ", 14) ? d->disp + 14 : d->disp);
        snprintf(v->sh_actor[n], sizeof v->sh_actor[n], "%s", d->name);
        if (worn) *cur = n;
        n++;
    }
    return n;
}
static void armor_hit_log(int pct) {
    static int last = -1;
    if (!g_eqarmor) { last = -1; return; }  // (s288 port: off = no pouch walk, no log, as before #58)
    int life = linkpos_link_life();
    if (last > 0 && life >= 0 && life < last) {
        // (eqarmor test 1: armor_worn = the drawn Armor_* actors, stale right after a take-off; the pouch's equipped flags are not)
        static uint64_t it[CP_AR_MAX];
        static uint8_t df[CP_AR_MAX], eq[CP_AR_MAX];
        static char nm[CP_AR_MAX][24], ac[CP_AR_MAX][24];
        int sum = 0, n = 0;
        for (int a = 0; a < 3; a++) {
            int c = armor_pouch_list(a, it, df, eq, nm, ac, CP_AR_MAX, NULL);
            for (int k = 0; k < c; k++) if (eq[k]) sum += df[k], n++;
        }
        LOG("[armor] hit: Link life %d -> %d (-%d), KH2 Defense x%d%%, armor Defense %d worn (%d pieces, pouch)\n", last, life, last - life, pct, sum, n);
    }
    last = life;
}
// (dbgtext, #51; s288 port: moved here from sora_camp_dbg.h so that header stays pure) the Debug page help text file reader:
// sora_camp_dbg.h cp_db_help_ calls it (through g_cp_db_text_poll) only while g_dbgtext is on. Reads, never writes.
static void cp_db_text_load_(void) {
    static long long last = -1;
    const char *path = sora_path(CP_DB_TEXT_FILE);
    struct stat st;
    if (stat(path, &st) != 0) {  // (s288 port: no file = the built-in text; the file is never written here)
        if (last != -2) memset(g_db_text, 0, sizeof g_db_text), last = -2, LOG("[dbgmenu] dbgtext: no %s: the built-in help text\n", path);
        return;
    }
    long long stamp = (long long)st.st_mtime * 1000003LL + (long long)st.st_size;
    if (stamp == last) return;
    last = stamp;
    memset(g_db_text, 0, sizeof g_db_text);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[512];
    int n = 0, bad = 0;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;  // (a UTF-8 BOM from Notepad)
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\r' || *p == '\n' || !*p) continue;
        char *eq = strchr(p, '=');
        if (!eq) { bad++; continue; }
        char *ne = eq;
        while (ne > p && (ne[-1] == ' ' || ne[-1] == '\t')) ne--;
        *ne = 0;
        char *v = eq + 1;
        while (*v == ' ' || *v == '\t') v++;
        size_t vl = strlen(v);
        while (vl && (v[vl - 1] == '\n' || v[vl - 1] == '\r' || v[vl - 1] == ' ' || v[vl - 1] == '\t')) v[--vl] = 0;
        int row = -1;
        for (int i = 0; i < CP_DB_ROWS && row < 0; i++) if (cp_db_same_(p, cp_db_name_(i))) row = i;  // (s293: + the Co-op Tests rows)
        if (row < 0) { bad++; continue; }
        int k = 0;
        for (size_t i = 0; v[i] && k < 63; i++) {
            if (v[i] == '\\' && v[i + 1] == 'n') { g_db_text[row][k++] = '\n'; i++; }
            else g_db_text[row][k++] = v[i];
        }
        g_db_text[row][k] = 0;
        if (k) n++;
    }
    fclose(f);
    LOG("[dbgmenu] dbgtext: %s: %d descriptions%s\n", path, n, bad ? " (some lines skipped: unknown row name or no '=')" : "");
}
static void camp_vals(CpVals *v) {
    memset(v, 0, sizeof *v);
    g_cp_db_text_poll = cp_db_text_load_;  // (dbgtext: used only while g_dbgtext is on)
    g_cp_solo = rm_actor() > 0;  // (s111 roxmenu: Roxas alone in the member rows / plates)
    if (g_cp_solo) LOG("[roxmenu] camp: Roxas is the body: one member, no Donald / Goofy\n");
    else if (party_slot_off(0) && party_slot_off(1)) g_cp_solo = 2, LOG("[sora] camp: both Party rows None: Sora alone in the member rows\n");  // (s233 dbgmenu; one None slot keeps its member row)
    int32_t munny = -1, t = -1;
    if (!SLX.gdt_s32 || !SLX.gdt_s32("CurrentRupee", &munny)) munny = -1;
    if (!SLX.gdt_s32 || !SLX.gdt_s32("PlayReport_PlayTime", &t)) t = -1;  // seconds (checked s79: real saves tick ~65-71 per minute of play)
    if (orb_munny() >= 0) munny = orb_munny();  // (s131 orbs: the KH2 munny counter replaces the rupee read, live "set orbmunny 2" = rupees)
    v->munny = munny, v->time_s = t;
    LOG("[sora] camp: munny %d time %d\n", (int)munny, (int)t);
    v->hp[0] = (int)g_hud_last[0], v->hp_max[0] = (int)g_hud_last[1];
    v->mp[0] = (int)fmaxf(g_hud_last[2], 0), v->mp_max[0] = (int)g_hud_last[3];
    for (int i = 0; i < PARTY_N; i++) {
        g_cp_name[i + 1] = pchar_menu_name(g_pchar, i);  // (s220 riku2: a stand-in's own name in the member rows)
        if (g_cp_name[i + 1]) LOG("[sora] camp: member %d = %s (stands in for %s)\n", i + 1, g_cp_name[i + 1], PCH_TAB[PCH_HOME[i]].name);
        v->hp[i + 1] = (int)P.m[i].hp, v->hp_max[i + 1] = (int)P.m[i].hp_max;
        v->mp[i + 1] = (int)P.m[i].mp, v->mp_max[i + 1] = (int)PARTY[i].mp_max;
    }
    for (int i = 0; i < 3; i++) v->lv[i] = sl_lv();  // (GUESS slice 1: Donald / Goofy share Sora's level)
    int lv = sl_lv();
    const SlLevel *s = &SL_LV[lv - 1];
    int bonus = 0;  // (GUESS: KH2 Bonus LV = Sora's bonus-level count)
    for (int l = 1; l <= lv; l++) bonus += SL_LV[l - 1].ab[sl_dream()] != 0;
    v->st[0] = (CpStat){lv, (int)SL.exp, cp_next_left(lv, SL.exp, sl_next(lv)), v->hp[0], v->hp_max[0], v->mp[0],
                        v->mp_max[0], ab_used(AB.on), 2 + s->ap,  // (s82 slice 3: AP used)
                       
                        dg_max(), bonus, sl_str_of(s) + SL_KEY_STR, sl_mag_of(s) + SL_KEY_MAG, s->def + shield_def_bonus(), {0, 0, 0, 0}};  // (shielddef: + the shield)
    for (int i = 1; i < 3; i++)  // party table has no Str / Mag / Def / AP yet -> "--"
        v->st[i] = (CpStat){lv, -1, -1, v->hp[i], v->hp_max[i], v->mp[i], v->mp_max[i], -1, -1, -1, -1, -1, -1, -1, {0, 0, 0, 0}};
    v->eq_base_str = sl_str_of(s), v->eq_base_mag = sl_mag_of(s);  // (s120 eqlook) the Equipment panel's [ total ] = base + the main Keyblade
    uint16_t o[AB_MAX_LEARN];
    v->ab_n = ab_order(o), v->ab_ap_max = ab_ap_max(), v->ab_on = AB.on;  // (s83 slice 3 Abilities page)
    for (int i = 0; i < v->ab_n && i < (int)(sizeof v->ab_id / sizeof v->ab_id[0]); i++) v->ab_id[i] = o[i];
    {   // (s91 b5-abil) the page's rows per KH2 category (kind 1/2 Action, 3 Growth, 0 Support)
        int c[3] = {0, 0, 0};
        for (int i = 0; i < v->ab_n; i++) c[cp_ab_cat(v->ab_id[i])]++;
        LOG("[sora] camp: abilities page: %d Action, %d Growth, %d Support (abilfix %d)\n", c[0], c[1], c[2], g_abilfix);
    }
    memcpy(v->sc, SC.sc, sizeof v->sc);  // (s84 slice 4 Customize page)
    for (int sp = 0; sp < CUST_NSPELL; sp++) if (!mg_owned(sp)) v->sp_hide |= 1 << sp;  // (s147) the picker lists owned spells only
    v->kb_forms = ul_form_unlocked("Master") | ul_form_unlocked("Final") << 1;  // (s91 mfkb: which form rows the Equipment page shows)
    if (g_mfkb) kb_forms_sync(v->kb_forms, "menu open");  // (s118: no Keyblade hides in a locked form's slot)
    memcpy(v->kb, KB.kb, sizeof v->kb);  // (s85 slice 5 Equipment page)
    v->db_real_lv = SL.lv;
    v->db_party_have = party_have_mask();  // (s220 members: who the Party 1 / 2 rows may offer)
    v->db_party_none = 1;  // (s233: the Party rows offer "None" after the characters)
    for (int r = 0; r < CP_DB_BASE_ROWS; r++) v->db_v[r] = dbm_state(r);  // (s146: by backend row)  // (s140 dbgmenu: the Debug page)
#if SORA_COOPDBG
    dbc_menu_vals(v);  // (s293 dbgcoop: rows CP_DB_BASE_ROWS..)
#endif
    v->kb_own = ul_kb_own_mask();  // (s89 kb: the picker lists the owned ones)
    v->arm_n = armor_worn(v->arm_name, v->arm_def);  // (s120 eqlook: the Armor rows; 0 = old exe / nothing named worn)
    {   // (s128 wpnmenu) Link's BotW weapon for the Weapons slot: only Sora's base form (not a Drive Form, Roxas or Mickey)
        WpnCur wc;
        bool base = !IN_VALOR && !IN_WISDOM && !IN_LIMIT && !IN_MASTER && !IN_FINAL && !IN_ANTI && !IN_MICKEY && (!IN_ROXAS || (g_wpn_rox && wpn_rox_exe()));  // (s137 roxwpn: Roxas too, with the s137 exe)
        v->wpn_on = base && wpn_equipped(&wc), v->wpn_use = g_wpn_use != 0;
        v->wpn_name[0] = 0, v->wpn_actor[0] = 0, v->wpn_atk = v->wpn_life = v->wpn_life_max = 0;
        if (v->wpn_on) {
            snprintf(v->wpn_name, sizeof v->wpn_name, "%s", wc.def->name);
            snprintf(v->wpn_actor, sizeof v->wpn_actor, "%s", wc.def->actor);  // (botwpic)
            v->wpn_atk = wc.def->power + wc.atk_up, v->wpn_life = wc.life, v->wpn_life_max = wc.life_max;
        }
        v->bw_base = base && g_wpn_on, v->bw_n = 0;  // (eqtabs) the BotW Weapons tab: the pouch weapons he can swing
        if (v->bw_base && g_eqtabs) {
            WpnPouch wp[CP_BW_MAX];
            int n = wpn_pouch_list(wp, CP_BW_MAX);
            for (int k = 0; k < n; k++) {
                v->bw_item[k] = wp[k].item, v->bw_atk[k] = wp[k].def->power + wp[k].atk_up;
                v->bw_life[k] = wp[k].life, v->bw_life_max[k] = wp[k].def->life, v->bw_eq[k] = wp[k].eq;
                snprintf(v->bw_name[k], sizeof v->bw_name[k], "%s", wp[k].def->name);
                snprintf(v->bw_actor[k], sizeof v->bw_actor[k], "%s", wp[k].def->actor);
            }
            v->bw_n = n;
            LOG("[sora] camp: BotW Weapons tab: %d pouch weapon%s Sora can swing\n", n, n == 1 ? "" : "s");
        }
    }
    wpn_armor_repair();  // (s293 armor, live key armfix) an old save's slot with several worn marks keeps one, before the rows read them
    if (g_eqarmor) {  // (eqarmor) the three rows from the pouch (what is worn, "None" when nothing) + each slot's pieces
        int sum = 0;
        v->ar_on = 1, v->arm_n = 3;
        for (int a = 0; a < 3; a++) {
            v->ar_n[a] = armor_pouch_list(a, v->ar_item[a], v->ar_def[a], v->ar_eq[a], v->ar_name[a], v->ar_actor[a], CP_AR_MAX, &v->ar_unk[a]);
            snprintf(v->arm_name[a], sizeof v->arm_name[a], "None"), v->arm_def[a] = 0;
            for (int k = 0; k < v->ar_n[a]; k++)
                if (v->ar_eq[a][k]) snprintf(v->arm_name[a], sizeof v->arm_name[a], "%s", v->ar_name[a][k]), v->arm_def[a] = v->ar_def[a][k];
            sum += v->arm_def[a];
        }
        v->st[0].def += sum;  // (shown only: BotW applies the armor itself; sl_def_tick keeps the level Defense)
        {   // (s288: the user saw "all of the armor equipped" in BotW's menu: how many pieces each slot has marked worn, 1 max is right)
            int we[3] = {0, 0, 0};
            for (int a = 0; a < 3; a++) for (int k = 0; k < v->ar_n[a]; k++) we[a] += v->ar_eq[a][k] != 0;
            LOG("[sora] camp: armor pickers: %d head, %d body, %d legs pieces (worn marks %d %d %d); worn Defense %d (Status Def %d)\n",
                v->ar_n[0], v->ar_n[1], v->ar_n[2], we[0], we[1], we[2], sum, v->st[0].def);
        }
    }
    v->sh_on = g_eqshield, v->sh_n = 0, v->sh_cur = -1, v->sh_def_on = shield_def_on();  // (eqshield) the Shield row
    if (v->sh_on) {
        v->sh_n = shield_pouch_list(v, &v->sh_cur);
        LOG("[sora] camp: Shield row: %d pouch shield%s, equipped %s\n", v->sh_n, v->sh_n == 1 ? "" : "s", v->sh_cur >= 0 ? v->sh_name[v->sh_cur] : "none");
    }
    LOG("[sora] camp: armor rows %d%s%s%s%s%s%s\n", v->arm_n, v->arm_n > 0 ? " " : "", v->arm_n > 0 ? v->arm_name[0] : "",
        v->arm_n > 1 ? ", " : "", v->arm_n > 1 ? v->arm_name[1] : "", v->arm_n > 2 ? ", " : "", v->arm_n > 2 ? v->arm_name[2] : "");
    LOG("[sora] camp: status lv %d str %d mag %d def %d ap %d drive %d\n", lv, v->st[0].str, v->st[0].mag, v->st[0].def,
        v->st[0].ap_max, v->st[0].drive);
}

#include "sora_camp_walk.h"  // (s92 b6-menuwalk: the party behind the menu)

// (s120 itempic + eqlook) the Equipment page's Keyblade picture: one tex 3 quad after the page's quads (above the panel
// window; the cursor sits in the list on the left, so it never covers it). Needs the exe's sora_hud_itempic_ready (s120
// exe, itempic.bin loaded); older exe = no picture (logged once). Alpha follows the panel window's open / end anim [G].
static void camp_pic(CsOut *o) {
    static bool (*ready)(void);
    static int bound;
    if (!bound) {
        bound = 1;
        ready = (bool (*)(void))(void *)GetProcAddress(GetModuleHandleA(NULL), "sora_hud_itempic_ready");
        LOG("[sora] camp: %s\n", ready ? "exe sora_hud_itempic_ready found (Keyblade pictures)" : "sora_hud_itempic_ready not in this exe: no Keyblade pictures");
    }
    int kb, a;
    float r[4];
    if (!o || o->n >= o->cap) return;
    if (g_botwpic && !cp_eq_pic(&CAMP.page, &kb, r)) {  // (botwpic) a BotW weapon / shield / armor piece: its own pouch picture
        static int (*icon)(const char *);
        static int looked;
        if (!looked) {
            looked = 1, icon = (int (*)(const char *))(void *)GetProcAddress(GetModuleHandleA(NULL), "sora_hud_botw_icon");
            LOG("[sora] camp: %s\n", icon ? "exe sora_hud_botw_icon found (BotW item pictures)" : "sora_hud_botw_icon not in this exe: no BotW item pictures");
        }
        char actor[48];
        if (!icon || !cp_eq_botw_pic(&CAMP.page, &CAMP.v, actor, sizeof actor, r) || (a = cp_eq_pic_alpha(&CAMP.page)) <= 0) return;
        if (icon(actor) == 1 && cp_pic_quad(&o->q[o->n], 0, r[0], r[1], r[2], r[3], (uint8_t)(a > 255 ? 255 : a))) {
            SoraHudQuad *q = &o->q[o->n++];
            q->tex = 4;  // (exe texture 15: the picture, u / v 0..1)
            q->u[0] = q->u[2] = 0, q->u[1] = q->u[3] = 1, q->v[0] = q->v[1] = 0, q->v[2] = q->v[3] = 1;
        }
        return;
    }
    if (!ready || !cp_eq_pic(&CAMP.page, &kb, r) || (a = cp_eq_pic_alpha(&CAMP.page)) <= 0 || !ready()) return;
    if (cp_pic_quad(&o->q[o->n], kb, r[0], r[1], r[2], r[3], (uint8_t)(a > 255 ? 255 : a))) o->n++;
}

static void camp_send(int n) {
    if (n > 0 && CAMP.quads2) CAMP.quads2(g_camp_q, n, mw_under() ? g_cp_split : 0), CAMP.drew = true;  // (s94)
    else if (n > 0) CAMP.quads(g_camp_q, n), CAMP.drew = true;
    else if (CAMP.drew) CAMP.quads(NULL, 0), CAMP.drew = false;
}

// (s131 user: the save point's Triangle must open BotW's OWN menu, not KH2's) until this time (ms) a + does not open the camp:
// BotW gets it as if the mod were not there (sora_savept.h sv_menu_now sets it)
// the last line of pad_tap: while the camp is up BotW sees nothing but the + it needs (the opening + held, the pulses)
static void camp_pad(uint64_t *b, int32_t *lx, int32_t *ly, int32_t *rx, int32_t *ry, uint64_t now) {
    (void)now;
    static uint64_t prev;
    uint64_t held = g_held;
    if (g_camp_on && (held & CP_BTN_PLUS) && !(prev & CP_BTN_PLUS) && !g_camp_eat && GetTickCount64() >= g_camp_skip_until &&
        !*(volatile uint32_t *)(uintptr_t)PAUSE_STATE)
        g_camp_req = 1;
    prev = held;
    if (g_camp_swallow) {  // (s92) the confirm that opened BotW's menu: BotW sees no button until it is let go
        g_camp_swallow &= held;
        *b &= ~g_camp_swallow;
    }
    if (!g_camp_eat) return;
    uint64_t keep = 0;
    if (g_camp_pass_plus) keep |= *b & CP_BTN_PLUS;
    if (g_camp_pulse) keep |= CP_BTN_PLUS;
    *b = keep, *lx = *ly = *rx = *ry = 0;
}

static void camp_flags(const CpOut *o) { g_camp_eat = o->eat, g_camp_pass_plus = o->pass_plus, g_camp_pulse = o->pulse_plus; }

// first thing in the frame (paused or playing): true = the camp owns it (the caller hides Sora + the HUD and returns)
static int g_camp_time = 1;  // (s249) live `camptime`
static bool camp_frame(uint64_t present) {
    (void)present;
    bool req = g_camp_req;
    if (!req && CAMP.page.state == CP_CLOSED) return false;
    g_camp_req = 0;
    if (!CAMP.tried) camp_load();
    if (!CAMP.ok) { g_camp_on = 0; return false; }
    if (req && CAMP.page.state == CP_CLOSED) {
        // (the + edge saw PAUSE_STATE 0 in pad_tap: BotW's pause is that same +, so the request is judged as of then)
        bool world_ok = linkpos_world_frame() && linkpos_link_life() > 0 && !GO.on && !g_event;  // (s85f #5: no KH2 menu where BotW pauses not: talks, cutscenes)
        cp_request(&CAMP.page, 0, world_ok);
        if (CAMP.page.state == CP_CLOSED) return false;
        camp_vals(&CAMP.v);
    }
    static uint64_t prevb;
    uint64_t held = g_held, seen = __atomic_exchange_n(&g_seen, 0, __ATOMIC_RELAXED) | held;
    CAMP.page.held_btn = held;  // (s140 dbgmenu: the Debug page's hold-to-repeat)
    uint64_t press = seen & ~prevb;
    prevb = held;
    uint32_t pause = *(volatile uint32_t *)(uintptr_t)PAUSE_STATE;
    int row0 = CAMP.page.row, st0 = CAMP.page.state;
    CsOut o = {.q = g_camp_q, .n = 0, .cap = CAMP_QUADS};
    CpOut out;
    {   // (s249) time based: this present = how many 60 Hz steps (KH frame = ms * 0.06). Was one step per present: the cursor
        // hand, the open / close animations and the stick repeat ran 2.4x fast at 144 fps, 4x at 240
        static double t_prev, acc;
        double now = cxp_now();
        if (CAMP.page.state == CP_WAIT_PAUSE && CAMP.page.timer == 0) acc = 0.5, g_cp_steps = 1;  // a fresh open: centred, so 60 fps jitter stays 1 step
        else {
            acc += (now - t_prev) * 0.06;
            int st = (int)acc;
            if (st > 4) st = 4, acc = 0.5; else acc -= st;  // a hitch: no long catch-up
            g_cp_steps = st < 0 ? 0 : st;
        }
        t_prev = now;
        if (!g_camp_time) g_cp_steps = 1;
    }
    mw_pre();
#if SORA_COOPDBG
    if (CAMP.page.state == CP_OPEN) dbc_menu_tick(&CAMP.page, &CAMP.v);  // (s293 dbgcoop)
#endif
    cp_tick(&CAMP.page, &CAMP.seq, &o, pause, press, kh_axis(g_ly), &CAMP.v, &out);
    camp_flags(&out);
    if (CAMP.page.state == CP_HANDOVER && st0 != CP_HANDOVER && g_bmswallow) g_camp_swallow = held;
    if (CAMP.page.state == CP_HANDOVER && st0 != CP_HANDOVER && g_eqarmor) {  // (s293 queue 8c, log only) the pouch's worn marks as
        uint64_t it[CP_AR_MAX]; uint8_t df[CP_AR_MAX], eq[CP_AR_MAX]; char nm[CP_AR_MAX][24], ac[CP_AR_MAX][24];  // BotW's menu gets them:
        int we[3] = {0, 0, 0}, pn[3];                                                // 1 per slot = the data is right (a menu
        for (int a = 0; a < 3; a++) {                                                // showing more = its own screen state)
            pn[a] = armor_pouch_list(a, it, df, eq, nm, ac, CP_AR_MAX, NULL);
            for (int k = 0; k < pn[a]; k++) we[a] += eq[k] != 0;
        }
        LOG("[sora] camp: handover to BotW's menu: armor pouch %d head, %d body, %d legs pieces, worn marks %d %d %d\n", pn[0], pn[1], pn[2], we[0], we[1], we[2]);
    }
    if (out.ab_set) {  // (s83) the Abilities page equipped / unequipped one: keep it, and the Status AP, now
        AB.on = CAMP.v.ab_on = out.ab_on;
        CAMP.v.st[0].ap_used = ab_used(AB.on);
        LOG("[sora] camp: ability %d %s -> %s (AP %d/%d)\n", out.ab_id, ab_name(out.ab_id), ab_on(AB.on, out.ab_id) ? "on" : "off",
            ab_used(AB.on), CAMP.v.ab_ap_max);
        sl_persist_save();
    }
    if (out.sc_set) {  // (s84) the Customize page set a shortcut: M's menu + the HUD read SC.sc, sc_set saves it
        sc_set(out.sc_slot, out.sc_spell, "camp");
        memcpy(CAMP.v.sc, SC.sc, sizeof CAMP.v.sc);
        LOG("[sora] camp: shortcut %d -> %s\n", out.sc_slot, cust_str(out.sc_spell));
    }
    if (CAMP.db_stale && out.log && !strcmp(out.log, "debug back")) {  // (s140 review) leaving the Debug page: re-read the values like the kb_set block
        int an = CAMP.v.arm_n, ad[3];
        char am[3][24];
        memcpy(ad, CAMP.v.arm_def, sizeof ad), memcpy(am, CAMP.v.arm_name, sizeof am);
        camp_vals(&CAMP.v);
        CAMP.v.arm_n = an, memcpy(CAMP.v.arm_def, ad, sizeof ad), memcpy(CAMP.v.arm_name, am, sizeof am);
        CAMP.db_stale = false;
    }
    if (out.db_set) {  // (s140 dbgmenu) the Debug page changed a row: apply it, show what is really in force
        int row = out.db_set - 1, got;
#if SORA_COOPDBG
        if (row >= CP_DB_BASE_ROWS) {  // (s293 dbgcoop) a Co-op Tests row: its own handler (never dbm_set: nothing is saved)
            got = dbc_menu_set(row - CP_DB_BASE_ROWS, out.db_val, "camp Co-op Tests");
            memcpy(CAMP.v.db_v + CP_DB_BASE_ROWS, CAMP.page.db_v + CP_DB_BASE_ROWS, sizeof(int) * DBC_N);  // (the page's Friend pick)
            dbc_menu_vals(&CAMP.v);  // (the status rows / names read again too)
            memcpy(CAMP.page.db_v + CP_DB_BASE_ROWS, CAMP.v.db_v + CP_DB_BASE_ROWS, sizeof(int) * DBC_N);
            memcpy(CAMP.page.db_fname, CAMP.v.db_fname, sizeof CAMP.page.db_fname);
            if (DBC_ROWS[row - CP_DB_BASE_ROWS].kind == DBC_K_FRIEND && got >= 0) CAMP.page.db_v[row] = CAMP.v.db_v[row] = got;
            CAMP.page.db_rebuild = 1;
            if (got != out.db_val) out.se = CP_SE_ERROR;
        } else
#endif
        {   // (the Debug page's own rows)
        got = dbm_set(row, out.db_val, "camp Debug Menu");
        CpVals *cv = &CAMP.v;
        if (row >= 0 && row < CP_DB_ROWS) CAMP.page.db_v[row] = cv->db_v[row] = got;
        if ((row == 10 || row == 11) && 21 - row < CP_DB_ROWS)  // (s267 co-op: a pick may have emptied the other Party row: show it)
            CAMP.page.db_v[21 - row] = cv->db_v[21 - row] = dbm_state(21 - row);
        CAMP.page.db_rebuild = 1;
        CAMP.db_stale = true;  // the other pages' values (abilities, stats, Keyblades) follow the new level / unlocks: refreshed when the page goes back
        if (got != out.db_val) out.se = CP_SE_ERROR;  // refused (debugall is ON)
        LOG("[dbgmenu] camp: row %d -> %d%s\n", row, got, got != out.db_val ? " (refused)" : "");
        }
    }
    if (out.wpn_set) {  // (s128 wpnmenu) the Equipment picker chose the BotW weapon (1) or a Keyblade in the Weapons slot (2)
        wpn_menu_pick(out.wpn_set == 1);
        CAMP.v.wpn_use = g_wpn_use != 0;
        if (out.bw_pick > 0 && out.bw_pick <= CAMP.v.bw_n) {  // (eqtabs) a pouch weapon: BotW equips it once the game runs again
            int k = out.bw_pick - 1;
            CpVals *cv = &CAMP.v;
            wpn_equip_ask(cv->bw_item[k], cv->bw_actor[k]);
            wpn_equip_tick(true);  // (at once, from the menu)
            for (int j = 0; j < cv->bw_n; j++) cv->bw_eq[j] = j == k;
            cv->wpn_on = 1;
            snprintf(cv->wpn_name, sizeof cv->wpn_name, "%s", cv->bw_name[k]);
            snprintf(cv->wpn_actor, sizeof cv->wpn_actor, "%s", cv->bw_actor[k]);  // (botwpic)
            cv->wpn_atk = cv->bw_atk[k], cv->wpn_life = cv->bw_life[k], cv->wpn_life_max = cv->bw_life_max[k];
        }
        LOG("[sora] camp: Weapons slot -> %s\n", g_wpn_use ? "BotW weapon" : "Keyblade");
        sl_persist_save();
    }
    if (out.sh_set && CAMP.v.sh_on && CAMP.v.sh_unk && !(out.sh_idx >= 0 && out.sh_idx < CAMP.v.sh_n))  // (s288 port: the page refuses it first)
        LOG("[sora] camp: Shield None refused: the worn shield is not in the list (take it off in BotW's own menu)\n");
    else if (out.sh_set && CAMP.v.sh_on) {  // (eqshield) equip the shield / take it off, at once (BotW's own calls, pouch type 3)
        CpVals *cv = &CAMP.v;
        int k = out.sh_idx;
        if (k >= 0 && k < cv->sh_n) armor_equip_ask(3, cv->sh_item[k], cv->sh_actor[k]);
        else armor_equip_ask(3, 0, NULL), k = -1;
        wpn_equip_tick(true);
        SHD.next_ms = 0;  // (shielddef: shield_def_bonus re-reads the pouch now)
        cv->st[0].def += cp_eq_sh_def(cv, k) - cp_eq_sh_def(cv, cv->sh_cur);
        cv->sh_cur = k;
        LOG("[sora] camp: Shield -> %s (Guard %d, Def +%d, Status Def %d)\n", k >= 0 ? cv->sh_name[k] : "None", k >= 0 ? cv->sh_guard[k] : 0, cp_eq_sh_def(cv, k), cv->st[0].def);
    }
    if (out.ar_set > 0 && out.ar_set <= 3 && CAMP.v.ar_on && CAMP.v.ar_unk[out.ar_set - 1] &&
        !(out.ar_idx >= 0 && out.ar_idx < CAMP.v.ar_n[out.ar_set - 1]))  // (s288 port: the page refuses it first)
        LOG("[sora] camp: armor slot %d None refused: the worn piece is not in the list (take it off in BotW's own menu)\n", out.ar_set - 1);
    else if (out.ar_set > 0 && out.ar_set <= 3 && CAMP.v.ar_on) {  // (eqarmor) wear the piece / take it off, at once (BotW's own calls)
        int a = out.ar_set - 1, k = out.ar_idx;
        CpVals *cv = &CAMP.v;
        if (k >= 0 && k < cv->ar_n[a]) armor_equip_ask(4 + a, cv->ar_item[a][k], cv->ar_actor[a][k]);
        else armor_equip_ask(4 + a, 0, NULL);
        wpn_equip_tick(true);
        cv->st[0].def += (k >= 0 ? cv->ar_def[a][k] : 0) - cv->arm_def[a];
        snprintf(cv->arm_name[a], sizeof cv->arm_name[a], "%s", k >= 0 ? cv->ar_name[a][k] : "None");
        cv->arm_def[a] = k >= 0 ? cv->ar_def[a][k] : 0;
        for (int j = 0; j < cv->ar_n[a]; j++) cv->ar_eq[a][j] = j == k;
        LOG("[sora] camp: armor slot %d -> %s (Defense %d, Status Def %d)\n", a, cv->arm_name[a], cv->arm_def[a], cv->st[0].def);
    }
    if (out.kb_set && (out.kb_swap ? kb_swap_v(out.kb_slot, out.kb_id, "camp") : kb_set_v(out.kb_slot, out.kb_id, "camp")) >= 0) {  // (s85; s118 kbswap)
        int an = CAMP.v.arm_n, ad[3];                                // (s120) the Armor rows stay as read at open: the paused world
        char am[3][24];                                              // may stop drawing the armor actors (the exe's 1 s window)
        memcpy(ad, CAMP.v.arm_def, sizeof ad), memcpy(am, CAMP.v.arm_name, sizeof am);
        camp_vals(&CAMP.v);                                          // kb_send follows next frame; Status Str / Mag now
        CAMP.v.arm_n = an, memcpy(CAMP.v.arm_def, ad, sizeof ad), memcpy(CAMP.v.arm_name, am, sizeof am);
    }
    static const char *const SE[] = {NULL, "submenu", "cursor", "decide", "cancel", "error"};
    if (out.se > CP_SE_NONE && out.se <= CP_SE_ERROR) sora_sfx_event(SE[out.se], 1);
    if (CAMP.log) {
        if (out.log) LOG("[sora] camp: %s\n", out.log);
        if (out.log_row >= 0) LOG("[sora] camp: row %d\n", out.log_row);
        if (out.se == CP_SE_DECIDE || out.se == CP_SE_ERROR) LOG("[sora] camp: decide %d\n", row0);
    }
    if (out.draw) camp_pic(&o);  // (s120 itempic)
    camp_send(out.draw ? o.n : 0);
    if (CAMP.page.state == CP_CLOSED && st0 != CP_CLOSED) S.fresh = true;  // (the B / + that closed it is not Sora's)
    return out.draw;
}

static void camp_abort(const char *why) {
    g_camp_req = g_camp_eat = g_camp_pass_plus = g_camp_pulse = 0, g_camp_swallow = 0;
    if (CAMP.page.state != CP_CLOSED) LOG("[sora] camp: abort %s\n", why);
    CAMP.page.state = CP_CLOSED;
    if (CAMP.quads) CAMP.quads(NULL, 0);
    CAMP.drew = false;
    mw_off();
}

// live: camp 0/1 (0 = + is BotW's), campopen 1 (a + request from the live file: BotW does not pause from it, so this
// shows the abort no-pause path - the real test is + on the pad), camplog 0/1
static bool camp_live_set(const char *key, int v) {
    if (!strcmp(key, "camp")) { g_camp_on = v != 0; if (!v) camp_abort("live off"); }
    else if (!strcmp(key, "campopen")) { if (v && !*(volatile uint32_t *)(uintptr_t)PAUSE_STATE) g_camp_req = 1; }
    else if (!strcmp(key, "camplog")) CAMP.log = v != 0;
    else if (!strcmp(key, "camptime")) g_camp_time = v != 0;  // (s249) 1 = the menu runs on time (60 steps a second), 0 = one step per present (old)
    else if (!strcmp(key, "abnum")) g_cp_abnum = v != 0;      // (s249) 1 = AP numbers right-anchored (KH2), 0 = old
    else if (mw_live_set(key, v)) {}
    else return false;
    return true;
}
