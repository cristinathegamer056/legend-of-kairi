// s293 farkill: host test of runtime/linkpos_farkill.h (the far-owner kill's watch table + rule).
// clang -O1 -g -Wall -Wextra -Iruntime runtime/test/farkill_test.c -o farkill_test.exe
#include <stdio.h>
#include "../linkpos_farkill.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define A1 0x7100001000ull
#define A2 0x7100002000ull
#define H1 0xb632842cu
#define H2 0x11223344u

static FkTab T;
static void reset(void) { memset(&T, 0, sizeof T); }
static int one(uint64_t a, uint32_t h, uint64_t now) { uint64_t aa[1] = {a}; uint32_t hh[1] = {h}; return fk_sync(&T, aa, hh, 1, now); }

int main(void) {
    // a new candidate starts a watch; again = the same watch
    reset();
    CHECK(one(A1, H1, 100) == 1 && T.n == 1 && T.w[0].since == 100);
    CHECK(one(A1, H1, 101) == 0 && T.n == 1 && T.w[0].since == 100 && T.w[0].last_cand == 101);
    CHECK(T.st.watched == 1);

    // waiting: under FK_WAIT frames nothing is forced, even with the AI running
    FkWatch *w = &T.w[0];
    fk_note_ai(&T, A1, 101);
    CHECK(fk_decide(w, 101, 1, 1, 13) == FK_WAITING);
    CHECK(fk_decide(w, 100 + FK_WAIT - 1, 1, 1, 13) == FK_WAITING);

    // FK_WAIT frames, no a2 == 2 call, AI ran this frame, awake, alive -> go
    uint64_t now = 100 + FK_WAIT;
    fk_note_ai(&T, A1, now);
    CHECK(fk_decide(w, now, 1, 1, 13) == FK_GO);

    // the refusals, each alone
    CHECK(fk_decide(w, now, 1, 1, 0) == FK_DEAD);
    CHECK(fk_decide(w, now, 1, 1, -5) == FK_DEAD);
    CHECK(fk_decide(w, now, 1, 0, 13) == FK_NOT_AWAKE);   // (the wake guard: asleep / being made / being deleted)
    CHECK(fk_decide(w, now, 1, -1, 13) == FK_NOT_AWAKE);  // (unreadable)
    CHECK(fk_decide(w, now, 0, 1, 13) == FK_NO_AI_HOOK);  // (esync off: no AI signal, never forced)
    CHECK(fk_decide(w, now + FK_AI_FRESH, 1, 1, 13) == FK_GO);
    CHECK(fk_decide(w, now + FK_AI_FRESH + 1, 1, 1, 13) == FK_AI_OFF);  // (AI stopped: a life of 0 would only wait)

    // an AI note for another actor does not count; an AI never seen = off
    reset();
    one(A1, H1, 100);
    w = &T.w[0];
    fk_note_ai(&T, A2, 120);
    CHECK(fk_decide(w, 120, 1, 1, 13) == FK_AI_OFF);

    // the game's own a2 == 2 call within FK_WAIT: it carries the kill, no force; other a2 values do not count
    reset();
    one(A1, H1, 100);
    w = &T.w[0];
    fk_note_ai(&T, A1, 130);
    fk_note_dmg(&T, A1, 1, 125), fk_note_dmg(&T, A1, 5, 126);
    CHECK(fk_decide(w, 130, 1, 1, 13) == FK_GO);
    CHECK(w->a2mask == ((1u << 1) | (1u << 5)) && w->anyd == 126 && w->dmg2 == 0);
    fk_note_dmg(&T, A1, 2, 128);
    CHECK(w->dmg2 == 128 && (w->a2mask & 4));
    CHECK(fk_decide(w, 130, 1, 1, 13) == FK_HAS_CALL);
    fk_note_ai(&T, A1, 128 + FK_WAIT);
    CHECK(fk_decide(w, 128 + FK_WAIT, 1, 1, 13) == FK_GO);  // (its calls stopped again)
    fk_note_dmg(&T, A1, 99, 140);  // (a2 out of the mask's range: no crash, no bit)
    CHECK(w->a2mask == ((1u << 1) | (1u << 2) | (1u << 5)));

    // tries: FK_RETRY apart, at most FK_TRIES
    reset();
    one(A1, H1, 0);
    w = &T.w[0];
    now = FK_WAIT;
    for (int k = 0; k < FK_TRIES; k++) {
        fk_note_ai(&T, A1, now);
        CHECK(fk_decide(w, now, 1, 1, 13) == FK_GO);
        fk_tried(w, now);
        fk_note_ai(&T, A1, now + 1);
        if (k + 1 < FK_TRIES) CHECK(fk_decide(w, now + 1, 1, 1, 13) == FK_WAITING);
        now += FK_RETRY;
    }
    fk_note_ai(&T, A1, now);
    CHECK(w->tries == FK_TRIES && fk_decide(w, now, 1, 1, 13) == FK_GAVE_UP);
    CHECK(fk_decide(w, now, 1, 1, 0) == FK_DEAD);  // (dead wins over gave up)

    // the watch ends FK_GRACE frames after its candidate leaves (the ride TTL sends the entry to pending; it comes back)
    reset();
    one(A1, H1, 100);
    CHECK(fk_sync(&T, NULL, NULL, 0, 100 + FK_GRACE) == 0 && T.n == 1);
    CHECK(fk_sync(&T, NULL, NULL, 0, 101 + FK_GRACE) == 0 && T.n == 0);
    CHECK(one(A1, H1, 200) == 1 && T.w[0].since == 200);  // (back: a fresh watch, so its tries start over)

    // the same address with another HashId = another enemy: a fresh watch, the old notes gone
    reset();
    one(A1, H1, 100);
    fk_note_ai(&T, A1, 110), fk_note_dmg(&T, A1, 2, 110);
    T.w[0].tries = 2;
    CHECK(one(A1, H2, 111) == 1 && T.n == 1 && T.w[0].hid == H2 && T.w[0].since == 111 && T.w[0].ai == 0 && T.w[0].dmg2 == 0 && T.w[0].tries == 0);

    // two actors: notes go to the right one; the table holds FK_MAX, more = counted as full
    reset();
    uint64_t aa[FK_MAX + 2];
    uint32_t hh[FK_MAX + 2];
    for (int k = 0; k < FK_MAX + 2; k++) aa[k] = A1 + 0x1000u * (uint64_t)k, hh[k] = H1 + (uint32_t)k;
    CHECK(fk_sync(&T, aa, hh, FK_MAX + 2, 50) == FK_MAX && T.n == FK_MAX && T.st.full == 2);
    fk_note_ai(&T, aa[3], 60);
    CHECK(T.w[fk_find(&T, aa[3])].ai == 60 && T.w[fk_find(&T, aa[2])].ai == 0);
    CHECK(fk_find(&T, aa[FK_MAX]) < 0);
    // one leaves (grace over), the rest stay; then the waiting one gets a slot
    CHECK(fk_sync(&T, aa + 1, hh + 1, FK_MAX - 1, 50 + FK_GRACE + 1) == 0 && T.n == FK_MAX - 1 && fk_find(&T, aa[0]) < 0);
    CHECK(fk_sync(&T, aa + FK_MAX, hh + FK_MAX, 1, 50 + FK_GRACE + 1) == 1 && fk_find(&T, aa[FK_MAX]) >= 0);

    // notes with nothing watched do nothing
    reset();
    fk_note_ai(&T, A1, 5), fk_note_dmg(&T, A1, 2, 5);
    CHECK(T.n == 0);

    // every reason has a text
    for (int k = 0; k < FK_N; k++) CHECK(fk_why_txt(k)[0] != '?');
    CHECK(fk_why_txt(FK_N)[0] == '?');

    // ---- s300 puppet kill: fk_decide2 ----
    // pup 0 = exactly fk_decide (the s293 lab case, key off)
    reset();
    one(A1, H1, 100);
    w = &T.w[0];
    now = 100 + FK_WAIT;
    CHECK(fk_decide2(w, now, 1, 1, 13, 0, 70.f) == FK_AI_OFF && fk_decide(w, now, 1, 1, 13) == FK_AI_OFF);
    // pup 1: the lab case (AI never seen, no damage call of any kind, 65-70 m) -> the puppet kill
    CHECK(fk_decide2(w, now, 1, 1, 13, 1, 65.1f) == FK_GO_FAR);
    // ... but never: nearer than FK_FAR_MIN_M, distance unknown, esync off (no AI signal), not awake, dead, still waiting
    CHECK(fk_decide2(w, now, 1, 1, 13, 1, FK_FAR_MIN_M - 0.1f) == FK_AI_OFF);
    CHECK(fk_decide2(w, now, 1, 1, 13, 1, FK_FAR_MIN_M) == FK_GO_FAR);
    CHECK(fk_decide2(w, now, 1, 1, 13, 1, -1.f) == FK_AI_OFF);
    CHECK(fk_decide2(w, now, 0, 1, 13, 1, 70.f) == FK_NO_AI_HOOK);
    CHECK(fk_decide2(w, now, 1, 0, 13, 1, 70.f) == FK_NOT_AWAKE);
    CHECK(fk_decide2(w, now, 1, 1, 0, 1, 70.f) == FK_DEAD);
    CHECK(fk_decide2(w, now - 1, 1, 1, 13, 1, 70.f) == FK_WAITING);
    // its AI runs: the normal force (its brain plays the death), not the die
    fk_note_ai(&T, A1, now);
    CHECK(fk_decide2(w, now, 1, 1, 13, 1, 70.f) == FK_GO);
    // AI never seen but a damage call (any a2) came within FK_WAIT: its calc runs here -> no puppet kill
    reset();
    one(A1, H1, 100);
    w = &T.w[0];
    fk_note_dmg(&T, A1, 3, 100 + FK_WAIT - 1);
    CHECK(fk_decide2(w, 100 + FK_WAIT, 1, 1, 13, 1, 70.f) == FK_AI_OFF);
    CHECK(fk_decide2(w, 100 + 2 * FK_WAIT - 2, 1, 1, 13, 1, 70.f) == FK_AI_OFF);
    CHECK(fk_decide2(w, 100 + 2 * FK_WAIT - 1, 1, 1, 13, 1, 70.f) == FK_GO_FAR);  // (FK_WAIT frames since that call)
    // the game's own a2 == 2 call: it carries the kill, pup or not
    fk_note_dmg(&T, A1, 2, 100 + 2 * FK_WAIT);
    CHECK(fk_decide2(w, 100 + 2 * FK_WAIT + 1, 1, 1, 13, 1, 70.f) == FK_HAS_CALL);
    // tries: the same FK_TRIES / FK_RETRY as FK_GO
    reset();
    one(A1, H1, 0);
    w = &T.w[0];
    now = FK_WAIT;
    for (int k = 0; k < FK_TRIES; k++) {
        CHECK(fk_decide2(w, now, 1, 1, 13, 1, 70.f) == FK_GO_FAR);
        fk_tried(w, now);
        if (k + 1 < FK_TRIES) CHECK(fk_decide2(w, now + 1, 1, 1, 13, 1, 70.f) == FK_WAITING);
        now += FK_RETRY;
    }
    CHECK(fk_decide2(w, now, 1, 1, 13, 1, 70.f) == FK_GAVE_UP);
    CHECK(fk_decide2(w, now, 1, 1, 0, 1, 70.f) == FK_DEAD);
    // said is wide enough for every reason (FK_N > 8)
    w->said |= (uint16_t)(1u << FK_GO_FAR);
    CHECK(FK_N <= 16 && ((w->said >> FK_GO_FAR) & 1u));

    // ---- s300 die stage ----
    reset();
    CHECK(fk_die_add(&T, A1, H1, 500) == 1 && T.nd == 1 && T.st.die_add == 1);
    CHECK(fk_die_add(&T, A1, H1, 501) == 0 && T.nd == 1);  // (once per enemy: never two dies)
    FkDie *e = &T.d[0];
    // not drawn lately / noted alive in the list: wait (the glue reads nothing then and passes 0s)
    CHECK(fk_die_decide(e, 501, 0, 0, 0, 0, 0) == FKD_WAIT && e->list_dead == 0);
    CHECK(fk_die_decide(e, 502, 1, 1, 0, 0, 1) == FKD_WAIT && e->list_dead == 0);
    // the list notes it dead: FK_DIE_DELAY frames later the die (awake, its delete not asked, life 0)
    CHECK(fk_die_decide(e, 510, 2, 1, 0, 0, 1) == FKD_WAIT && e->list_dead == 510);
    CHECK(fk_die_decide(e, 510 + FK_DIE_DELAY - 1, 2, 1, 0, 0, 1) == FKD_WAIT);
    CHECK(fk_die_decide(e, 510 + FK_DIE_DELAY, 2, 1, 0, 0, 1) == FKD_GO);
    CHECK(fk_die_decide(e, 510 + FK_DIE_DELAY, 2, 1, 0, 0, 0) == FKD_WAIT);  // (the wake guard: not awake = wait)
    CHECK(e->list_dead == 510);  // (the first time it was seen dead stays)
    // never a second die: its delete asked (+0x78 bit 0) or being deleted (state 3) -> the entry ends
    CHECK(fk_die_decide(e, 600, 2, 1, 1, 0, 1) == FKD_GAME);
    CHECK(fk_die_decide(e, 600, 2, 3, 0, 0, 1) == FKD_GAME);
    CHECK(fk_die_decide(e, 600, 1, 1, 0x3, 0, 1) == FKD_GAME);
    // alive again (healed, or a respawn with the same HashId at that address): not ours
    CHECK(fk_die_decide(e, 600, 1, 1, 0, 5, 1) == FKD_ALIVE);
    // gone from the list (or another HashId there)
    CHECK(fk_die_decide(e, 600, -1, 0, 0, 0, 0) == FKD_GONE);
    // its AI ran after the force: it plays the death itself (near now)
    fk_note_ai(&T, A1, 520);
    CHECK(e->ai == 520 && fk_die_decide(e, 545, 2, 1, 0, 0, 1) == FKD_AI);
    e->ai = 0;
    fk_note_ai(&T, A2, 530);  // (another actor's AI: no effect)
    CHECK(e->ai == 0);
    // too late: FK_DIE_TTL after the force
    CHECK(fk_die_decide(e, 500 + FK_DIE_TTL, 2, 1, 0, 0, 1) == FKD_GO);
    CHECK(fk_die_decide(e, 501 + FK_DIE_TTL, 2, 1, 0, 0, 1) == FKD_LATE);
    // the table: FK_DIE_MAX, more = full (counted), delete keeps the rest
    reset();
    for (int k = 0; k < FK_DIE_MAX; k++) CHECK(fk_die_add(&T, A1 + 0x1000u * (uint64_t)k, H1 + (uint32_t)k, 10) == 1);
    CHECK(fk_die_add(&T, A2 + 0x100000u, H2, 10) == -1 && T.st.die_full == 1 && T.nd == FK_DIE_MAX);
    CHECK(fk_die_add(&T, A1, H2, 10) == -1);  // (same address, another HashId = another enemy: a new entry, here full)
    fk_die_del(&T, 0);
    CHECK(T.nd == FK_DIE_MAX - 1 && T.d[0].actor == A1 + 0x1000u * (uint64_t)(FK_DIE_MAX - 1));
    // every die reason has a text
    for (int k = 0; k < FKD_N; k++) CHECK(fk_die_txt(k)[0] != '?');
    CHECK(fk_die_txt(FKD_N)[0] == '?');

    printf("farkill_test: %d checks, %d failures\n", runs, fails);
    return fails != 0;
}
