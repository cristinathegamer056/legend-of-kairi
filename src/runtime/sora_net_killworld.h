// s306 killworld (DLL only, live `set killworld 0|1`, default 0 = exactly as before; `set killworldms <ms>`, default KW_WAIT_MS).
//   GLITCHES 204 / recon/s305/S305_HELPER_MPBUGS305.md "BUG B": in a two-copy room Junior a9c0055b took the same native world damage
//   (a synced bomb barrel / burn: GUESS which) in BOTH games, and each game's own native tick dealt the last HP ("edmg tx dealt=1 after=0
//   kill=1" on both). Both called it "(own kill)" (net_edmg_pump -> net_kills_own), both sent a kill packet, each ignored the other's
//   ("dead / deleting"). The loot was saved by the tie rule (sora_net_loot.h: the lower id keeps its drops), but the credit counted
//   twice (Melty's "kill" beat on both).
// The rule (key on): a captured KILL whose last drop held no hit of ours (no Sora / party hit noted in the edmgcarry ledger for that
//   actor: sora_net_edcarry.h, every hit sora.c queues for the exe goes through it) on an enemy whose enemy-sync OWNER is a friend who is
//   in the room (esync: the friend's game runs that enemy's brain) is NOT credited here at once: the owner's game decides.
//     - his kill packet (NET_EDMG with the kill flag) came already (KW_HEARD_MS)            -> his kill: no credit here (KW_HIS)
//     - else it is HELD (KW_WAIT) for killworldms: his kill packet in that time            -> his kill (resolved, no credit here)
//                                                   none in that time (only OUR world had the effect: a barrel he never saw)
//                                                                                          -> our kill after all: credited here then and
//                                                                                             the kill is sent (dealt 0 + kill flag: his
//                                                                                             game runs the death with its drops rule)
//     - our hit is in the drop / we own it / no owner known / no friend in the room / esync off / net off / alone / key off / ledger off
//                                                                                          -> as before: our kill at once (KW_OWN)
//   While held, the drop goes out as a NON-kill hit (after >= 1), so the owner's copy takes the damage but never dies of it alone
//   (linkpos_edmg.h edmg_remote_amount: capped at life - 1); the late kill packet (or his own world) finishes it. No 0-HP zombie:
//   at worst the owner's copy stands at >= 1 HP for killworldms, then dies.
//   A held kill is credited at once (no packet yet: sent at the next pump) before the kill list is forgotten (load, Blood Moon,
//   killsclear, killsync off), so a credit never lands on the list of the new world. net on (a new session): the held ones go.
// Pure core here (host test runtime/test/kills_test.c, a two-game exchange); the glue (#ifdef NET_KILLS_GLUE) is included by
// sora_net_kills.h's glue (NET, NETES, NETED, NETEDC, NETK, LOG; tested by runtime/test/net_glue_test.c).
#ifndef SORA_NET_KILLWORLD_CORE  // (no #pragma once: the core comes in with sora_net_edmg.h, the glue later with sora_net_kills.h's glue)
#define SORA_NET_KILLWORLD_CORE
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "sora_net_edcarry.h"

#define KW_MAX 32            // held kills at once (GUESS: a fight is a few enemies; full = credited at once, as before)
#define KW_WAIT_MS 2000      // GUESS: the friend's kill packet comes this soon when his world had the same effect (a Melty room
                             // relays an event in ~0.1-0.5 s; the synced barrel / fire lands there one trip later)
#define KW_WAIT_MIN 250
#define KW_WAIT_MAX 10000
#define KW_HEARD_N 32        // friends' kills remembered (a ring)
#define KW_HEARD_MS 5000     // GUESS, = sora_net_loot.h LT_REMOTE_KILL_MS: a friend's kill this recent makes our world kill his

enum { KW_OWN = 0, KW_HIS = 1, KW_WAIT = 2 };
typedef struct { uint32_t hid; uint64_t t; int owner, f54, f40; bool credited; char name[48]; } KwPend;
typedef struct {
    KwPend p[KW_MAX]; int np;
    uint32_t heard[KW_HEARD_N]; uint64_t heard_t[KW_HEARD_N]; uint8_t heard_pl[KW_HEARD_N]; int hi;
    struct { uint32_t judged, ours, world, his_now, held, resolved, fallback, credit_clear, full, dropped; } st;
} KwTab;

// the edmgcarry ledger has a hit of ours on this actor that rode in this drop (pending n) or was sent ahead (carried credit)
static inline bool kw_ours(const EdcTab *T, uint64_t actor, uint32_t hid) {
    for (int i = 0; actor && i < EDC_MAX; i++) {
        const EdcEnt *e = &T->e[i];
        if (e->actor == actor && (!hid || e->hid == hid) && (e->n > 0 || e->carried > 0)) return true;
    }
    return false;
}
// THE decision. on = the key + the ledger live; sent = the hits go to somebody (net on, a destination); owner = the esync owner's
// player id (-1 none / not known / not a live peer); ours = kw_ours; heard = kw_heard_recent
static inline int kw_judge(bool on, bool sent, int owner, int me, bool ours, bool heard) {
    if (!on || !sent || owner < 0 || owner == me || ours) return KW_OWN;
    return heard ? KW_HIS : KW_WAIT;
}
// a friend's kill of hid came (NET_EDMG kill flag) from player pl
static inline void kw_heard_note(KwTab *T, uint32_t hid, uint8_t pl, uint64_t now) {
    if (!hid) return;
    for (int i = 0; i < KW_HEARD_N; i++)
        if (T->heard[i] == hid) { T->heard_t[i] = now ? now : 1, T->heard_pl[i] = pl; return; }
    T->heard[T->hi] = hid, T->heard_t[T->hi] = now ? now : 1, T->heard_pl[T->hi] = pl, T->hi = (T->hi + 1) % KW_HEARD_N;
}
// a friend's kill of hid came in the last KW_HEARD_MS: his player id + 1, 0 = none
static inline int kw_heard_recent(const KwTab *T, uint32_t hid, uint64_t now) {
    for (int i = 0; hid && i < KW_HEARD_N; i++)
        if (T->heard[i] == hid) return now >= T->heard_t[i] && now - T->heard_t[i] <= KW_HEARD_MS ? T->heard_pl[i] + 1 : 0;
    return 0;
}
// hold a kill: 1 = held, 2 = that hid is held already (kept as it was), 0 = the table is full (the caller credits it at once)
static inline int kw_hold(KwTab *T, uint32_t hid, const char *name, int owner, int f54, int f40, uint64_t now) {
    if (!hid) return 0;
    for (int i = 0; i < T->np; i++) if (T->p[i].hid == hid) return 2;
    if (T->np >= KW_MAX) return 0;
    KwPend *p = &T->p[T->np++];
    memset(p, 0, sizeof *p);
    p->hid = hid, p->t = now, p->owner = owner, p->f54 = f54, p->f40 = f40;
    for (int k = 0; name && k < (int)sizeof p->name - 1 && name[k]; k++) p->name[k] = name[k];
    return 1;
}
static inline void kw_del(KwTab *T, int i) { T->p[i] = T->p[--T->np]; }
// (s309 kwloot) hid's world kill is held here and not credited yet (a list clear's credit = ours already): its verdict is still open
static inline bool kw_holds(const KwTab *T, uint32_t hid) {
    for (int i = 0; hid && i < T->np; i++)
        if (T->p[i].hid == hid) return !T->p[i].credited;
    return false;
}
// his kill came: the held kill of hid (removed) -> 1 (*out filled), 0 = none held
static inline int kw_resolve(KwTab *T, uint32_t hid, KwPend *out) {
    for (int i = 0; hid && i < T->np; i++)
        if (T->p[i].hid == hid) { if (out) *out = T->p[i]; kw_del(T, i); return 1; }
    return 0;
}
// the next held kill whose time is up (removed) -> 1, 0 = none due. A credited one (kw_credit_all) is due at once.
static inline int kw_due(KwTab *T, uint64_t now, uint32_t wait_ms, KwPend *out) {
    for (int i = 0; i < T->np; i++)
        if (T->p[i].credited || now < T->p[i].t || now - T->p[i].t >= wait_ms) { *out = T->p[i]; kw_del(T, i); return 1; }
    return 0;
}
// any held kill (removed) -> 1 (the key went off: each is ours now, as before), 0 = none
static inline int kw_take_any(KwTab *T, KwPend *out) {
    if (!T->np) return 0;
    *out = T->p[T->np - 1], T->np--;
    return 1;
}
static inline uint32_t kw_wait_clamp(int v) { return (uint32_t)(v < KW_WAIT_MIN ? KW_WAIT_MIN : v > KW_WAIT_MAX ? KW_WAIT_MAX : v); }
#endif  // SORA_NET_KILLWORLD_CORE

#if defined(NET_KILLS_GLUE) && !defined(SORA_NET_KILLWORLD_GLUE)
#define SORA_NET_KILLWORLD_GLUE
// ===================== GLUE (included by sora_net_kills.h's glue: NET, NETES, NETED, NETEDC, NETK, net_kills_own, LOG) =====================
static int g_net_kw;                      // live "set killworld 0|1" (default 0: net_kw_judge says KW_OWN at once = exactly as before)
static int g_net_kw_ms = KW_WAIT_MS;      // live "set killworldms <ms>" (KW_WAIT_MIN..KW_WAIT_MAX)
static KwTab NETKW;
static bool net_kw_log(void) { return g_net_kills_log || g_net_edmg_log; }  // (per-event lines: killslog or edmglog)
static bool net_kw_on(void) { return g_net_kw && net_edmg_carry_wanted(); }  // (the ledger tells our hits from the world's)

// the esync owner of hid as a LIVE peer's player id (his slot in *slot), -1 = none: esync off / not running, not in its table, no
// owner, we own it, or the owner is not a live peer here (left / fading: nobody else would decide)
static int net_kw_owner(uint32_t hid, int *slot) {
    if (slot) *slot = -1;
    if (!hid || !g_net_esync || !NETES.active) return -1;
    EsEnt *e = es_find(&NETES.c, hid);
    if (!e || e->owner < 0 || e->owner == NET.me) return e ? e->owner : -1;
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used && NET.slot[k].p.st == PEER_LIVE && NET.slot[k].p.player == (uint8_t)e->owner) {
            if (slot) *slot = k;
            return e->owner;
        }
    return -1;
}
static const char *net_kw_who(int k) { return k >= 0 && k < NET_MAX_PEERS && NET.slot[k].p.name[0] ? NET.slot[k].p.name : "a friend"; }

// net_edmg_pump: a captured kill b (not a friend's part: rpart said no). nd = destinations. -> KW_OWN (credit it now, as before),
// KW_HIS (a friend's kill of it came already: no credit), KW_WAIT (held: no credit, no kill flag on the wire now)
static int net_kw_judge(const NetExEdmg *b, int nd, uint64_t now) {
    if (!g_net_kw) return KW_OWN;  // (key 0: nothing read, nothing counted)
    bool on = net_kw_on();
    int k = -1, owner = on && nd ? net_kw_owner(b->hid, &k) : -1;
    if (owner >= 0 && owner != NET.me) NETKW.st.judged++;
    bool ours = owner >= 0 && owner != NET.me && kw_ours(&NETEDC, b->actor, b->hid);
    int heard = owner >= 0 && owner != NET.me && !ours ? kw_heard_recent(&NETKW, b->hid, now) : 0;
    int j = kw_judge(on, nd > 0, owner, NET.me, ours, heard != 0);
    if (j == KW_OWN) {
        if (ours) {
            NETKW.st.ours++;
            if (net_kw_log()) LOG("[kills] hid=%08x %s: %s runs it, but a hit of ours was in the killing drop: our kill (killworld)\n", b->hid, b->name, net_kw_who(k));
        }
        return KW_OWN;
    }
    NETKW.st.world++;
    if (j == KW_HIS) {
        NETKW.st.his_now++;
        if (net_kw_log()) LOG("[kills] hid=%08x %s: world damage took its last HP here; player %d's kill of it came already: his kill, no credit here (killworld)\n",
                              b->hid, b->name, heard - 1);
        EV_LOG("killworld", "hid=%08x act=his owner=%d", b->hid, owner);
        return KW_HIS;
    }
    int r = kw_hold(&NETKW, b->hid, b->name, owner, b->f54, b->f40, now);
    if (!r) {
        NETKW.st.full++;
        if (net_kw_log()) LOG("[kills] hid=%08x %s: world kill on %s's enemy, but %d held already: our kill now (as before)\n", b->hid, b->name, net_kw_who(k), KW_MAX);
        return KW_OWN;
    }
    if (r == 1) NETKW.st.held++;
    if (net_kw_log())
        LOG("[kills] hid=%08x %s: world damage (no hit of ours) took its last HP here; %s (player %d) runs it: his game decides; ours after %d ms if his kill "
            "does not come (killworld)\n", b->hid, b->name, net_kw_who(k), owner, g_net_kw_ms);
    EV_LOG("killworld", "hid=%08x act=held owner=%d ms=%d", b->hid, owner, g_net_kw_ms);
    return KW_WAIT;
}

// (s309 kwloot) sora_net_loot.h's death scan: a death here whose kill this table holds waits for the verdict (his / ours / time up)
// before its drops are judged. Nothing is held with the key 0 (net_kw_judge returns at once), so loot is exactly as before then.
static bool net_kw_holds(uint32_t hid) { return NETKW.np && kw_holds(&NETKW, hid); }

// net_edmg_recv: slot k's kill of hid came (NEDF_KILL). A held one is his now.
static void net_kw_heard(int k, uint32_t hid, uint64_t now) {
    if (!g_net_kw || !hid) return;
    uint8_t pl = k >= 0 && k < NET_MAX_PEERS ? NET.slot[k].p.player : 0;
    kw_heard_note(&NETKW, hid, pl, now);
    KwPend p;
    if (!kw_resolve(&NETKW, hid, &p)) return;
    NETKW.st.resolved++;
    if (net_kw_log())
        LOG("[kills] hid=%08x %s: %s's kill of it came %llu ms after our world kill: his kill, no credit here%s (killworld)\n", hid, p.name, net_kw_who(k),
            (unsigned long long)(now >= p.t ? now - p.t : 0), p.credited ? " (credited here already before a list clear)" : "");
    EV_LOG("killworld", "hid=%08x act=came from=%u ms=%llu", hid, (unsigned)pl, (unsigned long long)(now >= p.t ? now - p.t : 0));
}

// net_edmg_pump, every tick: held kills whose time is up (or all, the key / ledger / net went off) are ours after all: credited (unless a
// list clear credited them) and, with somebody to send to, sent as one NET_EDMG packet of kill-only hits (dealt 0, after 0, kill flag)
static void net_kw_pump(uint64_t now, int nd) {
    if (!NETKW.np) return;
    bool all = !net_kw_on();
    NetEdEnt e[NET_EDMG_MAX];
    int c = 0;
    KwPend p;
    while (c < NET_EDMG_MAX && (all ? kw_take_any(&NETKW, &p) : kw_due(&NETKW, now, (uint32_t)g_net_kw_ms, &p))) {
        if (!p.credited) net_kills_own(p.hid, p.name, now);
        NETKW.st.fallback++;
        if (nd) {
            NetEdEnt *o = &e[c++];
            o->hid = p.hid, o->dealt = 0, o->after = 0, o->flags = NEDF_KILL;
            o->f54 = (uint8_t)(p.f54 < 0 ? 0 : p.f54 > 255 ? 255 : p.f54), o->f40 = (uint8_t)(p.f40 < 0 ? 0 : p.f40 > 255 ? 255 : p.f40);
        }
        if (net_kw_log())
            LOG("[kills] hid=%08x %s: no kill of it from player %d in %llu ms%s: our kill after all%s (killworld)\n", p.hid, p.name, p.owner,
                (unsigned long long)(now >= p.t ? now - p.t : 0), all ? " (killworld / the ledger / net went off)" : "", nd ? ", the kill sent to the room" : "");
        EV_LOG("killworld", "hid=%08x act=own owner=%d ms=%llu sent=%d", p.hid, p.owner, (unsigned long long)(now >= p.t ? now - p.t : 0), nd ? 1 : 0);
    }
    if (!c) return;
    uint8_t b[NET_EDMG_PKT];
    int len = net_pack_edmg(NET.me, ++NETED.seq, e, c, b, (int)sizeof b);
    if (len <= 0) { NET.st.err++; return; }
    NETED.st.tx_lost += (uint32_t)net_edout_push(NETED.q, &NETED.nq, b, len, now);
    if (net_rel_path() && NETED.nq) NETED.q[NETED.nq - 1].rep = 1;  // (as the pump's: a Melty room / UDP reliable event is sent once)
    NETED.st.tx_pkt++, NETED.st.tx_ent += (uint32_t)c;
}

// net_kills_forget (load, Blood Moon, killsclear, killsync off, a new room session): the held kills are credited NOW, so they land on the
// list that is about to go (as they would have without the key), never on the new one; their packets still go at the next pump
static void net_kw_credit_all(uint64_t now) {
    for (int i = 0; i < NETKW.np; i++)
        if (!NETKW.p[i].credited) net_kills_own(NETKW.p[i].hid, NETKW.p[i].name, now), NETKW.p[i].credited = true, NETKW.st.credit_clear++;
}
// net on (net_kills_reset): a held kill of the last session goes (nobody of that session to send it to), the friends' kills too
static void net_kw_reset(void) {
    if (NETKW.np) {
        NETKW.st.dropped += (uint32_t)NETKW.np;
        LOG("[kills] net on: %d held world kill(s) of the last session dropped (killworld)\n", NETKW.np);
    }
    NETKW.np = 0, memset(NETKW.heard, 0, sizeof NETKW.heard), NETKW.hi = 0;
}

static bool net_kw_live_set(const char *key, int v) {
    if (!strcmp(key, "killworld")) {
        int c = v != 0;
        if (g_net_kw == c) return true;
        g_net_kw = c;
        LOG("[kills] killworld %d: %s\n", c, c ? "a kill by world damage alone (no hit of ours in it) on an enemy a friend's game runs (esync owner) is his game's to "
            "credit; ours only if his kill does not come in killworldms" : "every kill this game's world made is our own at once (as before)");
        if (c && !net_edmg_carry_wanted()) LOG("[kills] killworld: NOTHING yet: it needs the edmgcarry ledger (set edmgcarry 1, edmg on, net on)\n");
    } else if (!strcmp(key, "killworldms")) {
        uint32_t c = kw_wait_clamp(v);
        if ((uint32_t)g_net_kw_ms == c) return true;
        g_net_kw_ms = (int)c;
        LOG("[kills] killworldms %d: a held world kill waits this long for the friend's kill\n", g_net_kw_ms);
    } else return false;
    return true;
}
static void net_kw_diag(void) {
    if (!g_net_kw && !NETKW.st.judged && !NETKW.np) return;  // (never on: no line)
    LOG("[kills] killworld %s (wait %d ms): kills on a friend's enemy looked at %u: our hit in it %u, world damage only %u (his kill there already %u, held %u: "
        "his came %u, ours after all %u, credited at a list clear %u); table full %u, dropped at net on %u; held now %d\n",
        g_net_kw ? net_kw_on() ? "on" : "on, but IDLE (needs edmgcarry 1 + edmg + net)" : "off", g_net_kw_ms, NETKW.st.judged, NETKW.st.ours, NETKW.st.world,
        NETKW.st.his_now, NETKW.st.held, NETKW.st.resolved, NETKW.st.fallback, NETKW.st.credit_clear, NETKW.st.full, NETKW.st.dropped, NETKW.np);
}
#endif  // NET_KILLS_GLUE (SORA_NET_KILLWORLD_GLUE)
