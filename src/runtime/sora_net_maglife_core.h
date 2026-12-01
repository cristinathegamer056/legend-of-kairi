// sora_net_maglife_core.h (s311 sync311): netmaglife, the pure part (host test runtime/test/maglife_test.c).
// Why: a friend's metal crate (Obj_BreakBoxIron, DamageParam Breakable) does not move in our world while he holds it with
// Magnesis: the s289 rule keeps a breakable out of its body (an old barrel broke when followed), and netmagbrk (warp it to his
// place every frame) BROKE our copy when he lifted it (s300 lab300: pc_l3.log:16388 / 19090, "ours moved at most 2.391 m in a
// frame", copy2 still held it whole). The iron crate's bdmgparam (1.9.0 romfs, read s311): mass 10000, ImpulseThresholdLv1
// 150000 -> ImpulseDamageLv1 20 (Lv2 / Lv3 20 too): a 10 t body put 2 m into the ground in one frame gets a contact impulse over
// the threshold = 20 damage = broken (GUESS: the s300 break is that impulse; it fits "life 0 -> BotW breaks it", which
// linkpos_break_hit relies on, VERIFIED s55 / s289).
// The guard: while we follow a friend's breakable (he holds it, or we put it at his place and it settles), its life (actor
// +0x848, the int32 linkpos_break_hit writes) is raised ONCE to NML_BIG; at the end it is put back (to what it had, or less if
// it took damage beyond NML_BIG's margin: never more). Our world then never breaks a crate the friend still holds whole; a
// break of HIS (NET_OBJEV BREAK) ends the guard first, so his break still breaks ours. Written once, not every frame: a
// damage hit in between only lowers NML_BIG.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define NML_N 8            // guarded at once (the trackers that follow a friend's breakable: a few)
#define NML_LIFE 0x848     // actor life, int32 (linkpos.c ACTOR_LIFE; linkpos_break_hit's)
#define NML_BIG 1000000    // the guard's life (a crate's own is 1..100; 20 a hit: 50000 hits)

typedef struct { uint64_t actor, unit; uint32_t id; int32_t orig; } NmlEnt;  // (unit: the caller's, kept for its alive test)
typedef struct {
    NmlEnt e[NML_N];
    uint32_t begun, restored, broke, gone, full, refused;  // (the diag line)
} NmlTab;
typedef bool (*NmlRd)(uint64_t actor, int32_t *life);  // its life now (false = unreadable)
typedef bool (*NmlWr)(uint64_t actor, int32_t life);   // write it (false = refused)

static inline int nml_find(const NmlTab *t, uint64_t actor) {
    for (int i = 0; actor && i < NML_N; i++)
        if (t->e[i].actor == actor) return i;
    return -1;
}
static inline bool nml_has(const NmlTab *t, uint64_t actor) { return nml_find(t, actor) >= 0; }
static inline int nml_count(const NmlTab *t) {
    int n = 0;
    for (int i = 0; i < NML_N; i++) n += t->e[i].actor != 0;
    return n;
}
enum { NML_REFUSED = -1, NML_ALREADY = 0, NML_BEGUN = 1 };
// guard actor (id = its proc id: a new actor at the same address is another one) -> NML_BEGUN / NML_ALREADY / NML_REFUSED
// (unreadable, life <= 0 = breaking already, life >= NML_BIG = not a crate's life, the table full, the write refused)
static inline int nml_begin(NmlTab *t, uint64_t actor, uint64_t unit, uint32_t id, NmlRd rd, NmlWr wr) {
    int i = nml_find(t, actor);
    if (i >= 0) {
        if (t->e[i].id == id) return NML_ALREADY;
        memset(&t->e[i], 0, sizeof t->e[i]);  // (another actor there now: the old entry is stale, nothing put back)
    }
    int32_t life = 0;
    if (!actor || !rd(actor, &life) || life <= 0 || life >= NML_BIG) { t->refused++; return NML_REFUSED; }
    for (i = 0; i < NML_N && t->e[i].actor; i++) {}
    if (i == NML_N) { t->full++; return NML_REFUSED; }
    if (!wr(actor, NML_BIG)) { t->refused++; return NML_REFUSED; }
    t->e[i].actor = actor, t->e[i].unit = unit, t->e[i].id = id, t->e[i].orig = life, t->begun++;
    return NML_BEGUN;
}
// the life to put back: its own, minus whatever went beyond the guard's margin (cur < orig only when someone wrote a low value
// in between, e.g. a hit of n >= NML_BIG - orig); <= 0 = broken / breaking: nothing written
static inline int32_t nml_back(int32_t orig, int32_t cur) { return cur <= 0 ? 0 : cur < orig ? cur : orig; }
enum { NML_NONE = 0, NML_RESTORED = 1, NML_BROKE = 2, NML_GONE = 3 };
// end the guard of actor. alive = it is still that actor (false: it went: nothing written) -> NML_NONE (not guarded) /
// NML_RESTORED / NML_BROKE (its life is <= 0: left alone) / NML_GONE
static inline int nml_end(NmlTab *t, uint64_t actor, bool alive, NmlRd rd, NmlWr wr) {
    int i = nml_find(t, actor);
    if (i < 0) return NML_NONE;
    NmlEnt e = t->e[i];
    memset(&t->e[i], 0, sizeof t->e[i]);
    int32_t cur = 0;
    if (!alive || !rd(actor, &cur)) { t->gone++; return NML_GONE; }
    int32_t b = nml_back(e.orig, cur);
    if (b <= 0) { t->broke++; return NML_BROKE; }
    wr(actor, b);
    t->restored++;
    return NML_RESTORED;
}
// a load replaced the actors: every guard dropped, nothing written
static inline void nml_drop_all(NmlTab *t) {
    for (int i = 0; i < NML_N; i++)
        if (t->e[i].actor) t->gone++;
    memset(t->e, 0, sizeof t->e);
}
