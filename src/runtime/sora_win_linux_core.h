// Pure-C helpers for runtime/sora_win_linux.c (Linux / Steam Deck Win32 shims), separated here so they are
// host-tested on both Windows and Linux by runtime/test/win_linux_test.c.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- (#6) Process-wide mod env overlay store ----
// On Linux, calling glibc setenv()/unsetenv() at runtime mutates global `environ` and is NOT thread-safe against
// concurrent getenv() calls from worker threads, Vulkan/RADV, or SDL3 (UAF / SIGSEGV). Mod code only writes
// process env via SetEnvironmentVariableA / _putenv_s and reads it via GetEnvironmentVariableA (same separation as
// Windows PEB vs CRT getenv). Keeping runtime writes in a mutex-protected overlay store and falling back read-only
// to getenv() for startup vars eliminates all `environ` mutation after startup while preserving hot-reload state.
typedef struct {
    char *k;
    char *v;        // NULL when removed == true
    bool removed;
} SwEnvEnt;

typedef struct {
    SwEnvEnt *ent;
    size_t n, cap;
} SwEnvStore;

static inline char *sw_env_dup_(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static inline void sw_env_store_free(SwEnvStore *st) {
    if (!st) return;
    for (size_t i = 0; i < st->n; i++) {
        free(st->ent[i].k);
        free(st->ent[i].v);
    }
    free(st->ent);
    st->ent = NULL, st->n = st->cap = 0;
}

// value != NULL sets/overwrites name; value == NULL marks name removed (hiding any startup getenv fallback).
static inline bool sw_env_store_set(SwEnvStore *st, const char *name, const char *value) {
    if (!st || !name || !*name) return false;
    for (size_t i = 0; i < st->n; i++) {
        if (!strcmp(st->ent[i].k, name)) {
            if (!value) {
                free(st->ent[i].v);
                st->ent[i].v = NULL;
                st->ent[i].removed = true;
                return true;
            }
            char *nv = sw_env_dup_(value);
            if (!nv) return false;
            free(st->ent[i].v);
            st->ent[i].v = nv;
            st->ent[i].removed = false;
            return true;
        }
    }
    if (st->n == st->cap) {
        size_t ncap = st->cap ? st->cap * 2 : 16;
        SwEnvEnt *ne = (SwEnvEnt *)realloc(st->ent, ncap * sizeof *ne);
        if (!ne) return false;
        st->ent = ne, st->cap = ncap;
    }
    char *nk = sw_env_dup_(name);
    char *nv = value ? sw_env_dup_(value) : NULL;
    if (!nk || (value && !nv)) {
        free(nk), free(nv);
        return false;
    }
    st->ent[st->n].k = nk;
    st->ent[st->n].v = nv;
    st->ent[st->n].removed = (value == NULL);
    st->n++;
    return true;
}

// Returns +1 if found in store (*out_val = non-NULL), 0 if explicitly removed (do not fall back to getenv),
// or -1 if absent from store (caller may fall back read-only to getenv(name)).
static inline int sw_env_store_get(const SwEnvStore *st, const char *name, const char **out_val) {
    if (out_val) *out_val = NULL;
    if (!st || !name || !*name) return -1;
    for (size_t i = 0; i < st->n; i++) {
        if (!strcmp(st->ent[i].k, name)) {
            if (st->ent[i].removed) return 0;
            if (out_val) *out_val = st->ent[i].v;
            return 1;
        }
    }
    return -1;
}

// Win32 GetEnvironmentVariableA copy semantics: returns char count (excl. NUL) on fit,
// or required buffer size (incl. NUL) when !buf or size < len + 1, or 0 when val == NULL.
static inline uint32_t sw_env_copy_win32(const char *val, char *buf, uint32_t size) {
    if (!val) return 0;
    size_t n = strlen(val);
    if (!buf || n + 1 > (size_t)size) return (uint32_t)(n + 1);
    memcpy(buf, val, n + 1);
    return (uint32_t)n;
}

// ---- (#5) /proc/self/maps permission parsing + guest-window protection tracking ----
// Match Win32 PAGE_* constants (sora_win.h) so this header compiles standalone on both Windows and Linux.
#define SW_PAGE_NOACCESS          0x01u
#define SW_PAGE_READONLY          0x02u
#define SW_PAGE_READWRITE         0x04u
#define SW_PAGE_EXECUTE           0x10u
#define SW_PAGE_EXECUTE_READ      0x20u
#define SW_PAGE_EXECUTE_READWRITE 0x40u

static inline uint32_t sw_maps_prot(const char *perm) {
    if (!perm || !perm[0] || !perm[1] || !perm[2]) return SW_PAGE_NOACCESS;
    bool r = perm[0] == 'r', w = perm[1] == 'w', x = perm[2] == 'x';
    if (!r && !w && !x) return SW_PAGE_NOACCESS;
    if (x) return w ? SW_PAGE_EXECUTE_READWRITE : r ? SW_PAGE_EXECUTE_READ : SW_PAGE_EXECUTE;
    return w ? SW_PAGE_READWRITE : SW_PAGE_READONLY;
}

typedef struct {
    uint64_t lo, hi, ino;
    uint32_t prot;
    bool is_exec, is_dmabuf;
} SwMapsLine;

static inline bool sw_maps_parse_line(const char *line, SwMapsLine *out) {
    if (!line || !out) return false;
    unsigned long long s = 0, e = 0, off = 0, ino = 0;
    char perm[8] = {0};
    unsigned dmaj = 0, dmin = 0;
    if (sscanf(line, "%llx-%llx %7s %llx %x:%x %llu", &s, &e, perm, &off, &dmaj, &dmin, &ino) < 7) return false;
    if (e <= s) return false;
    out->lo = (uint64_t)s;
    out->hi = (uint64_t)e;
    out->ino = (uint64_t)ino;
    out->prot = sw_maps_prot(perm);
    out->is_exec = perm[2] == 'x';
    out->is_dmabuf = strstr(line, "dmabuf") != NULL;
    return true;
}

// Shared (file-backed / dma-buf) ranges inside [GUEST_LO, GUEST_HI) with their real /proc/self/maps protection.
#define SW_SH_MAX 16
typedef struct {
    uint64_t lo[SW_SH_MAX], hi[SW_SH_MAX];
    uint32_t prot[SW_SH_MAX];
    int n;
    bool overflow;
} SwSharedTable;

static inline void sw_shared_clear(SwSharedTable *t) { t->n = 0, t->overflow = false; }

static inline void sw_shared_add(SwSharedTable *t, uint64_t lo, uint64_t hi, uint32_t prot) {
    if (hi <= lo) return;
    if (t->n > 0 && t->hi[t->n - 1] == lo && t->prot[t->n - 1] == prot) {
        t->hi[t->n - 1] = hi;
        return;
    }
    if (t->n >= SW_SH_MAX) { t->overflow = true; return; }
    t->lo[t->n] = lo, t->hi[t->n] = hi, t->prot[t->n] = prot, t->n++;
}

static inline bool sw_shared_find(const SwSharedTable *t, uint64_t a, uint64_t limit,
                                  uint64_t *lo, uint64_t *hi, uint32_t *prot, uint64_t *next) {
    bool in = false;
    uint64_t nx = limit;
    for (int i = 0; i < t->n; i++) {
        if (a >= t->lo[i] && a < t->hi[i]) {
            if (lo) *lo = t->lo[i];
            if (hi) *hi = t->hi[i];
            if (prot) *prot = t->prot[i];
            in = true;
            break;
        }
        if (t->lo[i] > a && t->lo[i] < nx) nx = t->lo[i];
    }
    if (next) *next = nx;
    return in;
}

// Non-PAGE_READWRITE ranges inside [GUEST_LO, GUEST_HI): any query hitting one (or overflow) falls back to maps_find
// so sw_VirtualQuery never falsely reports PAGE_READWRITE for read-only or PROT_NONE guest pages.
#define SW_PROT_MAX 64
typedef struct {
    uint64_t lo[SW_PROT_MAX], hi[SW_PROT_MAX];
    int n;
    bool overflow;
} SwProtTable;

static inline void sw_prot_clear(SwProtTable *t) { t->n = 0, t->overflow = false; }

static inline void sw_prot_add(SwProtTable *t, uint64_t lo, uint64_t hi) {
    if (hi <= lo || t->overflow) return;
    // Merge with any overlapping or adjacent entries
    int i = 0;
    while (i < t->n) {
        if (t->hi[i] < lo || t->lo[i] > hi) { i++; continue; }
        if (t->lo[i] < lo) lo = t->lo[i];
        if (t->hi[i] > hi) hi = t->hi[i];
        t->n--;
        if (i < t->n) {
            memmove(&t->lo[i], &t->lo[i + 1], (size_t)(t->n - i) * sizeof t->lo[0]);
            memmove(&t->hi[i], &t->hi[i + 1], (size_t)(t->n - i) * sizeof t->hi[0]);
        }
    }
    if (t->n >= SW_PROT_MAX) { t->overflow = true; return; }
    int pos = 0;
    while (pos < t->n && t->lo[pos] < lo) pos++;
    if (pos < t->n) {
        memmove(&t->lo[pos + 1], &t->lo[pos], (size_t)(t->n - pos) * sizeof t->lo[0]);
        memmove(&t->hi[pos + 1], &t->hi[pos], (size_t)(t->n - pos) * sizeof t->hi[0]);
    }
    t->lo[pos] = lo, t->hi[pos] = hi, t->n++;
}

static inline void sw_prot_remove(SwProtTable *t, uint64_t lo, uint64_t hi) {
    if (hi <= lo || t->overflow) return;
    int i = 0;
    while (i < t->n) {
        if (t->hi[i] <= lo || t->lo[i] >= hi) { i++; continue; }
        if (lo <= t->lo[i] && hi >= t->hi[i]) {
            t->n--;
            if (i < t->n) {
                memmove(&t->lo[i], &t->lo[i + 1], (size_t)(t->n - i) * sizeof t->lo[0]);
                memmove(&t->hi[i], &t->hi[i + 1], (size_t)(t->n - i) * sizeof t->hi[0]);
            }
        } else if (lo <= t->lo[i]) {
            t->lo[i] = hi;
            i++;
        } else if (hi >= t->hi[i]) {
            t->hi[i] = lo;
            i++;
        } else {
            // Split [t->lo[i], t->hi[i]) into [t->lo[i], lo) and [hi, old_hi)
            if (t->n >= SW_PROT_MAX) { t->overflow = true; return; }
            uint64_t old_hi = t->hi[i];
            t->hi[i] = lo;
            int ins = i + 1;
            if (ins < t->n) {
                memmove(&t->lo[ins + 1], &t->lo[ins], (size_t)(t->n - ins) * sizeof t->lo[0]);
                memmove(&t->hi[ins + 1], &t->hi[ins], (size_t)(t->n - ins) * sizeof t->hi[0]);
            }
            t->lo[ins] = hi, t->hi[ins] = old_hi, t->n++;
            i += 2;
        }
    }
}

// Returns true if `a` hits a tracked non-RW range (or table overflowed -> caller must use maps_find).
// Otherwise returns false and clamps *next_out to the start of the first non-RW range above `a`.
static inline bool sw_prot_check(const SwProtTable *t, uint64_t a, uint64_t limit, uint64_t *next_out) {
    if (t->overflow) return true;
    uint64_t nx = limit;
    for (int i = 0; i < t->n; i++) {
        if (a >= t->lo[i] && a < t->hi[i]) return true;
        if (t->lo[i] > a && t->lo[i] < nx) nx = t->lo[i];
    }
    if (next_out) *next_out = nx;
    return false;
}
