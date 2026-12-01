// sora_chestnear.h (s309 chest): what BotW does with an OPENED chest after a reload, and a read-only lab block that shows it.
//
// The report (roadmap "co-op polish", recon/s292/S292_HELPER_MELTYPREP.md, s291 lab (c)): with networld 1, copy2 opened
// TBox_Field_Wood 3cc4c056 (G-4, flag MainField_TBox_Field_Wood_1019527254); pc got the flag and warped there: NO chest drawn
// (s291_c41/c42/c43_pc.png, and no "[linkpos] chest near" line in pc_s291a.log in 3 warps there); copy2's own view after a
// reload had no chest either (s291_c45_c2.png). Read as "networld loses the chest".
//
// What the data says (VERIFIED from the 1.9.0 RomFS, sb/s309/chest/tags.py + gdt_flag.py, the Savage Wind extracted romfs):
//   * every TBox actor carries one revival tag (ActorLink Tags), and they split in two:
//       RevivalNone          TBox_Field_Wood / _Stone / _Iron / _Enemy and the _NoReaction field chests (the overworld's)
//       RevivalNoneForUsed   TBox_Dungeon_* (shrines, Divine Beasts) and TBox_Field_Iron_GodTree (Korok Forest)
//     (ZeldaMods "Object respawning": RevivalNoneForUsed = the USE status is kept; RevivalNone = the object is not revived)
//   * the chest's flag <map>_<actor>_<HashId> is a revival bool flag (revival_bool_data_4, ResetType 0, InitValue 0): the
//     same kind of flag as a picked herb's (MainField_Item_Plant_A_3676107798), whose object BotW does not make again.
//   * the decomp (zeldaret/botw ksys::map::Object::checkRevivalFlag): RevivalEnable / RevivalForUsed / RevivalForDrop decide
//     how the revival flag is read; shouldSkipSpawn_ itself is not decompiled (GUESS for the exact branch).
// What the labs saw (VERIFIED in the logs, numbers in recon/s309/S309_HELPER_CHEST.md):
//   * s289 (NO networld, it did not exist yet): pc + copy2 stood within 5 m of the two OPENED stone chests by the Shrine of
//     Resurrection door, Obj_StartPointShutter (TBox_Field_Stone 42e56c4a + 4f9636c3 at -1111.8 237.4 1894.3 / -1113.0 237.3 1890.6, flags set in every lab
//     save since s244) for 600+ state lines:
//     0 "chest near" lines. The same with networld off and nobody else's flag.
//   * s291: the CLOSED chest at G-4 gave its "chest near" line at once (copy2, 2.44 m); the opened one never again, in either world.
// => An opened overworld chest is not made again when its place loads: BotW's own rule (strong GUESS: the data + 3 observations,
//    one without networld). networld only sets the flag BotW itself sets, so the friend's world matches the opener's after a
//    reload. Nothing to fix in networld; the lab below proves it in one short round (S309_HELPER_CHEST.md "lab").
//
// The lab block (DLL only, read only): live "set chestnear <m>" (0 = off, the default; max 200): every 5 s, while the loot
// scan runs (a friend in the room, sora_net_loot.h net_loot_frame's "work"), one block of every TBox_* actor within <m> m:
//   [chestnear] begin t=<s> link=x,y,z r=<m>
//   [chestnear] <name> hid=<HashId> st=<+0x64 state> alive=<0|1> d=<m> at=x,y,z fl=<its flag: -1 none, 0, 1> opac=<+0x4e8 +0x4ec +0x4f0>
//               kind=<gone|stays|noflag> (what BotW does with it once opened, from the table below)
//   [chestnear] end n=<rows> (actors <walked>)
// Never wakes, calls or writes anything (reads through the exe's sw_api like lootnear). Key 0 = nothing read, nothing logged.
// Pure part: cn_kind / cn_kind_txt (host test runtime/test/netloot_test.c). Glue: inside sora_net_loot.h's NET_LOOT_GLUE.
#ifndef SORA_CHESTNEAR_CORE
#define SORA_CHESTNEAR_CORE
#include <string.h>

enum { CN_NONE = 0, CN_GONE = 1, CN_STAYS = 2, CN_NOFLAG = 3 };
// The 1.9.0 TBox actors by their revival tag (VERIFIED: every Actor/Pack/TBox_*.sbactorpack's ActorLink Tags, 21 actors).
static const char *const CN_STAYS_NAMES[] = {  // RevivalNoneForUsed: an opened one is made again, open
    "TBox_Dungeon_Iron", "TBox_Dungeon_Iron_050", "TBox_Dungeon_Iron_Hanged", "TBox_Dungeon_Stone", "TBox_Dungeon_Wood",
    "TBox_Dungeon_Wood_061", "TBox_Dungeon_Wood_AreaCulling", "TBox_Field_Iron_GodTree"};
static const char *const CN_NOFLAG_NAMES[] = {  // no revival tag at all (the gamble chest, the Molduga chests)
    "TBox_Field_Gamble", "TBox_Field_Iron_Sandworm", "TBox_Field_Iron_SandwormR"};
// RevivalNone (an opened one is NOT made again): TBox_Field_Enemy, TBox_Field_Iron, TBox_Field_Iron_NoReaction(_Aoc, _Aoc_long,
// _Collabo), TBox_Field_Stone, TBox_Field_Stone_NoReaction, TBox_Field_Wood = every other TBox_Field_* name.
// -> CN_NONE (not a chest), CN_GONE, CN_STAYS, CN_NOFLAG. A TBox_ name in none of the lists (a later version's): its family's
// rule (TBox_Dungeon* stays, TBox_Field* goes: GUESS for names not in 1.9.0), any other TBox_ = CN_NOFLAG.
static inline int cn_kind(const char *n) {
    if (!n || strncmp(n, "TBox_", 5)) return CN_NONE;
    for (size_t i = 0; i < sizeof CN_STAYS_NAMES / sizeof *CN_STAYS_NAMES; i++)
        if (!strcmp(n, CN_STAYS_NAMES[i])) return CN_STAYS;
    for (size_t i = 0; i < sizeof CN_NOFLAG_NAMES / sizeof *CN_NOFLAG_NAMES; i++)
        if (!strcmp(n, CN_NOFLAG_NAMES[i])) return CN_NOFLAG;
    if (!strncmp(n, "TBox_Dungeon", 12)) return CN_STAYS;
    if (!strncmp(n, "TBox_Field", 10)) return CN_GONE;
    return CN_NOFLAG;
}
static inline const char *cn_kind_txt(int k) {
    return k == CN_GONE ? "gone" : k == CN_STAYS ? "stays" : k == CN_NOFLAG ? "noflag" : "none";
}
#endif  // SORA_CHESTNEAR_CORE

#if defined(NET_LOOT_GLUE) && !defined(SORA_CHESTNEAR_GLUE)
#define SORA_CHESTNEAR_GLUE
// (included by sora_net_loot.h after lt_near_diag: NETL, lt_*, LOG)
static int g_chest_near;  // live "set chestnear <m>" (0 = off)
static uint64_t cn_next;
static bool cn_live_set(const char *key, int v) {
    if (strcmp(key, "chestnear")) return false;
    int r = v < 0 ? 0 : v > 200 ? 200 : v;
    if (r == g_chest_near) return true;  // (a live rewrite re-applies every line: only a change logs)
    g_chest_near = r, cn_next = 0;
    LOG("[chestnear] chestnear %d: %s\n", g_chest_near, g_chest_near ? "every 5 s the chests (TBox_*) near Link, read only (lab)" : "off");
    return true;
}
static void cn_diag(uint64_t player, const float link[3], uint64_t now) {
    if (g_chest_near <= 0 || now < cn_next) return;
    cn_next = now + 5000;
    float r2 = (float)g_chest_near * (float)g_chest_near;
    int na = lt_all_actors(lt_q(player + 0x68), NETL.actors, LT_ACTORS), n = 0;
    LOG("[chestnear] begin t=%llu link=%.1f,%.1f,%.1f r=%d\n", (unsigned long long)(now / 1000), link[0], link[1], link[2], g_chest_near);
    for (int i = 0; i < na && n < 32; i++) {
        uint64_t a = NETL.actors[i];
        const char *nm = NETL.api->actor_name(a);
        int k = cn_kind(nm);
        if (k == CN_NONE) continue;
        float m[12], op[3] = {0, 0, 0};
        if (!lt_rd(a + 0x398, m, sizeof m) || !isfinite(m[3]) || !isfinite(m[7]) || !isfinite(m[11])) continue;
        float p[3] = {m[3], m[7], m[11]}, d2 = lt_d2(p, link);
        if (d2 > r2) continue;
        lt_rd(a + 0x4e8, op, sizeof op);  // (linkpos.c slatefade: +0x4e8 fade, +0x4ec start, +0x4f0 requested opacity)
        uint32_t hid = lt_hid(a);
        uint64_t unit = lt_q(a + 0x68);
        uint32_t id = lt_d(a + 0x60);
        int st = (int)lt_b(a + 0x64, 255), al = lt_alive(a, unit, id) ? 1 : 0, fl = hid ? lt_flag_val(nm, hid) : -1;
        n++;
        LOG("[chestnear] %s hid=%08x st=%d alive=%d d=%.1f at=%.1f,%.1f,%.1f fl=%d opac=%.2f %.2f %.2f kind=%s\n", nm, hid, st, al,
            sqrtf(d2), p[0], p[1], p[2], fl, op[0], op[1], op[2], cn_kind_txt(k));
    }
    LOG("[chestnear] end n=%d (actors %d)\n", n, na);
}
#endif
