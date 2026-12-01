// sora_rockhit.h (s300 rockhit; design recon/s297/S297_HELPER_ROCKHIT.md section 5, report recon/s300/S300_HELPER_ROCKHIT.md):
// a friend's Magnesis object that falls on / swings into our Link outside a duel ALSO hit us with BotW's own impulse damage
// (the s297 lab: `player addDamage a2 4 damage 8 f50 0x6 f54 0x15` per rock hit, on top of / instead of our slam's
// magslamdmg). Live `magslamrock 1`: that BotW hit is dropped while the object is his (held, or let go of < NO_HELD_MS ago, then
// until it rests here, at most RH_CAP_MS): only our slam counts (sora_magslam.h ms_free_take). DLL only (sw_api vt_hook, exe s175+).
//
// How (1.9.0, Ghidra static, s297 report): the player's calcDamage gathers damage slot 4 ("Impulse") in 0x7000b8b458. It reads the
// impulse record R = *(Link +0x708) and FIRST asks the damage manager's vslot 53 (dm vtable +0x1a8)(dm, R): true = no slot-4
// damage this frame. Vslot 53 of the player's dm (vtable 0x7001cd77d0) = 0x7000cc5290 (resolves R's source, asks it). We hook
// that slot: R's source (R+0 = BaseProcLink linkdata = the source actor's proc unit (actor +0x68), R+8 = its id (actor +0x60))
// on our protected list -> return true (x0 = 1) without BotW's function; anything else -> BotW's own function (hook_orig).
// GUESS until a lab reads it live: R+0 / R+8 hold the rock in the lab case, and vslot 53 runs in the frame of the hit.
// TRAP (s297): never vt_hook player slot 47 (addDamage): hook_orig runs the RAW recompiled function, bypassing the exe's
// hle_override (linkpos dmg_add_player_hook: Guard, fall drop, knock, khdef, Second Chance). Slot 53 has no exe override
// (checked s300: no hle_override / sora_sites row at 0x7000cc5290).
//
// Bind checks (all must hold, else one "refused" line and the feature stays idle until magslamrock 0 -> 1): sw_api with read /
// frame_id / vt_hook / vt_unhook / hook_orig / actor_name; game 1.9.0 (sora_sites dmg_add_player == 0x7000cc4fbc); Link's dm
// (*(Link +0x840)) vtable == 0x7001cd77d0, its slot 47 == sora_sites dmg_add_player, its slot 53 == 0x7000cc5290.
// Active only while magslamrock && magslam && magslamfree && Sora mode && the net is on && no duel of ours is live
// (du_sm_live); else unhooked: off = exactly today's calls (the slot holds BotW's own function again).
// The hook runs on ANY guest thread: reads only through api->read, the list through a seqlock (rh_pub_read), no allocation, no
// lock, no LOG, no guest call; what it saw goes into a lock-free ring the frame side logs from.
// Live: magslamrock 0|1 (default 0), rockhitlog 0|1 (default 0: each slot-4 source's name, once a second per source, so a lab
// proves R = the rock; and the list's ins / outs). Parsed in sora_duel.h du_live_key.
// Needs (sora_net_objs.h before it): NOB, no_bind, no_link_actor, no_rd64, no_rd32, no_alive, no_mtx, no_who, NO_VALID,
// NO_HELD_MS, NO_TRK_N; sora_duel.h: DU, du_sm_live; sora_magslam.h: g_magslam_free; g_magslam, g_on, NET, LOG.
// Multiplayer: no packets. A hot reload: the exe unhooks the old copy's slot (sw_api_dll_switch); the new copy hooks again.
// A reboot (RT_ON_RESET forgets the table without writing slots): the slot no longer holds our stub -> forgotten, hooked again.
#pragma once
#include "sora_rockhit_core.h"

#define RH_DMVT_190 0x7001cd77d0ull     // the player's damage manager vtable (Ghidra 0x7101cd77d0, main190_flat.bin, 57 slots)
#define RH_SLOT_ADD 47                  // addDamage (must hold dmg_add_player: never hooked)
#define RH_SLOT_IGN 53                  // "ignore this impulse source" (hooked)
#define RH_IGN_190 0x7000cc5290ull      // what slot 53 holds on 1.9.0
#define RH_ADD_190 0x7000cc4fbcull      // sora_sites dmg_add_player, 1.9.0 row

static int g_magslam_rock = 0, g_rockhit_log = 0;  // (s300) live magslamrock (default 0 until its lab) / rockhitlog
static RhPub g_rh_pub;
static RhRing g_rh_ring;
static struct {
    const SwApi *api;             // (set before the hook goes in; the hook reads it)
    int id;                       // vt_hook id, -1 = none
    bool hooked, refused;
    uint64_t vt, stub;            // the hooked vtable, what slot 53 held right after the hook (our stub)
    RhEnt t[RH_TRK_N];
    uint32_t rd, lost;            // ring reader
    RhSrcLog sl;                  // (rockhitlog)
    uint64_t calls_said;
    uint32_t blocks, hits;        // since the hook went in
} RH = {.id = -1};
static long g_rh_calls;           // vslot 53 calls (atomic, the hook)

// ANY thread: R's source on the fresh list -> true (no slot-4 damage this frame), else BotW's own vslot 53
static void rh_hook(Cpu *c, int id, void *u) {
    (void)u;
    const SwApi *a = RH.api;
    uint64_t dm = c->x[0], actor = 0, R = 0, unit = 0;
    uint32_t sid = 0;
    __atomic_add_fetch(&g_rh_calls, 1, __ATOMIC_RELAXED);
    // (slot 53 itself reads *(dm +0x18) +0x708, not its x1: the same here)
    if (a && a->read(dm + 0x18, &actor, 8) && actor && a->read(actor + 0x708, &R, 8) && R && a->read(R, &unit, 8) && a->read(R + 8, &sid, 4)) {
        RhSnap s;
        uint64_t f = a->frame_id();
        int k = rh_pub_read(&g_rh_pub, &s) ? rh_judge(&s, f, actor, unit, sid) : RHJ_STALE;
        RhRec r = {.unit = unit, .frame = f, .id = sid, .why = (int8_t)k, .row = k >= 0 ? s.row[k] : 0xff};
        rh_ring_put(&g_rh_ring, &r);
        if (k >= 0) { c->x[0] = 1; return; }
    }
    a->hook_orig(c, id);
}

static void rh_list_clear(void) {
    RhSnap s;
    memset(&s, 0, sizeof s);
    rh_pub_write(&g_rh_pub, &s);
}
static void rh_off(const char *why) {
    if (!RH.hooked) return;
    RH.api->vt_unhook(RH.id);
    RH.id = -1, RH.hooked = false;
    rh_list_clear();
    memset(RH.t, 0, sizeof RH.t);
    LOG("[magslam] rockhit hook off (%s): BotW's own impulse hits on us run again (%u dropped in %u hits while on)\n", why, RH.blocks, RH.hits);
}
static void rh_refuse(const char *why, uint64_t vt, uint64_t s47, uint64_t s53) {
    RH.refused = true;
    LOG("[magslam] rockhit refused: %s (dm vtable %llx slot 47 %llx slot 53 %llx; want %llx / %llx / %llx): magslamrock idle\n", why,
        (unsigned long long)vt, (unsigned long long)s47, (unsigned long long)s53, (unsigned long long)RH_DMVT_190, (unsigned long long)RH_ADD_190,
        (unsigned long long)RH_IGN_190);
}
// the frame: the bind checks, then the hook. false = not hooked (refused, or no Link yet: tried again next frame)
static bool rh_on(void) {
    if (RH.refused) return false;
    const SwApi *a = NOB.api;
    const SoraSites *ss = NOB.ss;
    if (!SW_HAS(a, read) || !SW_HAS(a, frame_id) || !SW_HAS(a, vt_hook) || !SW_HAS(a, vt_unhook) || !SW_HAS(a, hook_orig) || !SW_HAS(a, actor_name) || !ss) {
        rh_refuse("this exe has no sw_api hooks (needs the s175+ exe)", 0, 0, 0);
        return false;
    }
    if (ss->dmg_add_player != RH_ADD_190) { rh_refuse("not BotW 1.9.0", 0, ss->dmg_add_player, 0); return false; }
    uint64_t link = no_link_actor(), dm = link ? no_rd64(link + 0x840) : 0;
    if (!NO_VALID(dm)) return false;  // (no Link / damage manager yet: next frame)
    uint64_t vt = no_rd64(dm), s47 = NO_VALID(vt) ? no_rd64(vt + RH_SLOT_ADD * 8) : 0, s53 = NO_VALID(vt) ? no_rd64(vt + RH_SLOT_IGN * 8) : 0;
    if (vt != RH_DMVT_190 || s47 != ss->dmg_add_player || s53 != RH_IGN_190) {
        rh_refuse(vt != RH_DMVT_190 ? "Link's damage manager is not the player's class we know" : "the dm vtable's slots are not BotW's own (another hook?)", vt, s47, s53);
        return false;
    }
    RH.api = a;
    rh_list_clear();
    memset(RH.t, 0, sizeof RH.t);
    RH.rd = __atomic_load_n(&g_rh_ring.w, __ATOMIC_ACQUIRE), RH.lost = 0, RH.blocks = RH.hits = 0, RH.calls_said = 0;
    memset(&RH.sl, 0, sizeof RH.sl);
    __atomic_store_n(&g_rh_calls, 0, __ATOMIC_RELAXED);
    int id = a->vt_hook(vt, RH_SLOT_IGN, rh_hook, NULL, "magslamrock player dm vslot 53");
    if (id < 0) { rh_refuse("vt_hook refused (all sw_api hook slots used / a foreign stub there)", vt, s47, s53); return false; }
    RH.id = id, RH.hooked = true, RH.vt = vt, RH.stub = no_rd64(vt + RH_SLOT_IGN * 8);
    LOG("[magslam] rockhit hook on: player dm vtable %llx slot 53 (was %llx, now %llx), hook id %d (rockhitlog %d): a friend's Magnesis object "
        "no longer hits us with BotW's own impulse damage outside a duel\n", (unsigned long long)vt, (unsigned long long)s53, (unsigned long long)RH.stub, id, g_rockhit_log);
    return true;
}

// the frame: his held objects (NOB.tk) -> our rows -> the list
static void rh_track(uint64_t now) {
    for (int i = 0; i < NO_TRK_N; i++) {
        const NoTrk *k = &NOB.tk[i];
        if (!k->h || !k->actor) continue;
        int j = rh_ent_find(RH.t, RH_TRK_N, k->h, k->unit, k->id);
        if ((!k->o.his_until && k->o.hold <= 0) || (no_mag_h && k->h == no_mag_h)) {
            if (j >= 0) {
                if (g_rockhit_log && RH.t[j].on)
                    LOG("[magslam] rockhit: %s %#x is ours now: off the list\n", RH.t[j].name, RH.t[j].h);
                memset(&RH.t[j], 0, sizeof RH.t[j]);
            }
            continue;
        }
        if (!k->o.his_until) continue;
        if (j < 0) {
            if (!rh_held_recent(k->o.his_until, NO_HELD_MS, now) || !no_alive(k->actor, k->unit, k->id) || (j = rh_ent_slot(RH.t, RH_TRK_N)) < 0) continue;
            rh_ent_init(&RH.t[j], k->h, k->actor, k->unit, k->id, k->o.his_id, k->name);
        }
        RH.t[j].his_id = k->o.his_id;
        rh_ent_held(&RH.t[j], k->o.his_until, NO_HELD_MS);
    }
    for (int j = 0; j < RH_TRK_N; j++) {
        RhEnt *e = &RH.t[j];
        if (!e->used) continue;
        if (!no_alive(e->actor, e->unit, e->id)) {
            if (g_rockhit_log && e->on) LOG("[magslam] rockhit: %s %#x gone (deleted / unloaded): off the list\n", e->name, e->h);
            memset(e, 0, sizeof *e);
            continue;
        }
        float m[12];
        if (no_mtx(e->actor, m)) { float p[3] = {m[3], m[7], m[11]}; rh_ent_move(e, now, p); }
        bool on = rh_ent_protect(e, now);
        if (on != e->on && g_rockhit_log)
            LOG("[magslam] rockhit: %s's %s %#x %s\n", no_who(e->his_id), e->name, e->h,
                on ? "protected (he holds it / let go of it): BotW's impulse hit from it is dropped"
                   : now < e->his_until ? "off the list" : rh_ent_rested(e, now) ? "rests here: off the list" : "10 s after his last hold: off the list");
        e->on = on;
    }
    int idx[RH_PUB_N];
    int n = rh_pick(RH.t, RH_TRK_N, idx, RH_PUB_N);
    RhSnap s;
    memset(&s, 0, sizeof s);
    s.frame = RH.api->frame_id(), s.link = no_link_actor(), s.n = (uint32_t)n;
    if (!s.frame) s.frame = 1;
    for (int i = 0; i < n; i++) s.unit[i] = RH.t[idx[i]].unit, s.id[i] = RH.t[idx[i]].id, s.row[i] = (uint8_t)idx[i];
    rh_pub_write(&g_rh_pub, &s);
}
// the frame: what the hook saw -> the log lines
static void rh_drain(uint64_t now) {
    RhRec r;
    while (rh_ring_get(&g_rh_ring, &RH.rd, &r, &RH.lost)) {
        if (r.why >= 0) {
            RH.blocks++;
            RhEnt *e = r.row < RH_TRK_N && RH.t[r.row].used && RH.t[r.row].unit == r.unit && RH.t[r.row].id == r.id ? &RH.t[r.row] : NULL;
            if (!e) { LOG("[magslam] rockhit: an impulse hit on us dropped (its row went before the log: unit %llx id %#x)\n", (unsigned long long)r.unit, r.id); continue; }
            if (!rh_ent_block(e, now)) continue;
            RH.hits++;
            LOG("[magslam] rockhit: %s's %s %#x impulse hit on us dropped (BotW's own hit; only our slam counts), %.1f m/s here, hit #%u\n",
                no_who(e->his_id), e->name, e->h, e->v, RH.hits);
        }
        if (!g_rockhit_log || !rh_srclog_new(&RH.sl, r.unit, r.id, now)) continue;
        uint64_t a = NO_VALID(r.unit) ? no_rd64(r.unit + 0x48) : 0;
        bool same = NO_VALID(a) && no_rd32(a + 0x60) == r.id;
        static const char *const why[] = {"", "dropped", "the list is stale (BotW's damage runs)", "not our Link's damage manager (BotW's damage runs)",
                                          "no source (BotW's damage runs)", "not on the list (BotW's damage runs)"};
        int w = r.why >= 0 ? 1 : -r.why + 1;
        LOG("[magslam] rockhitlog: slot-4 impulse source %s (unit %llx id %#x, actor %llx, frame %llu): %s\n", same ? RH.api->actor_name(a) : "(unreadable / id differs)",
            (unsigned long long)r.unit, r.id, (unsigned long long)(same ? a : 0), (unsigned long long)r.frame, w >= 1 && w <= 5 ? why[w] : "?");
    }
    if (g_rockhit_log && RH.lost) LOG("[magslam] rockhitlog: %u hook records lost (the ring lapped)\n", RH.lost), RH.lost = 0;
}
// every mod frame, first line of sora_magslam.h ms_frame
static void rh_frame(uint64_t now) {
    bool want = g_magslam_rock && g_magslam && g_magslam_free && g_on && NET.on && !du_sm_live(&DU.sm);
    if (!want) {
        if (RH.hooked)
            rh_off(!g_magslam_rock ? "magslamrock 0" : !g_magslam ? "magslam 0" : !g_magslam_free ? "magslamfree 0" : !g_on ? "Sora mode off"
                                                                                                    : !NET.on ? "net off" : "a duel is live");
        return;
    }
    no_bind();
    if (RH.hooked && no_rd64(RH.vt + RH_SLOT_IGN * 8) != RH.stub) {  // (a reboot forgot the table: nothing to unhook)
        LOG("[magslam] rockhit: slot 53 no longer holds our stub (game reboot?): hook forgotten, put in again\n");
        RH.id = -1, RH.hooked = false;
        rh_list_clear();
    }
    if (!RH.hooked && !rh_on()) return;
    rh_drain(now);
    rh_track(now);
    if (g_rockhit_log && now >= RH.calls_said) {
        RH.calls_said = now + 10000;
        int on = 0;
        for (int j = 0; j < RH_TRK_N; j++) on += RH.t[j].used && RH.t[j].on;
        LOG("[magslam] rockhitlog: vslot 53 calls %ld, %d protected now, %u dropped (%u hits)\n", __atomic_load_n(&g_rh_calls, __ATOMIC_RELAXED), on, RH.blocks, RH.hits);
    }
}
// du_live_key (sora_duel.h): -> true = taken
static bool rh_live_set(const char *key, int v) {
    if (!strcmp(key, "magslamrock")) {
        if (g_magslam_rock == (v != 0)) return true;  // (a live rewrite re-applies every line: one line on a change only)
        g_magslam_rock = v != 0, RH.refused = false;   // (a new "1" retries a refused bind once)
        if (!g_magslam_rock) rh_off("magslamrock 0");
        LOG("[magslam] magslamrock %d (%s)\n", g_magslam_rock,
            g_magslam_rock ? "outside a duel, BotW's own impulse damage from a friend's Magnesis object is dropped: only our slam counts (needs magslamfree 1)" : "off: as before");
    } else if (!strcmp(key, "rockhitlog")) {
        if (g_rockhit_log != (v != 0)) g_rockhit_log = v != 0, LOG("[magslam] rockhitlog %d\n", g_rockhit_log);
    } else return false;
    return true;
}
