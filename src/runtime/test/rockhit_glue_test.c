// Host test for runtime/sora_rockhit.h rh_track (neon F4): clearing protection when an object becomes ours.
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/rockhit_glue_test.c -o build_h/rockhit_glue_test.exe -lws2_32 -lbcrypt
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "sora_win.h"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wunused-variable"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static char g_log[1 << 15];
static void t_log(const char *f, ...) {
    va_list a;
    va_start(a, f);
    size_t n = strlen(g_log);
    if (n < sizeof g_log - 1) vsnprintf(g_log + n, sizeof g_log - n, f, a);
    va_end(a);
}
#define LOG t_log

// Minimal stubs needed by sora_net.h + sora_rockhit.h
static void sora_fx_kill(int h) { (void)h; }
static bool sora_fx_alive(int h) { (void)h; return false; }
static inline bool fx_mine(int h, uint32_t gen) { (void)h; (void)gen; return false; }
static void avatar_diag(void) {}
static void avatar_slot_off(int k) { (void)k; }
static void avatar_reset(void) {}
static void net_party_slot_off(int k) { (void)k; }
static void net_party_reset(void) {}
static void sora_fx_move(int h, const float p[3], float yaw) { (void)h; (void)p; (void)yaw; }
static void net_hud_note(const char *s) { (void)s; }
static int fire_world_remote(const float c[3], bool last, bool burst, float r, float h, int who, int res[3]) {
    (void)c; (void)last; (void)burst; (void)r; (void)h; (void)who;
    if (res) res[0] = res[1] = res[2] = 0;
    return 0;
}
static int g_fx_count_stub;
static int sora_fx_count(void) { return g_fx_count_stub; }
static int sora_fx_event(const char *n, const float p[3], float yaw, float sc) { (void)n; (void)p; (void)yaw; (void)sc; return -1; }
static void sora_sfx_play_at(const char *n, const float p[3], float g) { (void)n; (void)p; (void)g; }
static const char *sora_area_name(void) { return "MainField"; }
#include "sora_net.h"
static bool np_frame(uint64_t now, float feet[3]) { (void)now; (void)feet; return false; }
static void av_drop_events(void) {}
static void net_fill(NetSnap *s) { (void)s; }
static void net_party_diag(void) {}
static bool np_live_set(const char *key, int v) { (void)key; (void)v; return false; }

static bool g_on = true;
static struct { DuSm sm; } DU;

#include "sora_rockhit.h"

static size_t rh_t_readable(uint64_t a, size_t n) { (void)a; return n; }
static uint64_t rh_t_frame_id(void) { return 42; }

static uint8_t *alloc_guest_page(void) {
    for (uint64_t addr = 0x7000300000ull; addr < 0x7004000000ull; addr += 0x100000ull) {
        void *p = VirtualAlloc((void *)(uintptr_t)addr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return (uint8_t *)p;
    }
    return NULL;
}

int main(void) {
    uint8_t *pg = alloc_guest_page();
    CHECK(pg != NULL);
    if (!pg) return 1;
    memset(pg, 0, 4096);
    uint64_t act = (uint64_t)(uintptr_t)pg;
    uint64_t unit = (uint64_t)(uintptr_t)(pg + 0x800);
    *(uint32_t *)(pg + 0x60) = 55;
    *(uint8_t *)(pg + 0x64) = 1;
    *(uint64_t *)(pg + 0x68) = unit;
    *(uint32_t *)(pg + 0x800 + 0x40) = 55;
    *(uint64_t *)(pg + 0x800 + 0x48) = act;

    SwApi api;
    memset(&api, 0, sizeof api);
    api.size = sizeof api, api.readable = rh_t_readable, api.frame_id = rh_t_frame_id;
    NOB.api = &api;
    RH.api = &api;
    g_rockhit_log = 1;

    // 1. Friend holds metal crate -> rh_track protects it
    NoTrk *k = &NOB.tk[0];
    memset(k, 0, sizeof *k);
    k->h = 0xABCD1234u, k->actor = act, k->unit = unit, k->id = 55;
    snprintf(k->name, sizeof k->name, "Obj_BoxIron_A_M_01");
    k->o.his_id = 2, k->o.his_until = 10000 + NO_HELD_MS, k->o.hold = 10;
    no_mag_h = 0;
    g_log[0] = 0;
    rh_track(10000);
    int j = rh_ent_find(RH.t, RH_TRK_N, k->h, k->unit, k->id);
    CHECK(j >= 0 && RH.t[j].used && RH.t[j].on);

    // 2. Object becomes ours (his_until == 0 && hold <= 0) -> cleared immediately with "is ours now" log
    k->o.his_until = 0, k->o.hold = 0;
    g_log[0] = 0;
    rh_track(10050);
    CHECK(rh_ent_find(RH.t, RH_TRK_N, k->h, k->unit, k->id) < 0);
    CHECK(strstr(g_log, "is ours now: off the list") != NULL);

    // 3. Re-add under friend's hold, then grab with our Magnesis (no_mag_h == k->h) while his_until is still set (50 ms sample lag)
    k->o.his_until = 20000 + NO_HELD_MS, k->o.hold = 10;
    no_mag_h = 0;
    rh_track(20000);
    j = rh_ent_find(RH.t, RH_TRK_N, k->h, k->unit, k->id);
    CHECK(j >= 0 && RH.t[j].used && RH.t[j].on);
    no_mag_h = k->h;
    g_log[0] = 0;
    rh_track(20016);
    CHECK(rh_ent_find(RH.t, RH_TRK_N, k->h, k->unit, k->id) < 0);
    CHECK(strstr(g_log, "is ours now: off the list") != NULL);

    VirtualFree(pg, 0, MEM_RELEASE);
    printf("rockhit_glue_test: %d/%d passed\n", runs - fails, runs);
    return fails ? 1 : 0;
}
