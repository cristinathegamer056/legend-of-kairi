// (s306 dns) host test of runtime/sora_net_dns.h: the peer-name table's timers (fake clock) and the background worker with a
// FAKE resolver (no DNS, no socket, nothing from WS2_32 is called: no firewall prompt; any folder is fine).
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/net_dns_test.c -o net_dns.exe
// (Windows. Linux would need sora_win_linux.c's sw_CreateThread: the Deck build compiles the header in sora_mod.so instead.)
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "sora_win.h"
#pragma clang diagnostic ignored "-Wunused-function"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static int g_pins;
static void test_pin(void) { g_pins++; }
#define NDNS_TEST_PIN test_pin
#include "sora_net_dns.h"

static uint32_t ip4(int a, int b, int c, int d) { uint8_t q[4] = {(uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d}; uint32_t v; memcpy(&v, q, 4); return v; }

// ---- the table ----
static void test_backoff(void) {
    NdnsTab t;
    memset(&t, 0, sizeof t);
    int i = ndns_add(&t, "alex-pc", 7790, 1000);
    CHECK(i == 0 && t.nn == 1 && ndns_due(&t, 0, 1000) && !ndns_due(&t, 0, 999));
    CHECK(ndns_unpinned(&t) == 1);
    uint64_t now = 1000;
    uint32_t waits[] = {5000, 10000, 20000, 30000, 30000, 30000};
    for (int k = 0; k < 6; k++) {
        CHECK(ndns_due(&t, 0, now));
        ndns_mark_busy(&t, 0, now);
        CHECK(!ndns_due(&t, 0, now + 100000));  // (busy: never sent twice)
        CHECK(ndns_result(&t, 0, false, 0, now, NULL) == NDNS_EV_FAIL);
        CHECK(t.n[0].next_at == now + waits[k] && t.n[0].fails == (uint32_t)k + 1);
        CHECK(!ndns_due(&t, 0, now + waits[k] - 1));
        now += waits[k];
    }
    CHECK(t.n[0].tries == 6 && t.n[0].ip == 0);
    // an answer: FIRST, the retry wait back to 5 s, next look in 10 min
    ndns_mark_busy(&t, 0, now);
    uint32_t old = 1;
    CHECK(ndns_result(&t, 0, true, ip4(100, 64, 1, 2), now, &old) == NDNS_EV_FIRST && old == 0);
    CHECK(t.n[0].ip == ip4(100, 64, 1, 2) && t.n[0].fails == 0 && t.n[0].backoff == NDNS_RETRY_MIN_MS && t.n[0].next_at == now + NDNS_REFRESH_MS);
    // a failure after a success keeps the address; the next answer the same = SAME, a new one = MOVED (old given)
    now += NDNS_REFRESH_MS;
    ndns_mark_busy(&t, 0, now);
    CHECK(ndns_result(&t, 0, false, 0, now, NULL) == NDNS_EV_FAIL && t.n[0].ip == ip4(100, 64, 1, 2) && t.n[0].next_at == now + 5000);
    now += 5000;
    ndns_mark_busy(&t, 0, now);
    CHECK(ndns_result(&t, 0, true, ip4(100, 64, 1, 2), now, &old) == NDNS_EV_SAME && old == ip4(100, 64, 1, 2));
    ndns_mark_busy(&t, 0, now);
    CHECK(ndns_result(&t, 0, true, ip4(100, 64, 9, 9), now, &old) == NDNS_EV_MOVED && old == ip4(100, 64, 1, 2) && t.n[0].ip == ip4(100, 64, 9, 9) && t.n[0].moves == 1);
    // an ok with ip 0 counts as a failure (never a pin to 0.0.0.0)
    ndns_mark_busy(&t, 0, now);
    CHECK(ndns_result(&t, 0, true, 0, now, NULL) == NDNS_EV_FAIL && t.n[0].ip == ip4(100, 64, 9, 9));
    CHECK(ndns_result(&t, 5, true, 1, now, NULL) == NDNS_EV_NONE);  // (no such name)
}

static void test_lost(void) {
    NdnsTab t;
    memset(&t, 0, sizeof t);
    ndns_add(&t, "alex-pc", 7790, 0);
    CHECK(ndns_lost(&t, ip4(100, 64, 1, 2), 7790, 500) == 0);  // (no address yet: nothing to move)
    ndns_mark_busy(&t, 0, 1000);
    ndns_result(&t, 0, true, ip4(100, 64, 1, 2), 1000, NULL);
    CHECK(t.n[0].next_at == 1000 + NDNS_REFRESH_MS);
    CHECK(ndns_lost(&t, ip4(100, 64, 1, 3), 7790, 2000) == 0 && ndns_lost(&t, ip4(100, 64, 1, 2), 7791, 2000) == 0);  // (another peer)
    CHECK(ndns_lost(&t, ip4(100, 64, 1, 2), 7790, 2000) == 1 && t.n[0].next_at == 1000 + NDNS_LOST_MS);  // (at most once per 30 s)
    CHECK(ndns_lost(&t, ip4(100, 64, 1, 2), 7790, 3000) == 0);  // (already that early)
    ndns_mark_busy(&t, 0, 40000);
    ndns_result(&t, 0, true, ip4(100, 64, 1, 2), 40000, NULL);
    CHECK(ndns_lost(&t, ip4(100, 64, 1, 2), 7790, 90000) == 1 && t.n[0].next_at == 90000);  // (last look long ago: at once)
}

static void test_add_find_clear(void) {
    NdnsTab t;
    memset(&t, 0, sizeof t);
    CHECK(ndns_add(&t, "Alex-PC", 7790, 0) == 0 && ndns_add(&t, "alex-pc", 7790, 5) == 0 && t.nn == 1);  // (case does not matter)
    CHECK(ndns_add(&t, "alex-pc", 7791, 0) == 1);  // (another port: another pin)
    CHECK(ndns_add(&t, "deck", 7790, 0) == 2 && ndns_add(&t, "four", 7790, 0) == -1 && t.nn == 3);
    CHECK(ndns_find(&t, "DECK", 7790) == 2 && ndns_find(&t, "deck", 1) == -1);
    t.n[1].pinned = true;
    CHECK(ndns_unpinned(&t) == 2);
    NdnsTab u;
    memset(&u, 0, sizeof u);
    char big[300];
    memset(big, 'a', sizeof big), big[NDNS_HOST_MAX + 1] = 0;
    CHECK(ndns_add(&u, big, 1, 0) == -1 && ndns_add(&u, "", 1, 0) == -1);
    big[NDNS_HOST_MAX] = 0;
    CHECK(ndns_add(&u, big, 1, 0) == 0 && strlen(u.n[0].host) == NDNS_HOST_MAX);
    ndns_mark_busy(&t, 0, 10);
    ndns_unbusy_all(&t, 77);
    CHECK(!t.n[0].busy && t.n[0].next_at == 77 && ndns_due(&t, 0, 77));
    uint32_t g = t.gen;
    ndns_clear(&t);
    CHECK(t.nn == 0 && t.gen == g + 1 && ndns_unpinned(&t) == 0);
}

// ---- the worker, with a fake resolver ----
static volatile LONG g_block, g_entered, g_calls;
static volatile DWORD g_fake_tid;
static bool fake_resolve(const char *host, uint32_t *ip) {
    __atomic_add_fetch(&g_calls, 1, __ATOMIC_SEQ_CST);
    g_fake_tid = GetCurrentThreadId();
    __atomic_store_n(&g_entered, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&g_block, __ATOMIC_SEQ_CST)) Sleep(1);  // (a stuck DNS)
    if (!strcmp(host, "nobody")) return false;
    *ip = ip4(100, 64, 0, (int)strlen(host));
    return true;
}
static bool wait_for(volatile LONG *v, LONG want, int ms) {
    for (int t = 0; t < ms; t++) { if (__atomic_load_n(v, __ATOMIC_SEQ_CST) == want) return true; Sleep(1); }
    return __atomic_load_n(v, __ATOMIC_SEQ_CST) == want;
}
static bool take_wait(NdnsWork *w, int i, uint32_t gen, bool *ok, uint32_t *ip, int ms) {
    for (int t = 0; t < ms; t++) { if (ndw_take(w, i, gen, ok, ip)) return true; Sleep(1); }
    return false;
}
static void work_init(NdnsWork *w) { memset(w, 0, sizeof *w), w->fn = fake_resolve; g_block = g_entered = g_calls = 0, g_fake_tid = 0; }

static void test_worker_basic(void) {
    NdnsWork w;
    work_init(&w);
    bool ok = false;
    uint32_t ip = 0;
    CHECK(!ndw_take(&w, 0, 0, &ok, &ip));
    g_block = 1;
    CHECK(ndw_submit(&w, 0, 3, "alex-pc"));
    CHECK(!ndw_submit(&w, 0, 3, "alex-pc"));  // (that job is out)
    ULONGLONG t0 = GetTickCount64();
    ndw_kick(&w);
    CHECK(wait_for(&g_entered, 1, 2000));
    CHECK(GetTickCount64() - t0 < 1000);  // (the kick never waits for the lookup)
    CHECK(g_fake_tid != GetCurrentThreadId());  // (the lookup runs on the worker, not on the "game thread")
    ndw_kick(&w);  // (a 2nd kick while it runs: no 2nd worker)
    CHECK(w.threads == 1 && !ndw_take(&w, 0, 3, &ok, &ip));
    g_block = 0;
    CHECK(take_wait(&w, 0, 3, &ok, &ip, 2000) && ok && ip == ip4(100, 64, 0, 7));
    CHECK(wait_for(&w.running, 0, 2000));  // (the queue is empty: the worker ends by itself)
    ndw_kick(&w);  // (reaps it)
    CHECK(w.th == NULL && w.threads == 1);
    // three names, one worker: all answered; a failure says so
    CHECK(ndw_submit(&w, 0, 3, "a") && ndw_submit(&w, 1, 3, "nobody") && ndw_submit(&w, 2, 3, "ccc"));
    ndw_kick(&w);
    bool o0 = false, o1 = true, o2 = false;
    uint32_t i0 = 0, i1 = 0, i2 = 0;
    CHECK(take_wait(&w, 0, 3, &o0, &i0, 2000) && take_wait(&w, 1, 3, &o1, &i1, 2000) && take_wait(&w, 2, 3, &o2, &i2, 2000));
    CHECK(o0 && i0 == ip4(100, 64, 0, 1) && !o1 && o2 && i2 == ip4(100, 64, 0, 3));
    CHECK(wait_for(&w.running, 0, 2000));
    CHECK(w.threads == 2 && g_calls == 4);
    CHECK(ndw_shutdown(&w, 100) == 0 && g_pins == 0 && w.th == NULL);  // (ended + joined: nothing to pin)
    CHECK(!ndw_submit(&w, 0, 3, "x"));  // (stopped: no new lookup)
}

static void test_worker_cancel_and_gen(void) {
    NdnsWork w;
    work_init(&w);
    bool ok = false;
    uint32_t ip = 0;
    // an answer for an old table generation is thrown away (and frees the job)
    CHECK(ndw_submit(&w, 1, 7, "old"));
    ndw_kick(&w);
    CHECK(wait_for(&g_calls, 1, 2000) && wait_for(&w.running, 0, 2000));
    CHECK(!ndw_take(&w, 1, 8, &ok, &ip) && w.job[1].st == NDW_FREE);
    // cancel while the lookup runs: its answer never shows, the job is free again once it ends
    g_block = 1, g_entered = 0;
    CHECK(ndw_submit(&w, 0, 8, "alex-pc"));
    ndw_kick(&w);
    CHECK(wait_for(&g_entered, 1, 2000));
    ndw_cancel(&w);
    CHECK(w.job[0].st == NDW_DROP && !ndw_submit(&w, 0, 8, "alex-pc"));  // (still out: not reused yet)
    g_block = 0;
    CHECK(wait_for(&w.running, 0, 2000));
    CHECK(!ndw_take(&w, 0, 8, &ok, &ip) && w.job[0].st == NDW_FREE);
    CHECK(ndw_submit(&w, 0, 8, "alex-pc"));  // (free again)
    ndw_cancel(&w);
    CHECK(w.job[0].st == NDW_FREE);  // (queued, not started: just gone)
    ndw_kick(&w);
    CHECK(w.th == NULL && wait_for(&w.running, 0, 100));  // (nothing queued: no new worker; the old one reaped)
    CHECK(ndw_shutdown(&w, 100) == 0);
}

static void test_worker_shutdown_stuck(void) {
    NdnsWork w;
    work_init(&w);
    g_pins = 0;
    CHECK(ndw_shutdown(&w, 10) == 0 && g_pins == 0);  // (never a worker: nothing to do)
    work_init(&w);
    g_block = 1;
    CHECK(ndw_submit(&w, 0, 1, "alex-pc") && ndw_submit(&w, 1, 1, "deck"));
    ndw_kick(&w);
    CHECK(wait_for(&g_entered, 1, 2000));
    ULONGLONG t0 = GetTickCount64();
    CHECK(ndw_shutdown(&w, 50) == 1);  // (stuck in "DNS": this copy is pinned, the worker left running)
    ULONGLONG dt = GetTickCount64() - t0;
    CHECK(dt < 1000);  // (bounded: wait_ms + a little)
    CHECK(g_pins == 1 && w.pins == 1 && w.th == NULL && w.stop);
    CHECK(!ndw_submit(&w, 2, 1, "x"));
    g_block = 0;  // (the OS answers at last)
    CHECK(wait_for(&w.running, 0, 2000));  // (it saw the stop: "deck" was never looked up, the answer dropped)
    bool ok = false;
    uint32_t ip = 0;
    CHECK(g_calls == 1 && !ndw_take(&w, 0, 1, &ok, &ip) && !ndw_take(&w, 1, 1, &ok, &ip));
    Sleep(20);  // (its return)
    printf("  shutdown with a stuck lookup: returned after %llu ms, pinned\n", (unsigned long long)dt);
}

int main(void) {
    test_backoff();
    test_lost();
    test_add_find_clear();
    test_worker_basic();
    test_worker_cancel_and_gen();
    test_worker_shutdown_stuck();
    printf("net_dns_test: %d/%d passed\n", runs - fails, runs);
    return fails ? 1 : 0;
}
