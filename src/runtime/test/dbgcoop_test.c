// dbgcoop_test.c (s293 dbgcoop): the pure half of the Debug page's Co-op Tests rows (sora_dbgcoop_core.h). The page itself is
// driven by camp_test.c test_dbg_coop_rows.
// clang -O1 -g -Wall -Iruntime runtime/test/dbgcoop_test.c -o dbgcoop_test.exe && ./dbgcoop_test.exe
#include "sora_dbgcoop_core.h"
#include <stdio.h>
#include <string.h>

static int g_fail, g_n;
#define CHECK(c) do { g_n++; if (!(c)) { g_fail++; printf("  check failed: %s (line %d)\n", #c, __LINE__); } } while (0)

static int row_(const char *key_or_name) {
    for (int i = 0; i < (int)(sizeof DBC_ROWS / sizeof DBC_ROWS[0]); i++)
        if ((DBC_ROWS[i].key && !strcmp(DBC_ROWS[i].key, key_or_name)) || !strcmp(DBC_ROWS[i].name, key_or_name)) return i;
    return -1;
}
static const char *txt_(int i, int v, const char (*names)[DBC_FNAME]) {
    static char b[32];
    dbc_value_txt(b, sizeof b, i, v, names);
    return b;
}

static void test_table(void) {
    CHECK(SORA_COOPDBG == 1 && DBC_N == (int)(sizeof DBC_ROWS / sizeof DBC_ROWS[0]));
    // the brief's keys, each once, a toggle (netbodyeps: the 0/1/2 list); every switch's default is its key's own (the glue reads it)
    static const char *const K[] = {"magslamfree", "magslamguard", "netmagbrk", "nethorsemane", "netkeepalive", "netlootcatch", "netmagfx"};
    for (int k = 0; k < 7; k++) { int i = row_(K[k]); CHECK(i >= 0 && DBC_ROWS[i].kind == DBC_K_TOGGLE && DBC_ROWS[i].nvals == 2); }
    int be = row_("netbodyeps");
    CHECK(be >= 0 && DBC_ROWS[be].kind == DBC_K_LIST && DBC_ROWS[be].nvals == 3);
    static const char *const S[] = {"Room", "Friends", "Ping", "Packet loss", "Same release", "Encrypted"};
    for (int k = 0; k < 6; k++) { int i = row_(S[k]); CHECK(i >= 0 && DBC_ROWS[i].kind == DBC_K_STATUS); }
    CHECK(dbc_row_of_status(DBC_S_FRIENDS) == row_("Friends") && dbc_row_of_status(DBC_S_CRYPT) == row_("Encrypted"));
    CHECK(row_("Warp to Friend") >= 0 && DBC_ROWS[row_("Warp to Friend")].kind == DBC_K_FRIEND);
    int n_spot = 0, n_bm = 0;
    for (int i = 0; i < DBC_N; i++) {
        const DbcRow *r = &DBC_ROWS[i];
        CHECK(strlen(r->name) <= 23 && strlen(r->help) <= 23);  // (CsDesc.text: 23 chars + the end)
        CHECK((r->key != NULL) == (r->kind == DBC_K_TOGGLE || r->kind == DBC_K_LIST));
        CHECK(!r->key || strlen(r->key) < 16);  // (live keys: "set %15s %d")
        if (r->kind == DBC_K_ACTION) {
            if (r->id == DBC_A_BLOODMOON) n_bm++;
            else { CHECK(r->id < DBC_A_SPOT0 + DBC_A_SPOT_N); n_spot++; }
        }
        for (int j = 0; j < i; j++) CHECK(strcmp(DBC_ROWS[j].name, r->name));
    }
    CHECK(n_spot == DBC_A_SPOT_N && n_bm == 1);
}

static void test_spots(void) {
    // copied from the lab logs (each a MEASURED y: the goto's ray hit + 0.1 / the floor ray's hit)
    CHECK(DBC_SPOT[0].pos[0] == -713.00f && DBC_SPOT[0].pos[1] == 172.14f && DBC_SPOT[0].pos[2] == 1538.00f);
    CHECK(DBC_SPOT[1].pos[0] == -703.00f && DBC_SPOT[1].pos[1] == 171.89f && DBC_SPOT[1].pos[2] == 1552.00f);
    CHECK(DBC_SPOT[2].pos[0] == -1563.20f && DBC_SPOT[2].pos[1] == 186.69f && DBC_SPOT[2].pos[2] == 1310.00f && DBC_SPOT[2].deg == 90.0f);
    for (int k = 0; k < DBC_A_SPOT_N; k++) CHECK(DBC_SPOT[k].src && strstr(DBC_SPOT[k].src, ".log:"));
}

static void test_values(void) {
    const char names[DBC_FRIENDS][DBC_FNAME] = {"Ann", "", "Bobby12345a", ""};
    int mf = row_("magslamfree"), be = row_("netbodyeps"), wf = row_("Warp to Friend");
    CHECK(!strcmp(txt_(mf, 0, NULL), "Off") && !strcmp(txt_(mf, 1, NULL), "On") && !strcmp(txt_(mf, -1, NULL), "--"));
    CHECK(!strcmp(txt_(be, 0, NULL), "Off") && !strcmp(txt_(be, 1, NULL), "Lifts") && !strcmp(txt_(be, 2, NULL), "All") && !strcmp(txt_(be, 3, NULL), "--"));
    CHECK(!strcmp(txt_(row_("Room"), DBC_ROOM_OFF, NULL), "Off") && !strcmp(txt_(row_("Room"), DBC_ROOM_UDP, NULL), "UDP"));
    CHECK(!strcmp(txt_(row_("Room"), DBC_ROOM_MELTY, NULL), "Melty") && !strcmp(txt_(row_("Room"), DBC_ROOM_PARKED, NULL), "Parked"));
    CHECK(!strcmp(txt_(row_("Friends"), 0, NULL), "None") && !strcmp(txt_(row_("Friends"), 5, NULL), "2") && !strcmp(txt_(row_("Friends"), 7, NULL), "3"));
    CHECK(!strcmp(txt_(row_("Ping"), -1, NULL), "--") && !strcmp(txt_(row_("Ping"), 42, NULL), "42 ms") && !strcmp(txt_(row_("Ping"), 123456, NULL), "9999 ms"));
    CHECK(!strcmp(txt_(row_("Packet loss"), -1, NULL), "--") && !strcmp(txt_(row_("Packet loss"), 0, NULL), "0.0%"));
    CHECK(!strcmp(txt_(row_("Packet loss"), 37, NULL), "3.7%") && !strcmp(txt_(row_("Packet loss"), 1000, NULL), "100.0%"));
    CHECK(!strcmp(txt_(row_("Same release"), -1, NULL), "--") && !strcmp(txt_(row_("Same release"), 1, NULL), "Yes") && !strcmp(txt_(row_("Same release"), 0, NULL), "No"));
    CHECK(!strcmp(txt_(row_("Encrypted"), -1, NULL), "--") && !strcmp(txt_(row_("Encrypted"), 1, NULL), "Yes") && !strcmp(txt_(row_("Encrypted"), 0, NULL), "No"));
    CHECK(!strcmp(txt_(wf, 0, names), "Ann") && !strcmp(txt_(wf, 1, names), "None") && !strcmp(txt_(wf, -1, names), "None"));
    CHECK(!strcmp(txt_(wf, 2, names), "Bobby1234"));  // (the value column: 9 chars)
    CHECK(!strcmp(txt_(row_("Blood Moon now"), 0, NULL), "Go") && !strcmp(txt_(row_("Blood Moon now"), 1, NULL), "On close"));
    for (int i = 0; i < DBC_N; i++)
        for (int v = -1; v <= 3; v++) CHECK(strlen(txt_(i, v, names)) <= DBC_VAL_CHARS || DBC_ROWS[i].id == DBC_S_LOSS);  // ("100.0%" = 6)
    char b[4];
    dbc_value_txt(b, sizeof b, row_("Room"), DBC_ROOM_PARKED, NULL); CHECK(!strcmp(b, "Par"));  // (cut, never past the buffer)
    dbc_value_txt(b, sizeof b, 999, 0, NULL); CHECK(!strcmp(b, "?"));
}

static void test_friend_step(void) {
    CHECK(dbc_friend_step(0, 0, 0) == -1 && dbc_friend_step(0, 0, 1) == -1);
    CHECK(dbc_friend_step(-1, 0x5, 0) == 0 && dbc_friend_step(1, 0x5, 0) == 0 && dbc_friend_step(2, 0x5, 0) == 2);
    CHECK(dbc_friend_step(0, 0x5, 1) == 2 && dbc_friend_step(2, 0x5, 1) == -1 && dbc_friend_step(2, 0x5, -1) == 0 && dbc_friend_step(0, 0x5, -1) == -1);
    CHECK(dbc_friend_step(0, 0x4, 0) == 2);
}

static void test_route(void) {
    float me[3] = {0, 0, 0}, near[3] = {100, 20, 100}, far[3] = {200, 0, 0};
    CHECK(dbc_route(dbc_dist(me, near)) == DBC_GO_GOTO && dbc_route(dbc_dist(me, far)) == DBC_GO_WARP);
    CHECK(dbc_route(DBC_NEAR_M) == DBC_GO_GOTO && dbc_route(DBC_NEAR_M + 0.01f) == DBC_GO_WARP);
    // behind him: facing (sin yaw, cos yaw) in x, z; his y kept (the goto's ray finds the ground there)
    float f[3] = {10, 50, 20}, o[3];
    dbc_behind(f, 0, 2, o); CHECK(fabsf(o[0] - 10) < 1e-5f && o[1] == 50 && fabsf(o[2] - 18) < 1e-5f);
    dbc_behind(f, 1.5707963f, 2, o); CHECK(fabsf(o[0] - 8) < 1e-4f && o[1] == 50 && fabsf(o[2] - 20) < 1e-4f);
    dbc_behind(f, 3.1415927f, DBC_BEHIND_M, o); CHECK(fabsf(o[2] - (20 + DBC_BEHIND_M)) < 1e-4f && fabsf(dbc_dist(f, o) - DBC_BEHIND_M) < 1e-4f);
}

static void test_loss(void) {
    DbcLoss L = {0};
    // first sample: a baseline, nothing known
    CHECK(dbc_loss_step(&L, 7, 100, 50, 1000, 5000) == -1);
    CHECK(dbc_loss_step(&L, 7, 150, 99, 3000, 5000) == -1);  // (inside the window: the last value = not known)
    // 100 sent (seq 100 -> 200), 95 taken: 5.0 %
    CHECK(dbc_loss_step(&L, 7, 200, 145, 6000, 5000) == 50);
    CHECK(dbc_loss_step(&L, 7, 210, 150, 7000, 5000) == 50);  // (kept until the next window ends)
    // all taken (or more: a HELLO in the seq): 0
    CHECK(dbc_loss_step(&L, 7, 310, 255, 11000, 5000) == 0);
    // the seq wraps at 65535
    L = (DbcLoss){0};
    dbc_loss_step(&L, 1, 65500, 0, 0, 5000);
    CHECK(dbc_loss_step(&L, 1, 64, 90, 5000, 5000) == 100);  // (100 sent, 90 taken: 10.0 %)
    // he stalls (loading): fewer than 20 sent = not known
    CHECK(dbc_loss_step(&L, 1, 70, 96, 10000, 5000) == -1);
    // his copy restarted (seq from 0 again: 65000+ "sent") = not known, a new window
    CHECK(dbc_loss_step(&L, 1, 5, 99, 15000, 5000) == -1);
    CHECK(dbc_loss_step(&L, 1, 105, 199, 20000, 5000) == 0);
    // another friend joined the slot: a new window
    CHECK(dbc_loss_step(&L, 2, 105, 199, 21000, 5000) == -1 && L.join == 2);
    // all lost
    L = (DbcLoss){0};
    dbc_loss_step(&L, 3, 0, 0, 0, 5000);
    CHECK(dbc_loss_step(&L, 3, 100, 0, 5000, 5000) == 1000);
}

static void test_all_of(void) {
    int a[3] = {1, 1, 1}, b[3] = {1, -1, 1}, c[3] = {1, 0, -1}, d[2] = {-1, -1};
    CHECK(dbc_all_of(a, 3) == 1 && dbc_all_of(b, 3) == 1 && dbc_all_of(c, 3) == 0 && dbc_all_of(d, 2) == -1 && dbc_all_of(a, 0) == -1);
}

int main(void) {
    test_table();
    test_spots();
    test_values();
    test_friend_step();
    test_route();
    test_loss();
    test_all_of();
    printf("dbgcoop_test: %d checks, %d failed\n%s\n", g_n, g_fail, g_fail ? "FAILED" : "PASS");
    return g_fail != 0;
}
