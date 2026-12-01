// mpfuzz_test.c (s292 mpsec): fuzz every receive path of the mod's own UDP multiplayer on the host, NO socket.
// The real sora_net.h (net_tick -> net_recv_all -> nudp_recv -> nuf_peek / nuf_open_t -> the reliable layer -> net_unpack_ex -> every
// feature's receive handler) runs against a fake socket that hands it the fuzzer's datagrams. Three kinds of input:
//   A raw garbage (random bytes, "KR" / "SN" heads, every length 0..1100) from random addresses: an attacker WITHOUT the key
//   B keyed-valid frames (the test key, U / R / H / A, sealed AFTER the mutation) around mutated inner packets of every
//     type, from a known friend's address (he has a slot) or another one: a friend WITH the key sending bad data
//   C replays: a sealed frame captured earlier sent again, from the same or another address
// plus D: every parser (nuf_peek / nuf_open_m / nuf_open_t / nuh_answer, net_unpack_ex, each net_unpack_*) and every receive handler called directly on a buffer
// that ends (or starts) at a no-access page, so ANY read past the packet's own bytes faults (ASan does not exist for this
// mingw clang; libFuzzer neither: this is a seeded mutation harness). Build with UBSan in trap mode for overflows / shifts /
// array bounds:
//   clang -O1 -g -Wall -Wextra -fsanitize=undefined,bounds -fsanitize-trap=all -Iruntime runtime/test/mpfuzz_test.c -o mpfuzz.exe
// Args: [iterations (default 30000)] [seed (default 1)]. A crash prints the case and writes mpfuzz_crash.bin (the input).
#define NKEY_MEMO  // (s292 crypt: the room key's Argon2id runs once, not at every fresh session)
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sora_win.h"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wunused-variable"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static char g_log[1 << 16];
static size_t g_log_n;
static uint64_t g_log_bytes, g_log_lines, g_log_ctl;  // (everything ever logged: the log-flood bound; lines with a control byte)
static FILE *g_log_dump;  // (MPFUZZ_LOG=<file>: every line, for a look at what a peer can make us log)
static void test_log(const char *f, ...) {
    char line[2048];
    va_list a; va_start(a, f);
    int n = vsnprintf(line, sizeof line, f, a);
    va_end(a);
    if (n < 0) return;
    if (n > (int)sizeof line - 1) n = (int)sizeof line - 1;
    g_log_bytes += (uint64_t)n, g_log_lines++;
    for (int i = 0; i < n; i++) if (((uint8_t)line[i] < 0x20 && line[i] != '\n') || line[i] == 0x7f) { g_log_ctl++; break; }  // (a forged / hidden line)
    if (g_log_dump) fputs(line, g_log_dump);
    if (g_log_n + (size_t)n + 1 >= sizeof g_log) g_log_n = 0;  // (a ring: only the last lines are kept)
    memcpy(g_log + g_log_n, line, (size_t)n + 1);
    g_log_n += (size_t)n;
}
#define LOG test_log

// ---- the fake socket: sora_net_sock.h's real functions renamed away, ours in their place (no socket, no firewall) ----
#define nsock_open nsock_open_real_
#define nsock_send nsock_send_real_
#define nsock_recv nsock_recv_real_
#define nsock_recv_ex nsock_recv_ex_real_
#define nsock_close nsock_close_real_
#include "sora_net_sock.h"
#undef nsock_open
#undef nsock_send
#undef nsock_recv
#undef nsock_recv_ex
#undef nsock_close
typedef struct { uint32_t ip; uint16_t port; int n; uint8_t b[1200]; } FzDgram;
static FzDgram g_in[64];
static int g_nin, g_inpos;
static uint64_t g_tx_frames, g_tx_bytes;
#define FZ_OUT 256  // (s292 crypt: was 32; a pump round to a pinned friend is up to 66 frames: his copy reads every one)
static FzDgram g_out[FZ_OUT];  // (the last frames we sent: the replay source)
static int g_nout;
static bool nsock_open(NetSock *s, uint16_t port, bool broadcast) { s->fd = 7, s->ok = true; return true; }
static void nsock_close(NetSock *s) { s->fd = -1, s->ok = false; }
static int nsock_send(NetSock *s, uint32_t ip, uint16_t port, const void *buf, int len) {
    if (!s->ok) return -1;
    g_tx_frames++, g_tx_bytes += (uint64_t)len;
    if (len > 0 && len <= (int)sizeof g_out[0].b) {
        FzDgram *d = &g_out[g_nout++ & (FZ_OUT - 1)];
        d->ip = ip, d->port = port, d->n = len, memcpy(d->b, buf, (size_t)len);
    }
    return len;
}
static int nsock_recv_ex(NetSock *s, void *buf, int cap, uint32_t *ip, uint16_t *port) {
    if (!s->ok) return -1;
    if (g_inpos >= g_nin) return 0;
    FzDgram *d = &g_in[g_inpos++];
    if (d->n > cap) return -2;  // (Windows: WSAEMSGSIZE, as the real one)
    memcpy(buf, d->b, (size_t)d->n);
    if (ip) *ip = d->ip;
    if (port) *port = d->port;
    return d->n;
}
static int nsock_recv(NetSock *s, void *buf, int cap, uint32_t *ip, uint16_t *port) {
    int n = nsock_recv_ex(s, buf, cap, ip, port);
    return n == -2 ? 0 : n;
}

// ---- stubs for sora.c / sora_fx.h / sora_net_avatar.h (as net_glue_test.c) ----
static uint32_t g_fx_gen[32];
static bool g_fx_live[32];
static void sora_fx_kill(int h) { if (h >= 0 && h < 32) g_fx_live[h] = false; }
static bool sora_fx_alive(int h) { return h >= 0 && h < 32 && g_fx_live[h]; }
static inline bool fx_mine(int h, uint32_t gen) { return h >= 0 && h < 32 && g_fx_gen[h] == gen; }
static void avatar_diag(void) {}
static void avatar_off(void) {}
static void avatar_slot_off(int k) { (void)k; }
static void net_party_slot_off(int k) { (void)k; }
static void net_party_off(void) {}
static void net_party_diag(void) {}
static void av_drop_events(void);
#include "sora_net_proto.h"
static int fire_world_remote(const float c[3], bool last, bool burst, float r, float h, int who, int res[3]) {
    if (!isfinite(c[0]) || !isfinite(c[1]) || !isfinite(c[2]) || !isfinite(r) || !isfinite(h)) { printf("  FAIL fire_world_remote got a non-finite place\n"), fails++; }
    res[0] = 1, res[1] = 1, res[2] = 0;
    return 1;
}
static void net_fill(NetSnap *s);
#define NET_EDMG_NO_EXE
#define NET_ESYNC_NO_EXE
#define ESA_NO_EXE
#define NET_UDP_TEST_HOOKS
#include "sora_net.h"
#ifndef NUDP_TX_SESS  // (s292 mpsec2: these tests also build on 1755e2e7's headers, where the session sat in the window)
#endif
static bool np_frame(uint64_t now, float feet[3]) { (void)now, (void)feet; return false; }
static bool np_live_set(const char *key, int v) { (void)key, (void)v; return false; }
static void net_fill(NetSnap *s) { (void)s; }
static void av_drop_events(void) { for (int k = 0; k < NET_MAX_PEERS; k++) net_slot_drop(k); }

#ifdef MPFUZZ_MELTY
// ---- (s292 mpsec, Melty part) a fake Melty room (-DSORA_MELTY_FAKE: sora_net_sock.h declares these static). What the
// connector hands the glue, as the fuzzer makes it: room packets byte for byte under a room peer id, joins / leaves with
// a name, the room's story (key, value, deleted), guests' triggers. The connector's own checks (G3 size caps, G5 names)
// are NOT here: the glue must survive what a broken / hostile connector side hands it, not only what the real one passes.
typedef struct { uint16_t from; int n; uint8_t b[NET_PKT_MAX + 64]; } MzPkt;
static struct {
    int self, state, connected, leader, ready;
    MzPkt in[600]; int nin, rin;
    sora_melty_peer_event ev[32]; int nev, rev;
    char skey[300]; uint8_t sval[33000]; int slen, sdel, shave;  // (one story change waiting)
    char tkey[300]; uint8_t targ[33000]; int tlen, thave; uint16_t tfrom;
    uint64_t sent, story_n, trig_n, peer_n, oversize;
} MZ;
static int sora_melty_start(const char *folder, const char *game, const char *name) { return 1; }
static void sora_melty_frame(void) {}
static void sora_melty_where(float x, float y, float z, float yaw, const char *area) {}
static int sora_melty_send(int peer, const void *packet, int len) { MZ.sent++; return len; }
static int sora_melty_recv(uint16_t *from, void *buffer, int capacity) {
    if (MZ.rin >= MZ.nin) { MZ.rin = MZ.nin = 0; return 0; }
    MzPkt *p = &MZ.in[MZ.rin++];
    if (p->n > capacity) { MZ.oversize++; return 0; }  // (as the real one: too big = dropped, reads as none this frame)
    if (p->n > 0) memcpy(buffer, p->b, (size_t)p->n);
    if (from) *from = p->from;
    return p->n;
}
static int sora_melty_peer(sora_melty_peer_event *out) {
    if (MZ.rev >= MZ.nev) { MZ.rev = MZ.nev = 0; return 0; }
    *out = MZ.ev[MZ.rev++];
    return 1;
}
static int sora_melty_self(void) { return MZ.self; }
static int sora_melty_connected(void) { return MZ.connected; }
static int sora_melty_state(void) { return MZ.state; }
static int sora_melty_log_next(char *line, int capacity) { return 0; }
static void sora_melty_stop(void) {}
static double sora_melty_now_ms(void) { return (double)GetTickCount64(); }
static int sora_melty_story_ready(void) { return MZ.ready; }
static int sora_melty_story_leader(void) { return MZ.leader; }
static int sora_melty_story_set(const char *key, const void *value, int len) { return 1; }
static int sora_melty_story_clear(const char *prefix) { return 1; }
static int sora_melty_story_get(const char *key, void *buffer, int capacity) { return -1; }
static int sora_melty_story_trigger(const char *key, const void *args, int len) { return 1; }
static int sora_melty_story_next(char *key, int key_capacity, void *value, int value_capacity, int *value_len, int *deleted) {
    if (!MZ.shave) return 0;
    MZ.shave = 0, MZ.story_n++;
    snprintf(key, (size_t)key_capacity, "%s", MZ.skey);
    int n = MZ.slen < value_capacity ? MZ.slen : value_capacity;
    if (n > 0) memcpy(value, MZ.sval, (size_t)n);
    *value_len = n, *deleted = MZ.sdel;
    return 1;
}
static int sora_melty_trigger_next(uint16_t *from, char *key, int key_capacity, void *args, int args_capacity, int *args_len) {
    if (!MZ.thave) return 0;
    MZ.thave = 0, MZ.trig_n++;
    *from = MZ.tfrom;
    snprintf(key, (size_t)key_capacity, "%s", MZ.tkey);
    int n = MZ.tlen < args_capacity ? MZ.tlen : args_capacity;
    if (n > 0) memcpy(args, MZ.targ, (size_t)n);
    *args_len = n;
    return 1;
}
static void sora_melty_addon_setup(const char *addon, const char *version, const char *payload_format, float metres_per_unit) {}
static void sora_melty_addon_frame(float dt, int flags, int on_screen, int drawn, int animated, int room_drawn) {}
static void sora_melty_addon_puppet(int peer, float x, float y, float z, int moving, float behind_ms, float delay_ms) {}
static void sora_melty_addon_forget(int peer) {}
static void sora_melty_addon_act(const char *action, int phase, const char *detail) {}
static void sora_melty_addon_played(int peer, const char *action, int result, const char *what) {}
static void sora_melty_addon_hurt(int from, float amount, const char *how) {}
static void sora_melty_addon_beat(const char *what, int value, const char *detail) {}
static int sora_melty_addon_pilot_on(void) { return 0; }  // (autopilot: only the Melty lab's own test, never a peer)
static int sora_melty_addon_take_pilot(sora_melty_pilot *out) { return 0; }
static void sora_melty_addon_report_pilot(int number, int state, float distance) {}
static void sora_melty_addon_steer_target(float x, float y, float z, float arrive_radius) {}
static void sora_melty_addon_steer_stop(void) {}
static void sora_melty_addon_steer_update(float dt, float x, float y, float z, sora_melty_steer *out) { memset(out, 0, sizeof *out); }
#endif

// fake exe (the shapes of net_glue_test.c's): shared HP, kill sync, enemy sync
static int fake_take(NetExEdmg *out, int max, int size) { return 0; }
static int fake_apply(uint32_t hid, int dealt, int after, int f54, int f40, int kill) { return 1; }
static int fake_open(void) { return 1; }
static int fake_reset(int *kills) { if (kills) *kills = 0; return 0; }
static int es_enum(uint32_t *h, int max) { if (max >= 2) { h[0] = 0x77, h[1] = 0x88; return 2; } return 0; }
static int es_read(uint32_t hid, EsState *o) { memset(o, 0, sizeof *o); o->hid = hid; return 1; }
static void es_pup(uint32_t hid, const EsState *t, int snap) {
    for (int i = 0; i < 3; i++) if (!isfinite(t->pos[i])) { printf("  FAIL esync puppet got a non-finite place\n"), fails++; break; }
}
static void es_brn(uint32_t hid, int on) {}
static int es_evs(EsEvent *o, int max) { return 0; }
static void es_sns(uint32_t hid, int on, uint32_t name, const uint32_t *p) {}

// ---- PRNG ----
static uint64_t g_rs = 1;
static uint32_t rnd(void) { g_rs ^= g_rs << 13, g_rs ^= g_rs >> 7, g_rs ^= g_rs << 17; return (uint32_t)(g_rs >> 11); }
static int rn(int n) { return n > 0 ? (int)(rnd() % (uint32_t)n) : 0; }
static float rf(void) {
    switch (rn(8)) {
    case 0: { uint32_t u = rnd(); float f; memcpy(&f, &u, 4); return f; }  // (any bits: NaN / Inf / denormals)
    case 1: return NAN;
    case 2: return INFINITY;
    case 3: return (float)(rn(2) ? 1e30 : -1e30);
    default: return (float)(rn(20000) - 10000) / 7.0f;
    }
}

static float rfin(void) { return (float)(rn(20000) - 10000) / 7.0f; }  // (a sender's own value: the packers encode it to ints)
// ---- the case being run (for the crash report) ----
static volatile long g_iter;
static const char *volatile g_stage = "start";
static uint8_t g_cur_buf[2048];  // (s292 mpsec3: was 1200; a re-sealed mutated frame (B2, the C kind) is up to sizeof f = NUF_MAX + 400 bytes: it wrote past the end)
static volatile int g_cur_n;
static LONG WINAPI fz_crash(EXCEPTION_POINTERS *e) {
    void *base = GetModuleHandleA(NULL);
    printf("CRASH: exception 0x%08lx at %p (exe+0x%llx) in iteration %ld, stage %s, input %d bytes (seed: see argv)\n",
           (unsigned long)e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress,
           (unsigned long long)((uintptr_t)e->ExceptionRecord->ExceptionAddress - (uintptr_t)base), g_iter, g_stage, g_cur_n);
    void *fr[24];
    USHORT nf = RtlCaptureStackBackTrace(0, 24, fr, NULL);
    printf("CRASH stack (exe offsets, for addr2line -e <exe> 0x140000000+off):");
    for (USHORT i = 0; i < nf; i++) {
        uintptr_t a = (uintptr_t)fr[i];
        if (a > (uintptr_t)base && a < (uintptr_t)base + 0x1000000) printf(" 0x%llx", (unsigned long long)(a - (uintptr_t)base));
    }
    printf("\n");
    FILE *f = fopen("mpfuzz_crash.bin", "wb");
    if (f) fwrite(g_cur_buf, 1, (size_t)(g_cur_n > 0 ? g_cur_n : 0), f), fclose(f);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
}
static LONG WINAPI fz_veh(EXCEPTION_POINTERS *e) {
    DWORD c = e->ExceptionRecord->ExceptionCode;
    if (c == EXCEPTION_ACCESS_VIOLATION || c == EXCEPTION_ILLEGAL_INSTRUCTION || c == EXCEPTION_INT_DIVIDE_BY_ZERO ||
        c == EXCEPTION_STACK_OVERFLOW || c == EXCEPTION_ARRAY_BOUNDS_EXCEEDED || c == EXCEPTION_PRIV_INSTRUCTION)
        return fz_crash(e);
    return EXCEPTION_CONTINUE_SEARCH;
}
static DWORD WINAPI fz_watchdog(LPVOID a) {  // (an infinite loop on one input = no progress for 20 s)
    long last = -1;
    for (;;) {
        Sleep(20000);
        if (g_iter == last) {
            printf("HANG: no progress for 20 s in iteration %ld, stage %s, input %d bytes\n", g_iter, g_stage, g_cur_n);
            FILE *f = fopen("mpfuzz_crash.bin", "wb");
            if (f) fwrite(g_cur_buf, 1, (size_t)(g_cur_n > 0 ? g_cur_n : 0), f), fclose(f);
            fflush(stdout);
            TerminateProcess(GetCurrentProcess(), 4);
        }
        last = g_iter;
    }
    return 0;
}

// ---- guard pages: a buffer whose last byte sits right before a no-access page (or whose first byte right after one) ----
static uint8_t *g_gp;  // 3 pages: [no access][data][no access]
static void gp_init(void) {
    g_gp = (uint8_t *)VirtualAlloc(NULL, 3 * 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD old;
    VirtualProtect(g_gp, 4096, PAGE_NOACCESS, &old);
    VirtualProtect(g_gp + 8192, 4096, PAGE_NOACCESS, &old);
}
static const uint8_t *gp_put(const uint8_t *b, int n, bool at_end) {  // n <= 4096
    uint8_t *d = at_end ? g_gp + 8192 - n : g_gp + 4096;
    if (n > 0) memcpy(d, b, (size_t)n);
    return d;
}

// ---- seeds: one valid inner packet of each type, with random fields ----
static uint8_t g_me = 200, g_friend = 31;
static void rname(char *o, int maxlen) {  // letters (valid for gear / loot / area); sometimes junk
    int n = 1 + rn(maxlen);
    static const char L[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
    for (int i = 0; i < n; i++) o[i] = rn(40) ? L[rn((int)sizeof L - 1)] : (char)(1 + rn(255));
    o[n] = 0;
}
static int seed_packet(int type, uint8_t *b, int cap) {
    uint8_t pl = rn(8) ? g_friend : (uint8_t)rnd();
    uint16_t sq = (uint16_t)rnd();
    switch (type) {
    case NET_HELLO: {
        char nm[32];
        rname(nm, 15);
        NetAddr pa[3];
        int np = rn(4);
        for (int i = 0; i < np; i++) pa[i].ip = rn(3) ? rnd() : 0x0100007f, pa[i].port = (uint16_t)rnd();
        return net_pack_hello_peers(pl, sq, nm, pa, np, b, cap);
    }
    case NET_SNAP: {
        static NetSnap s;
        memset(&s, 0, sizeof s);
        s.player = pl, s.seq = sq, s.body = (uint8_t)rnd(), s.kb_chain = (uint8_t)rnd(), s.kb_alt = (uint8_t)rnd(), s.slot = (uint16_t)rnd();
        s.clock = (float)rn(6000), s.yaw = rfin();
        for (int i = 0; i < 3; i++) s.feet[i] = rn(4) ? (float)rn(4000) : rf();
        s.flags = (uint16_t)rnd(), s.hp = (uint8_t)rnd(), s.mp = (uint8_t)rnd(), s.outfit = (uint8_t)rnd();
        s.nev = (uint8_t)rn(NET_MAX_EVENTS + 1);
        for (int i = 0; i < s.nev; i++) {
            NetEvent *v = &s.ev[i];
            v->seq = (uint8_t)rnd(), v->kind = (uint8_t)rn(16), v->id = (uint16_t)rnd(), v->anchor = (uint8_t)rn(4);
            for (int j = 0; j < 3; j++) v->pos[j] = rf();
            v->yaw = rfin(), v->scale = (float)rn(4);
        }
        s.nmv = (uint8_t)rn(NET_MAX_MOVES + 1);
        for (int i = 0; i < s.nmv; i++) {
            NetFxMove *m = &s.mv[i];
            m->ev = (uint8_t)rnd(), m->flags = (uint8_t)rn(16), m->anchor = (uint8_t)rn(4);
            for (int j = 0; j < 3; j++) m->pos[j] = rf();
            m->yaw = rfin(), m->fade = (float)rn(100);
        }
        s.npm = (uint8_t)rn(NET_PARTY_N + 1);
        for (int i = 0; i < s.npm; i++) {
            NetPartyMember *m = &s.pm[i];
            m->who = (uint8_t)rn(4), m->flags = (uint8_t)rnd(), m->chr = (uint8_t)rnd(), m->slot = (uint16_t)rnd(), m->clock = (float)rn(600);
            for (int j = 0; j < 3; j++) m->feet[j] = rn(3) ? (float)rn(4000) : rf(), m->shield[j] = rf();
            m->face = rfin(), m->floor_dy = (float)rn(300), m->from_slot = (uint16_t)rnd(), m->from_clock = (float)rn(600), m->blend = (float)rn(2);
            m->shield_yaw = rfin(), m->shield_t = (float)rn(600);
        }
        if (rn(2)) {
            s.flags |= NF_BONES | NF_BONEPOSE;
            s.bones.slot = (uint16_t)rnd(), s.bones.clock = rfin();
            for (int k = 0; k < NET_BONE_J; k++) for (int j = 0; j < 3; j++) s.bones.j[k][j] = (float)rn(3000) - 1500;
        }
        return net_pack_snap(&s, b, cap);
    }
    case NET_BYE: return net_pack_bye(pl, sq, b, cap);
    case NET_EDMG: {
        NetEdEnt e[NET_EDMG_MAX];
        int n = 1 + rn(NET_EDMG_MAX);
        for (int i = 0; i < n; i++) e[i].hid = rn(4) ? 0x77 + (uint32_t)rn(4) : rnd(), e[i].dealt = (uint16_t)rnd(), e[i].after = (uint16_t)rnd(), e[i].f54 = (uint8_t)rnd(), e[i].f40 = (uint8_t)rnd(), e[i].flags = (uint8_t)rnd();
        return net_pack_edmg(pl, sq, e, n, b, cap);
    }
    case NET_ESYNC: {
        static NetEsEnt e[NET_ESYNC_MAX];
        static NetEsEv v[NET_ESYNC_EVMAX];
        int n = rn(NET_ESYNC_MAX + 1), m = rn(NET_ESYNC_EVMAX + 1);
        if (!n && !m) n = 1;
        for (int i = 0; i < n; i++) { uint8_t *r = (uint8_t *)&e[i]; for (size_t j = 0; j < sizeof e[i]; j++) r[j] = (uint8_t)rnd(); e[i].hid = 0x77; }
        for (int i = 0; i < m; i++) { v[i].seq = (uint8_t)rnd(), v[i].on = (uint8_t)rnd(), v[i].hid = rnd(), v[i].name = rnd(); for (int j = 0; j < 4; j++) v[i].params[j] = rnd(); }
        return net_pack_esync(pl, sq, e, n, v, m, b, cap);
    }
    case NET_FIRE: {
        NetFireEnt e[NET_FIRE_MAX];
        int n = 1 + rn(NET_FIRE_MAX);
        for (int i = 0; i < n; i++) { for (int j = 0; j < 3; j++) e[i].pos[j] = rn(3) ? (float)rn(4000) : rf(); e[i].r = (uint16_t)rnd(), e[i].h = (uint16_t)rnd(), e[i].flags = (uint8_t)rnd(); }
        return net_pack_fire(pl, sq, e, n, b, cap);
    }
    case NET_AREA: { char a[40]; rname(a, NET_AREA_MAX); return net_pack_area(pl, sq, rn(5) ? a : "", b, cap); }
    case NET_GEAR: {
        NetGearItem it[NET_GEAR_N];
        int n = rn(NET_GEAR_N + 1);
        for (int i = 0; i < n; i++) it[i].kind = (uint8_t)rn(4), it[i].flags = (uint8_t)rnd(), rname(it[i].name, NET_GEAR_NAME_MAX);
        return net_pack_gear(pl, sq, it, n, b, cap);
    }
    case NET_REACT: {
        NetReactEnt e[NET_REACT_MAX];
        int n = 1 + rn(NET_REACT_MAX);
        for (int i = 0; i < n; i++) { e[i].hid = 0x77, e[i].react = (uint8_t)rnd(), e[i].kind = (uint8_t)rn(4), e[i].f54 = (uint8_t)rnd(), e[i].flags = (uint8_t)rnd(), e[i].kb1 = (int16_t)rnd(), e[i].kb2 = (int16_t)rnd(); for (int j = 0; j < 3; j++) e[i].from[j] = rf(); }
        return net_pack_react(pl, sq, e, n, b, cap);
    }
    case NET_KILLS: {
        if (rn(2)) return net_pack_kills_ask(pl, sq, rnd() | 1, (uint16_t)(rnd() | 1), (uint64_t)rnd() << 32 | rnd(), (uint16_t)rnd(), b, cap);
        static uint32_t hid[NET_KILLS_CHUNK];
        static uint16_t age[NET_KILLS_CHUNK];
        int k = rn(NET_KILLS_CHUNK + 1), n = 1 + rn(NET_KILLS_CHUNKS_MAX);
        for (int i = 0; i < k; i++) hid[i] = rnd(), age[i] = (uint16_t)rnd();
        return net_pack_kills_part(pl, sq, rnd() | 1, (uint16_t)(rnd() | 1), rn(n), n, hid, age, k, b, cap);
    }
    case NET_WARP: {
        NetWarpMsg m;
        memset(&m, 0, sizeof m);
        m.op = (uint8_t)(1 + rn(3)), m.target = rn(3) ? g_me : (uint8_t)rnd(), m.nonce = rnd(), m.flags = (uint8_t)rnd();
        for (int j = 0; j < 3; j++) m.live[j] = rf(), m.save[j] = rf();
        m.live_deg = rf(), m.save_deg = rf();
        return net_pack_warp(pl, sq, &m, b, cap);
    }
    case NET_DUEL: {
        NetDuelMsg m;
        uint8_t *r = (uint8_t *)&m;
        for (size_t j = 0; j < sizeof m; j++) r[j] = (uint8_t)rnd();
        m.op = (uint8_t)(1 + rn(7)), m.target = rn(3) ? g_me : (uint8_t)rnd();
        for (int j = 0; j < 3; j++) m.c[j] = rf(), m.from[j] = rf(), m.at[j] = rf();
        return net_pack_duel(pl, sq, &m, b, cap);
    }
    case NET_LOOT: {
        int op = rn(4);
        if (op == 0) {
            static NetLootAdd a[NET_LOOT_ADD_MAX];
            int n = 1 + rn(NET_LOOT_ADD_MAX);
            for (int i = 0; i < n; i++) { a[i].gid = rnd(), a[i].src = rnd(), a[i].kind = (uint8_t)rnd(); rname(a[i].name, NET_LOOT_NAME_MAX); for (int j = 0; j < 3; j++) a[i].pos[j] = rf(); for (int j = 0; j < 9; j++) a[i].rot[j] = (int16_t)rnd(); }
            return net_pack_loot_add(pl, sq, a, n, b, cap);
        }
        if (op == 1) { uint32_t g[NET_LOOT_TAKE_MAX]; int n = 1 + rn(NET_LOOT_TAKE_MAX); for (int i = 0; i < n; i++) g[i] = rnd(); return net_pack_loot_take(pl, sq, g, n, b, cap); }
        if (op == 2) {
            NetLootMap m[NET_LOOT_MAP_MAX];
            int n = 1 + rn(NET_LOOT_MAP_MAX);
            for (int i = 0; i < n; i++) m[i].hid = rnd(), rname(m[i].name, NET_LOOT_NAME_MAX);
            return net_pack_loot_map(pl, sq, m, n, b, cap);
        }
        return net_pack_loot_state(pl, sq, rn(2), rn(2), b, cap);
    }
    case NET_WORLD: {
        int op = rn(3);
        uint32_t count = rn(3) ? 1 + (uint32_t)rn(NET_WORLD_COUNT_MAX) : 1 + (uint32_t)rn(30);
        if (op == 0) return net_pack_world_state(pl, sq, rn(2), rn(2), rnd(), count, (uint16_t)rnd(), b, cap);
        if (op == 1) {
            static uint8_t bits[NET_WORLD_PAGE_BITS / 8];
            for (int i = 0; i < (int)sizeof bits; i++) bits[i] = (uint8_t)rnd();
            return net_pack_world_page(pl, sq, rnd(), (uint16_t)rnd(), rn(net_world_pages(count)), count, bits, b, cap);
        }
        uint16_t idx[NET_WORLD_SET_MAX];
        int n = 1 + rn(NET_WORLD_SET_MAX);
        for (int i = 0; i < n; i++) idx[i] = (uint16_t)rnd();
        return net_pack_world_set(pl, sq, rnd(), idx, n, b, cap);
    }
    case NET_SHOTS: {
        NetShot s[NET_SHOTS_N];
        NetBoom bm[NET_SHOTS_BOOMS];
        int n = rn(NET_SHOTS_N + 1), nb = rn(NET_SHOTS_BOOMS + 1);
        for (int i = 0; i < n; i++) {
            s[i].id = (uint16_t)(1 + i + 16 * rn(4000)), s[i].kind = (uint8_t)rn(NSK_N), s[i].flags = (uint8_t)rnd();
            for (int j = 0; j < 3; j++) s[i].pos[j] = (float)rn(4000);
            for (int j = 0; j < 4; j++) s[i].q[j] = (float)rn(100) / 50.0f - 1;
            s[i].q[3] = 1;
            snprintf(s[i].name, sizeof s[i].name, "Weapon_Sword_%03d", rn(100));
        }
        for (int i = 0; i < nb; i++) { bm[i].seq = (uint16_t)(1 + rnd() % 60000), bm[i].kind = (uint8_t)(NSK_REMOTE_BOMB + rn(4)); for (int j = 0; j < 3; j++) bm[i].pos[j] = (float)rn(4000); }
        return net_pack_shots(pl, sq, s, n, bm, nb, b, cap);
    }
    case NET_RUNES: {
        NetRunes r;
        memset(&r, 0, sizeof r);
        r.flags = (uint8_t)rn(4), r.nice = (uint8_t)rn(NET_RUNES_ICE + 1);
        NetRuneObj *o[2] = {&r.mag, &r.stop};
        for (int k = 0; k < 2; k++) { o[k]->hashid = rnd(); for (int j = 0; j < 3; j++) o[k]->pos[j] = (float)rn(4000); o[k]->q[3] = 1; }
        for (int i = 0; i < r.nice; i++) { for (int j = 0; j < 3; j++) r.ice[i].pos[j] = (float)rn(4000); r.ice[i].q[0] = 1; }
        return net_pack_runes(pl, sq, &r, b, cap);
    }
    case NET_OBJS: {
        static NetObjRec r[NET_OBJS_N];
        int n = 1 + rn(NET_OBJS_N);
        for (int i = 0; i < n; i++) {
            memset(&r[i], 0, sizeof r[i]);
            r[i].kind = (uint8_t)(1 + rn(3)), r[i].flags = (uint8_t)rnd(), r[i].h = rnd(), r[i].extra = rnd(), r[i].coat = (uint8_t)rnd();
            for (int j = 0; j < 12; j++) r[i].m[j] = rn(4) ? (j % 5 == 0 ? 1.0f : (float)rn(4000)) : rf();
            rname(r[i].as, NET_OBJS_AS - 1);
        }
        return net_pack_objs(pl, sq, r, n, b, cap);
    }
    case NET_OBJEV: {
        NetObjEv e;
        e.op = (uint8_t)(1 + rn(2)), e.kind = (uint8_t)(1 + rn(2)), e.h = rnd(), e.dir[0] = (int8_t)rnd(), e.dir[1] = (int8_t)rnd();
        for (int j = 0; j < 3; j++) e.pos[j] = rf();
        return net_pack_objev(pl, sq, &e, b, cap);
    }
    case NET_STORY: {
        static NetStoryMsg m;
        memset(&m, 0, sizeof m);
        m.op = (uint8_t)(1 + rn(5)), m.count = (uint16_t)rnd();
        static const char *K[] = {"clock", "room.clock", "ck.t", "a", "lab.k"};
        if (rn(2)) snprintf(m.key, sizeof m.key, "%s", K[rn(5)]);
        else { int n = 1 + rn(NET_STORY_KEY_MAX); for (int i = 0; i < n; i++) m.key[i] = (char)(0x21 + rn(94)); }
        m.vlen = (uint16_t)rn(NET_STORY_VAL_MAX + 1);
        for (int i = 0; i < m.vlen; i++) m.v[i] = (uint8_t)rnd();
        return net_pack_story(pl, sq, &m, b, cap);
    }
    case NET_RTIME: {
        int op = 1 + rn(3);
        return net_pack_rtime(pl, sq, op, rn(3) ? g_me : (uint8_t)rnd(), rn(3) ? (double)rn(1000000) : (double)rf(), (double)rf(), b, cap);
    }
    }
    return -1;
}
static const int TYPES[] = {NET_HELLO, NET_SNAP, NET_BYE, NET_EDMG, NET_ESYNC, NET_FIRE, NET_AREA, NET_GEAR, NET_REACT, NET_KILLS,
                            NET_WARP, NET_DUEL, NET_LOOT, NET_WORLD, NET_SHOTS, NET_RUNES, NET_OBJS, NET_OBJEV, NET_STORY, NET_RTIME};
#define NTYPES ((int)(sizeof TYPES / sizeof TYPES[0]))
static uint64_t g_seed_ok[32], g_seed_bad[32], g_unpack_ok[32], g_handler_n[32];

// ---- mutation ----
static int mutate(uint8_t *b, int n, int cap, bool keep_head) {
    int rounds = 1 + rn(rn(4) ? 3 : 12);
    int lo = keep_head ? NET_HDR : 0;
    for (int r = 0; r < rounds; r++) {
        int at = n > lo ? lo + rn(n - lo) : lo;
        switch (rn(10)) {
        case 0: case 1: case 2: if (at < n) b[at] ^= (uint8_t)(1 << rn(8)); break;  // (length kept: most of them)
        case 3: if (at < n) b[at] = (uint8_t)rnd(); break;
        case 4: { static const uint8_t I[] = {0, 1, 2, 0x7f, 0x80, 0xff, 0xfe, 12, 16, 63, 64, 255}; if (at < n) b[at] = I[rn((int)sizeof I)]; } break;
        case 5: if (at + 1 < n) { uint16_t v = (uint16_t)(rn(2) ? 0xffff : rn(2) ? 0x8000 : rnd()); b[at] = (uint8_t)v, b[at + 1] = (uint8_t)(v >> 8); } break;
        case 6: if (at + 3 < n) { float f = rf(); memcpy(b + at, &f, 4); } break;
        case 7: if (rn(4) == 0 && n < cap) { memmove(b + at + 1, b + at, (size_t)(n - at)); b[at] = (uint8_t)rnd(); n++; } break;  // (insert)
        case 8: if (rn(4) == 0 && n > lo + 1 && at < n) { memmove(b + at, b + at + 1, (size_t)(n - at - 1)); n--; } break;      // (delete)
        case 9: if (rn(6) == 0) n = lo + rn(cap - lo + 1); break;                                                             // (new length)
        }
    }
    return n;
}

static void fz_parse_frame(const uint8_t *g, int n);
// ---- direct: every parser + handler on a guard-page buffer ----
static void direct_parse(const uint8_t *b, int n, bool at_end) {
    const uint8_t *g = gp_put(b, n, at_end);
    g_stage = "unpack_ex";
    int type = 0, npa = 0; uint8_t player = 0; uint16_t seq = 0; char name[NET_NAME_MAX + 1];
    static NetSnap s;
    NetAddr pa[NET_HELLO_PEERS];
    bool ok = net_unpack_ex(g, n, &type, &player, &seq, &s, name, pa, &npa);
    net_other_version(g, n);
    g_stage = "unpack_typed";
    // each typed parser, whatever the type byte says (they must refuse what is not theirs)
    { NetEdEnt e[NET_EDMG_MAX]; net_unpack_edmg(g, n, &player, &seq, e); }
    { static NetEsEnt e[NET_ESYNC_MAX]; static NetEsEv v[NET_ESYNC_EVMAX]; int ne, nv; net_unpack_esync(g, n, &player, &seq, e, &ne, v, &nv); }
    { NetFireEnt e[NET_FIRE_MAX]; net_unpack_fire(g, n, &player, &seq, e); }
    { char a[NET_AREA_MAX + 1]; net_unpack_area(g, n, &player, &seq, a); }
    { NetGearItem it[NET_GEAR_N]; int c; net_unpack_gear(g, n, &player, &seq, it, &c); }
    { NetReactEnt e[NET_REACT_MAX]; int bad; net_unpack_react(g, n, &player, &seq, e, &bad); }
    { static NetKillsMsg m; net_unpack_kills(g, n, &player, &seq, &m); }
    { NetWarpMsg m; net_unpack_warp(g, n, &player, &seq, &m); }
    { NetDuelMsg m; net_unpack_duel(g, n, &player, &seq, &m); }
    { static NetLootMsg m; net_unpack_loot(g, n, &player, &seq, &m); }
    { static NetWorldMsg m; net_unpack_world(g, n, &player, &seq, &m); }
    { NetShot sh[NET_SHOTS_N]; int c; NetBoom bm[NET_SHOTS_BOOMS]; int nb; net_unpack_shots(g, n, &player, &seq, sh, &c, bm, &nb); }
    { NetRunes r; net_unpack_runes(g, n, &player, &seq, &r); }
    { static NetObjRec r[NET_OBJS_N]; int c; net_unpack_objs(g, n, &player, &seq, r, &c); }
    { NetObjEv e; net_unpack_objev(g, n, &player, &seq, &e); }
    { static NetStoryMsg m; net_unpack_story(g, n, &player, &seq, &m); }
    { int op; uint8_t tg; double t0, room; net_unpack_rtime(g, n, &player, &op, &tg, &t0, &room); }
    fz_parse_frame(g, n);
    if (ok && type >= 0 && type < 32) g_unpack_ok[type]++;
}
// the handlers, as net_recv_all calls them, on slot k (a live friend), with the guard-page buffer
static void direct_handler(int k, const uint8_t *b, int n, uint64_t now, bool at_end) {
    int type = 0, npa = 0; uint8_t player = 0; uint16_t seq = 0; char name[NET_NAME_MAX + 1];
    static NetSnap s;
    NetAddr pa[NET_HELLO_PEERS];
    if (!net_unpack_ex(b, n, &type, &player, &seq, &s, name, pa, &npa)) return;
    const uint8_t *g = gp_put(b, n, at_end);
    g_stage = "handler";
    g_handler_n[type & 31]++;
    switch (type) {
    case NET_EDMG: net_loot_edmg_peek(g, n, now), net_edmg_recv(k, g, n, now); break;
    case NET_LOOT: net_loot_recv(k, g, n, now); break;
    case NET_WORLD: net_world_recv(k, g, n, now); break;
    case NET_FIRE: net_fire_recv(k, g, n); break;
    case NET_ESYNC: net_esync_recv(k, g, n, now); break;
    case NET_AREA: net_area_recv(k, g, n, now); break;
    case NET_GEAR: net_gear_recv(k, g, n, now); break;
    case NET_SHOTS: case NET_RUNES: net_shots_recv(k, type, g, n, now); break;
    case NET_OBJS: case NET_OBJEV: net_objs_recv(k, type, g, n, now); break;
    case NET_REACT: net_react_recv(k, g, n, now); break;
    case NET_KILLS: net_kills_recv(k, g, n, now); break;
    case NET_WARP: net_warp_recv(k, g, n, now); break;
    case NET_DUEL: net_duel_recv(k, g, n, now); break;
    case NET_STORY: nudp_story_recv(k, g, n); break;
    case NET_RTIME: nudp_rtime_recv(k, g, n, now); break;
    case NET_SNAP: { bool cur = peer_on_snap(&NET.slot[k].p, &s, now); net_take_snap_events(k, &s, now); if (cur) net_take_snap_moves(k, &s, now); } break;
    default: break;
    }
}

// ---- the full path: datagrams into the fake socket, then net_tick ----
static const char *KEY = "fuzz room key 1";
static NetKey g_k;  // (the friend's copy holds the room key too)
static uint32_t g_lo, g_fip;  // (127.0.0.1; the friend's address)
static const uint16_t FPORT = 7791;
static uint32_t g_fsess, g_fseq, g_fctr;  // (s292 crypt) his key's session (his handshake's), his next R seq, his frame counter on that key
static uint8_t g_fin[32][NUF_MAX]; static int g_fin_n[32], g_nfin;  // (his frames as sent: replayed later)
static uint8_t g_fh[NUF_MAX]; static int g_fh_n;  // (s292 crypt) his last message 1 as sent (a recording: replayed later)
static uint64_t g_now = 1000000;
static const float k_feet[3] = {10, 0, 20};
static void inject(uint32_t ip, uint16_t port, const uint8_t *b, int n) {
    if (g_nin >= 64 || n < 0 || n > (int)sizeof g_in[0].b) return;
    FzDgram *d = &g_in[g_nin++];
    d->ip = ip, d->port = port, d->n = n;
    if (n) memcpy(d->b, b, (size_t)n);
}
static uint64_t rnd64(void) { return (uint64_t)rnd() << 32 | rnd(); }
static void fz_rand(uint8_t *b, int n) { for (int i = 0; i < n; i++) b[i] = (uint8_t)rnd(); }

// (s292 crypt) THE FRIEND'S COPY, as a real v16 copy: his handshake towards us (message 1 -> our C with his address's cookie ->
// message 1 with it -> our Y -> his key: his frames under it), ours towards him (our message 1 -> his Y -> our key; his window
// on it). auto_on: he answers our C / Y / H frames by himself, one tick later (a check turns it off when he is gone)
static struct {
    bool auto_on;
    bool hi_on; NuhInit hi; uint32_t hi_sess; uint8_t hi_noise[NUF_H_NOISE]; uint64_t hi_t0, hi_at;  // his handshake in progress (made, last sent)
    uint64_t ck;                                   // the cookie we gave his address (our last C to it)
    bool tx_ok; uint8_t tx[NNS_KEY];               // his key towards us: session g_fsess, counter g_fctr
    bool rx_ok; uint8_t rx[NNS_KEY], rx_e[NUF_E], y[NUF_Y_LEN]; uint32_t rx_sess; NRep rep;  // our key towards him, his window on it
    uint32_t run;                                  // his run id towards us (his reliable stream)
    uint8_t sp[NNS_DH], rs[NNS_DH];                // (s293 mpsec5) his copy's static key (new per fp_reset = per run); ours as his copy saw it
    int seen;                                      // our frames he has looked at (g_out)
    uint32_t h_tx, y_tx, y_rx, c_rx, nokey_rx;
} FP;
// (s293 mpsec6: the room leader = the lowest static public key) 0 = random keys; 1 = ours is the lower one (we lead once both are
// members), 2 = his is. fp_reset makes his key so; s6_key_order makes ours (call it, then sc_fresh)
static int g_key_order;
static void fp_reset(bool auto_on) {  // a new copy of his: no keys, a new run id
    int seen = g_nout;
    crypto_wipe(&FP, sizeof FP);
    FP.auto_on = auto_on, FP.run = rnd() | 1, FP.seen = seen;
    fz_rand(FP.sp, NNS_DH);  // (s293 mpsec5: a new copy = a new static key)
    for (int t = 0; g_key_order && t < 4096; t++) {
        uint8_t pub[NNS_DH];
        crypto_x25519_public_key(pub, FP.sp);
        if (g_key_order == 1 ? pub[0] >= 0x80 : pub[0] < 0x80) break;
        fz_rand(FP.sp, NNS_DH);
    }
    g_fsess = 0, g_fseq = 0, g_fctr = 0;
}
static void fp_start(uint32_t sess) {  // his new handshake towards us (his key so far runs on until it is done)
    uint8_t e[NNS_DH];
    fz_rand(e, NNS_DH);
    FP.hi_sess = sess ? sess : (rnd() | 1);
    FP.hi_on = nuh_start(&FP.hi, &g_k, FP.sp, FP.hi_sess, "fuzz-1", FP.run, e, FP.hi_noise);
    FP.hi_t0 = g_now;
    crypto_wipe(e, sizeof e);
}
static int fp_h(uint64_t ck, uint8_t *f, int cap) {  // his message 1 in progress as a frame, with cookie ck
    if (!FP.hi_on) fp_start(0);
    return nuf_pack_h(&g_k, FP.hi_sess, "fuzz-1", ck, FP.hi_noise, f, cap);
}
static void fp_send_h(void) {
    uint8_t f[NUF_MAX];
    int fn = fp_h(FP.ck, f, (int)sizeof f);
    if (fn > 0) inject(g_fip, FPORT, f, fn), memcpy(g_fh, f, (size_t)fn), g_fh_n = fn, FP.h_tx++, FP.hi_at = g_now;
}
static uint32_t f_to(void) { return FP.rx_ok && rn(30) ? FP.rx_sess : rn(2) ? 0 : rnd(); }  // (he names our session: mostly right)
static uint32_t f_ctr(void) {  // (mostly the next one; sometimes a jump (his later frames go on from it), a repeat, a far-off one, 0)
    int c = rn(50);
    if (c > 3) return ++g_fctr;
    if (c == 0) return g_fctr += (uint32_t)rn(200);
    if (c == 1) return g_fctr;
    if (c == 2) return rn(20) ? g_fctr - (uint32_t)rn(100) : rn(2) ? 0 : rnd();
    // (s292 mpsec2 L4: a jump within NREP_JUMP, his later frames go on from it (frames lost on the way); 1 in 8 a far-off one
    // (a forged / corrupt counter: refused as FAR, his later frames do NOT go on from it: a real copy counts up)
    return rn(8) ? (g_fctr += 1 + rnd() % (1u << 20)) : rnd();
}
// his U / R / V frame under his key (none yet: -1); V carries the cookie of his address
static int fp_pack(int kind, uint32_t sess, const uint8_t *inner, int n, uint8_t *f, int cap, uint32_t to, uint32_t ctr) {
    if (!FP.tx_ok) return -1;
    uint16_t sq = 0, base = 0;
    if (kind == NUF_R) {  // (in order, base = seq: a gap is "given up" at once, so one lost / odd frame never stalls the stream)
        sq = (uint16_t)g_fseq++, base = sq;
        if (rn(40) == 0) sq = (uint16_t)rnd(), base = rn(2) ? sq : (uint16_t)rnd(), g_fseq = (uint16_t)(base + 1);  // (odd seq / base now and then)
    }
    return nuf_pack_t(FP.tx, kind, sess, sq, base, FP.ck, inner, n, f, cap, to, ctr);
}
static int frame_it(int kind, uint32_t sess, const uint8_t *inner, int n, uint8_t *f, int cap) {
    if (kind == NUF_H) kind = FP.ck && rn(2) ? NUF_V : NUF_U;  // (s292 crypt: a HELLO rides in a U / V frame)
    return fp_pack(kind, sess, inner, n, f, cap, f_to(), f_ctr());
}
// (s292 crypt, trap 6) a key holder's frame: plaintext pl = head + body (any bytes, mutated) sealed with his real key, the head
// as it is (in the AD): the tag is good, so every check after the AEAD runs on it. bn < NUF_HEAD: sent raw
static int fz_seal(const uint8_t *pl, int bn, uint8_t *f, int cap, uint32_t to, uint32_t ctr) {
    if (bn < NUF_HEAD || !FP.tx_ok) { if (bn > cap) bn = cap; memcpy(f, pl, (size_t)bn); return bn; }
    if (bn + NUF_SEAL > cap) bn = cap - NUF_SEAL;
    int b = bn - NUF_HEAD;
    memcpy(f, pl, NUF_HEAD);
    uint8_t *t = f + NUF_HEAD + b;
    nuf_w32(t, to), nuf_w32(t + 4, ctr);
    uint8_t ad[NUF_HEAD + NUF_TRAIL];
    memcpy(ad, f, NUF_HEAD), memcpy(ad + NUF_HEAD, t, NUF_TRAIL);
    nns_seal(FP.tx, ctr, ad, sizeof ad, pl + NUF_HEAD, (size_t)b, f + NUF_HEAD, t + NUF_TRAIL);
    return bn + NUF_SEAL;
}
// our frame to his address as his copy reads it: NUFV_OK + v (a transport frame opened with our key towards him into pt, NOT
// yet in his window), else the refusal (BAD_TAG: not under our key towards him)
static int fp_open(const FzDgram *d, NufView *v, uint8_t *pt) {
    int r = nuf_peek(d->b, d->n, v);
    if (r != NUFV_OK) return r;
    if (!nuf_transport(v->kind)) return nuf_open_m(&g_k, d->b, d->n, v);
    if (!FP.rx_ok || v->sess != FP.rx_sess) return NUFV_BAD_TAG;
    return nuf_open_t(FP.rx, d->b, d->n, v, pt);
}
static void fz_parse_frame(const uint8_t *g, int n) {  // (direct_parse: every frame opener on a guard-page buffer)
    NufView v;
    static uint8_t pt[NUF_MAX + 64];
    if (nuf_peek(g, n, &v) != NUFV_OK) return;
    if (nuf_transport(v.kind)) { if (FP.tx_ok) nuf_open_t(FP.tx, g, n, &v, pt); return; }
    if (nuf_open_m(&NU.key, g, n, &v) != NUFV_OK || v.kind != NUF_H || rn(8)) return;
    uint8_t e[NNS_DH], re[NNS_DH], rs[NNS_DH], y[NUF_Y_NOISE], key[NNS_KEY];
    uint32_t run;
    fz_rand(e, NNS_DH);
    nuh_answer(&NU.key, FP.sp, &v, e, &run, re, rs, y, key);
}
static void friend_hello(void) {  // his HELLO (U, or V with his address's cookie); no key of his yet: his message 1 (again)
    uint8_t p[NET_PKT_MAX], f[NUF_MAX];
    if (!FP.tx_ok) { fp_send_h(); return; }
    int n = net_pack_hello(g_friend, (uint16_t)rnd(), "Fuzzy", p, (int)sizeof p);
    int fn = fp_pack(FP.ck ? NUF_V : NUF_U, g_fsess, p, n, f, (int)sizeof f, FP.rx_ok ? FP.rx_sess : 0, ++g_fctr);
    if (fn > 0) inject(g_fip, FPORT, f, fn);
}
// one frame of ours to his address, as his copy takes it (auto_on: his answer goes out, read on the next tick)
static void fp_take(const FzDgram *d) {
    NufView v;
    static uint8_t pt[NUF_MAX + 64];
    if (fp_open(d, &v, pt) != NUFV_OK) return;
    if (v.kind == NUF_C) {
        FP.c_rx++;
        if (v.why == NUFC_NOKEY) {  // (we have no key for his session: his new handshake)
            FP.nokey_rx++;
            if (FP.auto_on && v.sess == g_fsess && !FP.hi_on) fp_start(0), fp_send_h();
        } else if (FP.hi_on && v.sess == FP.hi_sess) {  // (show this address: message 1 again with the cookie)
            FP.ck = v.cookie;
            if (FP.auto_on) fp_send_h();
        } else if (FP.tx_ok && v.sess == g_fsess) {  // (his session from a new address: a V shows it)
            FP.ck = v.cookie;
            if (FP.auto_on) friend_hello();
        }
    } else if (v.kind == NUF_Y) {
        if (!FP.hi_on || v.sess != FP.hi_sess) return;
        if (nuh_finish(&FP.hi, &g_k, &v, FP.tx, FP.rs)) {
            FP.tx_ok = true, FP.hi_on = false, g_fsess = FP.hi_sess, g_fctr = 0, FP.y_rx++;
            if (FP.auto_on) friend_hello();
        }
    } else if (v.kind == NUF_H && FP.auto_on) {
        if (FP.rx_ok && v.sess == FP.rx_sess && !memcmp(v.noise, FP.rx_e, NUF_E)) { inject(g_fip, FPORT, FP.y, NUF_Y_LEN); return; }  // (ours again: the same answer)
        uint8_t e[NNS_DH], re[NNS_DH], rs[NNS_DH], y[NUF_Y_NOISE], key[NNS_KEY];
        uint32_t run;
        fz_rand(e, NNS_DH);
        if (!nuh_answer(&g_k, FP.sp, &v, e, &run, re, rs, y, key)) return;
        memcpy(FP.rx, key, NNS_KEY), memcpy(FP.rx_e, re, NUF_E), FP.rx_ok = true, FP.rx_sess = v.sess, nrep_reset(&FP.rep, v.sess);
        nuf_pack_y(&g_k, v.sess, y, FP.y, NUF_Y_LEN);
        inject(g_fip, FPORT, FP.y, NUF_Y_LEN), FP.y_tx++;
        crypto_wipe(key, sizeof key), crypto_wipe(e, sizeof e);
    }
}
static void fp_pump(void) {  // his copy reads what we sent him since the last time
    if (FP.auto_on && FP.hi_on && (g_now >= FP.hi_at + 250 || g_now < FP.hi_at)) {  // (as sora_net_udp.h: message 1 again every 250 ms; after 20 s a new one)
        if (g_now >= FP.hi_t0 + 20000) fp_start(0);
        fp_send_h();
    }
    int from = FP.seen, to = g_nout;
    if (to - from > FZ_OUT) from = to - FZ_OUT;
    for (int i = from; i < to; i++) {
        FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        if (d->ip == g_fip && d->port == FPORT) fp_take(d);
    }
    FP.seen = to;
}
static uint64_t g_tick_max_us, g_ticks, g_recv_total;
static void tick(void) {
    LARGE_INTEGER a, c, f;
    QueryPerformanceFrequency(&f), QueryPerformanceCounter(&a);
    g_stage = "net_tick";
    g_now += (uint64_t)(rn(5) ? 16 + rn(40) : rn(3000));
    uint32_t r0 = NET.st.recv;
    net_tick(rn(10) ? k_feet : NULL, g_now);
    if (NET.st.recv >= r0) g_recv_total += NET.st.recv - r0;
    QueryPerformanceCounter(&c);
    uint64_t us = (uint64_t)((c.QuadPart - a.QuadPart) * 1000000 / f.QuadPart);
    if (us > g_tick_max_us) g_tick_max_us = us;
    g_ticks++;
    g_nin = g_inpos = 0;
    fp_pump();
}
static int friend_slot(void) { return net_slot_at(g_fip, FPORT); }
static void features_on(void) {  // (every feature that takes packets: on, so its handler runs)
    static const char *keys[] = {"netloot", "networld", "netobjs", "netbump", "nethorse", "netgear", "netshots", "netrunes", "killsync",
                                 "roomnoauto", "netrel", "udproom", "netreact", "esync", "eshit", "esdead", "edmg", "fireworld",
                                 "netfire", "netduel", "duel", "netwarp", "netarea", "netmovers"};
    for (int i = 0; i < (int)(sizeof keys / sizeof keys[0]); i++) net_live_set(keys[i], 1);
    g_net_esync = true, g_net_react = true, g_net_fire = true, g_net_edmg = true;
}
static void setup(void) {
    memset(&NET, 0, sizeof NET), NET.inited = true;
    memset(&NETES, 0, sizeof NETES), NETES.bound = true;
    NETES.c.io = (EsIface){es_enum, es_read, es_pup, es_brn, es_evs, es_sns};
    memset(&NETED, 0, sizeof NETED), NETED.bound = true, NETED.take = fake_take, NETED.apply = fake_apply, NETED.reset = fake_reset;
    memset(&NETF, 0, sizeof NETF);
    memset(&NETR, 0, sizeof NETR);
    memset(&NETK, 0, sizeof NETK), NETK.bound = true, NETK.open_fn = fake_open;
    g_nudp_raw = false;
    nkey_derive(&g_k, KEY);
    nudp_key_line(KEY);
    NU.release_read = true, snprintf(NU.release, sizeof NU.release, "fuzz-1");
    nsock_parse_ip("127.0.0.1", &g_lo);
    nsock_parse_ip("100.64.0.7", &g_fip);
    NET.port = 7790;
    net_tg_add(g_fip, FPORT, true, 0);
    net_set_on(true);
    NET.me = g_me;
    features_on();
    fp_reset(true);
    friend_hello();
    tick();
    for (int i = 0; i < 16 && friend_slot() < 0; i++) { if (i % 4 == 3) friend_hello(); tick(); }  // (s292 crypt: C, message 1 again, Y, his HELLO)
}

// ---- (s292 mpsec2) regression checks: the security review's proofs (recon/s292/S292_REVIEW_MPSEC.md, its poc.c in
// sb/s292/revmpsec) as CHECKs on this fake socket. (s292 crypt) Ported to NET_UDP_VERSION 16: the recorded frames are his
// real message 1 / his frames under his key; what a stranger can send is what he recorded. No socket is opened.
static uint32_t g_aip;                 // the attacker's own address (no room key, no spoofing)
static const uint16_t APORT = 4444;
static int g_sc_seen;                  // our frames looked at so far (g_out is a ring of FZ_OUT: looked at every tick)
static uint64_t g_to_a_frames, g_to_a_bytes, g_to_f_frames;
static bool g_his_on; static int g_his_bad;  // (L4) the friend's view of our frames: his window on our key (FP.rep)
static int g_h_to_f, g_h_to_f_peers; static uint32_t g_h_to_f_to;  // our HELLO frames to the friend: count, the last one's peer count / to_sess
static uint64_t g_fck; static int g_fck_n; static uint32_t g_c_to_f_to;  // (mpsec3) our C frames to the friend: the newest cookie, count, its session
// (s292 mpsec3, re-review N1) frames of ours to the attacker's address that the friend's copy would take as ours (under our
// key towards him): the oracle; g_a_sess = the session of the last one
static int g_a_oracle; static uint32_t g_a_sess;
static void sc_count(void) {
    static uint8_t pt[NUF_MAX + 64];
    int from = g_sc_seen, to = g_nout;
    if (to - from > FZ_OUT) from = to - FZ_OUT;
    for (int i = from; i < to; i++) {
        FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        if (d->ip == g_aip) {
            g_to_a_frames++, g_to_a_bytes += (uint64_t)d->n;
            NufView av;
            if (nuf_peek(d->b, d->n, &av) == NUFV_OK && nuf_transport(av.kind) && FP.rx_ok && av.sess == FP.rx_sess &&
                nuf_open_t(FP.rx, d->b, d->n, &av, pt) == NUFV_OK) g_a_oracle++, g_a_sess = av.sess;
        }
        if (d->ip != g_fip || d->port != FPORT) continue;
        g_to_f_frames++;
        NufView v;
        if (fp_open(d, &v, pt) != NUFV_OK) continue;
        if (v.kind == NUF_C) { if (v.why == NUFC_PROVE) g_fck = v.cookie; g_fck_n++, g_c_to_f_to = v.sess; continue; }
        if (v.kind == NUF_H || v.kind == NUF_Y) continue;
        if (g_his_on && nrep_take(&FP.rep, v.ctr) != NREP_OK) g_his_bad++;
        if (v.kind == NUF_U || v.kind == NUF_V) {
            int type = 0, npa = 0; uint8_t pl = 0; uint16_t sq = 0; char nm[NET_NAME_MAX + 1];
            static NetSnap s;
            NetAddr pa[NET_HELLO_PEERS];
            if (net_unpack_ex(v.inner, v.ninner, &type, &pl, &sq, &s, nm, pa, &npa) && type == NET_HELLO) g_h_to_f++, g_h_to_f_peers = npa, g_h_to_f_to = v.to_sess;
        }
    }
    g_sc_seen = to;
}
static void sc_tick(void) {
    g_now += 33;
    net_tick(k_feet, g_now);
    g_nin = g_inpos = 0;
    sc_count();
    fp_pump();
}
static uint32_t sc_our(uint32_t ip, uint16_t port) { NudpPeer *e = nudp_find(ip, port); return e && e->tx_ok ? e->tx_sess : 0; }
static int sc_hframe(uint16_t seq, uint32_t to, uint8_t *f) {  // his HELLO naming `to` (our session, as his copy heard it), under his key
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_hello(g_friend, seq, "Fuzzy", p, (int)sizeof p);
    return fp_pack(FP.ck ? NUF_V : NUF_U, g_fsess, p, n, f, NUF_MAX, to, ++g_fctr);
}
static void sc_hello(uint16_t seq, uint32_t to) {  // his HELLO from his address (no key of his yet: his message 1)
    uint8_t f[NUF_MAX];
    int fn = sc_hframe(seq, to, f);
    if (fn > 0) inject(g_fip, FPORT, f, fn);
    else fp_send_h();
}
static void s6_key_order(int order) {  // (s293 mpsec6) see g_key_order; ours made here (his in fp_reset)
    g_key_order = order;
    for (int t = 0; order && t < 4096; t++) {
        fz_rand(NU.sk, NNS_DH);
        crypto_x25519_public_key(NU.spub, NU.sk);
        NU.sk_set = true;
        if (order == 1 ? NU.spub[0] < 0x80 : NU.spub[0] >= 0x80) break;
    }
}
static void sc_fresh(void) {  // a new session; the friend joins as a real copy does (handshake, then his HELLO)
    nudp_reset_all();
    g_fck = 0, g_fck_n = 0;
    setup();
    for (int i = 0; i < 6 && friend_slot() < 0; i++) sc_hello((uint16_t)(3 + i), sc_our(g_fip, FPORT)), sc_tick();
    g_sc_seen = g_nout;
}
static void sc_snap(uint16_t seq) {  // a SNAP of his (under his key, counts up)
    static NetSnap s;
    uint8_t p[NET_PKT_MAX], f[NUF_MAX];
    memset(&s, 0, sizeof s);
    s.player = g_friend, s.seq = seq, s.feet[0] = 5, s.feet[1] = 1, s.feet[2] = 7;
    int n = net_pack_snap(&s, p, (int)sizeof p);
    int fn = fp_pack(NUF_U, g_fsess, p, n, f, (int)sizeof f, sc_our(g_fip, FPORT), ++g_fctr);
    if (fn > 0) inject(g_fip, FPORT, f, fn);
}
static void sc_bye(void) {
    uint8_t p[NET_PKT_MAX], f[NUF_MAX];
    int n = net_pack_bye(g_friend, 77, p, (int)sizeof p);
    int fn = fp_pack(NUF_U, g_fsess, p, n, f, (int)sizeof f, sc_our(g_fip, FPORT), ++g_fctr);
    if (fn > 0) inject(g_fip, FPORT, f, fn);
    sc_tick();
    FP.auto_on = false;  // (his copy is gone)
}
static int sc_fails(int f0, const char *what) {
    printf("  mpsec2 %-58s %s\n", what, fails == f0 ? "ok" : "FAILED");
    return fails;
}
static void mpsec2_checks(void) {
    char t[16];
    int f0 = fails;
    nsock_parse_ip("203.0.113.9", &g_aip);
    uint8_t p[NET_PKT_MAX], H0[NUF_MAX], f[NUF_MAX];
    sc_fresh();
    CHECK(friend_slot() >= 0 && FP.tx_ok && FP.rx_ok);
    // H0 = his message 1 as it was on the wire when he joined (with his address's cookie: the one we answered)
    int nH0 = g_fh_n;
    memcpy(H0, g_fh, (size_t)nH0);
    CHECK(nH0 > 0 && H0[3] == NUF_H);
    f0 = sc_fails(f0, "setup: the friend joins (handshake + HELLO)");

    // H1 a: he plays; H0 comes 20 times from the attacker's address: no 2nd address, his state never wiped, no slot,
    // at most a small C answer there (2 a second per IP)
    for (int i = 0; i < 6; i++) sc_snap((uint16_t)(1000 + i)), sc_tick();
    int k = friend_slot();
    g_log_n = 0, g_log[0] = 0, g_to_a_frames = g_to_a_bytes = 0;
    int wipes = 0;
    uint32_t bound0 = NU.st.bound;
    for (int i = 0; i < 20; i++) {
        sc_snap((uint16_t)(1100 + i)), sc_tick();
        int before = k >= 0 ? NET.slot[k].p.n : 0;
        inject(g_aip, APORT, H0, nH0), sc_tick();
        wipes += before > 0 && k >= 0 && NET.slot[k].p.n == 0;
    }
    CHECK(k >= 0 && friend_slot() == k && wipes == 0 && NU.st.bound == bound0);
    CHECK(net_alias_player(g_aip, APORT) == -2 && !strstr(g_log, "2nd address") && net_slot_at(g_aip, APORT) < 0);
    CHECK(g_to_a_frames <= 4 && g_to_a_bytes <= g_to_a_frames * (uint64_t)NUF_C_LEN);  // (1.3 s: <= 2 C frames a second per IP, 33 bytes each)
    f0 = sc_fails(f0, "H1 a: a recorded message 1 from another address, friend live");
    // H1 a2: his game is gone; the replay every 2 s keeps no ghost: his slot times out (10 s)
    FP.auto_on = false;
    for (int i = 0; i < 400; i++) { if (i % 60 == 0) inject(g_aip, APORT, H0, nH0); sc_tick(); }
    CHECK(friend_slot() < 0 && net_slot_at(g_aip, APORT) < 0);
    f0 = sc_fails(f0, "H1 a2: no ghost slot after he is gone");

    // H1 b: he is not here; ONE replay from the attacker: no slot, nothing but <= 1 small answer there in 10 s
    sc_fresh();
    sc_bye();
    CHECK(friend_slot() < 0);
    g_to_a_frames = g_to_a_bytes = 0, g_log_n = 0, g_log[0] = 0;
    inject(g_aip, APORT, H0, nH0), sc_tick();
    CHECK(net_slot_at(g_aip, APORT) < 0);
    for (int i = 0; i < 300; i++) sc_tick();
    CHECK(net_slot_at(g_aip, APORT) < 0 && g_to_a_frames <= 1 && !strstr(g_log, "joined"));
    f0 = sc_fails(f0, "H1 b: one replay, nobody here: no slot, <= 1 answer");
    // L1: a public address is never written whole into the log; private / Tailscale ones are
    CHECK(!strcmp(net_ip_txt(g_aip, t), "203.0.x.x") && !strcmp(net_ip_txt(g_fip, t), "100.64.0.7"));
    { uint32_t a; nsock_parse_ip("192.168.1.20", &a); CHECK(!strcmp(net_ip_txt(a, t), "192.168.1.20")); }
    { uint32_t a; nsock_parse_ip("8.8.4.4", &a); CHECK(!strcmp(net_ip_txt(a, t), "8.8.x.x")); }
    f0 = sc_fails(f0, "L1: public addresses masked in the log");

    // H1 c: the real friend comes back (we have no pin for him: he pins us) while the attacker replays every 2 s:
    // he joins at his own address in a few frames, nothing of ours goes to the attacker but <= 1 answer a replay
    sc_fresh();
    sc_bye();
    for (int i = 0; i < NET.ntg; i++) net_tg_del(i--);
    fp_reset(true);  // (his game started again: a new copy, no keys)
    inject(g_aip, APORT, H0, nH0), sc_tick();
    g_to_a_frames = g_to_f_frames = 0, g_h_to_f = 0, g_h_to_f_peers = -1, g_h_to_f_to = 0, g_fck = 0, g_fck_n = 0;
    bool answered = false;
    for (int i = 0; i < 150; i++) {  // 5 s
        if (i % 60 == 0) inject(g_aip, APORT, H0, nH0);
        if (i % 30 == 0) {
            sc_hello((uint16_t)(2000 + i), sc_our(g_fip, FPORT));
            sc_tick();
            if (i == 0) answered = g_fck_n == 1 && g_c_to_f_to == FP.hi_sess && g_fck && g_h_to_f == 0 && friend_slot() < 0;  // (the answer: a C for his address)
            continue;
        }
        sc_tick();
    }
    CHECK(answered);
    CHECK(friend_slot() >= 0 && net_slot_at(g_aip, APORT) < 0 && net_alias_player(g_fip, FPORT) == -2);
    CHECK(g_to_a_frames <= 3 && g_to_f_frames > 50);
    f0 = sc_fails(f0, "H1 c: real friend back during replays: he joins, not them");

    // H1 d: (s292 crypt) from his own address (same LAN / spoofed): an older message 1 of his (an earlier run of both, with the
    // cookie of his address) and his recorded one again: his key and the session we name do not move
    sc_fresh();
    for (int i = 0; i < 3; i++) sc_snap((uint16_t)(1000 + i)), sc_tick();
    NudpPeer *e = nudp_find(g_fip, FPORT);
    uint32_t echo0 = e ? e->echo : 0, rsess0 = e ? e->rep.sess : 0;
    {
        NuhInit old;
        uint8_t ep[NNS_DH], noise[NUF_H_NOISE];
        fz_rand(ep, NNS_DH);
        if (nuh_start(&old, &g_k, FP.sp, 0x7777, "fuzz-1", 99, ep, noise)) {
            int fn = nuf_pack_h(&g_k, 0x7777, "fuzz-1", FP.ck, noise, f, (int)sizeof f);
            inject(g_fip, FPORT, f, fn), sc_tick();
        }
        crypto_wipe(&old, sizeof old);
    }
    inject(g_fip, FPORT, g_fh, g_fh_n), sc_tick();
    e = nudp_find(g_fip, FPORT);
    CHECK(echo0 == g_fsess && e && e->echo == g_fsess && e->rep.sess == rsess0 && e->rx_ok);
    sc_snap(1010), sc_tick();
    CHECK(friend_slot() >= 0);
    f0 = sc_fails(f0, "H1 d: an old / recorded message 1 from his address moves nothing");

    // M1 (P4): 3000 replays from 3000 ports of one PC; a pinned friend who is not online yet keeps his entry of ours (never
    // evicted by a stranger's); the live friend keeps his slot; a frame that is not a message 1 from an address we have no
    // entry for makes none
    sc_fresh();
    uint32_t pip;
    nsock_parse_ip("100.64.0.9", &pip);
    net_tg_add(pip, 7790, true, g_now);
    sc_tick(), sc_tick();
    NudpPeer *pe = nudp_find(pip, 7790);
    uint32_t pin_run = pe ? pe->run : 0;
    int sent = 0, pin_changes = 0;
    for (int r = 0; r < 50; r++) {
        for (int i = 0; i < 60; i++) inject(g_aip, (uint16_t)(10000 + sent++), H0, nH0);
        sc_snap((uint16_t)(3000 + r));
        sc_tick();
        pe = nudp_find(pip, 7790);
        if (!pe || pe->run != pin_run) pin_changes++, pin_run = pe ? pe->run : 0;
    }
    CHECK(pin_run && pin_changes == 0 && friend_slot() >= 0);
    CHECK(g_to_a_frames <= 8 * 2 + 60);  // (strangers' answers: <= 2 a second per IP)
    {
        static NetSnap s;
        uint8_t rk[NNS_KEY];
        fz_rand(rk, NNS_KEY);
        memset(&s, 0, sizeof s);
        s.player = 99, s.seq = 1;
        int n = net_pack_snap(&s, p, (int)sizeof p);
        int fn = nuf_pack_t(rk, NUF_U, 0x4242, 0, 0, 0, p, n, f, (int)sizeof f, 0x1234, 1);
        inject(g_aip, 5555, f, fn), sc_tick();
        CHECK(nudp_find(g_aip, 5555) == NULL && net_slot_at(g_aip, 5555) < 0);
    }
    f0 = sc_fails(f0, "M1: a stranger flood evicts no pin / slot entry");

    // L3: a friend's HELLO list never makes us HELLO a broadcast, link-local or system-port address
    if (NET_MAX_PEERS > 1) {
        sc_fresh();
        static const struct { const char *ip; uint16_t port; bool learn; } L[] = {
            {"192.168.1.255", 7790, false}, {"10.255.255.255", 7790, false}, {"100.127.255.255", 7790, false}, {"169.254.169.254", 80, false},
            {"169.254.1.2", 7790, false}, {"192.168.1.20", 53, false}, {"192.168.1.20", 1023, false}, {"192.168.1.20", 7790, true},
            {"100.64.0.33", 7790, true}, {"10.1.2.3", 1024, true}};
        for (int i = 0; i < (int)(sizeof L / sizeof L[0]); i++) {
            NetAddr ad;
            nsock_parse_ip(L[i].ip, &ad.ip), ad.port = L[i].port;
            for (int j = 0; j < NET.ntg; j++) if (!NET.tg[j].pinned) net_tg_del(j--);
            net_learn(&ad, g_fip, FPORT, g_now);
            bool got = net_tg_find(ad.ip, ad.port) >= 0;
            if (got != L[i].learn) printf("  L3: %s:%u %s\n", L[i].ip, L[i].port, got ? "learned (should not be)" : "not learned (should be)");
            CHECK(got == L[i].learn);
        }
        f0 = sc_fails(f0, "L3: no broadcast / link-local / port < 1024 learned");
    }

    // L4: (s292 crypt) our counter near its end: a new key towards him (the old one runs on meanwhile), so his copy refuses none
    // of our frames and no nonce repeats
    sc_fresh();
    e = nudp_find(g_fip, FPORT);
    uint32_t s0 = e ? e->tx_sess : 0;
    g_his_bad = 0;
    nrep_take(&FP.rep, NUDP_CTR_END - 41);  // (he has seen our frame number CTR_END - 41 on this key)
    if (e) e->tx_ctr = NUDP_CTR_END - 40;
    g_his_on = true;
    for (int i = 0; i < 60; i++) {
        if (i % 10 == 0) sc_snap((uint16_t)(4000 + i));
        sc_tick();
    }
    g_his_on = false;
    e = nudp_find(g_fip, FPORT);
    CHECK(e && e->tx_ok && e->tx_sess != s0 && e->tx_ctr < 0x10000u && g_his_bad == 0 && friend_slot() >= 0);
    // L4b: one forged frame number (a key holder) FFFFFFFF on a key: his real next frame still taken
    NRep w;
    nrep_reset(&w, 9);
    CHECK(nrep_take(&w, 100) == NREP_OK);
    CHECK(nrep_take(&w, 0xffffffffu) == NREP_FAR);
    CHECK(nrep_take(&w, 101) == NREP_OK && nrep_take(&w, 101) == NREP_DUP);
    CHECK(nrep_take(&w, 101 + (1u << 19)) == NREP_OK);  // (a real long gap: taken)
    f0 = sc_fails(f0, "L4: counter end = new key; a forged far counter locks nothing");

    // L7: a HELLO name: control bytes and cut / invalid UTF-8 dropped, whole characters kept (as Melty's cleanName)
    {
        static const uint8_t nm[] = {'A', 0x01, 0xC3, 0xA9, 0xFF, 'B', 0x1b, 0xE2, 0x82};  // A ^A e-acute 0xFF B ESC (cut euro sign)
        uint8_t b[NET_PKT_MAX];
        int hn = net_pack_hello(31, 1, "x", b, (int)sizeof b);
        b[NET_HDR] = (uint8_t)sizeof nm;  // (the name field rebuilt by hand: the sender's own cut is the code under test too)
        memmove(b + NET_HDR + 1 + sizeof nm, b + NET_HDR + 2, (size_t)(hn - NET_HDR - 2));
        memcpy(b + NET_HDR + 1, nm, sizeof nm);
        hn += (int)sizeof nm - 1;
        int type = 0, npa = 0; uint8_t pl = 0; uint16_t sq = 0; char name[NET_NAME_MAX + 1] = {0};
        static NetSnap s;
        NetAddr pa[NET_HELLO_PEERS];
        CHECK(net_unpack_ex(b, hn, &type, &pl, &sq, &s, name, pa, &npa) && type == NET_HELLO);
        CHECK(!strcmp(name, "A" "\xC3\xA9" "B"));
        net_name_set("\xE3\x81\x82\xE3\x81\x82\xE3\x81\x82\xE3\x81\x82\xE3\x81\x82\xE3\x81\x82");  // (six 3-byte letters = 18 bytes: 5 fit in 15)
        CHECK(strlen(NET.name) == 15 && (uint8_t)NET.name[14] == 0x82);
        f0 = sc_fails(f0, "L7: names keep whole UTF-8 characters only");
    }
    g_his_on = false;
    sc_fresh();  // (the fuzz goes on from a plain session)
}

// ---- (s292 mpsec3) the re-review's proofs (recon/s292/S292_REREVIEW_MPSEC2.md; its poc.c parts A-C in sb/s292/rerev) as
// CHECKs, with the real sora_net.h as B (us). Each block FAILS on 0e8e39c7 (sb/s292/mpsec3/old_run.sh) and passes after.
static char g_hud3[8][64]; static int g_nhud3;
static void hud3_cap(const char *t) { if (g_nhud3 < 8) snprintf(g_hud3[g_nhud3++], 64, "%s", t); }
static bool hud3_has(const char *w) { for (int i = 0; i < g_nhud3; i++) if (strstr(g_hud3[i], w)) return true; return false; }
static int s3_fails(int f0, const char *what) {
    printf("  mpsec3 %-58s %s\n", what, fails == f0 ? "ok" : "FAILED");
    return fails;
}
static int s3_xframe(int kind, uint16_t seq, uint32_t to, uint8_t *f) {  // one frame as X's copy makes it (HELLO / SNAP), naming `to`
    if (kind == NUF_H) return sc_hframe(seq, to, f);
    uint8_t p[NET_PKT_MAX];
    static NetSnap s;
    memset(&s, 0, sizeof s);
    s.player = g_friend, s.seq = seq, s.feet[0] = 5, s.feet[1] = 1, s.feet[2] = 7;
    int n = net_pack_snap(&s, p, (int)sizeof p);
    return fp_pack(NUF_U, g_fsess, p, n, f, NUF_MAX, to, ++g_fctr);
}
// (s292 crypt) a second copy that joins: only the initiator side (his message 1, our C, again with the cookie, our Y, his
// HELLO under his key); it reads our frames to its address
typedef struct { uint32_t ip; uint16_t port; NuhInit hi; bool hi_on, tx_ok, sp_set; uint32_t sess, ctr, run; uint8_t noise[NUF_H_NOISE], tx[NNS_KEY], sp[NNS_DH], rs[NNS_DH]; uint64_t ck; } FzJoin;
static void fj_start(FzJoin *j, uint32_t sess) {
    uint8_t e[NNS_DH];
    fz_rand(e, NNS_DH);
    if (!j->sp_set) fz_rand(j->sp, NNS_DH), j->sp_set = true;  // (s293 mpsec5: his copy's static key, one per FzJoin = one copy)
    j->sess = sess, j->run = rnd() | 1, j->tx_ok = false, j->ctr = 0;
    j->hi_on = nuh_start(&j->hi, &g_k, j->sp, sess, "fuzz-1", j->run, e, j->noise);
}
static int fj_frame(FzJoin *j, uint8_t *f, int cap) {  // his next frame: message 1 (no key yet) or his HELLO
    if (!j->tx_ok) return nuf_pack_h(&g_k, j->sess, "fuzz-1", j->ck, j->noise, f, cap);
    uint8_t p[NET_PKT_MAX];
    int hn = net_pack_hello(77, (uint16_t)(j->ctr + 1), "Joiner", p, (int)sizeof p);
    return nuf_pack_t(j->tx, NUF_U, j->sess, 0, 0, 0, p, hn, f, cap, 0, ++j->ctr);
}
static bool fj_take(FzJoin *j, const FzDgram *d) {  // -> true = he sends again at once (our C / Y)
    NufView v;
    if (d->ip != j->ip || d->port != j->port || nuf_peek(d->b, d->n, &v) != NUFV_OK || nuf_transport(v.kind) || nuf_open_m(&g_k, d->b, d->n, &v) != NUFV_OK) return false;
    if (v.kind == NUF_C && v.why == NUFC_PROVE && v.sess == j->sess && j->hi_on) { j->ck = v.cookie; return true; }
    if (v.kind == NUF_Y && v.sess == j->sess && j->hi_on && nuh_finish(&j->hi, &g_k, &v, j->tx, j->rs)) { j->tx_ok = true, j->hi_on = false; return true; }
    return false;
}
// (s292 crypt, R2 harness case 1 with a pin: 1 start in 63 joined only after ~15 s) an on-path relayer passes the friend's
// message 1 on from his own address and forwards our C to that address (its cookie) to the friend, last: the friend's
// message 1 then carries the relayer's cookie. His own address, proven once for this handshake, still gets our Y (not a C)
static int s5_mark;
static int s5_kinds(uint32_t ip, uint16_t port, int kind) {  // our frames of `kind` to ip:port since s5_mark
    int n = 0, to = g_nout, from = s5_mark;
    if (to - from > FZ_OUT) from = to - FZ_OUT;
    for (int i = from; i < to; i++) {
        const FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        if (d->ip == ip && d->port == port && d->n > 3 && d->b[3] == kind) n++;
    }
    return n;
}
static uint64_t s5_cookie(uint32_t ip, uint16_t port) {  // the cookie of our last C to ip:port since s5_mark (0 = none)
    uint64_t ck = 0;
    int to = g_nout, from = s5_mark;
    if (to - from > FZ_OUT) from = to - FZ_OUT;
    for (int i = from; i < to; i++) {
        const FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        NufView v;
        if (d->ip != ip || d->port != port || nuf_peek(d->b, d->n, &v) != NUFV_OK || v.kind != NUF_C) continue;
        if (nuf_open_m(&g_k, d->b, d->n, &v) == NUFV_OK) ck = v.cookie;
    }
    return ck;
}
static void s5_tick(void) {  // our tick; the friend's copy does NOT read it (his Y stays lost)
    g_now += 120;
    net_tick(k_feet, g_now);
    g_nin = g_inpos = 0;
    FP.seen = g_nout;
}
static void mpsec5_checks(void) {
    int f0 = fails;
    uint8_t f[NUF_MAX];
    int fn;
    sc_fresh();
    CHECK(friend_slot() >= 0 && FP.tx_ok);
    FP.auto_on = false;
    // (s293 mpsec5) his join itself may have earned a C to his address in the last NUDP_ANS_LIVE_MS (his first HELLO under a
    // session we had no key for: rule 4, "no key"); the checks below count C frames, so the budget of his address starts clear
    s5_tick(), s5_tick();
    fp_start(0);  // (his new handshake: a rekey)
    // his message 1 without a cookie, from his address and (relayed) from the relayer's: a C to each
    s5_mark = g_nout;
    fn = fp_h(0, f, (int)sizeof f);
    inject(g_fip, FPORT, f, fn), inject(g_aip, APORT, f, fn), s5_tick();
    uint64_t ck_f = s5_cookie(g_fip, FPORT), ck_a = s5_cookie(g_aip, APORT);
    CHECK(ck_f && ck_a && ck_f != ck_a);
    // with his address's cookie: the handshake waits for him, our Y goes to his address (and is lost)
    s5_mark = g_nout;
    fn = fp_h(ck_f, f, (int)sizeof f);
    inject(g_fip, FPORT, f, fn), s5_tick();
    CHECK(s5_kinds(g_fip, FPORT, NUF_Y) == 1);
    // the same message 1, now with the relayer's cookie (the friend took the forwarded C last): from the relayer's address it
    // proves that address (a Y there: he cannot read it); from the friend's own address, proven already: a Y there too, not a C
    s5_mark = g_nout;
    fn = fp_h(ck_a, f, (int)sizeof f);
    inject(g_aip, APORT, f, fn), inject(g_fip, FPORT, f, fn), s5_tick();
    int y_f = s5_kinds(g_fip, FPORT, NUF_Y), c_f = s5_kinds(g_fip, FPORT, NUF_C);
    CHECK(y_f == 1 && c_f == 0);
    // ... at most one Y per 100 ms per address (here 120 ms a tick, 3 copies a tick: still one a tick)
    s5_mark = g_nout;
    for (int i = 0; i < 3; i++) inject(g_fip, FPORT, f, fn);
    s5_tick();
    CHECK(s5_kinds(g_fip, FPORT, NUF_Y) == 1 && s5_kinds(g_fip, FPORT, NUF_C) == 0);
    // a 3rd address with a wrong cookie: a C (never a Y: not proven)
    s5_mark = g_nout;
    inject(g_aip, APORT + 1, f, fn), s5_tick();
    CHECK(s5_kinds(g_aip, APORT + 1, NUF_Y) == 0);
    // his copy takes that Y: his new key; his frames under it go on
    FP.auto_on = true, FP.seen = g_nout;
    inject(g_fip, FPORT, f, fn);
    for (int i = 0; i < 10; i++) sc_tick();
    CHECK(!FP.hi_on && FP.tx_ok && friend_slot() >= 0);
    printf("  mpsec5 (relayer's cookie): our frames to his own address after it: Y %d, C %d\n", y_f, c_f);
    if (fails != f0) printf("  mpsec5 FAILED\n");
}
static void mpsec3_checks(void) {
    int f0 = fails;
    uint8_t f[NUF_MAX], p[NET_PKT_MAX];
    int fn;

    // A (poc part A): X plays; his periodic HELLO (it names our session towards him) also comes from the attacker's address,
    // once after X's own copy and once INSTEAD of it (X's lost). Whatever we send there is passed on to X with our address as
    // its source. (s292 crypt) The oracle = a frame of ours there that X's copy takes as ours (under our key towards him): none
    // (our answer there is a C frame, or nothing)
    sc_fresh();
    for (int i = 0; i < 20; i++) sc_snap((uint16_t)(1000 + i)), sc_tick();
    uint32_t s_bx = sc_our(g_fip, FPORT);
    g_a_oracle = 0, g_to_a_frames = g_to_a_bytes = 0, g_log_n = 0, g_log[0] = 0;
    fn = s3_xframe(NUF_H, 50, s_bx, f);
    inject(g_fip, FPORT, f, fn), inject(g_aip, APORT, f, fn), sc_tick();
    fn = s3_xframe(NUF_H, 51, s_bx, f);
    inject(g_aip, APORT, f, fn), sc_tick();  // (X's own copy of this one is lost)
    CHECK(g_a_oracle == 0);
    CHECK(g_to_a_bytes <= g_to_a_frames * (uint64_t)NUF_C_LEN && g_to_a_frames <= 1);
    // X's real frames for 10.75 s from his own address (and each again from the attacker's, 1 tick later): X stays in, no
    // slot / 2nd address / keyed entry at the attacker's address; they are recorded
    static uint8_t rec[260][NUF_MAX]; static int recn[260]; int nrec = 0, out = 0;
    for (int i = 0; i < 215; i++) {
        fn = s3_xframe(i % 100 == 20 ? NUF_H : NUF_U, (uint16_t)(1100 + i), s_bx, f);
        if (fn <= 0) continue;
        if (nrec < 260) memcpy(rec[nrec], f, (size_t)fn), recn[nrec++] = fn;
        inject(g_fip, FPORT, f, fn), sc_tick();
        inject(g_aip, APORT, f, fn);
        out += friend_slot() < 0;
    }
    sc_tick();
    NudpPeer *ea = nudp_find(g_aip, APORT);
    CHECK(out == 0 && net_slot_at(g_aip, APORT) < 0 && net_alias_player(g_aip, APORT) == -2 && !(ea && ea->rx_ok) && !strstr(g_log, "2nd address") && g_a_oracle == 0);
    f0 = s3_fails(f0, "A: the answer is no oracle; X's frames from his address: none");
    // X's game is gone (his slot times out), then his recording comes from the attacker's address: one frame every 5 s,
    // 60 s: no ghost slot there, nothing but small C frames to it
    FP.auto_on = false;
    for (int i = 0; i < 400 && friend_slot() >= 0; i++) sc_tick();
    CHECK(friend_slot() < 0);
    g_to_a_frames = g_to_a_bytes = 0, g_a_oracle = 0, g_log_n = 0, g_log[0] = 0;
    int ghost = 0, pos = 0;
    for (int t = 0; t < 60000; t += 33) {
        if (t % 5000 < 33 && pos < nrec) inject(g_aip, APORT, rec[pos], recn[pos]), pos += 20;
        sc_tick();
        ghost += net_slot_at(g_aip, APORT) >= 0;
    }
    CHECK(ghost == 0 && !strstr(g_log, "joined") && g_a_oracle == 0);
    CHECK(g_to_a_frames <= 13 && g_to_a_bytes <= g_to_a_frames * (uint64_t)NUF_C_LEN);
    // the real X back (a new copy; we do not pin him: he pins us) while the recording still comes every 5 s: he joins at
    // his own address in a few frames, nothing at the attacker's
    for (int i = 0; i < NET.ntg; i++) net_tg_del(i--);
    fp_reset(true);
    uint64_t t0 = g_now;
    int joined_at = -1;
    for (int t = 0; t < 20000; t += 33) {
        if (t % 5000 < 33 && pos < nrec) inject(g_aip, APORT, rec[pos], recn[pos]), pos += 20;
        if (t % 1000 < 33) sc_hello((uint16_t)(3000 + t / 33), sc_our(g_fip, FPORT));
        sc_tick();
        if (joined_at < 0 && friend_slot() >= 0) joined_at = (int)(g_now - t0);
    }
    CHECK(friend_slot() >= 0 && joined_at >= 0 && joined_at <= 3000 && net_slot_at(g_aip, APORT) < 0 && net_alias_player(g_fip, FPORT) == -2);
    printf("  mpsec3 A: the real X back: joined after %d ms\n", joined_at);
    f0 = s3_fails(f0, "A2: his recording from the attacker's address: no ghost");

    // B (poc part B, N2): a copy we do NOT pin joins while one PC replays a recorded message 1 at 600 a second from many ports;
    // 5 runs, at most 20 s each. Our C frames to the flood's address: <= 2 a second (per IP); no X25519 for them (no cookie)
    {
        sc_fresh();
        uint8_t H0[NUF_MAX];
        int nH0 = g_fh_n;
        memcpy(H0, g_fh, (size_t)nH0);
        FzJoin J;
        memset(&J, 0, sizeof J);
        nsock_parse_ip("100.64.0.20", &J.ip), J.port = 7790;
        int joined = 0; long worst = 0; uint64_t to_a = 0, allowed = 0, all_ms = 0;
        uint32_t hs0 = NU.st.hs_rx;
        for (int run = 0; run < 5; run++) {
            sc_fresh();
            for (int i = 0; i < NET.ntg; i++) net_tg_del(i--);
            fj_start(&J, 0x7a7a0000u + (uint32_t)run), J.ck = 0;
            uint16_t aport = 1024;
            uint64_t s_all = g_now;
            g_to_a_frames = 0;
            for (int w = 0; w < 60; w++) {  // (the flood runs before he starts)
                for (int i = 0; i < 20; i++) inject(g_aip, aport, H0, nH0), aport = aport == 65535 ? 1024 : (uint16_t)(aport + 1);
                sc_tick();
            }
            uint64_t s0 = g_now, next_hello = g_now + (uint64_t)rn(1000);
            int seen = g_nout;
            double acc = 0;
            while (g_now < s0 + 20000 && net_slot_at(J.ip, J.port) < 0) {
                acc += 600 * 0.033;
                int nf = (int)acc;
                acc -= nf;
                if (nf > 62) nf = 62;
                bool jsend = g_now >= next_hello;
                int jpos = jsend ? rn(nf + 1) : -1;
                for (int i = 0; i <= nf; i++) {
                    if (i == jpos) {
                        fn = fj_frame(&J, f, (int)sizeof f);
                        if (fn > 0) inject(J.ip, J.port, f, fn);
                        next_hello = g_now + 800 + (uint64_t)rn(400);
                    }
                    if (i < nf && g_nin < 63) inject(g_aip, aport, H0, nH0), aport = aport == 65535 ? 1024 : (uint16_t)(aport + 1);
                }
                sc_tick();
                int from = seen, to = g_nout;
                if (to - from > FZ_OUT) from = to - FZ_OUT;
                for (int i = from; i < to; i++) if (fj_take(&J, &g_out[i & (FZ_OUT - 1)])) next_hello = g_now;  // (his copy: our C / Y: he goes on at once)
                seen = to;
            }
            if (net_slot_at(J.ip, J.port) >= 0) { joined++; if ((long)(g_now - s0) > worst) worst = (long)(g_now - s0); }
            to_a += g_to_a_frames, all_ms += g_now - s_all, allowed += 2 * ((g_now - s_all) / 1000 + 1);  // (2 in each second begun)
        }
        crypto_wipe(&J, sizeof J);
        double per_s = all_ms ? (double)to_a * 1000.0 / (double)all_ms : 0;
        uint32_t hs = NU.st.hs_rx - hs0;
        printf("  mpsec3 B: flood 600/s: joined %d of 5, worst %ld ms; our frames to the flood's address %.1f a second; messages 1 answered (X25519) %u\n", joined, worst, per_s, hs);
        CHECK(joined == 5 && worst <= 5000 && to_a <= allowed);
        // (poc part C) 2560 replays from 2560 ports of one PC in 0.64 s: no entry made for any of them
        sc_fresh();
        int made = 0;
        for (int tk = 0; tk < 40; tk++) {
            for (int i = 0; i < 64; i++) inject(g_aip, (uint16_t)(20000 + tk * 64 + i), H0, nH0);
            g_now += 16, net_recv_all(g_now);
            for (int i = 0; i < 64; i++) made += nudp_find(g_aip, (uint16_t)(20000 + tk * 64 + i)) != NULL;
            g_nin = g_inpos = 0;
        }
        CHECK(made == 0);
        f0 = s3_fails(f0, "B: a copy joins during a 600/s flood; no stranger entries");
    }

    // C (poc part C, N3): one 29-byte datagram without any key (another UDP version, release text of his choice): his text
    // reaches neither the HUD nor the log (s293 mpsec6 N7: and no HUD line about it at all; was "Someone runs another release")
    sc_fresh();
    g_nhud3 = 0, g_nudp_hud = hud3_cap, g_log_n = 0, g_log[0] = 0;
    {
        uint8_t d[32];
        memset(d, 0, sizeof d);
        d[0] = 'K', d[1] = 'R', d[2] = 13, d[3] = 'H', d[4] = 1, d[8] = 12;
        memcpy(d + 9, "U-GOT-HACKED", 12);
        inject(g_aip, 6000, d, 29);
        g_now += 61000;
        net_tick(k_feet, g_now), g_nin = g_inpos = 0;
    }
    CHECK(!hud3_has("U-GOT") && !strstr(g_log, "U-GOT") && !hud3_has("release"));  // (s293 mpsec6 N7: no release line for a stranger at all now)
    g_nudp_hud = NULL;
    f0 = s3_fails(f0, "C N3: a stranger's release text: not on the HUD / log");

    // C (N4; s292 crypt): 10 keys of his in one entry (each handshake replaces the one before), then his frame under key 1 again:
    // refused (no key for that session); his frame under the newest one: taken
    sc_fresh();
    uint8_t r1[NUF_MAX];
    int r1n = 0;
    for (int s = 1; s <= 10; s++) {
        fp_start(0xA000u + (uint32_t)s), fp_send_h();
        // (s293 mpsec6 N1: his address gets 4 handshakes a second (a burst of 4): wait for his resend up to 1 s, was 6 ticks)
        for (int i = 0; i < 30 && g_fsess != 0xA000u + (uint32_t)s; i++) sc_tick();
        fn = s3_xframe(NUF_U, (uint16_t)(5000 + s), sc_our(g_fip, FPORT), f);
        if (s == 1 && fn > 0) memcpy(r1, f, (size_t)fn), r1n = fn;
        if (fn > 0) inject(g_fip, FPORT, f, fn);
        sc_tick();
    }
    NudpPeer *e = nudp_find(g_fip, FPORT);
    CHECK(e && e->rx_ok && e->rep.sess == 0xA00Au);
    FP.auto_on = false;  // (his "no key" answer for r1 would start a new handshake)
    uint32_t ub0 = NU.st.unbound;
    inject(g_fip, FPORT, r1, r1n), sc_tick();
    e = nudp_find(g_fip, FPORT);
    CHECK(e && e->rep.sess == 0xA00Au && NU.st.unbound == ub0 + 1);
    uint32_t rx0 = NU.st.rx;
    fn = s3_xframe(NUF_U, 5100, sc_our(g_fip, FPORT), f);
    inject(g_fip, FPORT, f, fn), sc_tick();
    CHECK(NU.st.rx == rx0 + 1 && friend_slot() >= 0);
    FP.auto_on = true;
    f0 = s3_fails(f0, "C N4: an old key of his: refused; the newest: taken");

    // N5: the pin lines show no address / typed text whole
    sc_fresh();
    g_log_n = 0, g_log[0] = 0;
    net_pin_list("myhost.example.com", g_now);
    char item[32];
    for (int i = 0; i < 64 && !strstr(g_log, "is full"); i++) snprintf(item, sizeof item, "100.64.1.%d", i + 1), net_pin_list(item, g_now);
    net_pin_list("203.0.113.77:7790", g_now);
    CHECK(!strstr(g_log, "myhost") && !strstr(g_log, "203.0.113.77") && strstr(g_log, "is full"));
    f0 = s3_fails(f0, "N5: the pin lines are masked");
    sc_fresh();
}

#ifdef MPFUZZ_MELTY
// ---- (s292 mpsec, Melty part) the Melty room path: NET.melty on, net_frame as the game calls it (the room pump: roster,
// slots; net_tick -> net_recv_all's Melty branch -> every handler; the story pump; the clock). Input kinds:
//   A raw garbage packets under any room id (also ours, 0, ids the room never announced)
//   B seeded + mutated packets of every type from the friend (he has a slot), and each parser / handler on guard pages
//   S story changes: botw.clock:world (the room clock), botw.dead: / botw.flag: / botw.taken: / any key; values of any
//     length (0 .. 33000: the glue's buffer is 32 KB + 64), deleted or not
//   T guests' triggers (any key / args / sender)
//   P joins / leaves with hostile names (control chars, ESC, CR/LF, UTF-8 bits, 63 bytes, empty) and ids (0, ours, 300)
//   Q floods: 600 packets in one frame (the glue reads 512 a frame)
//   churn: a new seat, net off / on, the live keys, time jumps, story leader / ready flips
static const uint16_t MZ_FRIEND = 31;
static void mz_put(uint16_t from, const uint8_t *b, int n) {
    if (MZ.nin >= (int)(sizeof MZ.in / sizeof MZ.in[0]) || n < 0) return;
    if (n > (int)sizeof MZ.in[0].b) n = (int)sizeof MZ.in[0].b;
    MzPkt *p = &MZ.in[MZ.nin++];
    p->from = from, p->n = n;
    if (n) memcpy(p->b, b, (size_t)n);
}
static void mz_name(char *o, int cap) {  // (a hostile room name: whatever bytes, at most cap - 1)
    int n = rn(4) ? rn(cap) : cap - 1;
    for (int i = 0; i < n; i++) {
        int c = rn(10);
        o[i] = c < 5 ? (char)(0x20 + rn(95)) : c < 7 ? (char)(1 + rn(31)) : c < 8 ? (char)0x1b : (char)(0x80 + rn(128));
    }
    o[n] = 0;
}
static void mz_join(uint16_t id) {
    if (MZ.nev >= 32) return;
    sora_melty_peer_event *e = &MZ.ev[MZ.nev++];
    memset(e, 0, sizeof *e);
    e->peer = id, e->joined = 1;
    if (id == MZ_FRIEND && rn(2)) snprintf(e->name, sizeof e->name, "Fuzzy");
    else mz_name(e->name, (int)sizeof e->name);
}
static void mz_leave(uint16_t id) {
    if (MZ.nev >= 32) return;
    sora_melty_peer_event *e = &MZ.ev[MZ.nev++];
    memset(e, 0, sizeof *e);
    e->peer = id, e->joined = 0;
}
static void mz_frame(void) {
    LARGE_INTEGER a, c, f;
    QueryPerformanceFrequency(&f), QueryPerformanceCounter(&a);
    g_stage = "net_frame (melty)";
    g_now += (uint64_t)(rn(5) ? 16 + rn(40) : rn(3000));
    uint32_t r0 = NET.st.recv;
    NET.driven = rn(10) != 0;
    net_frame(NET.driven ? k_feet : NULL, g_now);
    if (NET.st.recv >= r0) g_recv_total += NET.st.recv - r0;
    QueryPerformanceCounter(&c);
    uint64_t us = (uint64_t)((c.QuadPart - a.QuadPart) * 1000000 / f.QuadPart);
    if (us > g_tick_max_us) g_tick_max_us = us;
    g_ticks++;
}
static bool mz_printable(const char *s) {
    for (; *s; s++) if ((uint8_t)*s < 0x20 || (uint8_t)*s >= 0x7f) return false;
    return true;
}
static int mz_bad_names;
static void mz_check_names(void) {  // (G5: no name from the room reaches the plate / the log with a control or high byte)
    for (int i = 0; i < NET.nmroom; i++) if (!mz_printable(NET.mroom[i].name)) mz_bad_names++;
    for (int k = 0; k < NET_MAX_PEERS; k++) if (NET.slot[k].used && !mz_printable(NET.slot[k].p.name)) mz_bad_names++;
}
static bool mz_log_clean(void) {  // (no control byte but the line breaks in the whole log: no forged / hidden lines)
    for (size_t i = 0; i < g_log_n; i++) { uint8_t c = (uint8_t)g_log[i]; if ((c < 0x20 && c != '\n') || c == 0x7f) return false; }
    return true;
}
static void mz_setup(void) {
    memset(&NET, 0, sizeof NET);
    memset(&NETES, 0, sizeof NETES), NETES.bound = true;
    NETES.c.io = (EsIface){es_enum, es_read, es_pup, es_brn, es_evs, es_sns};
    memset(&NETED, 0, sizeof NETED), NETED.bound = true, NETED.take = fake_take, NETED.apply = fake_apply, NETED.reset = fake_reset;
    memset(&NETF, 0, sizeof NETF);
    memset(&NETR, 0, sizeof NETR);
    memset(&NETK, 0, sizeof NETK), NETK.bound = true, NETK.open_fn = fake_open;
    memset(&MZ, 0, sizeof MZ);
    MZ.self = 5, MZ.state = 2, MZ.connected = 1, MZ.ready = 1;
    g_me = 5, g_friend = (uint8_t)MZ_FRIEND;
    _putenv("SAVAGEWIND_SORA_MELTY=1");
    _putenv("SAVAGEWIND_SORA_NET=");
    _putenv("SAVAGEWIND_SORA_NET_PEERS=");
    net_init_from_env();
    features_on();
    mz_join(MZ_FRIEND);
    mz_frame();
}
static int melty_main(long iters) {
    mz_setup();
    CHECK(NET.melty && NET.on && !NET.sock.ok);
    CHECK(net_slot_at(nmelty_ip(MZ_FRIEND), NMELTY_PORT) >= 0);
    static const char *SK[] = {CLOCK_KEY, "botw.dead:", "botw.flag:", "botw.taken:", "botw.clock:", "lab.x", ""};
    uint64_t pk = 0, direct = 0, floods = 0;
    uint8_t p[NET_PKT_MAX + 400];
    for (g_iter = 0; g_iter < iters; g_iter++) {
        int fk = net_slot_at(nmelty_ip(MZ_FRIEND), NMELTY_PORT);
        if (fk < 0 && rn(4) == 0) mz_join(MZ_FRIEND);
        int kind = rn(100);
        if (kind < 12) {  // A
            int n = rn(6) ? rn(120) : rn(NET_PKT_MAX + 64);
            for (int i = 0; i < n; i++) p[i] = (uint8_t)rnd();
            if (n >= 2 && rn(2)) p[0] = 'S', p[1] = 'N';
            if (n >= 3 && rn(3) == 0) p[2] = NET_VERSION;
            uint16_t from = rn(3) ? MZ_FRIEND : rn(2) ? (uint16_t)MZ.self : (uint16_t)rnd();
            memcpy(g_cur_buf, p, (size_t)(n < 1200 ? n : 1200)), g_cur_n = n;
            mz_put(from, p, n), pk++;
        } else if (kind < 70) {  // B
            int t = TYPES[rn(NTYPES)];
            int n = seed_packet(t, p, NET_PKT_MAX);
            if (n <= 0) { g_seed_bad[t & 31]++; continue; }
            g_seed_ok[t & 31]++;
            if (rn(5)) n = mutate(p, n, NET_PKT_MAX, rn(3) != 0);
            if (rn(3) == 0) { direct_parse(p, n, rn(2)); direct++; }
            memcpy(g_cur_buf, p, (size_t)(n < 1200 ? n : 1200)), g_cur_n = n;
            mz_put(rn(10) ? MZ_FRIEND : (uint16_t)rn(40), p, n), pk++;
            if (fk >= 0 && n <= 1200) { direct_handler(fk, p, n, g_now, rn(2)); direct++; }
        } else if (kind < 80) {  // S
            const char *base = SK[rn((int)(sizeof SK / sizeof SK[0]))];
            if (rn(3)) snprintf(MZ.skey, sizeof MZ.skey, "%s", base);
            else {
                int n = snprintf(MZ.skey, sizeof MZ.skey, "%s", base);
                int extra = rn(4) ? rn(40) : rn(280);
                for (int i = 0; i < extra && n < (int)sizeof MZ.skey - 1; i++) MZ.skey[n++] = (char)(rn(8) ? 0x21 + rn(94) : 1 + rn(255));
                MZ.skey[n] = 0;
            }
            int c = rn(10);
            MZ.slen = c < 4 ? rn(64) : c < 7 ? rn(600) : c < 9 ? rn(33000) : (int)sizeof MZ.sval;
            for (int i = 0; i < MZ.slen; i++) MZ.sval[i] = (uint8_t)rnd();
            if (!strcmp(MZ.skey, CLOCK_KEY) && rn(2) && MZ.slen >= 16) {  // (mostly sane clock numbers too: the clock's own checks)
                double v[2] = {rn(3) ? (double)rn(24 * 60) : (double)rf(), rn(3) ? (double)rn(1 << 30) : (double)rf()};
                memcpy(MZ.sval, v, sizeof v);
            }
            MZ.sdel = rn(6) == 0, MZ.shave = 1;
        } else if (kind < 84) {  // T
            snprintf(MZ.tkey, sizeof MZ.tkey, "%s%u", SK[rn((int)(sizeof SK / sizeof SK[0]))], rnd() % 1000);
            MZ.tlen = rn(4) ? rn(100) : rn(33000);
            for (int i = 0; i < MZ.tlen; i++) MZ.targ[i] = (uint8_t)rnd();
            MZ.tfrom = rn(2) ? MZ_FRIEND : (uint16_t)rnd(), MZ.thave = 1;
        } else if (kind < 92) {  // P
            int c = rn(6);
            uint16_t id = c == 0 ? 0 : c == 1 ? (uint16_t)MZ.self : c == 2 ? MZ_FRIEND : (uint16_t)(1 + rn(300));
            if (rn(3)) mz_join(id); else mz_leave(id);
        } else if (kind < 94) {  // Q
            for (int i = 0; i < 600; i++) {
                int n = seed_packet(TYPES[rn(NTYPES)], p, NET_PKT_MAX);
                if (n > 0) mz_put(MZ_FRIEND, p, n), pk++;
            }
            floods++;
        } else {  // churn
            int c = rn(8);
            if (c == 0) MZ.self = 5 + rn(3);  // (a new seat: every slot starts over)
            else if (c == 1) { net_set_on(false); net_set_on(true); }
            else if (c == 2) features_on();
            else if (c == 3) g_now += 11000;
            else if (c == 4) MZ.leader = !MZ.leader;
            else if (c == 5) MZ.ready = !MZ.ready;
            else if (c == 6) net_live_set("netloot", rn(2)), net_live_set("netloot", 1);
            else mz_join((uint16_t)(1 + rn(300)));
        }
        mz_frame();
        mz_check_names();
        CHECK(NET.melty && !NET.sock.ok);  // (nothing a peer sends takes us out of the room or opens the UDP port)
        if (!NET.melty) break;
    }
    g_stage = "done";
    CHECK(mz_bad_names == 0);
    CHECK(mz_log_clean() && g_log_ctl == 0);
    printf("mpfuzz (melty): %lld iterations, %llu room packets (%llu floods of 600, %llu too big), %llu direct parser/handler runs, %llu story changes, %llu triggers, %llu frames, slowest frame %llu us\n",
           (long long)iters, (unsigned long long)pk, (unsigned long long)floods, (unsigned long long)MZ.oversize, (unsigned long long)direct,
           (unsigned long long)MZ.story_n, (unsigned long long)MZ.trig_n, (unsigned long long)g_ticks, (unsigned long long)g_tick_max_us);
    printf("mpfuzz (melty): net recv %u bad %u other %u; room sends %llu; roster %d, slots %d; names with a control / high byte %d; log %llu lines %llu bytes\n",
           NET.st.recv, NET.st.bad, NET.st.other, (unsigned long long)MZ.sent, NET.nmroom, netslot_count(NET.slot, NET_MAX_PEERS), mz_bad_names,
           (unsigned long long)g_log_lines, (unsigned long long)g_log_bytes);
    printf("mpfuzz (melty): packets delivered to net_recv_all's handlers (full path): %llu; direct handler runs per type:", (unsigned long long)g_recv_total);
    for (int i = 0; i < NTYPES; i++) printf(" %d:%llu", TYPES[i], (unsigned long long)g_handler_n[TYPES[i]]);
    printf("\n");
    CHECK(g_tick_max_us < 2000000);
    printf("mpfuzz_test (melty): %d/%d passed, 0 crashes\n", runs - fails, runs);
    return fails ? 1 : 0;
}
#endif

#include "mpsec6_checks.inc"  // (s293 mpsec5: the s293 crypt review's findings as checks)
#include "mpsec7_checks.inc"  // (s293 mpsec6: review 2's findings N1-N8 as checks)

int main(int argc, char **argv) {
    long iters = argc > 1 ? atol(argv[1]) : 30000;
    uint64_t seed = argc > 2 ? strtoull(argv[2], NULL, 0) : 1;
    g_rs = seed * 0x9E3779B97F4A7C15ull + 1;
    AddVectoredExceptionHandler(1, fz_veh);  // (first chance: a UBSan trap / an access violation is reported at once)
    setvbuf(stdout, NULL, _IONBF, 0);
    CreateThread(NULL, 0, fz_watchdog, NULL, 0, NULL);
    gp_init();
    if (getenv("MPFUZZ_LOG")) g_log_dump = fopen(getenv("MPFUZZ_LOG"), "w");
#ifdef MPFUZZ_MELTY
    return melty_main(iters);
#endif
    setup();
    CHECK(NET.on && NU.key.set && friend_slot() >= 0);
    if (!getenv("MPFUZZ_NO_SEC")) mpsec2_checks();  // (s292 mpsec2: the review's proofs, then the fuzz from a plain session)
    if (!getenv("MPFUZZ_NO_SEC")) mpsec3_checks();  // (s292 mpsec3: the re-review's proofs)
    if (!getenv("MPFUZZ_NO_SEC")) mpsec5_checks();  // (s292 crypt: the relayer's cookie)
    if (!getenv("MPFUZZ_NO_SEC")) { mpsec6_checks(); CHECK(g_s6_fail == 0); }
    if (!getenv("MPFUZZ_NO_SEC")) { mpsec7_checks(); CHECK(g_s7_fail == 0); }  // (s293 mpsec6: review 2 N1-N8)  // (s293 mpsec5: the s293 review's F1-F6 + the 12+ key + LOW)
    {  // (s292 mpsec L7) 10 too-big datagrams first, then his HELLO: still taken in the same tick
        static uint8_t big[1200];
        memset(big, 'K', sizeof big);
        for (int i = 0; i < 10; i++) inject(rnd(), (uint16_t)rnd(), big, (int)sizeof big);
        uint32_t rx0 = NU.st.rx;
        friend_hello();
        tick();
        CHECK(NU.st.rx == rx0 + 1);
    }
    uint64_t frames_in = 0, direct = 0, replays = 0;
    uint8_t p[NET_PKT_MAX + 400], f[NUF_MAX + 400];
    for (g_iter = 0; g_iter < iters; g_iter++) {
        if (friend_slot() < 0 && rn(4) == 0) friend_hello();  // (he comes back after a BYE / a 10 s silence)
        int kind = rn(100);
        if (kind < 15) {  // A: raw garbage from anyone
            int n = rn(6) ? rn(120) : rn(1101);
            for (int i = 0; i < n; i++) p[i] = (uint8_t)rnd();
            if (n >= 2 && rn(3) == 0) p[0] = 'K', p[1] = 'R';
            if (n >= 3 && rn(4) == 0) p[2] = NET_UDP_VERSION;
            if (n >= 2 && rn(6) == 0) p[0] = 'S', p[1] = 'N';
            memcpy(g_cur_buf, p, (size_t)(n < 1200 ? n : 1200)), g_cur_n = n;
            inject(rn(4) ? rnd() : g_fip, rn(4) ? (uint16_t)rnd() : FPORT, p, n);
            frames_in++;
        } else if (kind < 70) {  // B: a keyed-valid frame around a mutated inner packet
            int t = TYPES[rn(NTYPES)];
            int n = seed_packet(t, p, NET_PKT_MAX);
            if (n <= 0) { g_seed_bad[t & 31]++; continue; }
            g_seed_ok[t & 31]++;
            if (rn(5)) n = mutate(p, n, NET_PKT_MAX, rn(3) != 0);
            if (rn(3) == 0) { direct_parse(p, n, rn(2)); direct++; }
            int fk = rn(10) < 6 ? NUF_R : rn(4) ? NUF_U : NUF_H;
            uint32_t fs = rn(20) ? g_fsess : rnd();  // (s292 crypt: an odd session = a key we do not have: "no key", he makes a new one)
            int fn = frame_it(fk, fs, p, n, f, (int)sizeof f);
            if (fn <= 0) continue;
            memcpy(g_cur_buf, f, (size_t)fn), g_cur_n = fn;
            inject(rn(8) ? g_fip : rnd(), rn(8) ? FPORT : (uint16_t)rnd(), f, fn);
            frames_in++;
            { int j = g_nfin++ & 31; memcpy(g_fin[j], f, (size_t)fn), g_fin_n[j] = fn; }
            if (friend_slot() >= 0) { direct_handler(friend_slot(), p, n, g_now, rn(2)); direct++; }
        } else if (kind < 80) {  // B2: (s292 crypt, trap 6) a key holder's frame: head + body mutated, then SEALED with his key (the tag is good)
            uint8_t pl[NUF_MAX + 400];
            int fn, bn;
            if (rn(4) == 0) {  // (an H / Y / C frame, mutated, its MAC made again with the room key)
                int c = rn(3);
                if (c == 0) fn = fp_h(rn(2) ? FP.ck : rnd64(), pl, (int)sizeof pl);
                else if (c == 1) { uint8_t ny[NUF_Y_NOISE]; fz_rand(ny, (int)sizeof ny); fn = nuf_pack_y(&g_k, rn(2) ? sc_our(g_fip, FPORT) : rnd(), ny, pl, (int)sizeof pl); }
                else fn = nuf_pack_c(&g_k, rn(2) ? g_fsess : rnd(), rnd64(), rn(3) ? rn(2) : (int)(rnd() & 255), pl, (int)sizeof pl);
                if (fn <= NUF_MAC) continue;
                bn = mutate(pl, fn - NUF_MAC, (int)sizeof pl - NUF_MAC, false);
                if (bn >= 2 && rn(4)) pl[0] = 'K', pl[1] = 'R';
                if (bn >= 3 && rn(4)) pl[2] = NET_UDP_VERSION;
                nuf_mac(&g_k, pl, bn, pl + bn);
                fn = bn + NUF_MAC;
                memcpy(f, pl, (size_t)fn);
            } else {
                static const int TK[4] = {NUF_R, NUF_U, NUF_A, NUF_V};
                int tk = TK[rn(4)];
                nuf_head(pl, tk, rn(4) ? g_fsess : rnd());
                bn = NUF_HEAD;
                if (tk == NUF_A) {
                    nuf_w16(pl + bn, (uint16_t)rnd()), nkey_w64(pl + bn + 2, rn(2) ? rnd64() : 0), nuf_w32(pl + bn + 10, rn(2) ? FP.run : rnd());
                    bn += NUF_A_BODY;
                } else {
                    if (tk == NUF_R) nuf_w16(pl + bn, (uint16_t)g_fseq++), nuf_w16(pl + bn + 2, (uint16_t)(rn(2) ? g_fseq - 1 : rnd())), bn += NUF_R_BODY;
                    if (tk == NUF_V) nkey_w64(pl + bn, rn(4) ? FP.ck : rnd64()), bn += NUF_CK;
                    int n = seed_packet(TYPES[rn(NTYPES)], pl + bn, NET_PKT_MAX);
                    if (n <= 0) continue;
                    bn += n;
                }
                bn = mutate(pl, bn, (int)sizeof pl - NUF_SEAL - 8, false);
                if (bn >= 2 && rn(4)) pl[0] = 'K', pl[1] = 'R';
                if (bn >= 3 && rn(4)) pl[2] = NET_UDP_VERSION;
                if (bn >= 4 && rn(3)) pl[3] = (uint8_t)tk;
                fn = fz_seal(pl, bn, f, (int)sizeof f, f_to(), f_ctr());
            }
            if (fn <= 0) continue;
            memcpy(g_cur_buf, f, (size_t)(fn < (int)sizeof g_cur_buf ? fn : (int)sizeof g_cur_buf)), g_cur_n = fn;
            direct_parse(f, fn, rn(2)), direct++;
            inject(rn(8) ? g_fip : rnd(), rn(8) ? FPORT : (uint16_t)rnd(), f, fn);
            frames_in++;
        } else if (kind < 90) {  // C: replay a frame we sent (to us: from the friend's or another address), or a captured one of his
            if (g_nfin && rn(2)) {  // (s292 mpsec: his own frame again, from his address: the replay window refuses it)
                int j = rn(g_nfin < 32 ? g_nfin : 32);
                memcpy(g_cur_buf, g_fin[j], (size_t)g_fin_n[j]), g_cur_n = g_fin_n[j];
                inject(g_fip, FPORT, g_fin[j], g_fin_n[j]);
                replays++, frames_in++;
                tick();
                continue;
            }
            if (!g_nout) continue;
            FzDgram *d = &g_out[rn(g_nout < FZ_OUT ? g_nout : FZ_OUT)];
            memcpy(g_cur_buf, d->b, (size_t)d->n), g_cur_n = d->n;
            inject(rn(2) ? g_fip : rnd(), rn(2) ? FPORT : (uint16_t)rnd(), d->b, d->n);
            replays++, frames_in++;
        } else if (kind < 95) {  // a burst: many valid frames at once (the per-tick bounds)
            int burst = 8 + rn(56);
            for (int i = 0; i < burst; i++) {
                int n = seed_packet(TYPES[rn(NTYPES)], p, NET_PKT_MAX);
                if (n <= 0) continue;
                int fn = frame_it(rn(2) ? NUF_R : NUF_U, g_fsess, p, n, f, (int)sizeof f);
                if (fn > 0) inject(g_fip, FPORT, f, fn), frames_in++;
            }
        } else {  // churn: his copy restarts, net off / on, a live toggle (s292 mpsec3: + C frames, his message 1; s292 crypt: his new keys)
            int c = rn(10);
            if (c == 0) fp_reset(true);  // (his restart: no keys, a new run id; he joins again)
            else if (c == 1) { net_set_on(false); net_set_on(true); NET.me = g_me; }
            else if (c == 2) features_on();
            else if (c == 3) friend_hello();
            else if (c == 4) g_now += 11000;  // (10 s: slots time out, packets given up)
            else if (c == 5) { if (!FP.hi_on) fp_start(0); fp_send_h(); }  // (his new key while the old one runs on)
            else if (c == 6) {  // a C frame to us (mostly about our session / handshake towards him), from him or anyone
                NudpPeer *e = nudp_find(g_fip, FPORT);
                uint32_t to = e && rn(4) ? (rn(2) ? e->tx_sess : e->hi_sess) : rnd();
                int fn = nuf_pack_c(&g_k, to, rn(8) ? rnd64() : 0, rn(3) ? NUFC_PROVE : rn(2) ? NUFC_NOKEY : (int)(rnd() & 255), f, (int)sizeof f);
                if (fn > 0) {
                    if (rn(4) == 0) fn = mutate(f, fn, (int)sizeof f, false);
                    memcpy(g_cur_buf, f, (size_t)fn), g_cur_n = fn;
                    inject(rn(4) ? g_fip : rnd(), rn(4) ? FPORT : (uint16_t)rnd(), f, fn), frames_in++;
                }
            } else if (c == 7) {  // his message 1 with the cookie of his address (or a wrong / old one), from him or anyone
                int fn = fp_h(rn(6) ? FP.ck : rnd64(), f, (int)sizeof f);
                if (fn > 0) {
                    memcpy(g_cur_buf, f, (size_t)fn), g_cur_n = fn;
                    inject(rn(6) ? g_fip : rnd(), rn(6) ? FPORT : (uint16_t)rnd(), f, fn), frames_in++;
                }
            } else if (c == 8 && g_fh_n) inject(rn(2) ? g_fip : rnd(), rn(2) ? FPORT : (uint16_t)rnd(), g_fh, g_fh_n), frames_in++;  // (his recorded message 1 again)
            else net_live_set("netrel", rn(4) != 0), net_live_set("netrel", 1);
        }
        tick();
    }
    g_stage = "done";
    printf("mpfuzz: %lld iterations, %llu frames in (%llu replays), %llu direct parser/handler runs, %llu ticks, slowest tick %llu us\n",
           (long long)iters, (unsigned long long)frames_in, (unsigned long long)replays, (unsigned long long)direct,
           (unsigned long long)g_ticks, (unsigned long long)g_tick_max_us);
    printf("mpfuzz: seeds made per type:");
    for (int i = 0; i < NTYPES; i++) printf(" %d:%llu/%llu", TYPES[i], (unsigned long long)g_seed_ok[TYPES[i]], (unsigned long long)g_seed_bad[TYPES[i]]);
    printf("\nmpfuzz: direct unpack_ex OK per type:");
    for (int i = 0; i < NTYPES; i++) printf(" %d:%llu", TYPES[i], (unsigned long long)g_unpack_ok[TYPES[i]]);
    printf("\nmpfuzz: udp st: rx %u badtag %u bad %u junk %u oldsn %u otherver %u noslot %u replay %u; net recv %u bad %u other %u; log %llu lines %llu bytes; tx %llu frames\n",
           NU.st.rx, NU.st.badtag, NU.st.bad, NU.st.junk, NU.st.oldsn, NU.st.otherver, NU.st.noslot, NU.st.replay, NET.st.recv, NET.st.bad,
           NET.st.other, (unsigned long long)g_log_lines, (unsigned long long)g_log_bytes, (unsigned long long)g_tx_frames);
    printf("mpfuzz: transport refusals: zero %u old %u dup %u far %u no key %u; bad tag (AEAD) %u\n", NU.rp_why[NREP_ZERO], NU.rp_why[NREP_OLD],
           NU.rp_why[NREP_DUP], NU.rp_why[NREP_FAR], NU.rp_why[NREP_NOKEY], NU.st.bad_aead);
    printf("mpfuzz: handshakes: messages 1 in %u (no cookie %u, again %u, seen e %u, bad %u), Y in %u (not ours %u), our keys %u, his keys %u, unproven %u; C in %u (bad %u); answers %u (quiet %u); no entry %u\n",
           NU.st.hs_rx, NU.st.hs_ck, NU.st.hs_dup, NU.st.hs_replay, NU.st.hs_bad, NU.st.y_rx, NU.st.y_bad, NU.st.keyed, NU.st.bound, NU.st.unproven,
           NU.st.c_rx, NU.st.c_bad, NU.st.ans, NU.st.ans_quiet, NU.st.hs_full);
    printf("mpfuzz: his copy: messages 1 sent %u, Y taken %u, Y sent %u, C taken %u (no key %u)\n", FP.h_tx, FP.y_rx, FP.y_tx, FP.c_rx, FP.nokey_rx);
    for (int i = 0; i < NUDP_HS; i++) {
        const NRel *r = NU.p[i].used ? NUDP_REL(&NU.p[i]) : NULL;
        if (r)
            printf("mpfuzz: peer %d port %u: rx new %u dup %u old %u ahead %u skip %u reset %u delivered %u; tx sent %u acked %u gaveup %u full %u\n", i, NU.p[i].port,
                   r->st.rx_new, r->st.rx_dup, r->st.rx_old, r->st.rx_ahead, r->st.rx_skip, r->st.rx_reset, r->st.delivered, r->st.sent, r->st.acked, r->st.gaveup, r->st.full);
    }
    printf("mpfuzz: packets delivered to net_recv_all's handlers (full path): %llu; direct handler runs per type:", (unsigned long long)g_recv_total);
    for (int i = 0; i < NTYPES; i++) printf(" %d:%llu", TYPES[i], (unsigned long long)g_handler_n[TYPES[i]]);
    printf("\n");
    printf("mpfuzz: friend slot %d, slots %d\n", friend_slot(), netslot_count(NET.slot, NET_MAX_PEERS));
    CHECK(g_tick_max_us < 2000000);  // (no input makes a tick take seconds)
    CHECK(g_log_ctl == 0);  // (s292 mpsec: no line with a control byte: nothing a peer sends forges a log line)
    printf("mpfuzz_test: %d/%d passed, 0 crashes\n", runs - fails, runs);
    return fails ? 1 : 0;
}
