// Host test for runtime/sora_win_linux_core.h (Linux / Steam Deck Win32 shim pure-C helpers: #6 env store, #5 prot table).
// Builds and runs on both Windows and Linux:
//   Windows: clang -O1 -g -Wall -Wextra -Werror -Iruntime runtime/test/win_linux_test.c -o win_linux_test.exe
//   Linux:   clang -O1 -g -Wall -Wextra -Werror -Iruntime runtime/test/win_linux_test.c -o win_linux_test -lpthread
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif
#include "sora_win_linux_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void test_env_store_basic(void) {
    SwEnvStore st = {0};
    const char *v = NULL;
    char buf[32];
    CHECK(sw_env_store_get(&st, "SORA_LV_STATE", &v) == -1 && v == NULL);
    CHECK(!sw_env_store_set(&st, NULL, "1"));
    CHECK(!sw_env_store_set(&st, "", "1"));
    // Set, read, overwrite
    CHECK(sw_env_store_set(&st, "SORA_LV_STATE", "lv=10 exp=500"));
    CHECK(sw_env_store_get(&st, "SORA_LV_STATE", &v) == 1 && v && !strcmp(v, "lv=10 exp=500"));
    CHECK(sw_env_copy_win32(v, NULL, 0) == 14);         // size query (incl. NUL)
    CHECK(sw_env_copy_win32(v, buf, 10) == 14);         // buffer too small -> required size
    CHECK(sw_env_copy_win32(v, buf, sizeof buf) == 13 && !strcmp(buf, "lv=10 exp=500"));
    // Empty value is distinct from unset
    CHECK(sw_env_store_set(&st, "SORA_EMPTY", ""));
    CHECK(sw_env_store_get(&st, "SORA_EMPTY", &v) == 1 && v && !strcmp(v, ""));
    CHECK(sw_env_copy_win32(v, buf, sizeof buf) == 0 && buf[0] == 0);
    // Overwrite with a longer value
    CHECK(sw_env_store_set(&st, "SORA_LV_STATE", "lv=99 exp=9999999"));
    CHECK(sw_env_store_get(&st, "SORA_LV_STATE", &v) == 1 && v && !strcmp(v, "lv=99 exp=9999999"));
    // Unset marks entry removed (0 = do NOT fall back to startup getenv)
    CHECK(sw_env_store_set(&st, "SORA_LV_STATE", NULL));
    CHECK(sw_env_store_get(&st, "SORA_LV_STATE", &v) == 0 && v == NULL);
    // Unset of a key never set yet also records removed (hides startup env var)
    CHECK(sw_env_store_set(&st, "PATH", NULL));
    CHECK(sw_env_store_get(&st, "PATH", &v) == 0 && v == NULL);
    // Re-setting a removed key restores it
    CHECK(sw_env_store_set(&st, "SORA_LV_STATE", "restored"));
    CHECK(sw_env_store_get(&st, "SORA_LV_STATE", &v) == 1 && v && !strcmp(v, "restored"));
    // Growth past initial capacity (16 -> 32 -> 64)
    for (int i = 0; i < 50; i++) {
        char k[32], val[32];
        snprintf(k, sizeof k, "SORA_K_%d", i);
        snprintf(val, sizeof val, "val_%d", i * 3);
        CHECK(sw_env_store_set(&st, k, val));
    }
    for (int i = 0; i < 50; i++) {
        char k[32], want[32];
        snprintf(k, sizeof k, "SORA_K_%d", i);
        snprintf(want, sizeof want, "val_%d", i * 3);
        CHECK(sw_env_store_get(&st, k, &v) == 1 && v && !strcmp(v, want));
    }
    sw_env_store_free(&st);
    CHECK(st.ent == NULL && st.n == 0 && st.cap == 0);
}

// Multi-threaded stress test mirroring sw_GetEnvironmentVariableA / sw_SetEnvironmentVariableA mutex locking
static SwEnvStore g_mt_st;
static volatile int g_mt_stop;
static volatile int g_mt_bad;
#ifdef _WIN32
static CRITICAL_SECTION g_mt_mu;
static void mt_lock(void) { EnterCriticalSection(&g_mt_mu); }
static void mt_unlock(void) { LeaveCriticalSection(&g_mt_mu); }
#else
static pthread_mutex_t g_mt_mu = PTHREAD_MUTEX_INITIALIZER;
static void mt_lock(void) { pthread_mutex_lock(&g_mt_mu); }
static void mt_unlock(void) { pthread_mutex_unlock(&g_mt_mu); }
#endif

static void mt_reader_body(void) {
    char buf[64];
    while (!__atomic_load_n(&g_mt_stop, __ATOMIC_ACQUIRE)) {
        for (int i = 0; i < 8; i++) {
            char k[32];
            snprintf(k, sizeof k, "SORA_MT_%d", i);
            mt_lock();
            const char *v = NULL;
            int st = sw_env_store_get(&g_mt_st, k, &v);
            uint32_t n = st == 1 ? sw_env_copy_win32(v, buf, sizeof buf) : 0;
            mt_unlock();
            if (st == 1 && (n == 0 || strncmp(buf, "gen=", 4) != 0))
                __atomic_add_fetch(&g_mt_bad, 1, __ATOMIC_RELAXED);
        }
        // Concurrent read-only getenv() on startup env var (must never crash/race)
        const char *p = getenv("PATH");
        (void)p;
    }
}

#ifdef _WIN32
static DWORD WINAPI mt_reader_fn(LPVOID arg) { (void)arg; mt_reader_body(); return 0; }
#else
static void *mt_reader_fn(void *arg) { (void)arg; mt_reader_body(); return NULL; }
#endif

static void test_env_store_mt(void) {
    memset(&g_mt_st, 0, sizeof g_mt_st);
    g_mt_stop = 0, g_mt_bad = 0;
#ifdef _WIN32
    InitializeCriticalSection(&g_mt_mu);
    HANDLE th[4];
    for (int i = 0; i < 4; i++) th[i] = CreateThread(NULL, 0, mt_reader_fn, NULL, 0, NULL);
#else
    pthread_t th[4];
    for (int i = 0; i < 4; i++) pthread_create(&th[i], NULL, mt_reader_fn, NULL);
#endif
    for (int iter = 0; iter < 5000; iter++) {
        char k[32], val[64];
        snprintf(k, sizeof k, "SORA_MT_%d", iter & 7);
        snprintf(val, sizeof val, "gen=%d", iter);
        mt_lock();
        bool ok = sw_env_store_set(&g_mt_st, k, (iter % 11 == 0) ? NULL : val);
        mt_unlock();
        if (!ok) __atomic_add_fetch(&g_mt_bad, 1, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&g_mt_stop, 1, __ATOMIC_RELEASE);
#ifdef _WIN32
    WaitForMultipleObjects(4, th, TRUE, INFINITE);
    for (int i = 0; i < 4; i++) CloseHandle(th[i]);
    DeleteCriticalSection(&g_mt_mu);
#else
    for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
#endif
    CHECK(g_mt_bad == 0);
    sw_env_store_free(&g_mt_st);
}

// (#5) /proc/self/maps line & permission parser + shared-range protection preservation + non-RW tracking
static void test_maps_and_prot_table(void) {
    // 1. Permission decoding
    CHECK(sw_maps_prot("---p") == SW_PAGE_NOACCESS);
    CHECK(sw_maps_prot("r--p") == SW_PAGE_READONLY);
    CHECK(sw_maps_prot("rw-p") == SW_PAGE_READWRITE);
    CHECK(sw_maps_prot("rw-s") == SW_PAGE_READWRITE);
    CHECK(sw_maps_prot("r--s") == SW_PAGE_READONLY);
    CHECK(sw_maps_prot("--xp") == SW_PAGE_EXECUTE);
    CHECK(sw_maps_prot("r-xp") == SW_PAGE_EXECUTE_READ);
    CHECK(sw_maps_prot("rwxp") == SW_PAGE_EXECUTE_READWRITE);
    CHECK(sw_maps_prot("") == SW_PAGE_NOACCESS);
    CHECK(sw_maps_prot(NULL) == SW_PAGE_NOACCESS);

    // 2. Synthetic /proc/self/maps parsing
    SwMapsLine ml;
    CHECK(sw_maps_parse_line("7000000000-70c8000000 rw-s 00000000 00:09 12345 /dmabuf:heap\n", &ml));
    CHECK(ml.lo == 0x7000000000ull && ml.hi == 0x70c8000000ull && ml.prot == SW_PAGE_READWRITE && ml.ino == 12345 && ml.is_dmabuf && !ml.is_exec);
    CHECK(sw_maps_parse_line("7100000000-7100004000 r--p 00000000 00:00 0 \n", &ml));
    CHECK(ml.lo == 0x7100000000ull && ml.hi == 0x7100004000ull && ml.prot == SW_PAGE_READONLY && ml.ino == 0 && !ml.is_dmabuf);
    CHECK(sw_maps_parse_line("7100004000-7100008000 ---p 00000000 00:00 0\n", &ml));
    CHECK(ml.prot == SW_PAGE_NOACCESS);
    CHECK(!sw_maps_parse_line("not a valid maps line", &ml));
    CHECK(!sw_maps_parse_line("2000-1000 rw-p 00000000 00:00 0", &ml));  // hi <= lo rejected

    // 3. Shared table preserves real protection and only coalesces equal protections
    SwSharedTable sh = {0};
    sw_shared_add(&sh, 0x100000, 0x200000, SW_PAGE_READWRITE);
    sw_shared_add(&sh, 0x200000, 0x300000, SW_PAGE_READWRITE);  // same prot -> coalesces
    sw_shared_add(&sh, 0x300000, 0x400000, SW_PAGE_READONLY);   // different prot -> separate!
    CHECK(sh.n == 2 && !sh.overflow);
    uint64_t lo = 0, hi = 0, nx = 0;
    uint32_t prot = 0;
    CHECK(sw_shared_find(&sh, 0x150000, 0x900000, &lo, &hi, &prot, &nx));
    CHECK(lo == 0x100000 && hi == 0x300000 && prot == SW_PAGE_READWRITE);
    CHECK(sw_shared_find(&sh, 0x350000, 0x900000, &lo, &hi, &prot, &nx));
    CHECK(lo == 0x300000 && hi == 0x400000 && prot == SW_PAGE_READONLY);
    CHECK(!sw_shared_find(&sh, 0x050000, 0x900000, &lo, &hi, &prot, &nx) && nx == 0x100000);

    // 4. Non-RW guest range table: add, merge, split, remove, next clamping, overflow fail-safe
    SwProtTable pt = {0};
    CHECK(!sw_prot_check(&pt, 0x1000, 0x90000, &nx) && nx == 0x90000);
    sw_prot_add(&pt, 0x20000, 0x24000);
    sw_prot_add(&pt, 0x24000, 0x28000);  // adjacent -> merges into [0x20000, 0x28000)
    CHECK(pt.n == 1 && pt.lo[0] == 0x20000 && pt.hi[0] == 0x28000);
    // Query before non-RW range clamps next to 0x20000 so mincore never crosses into it
    CHECK(!sw_prot_check(&pt, 0x10000, 0x90000, &nx) && nx == 0x20000);
    // Query inside non-RW range returns true -> caller falls back to maps_find
    CHECK(sw_prot_check(&pt, 0x22000, 0x90000, &nx));
    // VirtualProtect back to RW in the middle splits [0x20000, 0x28000) into two ranges
    sw_prot_remove(&pt, 0x22000, 0x26000);
    CHECK(pt.n == 2 && pt.lo[0] == 0x20000 && pt.hi[0] == 0x22000 && pt.lo[1] == 0x26000 && pt.hi[1] == 0x28000);
    CHECK(!sw_prot_check(&pt, 0x23000, 0x90000, &nx) && nx == 0x26000);
    CHECK(sw_prot_check(&pt, 0x27000, 0x90000, &nx));
    // Removing whole span clears both
    sw_prot_remove(&pt, 0x10000, 0x30000);
    CHECK(pt.n == 0 && !sw_prot_check(&pt, 0x20000, 0x90000, &nx) && nx == 0x90000);
    // Overflow fail-safe: > SW_PROT_MAX disjoint ranges forces fallback to maps_find everywhere
    for (int i = 0; i <= SW_PROT_MAX; i++)
        sw_prot_add(&pt, 0x100000ull + (uint64_t)i * 0x2000ull, 0x100000ull + (uint64_t)i * 0x2000ull + 0x1000ull);
    CHECK(pt.overflow && sw_prot_check(&pt, 0x1000, 0x90000, &nx));
}

int main(void) {
    test_env_store_basic();
    test_env_store_mt();
    test_maps_and_prot_table();
    printf("win_linux_test: %d/%d passed, %d fails\n", runs - fails, runs, fails);
    return fails != 0;
}
