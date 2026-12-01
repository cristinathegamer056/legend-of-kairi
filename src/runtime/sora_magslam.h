// sora_magslam.h (s292 magslam): the slammer's side of "slam a Magnesis object onto the other Sora" (live "set magslam 0|1",
// default 1 since the s292g lab; keys, the friend's side and the netmaghold fix: sora_net_objs.h; pure parts: sora_magslam_core.h, host test
// runtime/test/magslam_test.c). Included by sora_duel.h after du_magnet_pull; ms_frame from du_frame, every mod frame.
// Our Magnesis object (BotW's rune, no_our_mag: held now, or let go MS_AFTER_MS ago at most and still alive) is sampled each
// frame; faster than magslamv m/s (over >= 60 ms) with its reach (magslamr cm) inside the duel opponent's drawn body (KH2's
// Sora part as the duel's other tests: 55 cm round, 15..125 cm above his feet) = ONE duel HIT, src 8 "Magnesis", a finisher
// (NDH_FINISH: his duelrag knocks him down; an older game takes it as damage, no knock-down unless it is a finisher there too:
// every build since s286 knocks down on NDH_FINISH). Damage: Power 100, S = Str + Keyblade Str (GUESS: a plain physical hit;
// KH2 has no Magnesis). One hit per slam (calm 0.4 s before the next), at most one per 1.5 s.
// Outside a duel (live magslamfree, the user s292: "You shouldn't need to duel"): the same slam rules against any drawn friend send
// one NDO_HIT with the reserved duel id MS_FREE_ID (src 8); his game (ms_free_take, from du_on_msg) knocks him down and takes a
// little life (magslamdmg % of his max, never below 1 left: "Knockdown + a little damage"). An older game drops it (no duel of
// that id). The Melty recipe's "hits": "none" is about weapons / spells (MP_ANSWERS 3); this is the user's own ruling.
// magslamfree 0: as before, nothing outside a duel (magslamlog 1 says so once).
#pragma once
#include "sora_magslam_core.h"

#define MS_POW 100          // GUESS (a plain hit's Power)
#define MS_FREE_ID 0x4D534C4Du  // "MSLM": the duel id of a slam outside a duel (net_unpack_duel refuses id 0; a real duel's random
                                // id equal to it: 1 in 4 billion, and its own duel path is checked first)
// g_magslam_free / g_magslam_dmg live in sora_net_objs.h (neon F2)
#include "sora_rockhit.h"  // (s300 rockhit: magslamrock, BotW's own impulse hit from a friend's object dropped; rh_frame first in ms_frame)
static MsSeen g_ms_seen;
static struct {
    MsState s;
    uint64_t actor, unit, released;  // the object followed (held now, or let go at `released`)
    uint32_t id;
    uint64_t said_off;               // (the "outside a duel" line, once per 10 s)
    uint16_t hseq;                   // (magslamfree) our hits outside a duel
} MSLM;

static void ms_frame(uint64_t now) {
    rh_frame(now);  // (s300 rockhit: magslamrock 0 = nothing)
    if (!g_magslam || !g_on || !NET.on) { if (MSLM.s.h) ms_reset(&MSLM.s, 0), MSLM.actor = 0; return; }
    no_bind();
    uint32_t h = 0;
    uint64_t a = no_our_mag(&h);
    if (a && h) {
        if (h != MSLM.s.h || a != MSLM.actor) {
            ms_reset(&MSLM.s, h);
            MSLM.actor = a, MSLM.unit = no_rd64(a + 0x68), MSLM.id = no_rd32(a + 0x60);
            if (g_magslam_log) LOG("[magslam] our Magnesis holds %#x: watched\n", h);
        }
        MSLM.released = 0;
    } else if (MSLM.s.h) {  // (let go: a drop still slams for MS_AFTER_MS)
        if (!MSLM.released) MSLM.released = now ? now : 1;
        if (!ms_after_ok(MSLM.released, now) || !no_alive(MSLM.actor, MSLM.unit, MSLM.id)) {
            if (g_magslam_log) LOG("[magslam] %#x no longer watched (%s)\n", MSLM.s.h, no_alive(MSLM.actor, MSLM.unit, MSLM.id) ? "let go 2 s ago" : "gone");
            ms_reset(&MSLM.s, 0), MSLM.actor = 0;
            return;
        }
    } else return;
    float m[12];
    if (!no_mtx(MSLM.actor, m)) return;
    float c[3] = {m[3], m[7], m[11]}, from[3] = {c[0], c[1], c[2]};
    ms_add(&MSLM.s, now, c);
    float v = ms_speed(&MSLM.s, from), to_u = 0.01f * g_k, r = (float)g_magslam_r * 0.01f;
    float e[3];
    bool fight = g_duel && DU.sm.phase == DU_FIGHT && du_opp_feet(e, now), touch = false;
    int who = -1;
    if (fight) touch = ms_touch(c, r, e, DU_BODY_R_CM * to_u, DU_BODY_Y0_CM * to_u, DU_BODY_H_CM * to_u);
    else
        for (int k = 0; k < NET_MAX_PEERS && !touch; k++)  // (outside a duel: any friend, for the one line)
            if (du_peer_feet(k, e, now) && ms_touch(c, r, e, DU_BODY_R_CM * to_u, DU_BODY_Y0_CM * to_u, DU_BODY_H_CM * to_u)) touch = true, who = k;
    bool free = !fight && g_magslam_free && !du_sm_live(&DU.sm);  // (we are in no duel at all; touch = against any friend, who)
    int d = free ? ms_judge_free(&MSLM.s, now, v, touch, (float)g_magslam_v) : ms_judge(&MSLM.s, now, v, fight, touch, (float)g_magslam_v);
    if (d == MSD_NODUEL && g_magslam_log && now >= MSLM.said_off)
        LOG("[magslam] %#x slams through %s's Sora at %.1f m/s outside a duel: no hit (the room's answer: no PvP / friendly fire)\n", MSLM.s.h,
            NET.slot[who].p.name[0] ? NET.slot[who].p.name : "a friend", v), MSLM.said_off = now + 10000;
    if (d == MSD_COOL && !free && g_magslam_log) LOG("[magslam] %#x through %s at %.1f m/s: no hit (1.5 s between hits)\n", MSLM.s.h, du_who(), v);
    if (d == MSD_COOL && free && g_magslam_log) LOG("[magslam] %#x through %s at %.1f m/s: no hit (1.5 s between hits)\n", MSLM.s.h, NET.slot[who].p.name, v);
    if (d != MSD_HIT) return;
    if (free && who >= 0) {  // (magslamfree) one NDO_HIT with MS_FREE_ID to him: his game knocks him down (ms_free_take)
        NetDuelMsg fm = {.op = NDO_HIT, .id = MS_FREE_ID, .hseq = ++MSLM.hseq, .power = MS_POW, .src = DU_SRC_MAGNESIS, .flags = NDH_FINISH, .react = 3};
        memcpy(fm.from, from, 12);
        float fat[3] = {e[0], e[1] + 0.9f * g_k, e[2]};
        memcpy(fm.at, fat, 12);
        if (sora_fx_count() < 24) sora_fx_event(kbfx_name("hit_finish"), fat, 0, to_u);
        bool sent = net_duel_send(who, &fm, now);
        LOG("[magslam] %#x slams into %s at %.1f m/s outside a duel (%.2f m flat, %+.2f m over his feet%s): HIT #%u (no duel: knock-down + magslamdmg)%s\n",
            MSLM.s.h, NET.slot[who].p.name, v, hypotf(c[0] - e[0], c[2] - e[2]), c[1] - e[1], MSLM.released ? ", let go of" : ", held", fm.hseq,
            sent ? "" : ": NOT SENT (no slot)");
        return;
    }
    NetDuelMsg hm = {.power = MS_POW, .src = DU_SRC_MAGNESIS, .flags = NDH_FINISH, .react = 3, .atkp = 0};
    hm.stat = (uint16_t)(sl_str_of(&SL_LV[sl_lv() - 1]) + SL_KEY_STR);
    float at[3] = {e[0], e[1] + 0.9f * g_k, e[2]};
    if (sora_fx_count() < 24) sora_fx_event(kbfx_name("hit_finish"), at, 0, to_u);  // (the finisher's spark: it reaches friends as an fx event)
    memcpy(g_du_from_next, from, sizeof g_du_from_next), g_du_from_set = true;      // (a Guard facing where it came from blocks it)
    LOG("[magslam] %#x slams into %s at %.1f m/s (%.2f m flat, %+.2f m over his feet%s): HIT #%u (src 8 Magnesis, a finisher)\n", MSLM.s.h, du_who(), v,
        hypotf(c[0] - e[0], c[2] - e[2]), c[1] - e[1], MSLM.released ? ", let go of" : ", held", DU.hseq + 1);
    du_hit_out(&hm, at, now);
}

// (s293 slamfix) a slam hit on us (the duel's du_take_hit, ms_free_take below): magslamguard's clock (sora_net_objs.h no_sg_hit)
static void ms_guard_hit(uint64_t now, const char *why) { no_sg_hit(now, why); }

// (magslamfree) the victim's side: a friend's slam outside a duel (du_on_msg's NDO_HIT with MS_FREE_ID, src 8)
static void ms_free_take(int k, const NetDuelMsg *m, uint64_t now) {
    const char *who = k >= 0 && k < NET_MAX_PEERS && NET.slot[k].p.name[0] ? NET.slot[k].p.name : "a friend";
    if (!ms_seen_new(&g_ms_seen, k, m->hseq, now)) return;  // (a UDP copy)
    if (!g_magslam || !g_magslam_free || du_sm_live(&DU.sm)) {
        if (g_magslam_log) LOG("[magslam] %s's slam #%u outside a duel: ignored (%s)\n", who, m->hseq, !g_magslam ? "magslam 0" : !g_magslam_free ? "magslamfree 0" : "we are in a duel");
        return;
    }
    {   // (s300 review 3 S9) at most one per 1.4 s per slot, and only from a friend whose believed Sora is near our Link
        static MsFreeRate rate;
        static uint64_t said_at;
        float hf[3];
        bool his = k >= 0 && k < NET_MAX_PEERS && NET.slot[k].used && no_his_feet(NET.slot[k].p.player, now, hf);
        bool our_ok = NOB.our_at && now >= NOB.our_at && now - NOB.our_at <= 500;
        int why = ms_free_ok(&rate, k, now, his ? hf : NULL, our_ok ? NOB.our_feet : NULL);
        if (why) {
            if (now >= said_at) said_at = now + 2000, LOG("[magslam] %s's slam #%u outside a duel: refused (%s)\n", who, m->hseq,
                why == 1 ? "a 2nd one within 1.4 s" : "his Sora is not near ours (35 m) or not drawn");
            return;
        }
    }
    int life = linkpos_link_life();
    if (life <= 0) return;
    extern int g_hud_life_max;
    int after = ms_free_life(life, g_hud_life_max, g_magslam_dmg);
    bool wrote = after == life || du_life_set(after);
    ms_guard_hit(now, "a slam outside a duel");  // (s293 slamfix: the guard's clock; magslamguard 0 = nothing changes)
    bool ok = du_knock();
    LOG("[magslam] slammed by %s's Magnesis object (#%u, no duel): knocked down%s, life %d -> %d (magslamdmg %d %% of %d, never below 1)%s\n", who, m->hseq,
        ok ? "" : " NOT (no linkpos_link_knock in this exe)", life, wrote ? after : life, g_magslam_dmg, g_hud_life_max, wrote ? "" : ": the life write was refused");
}
