// (s293 mpsec5) the s293 crypt review's findings (recon/s293/S293_REVIEW_CRYPT.md, PoCs sb/s293/secrev4/poc_mp*.c) as checks
// on mpfuzz_test.c's fake socket (no socket is opened). #included by mpfuzz_test.c (run from its main, before the fuzz).
// Only helpers that 1b5eb060's mpfuzz_test.c has too are used outside the #ifdef blocks, so the same file built against that
// tree (sb/s293/mpsec5/old_driver.c) shows each check FAIL there; the #ifdef blocks are this tree's new parts.
// Review F-number -> its PoC: F1 bones = poc_mp2 F4, F2 loot = poc_mp2 F5, F3 oracle = poc_mp F1, F4 impersonation =
// poc_mp F3, F5 clock = poc_mp2 F6, F6 counter wrap = poc_mp F2.
#ifndef MPSEC6_CHECKS_INC
#define MPSEC6_CHECKS_INC
static int g_s6_n, g_s6_fail;
#define S6(name, cond) do { g_s6_n++; if (cond) printf("  S293 PASS %s\n", name); else g_s6_fail++, printf("  S293 FAIL %s (%s:%d)\n", name, __FILE__, __LINE__); } while (0)

static void s6_quiet_tick(int ms) {  // our tick; nobody reads or answers
    g_now += (uint64_t)ms;
    net_tick(k_feet, g_now);
    g_nin = g_inpos = 0;
}
static void s6_friend_u(const uint8_t *p, int n) {  // one inner packet from the friend's address under his real key
    uint8_t f[NUF_MAX];
    int fn = fp_pack(NUF_U, g_fsess, p, n, f, (int)sizeof f, sc_our(g_fip, FPORT), ++g_fctr);
    if (fn > 0) inject(g_fip, FPORT, f, fn);
}
static void s6_recv(void) {  // the receive step alone (a feature's own tick may drain what the check reads)
    g_now += 33;
    net_recv_all(g_now);
    g_nin = g_inpos = 0;
}

// ---- F1: two SNAPs with bone clocks -3e38 / +3e38 (poc_mp2 F4); the f32 sweep (huge finite places) ----
static void s6_bone_snap(uint16_t seq, float clock) {
    static NetSnap s;
    uint8_t p[NET_PKT_MAX];
    memset(&s, 0, sizeof s);
    s.player = g_friend, s.seq = seq, s.feet[0] = 10, s.feet[1] = 0, s.feet[2] = 20;
    s.flags = NF_BONEPOSE | NF_BONES, s.bones.slot = 2, s.bones.clock = clock;
    int n = net_pack_snap(&s, p, (int)sizeof p);
    if (n > 0) s6_friend_u(p, n);
}
static void s6_f1(void) {
    sc_fresh();
    int k = friend_slot();
    S6("F1 setup: the friend has a slot", k >= 0);
    if (k < 0) return;
    s6_bone_snap(500, -3.0e38f);
    sc_tick();
    s6_bone_snap(501, 3.0e38f);
    sc_tick();
    const NetPeer *p = &NET.slot[k].p;
    int bad = 0, bones = 0;
    for (int ms = 0; ms < 400; ms += 4) {
        PeerPose q = peer_sample(p, g_now + (uint64_t)ms);
        if (q.valid && q.bones_ok) bones++;
        if (q.valid && q.bones_ok && !(q.bones.clock >= 0 && q.bones.clock <= 6553.5f + 100.0f)) bad++;
    }
    printf("  F1: sampled 100 times: %d with bones, %d with a clock outside 0..6653.5 (Inf / NaN / negative)\n", bones, bad);
    S6("F1 bones: no sampled bone clock is Inf / NaN / negative / huge", bad == 0);
    float w[4] = {peer_clock_wrap(INFINITY, 120, 0, true), peer_clock_wrap(NAN, 120, 0, true), peer_clock_wrap(-INFINITY, 120, 0, true),
                  peer_clock_wrap(3.0e38f, 120, 0, true)};
    bool wok = true;
    for (int i = 0; i < 4; i++) wok = wok && w[i] >= 0 && w[i] <= 120;
    printf("  F1: peer_clock_wrap(Inf / NaN / -Inf / 3e38, 120 frames, looping) = %g %g %g %g\n", (double)w[0], (double)w[1], (double)w[2], (double)w[3]);
    S6("F1 peer_clock_wrap: Inf / NaN / -Inf / 3e38 -> a frame in 0..120", wok);
    // one SNAP alone: a bone clock above the SNAP clock's range (7000) or below 0: the block goes (the packet stays)
    static NetSnap s, o;
    uint8_t b[NET_PKT_MAX];
    int type = 0;
    uint8_t pl = 0;
    uint16_t sq = 0;
    memset(&s, 0, sizeof s);
    s.player = 3, s.seq = 1, s.feet[0] = 1, s.feet[1] = 2, s.feet[2] = 3, s.flags = NF_BONEPOSE | NF_BONES, s.bones.slot = 1, s.bones.clock = 7000.0f;
    int n = net_pack_snap(&s, b, (int)sizeof b);
    bool t1 = net_unpack_ex(b, n, &type, &pl, &sq, &o, NULL, NULL, NULL) && !(o.flags & NF_BONES);
    s.bones.clock = -1.0f, n = net_pack_snap(&s, b, (int)sizeof b);
    bool t2 = net_unpack_ex(b, n, &type, &pl, &sq, &o, NULL, NULL, NULL) && !(o.flags & NF_BONES);
    s.bones.clock = 6553.5f, n = net_pack_snap(&s, b, (int)sizeof b);
    bool t3 = net_unpack_ex(b, n, &type, &pl, &sq, &o, NULL, NULL, NULL) && (o.flags & NF_BONES) && o.bones.clock == 6553.5f;
    S6("F1 unpack: a bone clock of 7000 / -1 drops the bone block, 6553.5 keeps it", t1 && t2 && t3);
    // the sweep: a SNAP's feet at 3e38 (finite: isfinite passed it) and a loot ADD at 1e30 are refused (|x| > 1e6)
    s.flags = 0, s.feet[0] = 3.0e38f, n = net_pack_snap(&s, b, (int)sizeof b);
    bool f1 = !net_unpack_ex(b, n, &type, &pl, &sq, &o, NULL, NULL, NULL);
    s.feet[0] = 5999.0f, n = net_pack_snap(&s, b, (int)sizeof b);
    bool f2 = net_unpack_ex(b, n, &type, &pl, &sq, &o, NULL, NULL, NULL) && o.feet[0] == 5999.0f;
    S6("F1 sweep: SNAP feet 3e38 refused, 5999 kept", f1 && f2);
    static NetLootAdd a;
    static NetLootMsg lm;
    memset(&a, 0, sizeof a);
    a.gid = 0x01000001u, a.src = 0, a.kind = NLK_DROP, snprintf(a.name, sizeof a.name, "Item_Apple"), a.pos[0] = 1.0e30f, a.pos[1] = 0, a.pos[2] = 0;
    n = net_pack_loot_add(3, 1, &a, 1, b, (int)sizeof b);
    bool l1 = n > 0 && !net_unpack_loot(b, n, &pl, &sq, &lm);
    a.pos[0] = -4000.0f, n = net_pack_loot_add(3, 1, &a, 1, b, (int)sizeof b);
    bool l2 = n > 0 && net_unpack_loot(b, n, &pl, &sq, &lm) && lm.add[0].pos[0] == -4000.0f;
    S6("F1 sweep: a loot ADD at x = 1e30 refused, at -4000 kept", l1 && l2);
}

// ---- F2: NLO_MAPTAKE names another GameData flag by its CRC32 (poc_mp2 F5) ----
static void s6_f2(void) {
    // the three names really collide (so a check that the name passes is worth something)
    static const char *const col[3][2] = {{"Item_sV3FAJ", "IsGet_Obj_AmiiboItem"}, {"Item_Jf0Bhy", "FirstTouchdown"}, {"Item_0WkL0l", "WM_BloodyDay"}};
    bool all = true;
    for (int i = 0; i < 3; i++) {
        char flag[128];
        lt_flag_name(flag, sizeof flag, LT_FLAG_MAPS[0], col[i][0], 1);
        all = all && lt_crc32(flag) == lt_crc32(col[i][1]) && lt_is_loot(col[i][0]);
    }
    S6("F2 setup: crc32(\"MainField_<name>_1\") of the 3 wire names = the 3 other flags, and each passes lt_is_loot", all);
    sc_fresh();
    S6("F2 setup: the friend has a slot", friend_slot() >= 0);
    static NetLootMap m[3];
    memset(m, 0, sizeof m);
    for (int i = 0; i < 3; i++) m[i].hid = (uint32_t)(1 + i * 0) /* hid 1 each: one per packet */, snprintf(m[i].name, sizeof m[i].name, "%s", col[i][0]);
    int q0 = NETL.nflagq, taken = 0;
    for (int i = 0; i < 3; i++) {
        uint8_t p[NET_PKT_MAX];
        m[i].hid = 1u + (uint32_t)i;  // (three items: hid 1, 2, 3)
        int n = net_pack_loot_map(g_friend, (uint16_t)(900 + i), &m[i], 1, p, (int)sizeof p);
        uint32_t rx0 = NETL.st.map_rx;
        s6_friend_u(p, n);
        s6_recv();
        taken += NETL.st.map_rx > rx0;
    }
    printf("  F2: 3 MAPTAKE packets (the 3 names), taken by the loot receive: %d; flags queued from them: %d (before the fix: 3)\n", taken, NETL.nflagq - q0);
    S6("F2 receive: the packets are taken (the item's take-out still works) but no flag is queued from a wire name", taken == 3 && NETL.nflagq == q0);
#ifdef LT_MAP_FLAGS_OURS
    // the take-out loop's rule (lt_look, exe data): the flag is OUR actor's name + the HashId; a wire name that is not our actor's
    // of that HashId = refused for good (neither flag nor take-out)
    static LtMapList M;
    memset(&M, 0, sizeof M);
    bool u = true;
    for (int i = 0; i < 3; i++) {
        lt_map_add(&M, 10u + (uint32_t)i, g_friend, col[i][0]);
        int mi = lt_map_find(&M, 10u + (uint32_t)i);
        u = u && lt_map_flag_check(&M, mi, "Item_Apple") == -2 && lt_map_flag_check(&M, mi, "Item_Apple") == -1 && lt_map_flag_check(&M, mi, col[i][0]) == -1;
    }
    lt_map_add(&M, 20, g_friend, "Item_Apple");
    int ma = lt_map_find(&M, 20);
    u = u && lt_map_flag_check(&M, ma, "Item_Apple") == 1 && lt_map_flag_check(&M, ma, "Item_Apple") == 0;
    lt_map_add(&M, 21, g_friend, "Item_Apple");
    u = u && lt_map_flag_check(&M, lt_map_find(&M, 21), NULL) == -2 && lt_map_flag_check(&M, -1, "Item_Apple") == 0;
    S6("F2 rule: a wire name that is not our actor's (the 3 collision names vs our Item_Apple) refused for good; the same name queued once", u);
#endif
}

// ---- F3: one junk datagram from a stranger (no key) -> a C frame under the room's MAC key (poc_mp F1) ----
static void s6_f3(void) {
    sc_fresh();
    uint32_t aip = 0;
    nsock_parse_ip("203.0.113.66", &aip);
    FP.auto_on = false;
    int mark = g_nout;
    uint8_t junk[32];
    memset(junk, 0xAA, sizeof junk);
    junk[0] = 'K', junk[1] = 'R', junk[2] = NET_UDP_VERSION, junk[3] = 'U', nuf_w32(junk + 4, 0x41414141u);
    inject(aip, 5555, junk, (int)sizeof junk);
    s6_quiet_tick(33);
    int ans = 0;
    for (int i = mark; i < g_nout; i++) ans += g_out[i & (FZ_OUT - 1)].ip == aip;
    printf("  F3: frames to the stranger after his one junk U frame: %d (before the fix: 1 C frame = an offline passphrase check)\n", ans);
    S6("F3 oracle: no answer to a stranger's junk frame (rule 4 C only to addresses we chose / that proved the key)", ans == 0);
    // the friend we pin still gets his C "no key" when his session is unknown (his restart heals as before)
    s6_quiet_tick(300);  // (past the 200 ms C budget of his address, NUDP_ANS_LIVE_MS)
    mark = g_nout;
    uint8_t f[NUF_MAX];
    int fn = nuf_pack_t(FP.tx, NUF_U, 0x5A5A5A5Au, 0, 0, 0, junk, 8, f, (int)sizeof f, 0, 1);
    if (fn > 0) inject(g_fip, FPORT, f, fn);
    s6_quiet_tick(33);
    int c = 0;
    for (int i = mark; i < g_nout; i++) {
        const FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        NufView v;
        c += d->ip == g_fip && d->port == FPORT && nuf_peek(d->b, d->n, &v) == NUFV_OK && v.kind == NUF_C;
    }
    S6("F3 kept: a pinned friend's frame on a session we do not know still gets C (no key)", c >= 1);
}

// ---- F4: a key holder at his own address sends as the friend's player id (poc_mp F3) ----
static bool s6_join(FzJoin *j) {
    uint8_t f[NUF_MAX];
    fj_start(j, 0x51515151u);
    for (int round = 0; round < 12 && !j->tx_ok; round++) {
        int mark = g_nout;
        int fn = fj_frame(j, f, (int)sizeof f);
        if (fn > 0) inject(j->ip, j->port, f, fn);
        sc_snap((uint16_t)(100 + round));
        sc_tick();
        for (int i = mark; i < g_nout; i++) fj_take(j, &g_out[i & (FZ_OUT - 1)]);
    }
    return j->tx_ok;
}
static void s6_snap_as(FzJoin *j, uint8_t as_player, uint16_t seq, float x) {
    static NetSnap s;
    uint8_t p[NET_PKT_MAX], f[NUF_MAX];
    memset(&s, 0, sizeof s);
    s.player = as_player, s.seq = seq, s.feet[0] = x, s.feet[1] = 1, s.feet[2] = x;
    int n = net_pack_snap(&s, p, (int)sizeof p);
    int fn = nuf_pack_t(j->tx, NUF_U, j->sess, 0, 0, 0, p, n, f, (int)sizeof f, 0, ++j->ctr);
    if (fn > 0) inject(j->ip, j->port, f, fn);
}
static void s6_f4(void) {
    sc_fresh();
    int k = friend_slot();
    S6("F4 setup: the friend has a slot", k >= 0);
    if (k < 0) return;
    FzJoin m;
    memset(&m, 0, sizeof m);
    nsock_parse_ip("100.64.0.99", &m.ip), m.port = 4444;
    bool joined = s6_join(&m);
    printf("  F4: the other key holder's handshake from his own address: %s\n", joined ? "done (a key holder may handshake)" : "not done");
    sc_snap(200);
    s6_snap_as(&m, g_friend, 300, 7777.0f);
    sc_tick();
    const NetPeer *p = &NET.slot[k].p;
    const NetSnap *last = p->n > 0 ? &p->ring[p->n - 1] : NULL;
    bool a_ok = !(last && last->feet[0] == 7777.0f);
    for (int i = 0; i < 20; i++) s6_snap_as(&m, g_friend, (uint16_t)(301 + i), 7777.0f), sc_tick();
    bool b_ok = NET.slot[k].used && NET.slot[k].ip == g_fip && NET.slot[k].port == FPORT;
    last = p->n > 0 ? &p->ring[p->n - 1] : NULL;
    printf("  F4: the friend's slot: newest place x = %.0f (the friend 5, the other 7777); its address after 660 ms of the other's frames: %s\n",
           last ? last->feet[0] : -1.0f, b_ok ? "still the friend's" : "MOVED");
    S6("F4 (a) another copy's SNAP naming the friend's player id is refused while he plays", a_ok);
    S6("F4 (b) ... and the friend's slot does not move to the other copy's address", b_ok && !(last && last->feet[0] == 7777.0f));
#ifdef NUDP_ID_RULES
    // the same copy (the friend's own static key) from a 2nd address: taken into his slot, and the slot follows it
    sc_fresh();
    k = friend_slot();
    FzJoin s2;
    memset(&s2, 0, sizeof s2);
    nsock_parse_ip("100.64.0.7", &s2.ip), s2.port = FPORT + 1;
    s2.sp_set = true, memcpy(s2.sp, FP.sp, NNS_DH);
    bool j2 = s6_join(&s2);
    FP.auto_on = false;  // (his first address goes quiet)
    for (int i = 0; i < 40; i++) s6_snap_as(&s2, g_friend, (uint16_t)(400 + i), 8888.0f), sc_tick();
    p = &NET.slot[k].p, last = p->n > 0 ? &p->ring[p->n - 1] : NULL;
    printf("  F4: the friend's own copy (his static key) from port %u: handshake %s, his slot now at port %u, newest x %.0f\n", s2.port, j2 ? "done" : "not done",
           NET.slot[k].port, last ? last->feet[0] : -1.0f);
    S6("F4 kept: the same copy (same static key) at a 2nd port is taken and his slot follows it", j2 && NET.slot[k].used && NET.slot[k].port == s2.port && last && last->feet[0] == 8888.0f);
#endif
}

// ---- F5: the room time / clock value at +-1.79e308 -> a NaN hour (poc_mp2 F6); a non-leader's story write ----
static void s6_f5(void) {
    NRoomTime T;
    memset(&T, 0, sizeof T);
    double now = 5000000.0;
    bool took = nrt_answer(&T, now - 20, 1.79e308, now);
    bool took2 = nrt_answer(&T, now - 20, -9.0e13, now);
    bool good = nrt_answer(&T, now - 20, 1.7e12, now) && fabs(nrt_room(&T, now) - (1.7e12 + 10)) < 1;
    S6("F5 nrt_answer: room 1.79e308 / -9e13 refused, 1.7e12 (epoch ms) taken", !took && !took2 && good);
    uint8_t w[CLOCK_WIRE_LEN];
    double at = -1.79e308, hour = 12, rate = 1.0 / 60000.0;
    memset(w, 0xff, sizeof w);
    memcpy(w, &at, 8), memcpy(w + 8, &hour, 8), memcpy(w + 16, &rate, 8);
    ClockVal v;
    bool d1 = clock_decode(w, (int)sizeof w, &v);
    at = 1.7e12, memcpy(w, &at, 8);
    bool d2 = clock_decode(w, (int)sizeof w, &v) && isfinite(clock_at(&v, 1.7e12 + 1000));
    S6("F5 clock_decode: at = -1.79e308 refused, 1.7e12 taken (its hour finite)", !d1 && d2);
    uint8_t b[64], pl, tg;
    int op;
    double t0, room;
    int n = net_pack_rtime(4, 2, NRT_ANS, 7, 1.0e300, 1, b, (int)sizeof b);
    bool r1 = n > 0 && !net_unpack_rtime(b, n, &pl, &op, &tg, &t0, &room);
    n = net_pack_rtime(4, 2, NRT_ANS, 7, 1, -1.0e14, b, (int)sizeof b);
    bool r2 = n > 0 && !net_unpack_rtime(b, n, &pl, &op, &tg, &t0, &room);
    n = net_pack_rtime(4, 2, NRT_ANS, 7, 123456.0, 1.7e12, b, (int)sizeof b);
    bool r3 = n > 0 && net_unpack_rtime(b, n, &pl, &op, &tg, &t0, &room) && room == 1.7e12;
    S6("F5 net_unpack_rtime: t0 1e300 / room -1e14 refused, 1.7e12 taken", r1 && r2 && r3);
    // the story: we (player 5) lead; the friend (31) is a member but not the leader: his SET is refused
    uint8_t me0 = g_me;
    g_me = 5;
#ifdef NUDP_ID_FIXED
    s6_key_order(1);  // (s293 mpsec6: the lead goes by the lowest static key: ours here)
#endif
    sc_fresh();
    for (int i = 0; i < 250 && !nudp_story_leader(); i++) sc_snap((uint16_t)(600 + i)), sc_tick();  // (NUDP_FOUND_MS: 5 s alone = we found it)
    int k = friend_slot();
    static NetStoryMsg sm;
    uint8_t p[NET_PKT_MAX];
    memset(&sm, 0, sizeof sm);
    sm.op = NST_MEMBER;  // (he is a room member too: the leader is the lowest id of the members = us)
    n = net_pack_story(g_friend, 76, &sm, p, (int)sizeof p);
    s6_friend_u(p, n);
    s6_recv();
    bool lead = nudp_story_leader() && k >= 0 && nudp_slot_member(k);
    memset(&sm, 0, sizeof sm);
    sm.op = NST_SET, snprintf(sm.key, sizeof sm.key, "s6k"), sm.vlen = 2, sm.v[0] = 'h', sm.v[1] = 'i';
    n = net_pack_story(g_friend, 77, &sm, p, (int)sizeof p);
    s6_friend_u(p, n);
    s6_recv();
    char got[8];
    int gl = nst_get(&NU.story, "s6k", got, (int)sizeof got);
    printf("  F5: we (player 5) lead, the friend (31) is a member: %s; his SET \"s6k\": %s\n", lead ? "yes" : "NO (check not meaningful)", gl > 0 ? "TAKEN" : "refused");
    S6("F5 story: a non-leader member's NST_SET is refused", lead && gl <= 0);
    g_me = me0;
    // and the leader's own SET is taken (we are 200, the friend 31: the leader once he is a member)
#ifdef NUDP_ID_FIXED
    s6_key_order(2);  // (his static key the lower one: he leads)
#endif
    sc_fresh();
    k = friend_slot();
    memset(&sm, 0, sizeof sm);
    sm.op = NST_MEMBER;
    n = net_pack_story(g_friend, 76, &sm, p, (int)sizeof p);
    s6_friend_u(p, n);
    s6_recv();
    memset(&sm, 0, sizeof sm);
    sm.op = NST_SET, snprintf(sm.key, sizeof sm.key, "s6k"), sm.vlen = 2, sm.v[0] = 'h', sm.v[1] = 'i';
    n = net_pack_story(g_friend, 77, &sm, p, (int)sizeof p);
    s6_friend_u(p, n);
    s6_recv();
    gl = nst_get(&NU.story, "s6k", got, (int)sizeof got);
    S6("F5 kept: the leader's (a member, the lowest static key) NST_SET is taken", k >= 0 && nudp_slot_member(k) && gl == 2 && got[0] == 'h');
#ifdef NUDP_ID_FIXED
    g_key_order = 0;
#endif
}

// ---- F6: the frame counter (the nonce) past 2^32 in one pump round (poc_mp F2) ----
typedef struct { uint32_t ctr; int n; uint8_t b[NUF_MAX]; } S6Rec;
static S6Rec g_s6rec[512];
static int g_s6nrec;
static void s6_rec_from(int mark, uint32_t sess) {
    int from = mark;
    if (g_nout - from > FZ_OUT) from = g_nout - FZ_OUT;
    for (int i = from; i < g_nout && g_s6nrec < 512; i++) {
        const FzDgram *d = &g_out[i & (FZ_OUT - 1)];
        NufView v;
        if (d->ip != g_fip || d->port != FPORT || nuf_peek(d->b, d->n, &v) != NUFV_OK || !nuf_transport(v.kind) || v.sess != sess) continue;
        g_s6rec[g_s6nrec].ctr = v.ctr, g_s6rec[g_s6nrec].n = d->n, memcpy(g_s6rec[g_s6nrec].b, d->b, (size_t)d->n), g_s6nrec++;
    }
}
static void s6_f6(void) {
    sc_fresh();
    NudpPeer *e = nudp_find(g_fip, FPORT);
    S6("F6 setup: our key towards the friend", e && e->tx_ok && friend_slot() >= 0);
    if (!e || !e->tx_ok) return;
    uint32_t sess = e->tx_sess;
    FP.auto_on = false;
    g_s6nrec = 0;
    int mark = g_nout;
    for (int i = 0; i < 64; i++) {
        uint8_t p[NET_PKT_MAX];
        int n = seed_packet(NET_AREA, p, (int)sizeof p);
        if (n > 0) net_send_to(g_fip, FPORT, p, n);
    }
    s6_rec_from(mark, sess);
    int early = g_s6nrec;
    e->tx_ctr = 0xFFFFFFE0u;
    mark = g_nout;
    s6_quiet_tick(250);
    s6_rec_from(mark, sess);
    int reuse = 0, high = 0;
    for (int b = early; b < g_s6nrec; b++) {
        high += g_s6rec[b].ctr >= 0xFFFFFF00u || g_s6rec[b].ctr == 0;
        for (int a = 0; a < early; a++) reuse += g_s6rec[a].ctr == g_s6rec[b].ctr;
    }
    printf("  F6: %d early frames, %d after the counter was set to 0xFFFFFFE0; counters used twice: %d; frames at >= 0xFFFFFF00 or 0: %d\n", early,
           g_s6nrec - early, reuse, high);
    S6("F6 wrap: no (key, counter) pair twice, no frame at the stop margin", early > 0 && reuse == 0 && high == 0);
    // and the link heals on a new key (the friend answers again)
    FP.auto_on = true;
    for (int i = 0; i < 90 && !(e = nudp_find(g_fip, FPORT), e && e->tx_ok && e->tx_sess != sess); i++) sc_snap((uint16_t)(700 + i)), sc_tick();
    e = nudp_find(g_fip, FPORT);
    S6("F6 kept: a new key towards the friend after the stop", e && e->tx_ok && e->tx_sess != sess && friend_slot() >= 0);
}

// ---- user decision "Require 12+ typed": the DLL refuses a shorter env / live key ----
static void s6_key(void) {
    sc_fresh();
    nudp_key_line("blue moon");  // (9 characters)
    S6("key: live \"net key\" of 9 characters refused (the room key stays)", NU.key.set && nkey_same_pass(&NU.key, KEY));
    nudp_key_line("abcdefghijk");  // (11)
    S6("key: live key of 11 characters refused", NU.key.set && nkey_same_pass(&NU.key, KEY));
    _putenv("SAVAGEWIND_SORA_NET_KEY=short key 1");  // (11)
    NU.key_read = false;
    nudp_key_read();
    bool env_refused = !NU.key.set;
    _putenv("SAVAGEWIND_SORA_NET_KEY=twelve chars");  // (12)
    NU.key_read = false;
    nudp_key_read();
    bool env_ok = NU.key.set;
    _putenv("SAVAGEWIND_SORA_NET_KEY=");
    S6("key: env key of 11 characters refused, 12 taken", env_refused && env_ok);
    nudp_key_line(KEY);
}

// ---- LOW: a loot ADD's rotation that is not one (all 32767: a skew) ----
static void s6_low(void) {
    static NetLootAdd a;
    memset(&a, 0, sizeof a);
    a.gid = 1, a.kind = NLK_FELL, snprintf(a.name, sizeof a.name, "Item_Apple"), a.pos[0] = 1, a.pos[1] = 2, a.pos[2] = 3;
    for (int j = 0; j < 9; j++) a.rot[j] = 32767;
    float m[12];
    lt_place_mtx(&a, m);
    bool id = m[0] == 1 && m[5] == 1 && m[10] == 1 && m[1] == 0 && m[2] == 0 && m[4] == 0 && m[6] == 0 && m[8] == 0 && m[9] == 0;
    int16_t y90[9] = {0, 0, -32767, 0, 32767, 0, 32767, 0, 0};  // (90 degrees about y: a proper rotation)
    memcpy(a.rot, y90, sizeof y90);
    lt_place_mtx(&a, m);
    bool keep = fabsf(m[2] + 1) < 1e-4f && fabsf(m[5] - 1) < 1e-4f && fabsf(m[8] - 1) < 1e-4f && fabsf(m[0]) < 1e-4f;
    int16_t mir[9] = {32767, 0, 0, 0, 32767, 0, 0, 0, -32767};  // (a mirror: det -1)
    memcpy(a.rot, mir, sizeof mir);
    lt_place_mtx(&a, m);
    bool mirr = m[0] == 1 && m[5] == 1 && m[10] == 1;
    S6("LOW loot rotation: a skew / a mirror -> upright, a real 90-degree turn kept", id && keep && mirr);
    // NLO_STATE flipped 40 times in a second: at most 2 log lines
    sc_fresh();
    int l0 = 0;
    for (const char *q = g_log; (q = strstr(q, "shares loot (netloot 1)")) != NULL; q++) l0++;
    for (int i = 0; i < 40; i++) {
        uint8_t p[NET_PKT_MAX];
        int n = net_pack_loot_state(g_friend, (uint16_t)(800 + i), (i & 1) == 0, false, p, (int)sizeof p);
        s6_friend_u(p, n);
        if (i % 4 == 3) s6_recv();
    }
    s6_recv();
    int l1 = 0;
    for (const char *q = g_log; (q = strstr(q, "shares loot (netloot 1)")) != NULL; q++) l1++;
    printf("  LOW: 40 NLO_STATE flips in ~0.4 s: %d \"shares loot\" log line(s) (20 before the fix)\n", l1 - l0);
    S6("LOW loot state log: one line a second at most", l1 - l0 <= 2);
}

static void mpsec6_checks(void) {
    printf("== s293 mpsec5: the s293 crypt review's findings\n");
    s6_f1();
    s6_f2();
    s6_f3();
    s6_f4();
    s6_f5();
    s6_f6();
    s6_key();
    s6_low();
    printf("  S293 checks: %d of %d passed, %d FAILED\n", g_s6_n - g_s6_fail, g_s6_n, g_s6_fail);
    sc_fresh();
}
#endif
