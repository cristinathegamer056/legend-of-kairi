// (s306 dns: review305 F3 + s304 known item 11) Peer host names (Tailscale MagicDNS: SAVAGEWIND_SORA_NET_PEERS=alex-pc:7790,
// "net peer alex-pc") looked up OFF the game thread, kept while they do not resolve, and tried again.
// Before (and with the key off): the name was resolved ONCE, on the game thread, at net on / the Melty-drop fallback / a live
// "net peer" line: slow DNS stalled the game for seconds, and a game started before Tailscale was up dropped the pin for good.
//
// Two parts, no game includes, no socket call of its own (the lookup is a function the caller hands in):
//   NdnsTab  the names and their timers, a plain state machine (host-tested with a fake clock: runtime/test/net_dns_test.c)
//   NdnsWork ONE short-lived worker thread that runs the lookups (Windows thread; on Linux CreateThread is sora_win.h's
//            pthread shim) and hands the answers back under a lock. The game thread never waits for a lookup: it queues a
//            name, and later takes a finished answer if there is one. The worker ends by itself when the queue is empty.
// Timers (all on the game thread, read at the HELLO timer, sora_net.h net_dns_pump):
//   a failed lookup is tried again after 5 s, then 10, 20, 30, 30... (NDNS_RETRY_MIN_MS doubling up to NDNS_RETRY_MAX_MS);
//   a resolved name is looked up again every 10 min (NDNS_REFRESH_MS), and soon (at most once per 30 s, NDNS_LOST_MS) when
//   the peer at its address times out. Why so rarely: a Tailscale address belongs to the device and stays the same until the
//   device is removed from the tailnet and added again; when it does change, the friend goes quiet, his slot times out
//   (10 s), and that timeout is what asks again. A failure after a success keeps the last address pinned (Tailscale off for
//   a moment must not drop a friend that still answers).
// Shutdown: ndw_cancel (net off, "net peer off") drops the queue and any answer still coming; ndw_shutdown (the DLL copy is
//   going: sora_mod_unload) also stops the worker, waits up to wait_ms for it, and if a lookup is still stuck in the OS
//   PINS this DLL copy in memory (GetModuleHandleEx PIN / dlopen RTLD_NODELETE) so the worker returns into code that is
//   still there. (VERIFIED s306: runtime/sora_host.c never FreeLibrary / dlclose's an old copy today, so this is a second
//   guard for a host that someday does.) The worker writes only into this copy's own statics.
// SORA_NO_UDPNET (the solo DLL): the worker part is stubs (no thread is ever made; nothing here imports from WS2_32).
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#if !defined(_WIN32) && !defined(SORA_NO_UDPNET)
#include <dlfcn.h>  // (ndw_pin_self_)
#endif

#define NDNS_MAX 3                 // names kept (= NET_MAX_PEERS: a name is a pin)
#define NDNS_HOST_MAX 253          // (nsock_host_ok's limit)
#define NDNS_RETRY_MIN_MS 5000u    // the first retry after a failed lookup
#define NDNS_RETRY_MAX_MS 30000u   // the retry wait doubles up to this
#define NDNS_REFRESH_MS 600000u    // a resolved name is asked again this often (10 min)
#define NDNS_LOST_MS 30000u        // a peer timeout asks again, at most once per this

typedef struct {
    char host[NDNS_HOST_MAX + 1];
    uint16_t port;
    uint32_t ip;            // the last answer, network order (0 = none yet)
    bool busy;              // a lookup is out with the worker
    bool pinned, owned;     // (sora_net.h) its address is in NET.tg as a pin / that pin was made for this name
    uint64_t next_at;       // the next lookup is due then (game clock, ms)
    uint64_t last_try;      // when the last lookup went out (0 = never)
    uint32_t backoff;       // the wait after the next failure
    uint32_t fails;         // failed lookups in a row
    uint32_t tries, oks, moves;
} NdnsName;

typedef struct { NdnsName n[NDNS_MAX]; int nn; uint32_t gen; } NdnsTab;  // gen: bumped by ndns_clear (answers for old names drop)

enum { NDNS_EV_NONE, NDNS_EV_FIRST, NDNS_EV_SAME, NDNS_EV_MOVED, NDNS_EV_FAIL };

static inline bool ndns_eq_(const char *a, const char *b) {  // (host names: ASCII, case does not matter)
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return false;
        if (!x) return true;
    }
}
static inline int ndns_find(const NdnsTab *t, const char *host, uint16_t port) {
    for (int i = 0; i < t->nn; i++) if (t->n[i].port == port && ndns_eq_(t->n[i].host, host)) return i;
    return -1;
}
// a new name, due at once. -> its index (an existing one if the same name + port is there), -1 = full / too long
static inline int ndns_add(NdnsTab *t, const char *host, uint16_t port, uint64_t now) {
    int i = ndns_find(t, host, port);
    if (i >= 0) return i;
    size_t hl = host ? strlen(host) : 0;
    if (!hl || hl > NDNS_HOST_MAX || t->nn >= NDNS_MAX) return -1;
    NdnsName *n = &t->n[t->nn];
    memset(n, 0, sizeof *n);
    memcpy(n->host, host, hl + 1);
    n->port = port, n->next_at = now, n->backoff = NDNS_RETRY_MIN_MS;
    return t->nn++;
}
static inline bool ndns_due(const NdnsTab *t, int i, uint64_t now) { return i >= 0 && i < t->nn && !t->n[i].busy && now >= t->n[i].next_at; }
static inline void ndns_mark_busy(NdnsTab *t, int i, uint64_t now) { t->n[i].busy = true, t->n[i].last_try = now, t->n[i].tries++; }
// a lookup's answer. -> NDNS_EV_*; *old_ip = the address before (MOVED)
static inline int ndns_result(NdnsTab *t, int i, bool ok, uint32_t ip, uint64_t now, uint32_t *old_ip) {
    if (i < 0 || i >= t->nn) return NDNS_EV_NONE;
    NdnsName *n = &t->n[i];
    n->busy = false;
    if (old_ip) *old_ip = n->ip;
    if (!ok || !ip) {
        n->fails++;
        n->next_at = now + n->backoff;
        n->backoff = n->backoff >= NDNS_RETRY_MAX_MS / 2 ? NDNS_RETRY_MAX_MS : n->backoff * 2;
        return NDNS_EV_FAIL;
    }
    n->fails = 0, n->backoff = NDNS_RETRY_MIN_MS, n->oks++;
    n->next_at = now + NDNS_REFRESH_MS;
    uint32_t was = n->ip;
    n->ip = ip;
    if (!was) return NDNS_EV_FIRST;
    if (was == ip) return NDNS_EV_SAME;
    n->moves++;
    return NDNS_EV_MOVED;
}
// the peer at ip:port timed out: its name (if one) is asked again soon, at most once per NDNS_LOST_MS. -> names moved up
static inline int ndns_lost(NdnsTab *t, uint32_t ip, uint16_t port, uint64_t now) {
    int c = 0;
    for (int i = 0; i < t->nn; i++) {
        NdnsName *n = &t->n[i];
        if (!n->ip || n->ip != ip || n->port != port) continue;
        uint64_t at = n->last_try ? n->last_try + NDNS_LOST_MS : now;
        if (at < now) at = now;
        if (at < n->next_at) n->next_at = at, c++;
    }
    return c;
}
// net off: nothing is out any more (the worker's queue was dropped); each name is due again at once when net is back
static inline void ndns_unbusy_all(NdnsTab *t, uint64_t now) {
    for (int i = 0; i < t->nn; i++) if (t->n[i].busy) t->n[i].busy = false, t->n[i].next_at = now;
}
static inline int ndns_unpinned(const NdnsTab *t) {  // names whose address is not (yet) a pin: they count as pins (sora_net.h net_npins)
    int c = 0;
    for (int i = 0; i < t->nn; i++) c += !t->n[i].pinned;
    return c;
}
static inline void ndns_clear(NdnsTab *t) { t->nn = 0, t->gen++; }

// ---- the worker ----
typedef bool (*NdnsResolveFn)(const char *host, uint32_t *ip_be);
enum { NDW_FREE, NDW_QUEUED, NDW_RUNNING, NDW_DONE, NDW_DROP };  // (DROP: cancelled while the worker had it: its answer is thrown away)
typedef struct {
    SRWLOCK lk;
    struct { char host[NDNS_HOST_MAX + 1]; uint32_t gen; uint8_t st; bool ok; uint32_t ip; } job[NDNS_MAX];
    HANDLE th;                // the worker (NULL = none, or handed over to ndw_shutdown)
    volatile LONG running;    // 1 from the start until the worker's last locked step (set under lk)
    volatile LONG stop;       // ndw_shutdown: no new lookup, no new worker
    NdnsResolveFn fn;
    uint32_t threads, create_fail, pins;  // (diag) workers started, CreateThread failures, DLL copies pinned
} NdnsWork;

#ifdef SORA_NO_UDPNET
// (the solo DLL: no lookups, no thread)
static inline bool ndw_submit(NdnsWork *w, int i, uint32_t gen, const char *host) { (void)w, (void)i, (void)gen, (void)host; return false; }
static inline void ndw_kick(NdnsWork *w) { (void)w; }
static inline bool ndw_take(NdnsWork *w, int i, uint32_t gen, bool *ok, uint32_t *ip) { (void)w, (void)i, (void)gen, (void)ok, (void)ip; return false; }
static inline void ndw_cancel(NdnsWork *w) { (void)w; }
static inline int ndw_shutdown(NdnsWork *w, int wait_ms) { (void)w, (void)wait_ms; return 0; }
#else
#ifdef NDNS_TEST_PIN
static void NDNS_TEST_PIN(void);  // (host test: counts the pin instead of pinning the test exe)
#elif !defined(_WIN32)
// (Linux) dladdr is a GNU extension: <dlfcn.h> declares it only when _GNU_SOURCE came before the FIRST libc header, which
// sora.c's <stdint.h> / <stdio.h> beat (s306 Deck check: "undeclared Dl_info"). glibc's Dl_info layout, declared here
// only when <dlfcn.h> did not (RTLD_NOLOAD / RTLD_NODELETE are plain glibc <dlfcn.h> macros either way).
#ifdef __USE_GNU
typedef Dl_info NdnsDlInfo_;
#else
typedef struct { const char *dli_fname; void *dli_fbase; const char *dli_sname; void *dli_saddr; } NdnsDlInfo_;
extern int dladdr(const void *addr, NdnsDlInfo_ *info);
#endif
#endif
static DWORD WINAPI ndw_main_(LPVOID arg) {
    NdnsWork *w = (NdnsWork *)arg;
    char host[NDNS_HOST_MAX + 1];
    for (;;) {
        AcquireSRWLockExclusive(&w->lk);
        int i = -1;
        if (!w->stop)
            for (int k = 0; k < NDNS_MAX && i < 0; k++) if (w->job[k].st == NDW_QUEUED) i = k;
        if (i < 0) {  // (nothing to do / stopping: the last step that touches w; only the return is left after it)
            __atomic_store_n(&w->running, 0, __ATOMIC_RELEASE);
            ReleaseSRWLockExclusive(&w->lk);
            return 0;
        }
        w->job[i].st = NDW_RUNNING;
        uint32_t gen = w->job[i].gen;
        memcpy(host, w->job[i].host, sizeof host);
        NdnsResolveFn fn = w->fn;
        ReleaseSRWLockExclusive(&w->lk);
        uint32_t ip = 0;
        bool ok = fn && fn(host, &ip);  // (the slow part, unlocked: getaddrinfo)
        AcquireSRWLockExclusive(&w->lk);
        if (w->job[i].st == NDW_RUNNING && w->job[i].gen == gen) w->job[i].st = NDW_DONE, w->job[i].ok = ok, w->job[i].ip = ip;
        else if (w->job[i].st == NDW_DROP) w->job[i].st = NDW_FREE;
        ReleaseSRWLockExclusive(&w->lk);
    }
}
// queue a lookup of name i (table generation gen). false = that job is still busy (try again next round) / stopped
static inline bool ndw_submit(NdnsWork *w, int i, uint32_t gen, const char *host) {
    if (i < 0 || i >= NDNS_MAX || !host) return false;
    AcquireSRWLockExclusive(&w->lk);
    bool ok = !w->stop && w->job[i].st == NDW_FREE;
    if (ok) {
        size_t hl = strlen(host);
        if (hl > NDNS_HOST_MAX) hl = NDNS_HOST_MAX;
        memcpy(w->job[i].host, host, hl), w->job[i].host[hl] = 0;
        w->job[i].gen = gen, w->job[i].st = NDW_QUEUED, w->job[i].ok = false, w->job[i].ip = 0;
    }
    ReleaseSRWLockExclusive(&w->lk);
    return ok;
}
// a worker for the queue if none runs (an ended one is joined first: it is past its last step, so this never waits for DNS)
static inline void ndw_kick(NdnsWork *w) {
    AcquireSRWLockExclusive(&w->lk);
    bool queued = false;
    for (int k = 0; k < NDNS_MAX; k++) queued = queued || w->job[k].st == NDW_QUEUED;
    bool run = __atomic_load_n(&w->running, __ATOMIC_ACQUIRE) != 0;
    HANDLE old = !run ? w->th : NULL;
    if (old) w->th = NULL;
    bool start = queued && !run && !w->stop;
    if (start) __atomic_store_n(&w->running, 1, __ATOMIC_RELEASE);
    ReleaseSRWLockExclusive(&w->lk);
    if (old) WaitForSingleObject(old, INFINITE), CloseHandle(old);
    if (!start) return;
    HANDLE h = CreateThread(NULL, 0, ndw_main_, w, 0, NULL);
    AcquireSRWLockExclusive(&w->lk);
    if (h) w->th = h, w->threads++;
    else __atomic_store_n(&w->running, 0, __ATOMIC_RELEASE), w->create_fail++;  // (the jobs stay queued: the next kick tries again)
    ReleaseSRWLockExclusive(&w->lk);
}
// name i's finished answer for table generation gen, if there is one (a stale one is thrown away)
static inline bool ndw_take(NdnsWork *w, int i, uint32_t gen, bool *ok, uint32_t *ip) {
    if (i < 0 || i >= NDNS_MAX) return false;
    AcquireSRWLockExclusive(&w->lk);
    bool got = false;
    if (w->job[i].st == NDW_DONE) {
        got = w->job[i].gen == gen;
        if (got) *ok = w->job[i].ok, *ip = w->job[i].ip;
        w->job[i].st = NDW_FREE;
    }
    ReleaseSRWLockExclusive(&w->lk);
    return got;
}
// net off / "net peer off": the queue and every answer still coming are dropped (a lookup in the OS finishes on its own)
static inline void ndw_cancel(NdnsWork *w) {
    AcquireSRWLockExclusive(&w->lk);
    for (int k = 0; k < NDNS_MAX; k++)
        w->job[k].st = w->job[k].st == NDW_RUNNING ? NDW_DROP : w->job[k].st == NDW_DROP ? NDW_DROP : NDW_FREE;
    ReleaseSRWLockExclusive(&w->lk);
}
static inline void ndw_pin_self_(NdnsWork *w) {
    w->pins++;
#if defined(NDNS_TEST_PIN)
    NDNS_TEST_PIN();
#elif defined(_WIN32)
    HMODULE m = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCSTR)(void *)ndw_main_, &m);
#else
    NdnsDlInfo_ di;
    if (dladdr((void *)ndw_main_, &di) && di.dli_fname) dlopen(di.dli_fname, RTLD_LAZY | RTLD_NOLOAD | RTLD_NODELETE);
#endif
}
// this DLL copy is going: stop. -> 0 = no worker left, 1 = a lookup was still stuck after wait_ms: the copy is pinned, the
// worker ends on its own when the OS answers (it then only writes into this copy's statics and returns)
static inline int ndw_shutdown(NdnsWork *w, int wait_ms) {
    AcquireSRWLockExclusive(&w->lk);
    w->stop = 1;
    HANDLE h = w->th;
    w->th = NULL;
    ReleaseSRWLockExclusive(&w->lk);
    ndw_cancel(w);
    if (!h) return 0;  // (no worker: kick always stores the handle of one it started before it returns)
    for (int t = 0; t < wait_ms && __atomic_load_n(&w->running, __ATOMIC_ACQUIRE); t += 5) Sleep(5);
    if (!__atomic_load_n(&w->running, __ATOMIC_ACQUIRE)) {
        WaitForSingleObject(h, INFINITE), CloseHandle(h);
        return 0;
    }
    ndw_pin_self_(w);
    CloseHandle(h);  // (Windows: the thread runs on; Linux, sora_win.h: detached)
    return 1;
}
#endif  // SORA_NO_UDPNET
