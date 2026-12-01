// s293 farkill: host test of runtime/sora_net_farkill.h (the DLL's live key farkill + the exe ask), with fake exe exports.
// clang -O1 -g -Wall -Wextra -Iruntime runtime/test/farkill_net_test.c -o farkill_net_test.exe
#include <stdio.h>
#include <string.h>
static int g_lines;
#define LOG(...) (g_lines++, printf("    log: " __VA_ARGS__))
#define NET_FARKILL_NO_EXE
#include "../sora_net_farkill.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static int ex_on, ex_asks, ex_level;
static int fake_ask(int level) { if (!ex_on) return 0; ex_asks++, ex_level = level; return 1; }
static int ex_k = 15, ex_asks2, ex_flags;  // (ex_k: 15 = the s293 exe's count, 28 = the s300 one's)
static int fake_stats(uint64_t *out, int n) { for (int i = 0; i < n && i < ex_k; i++) out[i] = (uint64_t)i + 1; return ex_on ? (ex_k < n ? ex_k : n) : -1; }
static int fake_ask2(int level, int flags) { if (!ex_on) return 0; ex_asks2++, ex_level = level, ex_flags = flags; return 1; }

int main(void) {
    // s309: default 1 (lab s309 R1); the old default-0 path below: nothing asked, not even a bind
    CHECK(g_net_farkill == 1 && g_net_farkillpup == 1);
    g_net_farkill = 0, g_net_farkillpup = 0;
    CHECK(net_farkill_tick() == 0 && !NETFK.bound);
    // the key: only "farkill", clamped 0..2, a change = one line
    CHECK(!net_farkill_live_set("farkills", 1) && !net_farkill_live_set("killsync", 1));
    int l = g_lines;
    CHECK(net_farkill_live_set("farkill", 7) && g_net_farkill == 2 && g_lines == l + 1);
    CHECK(net_farkill_live_set("farkill", 2) && g_lines == l + 1);  // (same value: no line)
    CHECK(net_farkill_live_set("farkill", -3) && g_net_farkill == 0);
    CHECK(net_farkill_live_set("farkill", 1) && g_net_farkill == 1);
    // an old exe (no export): one line, then quiet, nothing asked
    l = g_lines;
    CHECK(net_farkill_tick() == 0 && NETFK.bound && g_lines == l + 1);
    CHECK(net_farkill_tick() == 0 && g_lines == l + 1);
    // the export there but SAVAGEWIND_LINK_FARKILL off in the exe: refused, one line after a key change
    NETFK.ask = fake_ask, NETFK.stats = fake_stats, ex_on = 0;
    net_farkill_live_set("farkill", 2);
    l = g_lines;
    CHECK(net_farkill_tick() == 0 && NETFK.refused == 1 && g_lines == l + 1);
    CHECK(net_farkill_tick() == 0 && NETFK.refused == 2 && g_lines == l + 1);
    // on: every tick asks with the key's level
    ex_on = 1;
    CHECK(net_farkill_tick() == 1 && ex_asks == 1 && ex_level == 2 && NETFK.asks == 1);
    CHECK(net_farkill_tick() == 1 && ex_asks == 2);
    // off again: no more asks (the exe lapses after 60 frames by itself)
    net_farkill_live_set("farkill", 0);
    CHECK(net_farkill_tick() == 0 && ex_asks == 2);
    // diag: a line with the exe's counters, and with an exe whose switch is off
    l = g_lines;
    net_farkill_diag();
    CHECK(g_lines == l + 1);
    ex_on = 0;
    net_farkill_diag();
    CHECK(g_lines == l + 2);
    // ---- s300 farkillpup ----
    CHECK(g_net_farkillpup == 0);  // (set to 0 at the top: s309 default is 1)
    l = g_lines;
    CHECK(net_farkill_live_set("farkillpup", 5) && g_net_farkillpup == 1 && g_lines == l + 1);
    CHECK(net_farkill_live_set("farkillpup", 1) && g_lines == l + 1);  // (same: no line)
    // farkill 0: nothing asked at all, pup or not
    ex_on = 1;
    int a0 = ex_asks;
    CHECK(net_farkill_tick() == 0 && ex_asks == a0 && ex_asks2 == 0);
    // farkill on + pup on + an exe without ask2 (s293): one line, then the old call exactly
    net_farkill_live_set("farkill", 1);
    l = g_lines;
    CHECK(net_farkill_tick() == 1 && ex_asks == a0 + 1 && ex_asks2 == 0 && ex_level == 1 && g_lines == l + 1);
    CHECK(net_farkill_tick() == 1 && ex_asks == a0 + 2 && g_lines == l + 1);
    // the s300 exe: ask2(level, 1), not the old call
    NETFK.ask2 = fake_ask2;
    CHECK(net_farkill_tick() == 1 && ex_asks == a0 + 2 && ex_asks2 == 1 && ex_flags == 1 && ex_level == 1 && NETFK.pup_asks == 1);
    // farkillpup 0: back to exactly the old call (ask, never ask2)
    net_farkill_live_set("farkillpup", 0);
    CHECK(net_farkill_tick() == 1 && ex_asks == a0 + 3 && ex_asks2 == 1);
    // the exe refuses (SAVAGEWIND_LINK_FARKILL off) through ask2 too
    net_farkill_live_set("farkillpup", 1);
    ex_on = 0;
    CHECK(net_farkill_tick() == 0);
    ex_on = 1;
    // diag: an s293 exe (15 values) + pup on = 2 lines (the old one + "no counters"); an s300 exe (28) = 2 lines (old + pup)
    l = g_lines;
    net_farkill_diag();
    CHECK(g_lines == l + 2);
    ex_k = 28;
    net_farkill_diag();
    CHECK(g_lines == l + 4);
    net_farkill_live_set("farkillpup", 0);
    l = g_lines;
    ex_k = 15;
    net_farkill_diag();
    CHECK(g_lines == l + 1);  // (pup off + an old exe: the old line only)
    printf("farkill_net_test: %d checks, %d failures\n", runs, fails);
    return fails != 0;
}
