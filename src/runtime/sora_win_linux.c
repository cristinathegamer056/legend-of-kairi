// (Deck Linux port) The bigger Win32 shims of runtime/sora_win.h, Linux only (an empty file on Windows, left out of the
// Windows build by the Makefile). In the exe: sora_mod.so calls these same copies (-rdynamic).
#ifndef _WIN32
#include "sora_win.h"
#include "sora_win_linux_core.h"
_Static_assert(SW_PAGE_NOACCESS == PAGE_NOACCESS && SW_PAGE_READONLY == PAGE_READONLY &&
               SW_PAGE_READWRITE == PAGE_READWRITE && SW_PAGE_EXECUTE == PAGE_EXECUTE &&
               SW_PAGE_EXECUTE_READ == PAGE_EXECUTE_READ && SW_PAGE_EXECUTE_READWRITE == PAGE_EXECUTE_READWRITE,
               "SW_PAGE_* must match PAGE_*");
#include <stdio.h>
#include <sys/mman.h>
#include "rt.h"  // (GUEST_LO, GUEST_HI)

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

#define SW_PAGE 4096ull
#define SW_USER_END 0x800000000000ull
#define SW_GUEST_STEP (64ull << 20)  // (VirtualQuery in the guest window answers at most this much: 16 K mincore bytes)

void *sw_self_module(void) {
    static void *self;
    if (!self) self = dlopen(NULL, RTLD_LAZY);
    return self;
}

// (neon #6) mutex-backed mod env overlay store: runtime SetEnvironmentVariableA / _putenv_s never call setenv/unsetenv.
static pthread_mutex_t g_env_mu = PTHREAD_MUTEX_INITIALIZER;
static SwEnvStore g_env_store;

DWORD sw_GetEnvironmentVariableA(LPCSTR name, LPSTR buf, DWORD size) {
    if (!name || !*name) return 0;
    pthread_mutex_lock(&g_env_mu);
    const char *v = NULL;
    int st = sw_env_store_get(&g_env_store, name, &v);
    if (st < 0) v = getenv(name);  // read-only fallback to startup environ (never mutated after startup)
    DWORD r = st == 0 ? 0 : sw_env_copy_win32(v, buf, size);
    pthread_mutex_unlock(&g_env_mu);
    return r;
}

BOOL sw_SetEnvironmentVariableA(LPCSTR name, LPCSTR value) {
    if (!name || !*name) return FALSE;
    pthread_mutex_lock(&g_env_mu);
    bool ok = sw_env_store_set(&g_env_store, name, value);
    pthread_mutex_unlock(&g_env_mu);
    return ok ? TRUE : FALSE;
}

int sw_putenv_s(const char *name, const char *value) {
    if (!name || !*name) return EINVAL;
    return sw_SetEnvironmentVariableA(name, value && *value ? value : NULL) ? 0 : ENOMEM;
}

// The /proc/self/maps line holding a, or the gap before the next one (*found false, hi = the next start).
static bool maps_find(uint64_t a, uint64_t *lo, uint64_t *hi, DWORD *prot, DWORD *type, bool *found) {
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return false;
    char line[512];
    uint64_t prev_end = 0;
    *found = false, *lo = 0, *hi = SW_USER_END;
    while (fgets(line, sizeof line, f)) {
        SwMapsLine ml;
        if (!sw_maps_parse_line(line, &ml)) continue;
        if (a < ml.lo) { *lo = prev_end, *hi = ml.lo; break; }  // (in the gap before this one)
        if (a < ml.hi) {
            *found = true, *lo = ml.lo, *hi = ml.hi, *prot = ml.prot;
            *type = !ml.ino ? MEM_PRIVATE : ml.is_exec ? MEM_IMAGE : MEM_MAPPED;
            break;
        }
        prev_end = ml.hi;
    }
    if (!*found && *hi == SW_USER_END) *lo = prev_end;
    fclose(f);
    return true;
}

// (Deck s9, neon #5) Shared (file-backed / dma-buf) mappings + non-RW ranges inside the guest window.
// On RADV the Linux build maps the guest HEAP as an exported dma-buf (exec.c heap_export, HEAP_BASE, ~3.1 GB,
// MAP_SHARED|MAP_FIXED over the window's anon mapping). mincore knows nothing of dma-buf pages (no page cache: all
// "not resident") -> the heap looked MEM_RESERVE. All of a dma-buf is real memory from the start, so these ranges are
// MEM_COMMIT (with their real /proc/self/maps protection, never hardcoded PAGE_READWRITE). Non-RW mappings inside
// [GUEST_LO, GUEST_HI) (discovered in /proc/self/maps or set via sw_VirtualProtect) bypass the mincore RW shortcut and
// fall through to maps_find so write-protection guards like swa_write never see a false PAGE_READWRITE.
#define SW_SH_TRIES 600
static pthread_mutex_t g_sh_mu = PTHREAD_MUTEX_INITIALIZER;
static SwSharedTable g_sh_tab;
static SwProtTable g_maps_nonrw;
static SwProtTable g_vp_nonrw;
static int g_sh_tries;
static bool g_sh_done;
static uint64_t g_sh_next_ns;

static void shared_scan(void) {  // (g_sh_mu held)
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return;
    sw_shared_clear(&g_sh_tab);
    sw_prot_clear(&g_maps_nonrw);
    char line[512];
    while (fgets(line, sizeof line, f)) {
        SwMapsLine ml;
        if (!sw_maps_parse_line(line, &ml)) continue;
        if (ml.hi <= GUEST_LO || ml.lo >= GUEST_HI) continue;
        uint64_t s = ml.lo < GUEST_LO ? GUEST_LO : ml.lo;
        uint64_t e = ml.hi > GUEST_HI ? GUEST_HI : ml.hi;
        if (ml.ino || ml.is_dmabuf) {
            char *nl = strchr(line, '\n');
            if (nl) *nl = 0;
            LOG("[sora] guest window: shared mapping %llx-%llx (%llu MB, prot 0x%x) = committed for VirtualQuery: %s\n",
                (unsigned long long)s, (unsigned long long)e, (unsigned long long)((e - s) >> 20), ml.prot, line);
            sw_shared_add(&g_sh_tab, s, e, ml.prot);
        } else if (ml.prot != PAGE_READWRITE) {
            sw_prot_add(&g_maps_nonrw, s, e);
        }
    }
    fclose(f);
    if (g_sh_tab.n) g_sh_done = true;
    else if (++g_sh_tries >= SW_SH_TRIES) {
        g_sh_done = true;
        LOG("[sora] guest window: no shared mapping after %d looks (heap imported?): mincore only\n", g_sh_tries);
    }
}

// Query guest-window tables for page `a`:
//   *nonrw_out = true  -> `a` hits a non-RW range (or table overflow): caller must fall through to maps_find
//   *sh_out    = true  -> `a` is inside a shared mapping [lo, hi) with real protection *prot_out
//   *next_out          -> next shared or non-RW boundary above `a` (clamped to GUEST_HI)
static void guest_tables_query(uint64_t a, bool *sh_out, uint64_t *lo, uint64_t *hi, DWORD *prot_out,
                               bool *nonrw_out, uint64_t *next_out) {
    pthread_mutex_lock(&g_sh_mu);
    if (!g_sh_done) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        uint64_t now = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
        if (now >= g_sh_next_ns) g_sh_next_ns = now + 1000000000ull, shared_scan();
    }
    uint64_t nx_vp = GUEST_HI, nx_mp = GUEST_HI, nx_sh = GUEST_HI;
    bool nonrw = g_sh_tab.overflow ||
                 sw_prot_check(&g_vp_nonrw, a, GUEST_HI, &nx_vp) ||
                 sw_prot_check(&g_maps_nonrw, a, GUEST_HI, &nx_mp);
    bool sh = false;
    uint32_t sprot = PAGE_READWRITE;
    if (!nonrw) sh = sw_shared_find(&g_sh_tab, a, GUEST_HI, lo, hi, &sprot, &nx_sh);
    uint64_t nx = nx_vp < nx_mp ? nx_vp : nx_mp;
    if (!sh && nx_sh < nx) nx = nx_sh;
    if (sh && hi && *hi > nx) *hi = nx;  // stop shared region before any VirtualProtect non-RW sub-page
    *nonrw_out = nonrw;
    *sh_out = sh;
    *prot_out = sprot;
    *next_out = nx;
    pthread_mutex_unlock(&g_sh_mu);
}

// The shared range holding a (true, [lo, hi)), else false and *next = the start of the next one above a (or GUEST_HI).
static bool shared_find(uint64_t a, uint64_t *lo, uint64_t *hi, uint64_t *next) {
    bool sh = false, nonrw = false;
    DWORD prot = 0;
    guest_tables_query(a, &sh, lo, hi, &prot, &nonrw, next);
    return sh;
}

SIZE_T sw_VirtualQuery(const void *p, MEMORY_BASIC_INFORMATION *m, SIZE_T sz) {
    if (!m || sz < sizeof *m) return 0;
    uint64_t a = (uint64_t)(uintptr_t)p & ~(SW_PAGE - 1);
    if (a >= SW_USER_END) return 0;
    memset(m, 0, sizeof *m);
    if (a >= GUEST_LO && a < GUEST_HI) {
        uint64_t slo = 0, shi = 0, next = GUEST_HI;
        DWORD sprot = PAGE_READWRITE;
        bool is_sh = false, is_nonrw = false;
        guest_tables_query(a, &is_sh, &slo, &shi, &sprot, &is_nonrw, &next);
        if (!is_nonrw) {
            if (is_sh) {  // (the dma-buf heap: all committed, with its real /proc/self/maps protection)
                m->BaseAddress = (PVOID)(uintptr_t)a, m->AllocationBase = (PVOID)(uintptr_t)slo;
                m->AllocationProtect = sprot;
                m->RegionSize = (SIZE_T)(shi - a);
                m->State = MEM_COMMIT, m->Protect = sprot, m->Type = MEM_PRIVATE;
                return sizeof *m;
            }
            // RW anon guest window (platform/linux.c plat_reserve_guest): resident runs = committed, stopping before
            // the next shared mapping or non-RW range.
            uint64_t end = a + SW_GUEST_STEP < GUEST_HI ? a + SW_GUEST_STEP : GUEST_HI;
            if (end > next) end = next;
            static _Thread_local unsigned char vec[SW_GUEST_STEP / SW_PAGE];
            if (end > a && !mincore((void *)(uintptr_t)a, (size_t)(end - a), vec)) {
                size_t n = (size_t)((end - a) / SW_PAGE), k = 1;
                int in = vec[0] & 1;
                while (k < n && (vec[k] & 1) == in) k++;
                m->BaseAddress = (PVOID)(uintptr_t)a, m->AllocationBase = (PVOID)(uintptr_t)GUEST_LO;
                m->AllocationProtect = PAGE_READWRITE;
                m->RegionSize = (SIZE_T)(k * SW_PAGE);
                m->State = in ? MEM_COMMIT : MEM_RESERVE;
                m->Protect = in ? PAGE_READWRITE : 0;
                m->Type = MEM_PRIVATE;
                return sizeof *m;
            }
        }
        // (non-RW guest range, overflow, or ENOMEM hole: answer accurately from /proc/self/maps below)
    }
    uint64_t lo, hi;
    DWORD prot = 0, type = 0;
    bool found;
    if (!maps_find(a, &lo, &hi, &prot, &type, &found)) return 0;
    m->BaseAddress = (PVOID)(uintptr_t)a;
    m->RegionSize = (SIZE_T)(hi - a);
    if (found) {
        m->AllocationBase = (PVOID)(uintptr_t)lo, m->AllocationProtect = prot;
        m->State = MEM_COMMIT, m->Protect = prot, m->Type = type;
    } else
        m->State = MEM_FREE, m->Protect = PAGE_NOACCESS;
    return sizeof *m;
}

static int posix_prot(DWORD prot) {
    switch (prot & 0xff) {
    case PAGE_READONLY: return PROT_READ;
    case PAGE_READWRITE: case PAGE_WRITECOPY: return PROT_READ | PROT_WRITE;
    case PAGE_EXECUTE: return PROT_EXEC;
    case PAGE_EXECUTE_READ: return PROT_READ | PROT_EXEC;
    case PAGE_EXECUTE_READWRITE: case PAGE_EXECUTE_WRITECOPY: return PROT_READ | PROT_WRITE | PROT_EXEC;
    default: return PROT_NONE;
    }
}

BOOL sw_VirtualProtect(void *p, SIZE_T n, DWORD prot, DWORD *old) {
    uint64_t a = (uint64_t)(uintptr_t)p, lo = a & ~(SW_PAGE - 1), hi = (a + n + SW_PAGE - 1) & ~(SW_PAGE - 1);
    uint64_t mlo, mhi;
    DWORD cur = 0, type;
    bool found;
    if (!n || !maps_find(a, &mlo, &mhi, &cur, &type, &found) || !found) { errno = ENOMEM; return FALSE; }
    if (mprotect((void *)(uintptr_t)lo, (size_t)(hi - lo), posix_prot(prot))) return FALSE;
    // (neon #5) keep guest-window non-RW tracking in sync with VirtualProtect so sw_VirtualQuery never returns a stale PAGE_READWRITE
    if (hi > GUEST_LO && lo < GUEST_HI) {
        uint64_t glo = lo < GUEST_LO ? GUEST_LO : lo, ghi = hi > GUEST_HI ? GUEST_HI : hi;
        pthread_mutex_lock(&g_sh_mu);
        if ((prot & 0xff) != PAGE_READWRITE) sw_prot_add(&g_vp_nonrw, glo, ghi);
        else {
            sw_prot_remove(&g_vp_nonrw, glo, ghi);
            sw_prot_remove(&g_maps_nonrw, glo, ghi);
        }
        g_sh_done = false, g_sh_next_ns = 0;  // refresh shared_scan on next query if a shared mapping was split/changed
        pthread_mutex_unlock(&g_sh_mu);
    }
    if (old) *old = cur;
    return TRUE;
}

// Exactly at `at` or nothing (as Windows with an address): the thunk page has to be within rel32 reach.
void *sw_VirtualAlloc(void *at, SIZE_T n, DWORD type, DWORD prot) {
    (void)type;
    int fl = MAP_PRIVATE | MAP_ANONYMOUS | (at ? MAP_FIXED_NOREPLACE : 0);
    void *r = mmap(at, n, posix_prot(prot), fl, -1, 0);
    if (r == MAP_FAILED) return NULL;
    if (at && r != at) { munmap(r, n); return NULL; }  // (old kernels: only a hint)
    return r;
}

// Valid = resident (mincore), one call per run of consecutive pages. In a shared (dma-buf) range: all valid. All of a
// dma-buf is real memory, so reading it never makes the system back anything new (the Windows reason for "resident
// only"); and nothing can tell the touched pages apart: mincore has no page cache to look at and /proc/self/pagemap
// skips VM_PFNMAP mappings (s9 Deck: 0 of 798720 heap pages "present" with the game in the world).
BOOL sw_QueryWorkingSetEx(HANDLE proc, PVOID ws, DWORD cb) {
    (void)proc;
    PSAPI_WORKING_SET_EX_INFORMATION *w = ws;
    size_t n = cb / sizeof *w;
    unsigned char vec[1024];
    for (size_t i = 0; i < n;) {
        uint64_t a = (uint64_t)(uintptr_t)w[i].VirtualAddress & ~(SW_PAGE - 1);
        size_t k = 1;
        while (i + k < n && k < sizeof vec &&
               ((uint64_t)(uintptr_t)w[i + k].VirtualAddress & ~(SW_PAGE - 1)) == a + k * SW_PAGE) k++;
        uint64_t slo = 0, shi = 0, next = GUEST_HI;
        bool guest = a >= GUEST_LO && a < GUEST_HI, sh = guest && shared_find(a, &slo, &shi, &next);
        if (guest && !sh && a + k * SW_PAGE > next) k = (size_t)((next - a) / SW_PAGE);  // (the run stops at a shared range)
        if (sh) {
            if (a + k * SW_PAGE > shi) k = (size_t)((shi - a) / SW_PAGE);
            for (size_t q = 0; q < k; q++) w[i + q].VirtualAttributes.Flags = 1;
        } else {
            bool ok = !mincore((void *)(uintptr_t)a, (size_t)(k * SW_PAGE), vec);
            for (size_t q = 0; q < k; q++) w[i + q].VirtualAttributes.Flags = ok && (vec[q] & 1);
        }
        i += k;
    }
    return TRUE;
}

// ---- threads: HANDLE = a SwThread (the start routine's own copy of fn/arg is freed by the thread itself)
typedef struct { pthread_t t; bool joined; } SwThread;
typedef struct { LPTHREAD_START_ROUTINE fn; LPVOID arg; } SwStart;

static void *sw_trampoline(void *p) {
    SwStart s = *(SwStart *)p;
    free(p);
    return (void *)(uintptr_t)s.fn(s.arg);
}

HANDLE sw_CreateThread(LPTHREAD_START_ROUTINE fn, LPVOID arg) {
    SwThread *h = calloc(1, sizeof *h);
    SwStart *s = malloc(sizeof *s);
    if (!h || !s) { free(h), free(s); return NULL; }
    s->fn = fn, s->arg = arg;
    if (pthread_create(&h->t, NULL, sw_trampoline, s)) { free(h), free(s); return NULL; }
    return h;
}

DWORD sw_WaitForSingleObject(HANDLE h, DWORD ms) {  // (threads, INFINITE only: our one caller)
    SwThread *t = h;
    if (!t || ms != INFINITE) return 0xFFFFFFFFu;  // (WAIT_FAILED)
    if (!t->joined) pthread_join(t->t, NULL), t->joined = true;
    return WAIT_OBJECT_0;
}

BOOL sw_CloseHandle(HANDLE h) {  // (thread handles only on Linux)
    SwThread *t = h;
    if (!t) return FALSE;
    if (!t->joined) pthread_detach(t->t);
    free(t);
    return TRUE;
}
#endif
