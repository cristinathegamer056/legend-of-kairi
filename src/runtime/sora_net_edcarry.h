// s292 edmgcarry (DLL only, live `set edmgcarry 0|1`, default 0): "a hit lost when both hit the same enemy" (sb/s291/LAB_RESULTS.md
//   room s292c step x3). pc hit Bokoblin c93b49c1 while it held the esync claim: "[linkpos] damage 3 ... queued", "[sora] HIT ... damage 3",
//   then "owner Sora -> PC2 (claim: yield)". The 3 never rode (no addDamage call came for that enemy while the KH2 slide ran, GUESS why),
//   so the exe never saw a life drop, never captured it, and it was never sent (pc "edmg: tx 9 packets / 9 hits" before AND after).
//   It rode only with copy2's kill much later (n 3 + remote 13 = "damage 16 ... (remote part)"; drop 13 = all echo: dealt 0, not sent).
// The fix is a LEDGER of our own hits that were queued for the exe (sora.c wraps linkpos_damage_enemy / _ex) and not seen ridden yet:
//   - note: every local hit queued (actor, its map HashId, n, f54, f40); hits on one actor add up (highest f54 wins, its f40)
//   - capture (net_edmg_pump, the exe's ring): ANY captured drop of that actor = its queue entry rode (the exe moves the whole queued n
//     into one addDamage call), so its pending n goes to 0. A CARRIED credit of that hid comes off the captured dealt first: that part
//     was sent already at a yield (below), so the room never gets it twice, whichever comes first (yield or ride)
//   - yield (esync es_assign: owner was us, is somebody else now): the pending n of that hid goes out as ONE NET_EDMG hit (no kill) to
//     the room, at once; it becomes the carried credit. The local queue entry stays in the exe (it still rides here later: our own life
//     bar then shows it; its capture is the credit's)
//   - entries older than EDC_TTL_MS go (pending and credit): GUESS long enough for a ride that comes late, short enough that a stale
//     credit never eats a later genuine hit
// s292 edmgsend (live `set edmgsend 0|1|2`, default 1 since the s292f lab; needs this ledger = edmgcarry on): "a lost hit when both hit the same enemy"
//   (room s292d B round 3, sb/s291/LAB_RESULTS.md): pc hit copy2's Bokoblin for 5 + 16; both hits stayed in pc's exe queue, because pc's
//   copy got NO per-frame addDamage(a2 == 2, 0) call for ~2.5 s (its body "actor fixed 1", flags 0x104a019a in the enemy-velocity diag,
//   the whole time; GUESS: a sleep / fixed posture of that copy). No ride = no capture = nothing sent: copy2 never got the 21 (0 "edmg rx"
//   for 7a9884b2 there); they rode on pc only at the death, inside "damage 34 ... (remote part)". The same no-ride stall made x3 (s292c)
//   and copy2's own carried 5 in that round (also "actor fixed 1"); rounds with "actor fixed 0" rode in the next frame.
//   The fix: edc_stuck. A hit of ours that has not ridden here EDC_STUCK_MS after it was queued goes to the room anyway, as ONE NET_EDMG
//   hit (the same packet a yield sends), and becomes a carried credit as at a yield, so its later ride here is never sent twice
//   (edc_capture), and a yield after it has nothing left to send. Its credit lives EDC_STUCK_TTL_MS (a stall can last seconds).
//   Kill: the hit carries the kill flag when it reaches the life we know here: life (read at the hit, before it) minus our earlier
//   carried hits and the friends' EDMG hits received since that did not ride here either (edc_remote). Otherwise the owner would cap it
//   at life - 1 (edmg_remote_amount: a non-kill hit never kills) and the enemy would stand at 1 HP there. GUESS: the owner's life is <=
//   ours (ours lags while nothing rides here), so the estimate errs on the "no kill" side.
//   (s292f lab) "not ridden" is asked of the exe queue itself (edc_stuck_q's `queued` = linkpos_dmg_queued): no capture also
//   comes for a hit that DID ride but BotW took no life for (an Animal_Goat_A: "damage 4 ... applied to 72ec7bb118 (life 100 before)"
//   after each hit, life still 100, on both copies). Sending that one would hurt (and kill, by the estimate) an enemy that BotW keeps
//   whole here. Only the part still in the exe queue is sent; what rode without a capture is dropped (edc_stuck_q: stuck_rode).
//   An enemy whose kill went round the room (sent, received, or captured here) gets no stuck send for EDC_DEAD_MS (edc_mark_dead):
//   in the lab both copies kept sending "WITH THE KILL" for one Bokoblin, so each took the other for its killer.
// Pure core (no NET, no game: host test runtime/test/edcarry_test.c); the glue is in sora_net_edmg.h.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define EDC_MAX 32           // actors with a pending / carried hit at once (GUESS: a fight is a few enemies)
#define EDC_TTL_MS 10000     // GUESS (see above)
#define EDC_STUCK_MS 750     // (edmgsend) GUESS: a normal ride comes in the next frame or two (lab copies at 14-60 fps = 17-71 ms a frame);
                             // s292f: 300 ms was passed by a slow copy's hitch (pc p50 14 fps), the measured stalls were 1.5-2.8 s
#define EDC_DEAD_N 32         // (edmgsend) enemies remembered as killed in the room (a ring)
#define EDC_DEAD_MS 300000    // (edmgsend) GUESS, = sora_net_esync.h ES_DEAD_MS: no stuck send for one this long after its kill
#define EDC_STUCK_TTL_MS 30000  // (edmgsend) GUESS: the credit of a stuck send (the s292d stalls lasted 1.5-2.8 s)

// life = the enemy's life here when the newest of these hits was queued (-1 = not read); t0 = when the oldest pending hit was queued;
// rrx = friends' EDMG damage received for this hid since this entry exists (it did not ride here either); cttl = the credit's TTL
typedef struct { uint64_t actor; uint32_t hid; int n, f54, f40, carried; uint64_t t, ct; int life, rrx; uint64_t t0; uint32_t cttl; char name[48]; } EdcEnt;
typedef struct {
    EdcEnt e[EDC_MAX];
    struct { uint32_t notes, rides, yields, carried_hits, carried_dmg, credit_used, expired, full, nohid; uint32_t stuck_hits, stuck_dmg, stuck_kills, stuck_dead, stuck_rode; } st;
    uint32_t dead[EDC_DEAD_N]; uint64_t dead_t[EDC_DEAD_N]; int dead_i;  // (edmgsend: enemies whose kill went round the room lately)
} EdcTab;

static inline void edc_expire(EdcTab *T, uint64_t now) {
    for (int i = 0; i < EDC_MAX; i++) {
        EdcEnt *e = &T->e[i];
        if (!e->actor) continue;
        if (e->n > 0 && now >= e->t && now - e->t > EDC_TTL_MS) e->n = 0, T->st.expired++;
        if (e->carried > 0 && now >= e->ct && now - e->ct > (e->cttl ? e->cttl : EDC_TTL_MS)) e->carried = 0, T->st.expired++;
        if (e->n <= 0 && e->carried <= 0) memset(e, 0, sizeof *e);
    }
}
static inline EdcEnt *edc_by_actor(EdcTab *T, uint64_t actor) {
    for (int i = 0; actor && i < EDC_MAX; i++) if (T->e[i].actor == actor) return &T->e[i];
    return NULL;
}
// one of OUR hits, queued for the exe now. hid 0 (a spawned enemy, or not read) = not kept (never shared anyway). false = not kept.
// (s292 edmgsend) life = the enemy's life here before this hit (-1 = not read): only edc_stuck reads it
static inline bool edc_note_ln(EdcTab *T, uint64_t actor, uint32_t hid, int n, int f54, int f40, int life, const char *name, uint64_t now) {
    if (!actor || n <= 0) return false;
    if (!hid) { T->st.nohid++; return false; }
    edc_expire(T, now);
    EdcEnt *e = edc_by_actor(T, actor);
    if (e && e->hid != hid) memset(e, 0, sizeof *e), e = NULL;  // (another enemy in that actor's memory now)
    for (int i = 0; !e && i < EDC_MAX; i++) if (!T->e[i].actor) e = &T->e[i], memset(e, 0, sizeof *e);
    if (!e) { T->st.full++; return false; }
    e->actor = actor, e->hid = hid, T->st.notes++;
    if (e->n <= 0 || f54 > e->f54) e->f54 = f54, e->f40 = f40;
    if (e->n <= 0) e->t0 = now;  // (edmgsend: the oldest pending hit)
    e->n = e->n + n > 65535 ? 65535 : e->n + n, e->t = now, e->life = life;
    if (name && name[0]) {
        size_t k = 0;
        while (k < sizeof e->name - 1 && name[k]) e->name[k] = name[k], k++;
        e->name[k] = 0;
    }
    return true;
}
static inline bool edc_note_l(EdcTab *T, uint64_t actor, uint32_t hid, int n, int f54, int f40, int life, uint64_t now) {
    return edc_note_ln(T, actor, hid, n, f54, f40, life, NULL, now);
}
static inline bool edc_note(EdcTab *T, uint64_t actor, uint32_t hid, int n, int f54, int f40, uint64_t now) {
    return edc_note_l(T, actor, hid, n, f54, f40, -1, now);
}
// a captured drop of that actor (the exe ring): its queued hits rode. -> what of `dealt` still goes to the room (the carried credit
// of that hid comes off first).
static inline int edc_capture(EdcTab *T, uint64_t actor, uint32_t hid, int dealt, uint64_t now) {
    edc_expire(T, now);
    EdcEnt *e = edc_by_actor(T, actor);
    if (!e || (hid && e->hid != hid)) return dealt;
    if (e->n > 0) e->n = 0, T->st.rides++;
    e->rrx = 0, e->life = -1;  // (edmgsend: the friends' queued part rode in the same call; the next hit reads a fresh life)
    if (e->carried > 0 && dealt > 0) {
        int c = dealt < e->carried ? dealt : e->carried;
        e->carried -= c, dealt -= c, T->st.credit_used += (uint32_t)c;
    }
    if (e->n <= 0 && e->carried <= 0) memset(e, 0, sizeof *e);
    return dealt;
}
// we no longer own hid (esync): its hits that did not ride yet -> *n / *f54 / *f40 to send now (1), 0 = nothing pending
static inline int edc_yield(EdcTab *T, uint32_t hid, uint64_t now, int *n, int *f54, int *f40) {
    edc_expire(T, now);
    T->st.yields++;
    for (int i = 0; hid && i < EDC_MAX; i++) {
        EdcEnt *e = &T->e[i];
        if (e->hid != hid || e->n <= 0) continue;
        *n = e->n, *f54 = e->f54, *f40 = e->f40;
        e->carried = e->carried + e->n > 65535 ? 65535 : e->carried + e->n, e->ct = now, e->n = 0;
        T->st.carried_hits++, T->st.carried_dmg += (uint32_t)*n;
        return 1;
    }
    return 0;
}

// ---- (s292 edmgsend) ----
// a friend's EDMG hit for hid was received (queued / pending in the exe): it joins our stuck entry's queue there and has not ridden
// here either, so the life we know here is that much lower (edc_stuck's kill test). No entry of ours for hid = nothing kept.
static inline void edc_remote(EdcTab *T, uint32_t hid, int dealt) {
    for (int i = 0; hid && dealt > 0 && i < EDC_MAX; i++) {
        EdcEnt *e = &T->e[i];
        if (e->actor && e->hid == hid && (e->n > 0 || e->carried > 0)) e->rrx = e->rrx + dealt > 65535 ? 65535 : e->rrx + dealt;
    }
}
// a captured KILL of that actor here: nothing of it can ride any more (its leftover credit would only eat a later enemy's hit)
static inline void edc_forget(EdcTab *T, uint64_t actor, uint32_t hid) {
    EdcEnt *e = edc_by_actor(T, actor);
    if (e && (!hid || e->hid == hid)) memset(e, 0, sizeof *e);
}
// the kill of hid went round the room (ours sent, a friend's received, or one captured here): edc_stuck never sends for it again
// (s292f lab: both games kept sending stuck hits WITH THE KILL for the same Bokoblin, so each counted the other as its killer)
static inline void edc_mark_dead(EdcTab *T, uint32_t hid, uint64_t now) {
    if (!hid) return;
    for (int i = 0; i < EDC_DEAD_N; i++) if (T->dead[i] == hid) { T->dead_t[i] = now; return; }
    T->dead[T->dead_i] = hid, T->dead_t[T->dead_i] = now, T->dead_i = (T->dead_i + 1) % EDC_DEAD_N;
}
static inline bool edc_is_dead(const EdcTab *T, uint32_t hid, uint64_t now) {
    for (int i = 0; hid && i < EDC_DEAD_N; i++)
        if (T->dead[i] == hid) return now >= T->dead_t[i] && now - T->dead_t[i] < EDC_DEAD_MS;
    return false;
}
// our hits on an enemy that did not ride here within `stuck_ms` of the oldest one: the next such entry -> *hid / *n / *f54 / *f40 /
// *kill to send now (1; its n becomes a carried credit with EDC_STUCK_TTL_MS, as at a yield), 0 = none (call again until 0).
// kill = n reaches the life known here (life before the newest hit, minus our carried credit and the friends' hits since: edc_remote)
// queued (may be NULL = trust the ledger: host tests) = the local n still in the exe's damage queue for an actor (linkpos_dmg_queued):
// 0 = it rode (BotW took no life for it, or it was dropped): nothing is sent, the pending n goes; less than pending = only that much
// stays pending, its stuck_ms clock starting again (it is sent if it is still queued then)
static inline int edc_stuck_qn(EdcTab *T, uint64_t now, uint32_t stuck_ms, int (*queued)(uint64_t actor), uint32_t *hid, int *n, int *f54, int *f40,
                               int *kill, int *est, char *name_out, int name_cap) {
    edc_expire(T, now);
    for (int i = 0; i < EDC_MAX; i++) {
        EdcEnt *e = &T->e[i];
        if (!e->actor || e->n <= 0 || now < e->t0 || now - e->t0 < stuck_ms) continue;
        if (edc_is_dead(T, e->hid, now)) {  // (its kill went round the room already: nothing more to send; kept as a credit, so its ride here
            e->carried = e->carried + e->n > 65535 ? 65535 : e->carried + e->n, e->ct = now, e->n = 0;  //  is not sent either)
            if (e->cttl < EDC_STUCK_TTL_MS) e->cttl = EDC_STUCK_TTL_MS;
            T->st.stuck_dead++;
            continue;
        }
        if (queued) {  // (part of it rode: what is still queued may be a newer hit, its age unknown: its clock starts again now)
            int q = queued(e->actor);  // (s292f4: a goat's 11 rode, no life taken; the 26 queued 0.2 s later went at the 11's 750 ms)
            if (q < e->n) {
                T->st.stuck_rode++;
                e->n = q > 0 ? q : 0, e->t0 = now;
                continue;
            }
        }
        int left = e->life > 0 ? e->life - e->carried - e->rrx : 0;
        *hid = e->hid, *n = e->n, *f54 = e->f54, *f40 = e->f40, *kill = e->life > 0 && e->n >= left, *est = e->life > 0 ? left : -1;
        if (name_out && name_cap > 0) {
            int k = 0;
            while (k < name_cap - 1 && e->name[k]) name_out[k] = e->name[k], k++;
            name_out[k] = 0;
        }
        e->carried = e->carried + e->n > 65535 ? 65535 : e->carried + e->n, e->ct = now, e->n = 0;
        if (e->cttl < EDC_STUCK_TTL_MS) e->cttl = EDC_STUCK_TTL_MS;
        T->st.stuck_hits++, T->st.stuck_dmg += (uint32_t)*n, T->st.stuck_kills += *kill ? 1u : 0u;
        return 1;
    }
    return 0;
}
static inline int edc_stuck_q(EdcTab *T, uint64_t now, uint32_t stuck_ms, int (*queued)(uint64_t actor), uint32_t *hid, int *n, int *f54, int *f40,
                              int *kill, int *est) {
    return edc_stuck_qn(T, now, stuck_ms, queued, hid, n, f54, f40, kill, est, NULL, 0);
}
static inline int edc_stuck(EdcTab *T, uint64_t now, uint32_t stuck_ms, uint32_t *hid, int *n, int *f54, int *f40, int *kill, int *est) {
    return edc_stuck_q(T, now, stuck_ms, NULL, hid, n, f54, f40, kill, est);
}
