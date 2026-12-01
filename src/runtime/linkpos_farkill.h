// linkpos_farkill.h (s293 farkill, queue 1a1): the pure core of the exe's "far-owner kill" (x1 in recon/s292/S292_HELPER_KILLS.md).
// Included by linkpos.c (the glue: linkpos_farkill_block.inc), host-tested by runtime/test/farkill_test.c. No guest memory, no locks,
// no clocks here: time = game frames passed in.
//
// The case: a friend's KILL (EDMG, rkill) is queued for an enemy loaded here (linkpos.c g_dmg_q), and it lands only on BotW's per-frame
// zero call addDamage(dm, 2, 0, ...) (dmg_add_common's ride). Lab s291 x1 / s292d C: an enemy ~68 m from us got no such call for over a
// minute while it stood there alive (its brain on again: "esync brain ON again"), so the kill waited until we came near.
//
// What the game does each frame for a near enemy (VERIFIED, Ghidra headless on our 1.9.0 main190_flat.bin; guest = Ghidra - 0x100000000):
//   calcDamage = DamageManager vslot 22 (0x7000b89c6c, the 1.8.2 doc's 0x7000a7675c + 0x113510): resets the totals (0x7000b952a4:
//     +0x40 = 0 (f40 + damage +0x44), +0x48 = 0, +0x50 / +0x54 = -1, +0x5c = 0; then +0x5c = -1), then per damage slot gathers that
//     slot's hit and calls the wrapper 0x7000b8a64c(dm, slot, ...) -> vslot 47 addDamage (0x7000b95514, the call linkpos hooks; the
//     ride's return address 0x7000b8a7a4); skipped as a whole when the actor's u32 +0x518 bit 26 (byte +0x51b bit 2) or dm byte +0x34
//     is set, and per slot by dm u16 +0x212 (slot 2 = bit 2).
//   addDamage (0x7000b95514): +0x44 += damage, +0x48 += df48, +0x4c += minDmg; if +0x54 < f54: +0x50 = f50, +0x54 = f54, +0x40 = f40.
//   the Enemy class's damage update = Actor vslot 160 (+0x500) of the Enemy vtable (1.9.0 0x700057b8cc; 1.8.2 0x700046839c, S166):
//     dm = vslot 127 getDamageMgr (+0x840), then vslot 15 applyDamage (0x7000b952b8)(dm, vslot 87 getLife = actor +0x848): life -=
//     getDamage (clamped at 0), then its reactions. Called from the Actor's calc chain: vslot 76 (Enemy 0x700057dcb0 -> 0x7000571698
//     -> 0x7000b93014 -> vslot 160).
//   the death: the AI calls Actor vslot 54 (die) once getLife() <= 0 (S55 levels: FUN_710048ca5c on 1.8.2), i.e. a life of 0 dies
//     only where the enemy's AI runs.
//   NOT found statically: who calls calcDamage (a virtual call through a path the raw scans did not reach), so WHICH gate stops it
//     for a far enemy is not known (GUESS: the calc job of a far actor; the +0x518 / +0x34 / +0x212 bits above are logged per watch
//     so the lab shows it).
//
// So the rule, per watched enemy (an actor with a queued remote kill):
//   force it only when (a) the game's own a2 == 2 call did not come for FK_WAIT frames (it would carry the kill itself), (b) its AI
//   DID run in the last FK_AI_FRESH frames (RootAi::calc, the esync hook: then its death plays here; with the AI off a life of 0
//   would only wait, so nothing is forced and today's behaviour stays: it dies when we come near), (c) the wake guard says awake
//   (state +0x64 == 1: never into an actor asleep, still being made or being deleted; nothing is woken), (d) life > 0.
//   The force (glue): the totals reset as calcDamage's start does, addDamage(dm, 2, 0, 0, 0, -1, -1, 0) (the ride puts the kill in,
//   as for a near enemy), then the Enemy class's own damage update (vslot 160, only when it is the VERIFIED function above).
//   At most FK_TRIES tries per watch, FK_RETRY frames apart.
//
// s300 "puppet kill" (farkillpup, lab s293 u2: FAIL-design). In a 2-copy room the far receiver's copy is an esync puppet (the near
// killer owns it) and the game does not calc it at all at ~65-70 m (VERIFIED from pc_u2.log, recon/s300/S300_HELPER_FARKILL.md):
//   - the esync diag's "brain skipped" stayed 4025 from frame 15000 to 16800 while b632842c was a brain-off puppet there
//     (esx_rootai_hook counts every RootAi::calc of a hooked actor: the game never called its AI);
//   - 7a9884b2's brain was turned on again at "died in the room" (36099 -> 36104, today's eskilled), yet "AI never seen" and no
//     damage call of any kind for over a minute (36151, diag 82708 "AI off 2").
// So turning the brain on (option B) changes nothing there, and a life of 0 alone (option A's force) would only wait. The puppet
// kill: when its AI did not run AND no damage call of any kind came for FK_WAIT frames (= the game does not calc it here), at
// FK_FAR_MIN_M or more, the same force as above (life 0, shared HP as the killer's game has it), then, once the enemy list noted
// it dead for FK_DIE_DELAY frames (netloot sees the death first and takes our own drops of a friend's kill), the call its AI
// makes at the end of a death: Actor vslot 54 (die, reason 0; FUN_710048ca5c on 1.8.2), behind the game's own test
// (FUN_7100aa5330 on 1.9.0, VERIFIED: state byte +0x64 != 3 and !(u32 +0x78 & 1)). VERIFIED on 1.9.0 (Ghidra headless):
//   enemy die 0x700057b7ec = a report event, a damage-manager step, the Defeated counter (0x7000bd9d50), then base die
//   0x7001530648: (state != 3, +0x78 bit 0 clear) -> 0x7001213d10 (its drop object +0x430 spawns at the mMtx translation:
//   GUESS = the DropTable), then 0x7001514bac sets +0x78 bit 0 atomically (= delete asked) and asks the delete. A second
//   die is refused by the game itself (the +0x78 / state test), and we call it once per entry.
// The brain stays off until the life is 0 (esx_resolve lets a life <= 0 puppet run its brain: then it can only die).
#pragma once
#include <stdint.h>
#include <string.h>

#define FK_MAX 8            // watched enemies at once (queued remote kills on loaded actors; the queue holds 16)
#define FK_WAIT 20          // game frames with no a2 == 2 call before a force (GUESS: ~0.7 s at 30 fps; the ride TTL is 120)
#define FK_AI_FRESH 3       // its AI ran within this many frames = it runs
#define FK_RETRY 30         // frames between two tries on one watch
#define FK_TRIES 3          // tries per watch
#define FK_GRACE 5          // frames a watch outlives its queue entry (the entry goes back to pending at the ride TTL and returns)
#define FK_FAR_MIN_M 20.0f  // (s300 puppet kill) never nearer than this (GUESS: the game calcs enemies much farther; a guard only)
#define FK_DIE_MAX 8        // (s300) enemies waiting for their die
#define FK_DIE_DELAY 30     // (s300) frames the enemy list must have it dead before the die (netloot looks every 150 ms: ~6 looks)
#define FK_DIE_TTL 300      // (s300) frames a die waits at most after the force (then as before: it dies when we come near)

enum { FK_WAITING = 0, FK_GO, FK_DEAD, FK_NOT_AWAKE, FK_HAS_CALL, FK_NO_AI_HOOK, FK_AI_OFF, FK_GAVE_UP, FK_GO_FAR, FK_N };
// (s300) the die stage: wait, go, or why the entry ends
enum { FKD_WAIT = 0, FKD_GO, FKD_GONE, FKD_GAME, FKD_ALIVE, FKD_AI, FKD_LATE, FKD_N };

// one watched enemy. ai / dmg2 / anyd = the last game frame of its RootAi::calc / its a2 == 2 addDamage call / any addDamage call (0 =
// none since the watch began); written by the hooks (any thread: an aligned u64 store, a lost race = one frame late), read by the frame.
typedef struct {
    uint64_t actor;
    uint32_t hid;
    uint64_t since, last_cand, next_try;
    volatile uint64_t ai, dmg2, anyd;
    volatile uint32_t a2mask;  // (bit k = an addDamage call with a2 == k came while watched: which damage slots the game still gathers)
    int tries;
    uint16_t said;             // (bit per FK_* reason: logged once per watch)
} FkWatch;
// (s300) one enemy our puppet kill took to life 0: its die waits until the enemy list has it dead. ai = its RootAi::calc since (0 = none)
typedef struct {
    uint64_t actor;
    uint32_t hid;
    uint64_t at, list_dead;
    volatile uint64_t ai;
} FkDie;
typedef struct {
    FkWatch w[FK_MAX];
    volatile int n;
    FkDie d[FK_DIE_MAX];
    volatile int nd;
    struct { uint64_t watched, forced, rode, died, gave_up, full, why[FK_N]; uint64_t die_add, die_call, die_refused, die_full, die_why[FKD_N]; } st;
} FkTab;

static inline int fk_find(const FkTab *t, uint64_t actor) {
    for (int i = 0; i < t->n; i++) if (t->w[i].actor == actor) return i;
    return -1;
}
// (hooks) notes; cheap when nothing is watched
static inline void fk_note_ai(FkTab *t, uint64_t actor, uint64_t now) {
    for (int i = 0; i < t->nd; i++) if (t->d[i].actor == actor) t->d[i].ai = now;  // (s300: nd is 0 unless the puppet kill is on)
    for (int i = 0; i < t->n; i++) if (t->w[i].actor == actor) { t->w[i].ai = now; return; }
}
static inline void fk_note_dmg(FkTab *t, uint64_t actor, uint64_t a2, uint64_t now) {
    for (int i = 0; i < t->n; i++)
        if (t->w[i].actor == actor) {
            t->w[i].anyd = now;
            if (a2 < 32) t->w[i].a2mask |= 1u << a2;
            if (a2 == 2) t->w[i].dmg2 = now;
            return;
        }
}

// (frame) this frame's candidates (actor + hid, from the queue: rkill set): a new one starts a watch (since = now); a watch whose
// candidate is gone for more than FK_GRACE frames, or whose actor now carries another hid, ends. -> the number of new watches
static inline int fk_sync(FkTab *t, const uint64_t *actor, const uint32_t *hid, int n, uint64_t now) {
    int added = 0;
    for (int k = 0; k < n; k++) {
        int i = fk_find(t, actor[k]);
        if (i >= 0 && t->w[i].hid != hid[k]) {  // (the same address now holds another enemy: a fresh watch)
            t->w[i] = t->w[--t->n];
            i = -1;
        }
        if (i >= 0) { t->w[i].last_cand = now; continue; }
        if (t->n == FK_MAX) { t->st.full++; continue; }
        FkWatch *w = &t->w[t->n];
        memset(w, 0, sizeof *w);
        w->actor = actor[k], w->hid = hid[k], w->since = now, w->last_cand = now;
        t->n++, added++, t->st.watched++;
    }
    for (int i = 0; i < t->n;)
        if (now - t->w[i].last_cand > FK_GRACE) t->w[i] = t->w[--t->n];
        else i++;
    return added;
}

// (frame) the decision for one watch. ai_hook = the RootAi::calc hook is installed (esync on); state = the actor's +0x64 (-1 unreadable);
// life = its +0x848. Pure: no counters.
static inline int fk_decide(const FkWatch *w, uint64_t now, int ai_hook, int state, int32_t life) {
    if (life <= 0) return FK_DEAD;
    if (state != 1) return FK_NOT_AWAKE;
    if (now - w->since < FK_WAIT) return FK_WAITING;
    if (w->dmg2 && now - w->dmg2 < FK_WAIT) return FK_HAS_CALL;
    if (!ai_hook) return FK_NO_AI_HOOK;
    if (!w->ai || now - w->ai > FK_AI_FRESH) return FK_AI_OFF;
    if (w->tries >= FK_TRIES) return FK_GAVE_UP;
    if (now < w->next_try) return FK_WAITING;
    return FK_GO;
}
// (frame) a try was made: the next one waits FK_RETRY frames
static inline void fk_tried(FkWatch *w, uint64_t now) { w->tries++, w->next_try = now + FK_RETRY; }

// (s300 frame) fk_decide + the puppet kill. pup 0 = exactly fk_decide. pup 1: where fk_decide says FK_AI_OFF and no damage call of
// any kind came for FK_WAIT frames (the game does not calc this enemy here: no AI, no calcDamage), at dist >= FK_FAR_MIN_M (dist < 0 =
// unknown: refused) -> FK_GO_FAR (the force, then the die stage), with the same tries / retry as FK_GO.
static inline int fk_decide2(const FkWatch *w, uint64_t now, int ai_hook, int state, int32_t life, int pup, float dist) {
    int d = fk_decide(w, now, ai_hook, state, life);
    if (!pup || d != FK_AI_OFF) return d;
    if (w->anyd && now - w->anyd < FK_WAIT) return d;  // (a damage call came: its calc runs, only the AI note is missing)
    if (!(dist >= FK_FAR_MIN_M)) return d;
    if (w->tries >= FK_TRIES) return FK_GAVE_UP;
    if (now < w->next_try) return FK_WAITING;
    return FK_GO_FAR;
}

// (s300) the die stage. -> 1 = added, 0 = already there, -1 = full
static inline int fk_die_add(FkTab *t, uint64_t actor, uint32_t hid, uint64_t now) {
    for (int i = 0; i < t->nd; i++)
        if (t->d[i].actor == actor && t->d[i].hid == hid) return 0;
    if (t->nd == FK_DIE_MAX) return t->st.die_full++, -1;
    FkDie *e = &t->d[t->nd];
    memset(e, 0, sizeof *e);
    e->actor = actor, e->hid = hid, e->at = now;
    t->nd++, t->st.die_add++;
    return 1;
}
static inline void fk_die_del(FkTab *t, int i) { t->d[i] = t->d[--t->nd]; }
// list = the enemy list's row of this actor: -1 = gone (no row with this HashId at this address any more, or another HashId), 0 = a
// row, not drawn in the last 3 frames, 1 = drawn lately, noted alive, 2 = drawn lately, noted dead. state / flag78 / life / awake are
// read by the glue only when list >= 1 (never from an actor the list does not hold lately); pass 0s otherwise. Updates list_dead.
static inline int fk_die_decide(FkDie *e, uint64_t now, int list, int state, uint32_t flag78, int32_t life, int awake) {
    if (list < 0) return FKD_GONE;
    if (list >= 1) {
        if (state == 3 || (flag78 & 1u)) return FKD_GAME;  // (its delete is asked already: the game's own die ran, never a second)
        if (life > 0) return FKD_ALIVE;                    // (alive again: not ours to kill)
    }
    if (e->ai && e->ai > e->at) return FKD_AI;             // (its AI runs here now: it plays the death itself, as near)
    if (now - e->at > FK_DIE_TTL) return FKD_LATE;
    if (list == 2 && !e->list_dead) e->list_dead = now;
    if (list < 2 || !awake) return FKD_WAIT;
    if (!e->list_dead || now - e->list_dead < FK_DIE_DELAY) return FKD_WAIT;
    return FKD_GO;
}
static inline const char *fk_die_txt(int why) {
    switch (why) {
    case FKD_WAIT: return "waiting";
    case FKD_GO: return "die called";
    case FKD_GONE: return "gone from the enemy list (unloaded or another enemy there)";
    case FKD_GAME: return "the game asked its delete already (its own die ran)";
    case FKD_ALIVE: return "alive again (not ours to kill)";
    case FKD_AI: return "its AI runs here now (it plays the death itself)";
    case FKD_LATE: return "waited too long (as before: it dies when we come near)";
    default: return "?";
    }
}

static inline const char *fk_why_txt(int why) {
    switch (why) {
    case FK_WAITING: return "waiting";
    case FK_GO: return "forced";
    case FK_DEAD: return "dead already";
    case FK_NOT_AWAKE: return "not awake (wake guard: asleep, being made or being deleted; never woken)";
    case FK_HAS_CALL: return "the game's own damage call came (the kill rides there)";
    case FK_NO_AI_HOOK: return "no AI signal (SAVAGEWIND_LINK_ESYNC off: the RootAi::calc hook is not installed)";
    case FK_AI_OFF: return "its AI does not run here (a life of 0 would only wait: it dies when we come near, as before)";
    case FK_GAVE_UP: return "gave up (out of tries)";
    case FK_GO_FAR: return "puppet kill (the game does not calc it here: forced, then its own die once the list has it dead)";
    default: return "?";
    }
}
