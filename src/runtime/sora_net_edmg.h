// s166 E2 (shared enemy HP, DLL side). Included by sora_net.h right after net_dests() (it uses NET, net_dests, net_send_to).
// docs/specs/2026-11-07-multiplayer-shared-enemy-hp-design.md sec 2 items 6-7, recon/S166_HELPER_EDMG_E2.md.
//   - each tick (net_edmg_pump): drain the exe's capture ring (linkpos_edmg_take) into NET_EDMG packets (up to 16 hits each,
//     own u16 seq), queue them, send each NET_EVENT_REPEAT times NET_EDMG_REP_MS apart to every peer of the mesh;
//   - on a NET_EDMG packet (net_edmg_recv): de-dupe by (peer, seq) and hand every hit to linkpos_edmg_apply.
//   Both exports are looked up with GetProcAddress: an exe without them (or without SAVAGEWIND_LINK_EDMG=1: apply returns -1,
//   take stays empty) = the feature is off, logged once.
//   live: `set edmg 0|1` (nothing sent / received hits ignored; the exe ring is still drained), `set edmglog 0|1`.
//   (s292 kills) live `set edmgcarry 0|1|2` (default 1 since the s292d lab; 0 = exactly as before): our hits that did not land yet when the esync claim goes to
//   a friend are sent then (sora_net_edcarry.h); 2 = also a line per carried hit. A friend's EDMG kill also marks that enemy dead for
//   the enemy sync (net_esync_dead, `set eskilled 1`, sora_net_esync.h).
//   (s292 losthit) live `set edmgsend 0|1|2` (default 1 since the s292f lab; 0 = exactly as before; needs edmgcarry on): our hits that did not land HERE within
//   EDC_STUCK_MS (no damage call for that enemy in this game: room s292d B round 3) are sent to the room anyway as one NET_EDMG hit and
//   kept as a credit, so their later landing here is not sent again (sora_net_edcarry.h edc_stuck); 2 = also a line per hit sent.
#pragma once
#include "sora_sharexp.h"  // (s270 co-op item 5: shared EXP rows, noted in net_edmg_recv)
#include "sora_net_edcarry.h"  // (s292 kills: the ledger of our hits that did not land yet)
#include "sora_net_killworld.h"  // (s306 killworld: the core; KW_OWN / KW_HIS / KW_WAIT)

// (s196 killsync, sora_net_kills.h, included after this file) every kill seen here goes on the kill list (killsync 0 = nothing):
// our own (name = the exe's actor name: Enemy_* only), and peer slot k's EDMG kill with what its apply returned (-1 / no exe fn = waiting)
static void net_kills_own(uint32_t hid, const char *name, uint64_t now);
static void net_kills_edmg(int k, uint32_t hid, int apply_ret, uint64_t now);
static void net_kills_edmg_part(uint32_t hid, const char *name, uint64_t now);
// (s292 kills, sora_net_esync.h glue, included after this file) an enemy that died in the room (our kill or a friend's EDMG kill, any
// actor: animals too): the enemy sync never claims / sends it again (`set eskilled 1`; 0 = nothing)
static void net_esync_dead(uint32_t hid, uint64_t now);

// (s292 kills) live "set edmgcarry 0|1|2" (default 1 since the s292d lab PASS; 0: the ledger is never touched, the pump sends exactly what it did)
static int g_net_edmg_carry = 1;
static int g_net_edmg_send = 1;  // (s292 losthit) live "set edmgsend 0|1|2" (default 1 since the s292f lab; 0: nothing new runs, the ledger's new fields are only kept)
static EdcTab NETEDC;
static bool net_edmg_carry_wanted(void) { return g_net_edmg_carry && g_net_edmg && NET.on && !g_net_loop; }
// sora.c's wrapper of linkpos_damage_enemy / _ex: one of OUR hits queued for the exe (hid read by the wrapper only when wanted;
// life = the enemy's life before this hit, read only with edmgsend on, else -1)
static void net_edmg_local_n(uint64_t actor, uint32_t hid, int n, int f54, int f40, int life, const char *name) {
    if (!net_edmg_carry_wanted()) return;
    edc_note_ln(&NETEDC, actor, hid, n, f54, f40, life, name, GetTickCount64());
}
static void net_edmg_local(uint64_t actor, uint32_t hid, int n, int f54, int f40, int life) {
    net_edmg_local_n(actor, hid, n, f54, f40, life, NULL);
}
static bool net_edmg_send_wanted(void) { return g_net_edmg_send && net_edmg_carry_wanted(); }

typedef struct { uint64_t actor, frame; uint32_t hid; int32_t dealt, before, after, f54, f40, kill; char name[48]; } NetExEdmg;  // = linkpos.c LinkposEdmg
_Static_assert(sizeof(NetExEdmg) == 96, "linkpos.c LinkposEdmg is 96 bytes");
// (s306 killworld, sora_net_killworld.h: the core here, its glue included by sora_net_kills.h's glue) a kill by world damage alone on an
// enemy a friend's game runs is his to credit (`set killworld 1`; 0 = net_kw_judge says KW_OWN at once, nothing else runs)
static int net_kw_judge(const NetExEdmg *b, int nd, uint64_t now);
static void net_kw_heard(int k, uint32_t hid, uint64_t now);
static void net_kw_pump(uint64_t now, int nd);
static int g_net_edmg_rpart;  // (s303) live "set edmgrpart 0|1", default 0
static inline bool net_edmg_rpart(const NetExEdmg *b) {
    return g_net_edmg_rpart && b->kill && (int64_t)b->before - b->after > b->dealt;
}

static struct {
    bool bound, size_logged;
    int (*take)(NetExEdmg *, int, int);                    // linkpos_edmg_take(out, max, sizeof)
    int (*apply)(uint32_t, int, int, int, int, int);       // linkpos_edmg_apply(hid, dealt, after, f54, f40, kill) -> 1 queued, 2 pending, 0 ignored, -1 off
    int (*stats)(uint64_t *, int);                         // linkpos_edmg_stats(out, n)
    int (*reset)(int *);                                   // (s197 S1, kill sync's Blood Moon clear) linkpos_edmg_reset(&kills): the pending map, queue, echoes go
    int (*queued)(uint64_t);                               // (s292 edmgsend) linkpos_dmg_queued(actor): our local n still in the exe's damage queue
    bool noq_logged;
    NetEdOut q[NET_EDMG_OUTQ]; int nq; uint16_t seq;
    struct { uint32_t tx_pkt, tx_ent, tx_send, tx_drop, tx_lost, rx_pkt, rx_dup, rx_bad, rx_ent, rx_queued, rx_pending, rx_ignored, rx_off, rx_nofn; } st;
} NETED;

static void net_edmg_bind(void) {
    if (NETED.bound) return;
    NETED.bound = true;
#ifndef NET_EDMG_NO_EXE  // (host tests set the function pointers themselves)
    HMODULE exe = GetModuleHandleA(NULL);
    NETED.take = (int (*)(NetExEdmg *, int, int))(void *)GetProcAddress(exe, "linkpos_edmg_take");
    NETED.apply = (int (*)(uint32_t, int, int, int, int, int))(void *)GetProcAddress(exe, "linkpos_edmg_apply");
    NETED.stats = (int (*)(uint64_t *, int))(void *)GetProcAddress(exe, "linkpos_edmg_stats");
    NETED.reset = (int (*)(int *))(void *)GetProcAddress(exe, "linkpos_edmg_reset");  // (s180 export, exe 22:21+; sora_levels.h calls it on a load)
    NETED.queued = (int (*)(uint64_t))(void *)GetProcAddress(exe, "linkpos_dmg_queued");  // (s292 export; an older exe: edmgsend sends nothing)
#endif
    if (NETED.take && NETED.apply) LOG("[net] edmg: exe exports found (take, apply%s): shared enemy HP %s (the exe also needs SAVAGEWIND_LINK_EDMG=1)\n",
                                       NETED.stats ? ", stats" : "", g_net_edmg ? "on" : "off (set edmg 1)");
    else LOG("[net] edmg: this exe has no linkpos_edmg_%s: shared enemy HP is OFF (install the exe of this build)\n", NETED.take ? "apply" : "take");
    if (!NETED.apply) NETED.take = NULL;  // (s167 review SF-5: an E1 exe has take but no apply: truly off, or our hits go one way)
}

// net on: no hits of an earlier session in the ring or the repeat queue, a fresh packet seq
static void net_edmg_reset(uint64_t now) {
    NETED.nq = 0, NETED.seq = (uint16_t)(now * 2654435761u >> 8);
    memset(&NETED.st, 0, sizeof NETED.st);
    memset(&NETEDC, 0, sizeof NETEDC);
    net_edmg_bind();
    NetExEdmg buf[NET_EDMG_MAX];
    for (int i = 0; NETED.take && i < 16; i++) if (NETED.take(buf, NET_EDMG_MAX, (int)sizeof buf[0]) <= 0) break;  // (hits from before)
}

// (s292 edmgsend) our hits that did not land here within EDC_STUCK_MS go to the room now (one NET_EDMG packet, up to NET_EDMG_MAX hits,
// queued like the pump's); a hit that reaches the life we know here carries the kill flag: then the same kill is queued here too
// (linkpos_edmg_apply: it lands with our stuck hits at the next damage call, and its capture is all echo: not sent again) and the
// enemy sync is told it died (eskilled)
static void net_edmg_send_stuck(uint64_t now) {
    NetEdEnt e[NET_EDMG_MAX];
    uint32_t hid;
    int k = 0, n, f54, f40, kill, est;
    if (!NETED.queued) {  // (without the exe's word a hit that rode with no life taken would look stuck: nothing is sent)
        if (!NETED.noq_logged) NETED.noq_logged = true, LOG("[net] edmgsend: this exe has no linkpos_dmg_queued: edmgsend sends nothing (install the exe of this build)\n");
        return;
    }
    char nm[48];
    while (k < NET_EDMG_MAX && edc_stuck_qn(&NETEDC, now, EDC_STUCK_MS, NETED.queued, &hid, &n, &f54, &f40, &kill, &est, nm, (int)sizeof nm)) {
        NetEdEnt *o = &e[k++];
        int aft = est > n ? est - n : 0;
        if (!kill && aft == 0) aft = 1;  // (non-kill hit: never send after == 0)
        o->hid = hid, o->dealt = (uint16_t)(n > 65535 ? 65535 : n), o->after = (uint16_t)(aft > 65535 ? 65535 : aft);
        o->f54 = (uint8_t)(f54 < 0 ? 0 : f54 > 255 ? 255 : f54), o->f40 = (uint8_t)(f40 < 0 ? 0 : f40 > 255 ? 255 : f40);
        o->flags = kill ? NEDF_KILL : 0;
        if (g_net_edmg_send > 1 || g_net_edmg_log)
            LOG("[net] edmg send: hid=%08x our %d damage (f54 %#x f40 %d) did not land here in %d ms (still in this exe's damage queue): sent to the room "
                "now (seq %u)%s (life known here %d)\n", hid, n, f54, f40, EDC_STUCK_MS, (unsigned)(uint16_t)(NETED.seq + 1), kill ? " WITH THE KILL" : "", est);
        if (kill) {
            int r = NETED.apply ? NETED.apply(hid, 0, 0, f54, f40, 1) : -1;
            net_kills_own(hid, nm, now);
            net_esync_dead(hid, now), edc_mark_dead(&NETEDC, hid, now);
            if (g_net_edmg_send > 1 || g_net_edmg_log) LOG("[net] edmg send: hid=%08x the same kill queued here too -> %d\n", hid, r);
        }
    }
    if (!k) return;
    uint8_t b[NET_EDMG_PKT];
    int len = net_pack_edmg(NET.me, ++NETED.seq, e, k, b, (int)sizeof b);
    if (len <= 0) { NET.st.err++; return; }
    NETED.st.tx_lost += (uint32_t)net_edout_push(NETED.q, &NETED.nq, b, len, now);
    if (net_rel_path() && NETED.nq) NETED.q[NETED.nq - 1].rep = 1;  // (as the pump's: a Melty room / UDP reliable event is sent once)
    NETED.st.tx_pkt++, NETED.st.tx_ent += (uint32_t)k;
}

static void net_edmg_pump(uint64_t now) {
    net_edmg_bind();
    if (!NETED.take) return;
    NetAddr d[NET_DESTS_MAX];
    int nd = g_net_edmg && !g_net_loop ? net_dests(d, false) : 0;
    NetExEdmg buf[NET_EDMG_MAX];
    net_kw_pump(now, nd);  // (s306 killworld: held world kills whose wait is over; none held = returns at once)
    for (int round = 0; round < 4; round++) {  // (the exe ring holds 32 = two packets)
        uint8_t kw[NET_EDMG_MAX] = {0};  // (s306 killworld: per hit KW_OWN = as before; else no kill credit / flag here)
        int n = NETED.take(buf, NET_EDMG_MAX, (int)sizeof buf[0]);
        if (n < 0) {
            if (!NETED.size_logged) NETED.size_logged = true, LOG("[net] edmg: linkpos_edmg_take refused the struct size %d (exe / DLL mismatch): shared enemy HP off\n", (int)sizeof buf[0]);
            NETED.take = NULL;
            return;
        }
        if (n == 0) break;
        for (int i = 0; i < n && g_net_edmg; i++)  // (s196 killsync: our own kills, also while alone = not sent)
            if (buf[i].kill && buf[i].hid) {
                if (net_edmg_rpart(&buf[i])) {
                    net_kills_edmg_part(buf[i].hid, buf[i].name, now);
                    LOG("[kills] hid=%08x: the killing blow here held a friend's part (drop %d, ours %d): his kill (s303)\n",
                        buf[i].hid, buf[i].before - buf[i].after, buf[i].dealt);
                } else if ((kw[i] = (uint8_t)net_kw_judge(&buf[i], nd, now)) == KW_OWN) net_kills_own(buf[i].hid, buf[i].name, now);
                net_esync_dead(buf[i].hid, now);
            }
        if (!nd) {  // (off, loopback or alone: these hits are not shared)
            if (net_edmg_send_wanted())  // (s292 edmgsend: they rode all the same: a friend who shows up later must not get them as "stuck")
                for (int i = 0; i < n; i++) (void)edc_capture(&NETEDC, buf[i].actor, buf[i].hid, buf[i].dealt, now);
            NETED.st.tx_drop += (uint32_t)n;
            continue;
        }
        NetEdEnt e[NET_EDMG_MAX];
        int k = 0;
        for (int i = 0; i < n; i++) {
            int dealt = buf[i].dealt;
            bool cut = false;  // (s292 edmgcarry: what a yield sent already comes off; a kill still goes, with what is left)
            if (g_net_edmg_carry) {
                int d2 = edc_capture(&NETEDC, buf[i].actor, buf[i].hid, dealt, now);
                cut = d2 != dealt, dealt = d2;
                if (cut && (g_net_edmg_carry > 1 || g_net_edmg_send > 1)) LOG("[net] edmg carry: hid=%08x landed here now: %d of its %d were sent at the hand-over already\n", buf[i].hid, buf[i].dealt - dealt, buf[i].dealt);
                if (buf[i].kill && g_net_edmg_send) edc_forget(&NETEDC, buf[i].actor, buf[i].hid), edc_mark_dead(&NETEDC, buf[i].hid, now);  // (s292 edmgsend: dead here, its credit is spent)
            }
            bool rp = net_edmg_rpart(&buf[i]) || kw[i] != KW_OWN;  // (s306 killworld: a held / his kill goes as a non-kill hit, as rpart's)
            if (!buf[i].hid || (dealt <= 0 && !(cut && buf[i].kill && !rp))) continue;  // (hid 0 = a spawned enemy: stays local)
            NetEdEnt *o = &e[k++];
            o->hid = buf[i].hid, o->dealt = (uint16_t)(dealt < 0 ? 0 : dealt > 65535 ? 65535 : dealt);
            o->after = (uint16_t)(buf[i].after < 0 ? 0 : buf[i].after > 65535 ? 65535 : buf[i].after);
            if (rp && o->after == 0) o->after = 1;  // (not a kill packet: never trigger old after==0 peek)
            o->f54 = (uint8_t)(buf[i].f54 < 0 ? 0 : buf[i].f54 > 255 ? 255 : buf[i].f54);
            o->f40 = (uint8_t)(buf[i].f40 < 0 ? 0 : buf[i].f40 > 255 ? 255 : buf[i].f40);
            o->flags = buf[i].kill && !rp ? NEDF_KILL : 0;
            if (g_net_edmg_log)
                LOG("[net] edmg tx hid=%08x %s dealt=%d after=%d kill=%d f54=%d f40=%d (seq %u)%s\n", buf[i].hid, buf[i].name, buf[i].dealt, buf[i].after,
                    buf[i].kill, buf[i].f54, buf[i].f40, (unsigned)(uint16_t)(NETED.seq + 1),
                    kw[i] == KW_WAIT ? " (killworld: held, sent as a non-kill hit)" : kw[i] == KW_HIS ? " (killworld: his kill, sent as a non-kill hit)" : "");
        }
        if (!k) continue;
        uint8_t b[NET_EDMG_PKT];
        int len = net_pack_edmg(NET.me, ++NETED.seq, e, k, b, (int)sizeof b);
        if (len <= 0) { NET.st.err++; continue; }
        NETED.st.tx_lost += (uint32_t)net_edout_push(NETED.q, &NETED.nq, b, len, now);
        if (net_rel_path() && NETED.nq) NETED.q[NETED.nq - 1].rep = 1;  // (s292: or the UDP reliable layer)  // (s187: a Melty room event is reliable: sent once, no repeats)
        NETED.st.tx_pkt++, NETED.st.tx_ent += (uint32_t)k;
    }
    if (nd && net_edmg_send_wanted()) net_edmg_send_stuck(now);  // (s292 edmgsend: after this tick's captures)
    NetEdOut o;
    if (!nd) { NETED.nq = 0; return; }
    if (NET.melty && !sora_melty_connected()) return;  // (s189 review N1: sent once in a room, so wait for the connection)
    while (net_edout_due(NETED.q, &NETED.nq, now, &o)) {
        net_send_all(d, nd, o.b, o.len);
        NETED.st.tx_send++;
    }
}

// (s292 edmgcarry) the esync claim of hid just went from us to a friend (es_assign: on_yield): our hits on it that did not land yet
// go to the room now as one NET_EDMG hit (no kill), queued like the pump's (sent at its next flush); the ledger keeps them as a credit
static void net_edmg_on_yield(uint32_t hid, uint64_t now) {
    if (!net_edmg_carry_wanted()) return;
    int dmg = 0, f54 = 0, f40 = 0;
    if (!edc_yield(&NETEDC, hid, now, &dmg, &f54, &f40)) return;
    net_edmg_bind();
    NetEdEnt e = {hid, (uint16_t)(dmg > 65535 ? 65535 : dmg), 1, (uint8_t)(f54 < 0 ? 0 : f54 > 255 ? 255 : f54), (uint8_t)(f40 < 0 ? 0 : f40 > 255 ? 255 : f40), 0};
    uint8_t b[NET_EDMG_PKT];
    int len = net_pack_edmg(NET.me, ++NETED.seq, &e, 1, b, (int)sizeof b);
    if (len <= 0) { NET.st.err++; return; }
    NETED.st.tx_lost += (uint32_t)net_edout_push(NETED.q, &NETED.nq, b, len, now);
    if (net_rel_path() && NETED.nq) NETED.q[NETED.nq - 1].rep = 1;  // (as the pump's: a Melty room / UDP reliable event is sent once)
    NETED.st.tx_pkt++, NETED.st.tx_ent++;
    if (g_net_edmg_carry > 1 || g_net_edmg_log)
        LOG("[net] edmg carry: hid=%08x went to a friend before our %d damage (f54 %#x f40 %d) landed here: sent to the room now (seq %u)\n", hid, dmg, f54, f40, (unsigned)NETED.seq);
}

// (s270 sharexp, sora_sharexp.h) slot k's live kill was queued here: note it when I am alive, he is on my map and within
// sharexpr m of me (his last SNAP's feet). Off = never called.
static void net_sharexp_note(int k, uint32_t hid, uint64_t now) {
    const NetPeerSlot *sl = &NET.slot[k];
    float d = -1;
    const char *no = NET.dead ? "you are down" : !NET.have_feet ? "no position of yours" : sl->hidden ? "he is on another map"
                     : sl->p.n <= 0 ? "no position of his" : NULL;
    if (!no && !sx_near(NET.feet, sl->p.ring[sl->p.n - 1].feet, (float)g_sharexp_r, &d)) no = "too far";
    if (no) {
        SX.nfar++;
        if (g_sharexp_log) LOG("[sora] shared EXP: peer %d's kill hid=%08x not shared (%s, %.0f m)\n", k + 1, hid, no, d);
        return;
    }
    sx_note(hid, k, d, now);
    if (g_sharexp_log) LOG("[sora] shared EXP: peer %d killed hid=%08x %.0f m from you: noted\n", k + 1, hid, d);
}

// a NET_EDMG packet from slot k (header already checked by net_unpack_ex)
static void net_edmg_recv(int k, const uint8_t *buf, int n, uint64_t now) {
    NetPeerSlot *sl = &NET.slot[k];
    NetEdEnt e[NET_EDMG_MAX];
    uint8_t pl = 0;
    uint16_t sq = 0;
    int cnt = net_unpack_edmg(buf, n, &pl, &sq, e);
    if (cnt <= 0) { NETED.st.rx_bad++; return; }
    if (!net_edseq_fresh(&sl->ed, sq)) { NETED.st.rx_dup++; return; }  // (one of the NET_EVENT_REPEAT copies)
    NETED.st.rx_pkt++;
    net_edmg_bind();
    for (int i = 0; i < cnt; i++) {
        NETED.st.rx_ent++;
        if (!g_net_edmg) { NETED.st.rx_off++; continue; }
        if (!NETED.apply) {
            NETED.st.rx_nofn++;
            if (e[i].flags & NEDF_KILL) net_kills_edmg(k, e[i].hid, -1, now), net_kw_heard(k, e[i].hid, now);  // (s196: waiting; s306 killworld)
            continue;
        }
        int r = NETED.apply(e[i].hid, e[i].dealt, e[i].after, e[i].f54, e[i].f40, e[i].flags & NEDF_KILL ? 1 : 0);
        if ((r == 1 || r == 2) && g_net_edmg_send) edc_remote(&NETEDC, e[i].hid, e[i].dealt);  // (s292 edmgsend: the life we know here)
        if ((e[i].flags & NEDF_KILL) && g_net_edmg_send) edc_mark_dead(&NETEDC, e[i].hid, now);  // (s292 edmgsend: his kill: none of ours after it)
        if (e[i].flags & NEDF_KILL) net_kills_edmg(k, e[i].hid, r, now), net_esync_dead(e[i].hid, now), net_kw_heard(k, e[i].hid, now);  // (s196 killsync; s292 eskilled; s306 killworld)
        if (g_sharexp && r == 1 && (e[i].flags & NEDF_KILL)) net_sharexp_note(k, e[i].hid, now);  // (s270 sharexp)
        if (r == 1) NETED.st.rx_queued++;
        else if (r == 2) NETED.st.rx_pending++;
        else NETED.st.rx_ignored++;
        if (g_net_edmg_log)
            LOG("[net] edmg rx peer %d hid=%08x dealt=%u after=%u kill=%d f54=%u f40=%u (seq %u) -> %s\n", k + 1, e[i].hid, e[i].dealt, e[i].after,
                e[i].flags & NEDF_KILL ? 1 : 0, e[i].f54, e[i].f40, (unsigned)sq,
                r == 1 ? "queued" : r == 2 ? "pending (not loaded here)" : r < 0 ? "exe has the capture off" : "ignored (dead / deleting)");
    }
}

static void net_edmg_diag(void) {
    LOG("[net] edmg (%s%s): tx %u packets / %u hits (sent %u, dropped %u: off / alone / loopback, lost %u: queue full); rx %u packets / %u hits "
        "(repeats skipped %u, bad %u): queued %u, pending %u, ignored %u, off %u, no exe fn %u\n", g_net_edmg ? "on" : "OFF", NETED.take && NETED.apply ? "" : ", NO EXE SUPPORT",
        NETED.st.tx_pkt, NETED.st.tx_ent, NETED.st.tx_send, NETED.st.tx_drop, NETED.st.tx_lost, NETED.st.rx_pkt, NETED.st.rx_ent, NETED.st.rx_dup, NETED.st.rx_bad,
        NETED.st.rx_queued, NETED.st.rx_pending, NETED.st.rx_ignored, NETED.st.rx_off, NETED.st.rx_nofn);
    LOG("[net] edmg carry (%s): our hits noted %u (no hid %u, table full %u), landed %u, hand-overs looked at %u, carried %u hits / %u damage, "
        "credit used %u, expired %u\n", g_net_edmg_carry ? g_net_edmg_carry > 1 ? "on, log" : "on" : "off (set edmgcarry 1)", NETEDC.st.notes, NETEDC.st.nohid,
        NETEDC.st.full, NETEDC.st.rides, NETEDC.st.yields, NETEDC.st.carried_hits, NETEDC.st.carried_dmg, NETEDC.st.credit_used, NETEDC.st.expired);
    LOG("[net] edmg send (%s): our hits that did not land here in %d ms, sent anyway: %u hits / %u damage, %u with the kill; "
        "not sent (that enemy's kill went round the room already) %u, (it rode here, no life taken) %u\n",
        g_net_edmg_send ? g_net_edmg_carry ? g_net_edmg_send > 1 ? "on, log" : "on" : "on, but edmgcarry 0 = nothing (it uses that ledger)" : "off (set edmgsend 1)",
        EDC_STUCK_MS, NETEDC.st.stuck_hits, NETEDC.st.stuck_dmg, NETEDC.st.stuck_kills, NETEDC.st.stuck_dead, NETEDC.st.stuck_rode);
    uint64_t v[17];
    int c = NETED.stats ? NETED.stats(v, 17) : 0;
    if (c >= 17)
        LOG("[net] edmg exe: applied %llu (queued %llu, pending %llu, ignored %llu), rides %llu (dead on arrival %llu, expired %llu), echo subtracted %llu, "
            "pending hit when loaded %llu, queue full %llu; captured %llu (lost: ring full %llu), local-only (spawned) %llu; pending map %llu entries "
            "(%llu kills), evicted %llu, expired %llu\n",
            (unsigned long long)v[0], (unsigned long long)v[1], (unsigned long long)v[2], (unsigned long long)v[3], (unsigned long long)v[4],
            (unsigned long long)v[5], (unsigned long long)v[9], (unsigned long long)v[6], (unsigned long long)v[7], (unsigned long long)v[8],
            (unsigned long long)v[10], (unsigned long long)v[11], (unsigned long long)v[12], (unsigned long long)v[13], (unsigned long long)v[14],
            (unsigned long long)v[15], (unsigned long long)v[16]);
}
