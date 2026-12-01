// (s293 mpsec6) review 2 of the UDP room (recon/s293/S293_REVIEW_MPSEC5.md, PoCs sb/s293/secrev5) as checks on mpfuzz_test.c's
// fake socket (no socket is opened). #included by mpfuzz_test.c after mpsec6_checks.inc (run from its main, before the fuzz).
// The same pattern as mpsec6_checks.inc: outside the #ifdef blocks only helpers that da506309's mpfuzz_test.c (+ its
// mpsec6_checks.inc) has too are used, so this file built against that tree (sb/s293/mpsec6/old_driver.c) shows each
// finding's check FAIL there and PASS here. An #ifdef NUDP_ID_FIXED block = a part of this tree only (its #else: FAIL).
// N-number -> its PoC: N1 = poc5 hflood / yflood, N2 = poc5 reroll / leader + subA poc_id B2 / B4, N3 = subB poc_es,
// N4 / N8 = subB poc_loot, N5 = poc5 restart, N6 = poc5 squat, N7 = poc5 hud.
#ifndef MPSEC7_CHECKS_INC
#define MPSEC7_CHECKS_INC
static int g_s7_n, g_s7_fail;
#define S7(name, cond) do { g_s7_n++; if (cond) printf("  S293b PASS %s\n", name); else g_s7_fail++, printf("  S293b FAIL %s (%s:%d)\n", name, __FILE__, __LINE__); } while (0)

static double s7_ms(void) {
    LARGE_INTEGER a, f;
    QueryPerformanceFrequency(&f), QueryPerformanceCounter(&a);
    return (double)a.QuadPart * 1000.0 / (double)f.QuadPart;
}
static int s7_count_to(int mark, uint32_t ip, uint16_t port, int kind) {  // our frames of that kind to ip:port since mark
    int n = 0, from = g_nout - mark > FZ_OUT ? g_nout - FZ_OUT : mark;
    for (int i = from; i < g_nout; i++) {
        const FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        if (d->ip == ip && d->port == port && d->n >= NUF_HEAD && d->b[3] == kind) n++;
    }
    return n;
}
static double g_s7_xms;  // one X25519 in this build (ms): the tick bound below = 5 ms + 48 of them (the budget 32 + the rest of a tick)
static double s7_tick_cap(void) {
    if (!g_s7_xms) {
        uint8_t a[32], b[32], o[32];
        fz_rand(a, 32), fz_rand(b, 32);
        double t = s7_ms();
        for (int i = 0; i < 64; i++) crypto_x25519(o, a, b), a[0] ^= o[1];
        g_s7_xms = (s7_ms() - t) / 64;
    }
    return 5.0 + 48 * g_s7_xms;
}
static uint32_t g_s7_xmax;  // the most X25519 work one tick did (this tree: NU.xw_n; the old one has no count: 0)
static void s7_xnote(void) {
#ifdef NUDP_X_TICK
    if (NU.xw_n > g_s7_xmax) g_s7_xmax = NU.xw_n;
#endif
}
// a message 1 that costs its sender NO X25519 (= poc5 forge_h): a random e and static, sealed under keys from public bytes
static int s7_forge_h(uint32_t sess, uint64_t ck, uint8_t *f, int cap) {
    uint8_t pro[NUF_HEAD + 1 + NUF_REL_MAX], noise[NUF_H_NOISE], e[NNS_DH], s[NNS_DH], pl[4] = {1, 2, 3, 4};
    int pn = nuf_h_prologue(sess, "fuzz-1", pro);
    NnsSym st;
    nns_init(&st, NNS_NAME, pro, (size_t)pn);
    fz_rand(e, NNS_DH), fz_rand(s, NNS_DH);
    memcpy(noise, e, NNS_DH), nns_mix_hash(&st, e, NNS_DH), nns_mix_key(&st, e, NNS_DH);
    size_t at = NNS_DH + nns_enc_hash(&st, s, NNS_DH, noise + NNS_DH);
    nns_enc_hash(&st, pl, 4, noise + at);
    return nuf_pack_h(&g_k, sess, "fuzz-1", ck, noise, f, cap);
}
static void s7_snap_at(uint16_t seq, float x, float y, float z) {  // the friend's SNAP at a place
    static NetSnap s;
    uint8_t p[NET_PKT_MAX];
    memset(&s, 0, sizeof s);
    s.player = g_friend, s.seq = seq, s.feet[0] = x, s.feet[1] = y, s.feet[2] = z;
    int n = net_pack_snap(&s, p, (int)sizeof p);
    if (n > 0) s6_friend_u(p, n);
}
static void s7_inner_as(FzJoin *j, const uint8_t *p, int n) {  // an inner packet of another key holder's copy (his own key, address)
    uint8_t f[NUF_MAX];
    int fn = nuf_pack_t(j->tx, NUF_U, j->sess, 0, 0, 0, p, n, f, (int)sizeof f, 0, ++j->ctr);
    if (fn > 0) inject(j->ip, j->port, f, fn);
}

// ---- N1: a friend's address floods message 1 / Y frames: X25519 work per address and per tick ----
static void s7_n1(void) {
    sc_fresh();
    FP.auto_on = false;
    S7("N1 setup: the friend has a slot", friend_slot() >= 0);
    uint64_t ck = g_fck ? g_fck : FP.ck;
    static uint8_t fr[64][NUF_H_MAX];
    static int fl[64];
    int mark = g_nout;
    double worst = 0;
    for (int t = 0; t < 60; t++) {  // ~1 s: 64 forged H a tick (the fake socket's queue) from his address
        for (int i = 0; i < 64; i++) fl[i] = s7_forge_h(rnd() | 1, ck, fr[i], NUF_H_MAX), inject(g_fip, FPORT, fr[i], fl[i]);
        double a = s7_ms();
        s6_quiet_tick(16);
        double d = s7_ms() - a;
        if (d > worst) worst = d;
        s7_xnote();
    }
    int ny = s7_count_to(mark, g_fip, FPORT, NUF_Y);
    double cap = s7_tick_cap();
    printf("  N1: 3840 forged H in ~1 s from the friend's (a slot's) address: answered (Y) %d, the slowest tick %.2f ms (cap %.2f = 5 + 48 X25519 of %.3f ms), "
           "most X25519 in a tick %u (review 2: 415 ms a tick at 1024 a tick)\n", ny, worst, cap, g_s7_xms, g_s7_xmax);
    S7("N1 H flood from a slot's address: <= 8 answered in ~1 s (4 a second + a burst of 4), no tick over the cap", ny <= 8 && worst <= cap);
#ifdef NUDP_X_TICK
    S7("N1 X25519 work per tick <= NUDP_X_TICK", g_s7_xmax <= NUDP_X_TICK);
#endif
    // 8 key holders' addresses (each with its cookie) at once: all of them together <= the global budget
    uint32_t ips[8];
    uint64_t cks[8];
    for (int a = 0; a < 8; a++) {
        ips[a] = 0xCB007100u + (uint32_t)a + 1;  // (203.0.113.x)
        int m2 = g_nout, fn = s7_forge_h(rnd() | 1, 0, fr[0], NUF_H_MAX);
        inject(ips[a], 5000, fr[0], fn);
        s6_quiet_tick(16);
        cks[a] = 0;
        for (int i = m2; i < g_nout; i++) {
            const FzDgram *d = &g_out[i & (FZ_OUT - 1)];
            NufView v;
            if (d->ip == ips[a] && d->n >= NUF_HEAD && d->b[3] == NUF_C && nuf_peek(d->b, d->n, &v) == NUFV_OK && nuf_open_m(&g_k, d->b, d->n, &v) == NUFV_OK) cks[a] = v.cookie;
        }
    }
    for (int t = 0; t < 70; t++) s6_quiet_tick(16);  // (the budgets of the cookie round are spent: a new second)
    mark = g_nout, worst = 0, g_s7_xmax = 0;
    for (int t = 0; t < 60; t++) {
        for (int i = 0; i < 64; i++) fl[i] = s7_forge_h(rnd() | 1, cks[i & 7], fr[i], NUF_H_MAX), inject(ips[i & 7], 5000, fr[i], fl[i]);
        double a = s7_ms();
        s6_quiet_tick(16);
        double d = s7_ms() - a;
        if (d > worst) worst = d;
        s7_xnote();
    }
    int nyall = 0, haveck = 0;
    for (int a = 0; a < 8; a++) nyall += s7_count_to(mark, ips[a], 5000, NUF_Y), haveck += cks[a] != 0;
    printf("  N1: 8 key holders' addresses (%d with their cookie), 3840 forged H in ~1 s: answered %d in all, the slowest tick %.2f ms, most X25519 in a tick %u\n", haveck, nyall, worst, g_s7_xmax);
    S7("N1 kept: 8 addresses together <= the global 16 a second (+ a burst), no tick over the cap", haveck == 8 && nyall <= 20 && worst <= cap);
    // Y flood on our handshake in progress (his C "no key" starts it)
    sc_fresh();
    FP.auto_on = false;
    uint8_t f[NUF_MAX];
    mark = g_nout;
    int fn = nuf_pack_c(&g_k, sc_our(g_fip, FPORT), 0x1234567, NUFC_NOKEY, f, (int)sizeof f);
    inject(g_fip, FPORT, f, fn);
    s6_quiet_tick(16);
    uint32_t hs = 0;
    for (int i = mark; i < g_nout; i++) {
        const FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        if (d->ip == g_fip && d->port == FPORT && d->n > NUF_HEAD && d->b[3] == NUF_H) hs = nuf_r32(d->b + 4);
    }
    uint32_t bad0 = NU.st.y_bad;
    worst = 0, g_s7_xmax = 0;
    for (int t = 0; t < 60 && hs; t++) {
        for (int i = 0; i < 64; i++) {
            uint8_t noise[NUF_Y_NOISE];
            fz_rand(noise, NUF_Y_NOISE);
            fn = nuf_pack_y(&g_k, hs, noise, f, (int)sizeof f);
            inject(g_fip, FPORT, f, fn);
        }
        double a = s7_ms();
        s6_quiet_tick(16);
        double d = s7_ms() - a;
        if (d > worst) worst = d;
        s7_xnote();
    }
    printf("  N1: 3840 bogus Y in ~1 s on our handshake %08x: finished (2 X25519 each, failed) %u, the slowest tick %.2f ms, most X25519 in a tick %u (review 2: 165 ms at 1024 a tick)\n", hs, NU.st.y_bad - bad0, worst, g_s7_xmax);
    S7("N1 Y flood: <= 8 bogus Y worked on in ~1 s (4 a second per entry), no tick over the cap", hs && NU.st.y_bad - bad0 <= 8 && worst <= cap);
}

// ---- N2: the player id: our re-roll, a friend's id flip, the leader, the room time and the clock a leader sets ----
static void s7_story(uint16_t seq, int op, const char *key, const void *v, int vl) {  // the friend's NET_STORY
    static NetStoryMsg sm;
    uint8_t p[NET_PKT_MAX];
    memset(&sm, 0, sizeof sm);
    sm.op = (uint8_t)op;
    if (key) snprintf(sm.key, sizeof sm.key, "%s", key);
    if (v && vl > 0) memcpy(sm.v, v, (size_t)vl), sm.vlen = (uint16_t)vl;
    int n = net_pack_story(g_friend, seq, &sm, p, (int)sizeof p);
    if (n > 0) s6_friend_u(p, n);
    s6_recv();
}
static int s7_clock(double at, double hour, double rate, uint8_t moons, uint8_t *v) {  // sora_clock.h's wire value (27 bytes)
    memcpy(v, &at, 8), memcpy(v + 8, &hour, 8), memcpy(v + 16, &rate, 8);
    v[24] = 0, v[25] = moons, v[26] = 0;
    return 27;
}
static double s7_clock_hour(void) {
    uint8_t v[64];
    int n = nst_get(&NU.story, "botw.clock:world", v, (int)sizeof v);
    double h = -1;
    if (n >= 24) memcpy(&h, v + 8, 8);
    return h;
}
static void s7_n2(void) {
    // (a) a key holder's HELLOs (another copy, its own address) and the friend's SNAPs naming OUR id: we keep it (a slot plays with us)
    sc_fresh();
    int k = friend_slot();
    uint8_t me0 = NET.me;
    FzJoin m;
    memset(&m, 0, sizeof m);
    nsock_parse_ip("100.64.0.99", &m.ip), m.port = 4444;
    bool joined = s6_join(&m);
    uint64_t l0 = g_log_lines;
    for (int t = 0; t < 120; t++) {
        uint8_t p[NET_PKT_MAX];
        int n = net_pack_hello(NET.me, (uint16_t)(50 + t), "Mal", p, (int)sizeof p);
        s7_inner_as(&m, p, n);
        static NetSnap s;
        memset(&s, 0, sizeof s);
        s.player = NET.me, s.seq = (uint16_t)(700 + t), s.feet[0] = 1;
        n = net_pack_snap(&s, p, (int)sizeof p);
        s6_friend_u(p, n);
        sc_tick();
    }
    printf("  N2: 120 ticks of HELLOs (another key holder, handshake %s) + SNAPs (the friend) naming our id %u: our id now %u; log lines +%llu\n", joined ? "done" : "NOT done",
           me0, NET.me, (unsigned long long)(g_log_lines - l0));
    S7("N2 our id: a key holder's / a friend's packets naming it never re-roll it while a slot plays with us; <= 10 log lines", k >= 0 && NET.me == me0 && g_log_lines - l0 <= 10);
    // (b) the friend flips his id to 0 and says "member": his slot keeps his id, the leader is not 0
    sc_fresh();
    k = friend_slot();
    static NetSnap s0;
    memset(&s0, 0, sizeof s0);
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_hello(0, 90, "Fuzzy", p, (int)sizeof p);
    s6_friend_u(p, n);
    s0.player = 0, s0.seq = 91, s0.feet[0] = 1;
    n = net_pack_snap(&s0, p, (int)sizeof p);
    s6_friend_u(p, n);
    s6_recv();
    static NetStoryMsg sm;
    memset(&sm, 0, sizeof sm);
    sm.op = NST_MEMBER;
    n = net_pack_story(0, 92, &sm, p, (int)sizeof p);
    s6_friend_u(p, n);
    s6_recv();
    sc_tick();
    int lead = nudp_leader();
    printf("  N2: the friend (%u) says he is player 0 + member: his slot's id %d, the leader %d\n", g_friend, k >= 0 ? NET.slot[k].p.player : -1, lead);
    S7("N2 id flip: a slot's player id stays the one it joined with; the leader is not the flipped id 0", k >= 0 && NET.slot[k].p.player == g_friend && lead != 0);
    // (c) the friend leads (a member, we are not one yet): his unasked room time answer is not taken
#ifdef NUDP_ID_FIXED
    s6_key_order(2);
#endif
    sc_fresh();
    k = friend_slot();
    s7_story(93, NST_MEMBER, NULL, NULL, 0);
    sc_tick();
    bool he_leads = k >= 0 && nudp_leader() == g_friend;
    double off0 = NU.time.off;
    n = net_pack_rtime(g_friend, 94, NRT_ANS, NET.me, (double)g_now - 40, 9.0e12, p, (int)sizeof p);  // (t0: a round trip of ~40 ms, as an answer to an ask would say)
    s6_friend_u(p, n);
    s6_recv();
    printf("  N2: the friend leads: %s; his unasked NRT_ANS (room 9e12 ms): our room-time offset %.0f -> %.0f ms\n", he_leads ? "yes" : "NO (check not meaningful)", off0, NU.time.off);
    S7("N2 room time: an answer to no ask of ours is not taken (was: 285 years)", he_leads && fabs(NU.time.off) < 1.0e9);
    // (d) the clock the leader sets: a sane value taken; rate 0.001, a 2nd big jump in 10 s, a Blood Moon count + 5: refused
    uint8_t v[32];
    double rnow = nudp_room_ms();
    s7_story(95, NST_SET, "botw.clock:world", v, s7_clock(rnow, 6.0, 1.0 / 60000.0, 3, v));
    double h1 = s7_clock_hour();
    s7_story(96, NST_SET, "botw.clock:world", v, s7_clock(rnow, 7.0, 0.001, 3, v));
    double h2 = s7_clock_hour();
    s7_story(97, NST_SET, "botw.clock:world", v, s7_clock(rnow, 12.0, 1.0 / 60000.0, 3, v));
    double h3 = s7_clock_hour();
    s7_story(98, NST_SET, "botw.clock:world", v, s7_clock(rnow, 18.0, 1.0 / 60000.0, 3, v));
    double h4 = s7_clock_hour();
    s7_story(99, NST_SET, "botw.clock:world", v, s7_clock(rnow, 12.0, 1.0 / 60000.0, 8, v));
    uint8_t got[64];
    int gl = nst_get(&NU.story, "botw.clock:world", got, (int)sizeof got);
    printf("  N2: the leader's clock values: hour 6 -> %.2f; rate 0.001 -> hour %.2f; jump to 12 -> %.2f; 2nd jump to 18 -> %.2f; moons 3 -> 8: stored moons %d\n", h1, h2, h3, h4, gl >= 26 ? got[25] : -1);
    S7("N2 clock kept: the leader's sane value is taken, and its first big jump (a sleep)", he_leads && fabs(h1 - 6.0) < 1e-9 && fabs(h3 - 12.0) < 1e-9);
    S7("N2 clock: rate 0.001 refused; a 2nd big jump within 10 s refused; a Blood Moon count + 5 refused", he_leads && fabs(h2 - 6.0) < 1e-9 && fabs(h4 - 12.0) < 1e-9 && gl >= 26 && got[25] == 3);
    // (s297 review 3 S1) a 24-byte value (no count byte) is refused, so it cannot reset the gate's last count: after count 4 is
    // taken, 24 bytes then 5 = still refused (a 2nd Blood Moon within 10 minutes)
    s7_story(100, NST_SET, "botw.clock:world", v, 24);
    double h5 = s7_clock_hour();
    g_now += 1100, s7_story(101, NST_SET, "botw.clock:world", v, s7_clock(rnow, 12.0, 1.0 / 60000.0, 4, v));
    g_now += 1100, s7_story(102, NST_SET, "botw.clock:world", v, 24);
    g_now += 1100, s7_story(103, NST_SET, "botw.clock:world", v, s7_clock(rnow, 12.0, 1.0 / 60000.0, 5, v));
    gl = nst_get(&NU.story, "botw.clock:world", got, (int)sizeof got);
    printf("  S1: 24-byte value -> hour %.2f; count 4 then 24 bytes then 5: stored moons %d\n", h5, gl >= 26 ? got[25] : -1);
    S7("S1 clock: a value without the count byte is refused; a 2nd Blood Moon after it is still refused", he_leads && fabs(h5 - 12.0) < 1e-9 && gl >= 26 && got[25] == 4);
    // (s297 S1) small steps of 0.24 h (never a "jump") add up: at most 0.5 h in 30 s (one a 1.1 s: not the 5-a-second rule)
    double hs = 12.0;
    for (int i = 0; i < 6; i++) hs += 0.24, g_now += 1100, s7_story((uint16_t)(104 + i), NST_SET, "botw.clock:world", v, s7_clock(rnow, hs, 1.0 / 60000.0, 4, v));
    double h6 = s7_clock_hour();
    printf("  S1: six 0.24 h steps from 12.00 -> hour %.2f (at most 12.50)\n", h6);
    S7("S1 clock: small hour steps are bounded (0.5 h in 30 s)", he_leads && h6 <= 12.5 + 1e-9 && h6 > 12.2);
    // (s298 review 4 M1, rev4 poc_flip) the leader goes quiet 2.5 s (the lead moves, the gate was reset), comes back with one
    // SNAP + MEMBER (he leads again), then count + 1 and a 6 h jump: 5 flips in 13.5 s -> at most ONE new count (the old gate: 4)
    int c_first = -1, c_last = -1;
    for (int cyc = 0; cyc < 5; cyc++) {
        g_now += 2500, sc_tick();
        sc_snap((uint16_t)(3000 + cyc)), s7_story((uint16_t)(150 + cyc), NST_MEMBER, NULL, NULL, 0), sc_tick();
        g_now += 100;
        s7_story((uint16_t)(130 + cyc), NST_SET, "botw.clock:world", v, s7_clock(rnow, fmod(3.0 + cyc * 6.0, 24.0), 1.0 / 60000.0, (uint8_t)(5 + cyc), v));
        gl = nst_get(&NU.story, "botw.clock:world", got, (int)sizeof got);
        c_last = gl >= 26 ? got[25] : -1;
        if (cyc == 0) c_first = c_last;
    }
    printf("  M1: 5 leader flips, each with count + 1 and a 6 h jump: stored count %d after the 1st, %d after the 5th (hour %.2f)\n", c_first, c_last, s7_clock_hour());
    S7("M1 clock: flipping who leads does not reset the Blood Moon / jump timers (<= 1 new count in 13.5 s)", c_last >= 0 && c_last <= 5);
    // (s298 review 5 L5) 8 flips, each with a 0.24 h step (never a jump): the small-step budget holds across them (<= 0.5 h / 30 s)
    g_now += 31000, sc_tick();  // (the M1 loop's budget window over)
    double hl0 = s7_clock_hour(), hl = hl0;
    uint32_t gate0 = NU.st.ck_gate;
    for (int cyc = 0; cyc < 8; cyc++) {
        g_now += 2500, sc_tick();
        sc_snap((uint16_t)(3100 + cyc)), s7_story((uint16_t)(170 + cyc), NST_MEMBER, NULL, NULL, 0), sc_tick();
        g_now += 100, hl = fmod(hl + 0.24, 24.0);
        s7_story((uint16_t)(180 + cyc), NST_SET, "botw.clock:world", v, s7_clock(rnow, hl, 1.0 / 60000.0, (uint8_t)(c_last < 0 ? 0 : c_last), v));
    }
    double hl1 = s7_clock_hour(), dl = fabs(hl1 - hl0);
    if (dl > 12) dl = 24 - dl;
    printf("  L5: 8 flips of 0.24 h each (20.8 s): hour %.2f -> %.2f (moved %.2f h)\n", hl0, hl1, dl);
    // (the stored hour, not run on: one big jump per 30 s is by design (0.72 h here) + 0.48 h of small steps = 1.20; rev5 saw 1.92, none refused)
    S7("L5 clock: flipping who leads does not reset the small-step budget (<= 1 jump + 0.5 h, 3+ refused)", dl <= 1.2 + 1e-6 && NU.st.ck_gate - gate0 >= 3);
#ifdef NUDP_ID_FIXED
    g_key_order = 0;
#endif
}

// ---- N3: enemy sync: a friend 10 km away claims the enemy next to us ----
static void s7_esync(uint16_t seq, float x) {
    NetEsEnt in[1];
    memset(in, 0, sizeof in);
    in[0].hid = 0x77, in[0].pos[0] = x, in[0].pos[2] = 20, in[0].flags = ES_FL_CLAIM;
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_esync(g_friend, seq, in, 1, NULL, 0, p, (int)sizeof p);
    if (n > 0) s6_friend_u(p, n);
}
static void s7_n3(void) {
    sc_fresh();
    int k = friend_slot();
    for (int t = 0; t < 20; t++) s7_snap_at((uint16_t)(800 + t), 10000, 0, 10000), sc_tick();
    int owned = 0;
    for (int t = 0; t < 60; t++) {
        s7_esync((uint16_t)(1000 + t), 10);
        s7_snap_at((uint16_t)(820 + t), 10000, 0, 10000);
        sc_tick();
        const EsEnt *e = es_find(&NETES.c, 0x77);
        owned += e && e->owner == g_friend;
    }
    printf("  N3: the friend 10 km away claims enemy 0x77 (at 0 0 0 here, we stand 22 m from it) for 60 ticks: he owned it %d of 60\n", owned);
    S7("N3 far claim: a friend 10 km away never owns the enemy that is loaded next to us", k >= 0 && owned == 0);
    sc_fresh();
    for (int t = 0; t < 20; t++) s7_snap_at((uint16_t)(900 + t), 1, 0, 1), sc_tick();
    int owned2 = 0;
    for (int t = 0; t < 60; t++) {
        s7_esync((uint16_t)(1100 + t), 1);
        s7_snap_at((uint16_t)(920 + t), 1, 0, 1);
        sc_tick();
        const EsEnt *e = es_find(&NETES.c, 0x77);
        owned2 += e && e->owner == g_friend;
    }
    printf("  N3: the friend 1.4 m from it (nearer than us) claims it: he owned it %d of 60\n", owned2);
    S7("N3 kept: the friend near the enemy (nearer than us) takes it by his claim", owned2 > 30);
}

// ---- N4 / N8: loot: a TAKE of our item from afar, ADDs with another origin, the MAPTAKE origin ----
static int s7_item_here(uint32_t gid, const char *name) {  // an item of the list that lies in our world (an actor here) at 0 0 0
    NetLootAdd w;
    memset(&w, 0, sizeof w);
    w.gid = gid, w.kind = NLK_DROP, snprintf(w.name, sizeof w.name, "%s", name);
    int at = -1;
    if (lt_add(&NETL.L, &w, g_now, &at) != LTR_NEW || at < 0) return -1;
    NETL.L.e[at].actor = 0, NETL.L.e[at].state = LTE_HERE;  // (actor 0 below: set by the caller; no game to kill it in the fake)
    return at;
}
static void s7_take(uint16_t seq, uint32_t gid) {
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_loot_take(g_friend, seq, &gid, 1, p, (int)sizeof p);
    if (n > 0) s6_friend_u(p, n);
    s6_recv();
}
static void s7_add(uint16_t seq, uint32_t gid, const char *name) {
    NetLootAdd a;
    memset(&a, 0, sizeof a);
    a.gid = gid, a.src = 0xE1E1E1E1u, a.kind = NLK_DROP, snprintf(a.name, sizeof a.name, "%s", name);
    a.pos[0] = 2, a.pos[2] = 2;
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_loot_add(g_friend, seq, &a, 1, p, (int)sizeof p);
    if (n > 0) s6_friend_u(p, n);
    s6_recv();
}
static void s7_n4(void) {
    sc_fresh();
    int k = friend_slot();
    for (int t = 0; t < 10; t++) s7_snap_at((uint16_t)(1200 + t), 3000, 0, 3000), sc_tick();
    uint32_t g1 = (uint32_t)NET.me << 24 | 0x000123u;
    int at = s7_item_here(g1, "Weapon_Sword_001");
    if (at >= 0) NETL.L.e[at].actor = 0x10000;  // (a non-zero actor: it lies here)
    s7_take(1300, g1);
    bool stays = lt_find(&NETL.L, g1) >= 0;
    printf("  N4: the friend 4.2 km away sends a TAKE of our Weapon_Sword_001 lying here: %s\n", stays ? "it stays" : "TAKEN (deleted here)");
    S7("N4 TAKE from afar: our item lying here stays when the sender's Sora is far from it", k >= 0 && at >= 0 && stays);
    for (int t = 0; t < 10; t++) s7_snap_at((uint16_t)(1210 + t), 1, 0, 1), sc_tick();
    s7_take(1301, g1);
    S7("N4 kept: the same TAKE when he stands 1.4 m from it is taken", lt_find(&NETL.L, g1) < 0);
    // ADDs naming another origin than his id: 0 (a "lower" one: wins a tie) and ours
    uint32_t g0 = 0x00000042u, gm = (uint32_t)NET.me << 24 | 0x000043u, gf = (uint32_t)g_friend << 24 | 0x000044u;
    s7_add(1302, g0, "Weapon_Sword_001");
    s7_add(1303, gm, "Weapon_Sword_001");
    s7_add(1304, gf, "Weapon_Sword_001");
    bool f0 = lt_find(&NETL.L, g0) >= 0, fm = lt_find(&NETL.L, gm) >= 0, ff = lt_find(&NETL.L, gf) >= 0;
    printf("  N4: his ADDs with origin 0 / ours (%u) / his (%u): on our list %d / %d / %d\n", NET.me, g_friend, f0, fm, ff);
    S7("N4 ADD origin: an ADD naming another player's (or our) id as origin is refused", !f0 && !fm);
    S7("N4 kept: his own ADD (his id as origin) is taken", ff);
    // N8: a MAPTAKE whose header names player 3 (not his id): refused; with his id: his id is the origin
    static NetLootMap mm;
    memset(&mm, 0, sizeof mm);
    mm.hid = 0xABC1, snprintf(mm.name, sizeof mm.name, "Item_Apple");
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_loot_map(3, 1305, &mm, 1, p, (int)sizeof p);
    s6_friend_u(p, n);
    s6_recv();
    int mi = lt_map_find(&NETL.M, 0xABC1);
    int o3 = mi >= 0 ? NETL.M.origin[mi] : -1;
    mm.hid = 0xABC2;
    n = net_pack_loot_map(g_friend, 1306, &mm, 1, p, (int)sizeof p);
    s6_friend_u(p, n);
    s6_recv();
    int mi2 = lt_map_find(&NETL.M, 0xABC2);
    printf("  N8: his MAPTAKE with header player 3: %s (origin %d); with his id: origin %d\n", mi >= 0 ? "taken" : "refused", o3, mi2 >= 0 ? NETL.M.origin[mi2] : -1);
    S7("N8 MAPTAKE: a header naming another player is refused (no map entry with origin 3)", mi < 0);
    S7("N8 kept: his MAPTAKE's origin is his id", mi2 >= 0 && NETL.M.origin[mi2] == g_friend);
}

// ---- N5: a guest that restarts inside the old slot's 10 s; our key that hears nothing ----
static void s7_setup_quiet(void) {  // = poc5 setup_quiet: setup() without the friend's own HELLO (he answers what we send)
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
}
static int s7_restart_host(void) {  // = poc5 restart_host(false): we do NOT pin the guest; -> ticks until he is back, -1 never
    sc_fresh();
    int tg = net_tg_find(g_fip, FPORT);
    if (tg >= 0) net_tg_del(tg);
    for (int i = 0; i < 60; i++) sc_snap((uint16_t)(300 + i)), sc_tick();
    FP.auto_on = false;
    for (int i = 0; i < 90; i++) sc_tick();
    fp_reset(true);
    int freed_at = -1, back_at = -1;
    for (int i = 0; i < 1800; i++) {  // 60 s
        if (i % 30 == 0) friend_hello();
        sc_tick();
        if (freed_at < 0 && friend_slot() < 0) freed_at = i;
        if (freed_at >= 0 && back_at < 0 && friend_slot() >= 0) back_at = i;
    }
    return back_at;
}
static void s7_n5(void) {
    int back = s7_restart_host();
    printf("  N5: a guest we do not pin crashes + starts again inside his old slot's time: back %s (%.1f s after the restart)\n", back >= 0 ? "YES" : "NO (60 s)", back * 0.033);
    S7("N5 host: an unpinned guest who restarts inside the old slot's 10 s comes back", back >= 0);
    // the guest's side: our key towards the host, the host forgot it (answers nothing): a new handshake after ~10 s
    nudp_reset_all();
    s7_setup_quiet();
    for (int i = 0; i < 300; i++) {
        sc_tick();
        NudpPeer *e = nudp_find(g_fip, FPORT);
        if (e && e->tx_ok) break;
    }
    NudpPeer *e = nudp_find(g_fip, FPORT);
    bool keyed = e && e->tx_ok;
    FP.auto_on = false;
    int cur = g_nout, nh = 0, first = -1;
    for (int i = 0; i < 600 && keyed; i++) {  // 60 s in 100 ms ticks
        s6_quiet_tick(100);
        for (; cur < g_nout; cur++) {
            const FzDgram *d = &g_out[cur & (FZ_OUT - 1)];
            if (d->ip == g_fip && d->port == FPORT && d->n >= NUF_HEAD && d->b[3] == NUF_H) { nh++; if (first < 0) first = i; }
        }
    }
    printf("  N5: our key towards a host that answers nothing: message 1 frames we sent in 60 s %d, the first after %.1f s\n", nh, first * 0.1);
    S7("N5 guest: a key that sends and hears nothing starts a new handshake after ~10 s (<= 12 s)", keyed && nh >= 1 && first >= 0 && first <= 120);
}

// ---- N6: a key holder took the friend's id first: we tell the friend (C "id taken"); a lone copy told so re-rolls ----
static void s7_n6(void) {
#ifdef NUDP_ID_FIXED
    sc_fresh();
    sc_bye();  // (B left)
    FzJoin m;
    memset(&m, 0, sizeof m);
    nsock_parse_ip("203.0.113.9", &m.ip), m.port = 4445;
    bool ok = s6_join(&m);
    uint8_t p[NET_PKT_MAX];
    int n = net_pack_hello(g_friend, 100, "Fuzzy", p, (int)sizeof p);
    s7_inner_as(&m, p, n);
    sc_tick();
    fp_reset(true);  // (B comes back: a new copy, the same id)
    int mark = g_nout, idc = 0;
    for (int i = 0; i < 90; i++) {
        if (i % 30 == 0) friend_hello();
        n = net_pack_hello(g_friend, (uint16_t)(101 + i), "Mal", p, (int)sizeof p), s7_inner_as(&m, p, n);
        sc_tick();
    }
    for (int i = mark; i < g_nout; i++) {
        const FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        NufView v;
        if (d->ip == g_fip && d->port == FPORT && d->n >= NUF_HEAD && d->b[3] == NUF_C && nuf_peek(d->b, d->n, &v) == NUFV_OK && nuf_open_m(&g_k, d->b, d->n, &v) == NUFV_OK && v.why == NUFC_ID) idc++;
    }
    printf("  N6: M (handshake %s) plays under B's id %u; B's copy comes: our C \"id taken\" frames to B in 3 s: %d\n", ok ? "done" : "NOT done", g_friend, idc);
    S7("N6 host: a copy refused for another copy's id is told so (C id taken, at most one a second)", ok && idc >= 1 && idc <= 4);
    // the lone copy's side: our key towards him, no slot: his C "id taken" moves our id (once; not again within a second)
    nudp_reset_all();
    s7_setup_quiet();
    for (int i = 0; i < 300; i++) {
        sc_tick();
        NudpPeer *e = nudp_find(g_fip, FPORT);
        if (e && e->tx_ok) break;
    }
    uint8_t me0 = NET.me, f[NUF_MAX];
    int fn = nuf_pack_c(&g_k, sc_our(g_fip, FPORT), 0x77, NUFC_ID, f, (int)sizeof f);
    inject(g_fip, FPORT, f, fn);
    s6_quiet_tick(16);
    uint8_t me1 = NET.me;
    inject(g_fip, FPORT, f, fn);
    s6_quiet_tick(16);
    printf("  N6: a lone copy (no slot) gets his C \"id taken\": our id %u -> %u, the same C again at once: %u\n", me0, me1, NET.me);
    S7("N6 lone copy: his C id taken moves our id; the same at once again does not", me1 != me0 && NET.me == me1);
    // ... but not while another copy plays with us (its slot has our id): the friend's C changes nothing
    sc_fresh();
    FzJoin o;
    memset(&o, 0, sizeof o);
    nsock_parse_ip("203.0.113.10", &o.ip), o.port = 4446;
    bool ok2 = s6_join(&o);
    n = net_pack_hello(77, 200, "Other", p, (int)sizeof p);
    s7_inner_as(&o, p, n);
    sc_tick();
    bool two = net_slot_at(o.ip, o.port) >= 0 && friend_slot() >= 0;
    me0 = NET.me;
    fn = nuf_pack_c(&g_k, sc_our(g_fip, FPORT), 0x78, NUFC_ID, f, (int)sizeof f);
    inject(g_fip, FPORT, f, fn);
    s6_quiet_tick(16);
    printf("  N6: with a 2nd copy playing with us (slots: the friend + it %s): the friend's C \"id taken\": our id %u -> %u\n", two ? "yes" : "NO", me0, NET.me);
    S7("N6 kept: a copy that plays with another copy never moves its id for a C id taken", ok2 && two && NET.me == me0);
#else
    S7("N6 host: a copy refused for another copy's id is told so (this tree has no C id taken)", false);
#endif
}

// ---- N7: HUD lines without the key ----
static void s7_n7(void) {
    sc_fresh();
    FP.auto_on = false;
    nsock_parse_ip("203.0.113.9", &g_aip);
    uint8_t j[40];
    memset(j, 0x41, sizeof j), j[0] = 'S', j[1] = 'N';
    NU.hud_pend[0] = 0;
    inject(g_aip, APORT, j, 20);
    s6_quiet_tick(16);
    char h1[64];
    snprintf(h1, sizeof h1, "%s", NU.hud_pend);
    for (int i = 0; i < 3800; i++) s6_quiet_tick(16);
    j[0] = 'K', j[1] = 'R', j[2] = 99, j[3] = 'H', j[8] = 12, memcpy(j + 9, "UPDATE-NOW..", 12);
    NU.hud_pend[0] = 0;
    inject(g_fip, FPORT, j, 21);
    s6_quiet_tick(16);
    printf("  N7: a stranger's \"SN\" datagram: HUD \"%s\"; another version from the pinned friend's address (forged): HUD \"%s\"\n", h1, NU.hud_pend);
    S7("N7 HUD: an \"SN\" datagram shows no line about it; a version datagram shows no text of its own", !strstr(h1, "release") && !strstr(NU.hud_pend, "UPDATE"));
}

// ---- (s298) review 3's S2 + S3 (recon/s297/S297_REVIEW_SEC3.md; poc_b6 B, D, A) on the pure rules ----
static void s7_s298(void) {
    // S2 B: 101 records in one ms, 10 m each, inside his stream -> the object no longer walks 1 km
    NoRxNear s;
    memset(&s, 0, sizeof s);
    float ours[3] = {0, 0, 0}, m[12];
    memset(m, 0, sizeof m), m[0] = m[5] = m[10] = 1;
    int took = 0;
    no_rec_take(&s, 5000, ours, m, NULL);
    for (int i = 1; i <= 100; i++) { m[3] = 9.9f * (float)i; took += no_rec_take(&s, 5001, ours, m, NULL); }
    float farm = s.p[0];
    printf("  S2 B: in-stream records 9.9 m apart in 1 ms: %d of 100 taken, his last place %.1f m from ours\n", took, (double)farm);
    S7("S2 a 10 m step needs 50 ms: 100 records in 1 ms walk the object < 1 m (was 1089 m)", farm < 1.0f);
    m[3] = farm + 9.9f;
    S7("S2 a real 20 Hz record 9.9 m on, 50 ms later: still taken", no_rec_take(&s, 5051, ours, m, NULL));
    // S2: HELD believed only within Magnesis reach of his drawn Sora
    float feet[3] = {0, 0, 0};
    m[3] = 25, m[7] = 0, m[11] = 0;
    bool nearok = no_held_near(feet, m);
    m[3] = 1000;
    S7("S2 a HELD record 25 m from his drawn Sora counts, 1000 m / his Sora not drawn does not", nearok && !no_held_near(feet, m) && !no_held_near(NULL, m));
    // S2 D: 0.5 m a frame for 10 s -> at most 1 m + 1 m/s
    NoPushCap c;
    memset(&c, 0, sizeof c);
    float moved = 0;
    for (int f = 0; f < 600; f++) {
        float p[2] = {0.5f, 0};
        if (no_push_cap(&c, 10000 + (uint64_t)f * 16 + 1, p)) moved += p[0];
    }
    printf("  S2 D: a made-up hold beside our Link, 0.5 m a frame for 600 frames (9.6 s): pushed %.2f m (was 300 m)\n", (double)moved);
    S7("S2 the push is capped: 600 frames of 0.5 m move Link <= 1 m + 1 m/s", moved <= 1.0f + 9.6f * NO_PUSH_MPS + 0.05f && moved > 5.0f);
    float nanp[2] = {NAN, 0};
    S7("S2 a NaN push is no push", !no_push_cap(&c, 30000, nanp));
    {   // (s300 review 4 L1) his feet are believed only along a track he could walk / ride; a jump waits NO_FEET_SETTLE_MS
        NoFeetTrk ft;
        memset(&ft, 0, sizeof ft);
        float raw[3] = {1000, 0, 0}, got[3];
        bool first = no_feet_take(&ft, raw, 1000, got);
        uint64_t tt = 1000;
        for (; tt < 1000 + NO_FEET_SETTLE_MS - 16; tt += 16) raw[0] += 0.1f, (void)no_feet_take(&ft, raw, tt, got);
        bool early = ft.have;
        tt += 32, raw[0] += 0.1f;
        bool settled = no_feet_take(&ft, raw, tt, got) && fabsf(got[0] - raw[0]) < 0.01f;
        S7("L1 first sight: believed only after 3 s of a walkable track", !first && !early && settled);
        // the forged jump: 1000 m -> right beside our Link (0, 0, 0) in one SNAP
        float far0 = got[0];
        raw[0] = 1.0f, raw[1] = 0, raw[2] = 0;
        int beside = 0;
        for (int f = 0; f < 150; f++) { tt += 16; if (no_feet_take(&ft, raw, tt, got) && got[0] < 30.0f) beside++; }  // (2.4 s)
        printf("  L1 A: his SNAP feet jump %.0f m to beside us: believed beside us %d of 150 frames (2.4 s), believed at %.0f m\n",
               (double)far0, beside, (double)got[0]);
        S7("L1 a forged jump next to us is not believed for 2.4 s (was at once)", beside == 0 && got[0] > 900.0f);
        for (int f = 0; f < 60; f++) tt += 16, (void)no_feet_take(&ft, raw, tt, got);
        S7("L1 ... but he stood there 3 s, drawn: then believed (a fast travel lands)", fabsf(got[0] - 1.0f) < 0.01f);
        // a real ride: 15 m/s for 5 s stays believed every frame
        int lost = 0;
        for (int f = 0; f < 300; f++) { tt += 16, raw[2] += 15.0f * 0.016f; if (!no_feet_take(&ft, raw, tt, got) || fabsf(got[2] - raw[2]) > 0.01f) lost++; }
        S7("L1 a gallop (15 m/s, 5 s) is believed every frame", lost == 0);
        // NaN SNAP while track is fresh keeps the believed place
        float nanf3[3] = {NAN, 0, 0};
        tt += 16;
        bool nan_kept = no_feet_take(&ft, nanf3, tt, got) && isfinite(got[0]);
        // silence (hidden 60 s), then a place 2 km off: no free jump, old believed place expires
        float old_pos[3] = {got[0], got[1], got[2]};
        tt += 60000, raw[0] = 2000;
        bool jump = no_feet_take(&ft, raw, tt, got) && got[0] > 1000.0f;
        bool expired = !ft.have;
        // 6000 frames of alternating jitter (> NO_FEET_SETTLE_MS): must stay unbelieved, and snap-back to old_pos must NOT immediately re-believe
        bool jitter_any = false;
        for (int f = 0; f < 6000; f++) {
            tt += 16;
            float jr[3] = {(f & 1) ? 2000.0f : 3000.0f, 0, 0};
            if (no_feet_take(&ft, jr, tt, got)) jitter_any = true;
        }
        tt += 16;
        bool snap_back = no_feet_take(&ft, old_pos, tt, got);
        S7("L1 NaN keeps fresh place; 60 s silence + 2 km jump + 6000-frame jitter expires & clears have", nan_kept && !jump && expired && !jitter_any && !snap_back);
    }
    // S3 A: 12 fresh events every SNAP (20 Hz) for 10 s -> at most the budget
    NetEvBudget b;
    memset(&b, 0, sizeof b);
    int ok = 0;
    for (int snap = 0; snap < 200; snap++)
        for (int e = 0; e < 12; e++) ok += net_ev_budget_take(&b, 1000 + (uint64_t)snap * 50);
    printf("  S3 A: 12 fresh events a SNAP for 10 s: %d of 2400 kept (budget %d / 100 ms)\n", ok, NET_EV_BUDGET);
    S7("S3 the fresh-event budget holds: <= 24 + 240 a second", ok <= NET_EV_BUDGET + 2400 && ok >= 2300);  // (12 x 20 = 240/s = the budget: all kept)
    memset(&b, 0, sizeof b), ok = 0;
    for (int e = 0; e < 1000; e++) ok += net_ev_budget_take(&b, 7000);
    S7("S3 1000 fresh events in one ms: only the burst (24) kept", ok == NET_EV_BUDGET);
    // S3: the fx scale byte 255 (25.99) is clamped on receive; an sfx gain still to 4
    NetSnap sn;
    memset(&sn, 0, sizeof sn);
    sn.nev = 2;
    sn.ev[0].seq = 1, sn.ev[0].kind = 0, sn.ev[0].id = 3, sn.ev[0].scale = 25.99f;
    sn.ev[1].seq = 2, sn.ev[1].kind = 1, sn.ev[1].id = 3, sn.ev[1].scale = 25.99f;
    uint8_t pk[NET_PKT_MAX];
    int n = net_pack_snap(&sn, pk, (int)sizeof pk);
    NetSnap got;
    memset(&got, 0, sizeof got);
    int ty = -1; uint8_t pl = 0; uint16_t sq = 0; char nm[NET_NAME_MAX + 1];
    bool un = n > 0 && net_unpack_ex(pk, n, &ty, &pl, &sq, &got, nm, NULL, NULL) && got.nev == 2;
    printf("  S3: fx scale 25.99 on the wire -> %.3f unpacked, sfx gain -> %.2f\n", un ? (double)got.ev[0].scale : -1.0, un ? (double)got.ev[1].scale : -1.0);
    S7("S3 the fx scale is clamped on receive (<= 0.1), the sfx gain to 4", un && got.ev[0].scale <= NET_FX_SCALE_MAX + 1e-6f && got.ev[1].scale <= NET_GAIN_MAX + 1e-6f);
}

static void mpsec7_checks(void) {
    printf("== s293 mpsec6: review 2's findings (S293_REVIEW_MPSEC5.md N1-N8)\n");
    s7_s298();
    s7_n1();
    s7_n2();
    s7_n3();
    s7_n4();
    s7_n5();
    s7_n6();
    s7_n7();
    printf("  S293b checks: %d of %d passed, %d FAILED\n", g_s7_n - g_s7_fail, g_s7_n, g_s7_fail);
    sc_fresh();
}
#endif
