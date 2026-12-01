// host test for the glue in runtime/sora_net.h (multiplayer slice 2 Task 3 minors): the game parts are stubbed.
//   Windows: clang -O1 -g -Wall -Wextra -Iruntime runtime/test/net_glue_test.c -o build_h/net_glue_test.exe -lws2_32
//   Linux:   the same without -lws2_32
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#include "sora_win.h"  // (winsock2 + windows.h, before the socket header, as in the DLL)
#else
#include <time.h>
typedef union { long long QuadPart; } LARGE_INTEGER;
static void QueryPerformanceCounter(LARGE_INTEGER *t) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); t->QuadPart = ts.tv_sec * 1000000000LL + ts.tv_nsec; }
static unsigned long long GetTickCount64(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec * 1000ull + ts.tv_nsec / 1000000; }
#endif
#ifdef _WIN32
#define Sleep_ms(ms) Sleep(ms)
#else
#define Sleep_ms(ms) nanosleep(&(struct timespec){0, (ms) * 1000000L}, NULL)
#endif
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static char g_log[16384];
static void test_log(const char *f, ...) {
    va_list a; va_start(a, f);
    size_t n = strlen(g_log);
    vsnprintf(g_log + n, sizeof g_log - n, f, a);
    va_end(a);
}
#define LOG test_log

// ---- stubs for sora.c / sora_fx.h / sora_net_avatar.h
static uint32_t g_fx_gen[32];
static bool g_fx_live[32];
static int g_kills[32], g_nkill;
static void sora_fx_kill(int h) { g_kills[h]++, g_nkill++, g_fx_live[h] = false; }
static bool sora_fx_alive(int h) { return h >= 0 && h < 32 && g_fx_live[h]; }
static inline bool fx_mine(int h, uint32_t gen) { return h >= 0 && h < 32 && g_fx_gen[h] == gen; }
static void avatar_diag(void) {}
static void avatar_off(void) {}
static int g_slot_off[8];  // (mp4) avatar_slot_off / net_party_slot_off calls per slot
static void avatar_slot_off(int k) { g_slot_off[k]++; }
static void net_party_slot_off(int k) { (void)k; }
static void net_party_off(void) {}
static void net_party_diag(void) {}
static int g_drops;
static void av_drop_events(void);
#include "sora_net_proto.h"
// (s176) the sora.c receiver half of the fire sync, stubbed: records the calls
static struct { int n; float pos[3], r, h; bool last, burst; int who; } g_fr[32];
static int g_nfr, g_fr_ret;
static int fire_world_remote(const float c[3], bool last, bool burst, float r, float h, int who, int res[3]) {
    if (g_nfr < 32) memcpy(g_fr[g_nfr].pos, c, 12), g_fr[g_nfr].r = r, g_fr[g_nfr].h = h, g_fr[g_nfr].last = last, g_fr[g_nfr].burst = burst, g_fr[g_nfr].who = who;
    g_nfr++;
    res[0] = 2, res[1] = 3, res[2] = last ? 6 : 0;
    return g_fr_ret;
}
static void net_fill(NetSnap *s);
#define NET_EDMG_NO_EXE  // (the test sets the exe function pointers itself)
#define NET_ESYNC_NO_EXE
#define ESA_NO_EXE
#define NET_UDP_TEST_HOOKS  // (s292: g_nudp_raw = the old unframed packets, so these socket tests stay as they were)
#include "sora_net.h"
// (s289 nopause: sora_nopause.h is the sora.c part of the DLL: here the world never runs behind a menu, as with the key 0)
static bool np_frame(uint64_t now, float feet[3]) { (void)now, (void)feet; return false; }
static bool np_live_set(const char *key, int v) { (void)key, (void)v; return false; }
static void net_fill(NetSnap *s) { (void)s; }
static void av_drop_events(void) {  // (as sora_net_avatar.h)
    g_drops++;
    for (int k = 0; k < NET_MAX_PEERS; k++) net_slot_drop(k);
}

static NetSnap snap_ev(uint16_t seq, int nev, int first_ev_seq) {
    NetSnap s;
    memset(&s, 0, sizeof s);
    s.player = 9, s.seq = seq, s.nev = (uint8_t)nev;
    for (int i = 0; i < nev; i++) s.ev[i].seq = (uint8_t)(first_ev_seq + i), s.ev[i].kind = 0, s.ev[i].id = 5;
    return s;
}

static void test_inq_64(void) {
    memset(&NET, 0, sizeof NET), NET.inited = true;
    peer_reset(&NETP(0), 0);
    CHECK(sizeof NET.slot[0].inq / sizeof NET.slot[0].inq[0] == 64);
    // 60 events arrive in bursts of 4 in 15 SNAPs: none lost
    for (int k = 0; k < 15; k++) {
        NetSnap s = snap_ev((uint16_t)(10 + k), 4, 4 * k);
        peer_on_snap(&NETP(0), &s, 100 + k * 50);
        net_take_snap_events(0, &s, 100 + k * 50);
    }
    CHECK(NET.slot[0].ninq == 60 && NET.st.lost_in == 0 && NET.st.ev_fresh == 60);
    CHECK(NET.slot[0].inq[0].ev.seq == 0 && NET.slot[0].inq[59].ev.seq == 59);
    // 8 more: the oldest 4 give way at 64
    for (int k = 15; k < 17; k++) {
        NetSnap s = snap_ev((uint16_t)(10 + k), 4, 4 * k);
        peer_on_snap(&NETP(0), &s, 100 + k * 50);
        net_take_snap_events(0, &s, 100 + k * 50);
    }
    CHECK(NET.slot[0].ninq == 64 && NET.st.lost_in == 4 && NET.slot[0].inq[0].ev.seq == 4);
}


// a remote copy of event seq `ev` shows in fx slot h (what the avatar does after sora_fx_spawn)
static void show_copy(int ev, int h) {
    g_fx_gen[h]++, g_fx_live[h] = true;
    NET.slot[0].rfx[ev].h1 = h + 1, NET.slot[0].rfx[ev].gen = g_fx_gen[h];
}
// ---- (s166 v6) a fake exe: linkpos_edmg_take / _apply
static NetExEdmg g_fq[64];
static int g_nfq;
static int fake_take(NetExEdmg *out, int max, int size) {
    if (size != (int)sizeof *out) return -1;
    int n = g_nfq < max ? g_nfq : max;
    memcpy(out, g_fq, sizeof *out * (size_t)n), memmove(g_fq, g_fq + n, sizeof *g_fq * (size_t)(g_nfq - n)), g_nfq -= n;
    return n;
}
static int bad_take(NetExEdmg *out, int max, int size) { (void)out; (void)max; (void)size; return -1; }
static struct { uint32_t hid; int dealt, after, f54, f40, kill; } g_ap[128];
static int g_nap, g_ap_ret = 1;
static int fake_apply(uint32_t hid, int dealt, int after, int f54, int f40, int kill) {
    if (g_nap < 128) g_ap[g_nap].hid = hid, g_ap[g_nap].dealt = dealt, g_ap[g_nap].after = after, g_ap[g_nap].f54 = f54, g_ap[g_nap].f40 = f40, g_ap[g_nap].kill = kill;
    g_nap++;
    return g_ap_ret;
}
static void queue_hit(uint32_t hid, int dealt, int after, int kill) {
    NetExEdmg *e = &g_fq[g_nfq++];
    memset(e, 0, sizeof *e);
    e->hid = hid, e->dealt = dealt, e->after = after, e->kill = kill, e->f54 = 15, e->f40 = 1;
    snprintf(e->name, sizeof e->name, "Enemy_Test");
}
// (s197) kill sync's world / exe hooks: sora_world_open (1 open world, 0 not, -1 not known) and linkpos_edmg_reset
static int g_open_v = 1, g_reset_calls, g_reset_ret = 3, g_reset_kills = 2;
static int fake_open(void) { return g_open_v; }
static int fake_reset(int *kills) { g_reset_calls++; if (kills) *kills = g_reset_kills; return g_reset_ret; }

// (s168 v7) fake enemy-sync exe
static int g_es_enum, g_es_brain_last = -1, g_es_brain_n, g_es_apply_n, g_es_sens_n;
static int es_enum(uint32_t *h, int max) { g_es_enum++; h[0] = 0x77, h[1] = 0; h[2] = 0x88; return 3; }
static int es_read(uint32_t hid, EsState *o) { memset(o, 0, sizeof *o); o->hid = hid, o->pos[0] = hid == 0x77 ? 3.0f : 70.0f, o->anim_hash[0] = 0xABCD; return 1; }
static void es_pup(uint32_t hid, const EsState *t, int snap) { g_es_apply_n++; }
static void es_brn(uint32_t hid, int on) { g_es_brain_last = on, g_es_brain_n++; }
static int es_evs(EsEvent *o, int max) { return 0; }
static void es_sns(uint32_t hid, int on, uint32_t name, const uint32_t *p) { g_es_sens_n++; }
static void reset_all(void) {
    g_net_dns = 0;  // (s310: the compiled default is 1; the pin tests below are the key-off path, test_netdns_glue turns it on)
    memset(&NET, 0, sizeof NET), NET.inited = true;
    memset(&NETES, 0, sizeof NETES), NETES.bound = true;
    NETES.c.io = (EsIface){es_enum, es_read, es_pup, es_brn, es_evs, es_sns};
    g_net_esync = g_net_esynclog = false, g_es_enum = g_es_brain_n = g_es_apply_n = g_es_sens_n = 0, g_es_brain_last = -1;
    memset(&NETED, 0, sizeof NETED), NETED.bound = true, NETED.take = fake_take, NETED.apply = fake_apply, NETED.reset = fake_reset;
    memset(&NETF, 0, sizeof NETF), g_net_fire = true, g_net_fire_en = false, g_net_fire_log = false, g_nfr = g_fr_ret = 0;
    g_nfq = g_nap = 0, g_ap_ret = 1, g_net_edmg = true, g_net_edmg_log = false;
    g_open_v = 1, g_reset_calls = 0;  // (s197)
    memset(g_fx_gen, 0, sizeof g_fx_gen), memset(g_fx_live, 0, sizeof g_fx_live), memset(g_kills, 0, sizeof g_kills);
    g_nkill = g_drops = 0, g_log[0] = 0;
    memset(&NETR, 0, sizeof NETR), g_net_react = false;  // (s194)
    g_net_eshit = g_net_esdead = false, g_net_eshitms = ES_HIT_HOLD_MS;  // (s195)
    memset(&NETK, 0, sizeof NETK), NETK.bound = true, g_net_kills_log = false;  // (s196: no hooks unless a test sets them)
    NETK.open_fn = fake_open;  // (s197 S2: the open world, as in normal play; a test about shrines / no world says so)
    g_net_kills = NET_KILLS_DEFAULT;  // (s197: the compiled default, ON, in every test, as after a DLL load; a test about killsync 0 says so)
}

static void test_rfx_seq_wrap(void) {
    reset_all();
    show_copy(7, 3);  // a long-lived fx under seq 7
    NetSnap s = snap_ev(10, 1, 7);  // 256 events later seq 7 again
    peer_on_snap(&NETP(0), &s, 100);
    net_take_snap_events(0, &s, 100);
    CHECK(g_kills[3] == 1 && !g_fx_live[3]);  // killed, not orphaned
    CHECK(NET.slot[0].rfx[7].h1 == 0 && NET.slot[0].rfx[7].born == 1);
    // a copy whose slot was reused by something else is not killed
    show_copy(9, 5), g_fx_gen[5]++;
    NetSnap s2 = snap_ev(11, 1, 9);
    peer_on_snap(&NETP(0), &s2, 150);
    net_take_snap_events(0, &s2, 150);
    CHECK(g_kills[5] == 0);
}

static void test_rfx_cap(void) {
    reset_all();
    for (int i = 0; i < 8; i++) { NET.slot[0].rfx[i].born = (uint32_t)(i + 1); show_copy(i, 10 + i); }
    NET.rfx_born = 8;
    g_fx_live[12] = false;  // (event 2) one ended on its own: does not count
    net_rfx_room();
    CHECK(g_nkill == 0 && NET.slot[0].rfx[2].h1 == 0);  // 7 live < 8: room
    show_copy(20, 25), NET.slot[0].rfx[20].born = 9;
    net_rfx_room();  // 8 live: the oldest (event 0, slot 10) gives way
    CHECK(g_nkill == 1 && g_kills[10] == 1 && NET.slot[0].rfx[0].h1 == 0);
    // never touches slots it does not own: local fx in slots 0..9 untouched (only 10..25 were remote)
    int local_kills = 0;
    for (int h = 0; h < 10; h++) local_kills += g_kills[h];
    CHECK(local_kills == 0);
    // a burst of 40 remote spawns keeps at most 8 live
    reset_all();
    int h = 0;
    for (int i = 0; i < 40; i++) {
        NET.slot[0].rfx[i].born = ++NET.rfx_born;
        net_rfx_room();
        show_copy(i, 8 + (h++ % 24));
        int live = 0;
        for (int k = 0; k < 256; k++) live += NET.slot[0].rfx[k].h1 != 0 && fx_mine(NET.slot[0].rfx[k].h1 - 1, NET.slot[0].rfx[k].gen) && g_fx_live[NET.slot[0].rfx[k].h1 - 1];
        CHECK(live <= NET_RFX_MAX);
    }
}

// (s299, review 4 L2) his shot booms' fx copies (slot bfx) count in the same NET_RFX_MAX cap, oldest of either kind goes first
static void test_rfx_cap_booms(void) {
    reset_all();
    for (int i = 0; i < 6; i++) { NET.slot[0].rfx[i].born = ++NET.rfx_born; show_copy(i, 10 + i); }
    for (int i = 0; i < 2; i++) {  // 2 boom copies (born 7, 8): 8 live
        int h = 16 + i;
        g_fx_gen[h]++, g_fx_live[h] = true;
        NET.slot[0].bfx[i].h1 = h + 1, NET.slot[0].bfx[i].gen = g_fx_gen[h], NET.slot[0].bfx[i].born = ++NET.rfx_born;
    }
    net_rfx_room();  // 8 live (6 + 2 booms): the oldest (event 0, fx slot 10) gives way
    CHECK(g_nkill == 1 && g_kills[10] == 1 && NET.slot[0].rfx[0].h1 == 0);
    // booms only: 8 boom copies + 1 more = the oldest boom goes, events untouched
    reset_all();
    for (int i = 0; i < NET_BFX_N; i++) {
        int h = 10 + i;
        g_fx_gen[h]++, g_fx_live[h] = true;
        NET.slot[0].bfx[i].h1 = h + 1, NET.slot[0].bfx[i].gen = g_fx_gen[h], NET.slot[0].bfx[i].born = ++NET.rfx_born;
    }
    net_rfx_room();
    CHECK(g_nkill == 1 && g_kills[10] == 1 && NET.slot[0].bfx[0].h1 == 0);
    // his leave kills his boom copies
    net_slot_drop(0);
    int left = 0;
    for (int i = 0; i < NET_BFX_N; i++) left += NET.slot[0].bfx[i].h1 != 0;
    CHECK(left == 0 && g_nkill == NET_BFX_N);
}

static void test_net_on_clears_fxo(void) {
    reset_all();
    NET.port = 47795;
    NET.fxo[3].on = true, NET.fxo[3].ev = 9, NET.fxo[3].rep = 2, NET.fxo[3].flags = NMV_KILL, NET.fxrr = 5;
    net_set_on(true);
    CHECK(NET.on);
    CHECK(NET.fxo[3].on == false && NET.fxo[3].rep == 0 && NET.fxrr == 0);
    net_set_on(false);
    CHECK(!NET.on);
}

// (mp2) a NET_VERSION mismatch is logged once per peer address
static void test_version_log(void) {
    reset_all();
    NET.port = 47796;
    net_set_on(true);
    CHECK(NET.on);
    NetSock tx;
    CHECK(nsock_open(&tx, 47797, false));
    uint32_t lo = 0;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    uint8_t pk[NET_PKT_MAX];
    int n = net_pack_hello(7, 1, "Old", pk, sizeof pk);
    pk[2] = NET_VERSION - 1;
    g_log[0] = 0;
    for (int i = 0; i < 3; i++) CHECK(nsock_send(&tx, lo, 47796, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 3; t++) { net_recv_all(1000); if (NET.st.recv < 3) Sleep_ms(5); }
    CHECK(NET.st.recv == 3 && NET.st.bad == 3);
    const char *a = strstr(g_log, "protocol version");
    CHECK(a && !strstr(a + 1, "protocol version"));  // 3 packets, 1 line
    char want[48];
    snprintf(want, sizeof want, "version %d, ours is %d", NET_VERSION - 1, NET_VERSION);
    CHECK(strstr(g_log, "127.0.0.1") && strstr(g_log, want));
    nsock_close(&tx);
    net_set_on(false);
}

// (mp2) Sora mode off while net is on: BYE goes out, his fx copies and queued events are dropped, the socket is closed;
// Sora back on resumes the session
static void test_sora_off_parks(void) {
    reset_all();
    NetSock rx;
    CHECK(nsock_open(&rx, 47798, false));
    NET.port = 47799;
    uint32_t lo7;
    CHECK(nsock_parse_ip("127.0.0.1", &lo7) && net_tg_add(lo7, 47798, true, 0));
    net_set_on(true);
    CHECK(NET.on);
    show_copy(4, 6);
    NET.slot[0].inq[0].ev.seq = 1, NET.slot[0].ninq = 1;
    net_sora_off();
    CHECK(!NET.on && NET.parked && !NET.sock.ok);
    CHECK(g_drops == 1 && g_kills[6] == 1 && NET.slot[0].ninq == 0 && NET.slot[0].rfx[4].h1 == 0);
    uint8_t got[NET_PKT_MAX];
    int n = 0, type = 0; uint8_t player = 0; uint16_t seq = 0; char name[NET_NAME_MAX + 1];
    for (int t = 0; t < 100 && n == 0; t++) { n = nsock_recv(&rx, got, sizeof got, NULL, NULL); if (!n) Sleep_ms(5); }
    CHECK(n > 0 && net_unpack(got, n, &type, &player, &seq, NULL, name) && type == NET_BYE);
    net_sora_off();  // (every frame while Sora is off: nothing more happens)
    CHECK(g_drops == 1);
    net_frame(NULL, 5000);  // Sora is back on
    CHECK(NET.on && !NET.parked && NET.sock.ok);
    net_set_on(false);
    nsock_close(&rx);
    // "set net 0" while parked = stays off
    net_set_on(true);
    net_sora_off();
    CHECK(NET.parked);
    net_live_set("net", 0);
    net_frame(NULL, 6000);
    CHECK(!NET.on && !NET.parked);
}

// (slice 3) anchored moves: tracked per anchor (a change resets), stats by anchor, netanchor key
static void test_anchor_moves(void) {
    reset_all();
    CHECK(g_net_anchor == 1);
    net_live_set("netanchor", 0);
    CHECK(g_net_anchor == 0);
    net_live_set("netanchor", 1);
    CHECK(g_net_anchor == 1);
    NetSnap s;
    memset(&s, 0, sizeof s);
    s.player = 9, s.seq = 1, s.nev = 1, s.ev[0].seq = 4, s.ev[0].kind = 0, s.ev[0].id = 5, s.ev[0].anchor = NANC_DONALD;
    peer_on_snap(&NETP(0), &s, 100);
    net_take_snap_events(0, &s, 100);
    CHECK(NET.st.anc_ev_in[NANC_DONALD] == 1 && NET.slot[0].inq[0].ev.anchor == NANC_DONALD);
    NetSnap m;
    memset(&m, 0, sizeof m);
    m.player = 9, m.seq = 2, m.nmv = 1, m.mv[0].ev = 4, m.mv[0].anchor = NANC_DONALD, m.mv[0].pos[2] = 1.5f;
    peer_on_snap(&NETP(0), &m, 150);
    net_take_snap_moves(0, &m, 150);
    CHECK(NET.slot[0].rfx[4].tr.n == 1 && NET.slot[0].rfx[4].tr.anc == NANC_DONALD && NET.st.anc_mv_in[NANC_DONALD] == 1);
    m.seq = 3, m.mv[0].anchor = NANC_WORLD, m.mv[0].pos[2] = 40;  // the sender dropped the anchor: world places from here
    peer_on_snap(&NETP(0), &m, 200);
    net_take_snap_moves(0, &m, 200);
    CHECK(NET.slot[0].rfx[4].tr.n == 1 && NET.slot[0].rfx[4].tr.anc == NANC_WORLD && NET.slot[0].rfx[4].tr.pos[0][2] == 40);
}


// ---- (mp4) slice 4: up to 3 peers over real loopback sockets, gossip, join / leave / full, pins, per-slot data ----
typedef struct { NetSock s; uint16_t port; uint8_t id; uint16_t seq; } Bot;
static uint32_t g_lo;
static bool bot_open(Bot *b, uint16_t port, uint8_t id) {
    memset(b, 0, sizeof *b);
    b->port = port, b->id = id, b->seq = 100;
    nsock_parse_ip("127.0.0.1", &g_lo);
    return nsock_open(&b->s, port, false);
}
static void bot_hello(Bot *b, uint16_t to, const char *name, const NetAddr *pa, int npa) {
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_hello_peers(b->id, ++b->seq, name, pa, npa, p, sizeof p);
    nsock_send(&b->s, g_lo, to, p, n);
}
static void bot_snap(Bot *b, uint16_t to, int nev, int first_ev) {
    NetSnap s = snap_ev(++b->seq, nev, first_ev);
    s.player = b->id, s.feet[0] = b->port;  // (feet x = his port: tells the slots apart)
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_snap(&s, p, sizeof p);
    nsock_send(&b->s, g_lo, to, p, n);
}
static void bot_bye(Bot *b, uint16_t to) {
    uint8_t p[NET_PKT_MAX];
    nsock_send(&b->s, g_lo, to, p, net_pack_bye(b->id, ++b->seq, p, sizeof p));
}
// waits (<= 0.5 s) for a packet of `want` type to the bot, dropping others; the HELLO's peer list into pa / npa
static bool bot_wait(Bot *b, int want, NetAddr *pa, int *npa) {
    for (int t = 0; t < 100; t++) {
        uint8_t buf[NET_PKT_MAX + 64];
        int n;
        while ((n = nsock_recv(&b->s, buf, sizeof buf, NULL, NULL)) > 0) {
            int type = 0, k = 0; uint8_t player; uint16_t seq; char name[NET_NAME_MAX + 1];
            if (net_unpack_ex(buf, n, &type, &player, &seq, NULL, name, pa, &k) && type == want) { if (npa) *npa = k; return true; }
        }
        Sleep_ms(5);
    }
    return false;
}
static int bot_drain(Bot *b, int want) {  // how many packets of `want` are waiting now
    int c = 0, n;
    uint8_t buf[NET_PKT_MAX + 64];
    Sleep_ms(30);
    while ((n = nsock_recv(&b->s, buf, sizeof buf, NULL, NULL)) > 0) {
        int type = 0; uint8_t player; uint16_t seq; char name[NET_NAME_MAX + 1];
        if (net_unpack(buf, n, &type, &player, &seq, NULL, name) && type == want) c++;
    }
    return c;
}
static const float k_feet[3] = {10, 0, 20};
// ticks at 60 ms steps until cond or 100 tries
#define TICK_UNTIL(cond) do { for (int tt = 0; tt < 100 && !(cond); tt++) { g_now += 60; net_tick(k_feet, g_now); if (!(cond)) Sleep_ms(5); } } while (0)

static void test_mesh_gossip_join_leave(void) {
#ifndef __linux__
    reset_all();
    static uint64_t g_now_s; g_now_s = 1000;
#define g_now g_now_s
    Bot B, C, D, E;
    CHECK(bot_open(&B, 47811, 21) && bot_open(&C, 47812, 22) && bot_open(&D, 47813, 23) && bot_open(&E, 47814, 24));
    NET.port = 47810;
    CHECK(net_tg_add(g_lo, 47811, true, 0));  // A pins only B
    net_set_on(true);
    CHECK(NET.on);
    NET.me = 200;
    net_name_set("Me");
    NetAddr pa[NET_HELLO_PEERS]; int npa = -1;
    // A's HELLO goes to the pin (and not to a broadcast: pinned)
    TICK_UNTIL(false);  // (100 ticks at 60 ms: ~6 s of game time, the HELLO + SNAPs go to B)
    g_now_s = 1000, NET.next_snap = 0;
    NET.next_hello = 0;
    net_tick(k_feet, g_now);
    CHECK(bot_wait(&B, NET_HELLO, pa, &npa) && npa == 0);
    // B knows C: his HELLO lists her; A joins B, learns C, HELLOs C with B in the list (gossip)
    NetAddr cl = {g_lo, 47812};
    bot_hello(&B, 47810, "Bee", &cl, 1);
    TICK_UNTIL(netslot_count(NET.slot, NET_MAX_PEERS) == 1 && net_tg_find(g_lo, 47812) >= 0);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1 && !strcmp(NETP(0).name, "Bee"));
    CHECK(net_tg_find(g_lo, 47812) >= 0 && !NET.tg[net_tg_find(g_lo, 47812)].pinned);  // learned, not pinned
    CHECK(strstr(g_log, "peer 1 joined: Bee") && strstr(g_log, "learned peer address 127.0.0.1:47812"));
    TICK_UNTIL(false);
    g_now_s = 5000, NET.next_snap = 0;
    NET.next_hello = 0;
    net_tick(k_feet, g_now);
    CHECK(bot_wait(&C, NET_HELLO, pa, &npa) && npa == 1 && pa[0].ip == g_lo && pa[0].port == 47811);
    // C answers: slot 2; the learned target is gone (the slot covers it)
    bot_hello(&C, 47810, "Sea", NULL, 0);
    TICK_UNTIL(netslot_count(NET.slot, NET_MAX_PEERS) == 2);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 2 && net_tg_find(g_lo, 47812) < 0 && !strcmp(NETP(1).name, "Sea"));
    // D joins on his own (he knows our address): slot 3. A 4th player E is refused, logged once.
    bot_hello(&D, 47810, "Dee", NULL, 0);
    TICK_UNTIL(netslot_count(NET.slot, NET_MAX_PEERS) == 3);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 3);
    g_log[0] = 0;
    bot_hello(&E, 47810, "Eee", NULL, 0), bot_hello(&E, 47810, "Eee", NULL, 0);
    bot_snap(&E, 47810, 0, 0);
    for (int i = 0; i < 20; i++) g_now += 60, net_tick(k_feet, g_now), Sleep_ms(5);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 3 && strstr(g_log, "4 players already: 127.0.0.1:47814 refused"));
    CHECK(strstr(g_log, "refused") && !strstr(strstr(g_log, "refused") + 1, "refused"));  // once per address
    // A's SNAPs go to B, C and D (not E); the HELLO list for D has B and C only
    bot_hello(&B, 47810, "Bee", NULL, 0), bot_hello(&C, 47810, "Sea", NULL, 0), bot_hello(&D, 47810, "Dee", NULL, 0);  // (all three live again: quiet > 2 s = fading, not listed)
    Sleep_ms(30);
    for (int i = 0; i < 3; i++) g_now += 60, net_tick(k_feet, g_now);
    bot_drain(&B, 0), bot_drain(&C, 0), bot_drain(&D, 0), bot_drain(&E, 0);  // (old packets out of the way)
    NET.next_hello = 0;
    net_tick(k_feet, g_now += 60);
    CHECK(bot_wait(&D, NET_HELLO, pa, &npa) && npa == 2 && pa[0].port != 47813 && pa[1].port != 47813);
    CHECK(bot_wait(&B, NET_SNAP, NULL, NULL));
    CHECK(bot_wait(&C, NET_SNAP, NULL, NULL));
    CHECK(bot_wait(&D, NET_SNAP, NULL, NULL));
    CHECK(bot_drain(&E, NET_SNAP) == 0);
    // per-peer data: B and C send the same event seqs, each slot keeps its own queue and event window
    bot_snap(&B, 47810, 5, 0), bot_snap(&C, 47810, 5, 0);
    TICK_UNTIL(NET.slot[0].ninq >= 5 && NET.slot[1].ninq >= 5);
    CHECK(NET.slot[0].ninq == 5 && NET.slot[1].ninq == 5 && NET.slot[2].ninq == 0);
    CHECK(NET.slot[0].p.ring[NET.slot[0].p.n - 1].feet[0] == 47811.0f && NET.slot[1].p.ring[NET.slot[1].p.n - 1].feet[0] == 47812.0f);
    show_copy(2, 7);  // (fx copy under B's event 2 in slot 0: leaves with him)
    NET.slot[0].rfx[2] = NET.slot[0].rfx[0];
    NET.slot[0].rfx[2].h1 = 8, NET.slot[0].rfx[2].gen = g_fx_gen[7];
    int off0 = g_slot_off[0];
    // B says BYE: only slot 0 goes (its copies killed, avatar hidden), the others stay
    bot_bye(&B, 47810);
    TICK_UNTIL(netslot_count(NET.slot, NET_MAX_PEERS) == 2);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 2 && !NET.slot[0].used && NET.slot[1].used && NET.slot[2].used);
    CHECK(g_slot_off[0] > off0 && NET.slot[0].ninq == 0 && NET.slot[0].rfx[2].h1 == 0 && NET.slot[1].ninq == 5);
    CHECK(strstr(g_log, "peer 1 \"Bee\" left (BYE)"));
    // E now takes the free slot 0
    bot_hello(&E, 47810, "Eee", NULL, 0);
    TICK_UNTIL(NET.slot[0].used);
    CHECK(NET.slot[0].used && !strcmp(NETP(0).name, "Eee") && NET.slot[0].port == 47814);
    // C and D go quiet for 10 s, E and the table go on: both time out, slot reuse
    for (int i = 0; i < 3; i++) g_now += 4000, bot_hello(&E, 47810, "Eee", NULL, 0), Sleep_ms(20), net_tick(k_feet, g_now);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1 && NET.slot[0].used && strstr(g_log, "peer 2 \"Sea\" timed out") && strstr(g_log, "peer 3 \"Dee\" timed out"));
    net_set_on(false);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 0);
    nsock_close(&B.s), nsock_close(&C.s), nsock_close(&D.s), nsock_close(&E.s);
#undef g_now
#endif
}

static void test_pins_env_and_table(void) {
#ifndef __linux__
    reset_all();
    NET.port = 47820;
    net_live_line("net peer 127.0.0.1:47821");
    net_live_line("net peer 127.0.0.1");
    CHECK(net_npins() == 2 && net_tg_find(g_lo, 47821) >= 0 && net_tg_find(g_lo, NET_PORT) >= 0);
    CHECK(net_pin_list("127.0.0.1:47822, bogus, 127.0.0.1:47823", 0) == 1);  // third pin ok, the 4th is refused, "bogus" bad
    CHECK(net_npins() == 3 && strstr(g_log, "pin list is full") && strstr(g_log, "pin \"b...\" (5 letters)") && !strstr(g_log, "bogus"));  // (s292 mpsec3 N5: masked)
    g_log[0] = 0;
    net_live_line("net peer");
    CHECK(strstr(g_log, "table: 3 pin(s)") && strstr(g_log, "127.0.0.1:47821"));
    CHECK(net_live_line("net peer 127.0.0.1:47821") && net_npins() == 3);  // the same pin again = no change
    net_live_line("net peer off");
    CHECK(net_npins() == 0 && NET.ntg == 0);
    // env pins at start
    reset_all();
    NET.inited = false;
    NET.port = 47820;
    int added = net_pin_list("127.0.0.1:47831,127.0.0.1:47832", 0);
    CHECK(added == 2 && net_npins() == 2);
    // a learned address never exceeds the target list and is forgotten after 30 s unanswered
    reset_all();
    NET.port = 47820;
    net_set_on(true);
    NET.me = 200;
    CHECK(net_tg_add(g_lo, 47840, false, 1000) && NET.ntg == 1);
    net_tick(k_feet, 1000 + 1000);
    CHECK(NET.ntg == 1);
    net_tick(k_feet, 1000 + NET_TG_LEARN_MS + 1000);
    CHECK(NET.ntg == 0);
    // a clash: a peer with OUR id and a seq outside our echo window = we re-roll
    Bot X;
    CHECK(bot_open(&X, 47841, 200));
    X.seq = (uint16_t)(NET.seq + 5000);
    bot_hello(&X, 47820, "Clash", NULL, 0);
    for (int t = 0; t < 100 && NET.me == 200; t++) net_tick(k_feet, 50000 + t * 60), Sleep_ms(5);
    CHECK(NET.me != 200 && strstr(g_log, "player id clash"));
    net_set_on(false);
    nsock_close(&X.s);
#endif
}

// (mp4 review 1) a peer's HELLO that lists OUR address: learned once at most, then remembered as our own (no HELLO ping-pong),
// and our broadcast HELLO carries no peer list
static void test_self_learn_no_storm(void) {
#ifndef __linux__
    reset_all();
    uint64_t now = 1000;
    Bot B;
    CHECK(bot_open(&B, 47821, 31));
    NET.port = 47820;
    net_set_on(true);
    NET.me = 200;
    bot_hello(&B, 47820, "Bee", NULL, 0);
    for (int i = 0; i < 20; i++) now += 60, net_tick(k_feet, now), Sleep_ms(5);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1 && net_npins() == 0);
    // the broadcast HELLO has no list even with a live peer
    uint8_t hb[NET_PKT_MAX];
    int hn = net_pack_hello_for(NULL, hb, sizeof hb);
    int type = 0, npa = -1; uint8_t pl; uint16_t sq; char nm[NET_NAME_MAX + 1]; NetAddr pa[NET_HELLO_PEERS];
    CHECK(hn > 0 && net_unpack_ex(hb, hn, &type, &pl, &sq, NULL, nm, pa, &npa) && type == NET_HELLO && npa == 0);
    int learned = 0, forced = 0;
    for (int round = 0; round < 5; round++) {
        g_log[0] = 0;
        NetAddr self = {g_lo, 47820};
        bot_hello(&B, 47820, "Bee", &self, 1);  // what an old broadcast would carry
        uint64_t before = NET.next_hello;
        now += 16; Sleep_ms(5); net_tick(k_feet, now);
        if (strstr(g_log, "learned peer address 127.0.0.1:47820")) learned++;
        if (NET.next_hello < before) forced++;
        now += 16; Sleep_ms(5); net_tick(k_feet, now);  // our own echo comes back: the target is deleted + remembered
        CHECK(net_tg_find(g_lo, 47820) < 0);
    }
    CHECK(learned <= 1);
    CHECK(net_alias_find(g_lo, 47820) >= 0);
    (void)forced;
    // net_learn may not force next_hello = now twice within a second
    NET.next_hello = now + 5000;
    NetAddr x1 = {g_lo, 47850}, x2 = {g_lo, 47851};
    NET.learn_hello_at = now;
    net_learn(&x1, g_lo, 47821, now + 100);
    CHECK(net_tg_find(g_lo, 47850) >= 0 && NET.next_hello == now + 5000);
    net_learn(&x2, g_lo, 47821, now + 1200);
    CHECK(net_tg_find(g_lo, 47851) >= 0 && NET.next_hello == now + 1200);
    net_set_on(false);
    nsock_close(&B.s);
#endif
}

// (mp4 review 2) one player reaching us from a 2nd address (127.0.0.1 pin + 127.0.0.2 = "LAN ip") is ONE slot
static SOCKET alias_sock(const char *ip, uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons(port); inet_pton(AF_INET, ip, &a.sin_addr);
    if (bind(s, (struct sockaddr *)&a, sizeof a)) printf("bind %s failed %d\n", ip, WSAGetLastError());
    return s;
}
static void alias_send(SOCKET s, uint16_t to, int player, const char *name, bool snap) {
    static uint16_t seq = 100;
    uint8_t p[NET_PKT_MAX];
    int n;
    if (snap) { NetSnap sn = snap_ev(++seq, 0, 0); sn.player = (uint8_t)player; n = net_pack_snap(&sn, p, sizeof p); }
    else n = net_pack_hello_peers((uint8_t)player, ++seq, name, NULL, 0, p, sizeof p);
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons(to); a.sin_addr.s_addr = htonl(0x7f000001);
    sendto(s, (const char *)p, n, 0, (struct sockaddr *)&a, sizeof a);
}
static void test_alias_one_slot(void) {
#ifndef __linux__
    reset_all();
    uint64_t now = 1000;
    NET.port = 47830;
    nsock_parse_ip("127.0.0.1", &g_lo);
    uint32_t lo2;
    nsock_parse_ip("127.0.0.2", &lo2);
    CHECK(net_tg_add(g_lo, 47831, true, 0));
    net_set_on(true);
    NET.me = 200;
    SOCKET s1 = alias_sock("127.0.0.1", 47831), s2 = alias_sock("127.0.0.2", 47831);
    alias_send(s1, 47830, 41, "Bee", false);
    for (int i = 0; i < 10; i++) now += 60, net_tick(k_feet, now), Sleep_ms(5);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1 && NET.slot[0].ip == g_lo);
    net_tg_add(lo2, 47831, false, now);  // (it was gossiped to us: a learned target)
    g_log[0] = 0;
    alias_send(s2, 47830, 41, "Bee", false);
    alias_send(s2, 47830, 41, NULL, true);
    for (int i = 0; i < 10; i++) now += 60, net_tick(k_feet, now), Sleep_ms(5);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1);  // not 2
    CHECK(NET.slot[0].ip == g_lo && NET.slot[0].port == 47831);  // the address was not moved
    CHECK(net_tg_find(lo2, 47831) < 0 && net_alias_find(lo2, 47831) >= 0);  // learned target dropped, remembered
    CHECK(strstr(g_log, "2nd address of peer 1") && !strstr(strstr(g_log, "2nd address") + 1, "2nd address"));
    NetAddr again = {lo2, 47831};
    net_learn(&again, g_lo, 47831, now);
    CHECK(net_tg_find(lo2, 47831) < 0);  // net_learn skips an alias
    // the same id with ANOTHER name (a random id clash) is a different player
    alias_send(alias_sock("127.0.0.3", 47832), 47830, 41, "Other", false);
    for (int i = 0; i < 10; i++) now += 60, net_tick(k_feet, now), Sleep_ms(5);
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 2);
    net_set_on(false);
    closesocket(s1), closesocket(s2);
#endif
}

// (mp4 review 3) cap 1 (the Deck) with pins: only a pinned address may take the slot; with a cap of 3 gossip still joins
static void test_pin_exclusive_cap1(void) {
    reset_all();
    nsock_parse_ip("127.0.0.1", &g_lo);
    CHECK(net_join_ok(g_lo, 47900, 1));  // no pins: discovery, anyone
    CHECK(net_tg_add(g_lo, 47901, true, 0));
    CHECK(net_join_ok(g_lo, 47901, 1) && !net_join_ok(g_lo, 47900, 1));
    CHECK(net_tg_add(g_lo, 47902, false, 0));  // learned, not pinned: still refused at cap 1
    CHECK(!net_join_ok(g_lo, 47902, 1));
    CHECK(net_join_ok(g_lo, 47900, 3) && net_join_ok(g_lo, 47902, 3));
    net_live_line("net peer off");
    CHECK(net_join_ok(g_lo, 47900, 1));
}

// (mp4 review 4) unusable addresses are never listed / learned
static void test_addr_filters(void) {
    reset_all();
    uint32_t lan = 0, lan2 = 0, lo = 0, bc = 0, mc = 0, zero = 0, mc2 = 0;
    CHECK(nsock_parse_ip("192.168.1.20", &lan) && nsock_parse_ip("10.0.0.7", &lan2) && nsock_parse_ip("127.0.0.1", &lo));
    CHECK(nsock_parse_ip("255.255.255.255", &bc) && nsock_parse_ip("224.0.0.251", &mc) && nsock_parse_ip("0.1.2.3", &zero) && nsock_parse_ip("239.255.0.1", &mc2));
    CHECK(net_addr_listable_to(lan, lan2) && net_addr_listable_to(lo, lo) && net_addr_listable_to(lan, lo));
    CHECK(!net_addr_listable_to(lo, lan2));
    CHECK(net_addr_learnable(lan, 7790, lan2) && net_addr_learnable(lo, 7791, lo) && net_addr_learnable(lan, 7790, lo));
    CHECK(!net_addr_learnable(lo, 7791, lan2));  // his 127.x is our own localhost
    CHECK(!net_addr_learnable(bc, 7790, lan2) && !net_addr_learnable(mc, 7790, lan2) && !net_addr_learnable(mc2, 7790, lan2));
    CHECK(!net_addr_learnable(zero, 7790, lan2) && !net_addr_learnable(lan, 0, lan2));
    {  // (s292 mpsec2, review L3) a subnet broadcast (x.x.x.255), link-local 169.254/16, a system port (< 1024): never learned
        uint32_t sb = 0, sb2 = 0, ll = 0, md = 0;
        CHECK(nsock_parse_ip("192.168.1.255", &sb) && nsock_parse_ip("100.127.255.255", &sb2) && nsock_parse_ip("169.254.1.2", &ll) && nsock_parse_ip("169.254.169.254", &md));
        CHECK(!net_addr_learnable(sb, 7790, lan2) && !net_addr_learnable(sb2, 7790, lan2) && !net_addr_learnable(ll, 7790, lan2) && !net_addr_learnable(md, 80, lan2));
        CHECK(!net_addr_learnable(lan, 53, lan2) && !net_addr_learnable(lan, 1023, lan2) && net_addr_learnable(lan, 1024, lan2));
    }
    NetAddr bad[4] = {{lo, 7791}, {bc, 7790}, {mc, 7790}, {zero, 7790}};
    for (int i = 0; i < 4; i++) net_learn(&bad[i], lan2, 7790, 1000);
    CHECK(NET.ntg == 0);
    NetAddr good = {lan, 7790};
    net_learn(&good, lan2, 7790, 1000);
    CHECK(NET.ntg == 1);
    // a live loopback peer is not listed in a HELLO to a LAN peer, but is to another loopback one
    NET.slot[0].used = true, NET.slot[0].ip = lo, NET.slot[0].port = 7791, NET.slot[0].p.st = PEER_LIVE;
    uint8_t hb[NET_PKT_MAX];
    int type = 0, npa = -1; uint8_t pl; uint16_t sq; char nm[NET_NAME_MAX + 1]; NetAddr pa[NET_HELLO_PEERS];
    NetAddr to_lan = {lan2, 7790}, to_lo = {lo, 7792};
    int hn = net_pack_hello_for(&to_lan, hb, sizeof hb);
    CHECK(net_unpack_ex(hb, hn, &type, &pl, &sq, NULL, nm, pa, &npa) && npa == 0);
    hn = net_pack_hello_for(&to_lo, hb, sizeof hb);
    CHECK(net_unpack_ex(hb, hn, &type, &pl, &sq, NULL, nm, pa, &npa) && npa == 1 && pa[0].ip == lo && pa[0].port == 7791);
    memset(&NET.slot[0], 0, sizeof NET.slot[0]);
}

// the loopback slot is slot 0; a 60-event burst at 20 Hz loses nothing; a burst bigger than the queue is counted lost_out
static void test_loopback_slot0_and_burst(void) {
    reset_all();
    g_net_loop = true;
    NET.on = true;  // (loop mode never sends: no socket needed)
    for (int i = 0; i < 60; i++) net_push_ev(0, 5, NULL, 0, 1, NANC_WORLD);
    CHECK(NET.nevq == 60 && NET.st.lost_out == 0);
    for (int k = 0; k < 20; k++) net_send_snap(1000 + 50 * (uint64_t)k, false);
    CHECK(NET.nevq == 0 && NET.slot[0].used && NET.slot[0].st.ev_fresh == 60 && NET.st.lost_out == 0 && NET.st.lost_in == 0);
    CHECK(NET.slot[0].ninq == 60 && !NET.slot[1].used && NETP(0).st == PEER_LIVE);
    for (int i = 0; i < 70; i++) net_push_ev(1, 3, NULL, 0, 1, NANC_WORLD);
    CHECK(NET.nevq == NET_EVQ && NET.st.lost_out == 6);  // 70 into 64: the oldest 6 gave way
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "lost_out 6 lost_in 0"));
    net_slots_free_all();
    CHECK(!NET.slot[0].used && NET.slot[0].ninq == 0);
    g_net_loop = false;
    NET.on = false;
}

// (s166 v6) shared enemy HP, sender: hits drained from the exe go out in packets of <= 16, each 3 times, to every peer of the mesh
static void test_edmg_send_repeats_mesh(void) {
    reset_all();
    int np = NET_MAX_PEERS;
    NetSock rx[3];
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47813;
    for (int i = 0; i < np; i++) CHECK(nsock_open(&rx[i], (uint16_t)(47810 + i), false) && net_tg_add(lo, (uint16_t)(47810 + i), true, 0));
    queue_hit(0xCCCC0001, 5, 8, 0);
    net_set_on(true);
    CHECK(NET.on);
    queue_hit(0xAAAA0001, 5, 8, 0);
    queue_hit(0, 5, 8, 0);                    // hid 0 = spawned: never sent
    queue_hit(0xAAAA0002, 0, 8, 0);           // nothing dealt: never sent
    for (int i = 3; i < 20; i++) queue_hit(0xBBBB0000u + (uint32_t)i, 70000, -4, i == 19);  // dealt / after are clamped
    net_edmg_pump(1000);                      // 20 hits = a take of 16 (14 valid) + a take of 4
    CHECK(g_nfq == 0 && NETED.st.tx_pkt == 2 && NETED.st.tx_ent == 18 && NETED.st.tx_send == 2);
    net_edmg_pump(1010);                      // repeats are NET_EDMG_REP_MS apart
    CHECK(NETED.st.tx_send == 2);
    net_edmg_pump(1000 + NET_EDMG_REP_MS);
    CHECK(NETED.st.tx_send == 4);
    net_edmg_pump(1000 + 2 * NET_EDMG_REP_MS);
    CHECK(NETED.st.tx_send == 6 && NETED.nq == 0);
    net_edmg_pump(5000);
    CHECK(NETED.st.tx_send == 6);             // 3 repeats, no more
    // every peer got 6 packets: seq a x3, seq a+1 x3
    for (int i = 0; i < np; i++) {
        uint8_t got[NET_PKT_MAX];
        int cnt[2] = {0, 0}, total = 0;
        uint16_t s0 = 0;
        for (int t = 0; t < 300 && total < 6; t++) {
            int n = nsock_recv(&rx[i], got, sizeof got, NULL, NULL);
            if (n <= 0) { Sleep_ms(2); continue; }
            NetEdEnt e[NET_EDMG_MAX];
            uint8_t pl = 0;
            uint16_t sq = 0;
            int k = net_unpack_edmg(got, n, &pl, &sq, e);
            CHECK(k > 0 && pl == NET.me);
            if (!total) s0 = sq;
            int w = (uint16_t)(sq - s0) == 0 ? 0 : 1;
            CHECK((uint16_t)(sq - s0) <= 1);
            if (w == 0) CHECK(k == 14 && e[0].hid == 0xAAAA0001 && e[0].dealt == 5 && e[0].after == 8 && e[0].f54 == 15 && e[0].f40 == 1 && !(e[0].flags & NEDF_KILL));
            else CHECK(k == 4 && e[0].hid == 0xBBBB0000u + 16 && e[0].dealt == 65535 && e[0].after == 0 && (e[3].flags & NEDF_KILL));
            cnt[w]++, total++;
        }
        CHECK(total == 6 && cnt[0] == 3 && cnt[1] == 3);
    }
    // set edmg 0: the exe ring is still drained, nothing is sent
    g_net_edmg = false;
    queue_hit(0xAAAA0009, 5, 8, 0);
    uint32_t sent = NETED.st.tx_send, pk = NETED.st.tx_pkt;
    net_edmg_pump(6000);
    CHECK(g_nfq == 0 && NETED.st.tx_drop == 1 && NETED.st.tx_send == sent && NETED.st.tx_pkt == pk);
    g_net_edmg = true;
    // an exe that refuses the struct size: logged once, the feature is off
    NETED.take = bad_take;
    g_log[0] = 0;
    net_edmg_pump(7000), net_edmg_pump(7050);
    CHECK(NETED.take == NULL && strstr(g_log, "refused the struct size") && !strstr(strstr(g_log, "refused the struct size") + 1, "refused the struct size"));
    net_set_on(false);
    for (int i = 0; i < np; i++) nsock_close(&rx[i]);
}

// (s292 losthit) the packets that reached the rx socket within ~0.6 s: their entries (repeats of one seq counted once)
static int edmg_rx_ents(NetSock *rx, NetEdEnt *out, int max) {
    int k = 0;
    uint16_t seen[32];
    int ns = 0;
    for (int t = 0; t < 120; t++) {
        uint8_t got[NET_PKT_MAX];
        int n = nsock_recv(rx, got, sizeof got, NULL, NULL);
        if (n <= 0) { Sleep_ms(5); continue; }
        NetEdEnt e[NET_EDMG_MAX];
        uint8_t pl = 0;
        uint16_t sq = 0;
        int c = net_unpack_edmg(got, n, &pl, &sq, e);
        if (c <= 0) continue;
        bool dup = false;
        for (int i = 0; i < ns; i++) dup |= seen[i] == sq;
        if (dup) continue;
        if (ns < 32) seen[ns++] = sq;
        for (int i = 0; i < c && k < max; i++) out[k++] = e[i];
    }
    return k;
}

// (s292 losthit) room s292d B round 3: pc's 5 + 16 on an enemy whose copy here got no damage call (nothing rode, nothing captured).
// edmgsend 0 (today): nothing ever reaches the room. edmgsend 1: each goes once, EDC_STUCK_MS (750) after it was queued, the 16 with the kill
// (13 - 5 = 8 left); the late ride here is not sent again; the same kill is queued here too (fake_apply: dealt 0, kill 1).
static int g_qd;  // (s292 edmgsend) linkpos_dmg_queued's stand-in: our n still in the exe queue
static int fake_queued(uint64_t actor) { (void)actor; return g_qd; }
static void test_edmg_send_stuck(void) {
    reset_all();
    NETED.queued = fake_queued, g_qd = 1000;
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NetSock rx;
    NET.port = 47880;
    CHECK(nsock_open(&rx, 47881, false) && net_tg_add(lo, 47881, true, 0));
    net_set_on(true);
    CHECK(NET.on);
    const uint64_t A = 0x72ecfc9250ull;
    const uint32_t H = 0x7a9884b2u;
    NetEdEnt got[16];
    // ---- edmgsend 0 = as before: the stuck hit is never sent
    g_net_edmg_carry = 1, g_net_edmg_send = 0, memset(&NETEDC, 0, sizeof NETEDC);
    net_edmg_local(A, H, 5, 7, 0, -1);
    uint64_t t = GetTickCount64();
    net_edmg_pump(t + 400), net_edmg_pump(t + 1000), net_edmg_pump(t + 3000);
    CHECK(NETED.st.tx_pkt == 0 && edmg_rx_ents(&rx, got, 16) == 0);
    // ---- edmgsend 1
    memset(&NETEDC, 0, sizeof NETEDC), memset(&NETED.st, 0, sizeof NETED.st), NETED.nq = 0;
    CHECK(net_kills_live_set("edmgsend", 1) && g_net_edmg_send == 1 && strstr(g_log, "[net] edmgsend 1: "));
    g_log[0] = 0, g_net_edmg_log = true;
    net_edmg_local(A, H, 5, 7, 0, 13);
    t = GetTickCount64();
    net_edmg_pump(t + 100);
    CHECK(NETED.st.tx_pkt == 0);                                    // (a normal ride has EDC_STUCK_MS)
    net_edmg_pump(t + EDC_STUCK_MS + 5);
    CHECK(NETED.st.tx_pkt == 1 && NETED.st.tx_ent == 1 && strstr(g_log, "[net] edmg send: hid=7a9884b2 our 5 damage"));
    net_edmg_local(A, H, 16, 7, 0, 13);                             // (life still 13 here: nothing rode)
    uint64_t t2 = GetTickCount64();
    net_edmg_pump(t2 + 100);
    CHECK(NETED.st.tx_pkt == 1);                                    // (EDC_STUCK_MS from ITS queueing)
    net_edmg_pump(t2 + EDC_STUCK_MS + 5);
    CHECK(NETED.st.tx_pkt == 2 && strstr(g_log, "our 16 damage") && strstr(g_log, "WITH THE KILL"));
    CHECK(g_nap == 1 && g_ap[0].hid == H && g_ap[0].dealt == 0 && g_ap[0].kill == 1);  // (the same kill queued here)
    for (int r = 0; r < 4; r++) net_edmg_pump(t2 + 1000 + (uint64_t)r * NET_EDMG_REP_MS);  // (the repeats go out)
    int k = edmg_rx_ents(&rx, got, 16);
    CHECK(k == 2 && got[0].hid == H && got[0].dealt == 5 && !(got[0].flags & NEDF_KILL) && got[0].after == 8 && got[0].f54 == 7);
    CHECK(got[1].hid == H && got[1].dealt == 16 && (got[1].flags & NEDF_KILL));
    // the claim moves (a yield): nothing pending, nothing sent
    uint32_t pk = NETED.st.tx_pkt;
    net_edmg_on_yield(H, t2 + 1500);
    CHECK(NETED.st.tx_pkt == pk);
    // the stall ends: 8 of ours ride here: eaten by the credit (21), nothing goes out
    g_qd = 0;
    queue_hit(H, 8, 5, 0), g_fq[g_nfq - 1].actor = A;
    net_edmg_pump(t2 + 2000);
    CHECK(NETED.st.tx_pkt == pk && NETEDC.st.credit_used == 8 && !strstr(g_log, "landed here now"));  // (that line: edmgsend 2 / edmgcarry 2)
    // then its death here (5 more, a kill): eaten too, the kill flag alone still goes (as edmgcarry: dealt 0), the entry is forgotten
    queue_hit(H, 5, 0, 1), g_fq[g_nfq - 1].actor = A;
    net_edmg_pump(t2 + 2100);
    for (int r = 0; r < 4; r++) net_edmg_pump(t2 + 2200 + (uint64_t)r * NET_EDMG_REP_MS);
    k = edmg_rx_ents(&rx, got, 16);
    CHECK(NETED.st.tx_pkt == pk + 1 && k == 1 && got[0].hid == H && got[0].dealt == 0 && (got[0].flags & NEDF_KILL));
    CHECK(NETEDC.st.credit_used == 13 && edc_by_actor(&NETEDC, A) == NULL);
    // ---- the normal case with edmgsend 1: a hit that rides at once goes as ever, once, never "stuck"
    memset(&NETEDC, 0, sizeof NETEDC);
    pk = NETED.st.tx_pkt;
    net_edmg_local(A, H, 5, 7, 0, 13);
    queue_hit(H, 5, 8, 0), g_fq[g_nfq - 1].actor = A;
    t = GetTickCount64();
    net_edmg_pump(t + 30), net_edmg_pump(t + 1000);
    CHECK(NETED.st.tx_pkt == pk + 1 && NETEDC.st.stuck_hits == 0 && NETEDC.st.rides == 1);
    // ---- a friend's EDMG hit received for it lowers the life we know (edc_remote): here 13 - 10 = 3, so our stuck 4 kills
    memset(&NETEDC, 0, sizeof NETEDC), g_qd = 1000;
    net_edmg_local(A, H, 4, 7, 0, 13);
    edc_remote(&NETEDC, H, 10);
    t = GetTickCount64();
    net_edmg_pump(t + EDC_STUCK_MS + 5);
    CHECK(NETEDC.st.stuck_kills == 1);
    // ---- (s292f goat) it rode here (the exe queue is empty) but no capture came: BotW took no life. Nothing is sent, the pending goes
    memset(&NETEDC, 0, sizeof NETEDC), g_qd = 0;
    pk = NETED.st.tx_pkt;
    net_edmg_local(A, H, 4, 7, 0, 100);
    t = GetTickCount64();
    net_edmg_pump(t + EDC_STUCK_MS + 5), net_edmg_pump(t + 2000);
    CHECK(NETED.st.tx_pkt == pk && NETEDC.st.stuck_hits == 0 && NETEDC.st.stuck_rode == 1 && edc_by_actor(&NETEDC, A) == NULL);  // (nothing left: freed)
    // ---- 3 of 7 still queued (the 4 rode with no life taken): only the 3 go
    (void)edmg_rx_ents(&rx, got, 16), NETED.nq = 0;  // (drain: the cases above left theirs in the socket and the repeat queue)
    memset(&NETEDC, 0, sizeof NETEDC), g_qd = 3;
    net_edmg_local(A, H, 4, 7, 0, 100), net_edmg_local(A, H, 3, 7, 0, 100);
    t += 3000;  // (after the goat case's last pump: the clock never goes back)
    net_edmg_pump(t + EDC_STUCK_MS + 5);
    CHECK(NETED.st.tx_pkt == pk);  // (the 3 left: its clock starts again)
    net_edmg_pump(t + 2 * EDC_STUCK_MS + 10);
    for (int r = 0; r < 4; r++) net_edmg_pump(t + 2000 + (uint64_t)r * NET_EDMG_REP_MS);
    k = edmg_rx_ents(&rx, got, 16);
    if (!(NETED.st.tx_pkt == pk + 1 && k == 1 && got[0].dealt == 3))
        printf("  (partial: tx %u pk %u k %d dealt %d stuck %u rode %u)\n", NETED.st.tx_pkt, pk, k, k > 0 ? got[0].dealt : -1, NETEDC.st.stuck_hits, NETEDC.st.stuck_rode);
    CHECK(NETED.st.tx_pkt == pk + 1);
    CHECK(k == 1 && got[0].dealt == 3 && !(got[0].flags & NEDF_KILL));
    CHECK(NETEDC.st.stuck_rode == 1);
    // ---- an exe without linkpos_dmg_queued: nothing is sent, one log line
    memset(&NETEDC, 0, sizeof NETEDC), NETED.queued = NULL, g_log[0] = 0;
    pk = NETED.st.tx_pkt;
    net_edmg_local(A, H, 4, 7, 0, 13);
    net_edmg_pump(t + EDC_STUCK_MS + 5), net_edmg_pump(t + 2000);
    CHECK(NETED.st.tx_pkt == pk && strstr(g_log, "[net] edmgsend: this exe has no linkpos_dmg_queued") && NETEDC.st.stuck_hits == 0);
    NETED.queued = fake_queued, g_qd = 1000;
    // ---- edmgsend 1 but edmgcarry 0: nothing (it uses that ledger)
    memset(&NETEDC, 0, sizeof NETEDC), g_net_edmg_carry = 0;
    pk = NETED.st.tx_pkt;
    net_edmg_local(A, H, 4, 7, 0, 13);
    t = GetTickCount64();
    net_edmg_pump(t + EDC_STUCK_MS + 5);
    CHECK(NETED.st.tx_pkt == pk && NETEDC.st.notes == 0);
    g_net_edmg_carry = 1, g_net_edmg_log = false;
    net_set_on(false);
    nsock_close(&rx);
    g_net_edmg_send = 0;
}

// (s166 v6) receiver: only from a known peer, never our own, repeats applied once, off = ignored, counters in net diag
static void test_edmg_receive(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47821;
    net_set_on(true);
    CHECK(NET.on);
    NetSock tx, tx2;
    CHECK(nsock_open(&tx, 47820, false) && nsock_open(&tx2, 47822, false));
    uint8_t pk[NET_PKT_MAX];
    NetEdEnt e[3] = {{0xDEAD0001, 4, 9, 0x11, 0, 0}, {0xDEAD0002, 13, 0, 0x15, 1, NEDF_KILL}, {0xDEAD0003, 1, 1, 15, 0, 0}};
    // a stranger (no HELLO yet) is ignored and takes no slot
    int n = net_pack_edmg(77, 500, e, 3, pk, sizeof pk);
    CHECK(n == NET_HDR + 36 && nsock_send(&tx, lo, 47821, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 1; t++) { net_recv_all(1000); if (NET.st.recv < 1) Sleep_ms(5); }
    CHECK(NET.st.recv == 1 && g_nap == 0 && netslot_count(NET.slot, NET_MAX_PEERS) == 0);
    // our own player id = ignored (echo), no slot
    n = net_pack_edmg(NET.me, 501, e, 3, pk, sizeof pk);
    CHECK(nsock_send(&tx2, lo, 47821, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 2; t++) { net_recv_all(1000); if (NET.st.recv < 2) Sleep_ms(5); }
    CHECK(g_nap == 0 && NET.st.echo == 1 && netslot_count(NET.slot, NET_MAX_PEERS) == 0);
    // HELLO makes the slot; then the packet, sent 3 times, is applied once
    int hn = net_pack_hello(77, 1, "Friend", pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47821, pk, hn) == hn);
    for (int t = 0; t < 100 && NET.st.recv < 3; t++) { net_recv_all(1000); if (NET.st.recv < 3) Sleep_ms(5); }
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1);
    n = net_pack_edmg(77, 502, e, 3, pk, sizeof pk);
    for (int r = 0; r < 3; r++) CHECK(nsock_send(&tx, lo, 47821, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 6; t++) { net_recv_all(1100); if (NET.st.recv < 6) Sleep_ms(5); }
    CHECK(NET.st.recv == 6 && g_nap == 3 && NETED.st.rx_pkt == 1 && NETED.st.rx_dup == 2 && NETED.st.rx_ent == 3);
    CHECK(g_ap[0].hid == 0xDEAD0001 && g_ap[0].dealt == 4 && g_ap[0].after == 9 && g_ap[0].f54 == 0x11 && !g_ap[0].kill);
    CHECK(g_ap[1].hid == 0xDEAD0002 && g_ap[1].kill == 1 && g_ap[1].f40 == 1 && g_ap[1].f54 == 0x15);
    CHECK(NETED.st.rx_queued == 3);
    // pending / ignored answers of the exe are counted
    g_ap_ret = 2;
    n = net_pack_edmg(77, 503, e, 1, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47821, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 7; t++) { net_recv_all(1200); if (NET.st.recv < 7) Sleep_ms(5); }
    g_ap_ret = 0;
    n = net_pack_edmg(77, 504, e, 1, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47821, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 8; t++) { net_recv_all(1200); if (NET.st.recv < 8) Sleep_ms(5); }
    CHECK(NETED.st.rx_pending == 1 && NETED.st.rx_ignored == 1);
    // set edmg 0: received hits are counted and dropped
    g_net_edmg = false;
    int before = g_nap;
    n = net_pack_edmg(77, 505, e, 2, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47821, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 9; t++) { net_recv_all(1300); if (NET.st.recv < 9) Sleep_ms(5); }
    CHECK(g_nap == before && NETED.st.rx_off == 2);
    g_net_edmg = true;
    // an old exe (no apply): counted, no crash
    NETED.apply = NULL;
    n = net_pack_edmg(77, 506, e, 1, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47821, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 10; t++) { net_recv_all(1400); if (NET.st.recv < 10) Sleep_ms(5); }
    CHECK(NETED.st.rx_nofn == 1);
    // a packet with a broken size is bad, not applied
    n = net_pack_edmg(77, 507, e, 2, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47821, pk, n - 5) == n - 5);
    for (int t = 0; t < 100 && NET.st.recv < 11; t++) { net_recv_all(1500); if (NET.st.recv < 11) Sleep_ms(5); }
    CHECK(NET.st.bad == 1);
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "[net] edmg (on") && strstr(g_log, "rx 5 packets"));
    net_set_on(false);
    nsock_close(&tx), nsock_close(&tx2);
}

// (s176 v10) fire sync, sender: one cast = one entry, 3 sends to every peer, nothing when off / loopback / alone
static void test_fire_send(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47833;
    NetSock rx[2];
    for (int i = 0; i < 2; i++) CHECK(nsock_open(&rx[i], (uint16_t)(47830 + i), false) && net_tg_add(lo, (uint16_t)(47830 + i), true, 0));
    float c[3] = {-1234.5f, 87.25f, 4321.0f};
    net_fire_note(c, false, false, 2.6f, 1.3f, 0);      // net off: nothing queued
    CHECK(NETF.nq == 0);
    net_set_on(true);
    CHECK(NET.on);
    net_fire_note(c, true, true, 2.6f, 1.3f, 1);
    CHECK(NETF.nq == 1);
    net_fire_pump(1000);
    CHECK(NETF.nq == 0 && NETF.st.tx_ent == 1 && NETF.st.tx_pkt == 1 && NETF.st.tx_send == 1);
    net_fire_pump(1010);
    CHECK(NETF.st.tx_send == 1);
    net_fire_pump(1000 + NET_EDMG_REP_MS);
    net_fire_pump(1000 + 2 * NET_EDMG_REP_MS);
    CHECK(NETF.st.tx_send == 3 && NETF.nout == 0);
    net_fire_pump(5000);
    CHECK(NETF.st.tx_send == 3);                 // 3 repeats, no more
    for (int i = 0; i < 2; i++) {
        uint8_t got[NET_PKT_MAX];
        int total = 0;
        uint16_t s0 = 0;
        for (int t = 0; t < 300 && total < 3; t++) {
            int n = nsock_recv(&rx[i], got, sizeof got, NULL, NULL);
            if (n <= 0) { Sleep_ms(2); continue; }
            NetFireEnt e[NET_FIRE_MAX];
            uint8_t pl = 0;
            uint16_t sq = 0;
            CHECK(net_unpack_fire(got, n, &pl, &sq, e) == 1 && pl == NET.me);
            CHECK(e[0].pos[0] == c[0] && e[0].pos[2] == c[2] && e[0].r == 260 && e[0].h == 130 && e[0].flags == (NFRF_LAST | NFRF_BURST | 1 << NFRF_WHO_SHIFT));
            if (!total) s0 = sq;
            CHECK(sq == s0);
            total++;
        }
        CHECK(total == 3);
    }
    // 5 casts in one tick = 2 packets (4 + 1)
    for (int i = 0; i < 5; i++) net_fire_note(c, false, false, 1, 1, 0);
    net_fire_pump(6000);
    CHECK(NETF.st.tx_ent == 6 && NETF.st.tx_pkt == 3);
    // set netfire 0: nothing queued, nothing sent
    g_net_fire = false;
    uint32_t pk = NETF.st.tx_pkt;
    net_fire_note(c, false, false, 1, 1, 0);
    net_fire_pump(7000);
    CHECK(NETF.nq == 0 && NETF.st.tx_pkt == pk);
    g_net_fire = true;
    // a cast turned off after queuing: dropped, counted
    net_fire_note(c, false, false, 1, 1, 0);
    g_net_fire = false;
    net_fire_pump(7100);
    CHECK(NETF.nq == 0 && NETF.st.tx_drop == 1);
    g_net_fire = true;
    // loopback: nothing noted, nothing sent
    g_net_loop = true;
    pk = NETF.st.tx_pkt;
    net_fire_note(c, false, false, 1, 1, 0);
    net_fire_pump(8000);
    CHECK(NETF.nq == 0 && NETF.st.tx_pkt == pk);
    g_net_loop = false;
    net_set_on(false);
    for (int i = 0; i < 2; i++) nsock_close(&rx[i]);
}

// (s176 v10) fire sync, receiver: known peers only, never our own, 3 copies applied once, off ignored, no world / no fn counted, in net diag
static void test_fire_receive(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47841;
    net_set_on(true);
    CHECK(NET.on);
    NetSock tx, tx2;
    CHECK(nsock_open(&tx, 47840, false) && nsock_open(&tx2, 47842, false));
    uint8_t pk[NET_PKT_MAX];
    NetFireEnt e[2] = {{{10, 20, 30}, 260, 130, NFRF_LAST | NFRF_BURST}, {{11, 21, 31}, 100, 50, (uint8_t)(1 << NFRF_WHO_SHIFT)}};
    int n = net_pack_fire(77, 900, e, 2, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47841, pk, n) == n);       // a stranger: ignored, no slot
    for (int t = 0; t < 100 && NET.st.recv < 1; t++) { net_recv_all(1000); if (NET.st.recv < 1) Sleep_ms(5); }
    CHECK(g_nfr == 0 && netslot_count(NET.slot, NET_MAX_PEERS) == 0);
    n = net_pack_fire(NET.me, 901, e, 2, pk, sizeof pk);   // our own id: echo
    CHECK(nsock_send(&tx2, lo, 47841, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 2; t++) { net_recv_all(1000); if (NET.st.recv < 2) Sleep_ms(5); }
    CHECK(g_nfr == 0 && NET.st.echo == 1 && netslot_count(NET.slot, NET_MAX_PEERS) == 0);
    int hn = net_pack_hello(77, 1, "Friend", pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47841, pk, hn) == hn);
    for (int t = 0; t < 100 && NET.st.recv < 3; t++) { net_recv_all(1000); if (NET.st.recv < 3) Sleep_ms(5); }
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1);
    n = net_pack_fire(77, 902, e, 2, pk, sizeof pk);
    for (int r = 0; r < 3; r++) CHECK(nsock_send(&tx, lo, 47841, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 6; t++) { net_recv_all(1100); if (NET.st.recv < 6) Sleep_ms(5); }
    CHECK(g_nfr == 2 && NETF.st.rx_pkt == 1 && NETF.st.rx_dup == 2 && NETF.st.rx_ent == 2);
    CHECK(g_fr[0].pos[0] == 10 && g_fr[0].pos[2] == 30 && g_fr[0].r == 2.6f && g_fr[0].h == 1.3f && g_fr[0].last && g_fr[0].burst && g_fr[0].who == 0);
    CHECK(g_fr[1].pos[1] == 21 && g_fr[1].r == 1.0f && !g_fr[1].last && !g_fr[1].burst && g_fr[1].who == 1);
    CHECK(NETF.nq == 0 && NETF.nout == 0);  // (s176 review: a received fire is never re-sent)
    CHECK(NETF.st.rx_lit == 4 && NETF.st.rx_spk == 6 && NETF.st.rx_bst == 6);
    // set netfire 0: counted, not applied
    g_net_fire = false;
    n = net_pack_fire(77, 903, e, 2, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47841, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 7; t++) { net_recv_all(1200); if (NET.st.recv < 7) Sleep_ms(5); }
    CHECK(g_nfr == 2 && NETF.st.rx_off == 2);
    g_net_fire = true;
    // no world here (loading): the stub says -1; no exe fn: -2
    g_fr_ret = -1;
    n = net_pack_fire(77, 904, e, 1, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47841, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 8; t++) { net_recv_all(1300); if (NET.st.recv < 8) Sleep_ms(5); }
    CHECK(g_nfr == 3 && NETF.st.rx_noworld == 1 && NETF.st.rx_lit == 4);
    g_fr_ret = -2;
    n = net_pack_fire(77, 905, e, 1, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47841, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 9; t++) { net_recv_all(1400); if (NET.st.recv < 9) Sleep_ms(5); }
    CHECK(NETF.st.rx_nofn == 1);
    g_fr_ret = 0;
    // (s176 review) per-frame cap: budget 1 -> the 2nd entry is capped, the pump refills the budget
    NETF.rx_left = 1;
    n = net_pack_fire(77, 907, e, 2, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47841, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 10; t++) { net_recv_all(1450); if (NET.st.recv < 10) Sleep_ms(5); }
    CHECK(g_nfr == 5 && NETF.st.rx_cap == 1 && NETF.rx_left == 0);
    net_fire_pump(1460);
    CHECK(NETF.rx_left == NET_FIRE_RX_FRAME);
    // a packet cut short is bad (counted by the header check)
    n = net_pack_fire(77, 906, e, 2, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47841, pk, n - 3) == n - 3);
    for (int t = 0; t < 100 && NET.st.recv < 11; t++) { net_recv_all(1500); if (NET.st.recv < 11) Sleep_ms(5); }
    CHECK(NET.st.bad == 1 && g_nfr == 5);
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "[net] fire (on") && strstr(g_log, "rx 5 packets") && strstr(g_log, "per-frame cap 1"));
    net_set_on(false);
    nsock_close(&tx), nsock_close(&tx2);
}

// (s168 v7) enemy sync glue: default OFF = nothing happens; on = 20 Hz packets to the mesh; receive rules; off restores the brains
static void test_esync_glue(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47851;
    NetSock rx, tx;
    CHECK(nsock_open(&rx, 47850, false) && nsock_open(&tx, 47852, false) && net_tg_add(lo, 47850, true, 0));
    net_set_on(true);
    CHECK(NET.on);
    NET.have_feet = true, NET.me = 5, snprintf(NET.name, sizeof NET.name, "Alpha");
    float feet[3] = {0, 0, 0};
    uint64_t T0 = GetTickCount64();
    // default: off -> nothing asked from the exe, nothing sent
    net_esync_tick(feet, T0 + 0);
    uint8_t got[NET_PKT_MAX];
    CHECK(g_es_enum == 0 && !NETES.active && NETES.c.st.tx_pkt == 0);
    // set esync 1: owner of both enemies (alone), hid 0 skipped, 20 Hz
    CHECK(net_live_set("esync", 1) && g_net_esync);
    net_esync_tick(feet, T0 + 0);
    CHECK(g_es_enum == 1 && NETES.active && NETES.c.st.tx_pkt == 1 && NETES.c.st.tx_ent == 2 && (int)NETES.c.st.hid0_skip == 1 && g_es_brain_last == 1);
    net_esync_tick(feet, T0 + 16);
    net_esync_tick(feet, T0 + 40);
    CHECK(NETES.c.st.tx_pkt == 1);
    net_esync_tick(feet, T0 + 50);
    CHECK(NETES.c.st.tx_pkt == 2);
    int n = 0, cnt = 0;
    NetEsEnt e[NET_ESYNC_MAX]; NetEsEv v[NET_ESYNC_EVMAX]; int ne, nv; uint8_t pl; uint16_t sq, sq0 = 0;
    for (int t = 0; t < 100 && cnt < 2; t++) {
        n = nsock_recv(&rx, got, sizeof got, NULL, NULL);
        if (n <= 0) { Sleep_ms(2); continue; }
        CHECK(net_unpack_esync(got, n, &pl, &sq, e, &ne, v, &nv) && pl == 5 && ne == 2 && nv == 0 && e[0].hid == 0x77 && e[1].hid == 0x88 && e[0].anim_hash[0] == 0xABCD);
        if (cnt++ == 0) sq0 = sq; else CHECK((uint16_t)(sq - sq0) == 1);
    }
    CHECK(cnt == 2);
    // not in a world (link_pos NULL) / loading: the exe is not asked
    int en = g_es_enum;
    net_esync_tick(NULL, T0 + 100);
    NET.loading = true, net_esync_tick(feet, T0 + 100), NET.loading = false;
    CHECK(g_es_enum == en);
    // receive: a stranger (no HELLO) takes no slot; our own id is an echo; HELLO + a SNAP make a player with a place
    uint8_t pk[NET_PKT_MAX];
    NetEsEnt in[2]; memset(in, 0, sizeof in);
    in[0].hid = 0x88, in[0].pos[0] = 69, in[1].hid = 0x77, in[1].pos[0] = 2;
    n = net_pack_esync(77, 900, in, 2, NULL, 0, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47851, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 1; t++) { net_recv_all(1200); if (NET.st.recv < 1) Sleep_ms(5); }
    CHECK(NET.st.recv == 1 && netslot_count(NET.slot, NET_MAX_PEERS) == 0 && NETES.c.st.rx_pkt == 0);
    n = net_pack_esync(NET.me, 901, in, 2, NULL, 0, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47851, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 2; t++) { net_recv_all(1200); if (NET.st.recv < 2) Sleep_ms(5); }
    CHECK(NET.st.echo == 1 && netslot_count(NET.slot, NET_MAX_PEERS) == 0);
    int hn = net_pack_hello(77, 1, "Zed", pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47851, pk, hn) == hn);
    for (int t = 0; t < 100 && NET.st.recv < 3; t++) { net_recv_all(1200); if (NET.st.recv < 3) Sleep_ms(5); }
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1);
    NetSnap sn; memset(&sn, 0, sizeof sn);
    sn.player = 77, sn.seq = 1, sn.feet[0] = 70;
    CHECK(peer_on_snap(&NET.slot[0].p, &sn, 1200));
    // his packet: 0x88 first sample -> Zed (70 m, nearest to 70): he owns it; 0x77 is mine (3 m): conflict, ignored
    net_esync_tick(feet, T0 + 200);  // (Zed is a player now and 70 m closer to 0x88: the hand-over is timed)
    CHECK(es_find(&NETES.c, 0x88)->owner == 5 && es_find(&NETES.c, 0x88)->cand == -1);  // (s180: I keep it; only Zed times it)
    in[0].flags |= ES_FL_CLAIM;  // (s180: Zed claims 0x88)
    n = net_pack_esync(77, 902, in, 2, NULL, 0, pk, sizeof pk);
    in[0].flags &= (uint16_t)~ES_FL_CLAIM;
    for (int r = 0; r < 2; r++) CHECK(nsock_send(&tx, lo, 47851, pk, n) == n);  // sent twice: applied once
    for (int t = 0; t < 100 && NET.st.recv < 5; t++) { net_recv_all(T0 + 250); if (NET.st.recv < 5) Sleep_ms(5); }  // (s295: esync receive stamps with the tick clock now, not GetTickCount64)
    CHECK(NET.st.recv == 5 && NETES.c.st.rx_pkt == 1 && NETES.c.st.rx_dup == 1);
    CHECK(es_find(&NETES.c, 0x88) && es_find(&NETES.c, 0x88)->owner == 77 && es_find(&NETES.c, 0x77)->owner == 5 && NETES.c.st.rx_conflict + NETES.c.st.rx_far == 1 && NETES.c.st.claim_yield == 1);  // (s293 mpsec6 N3: Zed is 67 m farther from 0x77 than we are: his sample of it is dropped as far now, no conflict)
    // the step now: 0x88 is a puppet (brain off, body driven), 0x77 ours
    net_esync_tick(feet, T0 + 300);
    CHECK(g_es_apply_n == 1 && g_es_brain_last == 0);
    // a reordered older seq is dropped
    n = net_pack_esync(77, 880, in, 1, NULL, 0, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47851, pk, n) == n);
    for (int t = 0; t < 100 && NET.st.recv < 6; t++) { net_recv_all(1300); if (NET.st.recv < 6) Sleep_ms(5); }
    CHECK(NETES.c.st.rx_pkt == 1 && NETES.c.st.rx_dup == 2);
    // a bad (truncated) packet is counted bad
    n = net_pack_esync(77, 903, in, 1, NULL, 0, pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47851, pk, n - 3) == n - 3);
    for (int t = 0; t < 100 && NET.st.recv < 7; t++) { net_recv_all(1300); if (NET.st.recv < 7) Sleep_ms(5); }
    CHECK(NET.st.bad == 1);
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "[esync] (on"));
    // set esync 0: every brain we stopped runs again, nothing is asked / sent
    int pkts = NETES.c.st.tx_pkt;
    en = g_es_enum;
    CHECK(net_live_set("esync", 0) && !g_net_esync && !NETES.active && g_es_brain_last == 1 && g_es_sens_n >= 1);
    net_esync_tick(feet, T0 + 300);
    CHECK(g_es_enum == en && (int)NETES.c.st.tx_pkt == pkts);
    nsock_close(&rx), nsock_close(&tx);
    net_set_on(false);
}

// (s191, Melty spec 4.1) who takes part in the enemy election (net_esync_tick): a peer is a player while his SNAPs come (PEER_LIVE)
// and his last SNAP is not NF_LOADING, at the feet of that SNAP. Over UDP the SNAP has no area: a peer in a shrine IS a player, at
// his shrine-local feet (shrine / Divine Beast interiors sit near the world origin) unless his NET_AREA says another map (task 2:
// then "away", test_area_filters). A peer whose SNAPs stop (as when a Melty room hides a player of another area) fades after
// NET_FADE_MS and is no player any more.
static void test_esync_players_area(void) {
    reset_all();
    NET.on = true, NET.have_feet = true, NET.me = 5, snprintf(NET.name, sizeof NET.name, "Alpha");
    g_net_esync = true;
    float feet[3] = {0, 0, 0};
    uint64_t T0 = 100000;
    NetPeerSlot *sl = &NET.slot[0];
    sl->used = true;  // (ip 0: no destination, nothing is sent)
    peer_on_hello(&sl->p, 77, "Zed", T0);
    NetSnap sn;
    memset(&sn, 0, sizeof sn);
    sn.player = 77, sn.seq = 1, sn.feet[0] = 48, sn.feet[1] = 6, sn.feet[2] = 3;  // (inside Vah Ruta: its start point, s190 log)
    CHECK(peer_on_snap(&sl->p, &sn, T0));
    net_esync_tick(feet, T0);
    int zi = es_pidx(&NETES.c, 77);
    CHECK(NETES.c.np == 2 && zi >= 0 && NETES.c.pl[zi].pos[0] == 48 && NETES.c.pl[zi].pos[2] == 3);
    sn.seq = 2, sn.flags |= NF_LOADING;  // his loading screen (leaving the beast): not a player
    peer_on_snap(&sl->p, &sn, T0 + 50);
    net_esync_tick(feet, T0 + 50);
    CHECK(NETES.c.np == 1 && es_pidx(&NETES.c, 77) < 0);
    sn.seq = 3, sn.flags = 0, sn.feet[0] = 1500, sn.feet[2] = -2000;  // back in the world: a player again, at the new map's place
    peer_on_snap(&sl->p, &sn, T0 + 100);
    net_esync_tick(feet, T0 + 100);
    zi = es_pidx(&NETES.c, 77);
    CHECK(NETES.c.np == 2 && zi >= 0 && NETES.c.pl[zi].pos[0] == 1500);
    peer_tick(&sl->p, T0 + 100 + NET_FADE_MS + 1);  // his SNAPs stop: fading = no player
    net_esync_tick(feet, T0 + 100 + NET_FADE_MS + 1);
    CHECK(sl->p.st == PEER_FADING && NETES.c.np == 1 && es_pidx(&NETES.c, 77) < 0);
    es_release_all(&NETES.c);
    NET.on = false;
}

// ---- (s191 task 2, spec 4.1) NET_AREA: who is on which map ----
static int count_in_log(const char *s) {
    int c = 0;
    for (const char *p = strstr(g_log, s); p; p = strstr(p + 1, s)) c++;
    return c;
}
static uint16_t g_fire_seq = 50, g_area_seq = 100;
static int fire_from_zed(void) {  // a Fire Zed cast inside Vah Ruta (its start point, the last tick, bursts on) -> fire calls made here
    NetFireEnt e = {{48, 6, 3}, 260, 130, NFRF_LAST | NFRF_BURST};
    uint8_t pk[NET_PKT_MAX];
    int n = net_pack_fire(77, g_fire_seq++, &e, 1, pk, sizeof pk), was = g_nfr;
    NETF.rx_left = NET_FIRE_RX_FRAME;
    net_fire_recv(0, pk, n);
    return g_nfr - was;
}
static void area_from_zed(const char *a, uint64_t now) {
    uint8_t pk[NET_PKT_MAX];
    net_area_recv(0, pk, net_pack_area(77, g_area_seq++, a, pk, sizeof pk), now);
}
static int players_now(uint64_t now) { float f[3] = {0, 0, 0}; net_esync_tick(f, now); return NETES.c.np; }
static int zed_away(void) { int i = es_pidx(&NETES.c, 77); return i < 0 ? -1 : NETES.c.pl[i].away; }  // (-1 = no player)
// a slot with Zed in it (live, one SNAP at his feet), we are Alpha on `mine`
static void zed_slot(const char *mine, uint64_t now) {
    reset_all();
    net_area_reset(now);
    NET.on = true, NET.have_feet = true, NET.me = 5, snprintf(NET.name, sizeof NET.name, "Alpha");
    g_net_esync = true;
    NetPeerSlot *sl = &NET.slot[0];
    sl->used = true, sl->joined_ms = now;  // (ip 0: no destination, nothing is sent)
    peer_on_hello(&sl->p, 77, "Zed", now);
    NetSnap sn;
    memset(&sn, 0, sizeof sn);
    sn.player = 77, sn.seq = 1, sn.feet[0] = 48, sn.feet[1] = 6, sn.feet[2] = 3;
    peer_on_snap(&sl->p, &sn, now);
    net_set_area(mine);
}

// the filters: old peer = today; another area = hidden (FIRE dropped, no player in the election, slot kept); same area = shown;
// `set area 0` (our area "") = shown; an AREA that is late / older / lost; the slot freed = forgotten
static void test_area_filters(void) {
    uint64_t T = 500000;
    // an OLD peer (never sends AREA): exactly today, whatever map we are on
    zed_slot("MainField", T);
    net_area_tick(T);
    CHECK(!NET.slot[0].hidden && fire_from_zed() == 1 && players_now(T) == 2 && zed_away() == 0 && count_in_log("[net] area:") == 0);
    // (the bug of s191 task 1, fixed) he says Dungeon012, we are on MainField: hidden at once, his FIRE dropped, "away" in the
    // election (his samples still taken, but never nearest / closer)
    area_from_zed("Dungeon012", T + 10);
    CHECK(NET.slot[0].hidden && strstr(g_log, "[net] area: peer \"Zed\" is on Dungeon012 (we are on MainField): hidden"));
    CHECK(fire_from_zed() == 0 && NETF.st.rx_area == 1 && players_now(T + 20) == 2 && zed_away() == 1);
    CHECK(NET.slot[0].used && NET.slot[0].p.st == PEER_LIVE);  // (the slot is held as it is)
    // the same AREA every 2 s: no new line; an OLDER one that comes late is ignored
    for (int i = 1; i <= 5; i++) area_from_zed("Dungeon012", T + 10 + 2000 * (uint64_t)i), net_area_tick(T + 10 + 2000 * (uint64_t)i);
    uint8_t pk[NET_PKT_MAX];
    net_area_recv(0, pk, net_pack_area(77, (uint16_t)(g_area_seq - 3), "MainField", pk, sizeof pk), T + 10100);
    CHECK(NET.slot[0].hidden && NETA.st.rx_dup == 1 && count_in_log("[net] area:") == 1);
    // we walk into HIS shrine: shown (one line), his Fire burns here, he is a player again
    uint64_t t = T + 10200;
    net_set_area("Dungeon012");
    net_area_tick(t);
    CHECK(!NET.slot[0].hidden && strstr(g_log, "[net] area: peer \"Zed\" is on Dungeon012 (we are on Dungeon012): shown") && count_in_log("[net] area:") == 2);
    CHECK(fire_from_zed() == 1 && g_fr[g_nfr - 1].pos[0] == 48 && players_now(t + 10) == 2 && zed_away() == 0);
    // he goes on to another shrine: hidden again
    area_from_zed("Dungeon013", t + 100);
    CHECK(NET.slot[0].hidden && fire_from_zed() == 0);
    // `set area 0` here (area_now() then gives ""): one world, shown
    net_set_area("");
    net_area_tick(t + 200);
    CHECK(!NET.slot[0].hidden && fire_from_zed() == 1 && strstr(g_log, "is on Dungeon013 (we are on (not known)): shown"));
    // area on again on MainField: hidden; then his AREAs stop (lost / he went back to an old build): after NET_AREA_FORGET periods
    // he is "not known" = shown again
    net_set_area("MainField");
    net_area_tick(t + 300);
    CHECK(NET.slot[0].hidden);
    net_area_tick(t + 100 + NET_AREA_FORGET * NET_AREA_MS);
    CHECK(NET.slot[0].hidden);
    net_area_tick(t + 100 + NET_AREA_FORGET * NET_AREA_MS + 1);
    CHECK(!NET.slot[0].hidden && strstr(g_log, "is on (not known) (we are on MainField): shown") && fire_from_zed() == 1);
    // AREA late (lost, then one comes): his Fire before it is used, after it dropped
    zed_slot("MainField", T);
    net_area_tick(T);
    CHECK(fire_from_zed() == 1);
    area_from_zed("RemainsWater", T + 3000);
    CHECK(fire_from_zed() == 0 && NET.slot[0].hidden);
    // the slot freed (he left): his area goes with it; a new slot of the same player starts as "never said"
    net_slot_free(0);
    NetPeerSlot *sl = &NET.slot[0];
    sl->used = true, sl->joined_ms = T + 4000;
    peer_on_hello(&sl->p, 77, "Zed", T + 4000);
    net_area_tick(T + 4000);
    CHECK(!sl->hidden && sl->area_ms == 0 && sl->area[0] == 0 && fire_from_zed() == 1);
    // EDMG is never filtered: a hit from a peer in another area is still applied
    area_from_zed("Dungeon012", T + 4100);
    CHECK(sl->hidden);
    NetEdEnt ed = {0x4444, 7, 30, 15, 1, 0};
    int n = net_pack_edmg(77, 9, &ed, 1, pk, sizeof pk), ap = g_nap;
    net_edmg_recv(0, pk, n, 1000);
    CHECK(g_nap == ap + 1);
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "[net] area: we are on MainField") && strstr(g_log, "slot 1 \"Zed\" Dungeon012 HIDDEN") && strstr(g_log, "other map "));
    es_release_all(&NETES.c);
    NET.on = false;
}

// the send side (UDP, a pinned peer): nothing while our area was never known; on a change at once; then every NET_AREA_MS; a
// new slot gets it at once; "" goes out once we said a map; loopback sends nothing
static int area_rx(NetSock *rx, char out[NET_AREA_MAX + 1]) {  // AREA packets waiting on rx (the last one's text in out)
    uint8_t got[NET_PKT_MAX];
    int c = 0;
    for (int t = 0; t < 20; t++) {
        int n = nsock_recv(rx, got, sizeof got, NULL, NULL);
        if (n <= 0) { if (c) break; Sleep_ms(2); continue; }
        if (got[3] == NET_AREA && net_unpack_area(got, n, NULL, NULL, out)) c++;
    }
    return c;
}
static void test_area_send(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47861;
    NetSock rx;
    CHECK(nsock_open(&rx, 47860, false) && net_tg_add(lo, 47860, true, 0));
    net_set_on(true);
    CHECK(NET.on);
    char a[NET_AREA_MAX + 1] = "?";
    uint64_t T = 900000;
    net_area_tick(T);
    CHECK(area_rx(&rx, a) == 0 && NETA.st.tx == 0);  // (area not known yet: nothing to say)
    net_set_area("MainField");
    net_area_tick(T + 10);
    CHECK(area_rx(&rx, a) == 1 && !strcmp(a, "MainField"));
    net_area_tick(T + 100), net_area_tick(T + 10 + NET_AREA_MS - 1);
    CHECK(area_rx(&rx, a) == 0);
    net_area_tick(T + 10 + NET_AREA_MS);
    CHECK(area_rx(&rx, a) == 1 && !strcmp(a, "MainField"));
    net_set_area("Dungeon012");
    net_area_tick(T + 2100);
    CHECK(area_rx(&rx, a) == 1 && !strcmp(a, "Dungeon012"));
    NET.slot[1].used = true, NET.slot[1].joined_ms = T + 2200;  // (a slot appears: ours goes out at once)
    net_area_tick(T + 2200);
    CHECK(area_rx(&rx, a) == 1);
    memset(&NET.slot[1], 0, sizeof NET.slot[1]);
    net_set_area("");
    net_area_tick(T + 2300);
    CHECK(area_rx(&rx, a) == 1 && a[0] == 0 && NETA.st.tx == 5);
    g_net_loop = true;
    net_set_area("MainField");
    net_area_tick(T + 2400);
    CHECK(area_rx(&rx, a) == 0);
    g_net_loop = false;
    net_set_on(false);
    nsock_close(&rx);
}

// ---- (s194) NET_REACT: the KH2 hit reaction on an enemy another game owns (sora_net_react.h) ----
static EsEnt *es_put(uint32_t hid, bool local, int owner, int brain) {
    EsEnt *e = es_get(&NETES.c, hid, 1000);
    e->local = local, e->owner = owner, e->brain = brain;
    return e;
}
static int react_rx(NetSock *rx, NetReactEnt *last, int *nent, uint16_t *seq, uint8_t *pl) {  // NET_REACT packets waiting on rx
    int c = 0;
    uint8_t got[NET_PKT_MAX];
    for (int t = 0; t < 60; t++) {
        int n = nsock_recv(rx, got, sizeof got, NULL, NULL);
        if (n <= 0) { if (c >= 3) break; Sleep_ms(3); continue; }
        if (got[3] != NET_REACT) continue;
        int k = net_unpack_react(got, n, pl, seq, last, NULL);
        if (k > 0) c++, *nent = k;
    }
    return c;
}
// the attacker: a hit on a puppet sends (no local reaction), a hit on our own / an unsynced enemy stays local; netreact 0 = as before
static void test_react_attacker(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47941;
    NetSock rx;
    CHECK(nsock_open(&rx, 47940, false) && net_tg_add(lo, 47940, true, 0));
    net_set_on(true);
    CHECK(NET.on);
    NET.me = 5;
    g_net_esync = true, NETES.active = true, NETES.c.me = 5;
    es_put(0x88, true, 77, 0);   // a puppet here: Zed owns it, its brain is frozen by us
    es_put(0x77, true, 5, 1);    // ours
    es_put(0x99, true, 77, 1);   // Zed's, but he went quiet: its brain runs here again
    es_put(0xaa, false, 77, 0);  // Zed's, not loaded here this step
    float from[3] = {-1234.5f, 87.0f, 4321.0f};
    // the compiled default: off = today's behaviour exactly (every hit local, nothing queued, no log)
    CHECK(!g_net_react && !net_react_wanted() && !net_react_hit(0x88, from, 3, 125, 0, 7, "blade", false) && NETR.tx.n == 0 && !strstr(g_log, "[react]"));
    CHECK(net_live_set("netreact", 1) && g_net_react && net_react_wanted() && strstr(g_log, "[react] on"));
    // own / quiet owner / not loaded / unknown / hid 0 (a spawned enemy): local, nothing sent
    CHECK(!net_react_hit(0x77, from, 3, 125, 0, 7, "blade", false) && !net_react_hit(0x99, from, 3, 125, 0, 7, "blade", false));
    CHECK(!net_react_hit(0xaa, from, 3, 125, 0, 7, "blade", false) && !net_react_hit(0x1234, from, 3, 125, 0, 7, "blade", false));
    CHECK(!net_react_hit(0, from, 4, 30, 0, 7, "thunder", false) && NETR.tx.n == 0 && NETR.st.hit_local == 5);
    // the puppet: no local reaction (true), one entry queued with what ah_hit would have used; a class-1 hit = nothing at all
    g_log[0] = 0;
    CHECK(net_react_hit(0x88, from, 3, 125, 0, 7, "blade", false) && NETR.tx.n == 1 && NETR.st.hit_send == 1);
    CHECK(strstr(g_log, "[react] tx hid=00000088 blade (blade) react 3 kb 125/0 f54 0x7 from -1234.5 87.0 4321.0: puppet here (owner player 77), no local reaction"));
    CHECK(net_react_hit(0x88, from, 1, 0, 0, 7, "blade", false) && NETR.tx.n == 1 && NETR.st.hit_skip == 1);
    float spell[3] = {10, 20, 30};
    CHECK(net_react_hit(0x88, spell, 4, 30, 0, 0x14, "thunder", true) && NETR.tx.n == 2 && strstr(g_log, "f54 0x14 form"));
    // the pump: one packet (2 entries), 3 copies with the SAME seq, 40 ms apart, then nothing
    net_react_pump(2000);
    CHECK(NETR.tx.n == 0 && NETR.st.tx_pkt == 1 && NETR.st.tx_send == 1);
    net_react_pump(2010);
    CHECK(NETR.st.tx_send == 1);
    net_react_pump(2000 + NET_EDMG_REP_MS), net_react_pump(2000 + 2 * NET_EDMG_REP_MS), net_react_pump(6000);
    CHECK(NETR.st.tx_send == 3 && NETR.nout == 0);
    NetReactEnt got[NET_REACT_MAX];
    int nent = 0;
    uint16_t sq = 0;
    uint8_t pl = 0;
    CHECK(react_rx(&rx, got, &nent, &sq, &pl) == 3 && nent == 2 && pl == 5);
    CHECK(got[0].hid == 0x88 && got[0].kind == NRK_BLADE && got[0].react == 3 && got[0].kb1 == 125 && got[0].f54 == 7 && got[0].flags == 0 && got[0].from[0] == from[0] && got[0].from[2] == from[2]);
    CHECK(got[1].kind == NRK_THUNDER && got[1].react == 4 && got[1].kb1 == 30 && got[1].f54 == 0x14 && got[1].flags == NRF_FORM && got[1].from[1] == 20);
    // 10 puppet hits in one frame = 2 packets (8 + 2)
    for (int i = 0; i < 10; i++) net_react_hit(0x88, from, 3, 125, 0, 7, "blade", false);
    net_react_pump(7000);
    CHECK(NETR.st.tx_pkt == 3 && NETR.nout == 2);
    // netreact 0: every hit local again, the queues emptied
    CHECK(net_live_set("netreact", 0) && !g_net_react && NETR.nout == 0 && NETR.tx.n == 0 && !net_react_hit(0x88, from, 3, 125, 0, 7, "blade", false));
    CHECK(net_live_set("netreact", 1));
    // loopback: queued hits are dropped, nothing goes out
    g_net_loop = true;
    net_react_hit(0x88, from, 3, 125, 0, 7, "blade", false);
    net_react_pump(8000);
    CHECK(NETR.st.tx_drop == 1 && NETR.st.tx_pkt == 3 && NETR.tx.n == 0);
    g_net_loop = false;
    // esync off: no puppets anywhere = every hit local
    g_net_esync = false;
    CHECK(!net_react_wanted() && !net_react_hit(0x88, from, 3, 125, 0, 7, "blade", false));
    g_net_esync = true;
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "[react] (on): hits on own / unsynced enemies") && strstr(g_log, "on puppets 13 sent + 1 skipped"));
    net_set_on(false);
    CHECK(NETR.tx.n == 0 && NETR.nout == 0 && !net_react_wanted());
    nsock_close(&rx);
    g_net_react = false;
}

// the owner: entries of known peers queued; played only for an enemy we own, have loaded and alive; repeats once; the rest counted
static struct { int n; uint64_t actor; float epos[3], from[3]; int kind, flags, react, kb1, f54; } g_rp;
static int g_rfind;
static bool rp_find(uint32_t hid, uint64_t *actor, float epos[3], int32_t *life, void *user) {
    (void)user;
    g_rfind++;
    if (hid == 0x66) return false;  // (ours in the table, but not in the enemy list now)
    *actor = 0x5000 + hid, *life = hid == 0x55 ? 0 : 12, epos[0] = 1, epos[1] = 2, epos[2] = (float)hid;
    return true;
}
static void rp_play(uint64_t actor, const float epos[3], const NetReactEnt *e, void *user) {
    (void)user;
    g_rp.n++, g_rp.actor = actor, memcpy(g_rp.epos, epos, 12), memcpy(g_rp.from, e->from, 12);
    g_rp.kind = e->kind, g_rp.flags = e->flags, g_rp.react = e->react, g_rp.kb1 = e->kb1, g_rp.f54 = e->f54;
}
static int react_send(NetSock *tx, uint32_t lo, uint8_t player, uint16_t seq, const NetReactEnt *e, int n, int copies, uint32_t recv_was, uint64_t now) {
    uint8_t pk[NET_PKT_MAX];
    int len = net_pack_react(player, seq, e, n, pk, sizeof pk);
    for (int r = 0; r < copies; r++) nsock_send(tx, lo, 47943, pk, len);
    for (int t = 0; t < 100 && NET.st.recv < recv_was + (uint32_t)copies; t++) { net_recv_all(now); if (NET.st.recv < recv_was + (uint32_t)copies) Sleep_ms(5); }
    return (int)(NET.st.recv - recv_was);
}
static void test_react_owner(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47943;
    net_set_on(true);
    CHECK(NET.on);
    NET.me = 5;
    NetSock tx, tx2;
    CHECK(nsock_open(&tx, 47942, false) && nsock_open(&tx2, 47944, false));
    g_net_esync = true, NETES.active = true, NETES.c.me = 5;
    es_put(0x77, true, 5, 1), es_put(0x66, true, 5, 1), es_put(0x55, true, 5, 1);  // ours (0x66: gone from the list, 0x55: dead)
    es_put(0x88, true, 77, 0);  // Zed's (a puppet here)
    memset(&g_rp, 0, sizeof g_rp), g_rfind = 0;
    float f[3] = {40, 6, -3};
    NetReactEnt e[5];
    e[0] = nr_ent_make(0x77, 3, 125, 0, 7, "blade", f, true);
    e[1] = nr_ent_make(0x88, 3, 125, 0, 7, "blade", f, false);
    e[2] = nr_ent_make(0x66, 4, 30, 0, 0x14, "thunder", f, false);
    e[3] = nr_ent_make(0x55, 4, 30, 0, 0x14, "thunder", f, false);
    e[4] = nr_ent_make(0x44, 11, -100, 45, 0xf, "wisdom", f, false);
    g_net_react = true;
    // a stranger (no HELLO): no slot, nothing taken; our own id: an echo
    CHECK(react_send(&tx, lo, 77, 10, e, 5, 1, NET.st.recv, 3000) == 1 && netslot_count(NET.slot, NET_MAX_PEERS) == 0 && NETR.st.rx_pkt == 0 && net_react_pending() == 0);
    CHECK(react_send(&tx2, lo, 5, 11, e, 5, 1, NET.st.recv, 3000) == 1 && NET.st.echo == 1 && NETR.st.rx_pkt == 0);
    uint8_t pk[NET_PKT_MAX];
    int hn = net_pack_hello(77, 1, "Zed", pk, sizeof pk);
    CHECK(nsock_send(&tx, lo, 47943, pk, hn) == hn);
    for (int t = 0; t < 100 && netslot_count(NET.slot, NET_MAX_PEERS) < 1; t++) { net_recv_all(3000); Sleep_ms(3); }
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1 && NET.slot[0].p.st == PEER_LIVE);
    // Zed's packet, 3 UDP copies: taken once, 5 entries queued (nothing played before the frame body runs)
    g_log[0] = 0;
    CHECK(react_send(&tx, lo, 77, 65535, e, 5, 3, NET.st.recv, 3000) == 3);
    CHECK(NETR.st.rx_pkt == 1 && NETR.st.rx_dup == 2 && NETR.st.rx_ent == 5 && net_react_pending() == 5 && g_rp.n == 0);
    CHECK(strstr(g_log, "[react] rx peer 1 (seq 65535) -> dup (a repeat copy)"));
    // the frame body: 0x77 played (ours, loaded, alive), 0x88 / 0x44 not ours, 0x66 not loaded, 0x55 dead
    g_log[0] = 0;
    CHECK(net_react_play(3010, rp_find, rp_play, NULL) == 1 && net_react_pending() == 0);
    CHECK(g_rp.n == 1 && g_rp.actor == 0x5077 && g_rp.epos[2] == (float)0x77 && g_rp.from[0] == 40 && g_rp.from[2] == -3 && g_rp.kind == NRK_BLADE && g_rp.flags == NRF_FORM);
    CHECK(g_rp.react == 3 && g_rp.kb1 == 125 && g_rp.f54 == 7 && !strcmp(net_react_what(g_rp.kind), "blade"));
    CHECK(NETR.st.played == 1 && NETR.st.not_owner == 2 && NETR.st.not_loaded == 1 && NETR.st.dead == 1 && g_rfind == 3);  // (no lookup for the ones we do not own)
    CHECK(strstr(g_log, "[react] rx peer 1 hid=00000077 blade react 3 kb 125/0 f54 0x7 form from 40.0 6.0 -3.0 -> played"));
    CHECK(strstr(g_log, "hid=00000088 blade react 3 kb 125/0 f54 0x7 from 40.0 6.0 -3.0 -> not owner (owner 77)") && strstr(g_log, "hid=00000044 other react 11 kb -100/45"));
    CHECK(strstr(g_log, "hid=00000066 thunder") && strstr(g_log, "-> not loaded here") && strstr(g_log, "hid=00000055 thunder react 4 kb 30/0 f54 0x14 from 40.0 6.0 -3.0 -> dead"));
    // the seq wraps (65535 -> 0): a new packet; an old copy of 65535 again: dup
    CHECK(react_send(&tx, lo, 77, 0, e, 1, 1, NET.st.recv, 3100) == 1 && NETR.st.rx_pkt == 2 && net_react_pending() == 1);
    CHECK(react_send(&tx, lo, 77, 65535, e, 1, 1, NET.st.recv, 3100) == 1 && NETR.st.rx_dup == 3 && net_react_pending() == 1);
    // not played in time (a menu): late
    CHECK(net_react_play(3100 + NR_RX_TTL_MS + 1, rp_find, rp_play, NULL) == 0 && NETR.st.late == 1 && g_rp.n == 1);
    // the owner changed between the packet and the frame (a hand-over): not owner, nothing played
    CHECK(react_send(&tx, lo, 77, 1, e, 1, 1, NET.st.recv, 3200) == 1);
    es_find(&NETES.c, 0x77)->owner = 77;
    CHECK(net_react_play(3210, rp_find, rp_play, NULL) == 0 && NETR.st.not_owner == 3);
    es_find(&NETES.c, 0x77)->owner = 5;
    // esync off here: we own nothing
    CHECK(react_send(&tx, lo, 77, 2, e, 1, 1, NET.st.recv, 3300) == 1);
    g_net_esync = false;
    CHECK(net_react_play(3310, rp_find, rp_play, NULL) == 0 && NETR.st.not_owner == 4);
    g_net_esync = true;
    // Zed is on another map (AREA): hidden, never queued
    NET.slot[0].hidden = true;
    g_log[0] = 0;
    CHECK(react_send(&tx, lo, 77, 3, e, 2, 1, NET.st.recv, 3400) == 1 && NETR.st.rx_hidden == 2 && net_react_pending() == 0);
    CHECK(strstr(g_log, "hid=00000077 blade react 3 f54 0x7 (seq 3) -> hidden (he is on another map)"));
    NET.slot[0].hidden = false;
    // a slot that is not a known peer (st NONE): unknown peer
    NET.slot[0].p.st = PEER_NONE;
    {
        uint8_t b[NET_PKT_MAX];
        int n = net_pack_react(77, 4, e, 1, b, sizeof b);
        net_react_recv(0, b, n, 3500);
    }
    CHECK(NETR.st.rx_unknown == 1 && net_react_pending() == 0);
    NET.slot[0].p.st = PEER_LIVE;
    // netreact 0: received entries dropped quietly; queued ones are cleared by the live switch
    CHECK(react_send(&tx, lo, 77, 5, e, 1, 1, NET.st.recv, 3600) == 1 && net_react_pending() == 1);
    CHECK(net_live_set("netreact", 0) && net_react_pending() == 0);
    g_log[0] = 0;
    CHECK(react_send(&tx, lo, 77, 6, e, 2, 1, NET.st.recv, 3700) == 1 && NETR.st.rx_off == 2 && net_react_pending() == 0 && !strstr(g_log, "[react]"));
    g_net_react = true;
    // a cut packet is bad at the header check; a whole one with only bad entries is a bad NET_REACT packet
    uint32_t bad = NET.st.bad;
    {
        int n = net_pack_react(77, 7, e, 1, pk, sizeof pk);
        nsock_send(&tx, lo, 47943, pk, n - 1);
        for (int t = 0; t < 100 && NET.st.bad == bad; t++) { net_recv_all(3800); if (NET.st.bad == bad) Sleep_ms(5); }
        CHECK(NET.st.bad == bad + 1 && NETR.st.rx_bad == 0);
        n = net_pack_react(77, 8, e, 1, pk, sizeof pk);
        net_w32f(pk + NET_HDR + 12, NAN);
        uint32_t r0 = NET.st.recv;
        nsock_send(&tx, lo, 47943, pk, n);
        for (int t = 0; t < 100 && NET.st.recv == r0; t++) { net_recv_all(3800); if (NET.st.recv == r0) Sleep_ms(5); }
        CHECK(NETR.st.rx_bad == 1 && NETR.st.rx_bad_ent == 1 && net_react_pending() == 0);
    }
    // a received reaction is never sent on
    CHECK(NETR.tx.n == 0 && NETR.nout == 0);
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "[react] (on)") && strstr(g_log, "played 1, not owner 4, not loaded 1, dead 1, late 1, other map 2, unknown peer 1, off 2"));
    net_set_on(false);
    nsock_close(&tx), nsock_close(&tx2);
    g_net_esync = false, g_net_react = false;
}

// ---- (s195) eshit / esdead: the live keys, the hit note glue, a dead player = "away" in the election ----
static void zed_snap(uint16_t seq, uint16_t flags, uint64_t now) {
    NetSnap sn;
    memset(&sn, 0, sizeof sn);
    sn.player = 77, sn.seq = seq, sn.flags = flags, sn.feet[0] = 48, sn.feet[1] = 6, sn.feet[2] = 3;
    peer_on_snap(&NET.slot[0].p, &sn, now);
}
static void test_eshit_glue(void) {
    reset_all();
    // the compiled defaults: hit claim off, hold 4000 ms, dead players count as before
    CHECK(!g_net_eshit && g_net_eshitms == ES_HIT_HOLD_MS && ES_HIT_HOLD_MS == 4000 && !g_net_esdead);
    CHECK(net_live_set("eshit", 1) && g_net_eshit && strstr(g_log, "[esync] hit claim on"));
    g_log[0] = 0;
    CHECK(net_live_set("eshit", 1) && !strstr(g_log, "[esync]"));  // (a live rewrite re-applies every line: no new line)
    CHECK(net_live_set("eshitms", 100) && g_net_eshitms == ES_HIT_HOLD_MIN && strstr(g_log, "[esync] hit hold 500 ms (clamped)"));
    CHECK(net_live_set("eshitms", 999999) && g_net_eshitms == ES_HIT_HOLD_MAX && net_live_set("eshitms", 2500) && g_net_eshitms == 2500 && strstr(g_log, "[esync] hit hold 2500 ms\n"));
    CHECK(net_live_set("esdead", 1) && g_net_esdead && strstr(g_log, "[esync] dead players away"));
    CHECK(net_live_set("esdead", 0) && !g_net_esdead && strstr(g_log, "[esync] dead players count as before"));
    CHECK(net_live_set("eshit", 0) && !g_net_eshit && strstr(g_log, "[esync] hit claim off"));
    // the hit note: esync off / not active / net off / hid 0 = nothing; else stored on the enemy, counted
    NET.on = true, NET.me = 5, NETES.c.me = 5;
    EsEnt *e = es_put(0x88, true, 77, 0);
    net_esync_note_hit(0x88);
    CHECK(!net_esync_hit_wanted() && e->hit_ms == 0 && NETES.c.st.hit_notes == 0);
    g_net_esync = true;
    net_esync_note_hit(0x88);
    CHECK(!net_esync_hit_wanted() && e->hit_ms == 0 && NETES.c.st.hit_notes == 0);  // (not active yet: no tick ran)
    NETES.active = true;
    net_esync_note_hit(0);
    CHECK(net_esync_hit_wanted() && NETES.c.st.hit_notes == 0);
    net_esync_note_hit(0x88);
    CHECK(e->hit_ms != 0 && NETES.c.st.hit_notes == 1);  // (eshit 0: stored all the same, only es_elect / es_step use it with eshit 1)
    NET.on = false;
    net_esync_note_hit(0x88);
    CHECK(NETES.c.st.hit_notes == 1);
    es_release_all(&NETES.c);
    // the tick hands the keys to the core; a dead peer (SNAP NF_DEAD) / me dead = "away" only with esdead 1
    uint64_t T = 700000;
    zed_slot("", T);
    g_net_eshitms = 2500;  // (zed_slot resets the keys)
    zed_snap(2, NF_DEAD, T);
    CHECK(players_now(T) == 2 && zed_away() == 0 && !NETES.c.hit_on && NETES.c.hit_hold_ms == 2500 && !NETES.c.pl[0].away);
    g_net_esdead = true, g_net_eshit = true;
    CHECK(players_now(T + 16) == 2 && zed_away() == 1 && NETES.c.hit_on && !NETES.c.pl[0].away);
    zed_snap(3, 0, T + 20);  // (he stands again)
    CHECK(players_now(T + 32) == 2 && zed_away() == 0);
    NET.dead = true;
    CHECK(players_now(T + 48) == 2 && NETES.c.pl[0].id == 5 && NETES.c.pl[0].away && zed_away() == 0);
    g_net_esdead = false;
    CHECK(players_now(T + 64) == 2 && !NETES.c.pl[0].away);
    NET.dead = false;
    zed_snap(4, NF_DEAD | NF_LOADING, T + 70);  // (loading still means no player at all)
    CHECK(players_now(T + 80) == 1);
    // net diag: the s195 line
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "[esync] hit claim on (hold 2500 ms): hits noted 0, hit claims 0") && strstr(g_log, "dead players count as before (set esdead 1)"));
    es_release_all(&NETES.c);
    NET.on = false, g_net_esync = false, g_net_eshit = false, g_net_eshitms = ES_HIT_HOLD_MS;
}

// (s195b) the claiming hit plays its reaction HERE: sora_airhold.h ah_hit notes the hit first (net_esync_note_hit: a qualifying hit
// claims at once), then asks netreact (net_react_hit): the enemy is ours now = local, no NET_REACT. A hit that does not qualify
// (owner HOT) or eshit 0: NET_REACT to the owner as before. (The two calls below are ah_hit's order.)
static void test_eshit_react(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47961;
    NetSock rx;
    CHECK(nsock_open(&rx, 47960, false) && net_tg_add(lo, 47960, true, 0));
    net_set_on(true);
    CHECK(NET.on);
    NET.me = 5, snprintf(NET.name, sizeof NET.name, "Alpha");
    g_net_esync = true, NETES.active = true, NETES.c.me = 5, g_net_react = true;
    g_net_eshit = true, NETES.c.hit_on = true;  // (net_esync_tick copies the key; no tick here)
    EsPlayer pl[2];
    memset(pl, 0, sizeof pl);
    pl[0].id = 5, snprintf(pl[0].name, sizeof pl[0].name, "Alpha"), pl[0].pos[0] = 40;
    pl[1].id = 77, snprintf(pl[1].name, sizeof pl[1].name, "Zed"), pl[1].pos[0] = 18;
    es_set_players(&NETES.c, pl, 2);
    uint64_t now = GetTickCount64();
    EsEnt *e = es_put(0x88, true, 77, 0), *h = es_put(0x99, true, 77, 0), *o = es_put(0xaa, true, 77, 0);
    e->have_pos = h->have_pos = o->have_pos = true, e->alive_ms = h->alive_ms = o->alive_ms = now;
    h->o_hot = h->o_held = true;  // (Zed keeps hitting 0x99)
    float from[3] = {1, 2, 3};
    g_log[0] = 0;
    // the claiming hit: ours at the note (brain told on), so netreact says local: no NET_REACT, ah_hit_ex plays it here
    CHECK(net_esync_note_hit(0x88) && e->owner == 5 && e->brain == 1 && g_es_brain_last == 1 && strstr(g_log, "owner Zed -> Alpha (hit: claim)"));
    CHECK(!net_react_hit(0x88, from, 3, 125, 0, 7, "blade", false) && NETR.tx.n == 0 && NETR.st.hit_local == 1 && NETR.st.hit_send == 0 && NETES.c.st.hit_sync == 1);
    // owner HOT: no claim, the reaction goes to him as before
    CHECK(!net_esync_note_hit(0x99) && h->owner == 77 && h->brain == 0 && net_react_hit(0x99, from, 3, 125, 0, 7, "blade", false) && NETR.tx.n == 1 && NETR.st.hit_send == 1);
    // eshit 0: exactly as before (a puppet hit sends)
    g_net_eshit = false, NETES.c.hit_on = false;
    CHECK(!net_esync_note_hit(0xaa) && o->owner == 77 && net_react_hit(0xaa, from, 4, 30, 0, 0x14, "thunder", false) && NETR.tx.n == 2 && NETR.st.hit_local == 1);
    // on the wire: one NET_REACT packet with 0x99 + 0xaa only
    net_react_pump(now);
    NetReactEnt got[NET_REACT_MAX];
    int nent = 0;
    uint16_t sq = 0;
    uint8_t who = 0;
    CHECK(react_rx(&rx, got, &nent, &sq, &who) >= 1 && nent == 2 && got[0].hid == 0x99 && got[1].hid == 0xaa && who == 5);
    CHECK(NETES.c.st.claims == 1 && NETES.c.st.hit_claims == 1 && NETES.c.st.hit_notes == 3);
    net_set_on(false);
    nsock_close(&rx);
    es_release_all(&NETES.c);
    g_net_esync = false, g_net_react = false, NETES.active = false;
}

// ---- (s289 fix 3a) mgelem's hit claim: the real sora_mgelem.h on the real esync / netreact glue above; sora.c's parts stubbed ----
// spell_hit calls mgelem_hit BEFORE ah_hit, and ah_hit makes the ESYNC hit claim: the FIRST Blizzard / Thunder on an enemy a friend's
// game runs saw his puppet and sent nothing to BotW. mgelemclaim 1: mgelem_hit makes that claim first. The calls in test_mgelem_claim
// are spell_hit's order: mgelem_hit, then ah_hit's net_esync_note_hit + net_react_hit.
enum { SPELL_FIRE, SPELL_BLIZZARD, SPELL_THUNDER, SPELL_CURE };
static const struct { const char *name; } KH_SPELLS[] = {{"fire"}, {"blizzard"}, {"thunder"}, {"cure"}};  // (sora.c's names)
static uint32_t ah_actor_hid(uint64_t a) { return a > 0x5000 && a < 0x6000 ? (uint32_t)(a - 0x5000) : 0; }  // (actor = 0x5000 + hid)
static struct { int n, el, owner, brain; uint64_t actor; } g_mel;  // the linkpos_enemy_element calls: what ESYNC said AT the call
static int fake_element(uint64_t actor, int el) {
    const EsEnt *e = es_find(&NETES.c, ah_actor_hid(actor));
    g_mel.n++, g_mel.el = el, g_mel.actor = actor, g_mel.owner = e ? e->owner : -2, g_mel.brain = e ? e->brain : -2;
    return 1;
}
#define GetModuleHandleA(n) NULL
#define GetProcAddress(m, n) (strcmp((n), "linkpos_enemy_element") ? NULL : (void *)fake_element)
#include "sora_mgelem.h"
#undef GetProcAddress
#undef GetModuleHandleA
static void test_mgelem_claim(void) {
    reset_all();
    memset(&g_mel, 0, sizeof g_mel);
    NET.on = true, NET.me = 5, snprintf(NET.name, sizeof NET.name, "Alpha");
    g_net_esync = true, NETES.active = true, NETES.c.me = 5, g_net_react = true;
    g_net_eshit = true, NETES.c.hit_on = true;  // (net_esync_tick copies the key; no tick here)
    EsPlayer pl[2];
    memset(pl, 0, sizeof pl);
    pl[0].id = 5, snprintf(pl[0].name, sizeof pl[0].name, "Alpha"), pl[0].pos[0] = 40;
    pl[1].id = 77, snprintf(pl[1].name, sizeof pl[1].name, "Zed"), pl[1].pos[0] = 18;
    es_set_players(&NETES.c, pl, 2);
    uint64_t now = GetTickCount64();
    EsEnt *a = es_put(0x88, true, 77, 0), *b = es_put(0xaa, true, 77, 0), *h = es_put(0x99, true, 77, 0), *q = es_put(0xbb, true, 77, 0);
    a->have_pos = b->have_pos = h->have_pos = q->have_pos = true;
    a->alive_ms = b->alive_ms = h->alive_ms = q->alive_ms = now;
    h->o_hot = h->o_held = true;  // (Zed keeps hitting 0x99)
    float from[3] = {1, 2, 3};
    // the compiled defaults: mgelem on, its lines on, mgelemclaim on (s290 flip); then the key off for the old-calls block
    CHECK(g_mgelem == 1 && g_mgelem_log == 1 && g_mgelem_claim == 1);
    CHECK(mgelem_live_set("mgelemclaim", 0) && g_mgelem_claim == 0 && strstr(g_log, "[sora] live: mgelemclaim 0 ("));
    // key off = the old calls exactly (bug 3a): a puppet, no note from mgelem, no exe call, the old line ...
    mgelem_hit(SPELL_BLIZZARD, 0x5088);
    CHECK(g_mel.n == 0 && a->owner == 77 && a->brain == 0 && a->hit_ms == 0 && NETES.c.st.hit_notes == 0);
    CHECK(strstr(g_log, "[sora] mgelem: blizzard hit 5088: puppet here (another game owns it): no BotW freeze reaction\n") != NULL);
    // ... then ah_hit's note claims it (local reaction, no NET_REACT): only the NEXT cast reaches BotW
    CHECK(net_esync_note_hit(0x88) && a->owner == 5 && a->brain == 1 && !net_react_hit(0x88, from, 3, 50, 0, 0x11, "blizzard", false));
    mgelem_hit(SPELL_BLIZZARD, 0x5088);
    CHECK(g_mel.n == 1 && g_mel.el == 3 && g_mel.actor == 0x5088 && strstr(g_log, "[sora] mgelem: blizzard hit 5088 -> BotW freeze reaction sent\n"));
    // the live key: one line when it changes, none on a rewrite; mgelem / mgelemlog stay sora.c's
    g_log[0] = 0;
    CHECK(mgelem_live_set("mgelemclaim", 1) && g_mgelem_claim == 1 && strstr(g_log, "[sora] live: mgelemclaim 1 ("));
    g_log[0] = 0;
    CHECK(mgelem_live_set("mgelemclaim", 7) && g_mgelem_claim == 1 && !g_log[0]);
    CHECK(!mgelem_live_set("mgelem", 0) && !mgelem_live_set("mgelemlog", 0) && !mgelem_live_set("mgelemclaimx", 1) && g_mgelem == 1 && g_mgelem_log == 1);
    // key on: the FIRST Thunder on 0xaa claims it inside mgelem_hit; ours + brain on BEFORE the exe call, the lines in that order
    uint32_t notes = NETES.c.st.hit_notes;
    g_log[0] = 0;
    mgelem_hit(SPELL_THUNDER, 0x50aa);
    CHECK(g_mel.n == 2 && g_mel.el == 4 && g_mel.actor == 0x50aa && g_mel.owner == 5 && g_mel.brain == 1);
    CHECK(b->owner == 5 && b->brain == 1 && g_es_brain_last == 1 && b->claim_from == 77 && NETES.c.st.hit_notes == notes + 1 && NETES.c.st.hit_sync == 2);
    const char *l1 = strstr(g_log, "[esync] hid=000000aa owner Zed -> Alpha (hit: claim)\n");
    const char *l2 = strstr(g_log, "[sora] mgelem: thunder hit 50aa: hit claim made here first (hid=000000aa was another game's, now ours): BotW shock here\n");
    const char *l3 = strstr(g_log, "[sora] mgelem: thunder hit 50aa -> BotW shock reaction sent\n");
    CHECK(l1 && l2 && l3 && l1 < l2 && l2 < l3);
    // ... ah_hit right after: its note is a no-op (ours), netreact says local: no NET_REACT, no second claim
    CHECK(!net_esync_note_hit(0xaa) && !net_react_hit(0xaa, from, 4, 30, 0, 0x14, "thunder", false));
    CHECK(NETR.tx.n == 0 && NETES.c.st.claims == 2 && NETES.c.st.hit_claims == 2 && NETES.c.st.hit_notes == notes + 2);
    // owner HOT (Zed keeps hitting 0x99): no claim = a puppet hit as before (no exe call), the reason in the line; ah_hit sends it to him
    g_log[0] = 0;
    mgelem_hit(SPELL_BLIZZARD, 0x5099);
    CHECK(g_mel.n == 2 && h->owner == 77 && h->brain == 0 && h->hit_ms != 0);
    CHECK(strstr(g_log, "[sora] mgelem: blizzard hit 5099: puppet here (another game owns it): no BotW freeze reaction (no hit claim: the owner still hits it (HOT))\n") != NULL);
    CHECK(!net_esync_note_hit(0x99) && net_react_hit(0x99, from, 3, 50, 0, 0x11, "blizzard", false) && NETR.tx.n == 1);
    // eshit 0: no claim either
    g_net_eshit = false, NETES.c.hit_on = false;
    g_log[0] = 0;
    mgelem_hit(SPELL_THUNDER, 0x50bb);
    CHECK(g_mel.n == 2 && q->owner == 77 && strstr(g_log, "no BotW shock reaction (no hit claim: eshit 0)\n"));
    g_net_eshit = true, NETES.c.hit_on = true;
    // banned (we yielded 0xbb to a claim a moment ago): no claim
    q->yield_ms = GetTickCount64();
    g_log[0] = 0;
    mgelem_hit(SPELL_THUNDER, 0x50bb);
    CHECK(g_mel.n == 2 && q->owner == 77 && strstr(g_log, "(no hit claim: a claim of it was refused / yielded lately)\n"));
    // mgelemlog 0: the same decision, no mgelem line (the [esync] claim line is esync's own)
    q->yield_ms = 0;
    g_mgelem_log = 0, g_log[0] = 0;
    mgelem_hit(SPELL_BLIZZARD, 0x50bb);
    CHECK(g_mel.n == 3 && g_mel.owner == 5 && q->owner == 5 && !strstr(g_log, "[sora] mgelem") && strstr(g_log, "(hit: claim)"));
    g_mgelem_log = 1;
    // single player (esync off, net off): no table read, no note, the exe call at once - the very same calls with the key off or on
    g_net_esync = false, NETES.active = false, NET.on = false;
    notes = NETES.c.st.hit_notes;
    for (int k = 0; k < 2; k++) {
        g_mgelem_claim = k;
        g_log[0] = 0;
        mgelem_hit(SPELL_BLIZZARD, 0x5077);
        CHECK(g_mel.n == 4 + k && g_mel.el == 3 && g_mel.actor == 0x5077 && NETES.c.st.hit_notes == notes);
        CHECK(!strcmp(g_log, "[sora] mgelem: blizzard hit 5077 -> BotW freeze reaction sent\n"));
    }
    // mgelem 0, Fire, Cure: nothing at all
    g_mgelem = 0;
    mgelem_hit(SPELL_BLIZZARD, 0x5077);
    g_mgelem = 1;
    mgelem_hit(SPELL_FIRE, 0x5077), mgelem_hit(SPELL_CURE, 0x5077);
    CHECK(g_mel.n == 5);
    es_release_all(&NETES.c);
    g_net_esync = false, g_net_react = false, NETES.active = false, g_net_eshit = false, g_mgelem_claim = 1;  // (s291) back to the compiled default
}

// ---- (s196) killsync: the kill list, catch-up asks / answers over real sockets, the apply scan (sora_net_kills.h) ----
static uint32_t g_kl_hids[64];
static int g_kl_n, g_kl_calls, g_moons_v = -1;
static int fake_loaded(uint32_t *h, int max) { g_kl_calls++; int n = g_kl_n < max ? g_kl_n : max; memcpy(h, g_kl_hids, sizeof *h * (size_t)n); return n; }
static int fake_moons(void) { return g_moons_v; }
// NET_KILLS packets waiting on rx (others skipped): up to max into m[]
static int kills_rx(NetSock *rx, NetKillsMsg *m, int max) {
    int c = 0, idle = 0;
    uint8_t got[NET_PKT_MAX + 64];
    for (int t = 0; t < 200 && c < max; t++) {
        int n = nsock_recv(rx, got, sizeof got, NULL, NULL);
        if (n <= 0) { if (++idle > 6) break; Sleep_ms(2); continue; }
        idle = 0;
        if (n > 3 && got[3] == NET_KILLS && net_unpack_kills(got, n, NULL, NULL, &m[c])) c++;
    }
    return c;
}
static void kills_slot(int k, uint32_t ip, uint16_t port, uint8_t player, const char *name, uint64_t joined) {  // (a peer slot as the receive makes it)
    NetPeerSlot *sl = &NET.slot[k];
    memset(sl, 0, sizeof *sl);
    sl->used = true, sl->ip = ip, sl->port = port, sl->joined_ms = sl->last_recv_ms = joined;
    peer_reset(&sl->p, player), peer_set_name(&sl->p, name), sl->p.st = PEER_LIVE, sl->p.last_ms = joined;
}
// Zed (the rx socket) sends one NET_KILLS packet to us and we receive it
static void kills_from(NetSock *tx, uint32_t lo, const uint8_t *b, int n, uint64_t now) {
    uint32_t r0 = NET.st.recv;
    CHECK(n > 0 && nsock_send(tx, lo, NET.port, b, n) == n);
    for (int t = 0; t < 100 && NET.st.recv == r0; t++) { net_recv_all(now); if (NET.st.recv == r0) Sleep_ms(3); }
}
static float g_kfeet[3] = {10, 20, 30};
static int kills_count(const char *h, const char *n) { int c = 0; for (const char *p = strstr(h, n); p; p = strstr(p + 1, n)) c++; return c; }

// killsync 0 (the compiled default until s197; now `set killsync 0`): own kills and EDMG kills are not recorded, a new peer is not
// asked, his ask is not answered, nothing NET_KILLS goes out, no "[kills]" line after net on but the diag one
static void test_kills_off(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47981;
    NetSock rx;
    CHECK(nsock_open(&rx, 47980, false));
    CHECK(g_net_kills && net_live_set("killsync", 0) && !g_net_kills && strstr(g_log, "[kills] kill sync off (set killsync 1)"));  // (s197: off by the key)
    net_set_on(true);
    NET.me = 5;
    CHECK(NET.on && !g_net_kills && kills_count(g_log, "[kills] kill sync OFF (set killsync 0: not the compiled default)") == 1);
    g_log[0] = 0;  // (from here on: no "[kills]" line at all)
    NETK.loaded = fake_loaded, NETK.moons_fn = fake_moons;
    uint64_t T = 3000000;
    kills_slot(0, lo, 47980, 77, "Zed", T);
    queue_hit(0xA1, 40, 0, 1);
    net_edmg_pump(T);
    uint8_t pk[NET_KILLS_PKT];
    NetEdEnt ed = {0xA2, 50, 0, 15, 1, NEDF_KILL};
    int n = net_pack_edmg(77, 9, &ed, 1, pk, sizeof pk);
    kills_from(&rx, lo, pk, n, T + 1);
    CHECK(g_nap == 1 && g_ap[0].hid == 0xA2 && g_ap[0].kill == 1);  // (the EDMG apply as before)
    g_kl_n = 1, g_kl_hids[0] = 0xA2, g_moons_v = 3;
    for (int i = 0; i < 5; i++) net_kills_tick(g_kfeet, T + 2 + 200 * i);
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 1, 0x4242, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk), T + 1100);
    for (int i = 0; i < 5; i++) net_kills_tick(g_kfeet, T + 1200 + 20 * i);
    NetKillsMsg m[4];
    CHECK(kills_rx(&rx, m, 4) == 0);
    CHECK(NETK.L.n == 0 && NETK.st.rx_off == 1 && NETK.st.ask_tx == 0 && NETK.st.part_tx == 0 && g_kl_calls == 0 && g_nap == 1);
    CHECK(!strstr(g_log, "[kills]"));
    net_diag_log();
    CHECK(strstr(g_log, "[kills] (OFF (set killsync 1))"));
    // (s197) `set killsync 1` again: the key's own line, and Zed (there all along) counts as new = asked at the next tick
    CHECK(net_live_set("killsync", 1) && g_net_kills && strstr(g_log, "[kills] kill sync on: placed enemies killed"));
    net_kills_tick(g_kfeet, T + 2000);
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK && NETK.st.ask_tx == 1 && strstr(g_log, "asking peer 1 \"Zed\""));
    net_set_on(false);
    nsock_close(&rx);
}

// (s197) killsync is ON with no live key: the compiled default (also what a DLL hot reload starts with). Net on says so in ONE
// line (per net on, never per frame); own kills are kept, a new peer is asked, his ask answered; `set killsync 1` changes nothing
static void test_kills_default_on(void) {
    reset_all();
    CHECK(NET_KILLS_DEFAULT && g_net_kills);
    CHECK(!NETK.moons_known && !NETK.idle && !NETK.want_all && NETK.L.n == 0);  // (what `set killsync 1` would set up = the zero state)
    for (int k = 0; k < NET_MAX_PEERS; k++) CHECK(NETK.joined[k] == 0);
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47987;
    NetSock rx;
    CHECK(nsock_open(&rx, 47986, false));
    net_set_on(true);
    NET.me = 5;
    const char *on_line = "[kills] kill sync on (the compiled default since s197, no live key needed; set killsync 0 to change it)";
    CHECK(NET.on && kills_count(g_log, on_line) == 1 && kills_count(g_log, "[kills]") == 1);
    CHECK(strstr(g_log, "[net] on: UDP port 47987") < strstr(g_log, on_line));  // (right after the "[net] on:" line)
    NETK.loaded = fake_loaded, NETK.moons_fn = fake_moons, g_moons_v = 1, g_kl_n = 0, g_kl_calls = 0;
    uint64_t T = 6000000;
    for (int i = 0; i < 300; i++) net_kills_tick(g_kfeet, T + 16 * (uint64_t)i);  // (5 s of frames alone: no more lines, nothing out)
    NetKillsMsg m[8];
    CHECK(kills_count(g_log, "[kills]") == 1 && kills_rx(&rx, m, 4) == 0 && NETK.st.ask_tx == 0 && NETK.moons_known && NETK.moons == 1);
    CHECK(net_live_set("killsync", 1) && g_net_kills && kills_count(g_log, "[kills]") == 1);  // (a no-op now: no line)
    queue_hit(0xA5, 40, 0, 1);
    net_edmg_pump(T + 5000);
    CHECK(NETK.L.n == 1 && NETK.L.hid[0] == 0xA5 && NETK.st.own == 1);
    kills_slot(0, lo, 47986, 77, "Zed", T + 5000);
    net_kills_tick(g_kfeet, T + 5010);
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK && NETK.st.ask_tx == 1);
    uint8_t pk[NET_KILLS_PKT];
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 3, 0x2525, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk), T + 5020);
    net_kills_tick(g_kfeet, T + 5021);
    int c = kills_rx(&rx, m, 4), parts = 0;
    for (int i = 0; i < c; i++) parts += m[i].op == NKO_PART && m[i].nonce == 0x2525 && m[i].k == 1 && m[i].hid[0] == 0xA5;
    CHECK(parts == 1 && NETK.st.part_tx == 1);
    // net off -> on: one more line (not per frame), the list kept
    net_set_on(false);
    net_set_on(true);
    CHECK(kills_count(g_log, on_line) == 2 && NETK.L.n == 1);
    net_diag_log();
    CHECK(strstr(g_log, "[kills] (on): list 1"));
    net_set_on(false);
    nsock_close(&rx);
}

static void test_kills_glue(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47983;
    NetSock rx;
    CHECK(nsock_open(&rx, 47982, false));
    net_set_on(true);
    NET.me = 5;
    NETK.loaded = fake_loaded, NETK.moons_fn = fake_moons, g_moons_v = 2, g_kl_n = 0, g_kl_calls = 0;
    CHECK(g_net_kills && strstr(g_log, "[kills] kill sync on (the compiled default since s197"));  // (s197: on with no live key)
    uint64_t T = 4000000;
    NetKillsMsg m[64];
    uint8_t pk[NET_KILLS_PKT];
    // alone (no slot, no pin): an own kill is still recorded (and dropped from sending as ever)
    queue_hit(0xD1, 40, 0, 1), queue_hit(0xD2, 40, 10, 0), queue_hit(0, 40, 0, 1);
    net_edmg_pump(T);
    CHECK(NETK.L.n == 1 && NETK.L.hid[0] == 0xD1 && NETK.L.src[0] == KSRC_OWN && NETK.L.nwait == 0 && NETED.st.tx_drop == 3 && NETK.st.own == 1);
    queue_hit(0xD9, 40, 0, 1), snprintf(g_fq[g_nfq - 1].name, sizeof g_fq[0].name, "Animal_Boar_A");  // (an animal: not kept)
    net_edmg_pump(T + 1);
    CHECK(NETK.L.n == 1 && ks_find(&NETK.L, 0xD9) < 0 && NETED.st.tx_drop == 4);
    // a peer slot appears: asked at once (to his address only), the next ask only KS_REASK_MS later
    kills_slot(0, lo, 47982, 77, "Zed", T);
    net_kills_tick(g_kfeet, T + 10);
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK && m[0].tag == 0 && m[0].have == 0 && m[0].nonce == NETK.ask[0].nonce && m[0].nonce);
    uint32_t nonce = m[0].nonce;
    net_kills_tick(g_kfeet, T + 10 + KS_REASK_MS - 1);
    CHECK(kills_rx(&rx, m, 4) == 0);
    net_kills_tick(g_kfeet, T + 10 + KS_REASK_MS);
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].nonce == nonce && NETK.st.ask_tx == 2);
    CHECK(m[0].moon == NET_KILLS_MOON_NONE);  // (s197: no Blood Moon seen in this session = "send everything")
    // his answer: 111 kills in 2 parts, part 1 first (reordered), part 1 again (a dup); then part 0: done
    uint32_t h[NET_KILLS_CHUNK];
    uint16_t ag[NET_KILLS_CHUNK];
    for (int i = 0; i < NET_KILLS_CHUNK; i++) h[i] = 0xB001u + (uint32_t)i, ag[i] = 30;
    uint32_t h2[5] = {0xB0A1, 0xB0A2, 0xB0A3, 0xB0A4, 0xD1};  // (0xD1: ours too)
    kills_from(&rx, lo, pk, net_pack_kills_part(77, 5, nonce, 0x0707, 1, 2, h2, ag, 5, pk, sizeof pk), T + 2000);
    kills_from(&rx, lo, pk, net_pack_kills_part(77, 6, nonce, 0x0707, 1, 2, h2, ag, 5, pk, sizeof pk), T + 2001);
    CHECK(NETK.L.n == 5 && NETK.st.part_dup == 1 && !NETK.ask[0].done);
    kills_from(&rx, lo, pk, net_pack_kills_part(77, 7, nonce, 0x0707, 0, 2, h, ag, NET_KILLS_CHUNK, pk, sizeof pk), T + 2002);
    CHECK(NETK.ask[0].done && NETK.L.n == 111 && NETK.L.nwait == 110 && NETK.st.ask_done == 1 && NETK.st.hid_rx == 111 && NETK.st.hid_new == 110);
    CHECK(strstr(g_log, "catch-up from peer 1 \"Zed\": 111 kill(s) in 2 part(s), 110 new to us, 0 from before our last Blood Moon"));
    int ib = ks_find(&NETK.L, 0xB001);
    CHECK(ib >= 0 && NETK.L.kt[ib] == (int64_t)(T + 2002) - 30999 && NETK.L.kt[ks_find(&NETK.L, 0xD1)] == (int64_t)T);  // (his age; ours stays newest)
    net_kills_tick(g_kfeet, T + 2500);
    CHECK(kills_rx(&rx, m, 4) == 0 && NETK.st.ask_tx == 2);  // (done: no more asks, also when the next one would have been due)
    // the apply scan: two of them loaded and alive here (+ one not on the list): kill applied, dealt 0; not while not driven
    g_kl_n = 3, g_kl_hids[0] = 0xB001, g_kl_hids[1] = 0xC000, g_kl_hids[2] = 0xB0A4;
    g_nap = 0, g_ap_ret = 1, g_kl_calls = 0;
    net_kills_tick(NULL, T + 3000);
    CHECK(g_kl_calls == 0 && g_nap == 0);
    net_kills_tick(g_kfeet, T + 3001);
    CHECK(g_kl_calls == 1 && g_nap == 2 && g_ap[0].hid == 0xB001 && g_ap[0].dealt == 0 && g_ap[0].kill == 1 && g_ap[1].hid == 0xB0A4 && g_ap[1].kill == 1);
    CHECK(NETK.st.applied == 2 && NETK.st.ap_queued == 2 && NETK.L.nwait == 108 && strstr(g_log, "hid=0000b001 (catch-up) is loaded here and alive: kill applied -> queued"));
    net_kills_tick(g_kfeet, T + 3001 + KS_SCAN_MS - 1);
    CHECK(g_kl_calls == 1);
    net_kills_tick(g_kfeet, T + 3001 + KS_SCAN_MS);
    CHECK(g_kl_calls == 2 && g_nap == 2);  // (scanned, but inside KS_REAPPLY_MS)
    CHECK(!strstr(g_log, "(again"));
    CHECK(net_live_set("killslog", 1) && g_net_kills_log);  // (a repeat apply is logged only with killslog 1)
    net_kills_tick(g_kfeet, T + 3001 + KS_REAPPLY_MS);
    CHECK(g_nap == 4 && NETK.st.applied == 4 && strstr(g_log, "(again: it was still alive)"));
    net_live_set("killslog", 0);
    // an EDMG kill from Zed: applied by EDMG as ever; pending there = waiting here, queued = done here; a hit (no kill) is not a kill
    NetEdEnt ed[3] = {{0xE1, 50, 0, 15, 1, NEDF_KILL}, {0xE2, 5, 20, 15, 1, 0}, {0xE3, 50, 0, 15, 1, NEDF_KILL}};
    g_ap_ret = 2;
    kills_from(&rx, lo, pk, net_pack_edmg(77, 20, ed, 1, pk, sizeof pk), T + 9000);
    g_ap_ret = 1;
    kills_from(&rx, lo, pk, net_pack_edmg(77, 21, ed + 1, 2, pk, sizeof pk), T + 9001);
    int ie1 = ks_find(&NETK.L, 0xE1), ie3 = ks_find(&NETK.L, 0xE3);
    CHECK(ie1 >= 0 && ie3 >= 0 && ks_find(&NETK.L, 0xE2) < 0 && NETK.L.applied[ie1] == 0 && NETK.L.applied[ie3] && NETK.st.edmg == 2 && NETK.L.n == 113);
    CHECK(NETK.L.kt[ie1] == (int64_t)(T + 9000) && NETK.L.kt[ie3] == (int64_t)(T + 9001));  // (a live EDMG kill: killed now)
    // his ask: our 113 kills in 2 parts, in our list's order, with their ages; his re-ask with part 0 in: only part 1 again
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 30, 0x5555, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk), T + 9100);
    CHECK(NETK.st.ask_rx == 1 && NETK.st.ans_new == 1 && strstr(g_log, "peer 1 \"Zed\" asks for our kill list (he saw no Blood Moon): 113 of our 113 kill(s) are after it, in 2 part(s)"));
    net_kills_tick(g_kfeet, T + 9101);
    int c = kills_rx(&rx, m, 8);
    CHECK(c == 2 && m[0].op == NKO_PART && m[0].nonce == 0x5555 && m[0].i == 0 && m[0].n == 2 && m[0].k == NET_KILLS_CHUNK && m[1].i == 1 && m[1].k == 7);
    CHECK(m[0].hid[0] == 0xD1 && m[0].hid[1] == 0xB0A1 && m[1].hid[6] == 0xE3 && m[0].tag && m[0].tag == m[1].tag && NETK.st.part_tx == 2);
    CHECK(m[0].age[0] == 9 && m[0].age[1] == 38 && m[1].age[6] == 0);  // (D1: ours, 9.1 s; B0A1: his 30 s + 7.1 s + the rounding; E3: just now)
    uint16_t tag = m[0].tag;
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 31, 0x5555, tag, 1, NET_KILLS_MOON_NONE, pk, sizeof pk), T + 9200);
    net_kills_tick(g_kfeet, T + 9201);
    CHECK(kills_rx(&rx, m, 8) == 1 && m[0].i == 1 && m[0].tag == tag && NETK.st.ans_new == 1 && NETK.st.part_tx == 3);
    // our save is loaded: the list goes, every peer is asked again with a NEW nonce; a part of the old ask is stale
    net_kills_on_load(2);
    CHECK(NETK.L.n == 0 && NETK.st.clr_load == 1 && strstr(g_log, "[kills] save loaded (slot 2): forgot 113 kill(s)"));
    net_kills_tick(g_kfeet, T + 9300);
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK && m[0].nonce != nonce && m[0].have == 0 && strstr(g_log, "(our save was loaded, nonce"));
    CHECK(m[0].moon == NET_KILLS_MOON_NONE && g_reset_calls == 0);  // (a load is not a Blood Moon; the exe reset at a load is sora_levels.h's)
    uint32_t nonce2 = m[0].nonce;
    kills_from(&rx, lo, pk, net_pack_kills_part(77, 40, nonce, 0x0707, 0, 2, h, ag, NET_KILLS_CHUNK, pk, sizeof pk), T + 9301);
    CHECK(NETK.L.n == 0 && NETK.st.part_stale == 1);
    kills_from(&rx, lo, pk, net_pack_kills_part(77, 41, nonce2, 0x0708, 0, 1, h2, ag, 5, pk, sizeof pk), T + 9302);
    CHECK(NETK.L.n == 5 && NETK.ask[0].done && NETK.st.ask_done == 2);
    // a Blood Moon in this game: the count went up = the list goes (the first count was adopted: no clear for it); (s197 S1) the
    // exe's pending map goes with it; (M1) "my last moon" = this tick
    CHECK(NETK.moons_known && NETK.moons == 2 && NETK.st.clr_moon == 0 && !NETK.moon_seen);
    g_moons_v = 3;
    net_kills_tick(g_kfeet, T + 9302 + KS_MOON_MS);
    CHECK(NETK.L.n == 0 && NETK.st.clr_moon == 1 && strstr(g_log, "Blood Moon in this game (count 2 -> 3): forgot 5 kill(s)"));
    CHECK(NETK.moon_seen && NETK.moon_t == T + 9302 + KS_MOON_MS && g_reset_calls == 1 && NETK.st.exe_reset == 1);
    CHECK(strstr(g_log, "[kills] Blood Moon in this game (count 2 -> 3): the exe's waiting remote hits were dropped too (3, 2 of them kills"));
    g_moons_v = -1;  // (no world: nothing)
    net_kills_tick(g_kfeet, T + 9302 + 2 * KS_MOON_MS);
    CHECK(NETK.moons == 3 && NETK.st.clr_moon == 1 && g_reset_calls == 1);
    // killsclear (one-shot): the list and the catch-up in flight go; (s197 S1) the exe reset too. (His ask comes 2.3 s after
    // the last snapshot for him: s197 S3 lets a new one be taken.)
    uint64_t Tk = T + 9100 + KS_ANS_NEW_MS + 200;
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 50, 0x6666, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk), Tk);
    CHECK(NETK.st.ans_new == 2 && NETK.ans[0].active);
    queue_hit(0xD7, 40, 0, 1);
    net_edmg_pump(Tk + 1);
    CHECK(NETK.L.n == 1);
    CHECK(net_live_set("killsclear", 1) && NETK.L.n == 0 && NETK.st.clr_key == 1 && strstr(g_log, "set killsclear: forgot 1 kill(s)") && g_reset_calls == 2);
    CHECK(net_live_set("killsclear", 0) && NETK.st.clr_key == 1 && g_reset_calls == 2);
    net_kills_tick(g_kfeet, Tk + 2);
    CHECK(kills_rx(&rx, m, 4) == 0);  // (the answer in flight was dropped with the list: he asks again)
    // the exe has shared HP off: apply -1 = logged once, idle (no more applies / asks); the diag says so
    queue_hit(0xD8, 40, 0, 1);
    net_edmg_pump(T + 9500);
    int ix = ks_find(&NETK.L, 0xD8);
    CHECK(ix >= 0);
    NETK.L.applied[ix] = 0, NETK.L.nwait++;  // (as if it were a catch-up)
    g_kl_n = 1, g_kl_hids[0] = 0xD8, g_ap_ret = -1, g_nap = 0;
    net_kills_tick(g_kfeet, T + 20000);
    net_kills_tick(g_kfeet, T + 30000);
    CHECK(NETK.idle && g_nap == 1 && kills_count(g_log, "the exe has shared HP off") == 1);
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "[kills] (on, IDLE: exe shared HP off): list 1 (own 1, EDMG 0, catch-up 0; full refused 0, crowded 0), waiting 1"));
    // loopback: no asks / answers
    g_ap_ret = 1, NETK.idle = false;
    g_net_loop = true;
    memset(NETK.joined, 0, sizeof NETK.joined);
    net_kills_tick(g_kfeet, T + 40000);
    CHECK(kills_rx(&rx, m, 4) == 0);
    g_net_loop = false;
    // killsync 0: the list goes, his ask is not answered
    CHECK(net_live_set("killsync", 0) && !g_net_kills && NETK.L.n == 0 && strstr(g_log, "kill sync off"));
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 60, 0x7777, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk), T + 41000);
    net_kills_tick(g_kfeet, T + 41001);
    CHECK(kills_rx(&rx, m, 4) == 0 && NETK.st.rx_off == 1);
    net_set_on(false);
    nsock_close(&rx);
    g_ap_ret = 1;
}

// (point 7) a DLL hot reload wipes every static: the new copy turns net on (killsync on by default since s197, no key), Zed's next HELLO makes
// his slot again = a new slot = we ask him, and his answer brings the list back
static void test_kills_hot_reload(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47985;
    NetSock rx;
    CHECK(nsock_open(&rx, 47984, false));
    net_set_on(true);  // (the new copy: NET and NETK all zero, g_net_kills back at its compiled default ON: s197, no live key)
    NET.me = 5;
    CHECK(g_net_kills && kills_count(g_log, "[kills] kill sync on (the compiled default since s197") == 1);
    NETK.loaded = fake_loaded, NETK.moons_fn = fake_moons, g_moons_v = 4;
    uint64_t T = 5000000;
    net_kills_tick(g_kfeet, T);
    NetKillsMsg m[8];
    CHECK(kills_rx(&rx, m, 4) == 0 && netslot_count(NET.slot, NET_MAX_PEERS) == 0);
    uint8_t pk[NET_KILLS_PKT];
    kills_from(&rx, lo, pk, net_pack_hello(77, 900, "Zed", pk, sizeof pk), T + 10);  // (his HELLO: his slot is made)
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1 && NET.slot[0].port == 47984);
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 902, 0x3131, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk), T + 11);  // (his ask right behind it, before our tick)
    net_kills_tick(g_kfeet, T + 20);
    int c = kills_rx(&rx, m, 4), ia = -1, ip = -1;
    for (int i = 0; i < c; i++) { if (m[i].op == NKO_ASK) ia = i; else ip = i; }
    CHECK(c == 2 && ia >= 0 && ip >= 0 && strstr(g_log, "asking peer 1 \"Zed\""));  // (we ask him, and his ask is answered: not wiped by the join)
    CHECK(ip >= 0 && m[ip].nonce == 0x3131 && m[ip].n == 1 && m[ip].k == 0);
    // (s197 M1) the reload wiped "my last Blood Moon": the ask says none seen = he sends everything, also kills of not-known age
    CHECK(ia >= 0 && m[ia].moon == NET_KILLS_MOON_NONE && !NETK.moon_seen);
    uint32_t h[3] = {0xF1, 0xF2, 0xF3};
    kills_from(&rx, lo, pk, net_pack_kills_part(77, 901, ia >= 0 ? m[ia].nonce : 0, 0x0101, 0, 1, h, NULL, 3, pk, sizeof pk), T + 30);
    CHECK(NETK.L.n == 3 && NETK.ask[0].done && NETK.moons == 4 && NETK.st.clr_moon == 0);  // (the env-kept count is adopted, no clear)
    CHECK(NETK.L.kt[0] == KS_KT_OLD && NETK.st.hid_old == 0);
    net_set_on(false);
    nsock_close(&rx);
}

// (s197 review M1 + S1) the Blood Moon in THIS game sets "my last moon"; my asks carry its age; a catch-up drops kills from before
// it (also ones a slow / buggy answerer still sends), my answer to a peer holds back kills older than HIS moon; the exe reset runs
// at the moon (and at killsclear); an exe without the export is logged once; a moon while killsync was off is seen when it is on again
static void test_kills_moon_glue(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47991;
    NetSock rx;
    CHECK(nsock_open(&rx, 47990, false));
    net_set_on(true);
    NET.me = 5;
    NETK.loaded = fake_loaded, NETK.moons_fn = fake_moons, g_moons_v = 5, g_kl_n = 0, g_kl_calls = 0;
    uint64_t T = 7000000;
    NetKillsMsg m[8];
    uint8_t pk[NET_KILLS_PKT];
    net_kills_tick(g_kfeet, T);  // (count 5 adopted)
    queue_hit(0xA1, 40, 0, 1), queue_hit(0xA2, 40, 0, 1);
    net_edmg_pump(T + 100);
    CHECK(NETK.L.n == 2 && !NETK.moon_seen);
    // the Blood Moon: list gone, moon time = this tick, the exe reset
    g_moons_v = 6;
    net_kills_tick(g_kfeet, T + 1000);
    CHECK(NETK.L.n == 0 && NETK.moon_seen && NETK.moon_t == T + 1000 && g_reset_calls == 1 && NETK.st.clr_moon == 1);
    queue_hit(0xA3, 40, 0, 1);
    net_edmg_pump(T + 5000);  // (after it: kept)
    // Zed appears 59 s after our moon: our ask says so
    kills_slot(0, lo, 47990, 77, "Zed", T + 60000);
    net_kills_tick(g_kfeet, T + 60010);
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK && m[0].moon == 59);
    uint32_t nonce = m[0].nonce;
    // his answer: 70 s old (before our moon), 30 s, not known, 58 s (inside the slack after our moon), 56 s (just after it)
    uint32_t h[5] = {0xC1, 0xC2, 0xC3, 0xC4, 0xC5};
    uint16_t ag[5] = {70, 30, NET_KILLS_AGE_OLD, 58, 56};
    kills_from(&rx, lo, pk, net_pack_kills_part(77, 9, nonce, 0x0303, 0, 1, h, ag, 5, pk, sizeof pk), T + 60020);
    CHECK(NETK.ask[0].done && NETK.L.n == 3 && ks_find(&NETK.L, 0xA3) >= 0 && ks_find(&NETK.L, 0xC2) >= 0 && ks_find(&NETK.L, 0xC5) >= 0);
    CHECK(ks_find(&NETK.L, 0xC1) < 0 && ks_find(&NETK.L, 0xC3) < 0 && ks_find(&NETK.L, 0xC4) < 0 && NETK.st.hid_old == 3);
    CHECK(strstr(g_log, "catch-up from peer 1 \"Zed\": 5 kill(s) in 1 part(s), 2 new to us, 3 from before our last Blood Moon (dropped)"));
    // his ask: his last moon 40 s ago: of our 3 only 0xC2 (killed ~32 s ago) goes, with its age
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 10, 0x4444, 0, 0, 40, pk, sizeof pk), T + 61000);
    CHECK(strstr(g_log, "peer 1 \"Zed\" asks for our kill list (his last Blood Moon 40 s ago): 1 of our 3 kill(s) are after it, in 1 part(s)"));
    net_kills_tick(g_kfeet, T + 61001);
    int c = kills_rx(&rx, m, 4), got = -1;
    for (int i = 0; i < c; i++) if (m[i].op == NKO_PART) got = i;
    CHECK(got >= 0 && m[got].nonce == 0x4444 && m[got].k == 1 && m[got].hid[0] == 0xC2 && m[got].age[0] == 31);
    // a peer with no moon gets all 3
    kills_from(&rx, lo, pk, net_pack_kills_ask(77, 11, 0x4445, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk), T + 61000 + KS_ANS_NEW_MS);
    net_kills_tick(g_kfeet, T + 61001 + KS_ANS_NEW_MS);
    c = kills_rx(&rx, m, 4), got = -1;
    for (int i = 0; i < c; i++) if (m[i].op == NKO_PART) got = i;
    CHECK(got >= 0 && m[got].nonce == 0x4445 && m[got].k == 3);
    // moon then reload: the load's ask still carries the moon's age (a load is not a moon)
    net_kills_on_load(1);
    net_kills_tick(g_kfeet, T + 70000);
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK && m[0].moon == 69 && m[0].nonce != nonce);
    // killsclear: the exe reset too; an exe without linkpos_edmg_reset: said once, nothing else breaks
    CHECK(net_live_set("killsclear", 1) && g_reset_calls == 2 && NETK.st.exe_reset == 2);
    NETED.reset = NULL;
    g_log[0] = 0;
    g_moons_v = 7;
    net_kills_tick(g_kfeet, T + 80000);
    CHECK(NETK.st.clr_moon == 2 && NETK.moon_t == T + 80000 && kills_count(g_log, "has no linkpos_edmg_reset") == 1 && g_reset_calls == 2);
    CHECK(net_live_set("killsclear", 1) && kills_count(g_log, "has no linkpos_edmg_reset") == 1);
    // a Blood Moon while killsync is off: seen at the first count read after `set killsync 1` (late = the safe side)
    NETED.reset = fake_reset;
    CHECK(net_live_set("killsync", 0) && !g_net_kills);
    g_moons_v = 8;
    net_kills_tick(g_kfeet, T + 90000);  // (off: nothing read)
    CHECK(NETK.moons == 7 && NETK.moon_t == T + 80000);
    CHECK(net_live_set("killsync", 1) && g_net_kills);
    net_kills_tick(g_kfeet, T + 95000);
    CHECK(NETK.moons == 8 && NETK.st.clr_moon == 3 && NETK.moon_t == T + 95000 && g_reset_calls == 3);
    g_log[0] = 0;
    net_diag_log();
    CHECK(strstr(g_log, "last Blood Moon 0 s ago") && strstr(g_log, "before our Blood Moon 3") && strstr(g_log, "(exe reset 3)"));
    net_set_on(false);
    nsock_close(&rx);
}

// (s197 review S2) kills are recorded and applied only in the open world (sora_world_open() == 1; 0 / -1 / no hook = not), never a
// Stal (`_Bone`), never an EDMG kill from a peer on another map; a catch-up is still taken in a shrine (it is about the open world)
static void test_kills_open_world(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47993;
    NetSock rx;
    CHECK(nsock_open(&rx, 47992, false));
    net_set_on(true);
    NET.me = 5;
    NETK.loaded = fake_loaded, NETK.moons_fn = fake_moons, g_moons_v = 1, g_kl_n = 0, g_kl_calls = 0;
    uint64_t T = 8000000;
    uint8_t pk[NET_KILLS_PKT];
    kills_slot(0, lo, 47992, 77, "Zed", T);
    net_kills_tick(g_kfeet, T);
    NetKillsMsg m[4];
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK);
    // in a shrine (0), no world (-1), no hook: own kills and Zed's EDMG kills are not kept
    int vs[3] = {0, -1, 1};
    for (int v = 0; v < 3; v++) {
        g_open_v = vs[v];
        if (v == 2) NETK.open_fn = NULL;
        queue_hit(0xA0 + (uint32_t)v, 40, 0, 1);
        net_edmg_pump(T + 10 + (uint64_t)v);
        NetEdEnt ed = {0xB0 + (uint32_t)v, 50, 0, 15, 1, NEDF_KILL};
        kills_from(&rx, lo, pk, net_pack_edmg(77, (uint16_t)(30 + v), &ed, 1, pk, sizeof pk), T + 20 + (uint64_t)v);
    }
    CHECK(NETK.L.n == 0 && NETK.st.not_open == 6 && g_nap == 3);  // (the EDMG applies themselves as ever)
    NETK.open_fn = fake_open, g_open_v = 1;
    // a Stal: not kept (the name rule); any other Enemy_*: kept
    queue_hit(0xA5, 40, 0, 1), snprintf(g_fq[g_nfq - 1].name, sizeof g_fq[0].name, "Enemy_Bokoblin_Bone_Junior");
    queue_hit(0xA6, 40, 0, 1), snprintf(g_fq[g_nfq - 1].name, sizeof g_fq[0].name, "Enemy_Lizalfos_Junior");
    net_edmg_pump(T + 100);
    CHECK(NETK.L.n == 1 && ks_find(&NETK.L, 0xA6) == 0 && ks_find(&NETK.L, 0xA5) < 0);
    // Zed on another map (AREA hidden): his EDMG kill is not kept; on ours: kept
    NET.slot[0].hidden = true;
    NetEdEnt ed2 = {0xB7, 50, 0, 15, 1, NEDF_KILL};
    kills_from(&rx, lo, pk, net_pack_edmg(77, 40, &ed2, 1, pk, sizeof pk), T + 200);
    CHECK(ks_find(&NETK.L, 0xB7) < 0 && NETK.st.not_open == 7);
    NET.slot[0].hidden = false;
    ed2.hid = 0xB8;
    kills_from(&rx, lo, pk, net_pack_edmg(77, 41, &ed2, 1, pk, sizeof pk), T + 201);
    CHECK(ks_find(&NETK.L, 0xB8) >= 0 && NETK.L.n == 2);
    // a catch-up while in a shrine: taken (the list is about the open world); the apply scan waits for the open world
    g_open_v = 0;
    uint32_t h[2] = {0xC1, 0xC2};
    uint16_t ag[2] = {3, 4};
    kills_from(&rx, lo, pk, net_pack_kills_part(77, 50, m[0].nonce, 0x0909, 0, 1, h, ag, 2, pk, sizeof pk), T + 300);
    CHECK(NETK.ask[0].done && NETK.L.n == 4);
    g_kl_n = 2, g_kl_hids[0] = 0xC1, g_kl_hids[1] = 0xA6, g_nap = 0, g_kl_calls = 0;
    for (int i = 0; i < 5; i++) net_kills_tick(g_kfeet, T + 400 + 200 * (uint64_t)i);
    CHECK(g_kl_calls == 0 && g_nap == 0);
    g_open_v = -1;
    net_kills_tick(g_kfeet, T + 2000);
    CHECK(g_kl_calls == 0 && g_nap == 0);
    g_open_v = 1;
    net_kills_tick(g_kfeet, T + 2200);
    CHECK(g_kl_calls == 1 && g_nap == 1 && g_ap[0].hid == 0xC1);  // (0xA6: ours, seen dead here = inside KS_REAPPLY_MS)
    net_set_on(false);
    nsock_close(&rx);
}

// (s197 review S3 / S4) a flood of asks from one peer: one new snapshot per KS_ANS_NEW_MS, one line; asks from many peers: the line
// is rate limited; a crafted answer: one snapshot restart followed, the second ends the ask (logged once); one answer adds at most
// KS_ASK_NEW_MAX new kills (logged once; list full = new kills refused, the enemies stay alive)
static void test_kills_flood_caps(void) {
    reset_all();
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47995;
    NetSock rx;
    CHECK(nsock_open(&rx, 47994, false));
    net_set_on(true);
    NET.me = 5;
    uint64_t T = 9000000;
    uint8_t pk[NET_KILLS_PKT];
    queue_hit(0xA1, 40, 0, 1);
    net_edmg_pump(T);
    kills_slot(0, lo, 47994, 77, "Zed", T);
    net_kills_tick(g_kfeet, T);
    NetKillsMsg m[64];
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK);
    uint32_t ours = m[0].nonce;
    g_log[0] = 0;
    // S3: 30 asks with new nonces in 1 s: one snapshot, one line, the rest counted "too soon"
    for (int i = 0; i < 30; i++) {
        int n = net_pack_kills_ask(77, (uint16_t)(100 + i), 0x7000u + (uint32_t)i, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk);
        net_kills_recv(0, pk, n, T + 10 + 33 * (uint64_t)i);
    }
    CHECK(NETK.st.ans_new == 1 && NETK.st.ans_later == 29 && kills_count(g_log, "asks for our kill list") == 1 && NETK.ans[0].nonce == 0x7000);
    // its re-ask (the same nonce, part 0 in) is served at once; a new nonce after KS_ANS_NEW_MS is a new snapshot
    int n = net_pack_kills_ask(77, 200, 0x7000, NETK.ans[0].tag, 0, NET_KILLS_MOON_NONE, pk, sizeof pk);
    net_kills_recv(0, pk, n, T + 1100);
    CHECK(NETK.st.ans_later == 29 && NETK.ans[0].active);
    n = net_pack_kills_ask(77, 201, 0x7100, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk);
    net_kills_recv(0, pk, n, T + 10 + KS_ANS_NEW_MS);
    CHECK(NETK.st.ans_new == 2 && NETK.ans[0].nonce == 0x7100);
    // the line itself (belt and braces: with NET_MAX_PEERS 3 the snapshot limit alone keeps it to 3 lines per 2 s): 12 new snapshots
    // in the same 2 s (the snapshot timer wound back by hand) = 8 lines + one "not logged" line
    g_log[0] = 0;
    for (int k = 0; k < 12; k++) {
        NETK.ans[0].t_new = 0;
        n = net_pack_kills_ask(77, (uint16_t)(210 + k), 0x8000u + (uint32_t)k, 0, 0, NET_KILLS_MOON_NONE, pk, sizeof pk);
        net_kills_recv(0, pk, n, T + 4100 + (uint64_t)k);  // (a fresh log window: the last line was at T + 2010)
    }
    CHECK(kills_count(g_log, "asks for our kill list") == NET_LOGRATE_BURST && kills_count(g_log, "more kill-list asks in the next") == 1);
    CHECK(NETK.st.ans_new == 14 && NETK.ask_log.quiet == 12 - NET_LOGRATE_BURST);
    net_kills_tick(g_kfeet, T + 4200);
    while (kills_rx(&rx, m, 64) > 0) {}
    // S4: our ask to Zed (nonce `ours`): tag 1 parts, then tag 2 (one restart: followed), then tag 3 = capped, logged once
    g_log[0] = 0;
    uint32_t h[NET_KILLS_CHUNK];
    uint16_t ag[NET_KILLS_CHUNK];
    for (int i = 0; i < NET_KILLS_CHUNK; i++) h[i] = 0x01000000u + (uint32_t)i, ag[i] = 1;
    n = net_pack_kills_part(77, 300, ours, 1, 0, 3, h, ag, 2, pk, sizeof pk);
    net_kills_recv(0, pk, n, T + 4000);
    n = net_pack_kills_part(77, 301, ours, 2, 0, 3, h + 2, ag, 2, pk, sizeof pk);
    net_kills_recv(0, pk, n, T + 4001);
    CHECK(NETK.ask[0].restarts == 1 && NETK.ask[0].active && NETK.L.n == 5);
    for (int t = 3; t < 10; t++) {
        n = net_pack_kills_part(77, (uint16_t)(300 + t), ours, (uint16_t)t, 0, 3, h + 10, ag, 5, pk, sizeof pk);
        net_kills_recv(0, pk, n, T + 4000 + (uint64_t)t);
    }
    CHECK(!NETK.ask[0].active && NETK.ask[0].capped && NETK.st.part_cap == 1 && NETK.st.part_stale == 6 && NETK.L.n == 5);
    CHECK(kills_count(g_log, "his answer changed / grew past what one answer can be") == 1);
    // S4: one answer with more than KS_ASK_NEW_MAX new kills: the rest refused, one line; the list keeps working
    net_kills_on_load(3);
    net_kills_tick(g_kfeet, T + 5000);
    CHECK(kills_rx(&rx, m, 4) == 1 && m[0].op == NKO_ASK);
    uint32_t nn = m[0].nonce;
    g_log[0] = 0;
    for (int p = 0; p < 64; p++) {
        for (int i = 0; i < NET_KILLS_CHUNK; i++) h[i] = 0x02000000u + (uint32_t)(p * NET_KILLS_CHUNK + i);
        n = net_pack_kills_part(77, (uint16_t)(400 + p), nn, 7, p, 64, h, ag, NET_KILLS_CHUNK, pk, sizeof pk);
        net_kills_recv(0, pk, n, T + 5100 + (uint64_t)p);
    }
    CHECK(NETK.ask[0].done && NETK.L.n == KS_ASK_NEW_MAX && NETK.ask[0].refused == (uint32_t)(64 * NET_KILLS_CHUNK - KS_ASK_NEW_MAX));
    CHECK(kills_count(g_log, "new kills in one answer: the rest is not taken") == 1);
    queue_hit(0xA9, 40, 0, 1);
    net_edmg_pump(T + 6000);
    CHECK(NETK.L.n == KS_ASK_NEW_MAX + 1);  // (own kills still kept)
    net_set_on(false);
    nsock_close(&rx);
}

// (s292 udpfollow, sora_net_roomnote.h) 1. netkeepalive: with no feet (title / first load) our HELLO round is 1 s, else 5 s as
// before; why it matters: a friend who only HELLOs every 5 s flips PEER_LIVE <-> PEER_FADING here (the lab's flap), every 1 s
// he stays live. 2. "<name> joined the room" / "<name> left the room": once per slot, BYE and time-out, waits while a note shows,
// stale ones dropped, nothing on our own net off.
static char g_rn_hud[16][112];
static int g_rn_nhud;
static bool g_rn_busy;
static void rn_hud(const char *t) {
    if (g_rn_nhud < 16) snprintf(g_rn_hud[g_rn_nhud], sizeof g_rn_hud[0], "%s", t);
    g_rn_nhud++;
}
static bool rn_busy(void) { return g_rn_busy; }
static int rn_flaps(Bot *b, uint64_t *now, int every_ms, int ms) {  // ticks (100 ms) the slot was not live while he HELLOs every every_ms
    int bad = 0;
    for (int t = 0; t < ms; t += 100) {
        if (t % every_ms == 0) bot_hello(b, 47860, "Kairi", NULL, 0), Sleep_ms(3);
        net_tick(NULL, *now += 100);
        bad += !(NET.slot[0].used && NET.slot[0].p.st == PEER_LIVE);
    }
    return bad;
}
static void test_room_notes_keepalive(void) {
    reset_all();
    memset(&NRN, 0, sizeof NRN);
    NU.hud_pend[0] = 0;  // (an earlier test's waiting note would come first)
    g_nudp_hud = rn_hud, g_net_note_busy = rn_busy, g_rn_nhud = 0, g_rn_busy = false, g_net_keepalive = 0;
    uint64_t now = 100000;
    Bot B;
    CHECK(bot_open(&B, 47861, 31));
    NET.port = 47860;
    CHECK(net_tg_add(g_lo, 47861, true, 0));
    net_set_on(true);
    CHECK(NET.on);
    NET.me = 200;
    net_name_set("Me");
    bot_hello(&B, 47860, "Kairi", NULL, 0);
    for (int i = 0; i < 60 && !(NET.slot[0].used && NET.slot[0].p.name[0]); i++) Sleep_ms(5), net_tick(NULL, now += 10);
    CHECK(NET.slot[0].used && !strcmp(NETP(0).name, "Kairi"));
    net_tick(NULL, now += 10);
    if (g_rn_nhud != 1) printf("  (room notes: %d shown: \"%s\" \"%s\")\n", g_rn_nhud, g_rn_hud[0], g_rn_hud[1]);
    CHECK(g_rn_nhud == 1 && !strcmp(g_rn_hud[0], "Kairi joined the room") && strstr(g_log, "[net] room note: Kairi joined the room"));
    for (int i = 0; i < 5; i++) bot_hello(&B, 47860, "Kairi", NULL, 0), Sleep_ms(3), net_tick(NULL, now += 10);
    CHECK(g_rn_nhud == 1 && NRN.joined == 1);  // (once per slot)
    // 1. key off (the compiled default): no feet + a live friend = the next HELLO round in 5 s, as before
    CHECK(g_net_keepalive == 0);
    NET.next_hello = 0, net_tick(NULL, now += 10);
    CHECK(NET.next_hello == now + NET_HELLO_LIVE_MS);
    g_log[0] = 0;
    CHECK(nrn_live_set("netkeepalive", 1) && g_net_keepalive == 1 && strstr(g_log, "[net] keepalive on"));
    g_log[0] = 0;
    CHECK(nrn_live_set("netkeepalive", 1) && !g_log[0]);  // (a rewrite with the same value: no line)
    CHECK(!nrn_live_set("netkeepalivex", 1));
    NET.next_hello = 0, net_tick(NULL, now += 10);
    CHECK(NET.next_hello == now + NET_HELLO_MS);  // (no feet: every 1 s)
    NET.next_hello = 0, net_tick(k_feet, now += 10);
    CHECK(NET.next_hello == now + NET_HELLO_LIVE_MS);  // (in the world: SNAPs flow, 5 s as before)
    // the receiver's side of it: a friend with no SNAP who HELLOs every 5 s fades here between them (the flap), every 1 s never
    CHECK(rn_flaps(&B, &now, 5000, 20000) > 50);
    CHECK(rn_flaps(&B, &now, 1000, 20000) == 0);
    CHECK(NRN.joined == 1 && g_rn_nhud == 1);  // (fading is no leave)
    // 2. BYE while another note shows: waits, then shows
    g_rn_busy = true;
    bot_bye(&B, 47860), Sleep_ms(5);
    for (int i = 0; i < 20 && NET.slot[0].used; i++) net_tick(NULL, now += 10), Sleep_ms(2);
    CHECK(!NET.slot[0].used && NRN.left == 1 && NRN.nq == 1 && g_rn_nhud == 1);
    g_rn_busy = false;
    net_tick(NULL, now += 10);
    CHECK(g_rn_nhud == 2 && !strcmp(g_rn_hud[1], "Kairi left the room"));
    // the time-out (10 s quiet) is a leave too; the slot is new: joined again
    bot_hello(&B, 47860, "Kairi", NULL, 0);
    for (int i = 0; i < 60 && !NET.slot[0].used; i++) Sleep_ms(5), net_tick(NULL, now += 10);
    net_tick(NULL, now += 10);
    CHECK(g_rn_nhud == 3 && !strcmp(g_rn_hud[2], "Kairi joined the room"));
    for (int i = 0; i < 120 && NET.slot[0].used; i++) net_tick(NULL, now += 100);
    CHECK(!NET.slot[0].used && strstr(g_log, "timed out (10 s quiet)"));
    net_tick(NULL, now += 10);
    // (neon s304-5) first 10 s timeout also queues the one-time Tailscale / firewall HUD hint right behind "left the room"
    CHECK(g_rn_nhud == 5 && !strcmp(g_rn_hud[3], "Kairi left the room") &&
          !strcmp(g_rn_hud[4], "No answer from Kairi: check Tailscale is on and the firewall allowed Savage Wind") && NRN.left == 2 && NRN.timeout_hints == 1);
    // a note that waits longer than NRN_STALE_MS is dropped; our own net off says nothing
    g_rn_busy = true;
    bot_hello(&B, 47860, "Kairi", NULL, 0);
    for (int i = 0; i < 60 && !NET.slot[0].used; i++) Sleep_ms(5), net_tick(NULL, now += 10);
    CHECK(NET.slot[0].used && NRN.nq == 1);
    for (int i = 0; i < 8; i++) bot_hello(&B, 47860, "Kairi", NULL, 0), Sleep_ms(2), net_tick(NULL, now += 2000);
    CHECK(NRN.nq == 0 && NRN.dropped == 1 && g_rn_nhud == 5);
    g_rn_busy = false;
    net_set_on(false);
    net_tick(NULL, now += 10);
    CHECK(!NET.on && NRN.left == 2 && NRN.nq == 0 && g_rn_nhud == 5);
    g_log[0] = 0;
    nrn_diag();
    CHECK(strstr(g_log, "room notes: joined 3, left 2, shown 5, dropped 1, waiting 0; keepalive on"));
    nsock_close(&B.s);
    g_nudp_hud = NULL, g_net_note_busy = NULL, g_net_keepalive = 0;
    memset(&NRN, 0, sizeof NRN);
}

// (s197 review S5) the NET_REACT receive lines a peer can drive are rate limited (8 per 2 s each, then one "not logged" line),
// counted in `net diag`; a fresh window logs again
static void test_react_log_rate(void) {
    reset_all();
    g_net_react = true;
    uint32_t lo;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    kills_slot(0, lo, 47996, 77, "Zed", 1000);
    float f[3] = {1, 2, 3};
    NetReactEnt e[NET_REACT_MAX];
    for (int i = 0; i < NET_REACT_MAX; i++) e[i] = nr_ent_make(0x100 + (uint32_t)i, 3, 125, 0, 7, "blade", f, false);
    uint8_t pk[NET_PKT_MAX];
    int n = net_pack_react(77, 9, e, 1, pk, sizeof pk);
    net_react_recv(0, pk, n, 2000);
    g_log[0] = 0;
    for (int i = 0; i < 40; i++) net_react_recv(0, pk, n, 2001 + (uint64_t)i);  // (40 repeat copies)
    CHECK(NETR.st.rx_dup == 40 && kills_count(g_log, "-> dup (a repeat copy)") == NET_LOGRATE_BURST && kills_count(g_log, "more repeat copies") == 1);
    // bad packets (every entry bad)
    uint8_t bad[NET_PKT_MAX];
    memcpy(bad, pk, (size_t)n), memset(bad + NET_HDR, 0, 4);
    g_log[0] = 0;
    for (int i = 0; i < 30; i++) net_react_recv(0, bad, n, 2100 + (uint64_t)i);
    CHECK(NETR.st.rx_bad == 30 && kills_count(g_log, "-> bad (") == NET_LOGRATE_BURST && kills_count(g_log, "more bad packets") == 1);
    // he is on another map: 3 packets of 8 entries = 24 dropped entries, 8 lines
    NET.slot[0].hidden = true;
    g_log[0] = 0;
    for (int i = 0; i < 3; i++) {
        int m = net_pack_react(77, (uint16_t)(20 + i), e, NET_REACT_MAX, pk, sizeof pk);
        net_react_recv(0, pk, m, 2200 + (uint64_t)i);
    }
    CHECK(NETR.st.rx_hidden == 24 && kills_count(g_log, "hidden (he is on another map)") == NET_LOGRATE_BURST && kills_count(g_log, "more dropped entries") == 1);
    // a new window: logged again
    g_log[0] = 0;
    net_react_recv(0, bad, n, 2100 + NET_LOGRATE_MS);
    CHECK(kills_count(g_log, "-> bad (") == 1);
    // the played / dropped lines of the frame body: 16 queued, 8 lines (none of them ours: not owner)
    NET.slot[0].hidden = false;
    for (int i = 0; i < 2; i++) {
        int m = net_pack_react(77, (uint16_t)(40 + i), e, NET_REACT_MAX, pk, sizeof pk);
        net_react_recv(0, pk, m, 9000);
    }
    g_log[0] = 0;
    CHECK(net_react_pending() == 16 && net_react_play(9001, NULL, NULL, NULL) == 0);
    CHECK(kills_count(g_log, "-> not owner") == NET_LOGRATE_BURST && kills_count(g_log, "more received reactions") == 1);
    g_log[0] = 0;
    net_react_diag();
    uint32_t q = NETR.log_bad.quiet + NETR.log_dup.quiet + NETR.log_rx.quiet + NETR.log_play.quiet;
    CHECK(q == (40 - 8) + (30 - 8) + (24 - 8) + (16 - 8));
    char want[64];
    snprintf(want, sizeof want, "log lines not written (rate limit) %u", q);
    CHECK(strstr(g_log, want) != NULL);
    g_net_react = false;
}

// (s292 mpcore) the UDP path with a room key, through the real net_tick / net_recv_all / net_send_to: frames + tags,
// the release in message 1, a reliable packet resent until acked, a reliable STORY in, a wrong key / an old raw
// packet refused (rel_test.c has the rest: loss, the room's leader, simulated copies)
// (s292 crypt) A bot is a real v16 copy: its handshake towards us (message 1 -> our C -> message 1 with the cookie -> our Y =
// its key), ours towards it (our message 1 -> its Y = our key, which it opens our frames with)
typedef struct {
    NetSock s; uint16_t port; uint32_t ctr; uint8_t last[NUF_MAX]; int nlast;
    const NetKey *k; const char *rel; NuhInit hi; bool hi_on, tx_ok, rx_ok, sp_set;
    uint8_t sp[NNS_DH], rs[NNS_DH], rs2[NNS_DH];  // (s293 mpsec5) the bot's static key (one per bot); ours as its handshakes saw it
    uint32_t sess, run, rx_sess, our_run;  // his key's session, his run id; our key's session, our run id (our reliable stream)
    uint8_t noise[NUF_H_NOISE], tx[NNS_KEY], rx[NNS_KEY], rx_e[NUF_E], y[NUF_Y_LEN];
    uint64_t ck;  // the cookie we gave his address
    char our_rel[NUF_REL_MAX + 1];  // our release, as our message 1 said it
} KBot;
static bool kbot_open(KBot *b, uint16_t port) { memset(b, 0, sizeof *b), b->port = port; return nsock_open(&b->s, port, false); }
static bool kbot_send(KBot *b, const uint8_t *f, int fn) { return fn > 0 && nsock_send(&b->s, g_lo, 47970, f, fn) == fn; }
static void kbot_start(KBot *b, const NetKey *k, uint32_t sess, const char *rel) {  // his new handshake towards us
    uint8_t e[NNS_DH];
    nudp_random(e, NNS_DH);
    b->k = k, b->sess = sess, b->rel = rel;
    if (!b->run) b->run = sess ^ 0x5a5a0000u;
    if (!b->sp_set) nudp_random(b->sp, NNS_DH), b->sp_set = true;
    b->hi_on = nuh_start(&b->hi, k, b->sp, sess, rel, b->run, e, b->noise);
}
static bool kbot_h(KBot *b) {
    uint8_t f[NUF_MAX];
    return kbot_send(b, f, nuf_pack_h(b->k, b->sess, b->rel, b->ck, b->noise, f, (int)sizeof f));
}
// one frame of ours to the bot: our C / Y for his handshake and our message 1 (his Y) taken here. -> NUFV_OK + v: a transport
// frame opened with our key towards him (into pt), or a C / Y / H; else the refusal
static int kbot_take(KBot *b, const uint8_t *buf, int n, NufView *v, uint8_t *pt) {
    int r = nuf_peek(buf, n, v);
    if (r != NUFV_OK) return r;
    if (nuf_transport(v->kind)) return b->rx_ok && v->sess == b->rx_sess ? nuf_open_t(b->rx, buf, n, v, pt) : NUFV_BAD_TAG;
    if ((r = nuf_open_m(b->k, buf, n, v)) != NUFV_OK) return r;
    if (v->kind == NUF_C && v->why == NUFC_PROVE && b->hi_on && v->sess == b->sess) b->ck = v->cookie, kbot_h(b);
    else if (v->kind == NUF_Y && b->hi_on && v->sess == b->sess && nuh_finish(&b->hi, b->k, v, b->tx, b->rs)) b->hi_on = false, b->tx_ok = true, b->ctr = 0;
    else if (v->kind == NUF_H) {
        snprintf(b->our_rel, sizeof b->our_rel, "%s", v->rel);
        if (b->rx_ok && v->sess == b->rx_sess && !memcmp(v->noise, b->rx_e, NUF_E)) kbot_send(b, b->y, NUF_Y_LEN);  // (ours again: the same Y)
        else {
            uint8_t e[NNS_DH], y[NUF_Y_NOISE];
            nudp_random(e, NNS_DH);
            if (!b->sp_set) nudp_random(b->sp, NNS_DH), b->sp_set = true;
            if (nuh_answer(b->k, b->sp, v, e, &b->our_run, b->rx_e, b->rs2, y, b->rx)) {
                b->rx_ok = true, b->rx_sess = v->sess;
                nuf_pack_y(b->k, v->sess, y, b->y, NUF_Y_LEN);
                kbot_send(b, b->y, NUF_Y_LEN);
            }
        }
    }
    return NUFV_OK;
}
static void kbot_poll(KBot *b) {
    static uint8_t buf[NUF_MAX + 64], pt[NUF_MAX + 64];
    NufView v;
    int n;
    while ((n = nsock_recv(&b->s, buf, (int)sizeof buf, NULL, NULL)) > 0) kbot_take(b, buf, n, &v, pt);
}
// his U / R frame under his key (R: seq, base 0), naming our session towards him; V when he holds our cookie for his address
static bool kbot_frame(KBot *b, int kind, uint16_t seq, const uint8_t *in, int n) {
    if (!b->tx_ok) return false;
    if (kind == NUF_U && b->ck) kind = NUF_V;
    int fn = nuf_pack_t(b->tx, kind, b->sess, seq, 0, b->ck, in, n, b->last, (int)sizeof b->last, b->rx_ok ? b->rx_sess : 0, ++b->ctr);
    b->nlast = fn;
    return kbot_send(b, b->last, fn);
}
// the next frame of `kind` to the bot (NUF_U = a U or a V; other frames taken / dropped), <= 0.5 s; inner copied to out
static bool kbot_wait(KBot *b, int kind, NufView *v, uint8_t *out, int *nout) {
    static uint8_t buf[NUF_MAX + 64], pt[NUF_MAX + 64];
    for (int t = 0; t < 100; t++) {
        int n;
        while ((n = nsock_recv(&b->s, buf, (int)sizeof buf, NULL, NULL)) > 0)
            if (kbot_take(b, buf, n, v, pt) == NUFV_OK && (v->kind == kind || (kind == NUF_U && v->kind == NUF_V))) {
                if (out && v->ninner > 0) memcpy(out, v->inner, (size_t)v->ninner);
                if (nout) *nout = v->ninner;
                return true;
            }
        Sleep_ms(5);
    }
    return false;
}
// his join: his handshake (message 1 every 4th tick until our Y), then (hello) his HELLO every tick until we hold `slots` slots
static bool kbot_join(KBot *b, const NetKey *k, uint32_t sess, const char *rel, const uint8_t *hello, int hn, int slots, uint64_t *now) {
    kbot_start(b, k, sess, rel);
    for (int i = 0; i < 60; i++) {
        if (!b->tx_ok) { if (i % 4 == 0) kbot_h(b); }
        else if (!hello || netslot_count(NET.slot, NET_MAX_PEERS) >= slots) return true;
        else kbot_frame(b, NUF_U, 0, hello, hn);
        Sleep_ms(5);
        net_tick(k_feet, *now += 60);
        Sleep_ms(5);
        kbot_poll(b);
    }
    return b->tx_ok && (!hello || netslot_count(NET.slot, NET_MAX_PEERS) >= slots);
}
// (s309 duel UDP gap) NET_DUEL on the keyed UDP path (every GitHub room), through the real net_tick / net_recv_all / net_send_to:
// a reliable type (Melty's split: an event), so our duel packet goes as an R frame and sora_net_duel.h keeps no copies of its
// own (net_rel_path); his duel packet in an R frame is queued for du_frame ONCE, also when the same frame number comes again
// (his resend before our ack reached him). With `set netrel 0` the duel's own copies come back (a U frame + DU_RESENDS more).
static void test_duel_keyed_udp(void) {
#ifndef __linux__
    reset_all();
    memset(&NETD, 0, sizeof NETD);
    bool duel_was = g_duel;
    g_duel = true;
    uint64_t now = 800000;  // (before test_keyed_udp's 900000: its clock must not go back)
    g_nudp_raw = false;
    nudp_key_line("lab key 1 long");
    NU.release_read = true;
    snprintf(NU.release, sizeof NU.release, "0.3.0-alpha");
    NetKey kb;
    nkey_derive(&kb, "lab key 1 long");
    KBot B;
    nsock_parse_ip("127.0.0.1", &g_lo);
    CHECK(kbot_open(&B, 47976));
    NET.port = 47970;
    CHECK(net_tg_add(g_lo, 47976, true, 0));
    net_set_on(true);
    NET.me = 200;
    uint8_t p[NET_PKT_MAX], got[NET_PKT_MAX];
    int n = net_pack_hello(31, 1, "Bee", p, (int)sizeof p), gn = 0;
    CHECK(kbot_join(&B, &kb, 0x58, "0.3.0-alpha", p, n, 1, &now));
    int k = net_slot_at(g_lo, 47976);
    CHECK(k >= 0 && nudp_rel_type(NET_DUEL) && net_rel_path() && net_duel_slot_ok(k));
    for (int i = 0; i < 20 && !B.rx_ok; i++) NET.next_hello = 0, net_tick(k_feet, now += 60), Sleep_ms(5), kbot_poll(&B);  // (our key towards him)
    CHECK(B.rx_ok);
    // ours: an ANSWER to him = an R frame; no own copy kept
    NetDuelMsg m;
    memset(&m, 0, sizeof m);
    m.op = NDO_ANSWER, m.id = 0x77, m.ans = DUA_BUSY;
    CHECK(net_duel_send(k, &m, now));
    NufView v;
    bool r = false;
    for (int i = 0; i < 30 && !r; i++) r = kbot_wait(&B, NUF_R, &v, got, &gn) && gn == NET_DUEL_ANSWER_LEN && got[3] == NET_DUEL;
    CHECK(r);
    int left = 0;
    for (int i = 0; i < NETD_RS; i++) left += NETD.rs[i].left;
    CHECK(left == 0 && NETD.st.tx[NDO_ANSWER] == 1);
    // his ASK in an R frame, the same one twice: queued once
    NetDuelMsg a;
    memset(&a, 0, sizeof a);
    a.op = NDO_ASK, a.id = 0x99, a.target = NET.me;
    n = net_pack_duel(31, 5, &a, p, (int)sizeof p);
    CHECK(n == NET_DUEL_HEAD && kbot_frame(&B, NUF_R, 0, p, n));
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    CHECK(kbot_frame(&B, NUF_R, 0, p, n));
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    CHECK(NETD.nq == 1 && NETD.st.rx[NDO_ASK] == 1 && NETD.q[0].k == k && NETD.q[0].m.op == NDO_ASK && NETD.q[0].m.id == 0x99);
    // his HIT next (seq 1): in order behind it, queued
    a.op = NDO_HIT, a.id = 0x99, a.hseq = 1, a.power = 10;
    n = net_pack_duel(31, 6, &a, p, (int)sizeof p);
    CHECK(n == NET_DUEL_HIT_LEN && kbot_frame(&B, NUF_R, 1, p, n));
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    CHECK(NETD.nq == 2 && NETD.q[1].m.op == NDO_HIT && NETD.st.bad == 0);
    // netrel 0 (lab only): no reliable layer, so the duel keeps its own DU_RESENDS copies (a U / V frame now)
    g_net_rel = 0;
    CHECK(!net_rel_path());
    m.id = 0x78;
    CHECK(net_duel_send(k, &m, now));
    r = false;
    for (int i = 0; i < 30 && !r; i++) r = kbot_wait(&B, NUF_U, &v, got, &gn) && gn == NET_DUEL_ANSWER_LEN && got[3] == NET_DUEL;
    CHECK(r);
    left = 0;
    for (int i = 0; i < NETD_RS; i++) left += NETD.rs[i].left;
    CHECK(left == DU_RESENDS);
    g_net_rel = 1;
    net_set_on(false);
    nsock_close(&B.s);
    crypto_wipe(&B, sizeof B);
    nudp_key_line("");
    g_nudp_raw = true;
    g_duel = duel_was;
    memset(&NETD, 0, sizeof NETD);
#endif
}
static void test_keyed_udp(void) {
#ifndef __linux__
    reset_all();
    uint64_t now = 900000;
    g_nudp_raw = false;
    nudp_key_line("lab key 1 long");
    NU.release_read = true;
    snprintf(NU.release, sizeof NU.release, "0.3.0-alpha");
    CHECK(strstr(g_log, "room key set by the live file") && !strstr(g_log, "lab key 1"));  // (s293 mpsec5: 12+ characters)
    NetKey kb, kw;
    nkey_derive(&kb, "lab key 1 long"), nkey_derive(&kw, "lab key 2 long");
    KBot B, Wr, Ol;
    nsock_parse_ip("127.0.0.1", &g_lo);
    CHECK(kbot_open(&B, 47971) && kbot_open(&Wr, 47972) && kbot_open(&Ol, 47973));
    NET.port = 47970;
    CHECK(net_tg_add(g_lo, 47971, true, 0));
    net_set_on(true);
    CHECK(NET.on && strstr(g_log, "room key set: only copies") && !strstr(g_log, "(room "));  // (s292 mpsec L6: no key bits logged)
    NET.me = 200;
    // B joins: his handshake (his release in his message 1), then his HELLO under his key: a slot, his release said once
    // (HUD line waits for the warp HUD)
    uint8_t p[NET_PKT_MAX], got[NET_PKT_MAX];
    int n = net_pack_hello(31, 1, "Bee", p, (int)sizeof p), gn = 0;
    CHECK(kbot_join(&B, &kb, 0x55, "0.3.1-alpha", p, n, 1, &now));
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 1 && !strcmp(NETP(0).name, "Bee"));
    CHECK(strstr(g_log, "runs release 0.3.1-alpha, this copy runs 0.3.0-alpha") && strstr(NU.hud_pend, "Friend runs 0.3.1-alpha, you run 0.3.0-alpha"));
    // our HELLO to him: a U / V frame under our key towards him (our message 1 said our release)
    NufView v;
    NET.next_hello = 0;
    net_tick(k_feet, now += 60);
    bool hello = false;
    for (int i = 0; i < 20 && !hello; i++) {
        hello = kbot_wait(&B, NUF_U, &v, got, &gn) && gn > NET_HDR && got[3] == NET_HELLO;
        if (!hello) NET.next_hello = 0, net_tick(k_feet, now += 60);
    }
    CHECK(hello && B.rx_ok && !strcmp(B.our_rel, "0.3.0-alpha"));
    // a reliable packet to him (a STORY: Melty's split sends it as an event): an R frame, resent until he acks
    static NetStoryMsg m;
    memset(&m, 0, sizeof m);
    m.op = NST_SET, snprintf(m.key, sizeof m.key, "lab.k"), m.vlen = 2, m.v[0] = 'o', m.v[1] = 'k';
    n = net_pack_story(NET.me, 1, &m, p, (int)sizeof p);
    net_send_to(g_lo, 47971, p, n);
    bool mine = false;  // (other reliable packets go to him too: AREA, GEAR...; ours is the one with these bytes)
    for (int i = 0; i < 30 && !mine; i++) mine = kbot_wait(&B, NUF_R, &v, got, &gn) && gn == n && !memcmp(got, p, (size_t)n);
    CHECK(mine);
    uint16_t rseq = v.seq;
    uint32_t rsess = v.sess;
    bool again = false;
    for (int i = 0; i < 10 && !again; i++) {
        net_tick(k_feet, now += 60);
        NufView w;
        for (int j = 0; j < 8 && !again; j++) again = kbot_wait(&B, NUF_R, &w, got, &gn) && w.seq == rseq && w.sess == rsess;
    }
    CHECK(again);  // (no ack: sent again after 200 ms)
    uint8_t f[NUF_MAX];
    int fn = nuf_pack_ack_t(B.tx, B.sess, (uint16_t)(rseq + 1), 0, B.our_run, f, (int)sizeof f, B.rx_sess, ++B.ctr);  // (for our stream: our run id)
    CHECK(kbot_send(&B, f, fn));
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    uint32_t acked = 0;
    for (int i = 0; i < NUDP_HS; i++) if (NU.p[i].used && NU.p[i].port == 47971 && NUDP_REL(&NU.p[i])) acked = NUDP_REL(&NU.p[i])->st.acked;
    CHECK(acked >= 1);
    // his reliable STORY in: delivered once to the room's story (a UDP room), acked (the ack names his stream: his run id).
    // (s293 mpsec5 F5) he is not the room's leader (not even a member yet), so the story itself refuses his SET: counted once
    uint32_t nl0 = NU.st.story_notlead;
    memset(&m, 0, sizeof m);
    m.op = NST_SET, snprintf(m.key, sizeof m.key, "his.k"), m.vlen = 1, m.v[0] = 'z';
    n = net_pack_story(31, 7, &m, p, (int)sizeof p);
    CHECK(kbot_frame(&B, NUF_R, 0, p, n));
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    char val[4] = {0};
    CHECK(NU.st.story_notlead == nl0 + 1 && nst_get(&NU.story, "his.k", val, (int)sizeof val) < 0);
    bool back = false;
    for (int i = 0; i < 10 && !back; i++) back = kbot_wait(&B, NUF_A, &v, NULL, NULL) && v.for_sess == B.run && v.ack == 1;
    CHECK(back);
    // (s292 mpsec L2) the same frame again (recorded and sent from his address): refused, nothing taken twice
    uint32_t rp0 = NU.st.replay, new0 = NUDP_REL(nudp_find(g_lo, 47971))->st.rx_new;
    CHECK(kbot_send(&B, B.last, B.nlast));
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    CHECK(NU.st.replay == rp0 + 1 && NUDP_REL(nudp_find(g_lo, 47971))->st.rx_new == new0);
    // (s292 review M1) lost HELLO: C's join burst (a reliable STORY) comes before any slot for C: not stored, not acked;
    // his HELLO makes the slot, his resend of the same packet is then delivered + acked
    KBot C;
    CHECK(kbot_open(&C, 47974));
    CHECK(kbot_join(&C, &kb, 0x77, "0.3.0-alpha", NULL, 0, 0, &now));  // (his key: no HELLO yet)
    uint32_t noslot0 = NU.st.noslot;
    memset(&m, 0, sizeof m);
    m.op = NST_SET, snprintf(m.key, sizeof m.key, "cee.k"), m.vlen = 1, m.v[0] = 'c';
    uint8_t cp[NET_PKT_MAX];
    int cn = net_pack_story(34, 1, &m, cp, (int)sizeof cp);
    CHECK(kbot_frame(&C, NUF_R, 0, cp, cn));
    Sleep_ms(20);
    for (int i = 0; i < 3; i++) net_tick(k_feet, now += 60), Sleep_ms(5);
    CHECK(NU.st.noslot == noslot0 + 1 && NU.st.story_notlead == nl0 + 1 && nst_get(&NU.story, "cee.k", val, (int)sizeof val) < 0);
    CHECK(!kbot_wait(&C, NUF_A, &v, NULL, NULL));  // (no ack: he will send it again)
    n = net_pack_hello(34, 1, "Cee", p, (int)sizeof p);
    for (int i = 0; i < 40 && netslot_count(NET.slot, NET_MAX_PEERS) < 2; i++) {
        if (i % 4 == 0) kbot_frame(&C, NUF_U, 0, p, n);
        net_tick(k_feet, now += 60), Sleep_ms(5), kbot_poll(&C);
    }
    CHECK(netslot_count(NET.slot, NET_MAX_PEERS) == 2);
    CHECK(kbot_frame(&C, NUF_R, 0, cp, cn));  // (his resend: same stream, same seq, a new frame number)
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    memset(val, 0, sizeof val);
    CHECK(NU.st.story_notlead == nl0 + 2 && nst_get(&NU.story, "cee.k", val, (int)sizeof val) < 0);  // (delivered now; not the leader's: refused, F5)
    bool cack = false;
    for (int i = 0; i < 10 && !cack; i++) cack = kbot_wait(&C, NUF_A, &v, NULL, NULL) && v.for_sess == C.run && v.ack == 1;
    CHECK(cack);
    // (s292 review M3) the live file re-applies "net key lab key 1 long" (an unrelated edit): nothing resets, nothing logged
    memset(&m, 0, sizeof m);
    m.op = NST_MEMBER;
    n = net_pack_story(31, 8, &m, p, (int)sizeof p);
    CHECK(kbot_frame(&B, NUF_R, 1, p, n));  // (B says he is a room member)
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    NudpPeer *eb = nudp_find(g_lo, 47971);
    CHECK(eb && eb->member);
    uint32_t bsess = eb ? eb->tx_sess : 0;
    g_log[0] = 0;
    CHECK(net_live_line("net key lab key 1 long"));
    eb = nudp_find(g_lo, 47971);
    CHECK(eb && eb->member && eb->tx_sess == bsess && nudp_find(g_lo, 47974) && !strstr(g_log, "room key"));
    // (neon #13 Part 2) same-IP port change on keyed UDP routes through nudp_slot_follow:
    // refuses move while old port is live, and frees old NudpPeer + logs "his slot follows" once old port is quiet
    KBot B2;
    CHECK(kbot_open(&B2, 47975));
    memcpy(B2.sp, B.sp, NNS_DH), B2.sp_set = true;
    CHECK(kbot_join(&B2, &kb, 0x56, "0.3.1-alpha", NULL, 0, 0, &now));
    uint32_t fol0 = NU.st.follow;
    n = net_pack_hello(31, 50, "Bee", p, (int)sizeof p);
    // keep B's old port (47971) fresh right now
    CHECK(kbot_frame(&B, NUF_U, 0, p, n));
    Sleep_ms(15);
    net_tick(k_feet, now += 60);
    // now B2 (same IP, same static key, port 47975) sends HELLO while 47971 is still live -> slot must stay on 47971
    CHECK(kbot_frame(&B2, NUF_U, 0, p, n));
    Sleep_ms(15);
    net_tick(k_feet, now += 60);
    CHECK(NET.slot[0].port == 47971 && nudp_find(g_lo, 47971) != NULL && nudp_slot_member(0) && NU.st.follow == fol0);
    // once 47971 goes silent past NUDP_MOVE_MS, B2 moves slot 0 via nudp_slot_follow and frees old 47971 entry
    now += NUDP_MOVE_MS + 100;
    g_log[0] = 0;
    CHECK(kbot_frame(&B2, NUF_U, 0, p, n));
    Sleep_ms(15);
    net_recv_all(now += 60);
    CHECK(NET.slot[0].port == 47975 && nudp_find(g_lo, 47971) == NULL && NU.st.follow == fol0 + 1 && strstr(g_log, "his slot follows") != NULL);
    nsock_close(&B2.s);
    crypto_wipe(&B2, sizeof B2);
    // (s292 review L5) mistyped key lines: the passphrase never reaches the log
    CHECK(net_live_line("net Key hushhush1") && net_live_line("net keyhushhush2") && net_live_line("net key") == true);
    CHECK(strstr(g_log, "unknown line \"net Key ***\"") && strstr(g_log, "unknown line \"net key ***\"") && !strstr(g_log, "hushhush"));
    CHECK(!NU.key.set && strstr(g_log, "room key cleared"));  // ("net key" alone clears it)
    char lk[300];
    memset(lk, 'q', 220), lk[220] = 0;
    char ll[320];
    snprintf(ll, sizeof ll, "net key %s", lk);
    g_log[0] = 0;
    CHECK(net_live_line(ll));
    NetKey klong;
    nkey_derive(&klong, lk);
    CHECK(NU.key.set && !memcmp(NU.key.psk, klong.psk, NNS_KEY) && !strstr(g_log, "qqqq"));  // (the whole passphrase: no 128-byte cut)
    CHECK(net_live_line("net key lab key 1 long") && !memcmp(NU.key.psk, kb.psk, NNS_KEY) && !memcmp(NU.key.mac, kb.mac, NNS_KEY));
    // a wrong key and an old raw packet: refused, counted, said; no slot (one refused line a second for all addresses: 1.1 s apart)
    g_log[0] = 0;
    KBot W2;
    memset(&W2, 0, sizeof W2);
    kbot_start(&W2, &kw, 1, "0.3.0-alpha");  // (a message 1 under another room key: its MAC fails here)
    uint8_t ff[NUF_MAX];
    fn = nuf_pack_h(&kw, 1, "0.3.0-alpha", 0, W2.noise, ff, (int)sizeof ff);
    CHECK(fn > 0 && nsock_send(&Wr.s, g_lo, 47970, ff, fn) == fn);
    crypto_wipe(&W2, sizeof W2);
    Sleep_ms(20);
    for (int i = 0; i < 3; i++) net_tick(k_feet, now += 60), Sleep_ms(5);
    now += 1100;
    n = net_pack_hello(33, 1, "Old", p, (int)sizeof p);
    CHECK(nsock_send(&Ol.s, g_lo, 47970, p, n) == n);
    Sleep_ms(20);
    for (int i = 0; i < 3; i++) net_tick(k_feet, now += 60), Sleep_ms(5);
    CHECK(NU.st.badtag >= 1 && NU.st.oldsn >= 1 && netslot_count(NET.slot, NET_MAX_PEERS) == 2);
    CHECK(strstr(g_log, "someone with a wrong room key tried to join") && strstr(g_log, "runs an older release"));
    // (s292 review M2) one host flooding old raw packets from 10 source ports in turn (the table holds 8): bounded lines
    now += 1100;
    g_log[0] = 0;
    KBot F[10];
    bool fo = true;
    for (int j = 0; j < 10; j++) fo = nsock_open(&F[j].s, (uint16_t)(47980 + j), false) && fo;
    CHECK(fo);
    uint32_t quiet0 = NU.note_quiet, old0 = NU.st.oldsn;
    n = net_pack_hello(35, 1, "Fld", p, (int)sizeof p);
    for (int r = 0; r < 5; r++)
        for (int j = 0; j < 10; j++) nsock_send(&F[j].s, g_lo, 47970, p, n);
    Sleep_ms(30);
    for (int i = 0; i < 3; i++) net_tick(k_feet, now += 60), Sleep_ms(5);
    int lines = 0;
    for (const char *q = g_log; (q = strstr(q, "runs an older release")); q++) lines++;
    CHECK(NU.st.oldsn - old0 == 50 && lines == 1 && NU.note_quiet - quiet0 == 45);  // (F0's line; F1-F9 x 5 over the budget; F0 again x 4 = its own minute)
    now += 1100;  // (the next line written names the ones not written)
    nsock_send(&F[1].s, g_lo, 47970, p, n);  // (F1 never got a line: due now)
    Sleep_ms(20);
    net_tick(k_feet, now += 60);
    CHECK(strstr(g_log, "45 more refused-packet line(s) not written"));
    for (int j = 0; j < 10; j++) nsock_close(&F[j].s);
    net_set_on(false);
    nsock_close(&B.s), nsock_close(&Wr.s), nsock_close(&Ol.s), nsock_close(&C.s);
    crypto_wipe(&B, sizeof B), crypto_wipe(&C, sizeof C);
    nudp_key_line("");
    g_nudp_raw = true;
#endif
}

static void test_objs_udp_send(void) {
    reset_all();
    memset(&NOB, 0, sizeof NOB);
    uint32_t lo = 0;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NET.port = 47991;
    NetSock rx;
    CHECK(nsock_open(&rx, 47992, false));
    net_set_on(true);
    CHECK(NET.on && !NET.melty);
    NET.slot[0].used = true, NET.slot[0].ip = lo, NET.slot[0].port = 47992;
    peer_on_hello(&NET.slot[0].p, 7, "Peer", 1000);
    NOB.room = true;
    NwEnt w;
    memset(&w, 0, sizeof w);
    w.h = 0x12345678u, w.kind = 1, w.pos[0] = 10.0f, w.pos[1] = 20.0f, w.pos[2] = 30.0f, w.dir[0] = 1.0f;
    no_tell(NOE_BREAK, &w);
    uint8_t got[NET_PKT_MAX];
    int n = 0;
    for (int t = 0; t < 100 && n <= 0; t++) {
        n = nsock_recv(&rx, got, (int)sizeof got, NULL, NULL);
        if (n <= 0) Sleep_ms(2);
    }
    CHECK(n == NET_OBJEV_LEN);
    NetObjEv ev;
    uint8_t pl = 0; uint16_t sq = 0;
    CHECK(n == NET_OBJEV_LEN && net_unpack_objev(got, n, &pl, &sq, &ev) && ev.op == NOE_BREAK && ev.h == 0x12345678u);
    net_set_on(false);
    nsock_close(&rx);
    memset(&NOB, 0, sizeof NOB);
}

static void test_edmg_nonkill_no_peek(void) {
    reset_all();
    memset(&NETL, 0, sizeof NETL);
    g_net_loot = true;
    // 1. net_loot_edmg_peek must ignore non-kill packets even when after == 0 && dealt > 0
    uint8_t pkt[NET_EDMG_PKT];
    NetEdEnt nonkill = {0x11223344u, 5, 0, 7, 0, 0};
    int len = net_pack_edmg(9, 1, &nonkill, 1, pkt, (int)sizeof pkt);
    CHECK(len > 0);
    net_loot_edmg_peek(pkt, len, 5000);
    CHECK(lt_peek_at(0x11223344u) == 0);
    NetEdEnt realkill = {0x11223345u, 5, 0, 7, 0, NEDF_KILL};
    len = net_pack_edmg(9, 2, &realkill, 1, pkt, (int)sizeof pkt);
    CHECK(len > 0);
    net_loot_edmg_peek(pkt, len, 5000);
    CHECK(lt_peek_at(0x11223345u) == 5000);
    // 2. net_edmg_on_yield must pack after >= 1 (never 0) for non-kill hits
    NET.on = true, g_net_loop = false, g_net_edmg = true, g_net_edmg_carry = 1, g_net_edmg_send = 1;
    memset(&NETEDC, 0, sizeof NETEDC), NETED.nq = 0;
    net_edmg_local(0x1000ull, 0x22334455u, 5, 7, 0, -1);
    net_edmg_on_yield(0x22334455u, GetTickCount64() + 10);
    CHECK(NETED.nq == 1);
    NetEdEnt out[NET_EDMG_MAX];
    int c = NETED.nq ? net_unpack_edmg(NETED.q[0].b, NETED.q[0].len, NULL, NULL, out) : 0;
    CHECK(c == 1 && out[0].hid == 0x22334455u && out[0].flags == 0 && out[0].after >= 1);
    // 3. net_edmg_send_stuck non-kill (life == -1 -> est <= 0) must pack after >= 1
    memset(&NETEDC, 0, sizeof NETEDC), NETED.nq = 0;
    NETED.queued = fake_queued, g_qd = 1000;
    net_edmg_local(0x2000ull, 0x33445566u, 5, 7, 0, -1);
    net_edmg_send_stuck(GetTickCount64() + EDC_STUCK_MS + 10);
    CHECK(NETED.nq == 1);
    c = NETED.nq ? net_unpack_edmg(NETED.q[0].b, NETED.q[0].len, NULL, NULL, out) : 0;
    CHECK(c == 1 && out[0].hid == 0x33445566u && out[0].flags == 0 && out[0].after >= 1);
    NET.on = false;
}

static void test_edmg_rpart(void) {
    reset_all();
    uint32_t lo = 0;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NetSock rx;
    NET.port = 47995;
    CHECK(nsock_open(&rx, 47996, false) && net_tg_add(lo, 47996, true, 0));
    net_set_on(true);
    NETK.open_fn = fake_open, g_open_v = 1;
    g_net_kills = true, g_net_edmg = true, g_net_edmg_carry = 0, g_net_edmg_send = 0;
    // Default OFF: killing blow with friend's part (before=13, after=0, dealt=1) is still KSRC_OWN + NEDF_KILL
    uint32_t H0 = 0x41000001u, H1 = 0x41000002u, H2 = 0x41000003u, H3 = 0x41000004u;
    queue_hit(H0, 1, 0, 1); g_fq[g_nfq - 1].before = 13;
    net_edmg_pump(10000);
    int i0 = ks_find(&NETK.L, H0);
    CHECK(i0 >= 0 && NETK.L.src[i0] == KSRC_OWN);
    NetEdEnt got[16];
    int n0 = edmg_rx_ents(&rx, got, 16);
    CHECK(n0 == 1 && got[0].hid == H0 && (got[0].flags & NEDF_KILL) != 0);
    // Live key "edmgrpart" turns it ON
    CHECK(net_kills_live_set("edmgrpart", 1));
    // Enemy_Test with friend's part (drop 13 > dealt 1): classified KSRC_EDMG (applied), no NEDF_KILL, after >= 1, esync dead noted
    NETED.nq = 0; g_log[0] = 0;
    queue_hit(H1, 1, 0, 1); g_fq[g_nfq - 1].before = 13;
    net_edmg_pump(11000);
    int i1 = ks_find(&NETK.L, H1);
    CHECK(i1 >= 0 && NETK.L.src[i1] == KSRC_EDMG && NETK.L.applied[i1] != 0);
    CHECK(strstr(g_log, "the killing blow here held a friend's part") != NULL);
    int n1 = edmg_rx_ents(&rx, got, 16);
    CHECK(n1 == 1 && got[0].hid == H1 && got[0].dealt == 1 && got[0].flags == 0 && got[0].after >= 1);
    // Animal_* with friend's part: NOT added to NETK.L (ks_name_ok filter), still no NEDF_KILL, after >= 1
    NETED.nq = 0;
    queue_hit(H2, 1, 0, 1); g_fq[g_nfq - 1].before = 10;
    snprintf(g_fq[g_nfq - 1].name, sizeof g_fq[g_nfq - 1].name, "Animal_Boar_A");
    net_edmg_pump(12000);
    CHECK(ks_find(&NETK.L, H2) < 0);
    int n2 = edmg_rx_ents(&rx, got, 16);
    CHECK(n2 == 1 && got[0].hid == H2 && got[0].flags == 0 && got[0].after >= 1);
    // Pure own kill (drop 13 == dealt 13) with edmgrpart ON: still KSRC_OWN + NEDF_KILL
    NETED.nq = 0;
    queue_hit(H3, 13, 0, 1); g_fq[g_nfq - 1].before = 13;
    net_edmg_pump(13000);
    int i3 = ks_find(&NETK.L, H3);
    CHECK(i3 >= 0 && NETK.L.src[i3] == KSRC_OWN);
    int n3 = edmg_rx_ents(&rx, got, 16);
    CHECK(n3 == 1 && got[0].hid == H3 && (got[0].flags & NEDF_KILL) != 0);
    CHECK(net_kills_live_set("edmgrpart", 0));
    net_set_on(false);
    nsock_close(&rx);
}

// ---- (s306 killworld) a kill by world damage alone on an enemy a friend's game runs: his to credit (sora_net_killworld.h glue) ----
// the distinct NET_EDMG packets (by seq) that reached rx within ~0.6 s, raw (to hand to the other "game"); the repeat queue is emptied
typedef struct { uint8_t b[NET_PKT_MAX]; int n; } KwPkt;
static int kw_rx_pkts(NetSock *rx, KwPkt *out, int max) {
    int k = 0;
    uint16_t seen[32];
    int ns = 0;
    for (int t = 0; t < 120; t++) {
        uint8_t got[NET_PKT_MAX];
        int n = nsock_recv(rx, got, sizeof got, NULL, NULL);
        if (n <= 0) { Sleep_ms(5); continue; }
        NetEdEnt e[NET_EDMG_MAX];
        uint8_t pl = 0;
        uint16_t sq = 0;
        if (net_unpack_edmg(got, n, &pl, &sq, e) <= 0) continue;
        bool dup = false;
        for (int i = 0; i < ns; i++) dup |= seen[i] == sq;
        if (dup) continue;
        if (ns < 32) seen[ns++] = sq;
        if (k < max) memcpy(out[k].b, got, (size_t)n), out[k++].n = n;
    }
    NETED.nq = 0;  // (their repeats are not the subject here: none leaks into the next read)
    return k;
}
static int kw_ents(const KwPkt *p, int np, NetEdEnt *out, int max) {
    int k = 0;
    for (int i = 0; i < np; i++) {
        NetEdEnt e[NET_EDMG_MAX];
        int c = net_unpack_edmg(p[i].b, p[i].n, NULL, NULL, e);
        for (int j = 0; j < c && k < max; j++) out[k++] = e[j];
    }
    return k;
}
// one "game": net on (UDP, loopback), me = player `me`, a live friend `fr` in slot 0 at the rx socket, esync running, the ledger on
static void kw_game(uint8_t me, uint8_t fr, uint16_t port, uint16_t rx_port, uint32_t lo) {
    reset_all();
    memset(&NETKW, 0, sizeof NETKW), g_net_kw = 0, g_net_kw_ms = KW_WAIT_MS;
    memset(&NETEDC, 0, sizeof NETEDC);
    NET.port = port;
    net_set_on(true);
    NET.me = me;
    NETK.open_fn = fake_open, g_open_v = 1;
    g_net_kills = true, g_net_edmg = true, g_net_edmg_carry = 1, g_net_edmg_send = 0, g_net_edmg_rpart = 0;
    g_net_esync = true, NETES.active = true, NETES.c.me = me, g_net_eskilled = false;
    NET.slot[0].used = true, NET.slot[0].ip = lo, NET.slot[0].port = rx_port;
    peer_on_hello(&NET.slot[0].p, fr, "Friend", 1000);
}
static void kw_owner(uint32_t hid, int owner) { EsEnt *e = es_get(&NETES.c, hid, 1000); e->owner = owner; }
static void kw_world_kill(uint32_t hid, uint64_t actor, int dealt) {
    queue_hit(hid, dealt, 0, 1), g_fq[g_nfq - 1].actor = actor, g_fq[g_nfq - 1].before = dealt, g_fq[g_nfq - 1].f54 = 18;
}
static int kw_list_src(uint32_t hid) { int i = ks_find(&NETK.L, hid); return i < 0 ? -1 : NETK.L.src[i]; }
// a friend's kill packet of hid, as his pump sends it, handed to our receive (slot 0)
static void kw_his_kill(uint8_t fr, uint16_t seq, uint32_t hid, uint64_t now) {
    uint8_t pk[NET_EDMG_PKT];
    NetEdEnt e = {hid, 3, 0, 18, 0, NEDF_KILL};
    int n = net_pack_edmg(fr, seq, &e, 1, pk, (int)sizeof pk);
    CHECK(n > 0);
    net_edmg_recv(0, pk, n, now);
}
static void test_killworld(void) {
    uint32_t lo = 0;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NetSock rx;
    CHECK(nsock_open(&rx, 47951, false));
    const uint8_t ME = 12, FR = 11;
    KwPkt pk[8];
    NetEdEnt got[16];
    kw_game(ME, FR, 47950, 47951, lo);
    // (d) key 0 (the default): a world kill on the friend's enemy is our own kill + a kill packet, exactly as before
    CHECK(g_net_kw == 0);
    uint32_t H1 = 0x51000001u;
    kw_owner(H1, FR), kw_world_kill(H1, 0xA1, 3);
    net_edmg_pump(10000);
    int np = kw_rx_pkts(&rx, pk, 8), ne = kw_ents(pk, np, got, 16);
    CHECK(kw_list_src(H1) == KSRC_OWN && ne == 1 && got[0].hid == H1 && (got[0].flags & NEDF_KILL) && got[0].after == 0 && NETKW.st.judged == 0);
    CHECK(net_kills_live_set("killworld", 1) && g_net_kw == 1 && strstr(g_log, "[kills] killworld 1: "));
    g_log[0] = 0;
    CHECK(net_kills_live_set("killworld", 1) && g_log[0] == 0);  // (the same value again: no line)
    g_net_kills_log = true;
    // (a / b) key 1, friend owns it, no hit of ours in the drop: HELD: not on our list, no credit, the drop goes as a non-kill hit
    uint32_t H2 = 0x51000002u;
    kw_owner(H2, FR), kw_world_kill(H2, 0xA2, 3);
    uint32_t own0 = NETK.st.own;
    net_edmg_pump(11000);
    np = kw_rx_pkts(&rx, pk, 8), ne = kw_ents(pk, np, got, 16);
    CHECK(kw_list_src(H2) == -1 && NETK.st.own == own0 && NETKW.np == 1 && NETKW.st.held == 1);
    CHECK(ne == 1 && got[0].hid == H2 && got[0].dealt == 3 && got[0].flags == 0 && got[0].after >= 1);
    CHECK(strstr(g_log, "hid=51000002") && strstr(g_log, "his game decides"));
    // (a) his kill packet comes 300 ms later: his kill (EDMG on our list), nothing held, no credit of ours
    g_ap_ret = 0;  // (dead here already)
    kw_his_kill(FR, 900, H2, 11300);
    CHECK(NETKW.np == 0 && NETKW.st.resolved == 1 && kw_list_src(H2) == KSRC_EDMG && NETK.st.own == own0 && strstr(g_log, "his kill, no credit here"));
    net_edmg_pump(11300 + KW_WAIT_MS + 10);  // (nothing due: no packet, no credit)
    CHECK(kw_rx_pkts(&rx, pk, 8) == 0 && NETK.st.own == own0);
    // (b) friend owns it, only OUR world had the effect: no kill of his comes; after killworldms ours after all + a kill-only packet
    uint32_t H3 = 0x51000003u;
    kw_owner(H3, FR), kw_world_kill(H3, 0xA3, 4);
    net_edmg_pump(20000);
    np = kw_rx_pkts(&rx, pk, 8);
    CHECK(np == 1 && NETKW.np == 1 && kw_list_src(H3) == -1);
    net_edmg_pump(20000 + KW_WAIT_MS - 10);
    CHECK(NETKW.np == 1 && kw_rx_pkts(&rx, pk, 8) == 0);
    net_edmg_pump(20000 + KW_WAIT_MS + 10);
    np = kw_rx_pkts(&rx, pk, 8), ne = kw_ents(pk, np, got, 16);
    CHECK(NETKW.np == 0 && NETKW.st.fallback == 1 && kw_list_src(H3) == KSRC_OWN && NETK.st.own == own0 + 1);
    CHECK(ne == 1 && got[0].hid == H3 && got[0].dealt == 0 && got[0].after == 0 && (got[0].flags & NEDF_KILL) && got[0].f54 == 18);
    CHECK(strstr(g_log, "our kill after all"));
    // a friend's kill that comes AFTER the fallback: nothing held any more (both counted: as before, the GUESS boundary)
    kw_his_kill(FR, 901, H3, 20000 + KW_WAIT_MS + 500);
    CHECK(NETKW.st.resolved == 1 && kw_list_src(H3) == KSRC_OWN);
    // (e) friend owns it, but a hit of ours (the ledger) is in the drop: our kill at once, as before
    uint32_t H4 = 0x51000004u;
    kw_owner(H4, FR), net_edmg_local(0xA4, H4, 3, 15, 0, -1), kw_world_kill(H4, 0xA4, 3);
    net_edmg_pump(30000);
    np = kw_rx_pkts(&rx, pk, 8), ne = kw_ents(pk, np, got, 16);
    CHECK(kw_list_src(H4) == KSRC_OWN && NETKW.np == 0 && NETKW.st.ours == 1 && ne == 1 && (got[0].flags & NEDF_KILL));
    // (c) we own it: as before
    uint32_t H5 = 0x51000005u;
    kw_owner(H5, ME), kw_world_kill(H5, 0xA5, 3);
    net_edmg_pump(31000);
    np = kw_rx_pkts(&rx, pk, 8), ne = kw_ents(pk, np, got, 16);
    CHECK(kw_list_src(H5) == KSRC_OWN && NETKW.np == 0 && ne == 1 && (got[0].flags & NEDF_KILL));
    // (d) not in the esync table / no owner / esync off / the owner not a live peer (fading): as before
    uint32_t H6 = 0x51000006u, H7 = 0x51000007u, H8 = 0x51000008u, H9 = 0x51000009u;
    kw_world_kill(H6, 0xA6, 3);
    kw_owner(H7, -1), kw_world_kill(H7, 0xA7, 3);
    net_edmg_pump(32000);
    CHECK(kw_list_src(H6) == KSRC_OWN && kw_list_src(H7) == KSRC_OWN && NETKW.np == 0);
    kw_owner(H8, FR), g_net_esync = false, kw_world_kill(H8, 0xA8, 3);
    net_edmg_pump(32100);
    g_net_esync = true;
    CHECK(kw_list_src(H8) == KSRC_OWN && NETKW.np == 0);
    kw_owner(H9, FR), NET.slot[0].p.st = PEER_FADING, kw_world_kill(H9, 0xA9, 3);
    net_edmg_pump(32200);
    NET.slot[0].p.st = PEER_LIVE;
    CHECK(kw_list_src(H9) == KSRC_OWN && NETKW.np == 0);
    (void)kw_rx_pkts(&rx, pk, 8);
    // (a, his first) his kill came BEFORE our world kill was drained here: his, nothing held, no credit, a non-kill hit out
    uint32_t HA = 0x5100000Au;
    g_ap_ret = 1;  // (alive here when his kill came: queued)
    kw_his_kill(FR, 902, HA, 33000);
    kw_owner(HA, FR), kw_world_kill(HA, 0xAA, 2);
    own0 = NETK.st.own;
    net_edmg_pump(33050);
    np = kw_rx_pkts(&rx, pk, 8), ne = kw_ents(pk, np, got, 16);
    CHECK(kw_list_src(HA) == KSRC_EDMG && NETK.st.own == own0 && NETKW.np == 0 && NETKW.st.his_now == 1 && ne == 1 && got[0].flags == 0 && got[0].after >= 1);
    // the key goes OFF while one is held: at the next pump it is ours (as before) + its kill goes out
    uint32_t HB = 0x5100000Bu;
    kw_owner(HB, FR), kw_world_kill(HB, 0xAB, 3);
    net_edmg_pump(34000);
    (void)kw_rx_pkts(&rx, pk, 8);
    CHECK(NETKW.np == 1);
    CHECK(net_kills_live_set("killworld", 0) && strstr(g_log, "[kills] killworld 0: "));
    net_edmg_pump(34010);
    np = kw_rx_pkts(&rx, pk, 8), ne = kw_ents(pk, np, got, 16);
    CHECK(NETKW.np == 0 && kw_list_src(HB) == KSRC_OWN && ne == 1 && got[0].hid == HB && (got[0].flags & NEDF_KILL) && got[0].dealt == 0);
    // a list clear (load / Blood Moon / killsclear) while one is held: credited onto the OLD list (which goes), its kill still sent once
    CHECK(net_kills_live_set("killworld", 1));
    uint32_t HC = 0x5100000Cu;
    kw_owner(HC, FR), kw_world_kill(HC, 0xAC, 3);
    net_edmg_pump(35000);
    (void)kw_rx_pkts(&rx, pk, 8);
    own0 = NETK.st.own;
    CHECK(NETKW.np == 1 && net_kills_live_set("killsclear", 1));
    CHECK(NETK.st.own == own0 + 1 && NETK.L.n == 0 && NETKW.np == 1 && NETKW.p[0].credited && NETKW.st.credit_clear == 1);
    net_edmg_pump(35010);
    np = kw_rx_pkts(&rx, pk, 8), ne = kw_ents(pk, np, got, 16);
    CHECK(NETKW.np == 0 && NETK.st.own == own0 + 1 && kw_list_src(HC) == -1 && ne == 1 && got[0].hid == HC && (got[0].flags & NEDF_KILL));
    // killworldms: clamped, one line on a change
    CHECK(net_kills_live_set("killworldms", 50) && g_net_kw_ms == KW_WAIT_MIN && net_kills_live_set("killworldms", 3000) && g_net_kw_ms == 3000 && strstr(g_log, "killworldms 3000"));
    // net diag has its line; net on again drops what is held (a new session)
    kw_owner(0x5100000Du, FR), kw_world_kill(0x5100000Du, 0xAD, 3);
    net_edmg_pump(36000);
    (void)kw_rx_pkts(&rx, pk, 8);
    g_log[0] = 0, net_kills_diag();
    CHECK(strstr(g_log, "[kills] killworld on (wait 3000 ms)") && strstr(g_log, "held now 1"));
    net_set_on(false);
    net_set_on(true);
    CHECK(NETKW.np == 0 && NETKW.st.dropped == 1);
    net_set_on(false);

    // ---- both sides of one room, with the real bytes: game B (player 11) owns the enemy, game A (player 12) does not ----
    // (a) both worlds take the last HP. B (owner): its own kill + the kill packet. A: held; B's packet resolves it. ONE credit.
    uint32_t HX = 0x52000001u;
    kw_game(FR, ME, 47952, 47951, lo);  // (B: me 11, friend 12)
    CHECK(net_kills_live_set("killworld", 1));
    kw_owner(HX, FR), kw_world_kill(HX, 0xB1, 1);
    net_edmg_pump(40000);
    KwPkt fromB[8];
    int nB = kw_rx_pkts(&rx, fromB, 8);
    ne = kw_ents(fromB, nB, got, 16);
    CHECK(kw_list_src(HX) == KSRC_OWN && NETK.st.own == 1 && ne == 1 && (got[0].flags & NEDF_KILL));
    net_set_on(false);
    kw_game(ME, FR, 47950, 47951, lo);  // (A: me 12, friend 11)
    CHECK(net_kills_live_set("killworld", 1));
    kw_owner(HX, FR), kw_world_kill(HX, 0xA1, 1);
    net_edmg_pump(40005);
    KwPkt fromA[8];
    int nA = kw_rx_pkts(&rx, fromA, 8);
    ne = kw_ents(fromA, nA, got, 16);
    CHECK(NETKW.np == 1 && kw_list_src(HX) == -1 && ne == 1 && got[0].flags == 0);
    g_ap_ret = 0;  // (dead here)
    for (int i = 0; i < nB; i++) net_edmg_recv(0, fromB[i].b, fromB[i].n, 40150);
    CHECK(NETKW.np == 0 && NETKW.st.resolved == 1 && kw_list_src(HX) == KSRC_EDMG && NETK.st.own == 0 && g_nap == 1 && g_ap[0].kill == 1);
    net_edmg_pump(40005 + KW_WAIT_MS + 10);
    CHECK(kw_rx_pkts(&rx, fromA, 8) == 0 && NETK.st.own == 0);  // (A: nothing more: B's is the one credit)
    net_set_on(false);
    // (b) only A's world: A holds, nothing comes, A's kill after all goes to B; B's copy (alive at 1 HP: the non-kill hit is capped at
    // life - 1 there) gets the kill from A's packet and dies there; B credits nothing (its list: A's EDMG kill). ONE credit, both dead.
    uint32_t HY = 0x52000002u;
    kw_game(ME, FR, 47950, 47951, lo);
    CHECK(net_kills_live_set("killworld", 1));
    kw_owner(HY, FR), kw_world_kill(HY, 0xA2, 4);
    net_edmg_pump(50000);
    nA = kw_rx_pkts(&rx, fromA, 8);
    net_edmg_pump(50000 + KW_WAIT_MS + 10);
    nA += kw_rx_pkts(&rx, fromA + nA, 8 - nA);
    ne = kw_ents(fromA, nA, got, 16);
    CHECK(nA == 2 && ne == 2 && got[0].flags == 0 && got[0].dealt == 4 && got[0].after >= 1 && (got[1].flags & NEDF_KILL) && got[1].dealt == 0);
    CHECK(NETK.st.own == 1 && kw_list_src(HY) == KSRC_OWN);
    net_set_on(false);
    kw_game(FR, ME, 47952, 47951, lo);  // (B, the owner: alive here)
    CHECK(net_kills_live_set("killworld", 1));
    kw_owner(HY, FR);
    g_ap_ret = 1;
    for (int i = 0; i < nA; i++) net_edmg_recv(0, fromA[i].b, fromA[i].n, 50100 + (uint64_t)i * KW_WAIT_MS);
    CHECK(g_nap == 2 && g_ap[0].hid == HY && g_ap[0].kill == 0 && g_ap[0].dealt == 4 && g_ap[1].hid == HY && g_ap[1].kill == 1);
    CHECK(kw_list_src(HY) == KSRC_EDMG && NETK.st.own == 0);
    net_set_on(false);
    nsock_close(&rx);
    memset(&NETKW, 0, sizeof NETKW), g_net_kw = 0, g_net_kw_ms = KW_WAIT_MS, g_net_kills_log = false;
}

static void test_edcarry_reset_and_stuck_kill(void) {
    reset_all();
    NET.on = true, g_net_loop = false, g_net_edmg = true, g_net_edmg_carry = 1, g_net_edmg_send = 1, g_net_kills = true;
    NETK.open_fn = fake_open, g_open_v = 1, NETK.loaded = fake_loaded, g_kl_n = 0;
    NETK.moons_fn = fake_moons, NETK.room_fn = NULL, g_moons_v = 5;
    uint64_t T = 8000000;
    const uint64_t A1 = 0x5000ull;
    const uint32_t H1 = 0x51000001u;
    // 1. net_edmg_reset clears NETEDC (dead[] and e[])
    memset(&NETEDC, 0, sizeof NETEDC);
    edc_note_l(&NETEDC, A1, H1, 10, 7, 0, 20, T);
    edc_mark_dead(&NETEDC, H1, T);
    net_edmg_reset(T + 100);
    CHECK(!edc_is_dead(&NETEDC, H1, T + 100) && edc_by_actor(&NETEDC, A1) == NULL);
    // 2. net_kills_on_load clears NETEDC
    edc_note_l(&NETEDC, A1, H1, 10, 7, 0, 20, T + 200);
    edc_mark_dead(&NETEDC, H1, T + 200);
    net_kills_on_load(0);
    CHECK(!edc_is_dead(&NETEDC, H1, T + 200) && edc_by_actor(&NETEDC, A1) == NULL);
    // 3. Blood Moon KSM_CLEAR clears NETEDC
    NETK.next_moon = 0, NETK.mt.known = false;
    net_kills_tick(g_kfeet, T);  // adopt count 5
    edc_note_l(&NETEDC, A1, H1, 10, 7, 0, 20, T + 500);
    edc_mark_dead(&NETEDC, H1, T + 500);
    g_moons_v = 6;
    net_kills_tick(g_kfeet, T + KS_MOON_MS + 100);
    CHECK(!edc_is_dead(&NETEDC, H1, T + KS_MOON_MS + 100) && edc_by_actor(&NETEDC, A1) == NULL);
    // 4. Stuck kill calls net_kills_own (records Enemy_* in NETK.L as KSRC_OWN, skips Animal_*)
    memset(&NETEDC, 0, sizeof NETEDC), NETED.nq = 0;
    NETED.queued = fake_queued, g_qd = 1000;
    uint32_t H2 = 0x51000002u, H3 = 0x51000003u;
    net_edmg_local_n(0x5002ull, H2, 20, 7, 0, 13, "Enemy_Bokoblin_Junior");
    net_edmg_local_n(0x5003ull, H3, 20, 7, 0, 10, "Animal_Boar_A");
    net_edmg_send_stuck(GetTickCount64() + EDC_STUCK_MS + 10);
    int k2 = ks_find(&NETK.L, H2);
    CHECK(k2 >= 0 && NETK.L.src[k2] == KSRC_OWN && ks_find(&NETK.L, H3) < 0);
    NET.on = false;
}

static int g_room_moons_v = -1;
static int fake_room_moons(void) { return g_room_moons_v; }
static void test_kills_reset_room_switch(void) {
    reset_all();
    NET.on = true, g_net_loop = false, g_net_kills = true, g_net_kills_room = true;
    NETK.open_fn = fake_open, g_open_v = 1, NETK.loaded = fake_loaded, g_kl_n = 0;
    NETK.moons_fn = fake_moons, NETK.room_fn = fake_room_moons;
    uint64_t T = 9500000;
    // Room 1: adopt room count 1, then Room 1 Blood Moon -> count 2 sets moon_seen=true
    g_moons_v = 1, g_room_moons_v = 1;
    net_kills_tick(g_kfeet, T);
    CHECK(NETK.mt.known && NETK.mt.src == KSM_ROOM && NETK.mt.cnt == 1);
    g_room_moons_v = 2;
    net_kills_tick(g_kfeet, T + KS_MOON_MS + 10);
    CHECK(NETK.moon_seen && NETK.mt.cnt == 2 && NETK.st.clr_room == 1);
    net_kills_own(0x61000001u, "Enemy_Bokoblin_Junior", T + KS_MOON_MS + 20);
    CHECK(NETK.L.n == 1);
    // Leave Room 1 and join Room 2 (where room Blood Moon count is 0)
    uint64_t T2 = T + KS_MOON_MS + 500;
    net_kills_reset(T2);
    CHECK(!NETK.mt.known && !NETK.moon_seen && NETK.L.n == 0);
    g_room_moons_v = 0;
    NETK.next_moon = 0;
    net_kills_tick(g_kfeet, T2 + 10);
    CHECK(NETK.mt.known && NETK.mt.src == KSM_ROOM && NETK.mt.cnt == 0);
    CHECK(NETK.st.clr_room == 1 && !NETK.moon_seen);  // no fake KSM_CLEAR, no stale moon_seen
    NET.on = false;
}

// (neon P1 Step A) minimal fake guest memory for lt_near_diag / lt_flag_val
static uint8_t g_lt_mem[0x4000];
#define LT_TBASE 0x100000000ull
static bool lt_fake_read(uint64_t addr, void *dst, size_t n) {
    if (addr < LT_TBASE || addr - LT_TBASE + n > sizeof g_lt_mem) return false;
    memcpy(dst, g_lt_mem + (addr - LT_TBASE), n);
    return true;
}
static const char *lt_fake_name(uint64_t a) { return a == LT_TBASE + 0x1000 ? "Item_Fruit_A" : "Player"; }
static void lt_mput32(size_t o, uint32_t v) { memcpy(g_lt_mem + o, &v, 4); }
static void lt_mput64(size_t o, uint64_t v) { memcpy(g_lt_mem + o, &v, 8); }
static void test_loot_near_diag_p1a(void) {
    reset_all();
    memset(&NETL, 0, sizeof NETL);
    memset(g_lt_mem, 0, sizeof g_lt_mem);
    static SwApi api;
    memset(&api, 0, sizeof api);
    api.size = sizeof api, api.read = lt_fake_read, api.actor_name = lt_fake_name;
    NETL.api = &api;
    uint64_t player = LT_TBASE + 0x2000, item = LT_TBASE + 0x1000;
    uint64_t up = LT_TBASE + 0x200, ui = LT_TBASE + 0x300;
    // player actor + proc unit
    lt_mput32(0x2000 + 0x60, 1); lt_mput64(0x2000 + 0x68, up);
    lt_mput64(0x200 + 0x00, 0x7777ull); lt_mput64(0x200 + 0x18, ui + 0x10);
    lt_mput32(0x200 + 0x40, 1); lt_mput64(0x200 + 0x48, player);
    // item actor (st=0, id=42, hid=0x12345678, pos=(1,2,3)) + proc unit
    lt_mput32(0x1000 + 0x60, 42); g_lt_mem[0x1000 + 0x64] = 0; lt_mput64(0x1000 + 0x68, ui);
    lt_mput32(0x1000 + 0x640, 0x12345678u);
    float m[12] = {1, 0, 0, 1.0f, 0, 1, 0, 2.0f, 0, 0, 1, 3.0f};
    memcpy(g_lt_mem + 0x1000 + 0x398, m, sizeof m);
    lt_mput64(0x300 + 0x00, 0x7777ull); lt_mput64(0x300 + 0x10, up + 0x10);
    lt_mput32(0x300 + 0x40, 42); lt_mput64(0x300 + 0x48, item);
    // GDT bool table: s_gdt -> mgr (0x600) -> *(mgr+0xbd8)=pb (0x1800) -> *pb=buf (0x1900)
    NETL.s_gdt = LT_TBASE + 0x500;
    lt_mput64(0x500, LT_TBASE + 0x600);
    lt_mput64(0x600 + 0xbd8, LT_TBASE + 0x1800);
    lt_mput64(0x1800, LT_TBASE + 0x1900);
    lt_mput32(0x1900 + 8, 1); lt_mput64(0x1900 + 0x10, LT_TBASE + 0x1a00);  // n=1, arr=0x1a00
    lt_mput64(0x1a00, LT_TBASE + 0x1b00);  // arr[0] = flag entry 0x1b00
    lt_mput64(0x1b00 + 8, LT_TBASE + 0x1c00);  // def ptr
    char flname[128];
    lt_flag_name(flname, sizeof flname, "MainField", "Item_Fruit_A", 0x12345678u);
    lt_mput32(0x1c00 + 0xc, lt_crc32(flname));
    lt_mput32(0x1b00 + 0x10, 1);  // flag bit = 1
    // friend's taken map list entry with fst = 1
    lt_map_add(&NETL.M, 0x12345678u, 7, "Item_Fruit_A");
    NETL.M.fst[0] = 1;
    float link[3] = {0, 2.0f, 0};
    g_loot_near = 30, lt_near_next = 0, g_log[0] = 0;
    lt_near_diag(player, link, 10000);
    CHECK(strstr(g_log, "[lootnear] Item_Fruit_A hid=12345678 st=0") != NULL);
    CHECK(strstr(g_log, "id=42 fl=1 fst=1") != NULL);
    // clear flag bit -> fl=0
    lt_mput32(0x1b00 + 0x10, 0);
    lt_near_next = 0, g_log[0] = 0;
    lt_near_diag(player, link, 20000);
    CHECK(strstr(g_log, "id=42 fl=0 fst=1") != NULL);
    // no GDT -> fl=-1
    NETL.s_gdt = 0;
    lt_near_next = 0, g_log[0] = 0;
    lt_near_diag(player, link, 30000);
    CHECK(strstr(g_log, "id=42 fl=-1 fst=1") != NULL);
    g_loot_near = 0;
    memset(&NETL, 0, sizeof NETL);
}

static bool lt_fake_in_frame(void) { return true; }
static void test_loot_load_safety(void) {
    reset_all();
    memset(&NETL, 0, sizeof NETL);
    memset(g_lt_mem, 0, sizeof g_lt_mem);
    static SwApi api;
    memset(&api, 0, sizeof api);
    api.size = sizeof api, api.read = lt_fake_read, api.actor_name = lt_fake_name, api.in_frame = lt_fake_in_frame;
    NETL.api = &api, NETL.tried = true, NETL.sites = true;
    g_net_loot = true, NET.melty = true;
    // player at LT_TBASE + 0x2000 with s_pinfo -> pi (0x400) -> *(pi+0x60) = player
    uint64_t player = LT_TBASE + 0x2000, up = LT_TBASE + 0x200;
    NETL.s_pinfo = LT_TBASE + 0x400;
    lt_mput64(0x400, LT_TBASE + 0x480);
    lt_mput64(0x480 + 0x60, player);
    lt_mput32(0x2000 + 0x60, 1); lt_mput64(0x2000 + 0x68, up);
    lt_mput64(0x200 + 0x00, 0x7777ull); lt_mput32(0x200 + 0x40, 1); lt_mput64(0x200 + 0x48, player);
    // Add one LTE_HERE item within 2 m of link whose actor was torn down by load (dead in fake mem)
    NetLootAdd w;
    memset(&w, 0, sizeof w);
    w.gid = (7u << 24) | 1u, w.pos[0] = 1.0f, w.pos[1] = 2.0f, w.pos[2] = 0.0f;
    snprintf(w.name, sizeof w.name, "Item_Fruit_A");
    int at = -1;
    CHECK(lt_add(&NETL.L, &w, 1000, &at) == LTR_NEW && at == 0);
    NETL.L.e[0].state = LTE_HERE, NETL.L.e[0].actor = LT_TBASE + 0x1000, NETL.L.e[0].unit = LT_TBASE + 0x300, NETL.L.e[0].id = 42;
    NETL.L.e[0].made_at = 1000;
    // Add two map items: fst=1 (was set in prior save) and fst=2 (name-mismatch refused)
    lt_map_add(&NETL.M, 0x77000001u, 7, "Item_Fruit_A"); NETL.M.fst[0] = 1;
    lt_map_add(&NETL.M, 0x77000002u, 7, "Item_Fruit_B"); NETL.M.fst[1] = 2;
    float link[3] = {0.0f, 2.0f, 0.0f};
    memcpy(NETL.link_was, link, sizeof link);
    NETL.have_link = true;
    // Simulate loading screen true -> false while Link stays within 2 m of the item
    NET.loading = true;
    net_loot_tick(link, 5000);
    NET.loading = false;
    net_loot_tick(link, 6000);
    // Must NOT mark picked / remove from list; dead LTE_HERE moves to LTE_WAIT (or LTE_GONE), fst=1 resets to 0, fst=2 stays 2
    CHECK(NETL.st.picked == 0 && NETL.L.n == 1 && NETL.L.e[0].state != LTE_HERE);
    CHECK(NETL.M.fst[0] == 0 && NETL.M.fst[1] == 2);
    NET.melty = false;
    memset(&NETL, 0, sizeof NETL);
}

static void test_loot_sec_14p3(void) {
    reset_all();
    memset(&NETL, 0, sizeof NETL);
    g_net_loot = true, NET.me = 200, NET.melty = true;
    NET.slot[0].used = true, NET.slot[0].p.player = 31, NET.slot[0].p.st = PEER_LIVE;
    snprintf(NET.slot[0].p.name, sizeof NET.slot[0].p.name, "Peer");
    uint64_t now = 50000;
    uint8_t pk[NET_PKT_MAX];
    // 1. NLO_TAKE for our own absent/future gid must NOT tomb it
    uint32_t fut = (200u << 24) | 99u;
    int len = net_pack_loot_take(31, 1, &fut, 1, pk, (int)sizeof pk);
    CHECK(len > 0);
    net_loot_recv(0, pk, len, now);
    CHECK(!lt_tombed(&NETL.L, fut));
    NetLootAdd mine;
    memset(&mine, 0, sizeof mine);
    mine.gid = fut, mine.kind = NLK_DROP, mine.src = 0x88888888u;
    snprintf(mine.name, sizeof mine.name, "Item_Fruit_A");
    CHECK(lt_add(&NETL.L, &mine, now, NULL) == LTR_NEW);
    // NLO_TAKE for our gid when it IS on the list still takes & tombs it
    len = net_pack_loot_take(31, 2, &fut, 1, pk, (int)sizeof pk);
    net_loot_recv(0, pk, len, now + 10);
    CHECK(lt_find(&NETL.L, fut) < 0 && lt_tombed(&NETL.L, fut));
    // NLO_TAKE for another player's absent gid still tombs it
    uint32_t theirs = (31u << 24) | 50u;
    len = net_pack_loot_take(31, 3, &theirs, 1, pk, (int)sizeof pk);
    net_loot_recv(0, pk, len, now + 20);
    CHECK(lt_tombed(&NETL.L, theirs));
    // 2. NLO_ADD past rate limit or tombed/dup must NOT call lt_retract_src
    uint32_t mydrop = (200u << 24) | 101u;
    mine.gid = mydrop;
    CHECK(lt_add(&NETL.L, &mine, now + 30, NULL) == LTR_NEW);
    NETL.own_src[0].hid = 0x88888888u, NETL.own_src[0].at = now + 30;
    // 2a. tombed gid from lower id (31 < 200) must NOT retract our drop
    NetLootAdd bad;
    memset(&bad, 0, sizeof bad);
    bad.gid = theirs, bad.kind = NLK_DROP, bad.src = 0x88888888u;
    snprintf(bad.name, sizeof bad.name, "Item_Fruit_A");
    len = net_pack_loot_add(31, 4, &bad, 1, pk, (int)sizeof pk);
    net_loot_recv(0, pk, len, now + 40);
    CHECK(NETL.st.ties_lost == 0 && lt_find(&NETL.L, mydrop) >= 0);
    // 2b. rate-limited fresh gid from lower id must NOT retract our drop
    NETL.addw_at[0] = now + 40, NETL.addw_n[0] = LT_ADD_PER_MIN;
    bad.gid = (31u << 24) | 51u;
    len = net_pack_loot_add(31, 5, &bad, 1, pk, (int)sizeof pk);
    net_loot_recv(0, pk, len, now + 50);
    CHECK(NETL.st.ties_lost == 0 && NETL.st.add_rate == 1 && lt_find(&NETL.L, mydrop) >= 0);
    // 2c. valid new gid within rate limit DOES retract our drop and keeps theirs on NETL.L
    NETL.addw_n[0] = 0;
    bad.gid = (31u << 24) | 52u;
    len = net_pack_loot_add(31, 6, &bad, 1, pk, (int)sizeof pk);
    net_loot_recv(0, pk, len, now + 60);
    CHECK(NETL.st.ties_lost == 1 && lt_find(&NETL.L, mydrop) < 0 && lt_find(&NETL.L, bad.gid) >= 0);
    NET.melty = false;
    memset(&NETL, 0, sizeof NETL);
}

static int g_t8_brk_hits;
static bool t8_link_pos(float p[3]) { p[0] = 0, p[1] = 0, p[2] = 0; return true; }
static int t8_brk_hit(uint64_t actor, int life) { (void)actor; g_t8_brk_hits++; return life - 1; }
static size_t t8_readable(uint64_t a, size_t n) { (void)a; return n; }
static bool t8_in_frame(void) { return true; }

static uint8_t *t8_alloc_guest_page(void) {
    for (uint64_t addr = 0x7000200000ull; addr < 0x7004000000ull; addr += 0x100000ull) {
        void *p = VirtualAlloc((void *)(uintptr_t)addr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p) return (uint8_t *)p;
    }
    return NULL;
}

static void test_objs_load_and_pause(void) {
    reset_all();
    memset(&NOB, 0, sizeof NOB);
    g_net_objs = 1;
    bool old_raw = g_nudp_raw, old_kset = NU.key.set;
    g_nudp_raw = false, NU.key.set = true;
    NET.on = true, NET.melty = false, NET.me = 1;
    NET.slot[0].used = true, NET.slot[0].p.player = 2, NET.slot[0].p.st = PEER_LIVE;
    snprintf(NET.slot[0].p.name, sizeof NET.slot[0].p.name, "Peer");
    NOB.bound = true, NOB.room = true;
    // Part 1: NET.loading clears NOB.nnr, NOB.nkn, NOB.tk so post-load scan cannot emit fake NOE_BREAK
    NOB.nnr = 1, NOB.nr[0].h = 0x11223344u;
    NOB.nkn = 1, NOB.kn[0].h = 0x11223344u;
    NOB.tk[0].h = 0x11223344u;
    float L[3] = {0, 0, 0};
    NET.loading = true;
    net_objs_frame(false, L, 10000);
    CHECK(NOB.room && NOB.nnr == 0 && NOB.nkn == 0 && NOB.tk[0].h == 0);
    // Part 2: net_objs_recv must NOT call no_apply (brk_hit) while !NET.driven (paused) or NET.loading
    uint8_t *pg = t8_alloc_guest_page();
    CHECK(pg != NULL);
    if (pg) {
        memset(pg, 0, 4096);
        uint64_t act = (uint64_t)(uintptr_t)pg;
        uint64_t unit = (uint64_t)(uintptr_t)(pg + 0x800);
        *(uint32_t *)(pg + 0x60) = 77;
        *(uint8_t *)(pg + 0x64) = 1;  // awake
        *(uint64_t *)(pg + 0x68) = unit;
        *(uint32_t *)(pg + 0x800 + 0x40) = 77;
        *(uint64_t *)(pg + 0x800 + 0x48) = act;
        SwApi api;
        memset(&api, 0, sizeof api);
        api.size = sizeof api, api.readable = t8_readable, api.in_frame = t8_in_frame;
        NOB.api = &api, NOB.link_pos = t8_link_pos, NOB.brk_hit = t8_brk_hit, NOB.wake = 0;
        NOB.nnr = 1;
        memset(&NOB.nr[0], 0, sizeof NOB.nr[0]);
        NOB.nr[0].h = 0x55667788u, NOB.nr[0].kind = NOK_BREAK, NOB.nr[0].actor = act, NOB.nr[0].unit = unit, NOB.nr[0].id = 77, NOB.nr[0].life = 1;
        NetObjEv ev = {.op = NOE_BREAK, .kind = NOK_BREAK, .h = 0x55667788u, .pos = {0, 0, 0}, .dir = {0, 0}};
        uint8_t pk[NET_OBJEV_LEN];
        int len = net_pack_objev(2, 1, &ev, pk, (int)sizeof pk);
        CHECK(len > 0);
        g_t8_brk_hits = 0;
        // Paused (!NET.driven): must NOT apply immediately
        NET.loading = false, NET.driven = false, NOB.room = true;
        net_objs_recv(0, NET_OBJEV, pk, len, 11000);
        CHECK(g_t8_brk_hits == 0 && nw_find(&NOB.world, 0x55667788u) >= 0);
        // Loading (NET.loading): must NOT apply immediately
        nw_clear(&NOB.world);
        NET.loading = true, NET.driven = true, NOB.room = true;
        net_objs_recv(0, NET_OBJEV, pk, len, 12000);
        CHECK(g_t8_brk_hits == 0 && nw_find(&NOB.world, 0x55667788u) >= 0);
        // Driven and not loading: DOES apply immediately
        nw_clear(&NOB.world);
        NET.loading = false, NET.driven = true, NOB.room = true;
        net_objs_recv(0, NET_OBJEV, pk, len, 13000);
        CHECK(g_t8_brk_hits == 1);
        VirtualFree(pg, 0, MEM_RELEASE);
    }
    g_nudp_raw = old_raw, NU.key.set = old_kset;
    NET.melty = false, NET.on = false, NET.loading = false, NET.driven = false;
    memset(&NOB, 0, sizeof NOB);
}

static uint8_t *g_t12_pg;
static bool t12_call(Cpu *ctx, uint64_t fn, const SwArgs *a, SwRet *r) {
    (void)ctx;
    if (r) memset(r, 0, sizeof *r);
    if (fn == NOB.wake && g_t12_pg && a && a->x[0] == (uint64_t)(uintptr_t)g_t12_pg) {
        uint64_t act = (uint64_t)(uintptr_t)g_t12_pg;
        uint64_t u2 = (uint64_t)(uintptr_t)(g_t12_pg + 0x900);
        memset(g_t12_pg + 0x800, 0, 0x80);  // old unit cleared on wake
        *(uint32_t *)(g_t12_pg + 0x900 + 0x40) = 99;
        *(uint64_t *)(g_t12_pg + 0x900 + 0x48) = act;
        *(uint64_t *)(g_t12_pg + 0x68) = u2;
        *(uint8_t *)(g_t12_pg + 0x64) = 1;  // awake
        return true;
    }
    return true;
}

static void test_objs_wake_unit_12(void) {
    reset_all();
    memset(&NOB, 0, sizeof NOB);
    g_net_objs = 1, g_mag_guard = 0;
    uint8_t *pg = t8_alloc_guest_page();
    CHECK(pg != NULL);
    if (!pg) return;
    g_t12_pg = pg;
    memset(pg, 0, 4096);
    uint64_t act = (uint64_t)(uintptr_t)pg;
    uint64_t u1 = (uint64_t)(uintptr_t)(pg + 0x800);
    uint64_t u2 = (uint64_t)(uintptr_t)(pg + 0x900);
    *(uint32_t *)(pg + 0x60) = 99;
    *(uint8_t *)(pg + 0x64) = 2;  // sleeping
    *(uint64_t *)(pg + 0x68) = u1;
    *(uint32_t *)(pg + 0x800 + 0x40) = 99;
    *(uint64_t *)(pg + 0x800 + 0x48) = act;
    SwApi api;
    memset(&api, 0, sizeof api);
    api.size = sizeof api, api.readable = t8_readable, api.in_frame = t8_in_frame, api.call = t12_call;
    NOB.api = &api, NOB.wake = 0x7001515988ull, NOB.body_to = 0x7001520000ull, NOB.set_mtx = 0x700152261cull;
    NoTrk *t = &NOB.tk[0];
    t->h = 0xCAFE1234u, t->actor = act, t->unit = u1, t->id = 99, t->fragile = false;
    t->o.hold = 5, t->o.his_id = 2;
    float L[3] = {0, 0, 0};
    // Frame 1: wakes actor and relocates +0x68 from u1 to u2
    no_moves_follow(L, 20000);
    CHECK(t->unit == u2);
    // Frame 2: must stay alive and keep following (not abort with hold = 0)
    no_moves_follow(L, 20016);
    CHECK(t->o.hold > 0);
    // Part 2: on step == 2 (hold == 1), if no_wake refuses (state == 0), hold must stay 1
    *(uint8_t *)(pg + 0x64) = 0;  // still being made -> wake refused
    t->o.hold = 1;
    no_moves_follow(L, 20032);
    CHECK(t->o.hold == 1);
    g_t12_pg = NULL;
    VirtualFree(pg, 0, MEM_RELEASE);
    memset(&NOB, 0, sizeof NOB);
}

static void test_magslam_free_f2(void) {
    reset_all();
    memset(&NOB, 0, sizeof NOB);
    memset(no_feet_trk, 0, sizeof no_feet_trk);
    bool old_raw = g_nudp_raw, old_kset = NU.key.set;
    int old_objs = g_net_objs, old_mv = g_net_movers, old_horse = g_net_horse, old_bump = g_net_bump, old_msf = g_magslam_free;
    g_nudp_raw = false, NU.key.set = true;
    NET.on = true, NET.melty = false, NET.me = 1;
    NET.slot[0].used = true, NET.slot[0].p.player = 2, NET.slot[0].p.st = PEER_LIVE;
    NetSnap sn;
    memset(&sn, 0, sizeof sn);
    sn.player = 2, sn.seq = 1, sn.feet[0] = 10, sn.feet[1] = 20, sn.feet[2] = 30;
    peer_on_snap(&NET.slot[0].p, &sn, 9900);
    sn.seq = 2;
    peer_on_snap(&NET.slot[0].p, &sn, 9950);
    NOB.bound = true;
    // With netobjs=0, netmovers=0, nethorse=0, netbump=0, magslamfree=1: net_objs_frame MUST update NOB.our_at and no_feet_trk[2]
    g_net_objs = 0, g_net_movers = 0, g_net_horse = 0, g_net_bump = 0, g_magslam_free = 1;
    float L[3] = {10, 20, 30};
    net_objs_frame(true, L, 10050);
    CHECK(NOB.our_at == 10050 && NOB.our_feet[0] == 10.0f);
    CHECK(no_feet_trk[2].at == 10050);
    // Turning magslamfree=0 (all 5 keys 0) clears NOB.our_at
    g_magslam_free = 0;
    net_objs_frame(true, L, 10100);
    CHECK(NOB.our_at == 0);
    // Leaving room (!room) clears NOB.our_at even with magslamfree=1
    g_magslam_free = 1;
    net_objs_frame(true, L, 10150);
    CHECK(NOB.our_at == 10150);
    NU.key.set = false;
    net_objs_frame(true, L, 10200);
    CHECK(NOB.our_at == 0);
    // Restore
    g_nudp_raw = old_raw, NU.key.set = old_kset;
    g_net_objs = old_objs, g_net_movers = old_mv, g_net_horse = old_horse, g_net_bump = old_bump, g_magslam_free = old_msf;
    NET.on = false;
    memset(&NOB, 0, sizeof NOB);
    memset(no_feet_trk, 0, sizeof no_feet_trk);
}

static void test_feet_trk_reset_f3(void) {
    reset_all();
    memset(&NOB, 0, sizeof NOB);
    memset(no_feet_trk, 0, sizeof no_feet_trk);
    // 1. net_slot_free after 10 s timeout (p.st == PEER_NONE) MUST still clear no_feet_trk[player]
    NET.slot[0].used = true, NET.slot[0].p.player = 31, NET.slot[0].p.st = PEER_NONE;
    no_feet_trk[31].have = true, no_feet_trk[31].t_at = 5000, no_feet_trk[31].t[0] = 123.0f;
    net_slot_free(0);
    CHECK(!no_feet_trk[31].have && no_feet_trk[31].t_at == 0);
    // 2. net_slot_join MUST clear stale no_feet_trk[player]
    no_feet_trk[42].have = true, no_feet_trk[42].t_at = 6000;
    int k = net_slot_join(g_lo, 48123, 42, "Joiner", NET_HELLO, 7000);
    CHECK(k >= 0 && !no_feet_trk[42].have && no_feet_trk[42].t_at == 0);
    net_slot_free(k);
    // 3. Leaving room clears entire no_feet_trk
    no_feet_trk[77].have = true, no_feet_trk[77].t_at = 8000;
    bool old_raw = g_nudp_raw, old_kset = NU.key.set;
    g_nudp_raw = false, NU.key.set = false, NET.on = true, NET.melty = false;
    NOB.bound = true, NOB.room = true;
    float L[3] = {0, 0, 0};
    net_objs_frame(true, L, 9000);
    CHECK(!no_feet_trk[77].have && no_feet_trk[77].t_at == 0);
    g_nudp_raw = old_raw, NU.key.set = old_kset, NET.on = false;
    memset(&NOB, 0, sizeof NOB);
}

static bool t3_call(Cpu *ctx, uint64_t fn, const SwArgs *a, SwRet *r) {
    (void)ctx; (void)fn; (void)a;
    if (r) memset(r, 0, sizeof *r), r->x0 = 1;
    return true;
}

static void test_horse_orphan_sec_3(void) {
    reset_all();
    memset(&NOB, 0, sizeof NOB);
    memset(&NHS, 0, sizeof NHS);
    NhShared *s = (NhShared *)calloc(1, sizeof *s);
    CHECK(s != NULL);
    if (!s) return;
    NHS.sh = s;
    for (int k = 0; k < NET_MAX_PEERS; k++) {
        for (int p = 0; p < NH_PARTS; p++) s->part[k][p].hd = -1;
        for (int p = 0; p < NH_POOL; p++) s->pool[k][p].hd = -1;
    }
    for (int p = 0; p < NH_ORPHANS; p++) s->orphan[p].hd = -1;
    // 1. Fill all 24 orphan slots, then nh_delete a pending piece at hd = 5 -> hd 5 MUST be permanently retired
    for (int i = 0; i < NH_ORPHANS; i++) s->orphan[i].pending = true, s->orphan[i].hd = (int16_t)(10 + i);
    NhPiece abandoned;
    memset(&abandoned, 0, sizeof abandoned);
    abandoned.pending = true, abandoned.hd = 5;
    snprintf(abandoned.name, sizeof abandoned.name, "GameRomHorse");
    nh_delete(&abandoned);
    CHECK(s->hd_free_at[5] == UINT64_MAX);
    bool reused5 = false;
    for (int i = 0; i < NH_HANDLES * 2; i++) {
        int h = nh_new_handle(s, 100000);
        if (h == 5) reused5 = true;
    }
    CHECK(!reused5);
    // 2. nh_request refuses when fewer than 4 orphan slots remain (21 busy = 3 free)
    for (int i = 0; i < 3; i++) s->orphan[i].pending = false, s->orphan[i].hd = -1;
    uint8_t *pg = t8_alloc_guest_page();
    CHECK(pg != NULL);
    if (pg) {
        memset(pg, 0, 4096);
        uint64_t cr_p = (uint64_t)(uintptr_t)(pg + 0x100);
        uint64_t cr_obj = (uint64_t)(uintptr_t)(pg + 0x180);
        uint64_t ho_p = (uint64_t)(uintptr_t)(pg + 0x200);
        uint64_t ho_obj = (uint64_t)(uintptr_t)(pg + 0x280);
        uint64_t heap_obj = (uint64_t)(uintptr_t)(pg + 0x300);
        *(uint64_t *)(pg + 0x100) = cr_obj;
        *(uint64_t *)(pg + 0x180) = cr_obj;
        *(uint64_t *)(pg + 0x200) = ho_obj;
        *(uint64_t *)(pg + 0x280) = ho_obj;
        *(uint64_t *)(pg + 0x280 + 0x28) = heap_obj;
        SwApi api;
        memset(&api, 0, sizeof api);
        api.size = sizeof api, api.readable = t8_readable, api.in_frame = t8_in_frame, api.call = t3_call;
        NOB.api = &api, NOB.creator_p = cr_p, NOB.heap_p = ho_p, NOB.req = 0x7001500000ull;
        NhPiece reqp;
        memset(&reqp, 0, sizeof reqp);
        reqp.hd = -1;
        // 3 free orphan slots (< 4) -> nh_request MUST refuse
        CHECK(!nh_request(&reqp, "GameRomHorse", 100000));
        // 4 free orphan slots (>= 4) -> nh_request succeeds
        s->orphan[3].pending = false, s->orphan[3].hd = -1;
        CHECK(nh_request(&reqp, "GameRomHorse", 100000) && reqp.pending);
        reqp.pending = false, reqp.hd = -1;
        // Now test nh_pool_piece preferring non-pending eviction:
        uint64_t act = (uint64_t)(uintptr_t)(pg + 0x400);
        uint64_t unit = (uint64_t)(uintptr_t)(pg + 0x800);
        *(uint32_t *)(pg + 0x400 + 0x60) = 11;
        *(uint8_t *)(pg + 0x400 + 0x64) = 1;
        *(uint64_t *)(pg + 0x400 + 0x68) = unit;
        *(uint32_t *)(pg + 0x800 + 0x40) = 11;
        *(uint64_t *)(pg + 0x800 + 0x48) = act;
        // Fill pool[0][0..NH_POOL-1]: slot 0 is pending, slot 1 is non-pending (actor), slots 2..NH_POOL-1 are pending
        for (int i = 0; i < NH_POOL; i++) {
            memset(&s->pool[0][i], 0, sizeof s->pool[0][i]);
            s->pool[0][i].hd = -1;
            if (i == 1) s->pool[0][i].actor = act, s->pool[0][i].unit = unit, s->pool[0][i].id = 11;
            else s->pool[0][i].pending = true, s->pool[0][i].hd = (int16_t)(40 + i);
        }
        uint32_t orph0 = NHS.st.orphaned;
        NhPiece incoming;
        memset(&incoming, 0, sizeof incoming);
        incoming.pending = true, incoming.hd = 50;
        float L[3] = {0, 0, 0};
        nh_pool_piece(0, &incoming, L);
        // Must have evicted non-pending slot 1 (0 new orphans) and kept pending slot 0 intact!
        CHECK(NHS.st.orphaned == orph0 && s->pool[0][0].pending && s->pool[0][0].hd == 40 && s->pool[0][1].hd == 50);
        VirtualFree(pg, 0, MEM_RELEASE);
    }
    free(s);
    memset(&NHS, 0, sizeof NHS);
    memset(&NOB, 0, sizeof NOB);
}

static void test_fire_sec_14p2(void) {
    reset_all();
    g_net_fire = true, g_net_fire_log = true;
    NET.slot[0].used = true, NET.slot[0].p.player = 77, NET.slot[0].p.st = PEER_LIVE;
    g_nfr = 0, g_fr_ret = 0, g_log[0] = 0;
    NETF.rx_left = 30;
    uint8_t pk[NET_PKT_MAX];
    // 1. Huge r/h (655.35 m) must be clamped to <= 10.0f before calling fire_world_remote
    NetFireEnt big = {{10, 20, 30}, 65535, 65535, NFRF_LAST};
    int len = net_pack_fire(77, 1, &big, 1, pk, (int)sizeof pk);
    CHECK(len > 0);
    net_fire_recv(0, pk, len);
    CHECK(g_nfr == 1 && g_fr[0].r <= 10.0f && g_fr[0].h <= 10.0f);
    // 2. Flood of 20 remote fire packets must rate-limit "[net] fire rx" logs (<= 8 per 2 s window)
    g_log[0] = 0;
    for (uint16_t s = 2; s <= 21; s++) {
        NetFireEnt e = {{10, 20, 30}, 200, 100, 0};
        len = net_pack_fire(77, s, &e, 1, pk, (int)sizeof pk);
        net_fire_recv(0, pk, len);
    }
    int lines = 0;
    for (const char *p = g_log; (p = strstr(p, "[net] fire rx")) != NULL; p += 13) lines++;
    CHECK(lines <= 8);
}

static int lt_p1b_enemies(uint64_t *a, float (*p)[3], int32_t *l, int cap) { (void)a; (void)p; (void)l; (void)cap; return 0; }
static int g_p1b_del_calls;
static uint64_t g_p1b_del_actor;
static bool lt_p1b_call(Cpu *ctx, uint64_t fn, const SwArgs *a, SwRet *r) {
    (void)ctx;
    if (r) memset(r, 0, sizeof *r);
    if (fn == NETL.s_del && a) g_p1b_del_calls++, g_p1b_del_actor = a->x[0];
    return true;
}

static void test_loot_st0_p1b(void) {
    reset_all();
    memset(&NETL, 0, sizeof NETL);
    memset(g_lt_mem, 0, sizeof g_lt_mem);
    static SwApi api;
    memset(&api, 0, sizeof api);
    api.size = sizeof api, api.read = lt_fake_read, api.actor_name = lt_fake_name, api.in_frame = lt_fake_in_frame, api.call = lt_p1b_call;
    NETL.api = &api, NETL.enemies = lt_p1b_enemies, NETL.sites = true, NETL.tried = true;
    NETL.s_pinfo = LT_TBASE + 0x400;
    NETL.s_wake = 0x7001515988ull, NETL.s_out = 0x7001516000ull, NETL.s_del = 0x7001517000ull;
    uint64_t player = LT_TBASE + 0x2000, item = LT_TBASE + 0x1000;
    uint64_t up = LT_TBASE + 0x200, ui = LT_TBASE + 0x300;
    lt_mput64(0x400, LT_TBASE + 0x480);
    lt_mput64(0x480 + 0x60, player);
    lt_mput32(0x2000 + 0x60, 1); lt_mput64(0x2000 + 0x68, up);
    lt_mput64(0x200 + 0x00, 0x7777ull); lt_mput64(0x200 + 0x18, ui + 0x10);
    lt_mput32(0x200 + 0x40, 1); lt_mput64(0x200 + 0x48, player);
    lt_mput32(0x1000 + 0x60, 42); g_lt_mem[0x1000 + 0x64] = 0; lt_mput64(0x1000 + 0x68, ui);  // st=0 (SWGR_MAKING)
    lt_mput32(0x1000 + 0x640, 0x12345678u);
    float m[12] = {1, 0, 0, 1.0f, 0, 1, 0, 2.0f, 0, 0, 1, 3.0f};
    memcpy(g_lt_mem + 0x1000 + 0x398, m, sizeof m);
    lt_mput64(0x300 + 0x00, 0x7777ull); lt_mput64(0x300 + 0x10, up + 0x10);
    lt_mput32(0x300 + 0x40, 42); lt_mput64(0x300 + 0x48, item);
    lt_map_add(&NETL.M, 0x12345678u, 7, "Item_Fruit_A");
    NETL.M.fst[0] = 1;
    g_net_loot = true, g_net_loot_log = true, g_net_loot_st0 = false;
    NET.me = 1, NET.melty = true;
    float link[3] = {0, 2.0f, 0};
    // 1. Default OFF (g_net_loot_st0 == false): wake guard refuses, s_del NOT called
    g_p1b_del_calls = 0, g_p1b_del_actor = 0, g_log[0] = 0;
    lt_scan(link, 10000, true);
    CHECK(g_p1b_del_calls == 0 && NETL.st.st0_del == 0 && NETL.st.wake_refused == 1);
    // 2. Enable via live key "set netlootst0 1": state-0 map item deleted directly without waking
    CHECK(net_loot_live_set("netlootst0", 1) && g_net_loot_st0);
    g_log[0] = 0;
    lt_scan(link, 20000, true);
    CHECK(g_p1b_del_calls == 1 && g_p1b_del_actor == item && NETL.st.st0_del == 1 && NETL.st.wake_refused == 1);
    CHECK(strstr(g_log, "state 0 here: deleted, not woken (s303)") != NULL);
    CHECK(strstr(g_log, "NOT taken out yet") == NULL);
    // 3. Turn back OFF via live key
    CHECK(net_loot_live_set("netlootst0", 0) && !g_net_loot_st0);
    NET.melty = false, g_net_loot_log = false;
    memset(&NETL, 0, sizeof NETL);
}

// (s306 loot) the same one-map-item world as test_loot_st0_p1b: a friend (7) took HashId 0x12345678, our actor 42 lies here in
// state st; the fake call counts deletes (s_del) and take-outs (s_out)
static int g_s306_del, g_s306_out;
static bool lt_s306_call(Cpu *ctx, uint64_t fn, const SwArgs *a, SwRet *r) {
    (void)ctx;
    if (r) memset(r, 0, sizeof *r);
    if (fn == NETL.s_del && a) g_s306_del++;
    if (fn == NETL.s_out && a) g_s306_out++;
    return true;
}
static void lt_s306_world(SwApi *api, uint8_t st) {
    reset_all();
    memset(&NETL, 0, sizeof NETL);
    memset(g_lt_mem, 0, sizeof g_lt_mem);
    memset(api, 0, sizeof *api);
    api->size = sizeof *api, api->read = lt_fake_read, api->actor_name = lt_fake_name, api->in_frame = lt_fake_in_frame, api->call = lt_s306_call;
    NETL.api = api, NETL.enemies = lt_p1b_enemies, NETL.sites = true, NETL.tried = true;
    NETL.s_pinfo = LT_TBASE + 0x400;
    NETL.s_wake = 0x7001515988ull, NETL.s_out = 0x7001516000ull, NETL.s_del = 0x7001517000ull;
    uint64_t player = LT_TBASE + 0x2000, item = LT_TBASE + 0x1000;
    uint64_t up = LT_TBASE + 0x200, ui = LT_TBASE + 0x300;
    lt_mput64(0x400, LT_TBASE + 0x480);
    lt_mput64(0x480 + 0x60, player);
    lt_mput32(0x2000 + 0x60, 1); lt_mput64(0x2000 + 0x68, up);
    lt_mput64(0x200 + 0x00, 0x7777ull); lt_mput64(0x200 + 0x18, ui + 0x10);
    lt_mput32(0x200 + 0x40, 1); lt_mput64(0x200 + 0x48, player);
    lt_mput32(0x1000 + 0x60, 42); g_lt_mem[0x1000 + 0x64] = st; lt_mput64(0x1000 + 0x68, ui);
    lt_mput32(0x1000 + 0x640, 0x12345678u);
    float m[12] = {1, 0, 0, 1.0f, 0, 1, 0, 2.0f, 0, 0, 1, 3.0f};
    memcpy(g_lt_mem + 0x1000 + 0x398, m, sizeof m);
    lt_mput64(0x300 + 0x00, 0x7777ull); lt_mput64(0x300 + 0x10, up + 0x10);
    lt_mput32(0x300 + 0x40, 42); lt_mput64(0x300 + 0x48, item);
    lt_map_add(&NETL.M, 0x12345678u, 7, "Item_Fruit_A");
    NETL.M.fst[0] = 1;
    g_net_loot = true, g_net_loot_log = true, g_net_loot_st0 = false, g_net_loot_load = false;
    NET.me = 1, NET.melty = true;
    g_s306_del = g_s306_out = 0;
}

// (s306 loot, s305 mpbugs305 diff 1) netlootload: a load forgets the wake guard's give-ups only with the key on
static void test_loot_load_stuck_s306(void) {
    static SwApi api;
    float link[3] = {0, 2.0f, 0};
    for (int key = 0; key < 2; key++) {
        lt_s306_world(&api, 0);
        if (key) CHECK(net_loot_live_set("netlootload", 1) && g_net_loot_load);
        CHECK(net_loot_live_set("netlootload", key) && g_net_loot_load == (key != 0));  // (no change: still true, nothing else)
        // 30 s of state-0 refusals: given up
        for (uint64_t t = 10000; t <= 40000; t += 6000) lt_scan(link, t, true);
        CHECK(NETL.wake_gaveup == 1 && lt_stuck_quit(0x12345678u) && g_s306_out == 0 && g_s306_del == 0);
        uint32_t refused = NETL.st.wake_refused;
        lt_scan(link, 47000, true);  // (given up: not even looked at)
        CHECK(NETL.st.wake_refused == refused && g_s306_out == 0);
        uint32_t lastouts = NETL.outs[0].id;
        // a Continue: the real item comes back awake (st=1) in the world the load made
        g_lt_mem[0x1000 + 0x64] = 1;
        NETL.M.fst[0] = 1;
        g_log[0] = 0;
        g_ev_log = 1;
        net_loot_on_load();
        g_ev_log = 0;
        CHECK(strstr(g_log, key ? "EV loot.load " : "EV loot.load ") != NULL && strstr(g_log, key ? "stuck=cleared n=1 key=1" : "stuck=kept n=1 key=0") != NULL);  // (s306 small: the EV line)
        CHECK(NETL.M.fst[0] == 0);  // (neon #7, both ways)
        CHECK(NETL.outs[0].id == lastouts);  // (the "taken out lately" ring is never wiped: lt_out_lately keeps its 5 s)
        if (!key) {
            CHECK(lt_stuck_quit(0x12345678u) && NETL.load_clr == 0 && NETL.wake_gaveup == 1);
            lt_scan(link, 60000, true);
            CHECK(g_s306_out == 0 && NETL.st.map_out == 0);  // (today: it stays a duplicate)
        } else {
            CHECK(!lt_stuck_quit(0x12345678u) && NETL.nstuck == 0 && NETL.load_clr == 1);
            CHECK(strstr(g_log, "give-ups forgotten (netlootload 1)") != NULL);
            lt_scan(link, 60000, true);
            CHECK(g_s306_out == 1 && NETL.st.map_out == 1);  // (taken out after all)
            lt_scan(link, 61000, true);
            CHECK(g_s306_out == 1);  // (the same actor a moment later: lt_out_lately, not asked again)
            CHECK(net_loot_live_set("netlootload", 0) && !g_net_loot_load);
        }
    }
    NET.melty = false, g_net_loot_log = false, g_net_loot_load = false;
    memset(&NETL, 0, sizeof NETL);
}

// (s306 loot, s305 mpbugs305 diff 2) netlootst0's cap: 2 direct deletes of one HashId, then the old refuse / give-up path;
// net_loot_reset (net on) starts it anew; netlootst0 0 never deletes
static void test_loot_st0_cap_s306(void) {
    static SwApi api;
    float link[3] = {0, 2.0f, 0};
    lt_s306_world(&api, 0);
    lt_scan(link, 10000, true);
    CHECK(g_s306_del == 0 && NETL.st.wake_refused == 1 && NETL.st0q.n == 0);  // (key off: no delete, the cap untouched)
    CHECK(net_loot_live_set("netlootst0", 1) && g_net_loot_st0);
    lt_scan(link, 20000, true);
    lt_scan(link, 30000, true);  // (BotW made it anew in state 0: deleted once more)
    CHECK(g_s306_del == 2 && NETL.st.st0_del == 2 && NETL.st.wake_refused == 1 && NETL.st0_capped == 0);
    g_log[0] = 0;
    lt_scan(link, 40000, true);
    CHECK(g_s306_del == 2 && NETL.st.st0_del == 2 && NETL.st0_capped == 1 && NETL.st.wake_refused == 2);
    CHECK(strstr(g_log, "not deleted again (s306 cap") != NULL);
    for (uint64_t t = 46000; t <= 76000; t += 6000) lt_scan(link, t, true);
    CHECK(g_s306_del == 2 && NETL.wake_gaveup == 1 && lt_stuck_quit(0x12345678u));  // (the give-up, as with the key off)
    // net on again: the cap (and the give-up) start anew
    net_loot_reset(80000);
    CHECK(NETL.st0q.n == 0 && NETL.st0q.e[0].hid == 0 && !lt_stuck_quit(0x12345678u));
    lt_map_add(&NETL.M, 0x12345678u, 7, "Item_Fruit_A");  // (lt_forget emptied the map list: the friend's take again)
    NETL.M.fst[0] = 1;
    lt_scan(link, 90000, true);
    CHECK(g_s306_del == 3);
    CHECK(net_loot_live_set("netlootst0", 0) && !g_net_loot_st0);
    lt_scan(link, 100000, true);
    CHECK(g_s306_del == 3);
    NET.melty = false, g_net_loot_log = false;
    memset(&NETL, 0, sizeof NETL);
}

static bool ev_line_valid(const char *line, const char *want_ev) {
    char pfx[64];
    snprintf(pfx, sizeof pfx, "EV %s ", want_ev);
    if (strncmp(line, pfx, strlen(pfx))) return false;
    bool has_t = false, has_f = false;
    const char *p = line + strlen(pfx);
    while (*p && *p != '\n') {
        while (*p == ' ') p++;
        if (!*p || *p == '\n') break;
        const char *q = p;
        while (*q && *q != ' ' && *q != '\n') q++;
        const char *eq = memchr(p, '=', (size_t)(q - p));
        if (!eq || eq == p || eq + 1 >= q) return false;
        if (eq - p == 1 && p[0] == 't') has_t = true;
        if (eq - p == 1 && p[0] == 'f') has_f = true;
        p = q;
    }
    return has_t && has_f;
}

static bool log_has_ev(const char *ev, const char *sub) {
    char pfx[64];
    snprintf(pfx, sizeof pfx, "EV %s ", ev);
    for (const char *p = g_log; *p; ) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len >= strlen(pfx) && !strncmp(p, pfx, strlen(pfx))) {
            char tmp[512];
            size_t cl = len < sizeof tmp - 1 ? len : sizeof tmp - 1;
            memcpy(tmp, p, cl);
            tmp[cl] = 0;
            if (ev_line_valid(tmp, ev) && (!sub || strstr(tmp, sub) != NULL)) return true;
        }
        p = nl ? nl + 1 : p + len;
    }
    return false;
}

static void test_evlog_w3(void) {
    reset_all();
    CHECK(g_ev_log == 0);
    g_ev_frame = 1234;
    // 1. Default OFF: net_kills_own / lt_stuck_refused emit NO "EV " lines
    g_log[0] = 0;
    g_net_kills = true, g_net_kills_log = true;
    net_kills_own(0xa9c0055bu, "Enemy_Bokoblin_Junior", 50000);
    CHECK(strstr(g_log, "EV ") == NULL);
    // 2. Enable via live key "set evlog 1"
    CHECK(net_live_set("evlog", 1) && g_ev_log == 1);
    g_log[0] = 0;
    net_kills_own(0x11112222u, "Enemy_Bokoblin_Junior", 50010);
    net_kills_edmg(-1, 0x33334444u, 1, 50020);
    CHECK(log_has_ev("kill", "f=1234 hid=11112222 by=self src=own"));
    CHECK(log_has_ev("kill", "f=1234 hid=33334444 by=peer src=edmg"));
    // Human line still present
    CHECK(strstr(g_log, "[kills] + hid=11112222") != NULL);
    // 3. esync.owner
    EsCtx ec;
    memset(&ec, 0, sizeof ec);
    ec.me = 1, ec.np = 2;
    ec.pl[0].id = 1; snprintf(ec.pl[0].name, sizeof ec.pl[0].name, "Sora One");
    ec.pl[1].id = 2; snprintf(ec.pl[1].name, sizeof ec.pl[1].name, "Friend Two");
    EsEnt ee;
    memset(&ee, 0, sizeof ee);
    ee.hid = 0x55556666u, ee.owner = -1;
    g_log[0] = 0;
    es_assign(&ec, &ee, 1, " (first sample)", 50030);
    CHECK(log_has_ev("esync.owner", "hid=55556666 from=none to=Friend_Two by=peer why=first_sample"));
    // 4. loot.mine & loot.giveup
    memset(&NETL, 0, sizeof NETL);
    NET.me = 1, g_net_loot_log = true;
    LtItem it;
    memset(&it, 0, sizeof it);
    it.actor = 0x7000100000ull, it.id = 9, it.pos[0] = 1, it.pos[1] = 2, it.pos[2] = 3;
    snprintf(it.name, sizeof it.name, "Item_Enemy_00");
    g_log[0] = 0;
    lt_mine(&it, NLK_DROP, 0xa9c0055bu, 50040);
    CHECK(log_has_ev("loot.mine", "name=Item_Enemy_00"));
    CHECK(log_has_ev("loot.mine", "kind=drop src=a9c0055b"));
    g_log[0] = 0;
    lt_stuck_refused("Item_Fruit_A", 0x77778888u, 50000);
    lt_stuck_refused("Item_Fruit_A", 0x77778888u, 50000 + LT_STUCK_MS);
    CHECK(log_has_ev("loot.giveup", "name=Item_Fruit_A hid=77778888 sec=30"));
    // 5. Turn back OFF via live key
    CHECK(net_live_set("evlog", 0) && g_ev_log == 0);
    g_net_kills_log = false, g_net_loot_log = false;
    memset(&NETL, 0, sizeof NETL);
}

// (neon s304-5) MagicDNS / hostname pin list resolution + masked logging (resolved once on peer list read)
static void test_pin_list_hostname(void) {
    reset_all();
    g_log[0] = 0;
    int added = net_pin_list("localhost:7791, 10.0.0.2:7792, no-such-peer.invalid:7793", 100);
    CHECK(added == 2);
    CHECK(NET.ntg == 2);
    uint32_t lo = 0, ten = 0;
    CHECK(nsock_parse_ip("127.0.0.1", &lo) && nsock_parse_ip("10.0.0.2", &ten));
    CHECK(NET.tg[0].ip == lo && NET.tg[0].port == 7791 && NET.tg[0].pinned);
    CHECK(NET.tg[1].ip == ten && NET.tg[1].port == 7792 && NET.tg[1].pinned);
    CHECK(strstr(g_log, "peer pinned to \"l...\" (9 letters) -> 127.0.0.1:7791") != NULL);   // (s305 F2) host name masked
    CHECK(strstr(g_log, "localhost") == NULL);
    CHECK(strstr(g_log, "peer pinned to 10.0.0.2:7792") != NULL);
    CHECK(strstr(g_log, "pin \"n...\"") != NULL);
}

// (s306 dns) `set netdns 1`: a peer name is kept (counts as a pin), looked up on the worker (a FAKE resolver here: no DNS),
// retried 5 / 10 s later, becomes a pin on its answer, moves with a new answer, is asked again after a timeout; never shown in
// the log; "net peer off" / netdns 0 / unload as the header says. Key off = the one-shot path (test_pin_list_hostname above).
static volatile LONG g_fk_calls, g_fk_fail;
static uint32_t g_fk_ip;
static bool fk_resolve(const char *host, uint32_t *ip) {
    __atomic_add_fetch(&g_fk_calls, 1, __ATOMIC_SEQ_CST);
    if (strcmp(host, "alexs-pc") || __atomic_load_n(&g_fk_fail, __ATOMIC_SEQ_CST)) return false;
    *ip = g_fk_ip;
    return true;
}
static bool dns_pump_until(uint64_t now, bool (*cond)(void)) {  // (the worker runs for real: wait for its answer, fake clock still)
    for (int t = 0; t < 2000; t++) { net_dns_pump(now); if (cond()) return true; Sleep_ms(1); }
    return false;
}
static bool c_failed(void) { return NDT.nn == 1 && !NDT.n[0].busy && NDT.n[0].fails > 0; }
static bool c_pinned(void) { return NDT.nn == 1 && !NDT.n[0].busy && NDT.n[0].pinned; }
static bool c_moved(void) { return NDT.nn == 1 && !NDT.n[0].busy && NDT.n[0].moves == 1; }
static void test_netdns_glue(void) {
    reset_all();
    ndns_clear(&NDT), memset(&g_ndw, 0, sizeof g_ndw), g_net_dns = 0;  // (s310: the compiled default is 1; this test turns it on itself)
    uint32_t lo = 0, lo2 = 0;
    CHECK(nsock_parse_ip("127.0.0.1", &lo) && nsock_parse_ip("127.0.0.2", &lo2));
    CHECK(net_live_set("netdns", 1) && g_net_dns && strstr(g_log, "netdns on"));
    g_log[0] = 0;
    // a name + a literal: the literal pinned at once as before, the name kept without a lookup on this thread
    g_fk_calls = 0, g_fk_fail = 1, g_fk_ip = lo;
    CHECK(net_pin_list("alexs-pc:47851, 10.0.0.2:47852", 100) == 2);
    g_ndw.fn = fk_resolve;  // (net_dns_add set the real one: swapped before the first pump)
    CHECK(g_fk_calls == 0 && NDT.nn == 1 && NET.ntg == 1 && net_npins() == 2);  // (the name counts as a pin)
    CHECK(strstr(g_log, "peer name \"a...\" (8 letters):47851 pinned: looked up in the background") && !strstr(g_log, "alexs"));
    CHECK(net_pin_list("ALEXS-PC:47851", 100) == 1 && NDT.nn == 1);  // (the same name again: no 2nd entry)
    // 1st lookup fails: said once, retried in 5 s, then 10 s; nothing pinned
    CHECK(dns_pump_until(100, c_failed));
    CHECK(NDT.n[0].fails == 1 && NDT.n[0].next_at == 100 + 5000 && NET.ntg == 1 && strstr(g_log, "not found (try 1;"));
    net_dns_pump(100 + 4999);
    CHECK(!NDT.n[0].busy && g_fk_calls == 1);  // (not due yet)
    g_log[0] = 0;
    CHECK(dns_pump_until(100 + 5000, c_failed) && NDT.n[0].fails == 2 && NDT.n[0].next_at == 100 + 5000 + 10000);
    CHECK(!strstr(g_log, "not found"));  // (later failures only with netdnslog)
    // Tailscale is up now: the next lookup answers, the address becomes a pin (still 2 pins: the name became one)
    g_fk_fail = 0;
    CHECK(dns_pump_until(100 + 15000, c_pinned));
    int tg = net_tg_find(lo, 47851);
    CHECK(tg >= 0 && NET.tg[tg].pinned && NDT.n[0].owned && net_npins() == 2 && NDT.n[0].next_at == 100 + 15000 + NDNS_REFRESH_MS);
    CHECK(strstr(g_log, "peer pinned to \"a...\" (8 letters) -> 127.0.0.1:47851 (looked up in the background, try 3)") && !strstr(g_log, "alexs"));
    // the peer at that address times out: asked again soon (30 s after the last look), the answer moved: the old pin goes
    net_dns_lost(lo, 47851, 100 + 20000);
    CHECK(NDT.n[0].next_at == 100 + 15000 + NDNS_LOST_MS);
    g_fk_ip = lo2;
    CHECK(dns_pump_until(100 + 15000 + NDNS_LOST_MS, c_moved));
    CHECK(net_tg_find(lo, 47851) < 0 && net_tg_find(lo2, 47851) >= 0 && net_npins() == 2 && strstr(g_log, "moved: 127.0.0.1 -> 127.0.0.2"));
    // the table names it, masked
    g_log[0] = 0;
    net_live_line("net peer");
    CHECK(strstr(g_log, "table: 2 pin(s)") && strstr(g_log, "name    \"a...\" (8 letters):47851 -> 127.0.0.2") && !strstr(g_log, "alexs"));
    // net off while a lookup is out: the answer is dropped, the name due again
    NDT.n[0].next_at = 0;
    net_dns_pump(200000);
    CHECK(NDT.n[0].busy);
    ndw_cancel(&g_ndw), ndns_unbusy_all(&NDT, 200001);  // (= net_set_on(false)'s step)
    CHECK(!NDT.n[0].busy && NDT.n[0].next_at == 200001);
    // "net peer off": names and pins gone
    net_live_line("net peer off");
    CHECK(NDT.nn == 0 && NET.ntg == 0 && net_npins() == 0);
    // netdns 0: a name not found yet is dropped, then a name goes the one-shot way again (an invalid one never reaches DNS)
    CHECK(net_pin_list("nobody-here:47853", 300000) == 1 && NDT.nn == 1 && net_npins() == 1);
    g_log[0] = 0;
    CHECK(net_live_set("netdns", 0) && !g_net_dns && NDT.nn == 0 && net_npins() == 0 && strstr(g_log, "names not found yet were dropped"));
    CHECK(net_pin_list("bad_name!:47854", 300000) == 0 && NDT.nn == 0 && strstr(g_log, "pin \"b...\" (15 letters)"));
    // unload: the worker ended (fake answers at once): nothing pinned
    for (int t = 0; t < 2000 && __atomic_load_n(&g_ndw.running, __ATOMIC_SEQ_CST); t++) Sleep_ms(1);
    g_log[0] = 0;
    net_dns_unload();
    CHECK(g_ndw.pins == 0 && !strstr(g_log, "stays in memory"));
    ndns_clear(&NDT), memset(&g_ndw, 0, sizeof g_ndw), g_net_dns = 0;
}

// (neon s304-5) one-time HUD hint on 10 s quiet timeout in a UDP room (never repeats in same session, never on BYE / Melty / loopback, resets on fresh session)
static void test_udp_timeout_hint(void) {
    reset_all();
    memset(&NRN, 0, sizeof NRN);
    NU.hud_pend[0] = 0;
    g_nudp_hud = rn_hud, g_net_note_busy = rn_busy, g_rn_nhud = 0, g_rn_busy = false;
    uint64_t now = 200000;
    Bot B;
    CHECK(bot_open(&B, 47863, 35));
    NET.port = 47862;
    CHECK(net_tg_add(g_lo, 47863, true, 0));
    net_set_on(true);
    NET.me = 201;
    net_name_set("Me");
    // 1. Clean BYE never triggers the timeout hint
    bot_hello(&B, 47862, "Riku", NULL, 0);
    for (int i = 0; i < 60 && !(NET.slot[0].used && NET.slot[0].p.name[0]); i++) Sleep_ms(5), net_tick(NULL, now += 10);
    net_tick(NULL, now += 10);
    bot_bye(&B, 47862), Sleep_ms(5);
    for (int i = 0; i < 20 && NET.slot[0].used; i++) net_tick(NULL, now += 10), Sleep_ms(2);
    net_tick(NULL, now += 10);
    CHECK(NRN.timeout_hints == 0 && !NRN.timeout_hint_said);
    // 2. First 10 s quiet timeout emits the exact hint once
    g_rn_nhud = 0;
    bot_hello(&B, 47862, "Riku", NULL, 0);
    for (int i = 0; i < 60 && !(NET.slot[0].used && NET.slot[0].p.name[0]); i++) Sleep_ms(5), net_tick(NULL, now += 10);
    net_tick(NULL, now += 10);  // "Riku joined the room" -> [0]
    for (int i = 0; i < 120 && NET.slot[0].used; i++) net_tick(NULL, now += 100);  // times out -> "Riku left the room" [1]
    net_tick(NULL, now += 10);  // hint -> [2]
    CHECK(NRN.timeout_hints == 1 && NRN.timeout_hint_said);
    CHECK(g_rn_nhud == 3 && !strcmp(g_rn_hud[2], "No answer from Riku: check Tailscale is on and the firewall allowed Savage Wind"));
    // 3. Second 10 s quiet timeout in the same session does NOT repeat the hint
    g_rn_nhud = 0;
    bot_hello(&B, 47862, "Riku", NULL, 0);
    for (int i = 0; i < 60 && !(NET.slot[0].used && NET.slot[0].p.name[0]); i++) Sleep_ms(5), net_tick(NULL, now += 10);
    net_tick(NULL, now += 10);  // joined [0]
    for (int i = 0; i < 120 && NET.slot[0].used; i++) net_tick(NULL, now += 100);  // left [1]
    net_tick(NULL, now += 10);  // no second hint
    CHECK(NRN.timeout_hints == 1 && g_rn_nhud == 2 && !strcmp(g_rn_hud[1], "Riku left the room"));
    // 4. Fresh session (net off -> on) resets the one-time latch; Melty and loopback never emit it
    net_set_on(false);
    CHECK(!NRN.timeout_hint_said);
    NET.on = true, NET.melty = true;
    NET.slot[0].used = true;
    snprintf(NET.slot[0].p.name, sizeof NET.slot[0].p.name, "MeltyPeer");
    nrn_timeout_hint(0, now);
    CHECK(NRN.timeout_hints == 1 && !NRN.timeout_hint_said);
    NET.melty = false, g_net_loop = true;
    nrn_timeout_hint(0, now);
    CHECK(NRN.timeout_hints == 1 && !NRN.timeout_hint_said);
    g_net_loop = false, NET.slot[0].used = false, NET.on = false;
    nsock_close(&B.s);
    g_nudp_hud = NULL, g_net_note_busy = NULL;
    memset(&NRN, 0, sizeof NRN);
}

// ---- (s309 kwloot) loot's death scan waits for killworld's verdict on a held kill: the real lt_deaths / lt_dynamic / net_edmg_* glue.
// One Junior (HashId via actor +0x7c8 -> +0x58) at the origin, owned by the friend (player 11; we are 12); one Item_Enemy_00 of ours
// lands next to it. The fake game counts deletes (s_del).
static int g_kwl_life, g_kwl_del;
#define KWL_EN (LT_TBASE + 0x3000)
#define KWL_IT (LT_TBASE + 0x1800)
static int kwl_enemies(uint64_t *a, float (*p)[3], int32_t *l, int cap) {
    if (cap < 1) return 0;
    a[0] = KWL_EN, p[0][0] = p[0][1] = p[0][2] = 0, l[0] = g_kwl_life;
    return 1;
}
static bool kwl_call(Cpu *ctx, uint64_t fn, const SwArgs *a, SwRet *r) {
    (void)ctx;
    if (r) memset(r, 0, sizeof *r);
    if (fn == NETL.s_del && a && a->x[0] == KWL_IT) g_kwl_del++;
    return true;
}
// a fresh room (kw_game) + a fresh loot state that already saw the Junior alive (its first look); killworld as kw (0 / 1)
static void kwl_world(SwApi *api, uint32_t hid, int kw, uint32_t lo, uint8_t me) {
    kw_game(me, 11, 47950, 47951, lo);
    memset(&NETL, 0, sizeof NETL), memset(g_lt_mem, 0, sizeof g_lt_mem), memset(api, 0, sizeof *api);
    api->size = sizeof *api, api->read = lt_fake_read, api->actor_name = lt_fake_name, api->in_frame = lt_fake_in_frame, api->call = kwl_call;
    NETL.api = api, NETL.enemies = kwl_enemies, NETL.sites = true, NETL.tried = true, NETL.s_del = 0x7001517000ull;
    lt_mput64(0x3000 + 0x7c8, LT_TBASE + 0x3800), lt_mput32(0x3800 + 0x58, hid);
    g_net_loot = true, g_net_loot_log = true, g_net_kills_log = true, g_kwl_life = 5, g_kwl_del = 0;
    NETL.share[0] = true, NETL.share_j[0] = NET.slot[0].joined_ms + 1;  // (his game shares loot)
    NETL.base = true;
    NETL.link_was[2] = 5.0f;  // (Link 5 m from where the drop lands: a drop gone from there was not picked up by him)
    lt_deaths(1000);  // (alive: the baseline look)
    CHECK(NETL.nen == 1 && NETL.en[0].hid == hid && NETL.en[0].alive);
    if (kw) CHECK(net_kills_live_set("killworld", 1) && net_kills_live_set("killworldms", kw > 1 ? kw : KW_WAIT_MS));
    kw_owner(hid, 11), kw_world_kill(hid, KWL_EN, 3);  // (world damage alone takes its last HP here)
    net_edmg_pump(1100);
}
static LtItem kwl_item(void) {
    LtItem it;
    memset(&it, 0, sizeof it);
    it.actor = KWL_IT, it.id = 77, it.pos[0] = 1.0f;
    snprintf(it.name, sizeof it.name, "Item_Enemy_00");
    return it;
}
static void kwl_present(const LtItem *it) { NETL.item[0] = *it, NETL.nitem = 1; }  // (it lies there: in this look's items)
static int kwl_death(uint32_t hid) {
    for (int d = 0; d < LT_DEATHS; d++)
        if (NETL.death[d].hid == hid && NETL.death[d].until) return d;
    return -1;
}
static void test_killworld_loot(void) {
    uint32_t lo = 0;
    CHECK(nsock_parse_ip("127.0.0.1", &lo));
    NetSock rx;
    CHECK(nsock_open(&rx, 47951, false));
    KwPkt pk[8];
    static SwApi api;
    float link[3] = {0, 0, 5};
    // (a) held, then his kill packet: the death waits (HELD), our drop waits unjudged; his packet -> a friend's kill -> our drop removed,
    // nothing of ours on the room's list (his drops are the room's)
    uint32_t H = 0x53000001u;
    kwl_world(&api, H, 1, lo, 12);
    CHECK(NETKW.np == 1 && net_kw_holds(H) && !net_kw_holds(H + 1));
    g_kwl_life = 0, g_log[0] = 0;
    lt_deaths(1150);  // (the look BEFORE his packet: the s309 gap)
    int d = kwl_death(H);
    CHECK(d >= 0 && NETL.death[d].kind == LTD_HELD && NETL.st.kw_held == 1 && NETL.st.deaths[0] == 0 && strstr(g_log, "held by killworld"));
    LtItem it = kwl_item();
    kwl_present(&it);
    lt_dynamic(&it, link, NULL, false, 1300);
    CHECK(NETL.nkww == 1 && NETL.kww[0].id == 77);
    CHECK(NETL.st.kw_wait == 1 && g_kwl_del == 0 && NETL.L.n == 0 && NETL.st.ours == 0 && lt_seen_find(NETL.seen, LT_SEEN, 77) < 0);
    lt_deaths(1350);  // (still lying there, still held: not picked up, still watched)
    CHECK(NETL.nkww == 1 && NETL.nowed == 0 && NETL.st.kw_picked == 0);
    uint8_t b[NET_EDMG_PKT];
    NetEdEnt e = {H, 3, 0, 18, 0, NEDF_KILL};
    int n = net_pack_edmg(11, 900, &e, 1, b, (int)sizeof b);
    g_ap_ret = 0;  // (dead here already)
    net_loot_edmg_peek(b, n, 1400), net_edmg_recv(0, b, n, 1400);  // (sora_net.h's order: the peek, then the receive)
    CHECK(NETKW.np == 0 && !net_kw_holds(H) && kw_list_src(H) == KSRC_EDMG);
    g_log[0] = 0;
    lt_deaths(1450);
    CHECK(NETL.death[d].kind == LTD_REMOTE && NETL.st.deaths[1] == 1 && NETL.st.deaths[0] == 0 && strstr(g_log, "killworld verdict on hid=53000001") &&
          strstr(g_log, "a friend's kill"));
    lt_dynamic(&it, link, NULL, false, 1500);
    CHECK(g_kwl_del == 1 && NETL.st.dups == 1 && NETL.L.n == 0 && NETL.st.ours == 0 && NETL.st.kw_wait == 1 && NETL.nkww == 0 && NETL.nowed == 0);
    g_log[0] = 0, net_loot_diag();
    CHECK(strstr(g_log, "[loot] killworld: deaths held for the verdict 1, drop looks that waited 1"));
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);
    // (b) held, no packet of his in killworldms (here the longest, KW_WAIT_MAX = LT_DEATH_MS: the watch is kept alive meanwhile):
    // our kill after all -> our drop is the room's (on the list, ours), nothing deleted
    uint32_t H2 = 0x53000002u;
    kwl_world(&api, H2, KW_WAIT_MAX, lo, 12);
    CHECK(NETKW.np == 1 && g_net_kw_ms == KW_WAIT_MAX);
    g_kwl_life = 0;
    lt_deaths(1150);
    d = kwl_death(H2);
    CHECK(d >= 0 && NETL.death[d].kind == LTD_HELD && NETL.death[d].until == 1150 + LT_DEATH_MS);
    it = kwl_item();
    kwl_present(&it);
    lt_dynamic(&it, link, NULL, false, 1300);
    for (uint64_t t = 1450; t < 1100 + KW_WAIT_MAX; t += 150) lt_deaths(t);  // (each look: still held)
    CHECK(NETL.death[d].kind == LTD_HELD && NETL.death[d].until >= 1100 + KW_WAIT_MAX + 850);
    net_edmg_pump(1100 + KW_WAIT_MAX + 10);  // (time up: ours after all, credited + the kill sent)
    CHECK(NETKW.np == 0 && kw_list_src(H2) == KSRC_OWN);
    g_log[0] = 0;
    lt_deaths(1100 + KW_WAIT_MAX + 20);
    CHECK(NETL.death[d].kind == LTD_OWN && NETL.st.deaths[0] == 1 && strstr(g_log, "killworld verdict on hid=53000002") && strstr(g_log, "our kill: its drops are the room's"));
    lt_dynamic(&it, link, NULL, false, 1100 + KW_WAIT_MAX + 30);
    CHECK(g_kwl_del == 0 && NETL.st.ours == 1 && NETL.L.n == 1 && NETL.L.e[0].w.src == H2 && lt_gid_origin(NETL.L.e[0].w.gid) == 12);
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);
    // (c) killworld 0 (the default): our kill at once, the death is ours in the first look, our drop the room's at once (as before)
    uint32_t H3 = 0x53000003u;
    kwl_world(&api, H3, 0, lo, 12);
    CHECK(g_net_kw == 0 && NETKW.np == 0 && kw_list_src(H3) == KSRC_OWN);
    g_kwl_life = 0, g_log[0] = 0;
    lt_deaths(1150);
    d = kwl_death(H3);
    CHECK(d >= 0 && NETL.death[d].kind == LTD_OWN && NETL.st.kw_held == 0 && NETL.st.deaths[0] == 1 && strstr(g_log, "our kill: its drops are the room's"));
    it = kwl_item();
    lt_dynamic(&it, link, NULL, false, 1300);
    CHECK(NETL.st.kw_wait == 0 && NETL.st.ours == 1 && NETL.L.n == 1 && g_kwl_del == 0);
    g_log[0] = 0, net_loot_diag();
    CHECK(strstr(g_log, "[loot] killworld:") == NULL);  // (never held: no extra diag line)
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);

    // ---- (s309 review fixes) ----
    // (d) review 1: time up (credited ours at 3110), but the first look after it comes 6 s later (pause menu / a load): our kill, never
    // "our old kill again" (that deleted our drops while the owner had removed his = nobody had drops)
    uint32_t H4 = 0x53000004u;
    kwl_world(&api, H4, 1, lo, 12);
    g_kwl_life = 0;
    lt_deaths(1150);
    d = kwl_death(H4);
    it = kwl_item();
    kwl_present(&it);
    lt_dynamic(&it, link, NULL, false, 1300);
    net_edmg_pump(1100 + KW_WAIT_MS + 10);
    CHECK(NETKW.np == 0 && kw_list_src(H4) == KSRC_OWN && NETL.death[d].kind == LTD_HELD);
    g_log[0] = 0;
    lt_deaths(1110 + KW_WAIT_MS + 6000);  // (> LT_OLD_KILL_MS after the credit)
    CHECK(NETL.death[d].kind == LTD_OWN && NETL.st.deaths[0] == 1 && NETL.st.deaths[2] == 0 && strstr(g_log, "our kill: its drops are the room's"));
    lt_dynamic(&it, link, NULL, false, 1120 + KW_WAIT_MS + 6000);
    CHECK(g_kwl_del == 0 && NETL.st.ours == 1 && NETL.L.n == 1 && NETL.L.e[0].w.src == H4);
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);
    // (e) ... and a first look after the watch's own end (start + LT_DEATH_MS): still judged, still ours
    uint32_t H5 = 0x53000005u;
    kwl_world(&api, H5, 1, lo, 12);
    g_kwl_life = 0;
    lt_deaths(1150);
    d = kwl_death(H5);
    it = kwl_item();
    kwl_present(&it);
    lt_dynamic(&it, link, NULL, false, 1300);
    net_edmg_pump(1100 + KW_WAIT_MS + 10);
    lt_deaths(1150 + LT_DEATH_MS + 1350);
    CHECK(NETL.death[d].kind == LTD_OWN && NETL.death[d].until > 1150 + LT_DEATH_MS + 1350 && NETL.st.deaths[0] == 1);
    lt_dynamic(&it, link, NULL, false, 1150 + LT_DEATH_MS + 1400);
    CHECK(g_kwl_del == 0 && NETL.st.ours == 1 && NETL.L.n == 1);
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);
    // (f) review 2: our Link picks up the waiting drop before the verdict; the verdict is his: his matching drop (same enemy, same name)
    // is taken for it when it comes (a TAKE: one for the room); his other drop stays on the list (made here)
    uint32_t H6 = 0x53000006u;
    kwl_world(&api, H6, 1, lo, 12);
    g_kwl_life = 0;
    lt_deaths(1150);
    d = kwl_death(H6);
    it = kwl_item();
    kwl_present(&it);
    lt_dynamic(&it, link, NULL, false, 1300);
    NETL.nitem = 0, NETL.link_was[0] = 1.0f, NETL.link_was[2] = 1.0f;  // (gone, Link right there: picked up)
    g_log[0] = 0;
    lt_deaths(1450);
    CHECK(NETL.st.kw_picked == 1 && NETL.nowed == 1 && NETL.nkww == 0 && NETL.death[d].kind == LTD_HELD && strstr(g_log, "picked up here while enemy hid=53000006"));
    e = (NetEdEnt){H6, 3, 0, 18, 0, NEDF_KILL};
    n = net_pack_edmg(11, 901, &e, 1, b, (int)sizeof b);
    g_ap_ret = 0;
    net_loot_edmg_peek(b, n, 1500), net_edmg_recv(0, b, n, 1500);
    lt_deaths(1600);
    CHECK(NETL.death[d].kind == LTD_REMOTE && NETL.st.deaths[1] == 1);
    NetLootAdd his[2];
    memset(his, 0, sizeof his);
    his[0].gid = (11u << 24) | 5u, his[0].src = H6, his[0].kind = NLK_DROP, his[0].pos[0] = 1.5f;
    snprintf(his[0].name, sizeof his[0].name, "Item_Enemy_00");
    his[1] = his[0], his[1].gid = (11u << 24) | 6u;
    snprintf(his[1].name, sizeof his[1].name, "Item_Enemy_01");
    uint8_t lp[NET_PKT_MAX];
    int ln = net_pack_loot_add(11, 7, his, 2, lp, (int)sizeof lp);
    CHECK(ln > 0);
    NET.melty = true, g_log[0] = 0;
    net_loot_recv(0, lp, ln, 1900);
    NET.melty = false;
    CHECK(lt_find(&NETL.L, his[0].gid) < 0 && lt_tombed(&NETL.L, his[0].gid) && lt_find(&NETL.L, his[1].gid) >= 0);
    CHECK(NETL.ntakeq == 1 && NETL.takeq[0] == his[0].gid && NETL.st.kw_owed == 1 && NETL.nowed == 0 && strstr(g_log, "taken for the room"));
    g_log[0] = 0, net_loot_diag();
    CHECK(strstr(g_log, "picked up while waiting 1 (friends' drops taken for them 1)"));
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);
    // (g) review 3, a lower id (11 < 12): his drop comes BEFORE his kill packet: the tie rule gives the verdict: said + counted once
    uint32_t H7 = 0x53000007u;
    kwl_world(&api, H7, 1, lo, 12);
    g_kwl_life = 0;
    lt_deaths(1150);
    d = kwl_death(H7);
    it = kwl_item();
    kwl_present(&it);
    lt_dynamic(&it, link, NULL, false, 1300);
    his[0].src = H7, his[0].gid = (11u << 24) | 8u;
    ln = net_pack_loot_add(11, 8, his, 1, lp, (int)sizeof lp);
    NET.melty = true, g_log[0] = 0;
    net_loot_recv(0, lp, ln, 1350);
    NET.melty = false;
    CHECK(NETL.death[d].kind == LTD_REMOTE && NETL.st.deaths[1] == 1 && strstr(g_log, "killworld verdict on hid=53000007") && strstr(g_log, "a friend's kill") &&
          strstr(g_log, "tie rule"));
    lt_deaths(1450);
    CHECK(NETL.st.deaths[1] == 1 && NETL.nkww == 0);  // (not counted twice)
    lt_dynamic(&it, link, NULL, false, 1500);
    CHECK(g_kwl_del == 1 && NETL.st.dups == 1 && NETL.st.ours == 0);
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);
    // (h) review 3, a higher id (we are 10, he is 11): his drop waits (the tie rule: our HELD watch may be ours); the REMOTE verdict
    // releases it at once (not at the watch's end)
    uint32_t H8 = 0x53000008u;
    kwl_world(&api, H8, 1, lo, 10);
    CHECK(NETKW.np == 1);
    g_kwl_life = 0;
    lt_deaths(1150);
    d = kwl_death(H8);
    CHECK(d >= 0 && NETL.death[d].kind == LTD_HELD);
    his[0].src = H8, his[0].gid = (11u << 24) | 9u;
    ln = net_pack_loot_add(11, 9, his, 1, lp, (int)sizeof lp);
    NET.melty = true;
    net_loot_recv(0, lp, ln, 1350);
    NET.melty = false;
    int at = lt_find(&NETL.L, his[0].gid);
    CHECK(at >= 0 && NETL.st.ties_wait == 1 && NETL.L.e[at].retry_at >= 1150 + LT_DEATH_MS && NETL.death[d].kind == LTD_HELD);
    e = (NetEdEnt){H8, 3, 0, 18, 0, NEDF_KILL};
    n = net_pack_edmg(11, 902, &e, 1, b, (int)sizeof b);
    net_loot_edmg_peek(b, n, 1400), net_edmg_recv(0, b, n, 1400);
    lt_deaths(1450);
    at = lt_find(&NETL.L, his[0].gid);
    CHECK(NETL.death[d].kind == LTD_REMOTE && at >= 0 && NETL.L.e[at].retry_at == 0);
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);
    // (i) s310 nits 1 (review310 NIT 1): his drop is already MADE here (our copy of it) while our watch is still HELD; our Link picks up
    // our waiting drop -> his copy is taken for it (queued for delete) -> that copy, still in this look's items, must NOT go on the
    // waiting-drops watch (its delete next look is not a pickup: no second owed, no chained take)
    uint32_t H9 = 0x53000009u;
    kwl_world(&api, H9, 1, lo, 10);
    g_kwl_life = 0;
    lt_deaths(1150);
    d = kwl_death(H9);
    it = kwl_item();
    kwl_present(&it);
    lt_dynamic(&it, link, NULL, false, 1300);
    CHECK(d >= 0 && NETL.death[d].kind == LTD_HELD && NETL.nkww == 1);
    his[0].src = H9, his[0].gid = (11u << 24) | 10u;
    ln = net_pack_loot_add(11, 10, his, 1, lp, (int)sizeof lp);
    NET.melty = true;
    net_loot_recv(0, lp, ln, 1350);
    NET.melty = false;
    at = lt_find(&NETL.L, his[0].gid);
    CHECK(at >= 0);
    NETL.L.e[at].state = LTE_HERE, NETL.L.e[at].actor = KWL_IT + 0x100, NETL.L.e[at].id = 78;  // (made here: our copy of his)
    NETL.nitem = 0, NETL.link_was[0] = 1.0f, NETL.link_was[2] = 1.0f;  // (ours gone, Link right there: picked up)
    lt_deaths(1450);
    CHECK(NETL.st.kw_picked == 1 && NETL.st.kw_owed == 1 && NETL.nowed == 0 && NETL.nkillq == 1 && NETL.killq[0].actor == KWL_IT + 0x100 &&
          lt_find(&NETL.L, his[0].gid) < 0 && NETL.death[d].kind == LTD_HELD);
    LtItem his_copy = kwl_item();
    his_copy.actor = KWL_IT + 0x100, his_copy.id = 78, his_copy.pos[0] = 1.5f;
    kwl_present(&his_copy);
    lt_dynamic(&his_copy, link, NULL, false, 1460);  // (same look: still lies here, queued for delete)
    CHECK(NETL.nkww == 0);
    NETL.nkillq = 0, NETL.nitem = 0;  // (next look: lt_kills_run deleted it; Link still right there)
    lt_deaths(1600);
    CHECK(NETL.st.kw_picked == 1 && NETL.nowed == 0 && NETL.st.kw_owed == 1);
    net_set_on(false);
    (void)kw_rx_pkts(&rx, pk, 8);
    nsock_close(&rx);
    memset(&NETKW, 0, sizeof NETKW), g_net_kw = 0, g_net_kw_ms = KW_WAIT_MS, g_net_kills_log = false, g_net_loot_log = false;
    memset(&NETL, 0, sizeof NETL), g_ap_ret = 1;
}

int main(void) {
    g_nudp_raw = true;  // (s292: raw UDP, no room key, no reliable layer: the bots below speak the old packets)
    CHECK(g_net_dns == 1);  // (s310: the compiled default of netdns, before any reset)
    CHECK(g_net_keepalive == 1);  // (s311: the compiled default of netkeepalive, before any reset)
    CHECK(g_net_mag_brk == 1 && g_net_mag_life == 1 && g_net_mag_body == 1);  // (s311: Magnesis crate follow ON, user hand test PASS)
    test_inq_64();
    test_rfx_seq_wrap();
    test_rfx_cap();
    test_rfx_cap_booms();
    test_net_on_clears_fxo();
    test_version_log();
    test_sora_off_parks();
    test_anchor_moves();
    test_mesh_gossip_join_leave();
    test_pins_env_and_table();
    test_self_learn_no_storm();
    test_alias_one_slot();
    test_pin_exclusive_cap1();
    test_addr_filters();
    test_loopback_slot0_and_burst();
    test_edmg_send_repeats_mesh();
    test_edmg_send_stuck();  // (s292 losthit)
    test_edmg_receive();
    test_fire_send();
    test_fire_receive();
    test_esync_glue();
    test_esync_players_area();
    test_area_filters();
    test_area_send();
    test_react_attacker();
    test_react_owner();
    test_eshit_glue();
    test_eshit_react();
    test_mgelem_claim();  // (s289 fix 3a)
    test_kills_off();
    test_kills_default_on();
    test_kills_glue();
    test_kills_hot_reload();
    test_kills_moon_glue();
    test_kills_open_world();
    test_kills_flood_caps();
    test_react_log_rate();
    test_room_notes_keepalive();  // (s292 udpfollow)
    test_objs_udp_send();  // (neon #1)
    test_edmg_nonkill_no_peek();  // (neon #9)
    test_edmg_rpart();  // (neon P2)
    test_killworld();  // (s306 killworld)
    test_edcarry_reset_and_stuck_kill();  // (neon #10)
    test_kills_reset_room_switch();  // (neon #11)
    test_loot_near_diag_p1a();  // (neon P1 Step A)
    test_loot_load_safety();  // (neon #7)
    test_loot_sec_14p3();  // (neon #14 Part 3)
    test_objs_load_and_pause();  // (neon #8)
    test_objs_wake_unit_12();  // (neon #12)
    test_killworld_loot();  // (s309 kwloot)
    test_magslam_free_f2();  // (neon F2)
    test_feet_trk_reset_f3();  // (neon F3)
    test_horse_orphan_sec_3();  // (neon #3)
    test_fire_sec_14p2();  // (neon #14 Part 2)
    test_loot_st0_p1b();  // (neon P1 Step B)
    test_loot_load_stuck_s306();  // (s306 loot: netlootload)
    test_loot_st0_cap_s306();  // (s306 loot: netlootst0's cap)
    test_evlog_w3();  // (neon W3)
    test_pin_list_hostname();  // (neon s304-5)
    test_netdns_glue();  // (s306 dns)
    test_udp_timeout_hint();  // (neon s304-5)
    test_duel_keyed_udp();  // (s309 duel UDP gap: a room key, cleared after)
    test_keyed_udp();  // (s292: last: it sets a room key, then clears it)
    printf("net_glue_test: %d/%d passed\n", runs - fails, runs);
    return fails ? 1 : 0;
}
