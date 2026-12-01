// sora_dbgcoop_core.h (s293 dbgcoop): the KH2 pause menu Debug page's "Co-op Tests" rows, the pure half. No game calls:
// host-tested by runtime/test/dbgcoop_test.c (and the page through camp_test.c). The game half is sora_dbgcoop.h.
//
// User (s293): release installs and the Steam Deck have NO live file (play60/live_test.txt is dev only), so the keys waiting
// for the combined lab must be switchable in game. The rows sit after the Debug page's own rows (backend rows
// CP_DB_BASE_ROWS.., shown in this table's order; R1 on the Debug page jumps to them, L1 back to the top; the title reads
// "Co-op Tests" while the cursor is there):
//   status rows (read-only, A = read again): Room, Friends, Ping, Packet loss, Same release, Encrypted
//   toggles / a value list: each row calls the SAME handler the live file's "set <key> <v>" line runs (sora_dbgcoop.h
//     dbc_key_set_: sora_duel.h du_live_key, then sora_net.h net_live_set, the order of sora.c's live chain), and shows the
//     global that handler wrote. SESSION ONLY: nothing goes to the save, the sidecar, the ini or the env: a hot reload or a
//     restart = the keys' own defaults again (all OFF today).
//   actions (A, then close the menu: they run on the next unpaused world frame): Warp to Friend, three lab spots, Blood Moon.
// SORA_COOPDBG: 1 = the rows are built. 0 (= -DSORA_NO_COOPDBG, or a build with no multiplayer at all: -DSORA_NO_UDPNET
// without Melty, the single-player package) = the Debug page is exactly the old 20 rows.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#if !defined(SORA_NO_COOPDBG) && (!defined(SORA_NO_UDPNET) || defined(SORA_MELTY) || defined(SORA_MELTY_FAKE))
#define SORA_COOPDBG 1
#else
#define SORA_COOPDBG 0
#endif

enum { DBC_K_STATUS, DBC_K_TOGGLE, DBC_K_LIST, DBC_K_FRIEND, DBC_K_ACTION };
// status rows' ids (DbcRow.id for DBC_K_STATUS)
enum { DBC_S_ROOM, DBC_S_FRIENDS, DBC_S_PING, DBC_S_LOSS, DBC_S_RELEASE, DBC_S_CRYPT };
// action rows' ids (DbcRow.id for DBC_K_ACTION; the spots are DBC_SPOT[id - DBC_A_SPOT0])
enum { DBC_A_SPOT0 = 0, DBC_A_SPOT_N = 3, DBC_A_BLOODMOON = 3 };
// the room kind (the Room row's value)
enum { DBC_ROOM_OFF, DBC_ROOM_UDP, DBC_ROOM_MELTY, DBC_ROOM_PARKED };
#define DBC_FRIENDS 4      // friend slots the page can name (>= NET_MAX_PEERS: 3 on Windows, 1 on the Deck)
#define DBC_FNAME 12       // a friend's name as the page keeps it (the value column shows the first 9 chars)
#define DBC_VAL_CHARS 9    // the value column is as wide as "L+Triangle" (sora_camp_dbg.h: GUESS that 9 fit)

// name (<= 23 chars, the row text), help (<= 23 chars: CsDesc.text without dbgtext), key (toggles / the list), kind, values, id
typedef struct { const char *name, *help, *key; uint8_t kind, nvals, id; } DbcRow;
static const DbcRow DBC_ROWS[] = {
    {"Room", "R1: here, L1: to top", NULL, DBC_K_STATUS, 0, DBC_S_ROOM},
    {"Friends", "Friends in the room now", NULL, DBC_K_STATUS, 0, DBC_S_FRIENDS},
    {"Ping", "Round trip; A: read", NULL, DBC_K_STATUS, 0, DBC_S_PING},
    {"Packet loss", "His SNAPs lost; A: read", NULL, DBC_K_STATUS, 0, DBC_S_LOSS},
    {"Same release", "Friends on your release", NULL, DBC_K_STATUS, 0, DBC_S_RELEASE},
    {"Encrypted", "Room traffic sealed", NULL, DBC_K_STATUS, 0, DBC_S_CRYPT},
    {"Slam outside duels", "Magnesis slam hits him", "magslamfree", DBC_K_TOGGLE, 2, 0},
    {"Slam launch guard", "No push into ragdoll", "magslamguard", DBC_K_TOGGLE, 2, 0},
    {"Friend's crate flies", "His Magnesis crate here", "netmagbrk", DBC_K_TOGGLE, 2, 0},
    {"Horse mane", "His horse mane + shoes", "nethorsemane", DBC_K_TOGGLE, 2, 0},
    {"Room keepalive", "Title screen keeps room", "netkeepalive", DBC_K_TOGGLE, 2, 0},
    {"Loot catch-up", "Keep drops missed away", "netlootcatch", DBC_K_TOGGLE, 2, 0},
    {"Lift stop fix", "Off / Lifts / All objs", "netbodyeps", DBC_K_LIST, 3, 0},
    {"Friend's Magnesis beam", "His beam to his object", "netmagfx", DBC_K_TOGGLE, 2, 0},  // (b292-magfx, merged s293)
    {"Warp to Friend", "L/R who; A, close menu", NULL, DBC_K_FRIEND, 0, 0},
    {"Warp: Iron crate", "Slam lab: A, close menu", NULL, DBC_K_ACTION, 0, DBC_A_SPOT0 + 0},
    {"Warp: Iron rock", "Slam lab: A, close menu", NULL, DBC_K_ACTION, 0, DBC_A_SPOT0 + 1},
    {"Warp: Shrine lift", "Dungeon027: A, close", NULL, DBC_K_ACTION, 0, DBC_A_SPOT0 + 2},
    {"Blood Moon now", "BotW's own: A, close", NULL, DBC_K_ACTION, 0, DBC_A_BLOODMOON},
};
#if SORA_COOPDBG
#define DBC_N ((int)(sizeof DBC_ROWS / sizeof DBC_ROWS[0]))
#else
#define DBC_N 0
#endif
_Static_assert(sizeof DBC_ROWS / sizeof DBC_ROWS[0] < 40, "the co-op group stays a short list");

// the lab spots: MainField coordinates copied from the lab logs (a MEASURED y each: never a guessed-y goto), deg = the arrival's
// WarpDLC_DestDegree when BotW's warp takes it (far)
typedef struct { const char *what; float pos[3], deg; const char *src; } DbcSpot;
static const DbcSpot DBC_SPOT[DBC_A_SPOT_N] = {
    // goto placed here (ray hit 172.04 + 0.1), then "our Magnesis holds Obj_BreakBoxIron 0xa888e8d3" (l. 5462) from this spot
    {"iron crate (Obj_BreakBoxIron, s292 slam lab)", {-713.00f, 172.14f, 1538.00f}, 0.0f,
     "sb/s264/trial/room/logs/copy2_s292g.log:4835 [goto] DONE ... placed at -713.00 172.14 1538.00"},
    // goto placed here (ray hit 171.79 + 0.1), 3.2 m from FldObj_PushRockIron_A_M_01 0x73d193e2 (l. 5687: at -701.28 173.07 1555.20)
    {"iron rock (FldObj_PushRockIron_A_M_01, s292 slam lab)", {-703.00f, 171.89f, 1552.00f}, 0.0f,
     "sb/s264/trial/room/logs/copy2_s292g.log:2849 [goto] DONE ... placed at -703.00 171.89 1552.00"},
    // warpto -1563.20 186.70 1310.00 (90 deg, l. 9400), then the floor ray there hit y 186.686 (0 below the feet)
    {"shrine Dungeon027 entrance lift (s293 elev lab)", {-1563.20f, 186.69f, 1310.00f}, 90.0f,
     "sb/s264/trial/room/logs/pc_s292b.log:9531 [sora] floor ray at -1563.200 186.686 1310.000: hit y 186.686"},
};

// Warp to Friend / a spot: within DBC_NEAR_M the live goto's own hold (sora.c goto_start: held 4 m above, placed where the ground
// ray hits), farther = BotW's own warp (sora_warp.h: live "warpfriend <slot>" / "warpto x y z deg"), because a far dev goto can
// hang on the load (s192, s288). GUESS: 150 m is still inside the loaded area (s292g's 143 m goto placed in 1.1 s).
#define DBC_NEAR_M 150.0f
#define DBC_BEHIND_M 2.0f   // Warp to Friend (near): this far behind him (his facing), at HIS y; the goto ray finds the ground there
#define DBC_FRESH_MS 2000   // his newest SNAP no older than this, else no warp (no fresh position)
enum { DBC_GO_GOTO = 1, DBC_GO_WARP = 2 };
static inline int dbc_route(float dist_m) { return dist_m <= DBC_NEAR_M ? DBC_GO_GOTO : DBC_GO_WARP; }
// the spot DBC_BEHIND_M behind a body at feet / yaw (facing = (sin yaw, cos yaw) in x, z: sora_net_proto.h net_to_local), y = his
static inline void dbc_behind(const float feet[3], float yaw, float d, float out[3]) {
    out[0] = feet[0] - sinf(yaw) * d, out[1] = feet[1], out[2] = feet[2] - cosf(yaw) * d;
}
static inline float dbc_dist(const float a[3], const float b[3]) {
    float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return sqrtf(x * x + y * y + z * z);
}

// Packet loss of one friend's SNAPs (GUESS-level estimate, no new packet): his SNAP seq (NetPeer.last_seq) counts every
// SNAP he sent, his HELLO / BYE in between too (one HELLO per 5 s at 20 SNAPs a second: about +1 % here, never less);
// fresh = SNAPs we took (st.snap - st.stale). Over a window of win_ms: loss = 1 - fresh / sent, in permille.
// -1 = not known (the first window; he sent fewer than 20 in it: loading / gone; or more than win_ms / 10: his copy restarted
// and counts anew). join = his slot's joined_ms (a new friend in the slot starts a new window).
typedef struct { bool have; uint16_t seq0; uint32_t fresh0; uint64_t t0, join; int last; } DbcLoss;
#define DBC_LOSS_WIN_MS 5000
static inline int dbc_loss_step(DbcLoss *L, uint64_t join, uint16_t seq, uint32_t fresh, uint64_t now, uint32_t win_ms) {
    if (!L->have || L->join != join) {
        L->have = true, L->join = join, L->seq0 = seq, L->fresh0 = fresh, L->t0 = now, L->last = -1;
        return -1;
    }
    if (now - L->t0 < win_ms) return L->last;
    uint32_t sent = (uint16_t)(seq - L->seq0), got = fresh - L->fresh0;
    if (sent > win_ms / 10u) L->last = -1;  // (more than 2x the 20 Hz SNAPs: his copy restarted, its seq began again: a new window)
    else if (sent < 20) L->last = -1;       // (loading / gone: no rate to tell)
    else L->last = got >= sent ? 0 : (int)((sent - got) * 1000u / sent);
    L->seq0 = seq, L->fresh0 = fresh, L->t0 = now;
    return L->last;
}

// a row's value as the page shows it (<= DBC_VAL_CHARS chars). fmask = the Friends row's value (bit k = slot k live),
// names = the friends' names (Warp to Friend)
static inline void dbc_value_txt(char *b, int n, int i, int v, const char (*names)[DBC_FNAME]) {
    if (!b || n <= 0) return;
    b[0] = 0;
    if (i < 0 || i >= (int)(sizeof DBC_ROWS / sizeof DBC_ROWS[0])) { snprintf(b, (size_t)n, "?"); return; }
    const DbcRow *r = &DBC_ROWS[i];
    if (r->kind == DBC_K_TOGGLE) { snprintf(b, (size_t)n, "%s", v < 0 ? "--" : v ? "On" : "Off"); return; }
    if (r->kind == DBC_K_LIST) {
        static const char *const T[3] = {"Off", "Lifts", "All"};  // (netbodyeps: NBE_OFF / NBE_MOVERS / NBE_ALL)
        snprintf(b, (size_t)n, "%s", v < 0 || v > 2 ? "--" : T[v]);
        return;
    }
    if (r->kind == DBC_K_ACTION) { snprintf(b, (size_t)n, "%s", v > 0 ? "On close" : "Go"); return; }  // (1 = waiting for the menu to close)
    if (r->kind == DBC_K_FRIEND) {
        if (v < 0 || v >= DBC_FRIENDS || !names || !names[v][0]) snprintf(b, (size_t)n, "None");
        else snprintf(b, (size_t)(n < DBC_VAL_CHARS + 1 ? n : DBC_VAL_CHARS + 1), "%s", names[v]);
        return;
    }
    switch (r->id) {
    case DBC_S_ROOM: snprintf(b, (size_t)n, "%s", v == DBC_ROOM_UDP ? "UDP" : v == DBC_ROOM_MELTY ? "Melty" : v == DBC_ROOM_PARKED ? "Parked" : "Off"); break;
    case DBC_S_FRIENDS: {
        int c = 0;
        for (int k = 0; k < DBC_FRIENDS; k++) c += (v >> k) & 1;
        if (v < 0 || !c) snprintf(b, (size_t)n, "None"); else snprintf(b, (size_t)n, "%d", c);
        break;
    }
    case DBC_S_PING: if (v < 0) snprintf(b, (size_t)n, "--"); else snprintf(b, (size_t)n, "%d ms", v > 9999 ? 9999 : v); break;
    case DBC_S_LOSS: if (v < 0) snprintf(b, (size_t)n, "--"); else snprintf(b, (size_t)n, "%d.%d%%", (v > 1000 ? 1000 : v) / 10, (v > 1000 ? 1000 : v) % 10); break;
    case DBC_S_RELEASE: snprintf(b, (size_t)n, "%s", v < 0 ? "--" : v ? "Yes" : "No"); break;
    case DBC_S_CRYPT: snprintf(b, (size_t)n, "%s", v < 0 ? "--" : v ? "Yes" : "No"); break;  // (-1: Melty / no friend / no UDP room)
    default: snprintf(b, (size_t)n, "?");
    }
}

// the Warp to Friend row: the next live slot from cur in direction d (+1 / -1), clamped (-1 = none that way); d 0 = cur if
// still live, else the first live one, else -1
static inline int dbc_friend_step(int cur, int fmask, int d) {
    if (fmask <= 0) return -1;
    if (!d) {
        if (cur >= 0 && cur < DBC_FRIENDS && ((fmask >> cur) & 1)) return cur;
        for (int k = 0; k < DBC_FRIENDS; k++) if ((fmask >> k) & 1) return k;
        return -1;
    }
    for (int k = cur + d; k >= 0 && k < DBC_FRIENDS; k += d) if ((fmask >> k) & 1) return k;
    return -1;
}
// the index of the status row with this id (the page / the glue look the Friends row up by id); -1 = none
static inline int dbc_row_of_status(int id) {
    for (int i = 0; i < (int)(sizeof DBC_ROWS / sizeof DBC_ROWS[0]); i++) if (DBC_ROWS[i].kind == DBC_K_STATUS && DBC_ROWS[i].id == id) return i;
    return -1;
}
// a row's value aggregated over the friends: 1 if every known one says 1, 0 if any says 0, -1 when none is known
static inline int dbc_all_of(const int *v, int n) {
    int known = 0;
    for (int i = 0; i < n; i++) {
        if (v[i] == 0) return 0;
        if (v[i] > 0) known++;
    }
    return known ? 1 : -1;
}
