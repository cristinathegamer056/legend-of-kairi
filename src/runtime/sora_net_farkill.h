// sora_net_farkill.h (s293 farkill, queue 1a1): the DLL half of the exe's far-owner kill (runtime/linkpos_farkill.h +
// linkpos_farkill_block.inc). Included by sora_net_kills.h's glue part (NET_KILLS_GLUE), so sora_net.h's key list and tick stay as they are.
//   live key `set farkill 0|1|2` (default 0 = nothing asked: the exe does exactly what it did before): 1 = every net tick ask the exe
//   (linkpos_farkill_ask) to put a friend's queued kill into an enemy here that gets no damage call while its AI runs; 2 = the same + the
//   exe's line per watched enemy (why it waits / is forced). The exe also needs its start-time switch SAVAGEWIND_LINK_FARKILL=1 (a lab
//   switch: never in kairi_env.txt); an exe without it, or an older exe without the export = one log line, nothing done.
// The exe stops on its own EXE_ASK_FRESH (60) game frames after the last ask (a stopped or swapped DLL = off).
// (s300) live key `set farkillpup 0|1` (default 0 = the very same ask as before): with farkill on, the "puppet kill" too
//   (linkpos_farkill_ask2(level, 1)): an enemy here the game does not calc at all (a far esync puppet: no AI, no damage call) gets the
//   force, then its own die once the enemy list has it dead (runtime/linkpos_farkill.h). Needs the s300 exe (else one line, as before).
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

static int g_net_farkill = 1;  // live `set farkill` (s309: default 1, two-copy lab s309 R1 PASS: far puppet kill reached + 1 EV died per hid; was 0)
static int g_net_farkillpup = 1;  // (s300) live `set farkillpup` (s309: default 1, same lab; was 0)

static struct {
    bool bound, said_off;
    int (*ask)(int level);             // linkpos_farkill_ask (exe, s293): 1 = asked, 0 = SAVAGEWIND_LINK_FARKILL off there
    int (*stats)(uint64_t *out, int n);  // linkpos_farkill_stats
    int (*ask2)(int level, int flags);   // (s300) linkpos_farkill_ask2; NULL = an older exe
    bool said_nopup;
    uint32_t asks, refused, pup_asks;
} NETFK;

static void net_farkill_bind(void) {
    if (NETFK.bound) return;
    NETFK.bound = true;
#if !defined(NET_FARKILL_NO_EXE) && !defined(NET_EDMG_NO_EXE)  // (host tests set the pointers themselves)
    HMODULE exe = GetModuleHandleA(NULL);
    NETFK.ask = (int (*)(int))(void *)GetProcAddress(exe, "linkpos_farkill_ask");
    NETFK.stats = (int (*)(uint64_t *, int))(void *)GetProcAddress(exe, "linkpos_farkill_stats");
    NETFK.ask2 = (int (*)(int, int))(void *)GetProcAddress(exe, "linkpos_farkill_ask2");
#endif
}

// every net tick (sora_net_kills.h net_kills_tick, before its killsync gate): -> 1 = asked this tick
static int net_farkill_tick(void) {
    if (!g_net_farkill) return 0;
    net_farkill_bind();
    if (!NETFK.ask) {
        if (!NETFK.said_off) NETFK.said_off = true, LOG("[net] farkill: this exe has no linkpos_farkill_ask (install the s293 exe): nothing done\n");
        return 0;
    }
    bool pup = g_net_farkillpup && NETFK.ask2;
    if (g_net_farkillpup && !NETFK.ask2 && !NETFK.said_nopup)
        NETFK.said_nopup = true, LOG("[net] farkillpup: this exe has no linkpos_farkill_ask2 (install the s300 exe): no puppet kill, farkill as before\n");
    if (!(pup ? NETFK.ask2(g_net_farkill, 1) : NETFK.ask(g_net_farkill))) {  // (s300: farkillpup 0 = exactly the old call)
        NETFK.refused++;
        if (!NETFK.said_off) NETFK.said_off = true, LOG("[net] farkill: the exe has SAVAGEWIND_LINK_FARKILL off (a start-time switch): nothing done\n");
        return 0;
    }
    NETFK.asks++;
    if (pup) NETFK.pup_asks++;
    return 1;
}

// live keys: true = handled
static bool net_farkill_live_set(const char *key, int v) {
    if (!strcmp(key, "farkillpup")) {  // (s300)
        int c = v ? 1 : 0;
        if (g_net_farkillpup == c) return true;
        g_net_farkillpup = c, NETFK.said_nopup = false;
        LOG("[net] farkillpup %d: %s\n", c, c ? "with farkill on, an enemy here the game does not calc at all (a far puppet) is forced, then its own die once our enemy list has it dead"
            : "off (farkill as before: such a kill waits until we come near)");
        return true;
    }
    if (strcmp(key, "farkill")) return false;
    int c = v < 0 ? 0 : v > 2 ? 2 : v;
    if (g_net_farkill == c) return true;
    g_net_farkill = c, NETFK.said_off = false;
    LOG("[net] farkill %d: %s\n", c, c ? "a friend's kill queued on an enemy here that gets no damage call while its AI runs is put in by the exe (SAVAGEWIND_LINK_FARKILL=1)"
        : "off (as before: such a kill waits until we come near)");
    return true;
}

static void net_farkill_diag(void) {
    if (!g_net_farkill && !NETFK.asks) return;
    uint64_t v[32] = {0};
    int n = NETFK.stats ? NETFK.stats(v, 32) : -1;
    if (n < 7) {
        LOG("[net] farkill %d: asks %u, refused %u; exe stats %s\n", g_net_farkill, NETFK.asks, NETFK.refused, NETFK.stats ? "off (SAVAGEWIND_LINK_FARKILL)" : "none (old exe)");
        return;
    }
    LOG("[net] farkill %d: asks %u, refused %u; exe: watched %llu, forced %llu (rode %llu, life 0 %llu), gave up %llu, table full %llu, watching %llu; "
        "first reasons: dead %llu, not awake %llu, game's call came %llu, no AI hook %llu, AI off %llu\n", g_net_farkill, NETFK.asks, NETFK.refused,
        (unsigned long long)v[0], (unsigned long long)v[1], (unsigned long long)v[2], (unsigned long long)v[3], (unsigned long long)v[4],
        (unsigned long long)v[5], (unsigned long long)v[6], n > 9 ? (unsigned long long)v[9] : 0ull, n > 10 ? (unsigned long long)v[10] : 0ull,
        n > 11 ? (unsigned long long)v[11] : 0ull, n > 12 ? (unsigned long long)v[12] : 0ull, n > 13 ? (unsigned long long)v[13] : 0ull);
    if (n >= 28 && (g_net_farkillpup || NETFK.pup_asks))  // (s300 exe: 7 + 9 reasons, then die added / called / refused / full / waiting + 7 die reasons)
        LOG("[net] farkillpup %d: pup asks %u; exe: puppet kills %llu; dies queued %llu, called %llu, refused %llu, table full %llu, waiting %llu; "
            "ended: game's own die %llu, alive again %llu, its AI ran %llu, gone %llu, too late %llu\n", g_net_farkillpup, NETFK.pup_asks,
            (unsigned long long)v[15], (unsigned long long)v[16], (unsigned long long)v[17], (unsigned long long)v[18], (unsigned long long)v[19],
            (unsigned long long)v[20], (unsigned long long)v[24], (unsigned long long)v[25], (unsigned long long)v[26], (unsigned long long)v[23],
            (unsigned long long)v[27]);
    else if (g_net_farkillpup)
        LOG("[net] farkillpup %d: this exe has no puppet kill counters (needs the s300 exe)\n", g_net_farkillpup);
}
