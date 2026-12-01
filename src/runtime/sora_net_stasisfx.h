// sora_net_stasisfx.h (s311 stasisfx): see a friend's Stasis. User (s311): "the same way the magnesis visual effect shows, can we
// have the stasis visual effect show too". Live "set netstasisfx 0|1" (default 0; the s292 key of the same name only set the
// look bit, never lab-tested): an object a friend stopped with Stasis (his NET_RUNES NRF_STOP, netrunes; our copy is held where
// his is by netobjs) gets BotW's own Stasis look here, called as the rune calls it (sora_net_stasisfx_core.h has the addresses):
//   - as he stops it: the stopped look (+0x710 bit 8 + every model unit's uk_special_effect_A = 0.01) and the chains
//     "BitaLocked_Start" (0x71011f58ac on a record of ours: emitted on the object, placed + scaled by the game);
//   - while stopped: the look kept, the chains kept on the object, the countdown blinks (uk_special_effect_A +/- and the deferred
//     material's alpha, as the blink messages' handler does) on our own clock from when we first heard his stop, for the object's
//     duration class (its StopTimerShort / Middle tag here: 2 / 5 / 10 s);
//   - when his record says it is over: the look off, the chains gone, the end burst "BitaLocked_End" (0x71011f4bd0).
// Not here (not sent): the hit arrow, the blink strength from his hits, the tick effect; see the core.
// LAB: "set netstasisfxself <HashId decimal>" = the same on our copy of that object with no friend (netobjs must know it);
// "set netstasisfxb 1" = also uk_special_effect_B 1 (Savage Wind PR #294's Stasis glow, byluki, MIT; GUESS: the rune itself sets
// B only for Magnesis, 0x7100b98e24); "set netstasisfxlog 1" = a line per start / end.
// Key 0 = nothing read, called or written (as before). Nothing is sent: no NET_VERSION / NET_UDP_VERSION change.
// Included by sora_net_magfx.h after its helpers (NMFX, nmfx_bits, nmfx_mgr_call, nmfx_copy_of); nsfx_slot from nmfx_frame.
#pragma once
#include "sora_net_stasisfx_core.h"

static int g_net_stasisfx_b, g_net_stasisfx_log;  // LAB netstasisfxb, netstasisfxlog (g_net_stasisfx: sora_net_magfx.h)
static uint32_t g_net_stasisfx_self;              // LAB netstasisfxself <HashId>

#define NSFX_START_190 0x70011f58acull    // the chains: emit "BitaLocked_Start" + place (x0 sub, x1 handle out, x2 record)
#define NSFX_END_190 0x70011f4bd0ull      // the end burst (x0 sub, x1 actor, x2 Matrix34f*, s0 launch)
#define NSFX_A_190 0x700124ca00ull        // uk_special_effect_A of a model (x0 *NSFX_A_X0, x1 model, w2 negate, s0 value)
#define NSFX_ALPHA_190 0x700124cb38ull    // the blink's deferred material alpha (x0 *NSFX_A_X0, w1 0 = 0.25 / 1 = 0.05)
#define NSFX_MIDDLE_190 0x700120c720ull   // actor has tag StopTimerMiddle
#define NSFX_SHORT_190 0x700120c740ull    // actor has tag StopTimerShort
#define NSFX_B_190 0x700124d220ull        // (LAB netstasisfxb) uk_special_effect_B of a model (x1 model, s0 value): the Magnesis rune's held glow
#define NSFX_MGR_PP_190 0x7001e3f2b0ull   // the reaction effect manager (= *magfx's NMFX_SYS_GOT_190): +0xa0 sub, +0xb0 on
#define NSFX_A_X0_190 0x7001e43940ull     // (*0x7101d66210): x0 of the two material calls
static const struct { uint64_t a; uint32_t w[4]; } NSFX_CODE[7] = {
    {NSFX_START_190, {0xd10203ffu, 0xa9057bfdu, 0xa90657f6u, 0xa9074ff4u}},
    {NSFX_END_190, {0xd10243ffu, 0xfd002be8u, 0xf90037f7u, 0xa905fbfdu}},
    {NSFX_A_190, {0xfc1d0fe8u, 0xa9017bfdu, 0xa9024ff4u, 0x910043fdu}},
    {NSFX_ALPHA_190, {0xd101c3ffu, 0xa9027bfdu, 0xf9001bf9u, 0xa9045ff8u}},
    {NSFX_MIDDLE_190, {0xb40000c0u, 0xf942b808u, 0x528120a1u, 0x72a6b2c1u}},
    {NSFX_SHORT_190, {0xb40000c0u, 0xf942b808u, 0x528071a1u, 0x72a900c1u}},
    {NSFX_B_190, {0xb9403828u, 0x7100051fu, 0x5400028bu, 0xfc1d0fe8u}},
};

typedef struct {
    uint64_t a, u; uint32_t id, h;  // our copy of the object he stopped (0 = none)
    uint64_t start;                 // when we first heard it (ms)
    float total, prev;              // its countdown (frames), frames left last frame
    bool blink, b_on;               // a blink is on; netstasisfxb's B set
    int cls;
    uint64_t ch; uint32_t ch_id;    // the chains' effect handle
} NsfxSlot;
static struct {
    int ok;  // 0 = not looked yet, 1 = the 1.9.0 code, -1 = not (netstasisfx does nothing)
    NsfxSlot s[NET_MAX_PEERS + 1];
    struct { uint32_t starts, chains, chain_fail, blinks, ends, bursts, no_copy; } n;
} NSFX;

static bool nsfx_ok(void) {
    if (NSFX.ok) return NSFX.ok > 0;
    if (!nmfx_ok()) return false;  // (the magfx functions we reuse: kill + the look bits; not 1.9.0 = stays 0, looked again)
    NSFX.ok = 1;
    for (int i = 0; i < 7; i++)
        for (int w = 0; w < 4; w++)
            if (no_rd32(NSFX_CODE[i].a + 4 * w) != NSFX_CODE[i].w[w]) NSFX.ok = -1;
    LOG("[net] stasisfx: %s\n", NSFX.ok > 0 ? "BotW 1.9.0's Stasis look / chains / countdown code found" : "NOT the 1.9.0 code at the Stasis addresses: netstasisfx does nothing");
    return NSFX.ok > 0;
}

// a model the game's per-unit loops can walk (0x710124ca00 / the chains' box read them unchecked)
static bool nsfx_model_ok(uint64_t model) {
    if (!NO_VALID(model)) return false;
    int32_t n = (int32_t)no_rd32(model + 0x38);
    uint64_t arr = no_rd64(model + 0x40);
    if (n < 1 || n > 64 || !NO_VALID(arr)) return false;
    for (int k = 0; k < n; k++) {
        uint64_t p = no_rd64(arr + 8 * (uint64_t)k), u = NO_VALID(p) ? no_rd64(p) : 0;
        if (!NO_VALID(u) || !NO_VALID(no_rd64(u))) return false;  // (the unit and its vtable)
    }
    return true;
}
// the reaction manager's sub (x0 of the chains / burst): 0 = not now. Its +0x38 actor's xlink (+0x568) is read unchecked there
static uint64_t nsfx_sub(void) {
    uint64_t mgr = no_rd64(NSFX_MGR_PP_190);
    if (!NO_VALID(mgr) || !no_rd8(mgr + 0xb0)) return 0;
    uint64_t sub = no_rd64(mgr + 0xa0), f = NO_VALID(sub) ? no_rd64(sub + 0x38) : 0;
    return NO_VALID(f) && NO_VALID(no_rd64(f + 0x568)) ? sub : 0;
}
static bool nsfx_call(uint64_t fn, const uint64_t *x, int nx, float s0, int nv, uint64_t *x0) {
    SwArgs a;
    memset(&a, 0, sizeof a);
    for (int i = 0; i < nx; i++) a.x[i] = x[i];
    a.nx = (uint8_t)nx, a.nv = (uint8_t)nv;
    memcpy(&a.s[0], &s0, 4);
    SwRet r;
    memset(&r, 0, sizeof r);
    bool ok = NOB.api->call(NULL, fn, &a, &r);
    if (x0) *x0 = ok ? r.x0 : 0;
    return ok;
}
// uk_special_effect_A on every unit of a's model (vanilla: start / blink on 0.01, blink off -0.01 (neg), end 0)
static void nsfx_set_a(uint64_t a, float v, bool neg) {
    uint64_t model = no_rd64(a + 0x4e0), x[3] = {no_rd64(NSFX_A_X0_190), model, neg ? 1u : 0u};
    if (nsfx_model_ok(model)) nsfx_call(NSFX_A_190, x, 3, v, 1, NULL);
}
static void nsfx_set_b(uint64_t a, float v) {  // (LAB netstasisfxb: magfx's / PR's 0x700124d220, x0 unused, x1 model)
    uint64_t model = no_rd64(a + 0x4e0), x[2] = {0, model};
    if (nsfx_model_ok(model)) nsfx_call(NSFX_B_190, x, 2, v, 1, NULL);
}
static void nsfx_alpha(bool off) {
    uint64_t x[2] = {no_rd64(NSFX_A_X0_190), off ? 1u : 0u};
    nsfx_call(NSFX_ALPHA_190, x, 2, 0, 0, NULL);
}
static int nsfx_class(uint64_t a) {  // (its tags, the game's own checks; +0x570 / +0x88 read unchecked there)
    uint64_t p = no_rd64(a + 0x570);
    if (!NO_VALID(p) || !NO_VALID(no_rd64(p + 0x88))) return NSFX_CLASS_LONG;
    uint64_t x[1] = {a}, r = 0;
    if (nsfx_call(NSFX_SHORT_190, x, 1, 0, 0, &r) && (r & 1)) return NSFX_CLASS_SHORT;
    if (nsfx_call(NSFX_MIDDLE_190, x, 1, 0, 0, &r) && (r & 1)) return NSFX_CLASS_MIDDLE;
    return NSFX_CLASS_LONG;
}
// the actor's model is either none or one the box read can walk (0x71011f58ac / 0x71011f4bd0 read +0x40 unchecked when set)
static bool nsfx_box_ok(uint64_t a) {
    uint64_t model = no_rd64(a + 0x4e0);
    return !model || nsfx_model_ok(model);
}
// the chains as the rune plays them: handle into s->ch / s->ch_id
static void nsfx_chains(NsfxSlot *s, const float m[12]) {
    uint64_t sub = nsfx_sub();
    if (!sub || !nsfx_box_ok(s->a)) { NSFX.n.chain_fail++; return; }
    uint8_t buf[0x10 + NSFX_REC_LEN], out[0x10];
    memset(buf, 0, 0x10);
    nsfx_rec_fill(buf + 0x10, m, s->a);
    SwArgs a;
    memset(&a, 0, sizeof a);
    a.x[0] = sub, a.x[1] = 0, a.x[2] = 0x10, a.nx = 3, a.x_scratch = 6;
    a.scratch = sizeof buf, a.init = buf, a.init_len = sizeof buf, a.out = out, a.out_len = sizeof out;
    SwRet r;
    uint64_t inst = 0;
    uint32_t id = 0;
    if (NOB.api->call(NULL, NSFX_START_190, &a, &r)) memcpy(&inst, out, 8), memcpy(&id, out + 8, 4);
    if (nmfx_live(inst, id)) s->ch = inst, s->ch_id = id, NSFX.n.chains++;
    else NSFX.n.chain_fail++;
}
static void nsfx_chains_follow(NsfxSlot *s, const float m[12]) {  // (only its place: the game set its size at the start)
    if (!s->ch || !nmfx_live(s->ch, s->ch_id) || !SW_HAS(NOB.api, write)) { s->ch = 0, s->ch_id = 0; return; }
    if (!rd_ok_no(s->ch + NSFX_FX_MTX, 48)) return;
    for (int ax = 0; ax < 3; ax++) NOB.api->write(s->ch + nsfx_fx_t_off(ax), &m[ax * 4 + 3], 4);
}
static void nsfx_burst(uint64_t a, const float m[12]) {
    uint64_t sub = nsfx_sub();
    if (!sub || !nsfx_box_ok(a)) return;
    SwArgs g;
    memset(&g, 0, sizeof g);
    g.x[0] = sub, g.x[1] = a, g.x[2] = 0, g.nx = 3, g.x_scratch = 4, g.nv = 1;  // (s0 0: "BitaLocked_End")
    g.scratch = 48, g.init = m, g.init_len = 48;
    SwRet r;
    if (NOB.api->call(NULL, NSFX_END_190, &g, &r)) NSFX.n.bursts++;
}

static const char *nsfx_name(uint64_t a) { return SW_HAS(NOB.api, actor_name) ? NOB.api->actor_name(a) : "?"; }

// over: look off, chains gone; burst = his Stasis ended (the end burst where it is). call = guest calls allowed now
static void nsfx_end(int k, NsfxSlot *s, bool call, bool burst, uint64_t now, const char *why) {
    if (!s->a) return;
    bool alive = call && no_alive(s->a, s->u, s->id);
    if (alive) {
        nmfx_bits(s->a, NMFX_GLOW_STOP, false);
        nsfx_set_a(s->a, 0, false);
        if (s->b_on) nsfx_set_b(s->a, 0);
    }
    if (call && s->blink) nsfx_alpha(true);  // (the deferred alpha back to its blink-off value)
    if (call && s->ch && nmfx_live(s->ch, s->ch_id)) nmfx_mgr_call(NMFX_KILL_190, &s->ch, &s->ch_id, 0, NULL, 0);
    float m[12];
    bool b = alive && burst && g_net_stasisfx && no_mtx(s->a, m);
    if (b) nsfx_burst(s->a, m);
    NSFX.n.ends++;
    if (g_net_stasisfx_log)
        LOG("[net] stasisfx: slot %d's Stasis on %#x over (%s) after %.1f s (our countdown %.1f s): burst %s\n", k + 1, s->h, why,
            s->start && now > s->start ? (double)(now - s->start) / 1000.0 : 0.0, (double)(s->total * NSFX_FRAME_MS / 1000.0f), b ? "BitaLocked_End" : "none");
    memset(s, 0, sizeof *s);
}

// slot k this frame: h = the HashId he has stopped now (0 = none / key off / not drawn); told = his fresh runes record says so (a
// stop gone from it = his Stasis is over: the end burst; gone because he is far / hidden / stale: no burst). call = nsfx_ok +
// guest calls allowed now
static void nsfx_slot(int k, uint32_t h, bool told, bool call, uint64_t now) {
    NsfxSlot *s = &NSFX.s[k];
    if (!h && !s->a) return;  // (key off and nothing of ours lit: nothing read / called)
    uint64_t a = 0, u = 0;
    uint32_t id = 0;
    if (h) {
        a = nmfx_copy_of(h, &u, &id);
        if (a && !no_alive(a, u, id)) a = 0;
        if (!a && h != s->h) NSFX.n.no_copy++;
    }
    if (s->a && (s->a != a || s->id != id || s->h != h)) nsfx_end(k, s, call, told && h != s->h, now, h == s->h ? "our copy went" : h ? "another object" : "he let go");
    if (!a || !call) return;
    float m[12];
    if (!no_mtx(a, m)) return;
    if (!s->a) {  // ---- it starts here ----
        s->a = a, s->u = u, s->id = id, s->h = h, s->start = now ? now : 1;
        s->cls = nsfx_class(a), s->total = s->prev = nsfx_class_frames(s->cls);
        nmfx_bits(a, NMFX_GLOW_STOP, true);
        nsfx_set_a(a, NSFX_A_ON, false);
        if (g_net_stasisfx_b) nsfx_set_b(a, 1.0f), s->b_on = true;
        nsfx_chains(s, m);
        NSFX.n.starts++;
        if (g_net_stasisfx_log)
            LOG("[net] stasisfx: slot %d stopped %s %#x with Stasis: look on, chains %s, countdown %.0f s (%s)\n", k + 1, nsfx_name(a), h,
                s->ch ? "on (BotW's BitaLocked_Start)" : "not made", (double)(s->total * NSFX_FRAME_MS / 1000.0f),
                s->cls == NSFX_CLASS_SHORT ? "StopTimerShort" : s->cls == NSFX_CLASS_MIDDLE ? "StopTimerMiddle" : "long");
        return;
    }
    // ---- while stopped ----
    nmfx_bits(a, NMFX_GLOW_STOP, true);  // (every frame, as magfx did: only written when not set)
    nsfx_chains_follow(s, m);
    float rem = nsfx_rem(s->total, s->start, now);
    int ev = nsfx_tick(s->total, s->prev, rem, &s->blink);
    if (ev) {
        nsfx_set_a(a, NSFX_A_ON, ev == 2);
        nsfx_alpha(ev == 2);
        if (ev == 1) NSFX.n.blinks++;
    }
    s->prev = rem;
}

static bool nsfx_any(void) {
    for (int k = 0; k <= NET_MAX_PEERS; k++)
        if (NSFX.s[k].a) return true;
    return false;
}
static void nsfx_forget(void) { memset(NSFX.s, 0, sizeof NSFX.s); }  // (a load: the game's actors / effects go with it, no calls)
static void nsfx_unload(bool call) {
    for (int k = 0; k <= NET_MAX_PEERS; k++) nsfx_end(k, &NSFX.s[k], call && NSFX.ok > 0, false, 0, "this DLL copy goes");
}
static void nsfx_diag(void) {
    if (!g_net_stasisfx && !g_net_stasisfx_self && !NSFX.n.starts) return;
    LOG("[net] stasisfx: netstasisfx %d (%s): started %u (chains %u, not made %u), blinks %u, over %u (bursts %u), his object not loaded here %u\n",
        g_net_stasisfx, NSFX.ok > 0 ? "1.9.0 code" : NSFX.ok < 0 ? "NOT 1.9.0 code: off" : "not looked yet", NSFX.n.starts, NSFX.n.chains,
        NSFX.n.chain_fail, NSFX.n.blinks, NSFX.n.ends, NSFX.n.bursts, NSFX.n.no_copy);
    for (int k = 0; k <= NET_MAX_PEERS; k++)
        if (NSFX.s[k].a)
            LOG("[net] stasisfx:   slot %d%s: %#x stopped, chains %s, blink %d\n", k + 1, k == NET_MAX_PEERS ? " (netstasisfxself)" : "", NSFX.s[k].h,
                NSFX.s[k].ch ? "on" : "off", NSFX.s[k].blink);
}
static bool nsfx_live_set(const char *key, int v) {
    if (NO_KEYIS(key, "netstasisfx")) {
        if (g_net_stasisfx == (v != 0)) return true;
        g_net_stasisfx = v != 0;
        LOG("[net] stasisfx: netstasisfx %d (%s)\n", g_net_stasisfx, g_net_stasisfx ? "an object a friend stopped with Stasis gets BotW's Stasis look, chains, countdown blinks and end burst here (needs netrunes)"
                                                                                 : "off: a friend's Stasis object looks as before");
    } else if (NO_KEYIS(key, "netstasisfxself")) {
        if (g_net_stasisfx_self == (uint32_t)v) return true;
        g_net_stasisfx_self = (uint32_t)v;
        LOG("[net] stasisfx: netstasisfxself %#x (LAB: %s)\n", g_net_stasisfx_self, g_net_stasisfx_self ? "our copy of that object gets the friend Stasis look (with netstasisfx 1)" : "off");
    } else if (NO_KEYIS(key, "netstasisfxb")) {
        if (g_net_stasisfx_b == (v != 0)) return true;
        g_net_stasisfx_b = v != 0;
        LOG("[net] stasisfx: netstasisfxb %d (LAB: %s)\n", g_net_stasisfx_b, g_net_stasisfx_b ? "+ uk_special_effect_B 1 at the next start (PR #294's glow, GUESS)" : "A only (the rune's own)");
    } else if (NO_KEYIS(key, "netstasisfxlog")) {
        if (g_net_stasisfx_log == (v != 0)) return true;
        g_net_stasisfx_log = v != 0;
        LOG("[net] stasisfx log %d\n", g_net_stasisfx_log);
    } else return false;
    return true;
}
