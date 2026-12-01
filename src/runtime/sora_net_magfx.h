// sora_net_magfx.h (s292 magfx): see a friend's Magnesis. User: "you should be able to see the magnesis visual effects".
// Live "set netmagfx 0|1" (default 0 until its lab): while a friend holds an object with Magnesis (his netobjs HELD records,
// netmaghold: every 20 Hz sample while held), BotW's own Magnesis beam "MagneConnect" goes from his Slate hand to our copy
// of the object (+ the two beam globals BotW's own callback writes; without them the beam does not show). netmagfxglow (default 0)
// adds actor+0x710 bit 2 (GUESS, see there). Lab keys: netmagfxself, netmagfxref. Live "set netstasisfx 0|1" (default 0):
// an object a friend stopped with Stasis (his NET_RUNES NRF_STOP, netrunes) gets BotW's Stasis look here: s311 stasisfx,
// sora_net_stasisfx.h (look, chains, countdown blinks, end burst).
// "set netmagfxlog 1" = a line per beam on / off. Nothing is sent: the HELD records / runes packets are the s289-s292 ones
// (no NET_VERSION / NET_UDP_VERSION change). Both keys 0 = nothing read, called or written (as before).
// How (BotW 1.9.0, sora_net_magfx_core.h): the game's own three tiny functions of its Magnesis manager, called on a fake
// manager of ours in the call's scratch (emit 0x7000d40b4c, place 0x7000d40bb8, kill 0x7000d40c60), and its highlight
// setters 0x700152a08c / 0x700152a0b4. Each address is used only when its first 4 code words are the 1.9.0 ones.
// Included at the end of sora_net_objs.h (NOB, no_*, NET, peer_sample); nmfx_frame from net_objs_frame, nmfx_heard from its
// receive loop, nmfx_unload from sora_mod_unload (a beam never outlives this DLL copy).
#pragma once
#include "sora_net_magfx_core.h"

static int g_net_magfx = 1, g_net_stasisfx, g_net_magfx_log;  // live netmagfx / netstasisfx / netmagfxlog (netmagfx default 1 since s294 u2lab PASS, others 0)
// LAB ONLY: live "set netmagfxself <HashId in decimal>" (default 0): the same beam + highlight from OUR Link's hand to our copy of that
// map object (netobjs must know it: near + watched), no friend needed: proves the game calls on one screen. Never in a player's file.
static uint32_t g_net_magfx_self;
// LAB: live "set netmagfxref 0|1|2": the beam matrix's reference axis (the game's is its glove's z axis, not known for a friend):
// 0 = world up (default: the lab's own game beam, s292mfx, had col 1 = 0.02 0.99 0.10 = up), 1 = his facing, 2 = world down
static int g_net_magfx_ref;
// live "set netmagfxglow 0|1" (default 0): also set actor+0x710 bit 2 on our copy of his held object. GUESS / NOT the held look: the lab
// (s292mfx) saw the game CLEAR that bit on the object it holds (drawn 0x7007 -> 0x7005) and paint it yellow by another way (not found),
// so bit 2 is the rune's aim highlight; kept as a key for a later picture check only.
static int g_net_magfx_glow;
static void nmfx_ref(float yaw, bool have_yaw, float out[3]) {
    out[0] = 0, out[1] = g_net_magfx_ref == 2 ? -1.0f : 1.0f, out[2] = 0;
    if (g_net_magfx_ref == 1 && have_yaw) out[0] = sinf(yaw), out[1] = 0, out[2] = cosf(yaw);
}
#define NMFX_SELF NET_MAX_PEERS  // (the beam slot of netmagfxself)
#ifndef NMFX_TO_U
#define NMFX_TO_U 0.01f  // (KH cm -> BotW units; sora.c defines it as 0.01 * g_k before sora_net.h; tests: g_k 1)
#endif

#define NMFX_EMIT_190 0x7000d40b4cull
#define NMFX_PLACE_190 0x7000d40bb8ull
#define NMFX_KILL_190 0x7000d40c60ull
#define NMFX_GLOW_ON_190 0x700152a08cull
#define NMFX_GLOW_OFF_190 0x700152a0b4ull
#define NMFX_ENV_PP_190 0x7001e58720ull  // (the callback 0x71005e89cc also writes the beam's dir + the glove's up into *(it) + 0x192cc .. 0x192e0
                                        //  every frame: GUESS the beam's shader reads them; ours writes them while OUR Magnesis has no beam)
#define NMFX_ENV_OFF 0x192ccull
#define NMFX_MAG_MGR_PP_190 0x7001e15f18ull  // (the Magnesis manager g: our own beam handle at g+0x48 / +0x50)
#define NMFX_SYS_GOT_190 0x7001d66ab8ull  // (= sora_sites' contact_fx_mgr_ptr row: the emit's system actor is *(*it + 0x30))
static const struct { uint64_t a; uint32_t w[4]; } NMFX_CODE[5] = {
    {NMFX_EMIT_190, {0xd100c3ffu, 0xa9017bfdu, 0xf90013f3u, 0x910043fdu}},
    {NMFX_PLACE_190, {0xf9402408u, 0xb4000508u, 0xb9402109u, 0xb940500au}},
    {NMFX_KILL_190, {0xaa0003e8u, 0xf8448c09u, 0xb40000a9u, 0xb9402129u}},
    {NMFX_GLOW_ON_190, {0xb9471008u, 0x6a01011fu, 0x54000040u, 0xd65f03c0u}},
    {NMFX_GLOW_OFF_190, {0xb9471008u, 0x6a01011fu, 0x540000c0u, 0x0a210108u}},
};

typedef struct { uint64_t a, u; uint32_t id, h; } NmfxGlow;  // an object of ours we lit (0 = none)
static struct {
    int ok;  // 0 = not looked yet, 1 = 1.9.0 code found, -1 = not this game (both keys do nothing)
    NmfxHeld held[NET_MAX_PEERS];
    struct { uint64_t inst; uint32_t id; uint64_t retry_at; NmfxGlow glow; float len; } b[NET_MAX_PEERS + 1];
    struct { uint32_t heard, emits, emit_fail, frames, kills, lost, glows; } n;
} NMFX;

static bool nmfx_ok(void) {
    if (NMFX.ok) return NMFX.ok > 0;
    if (!NOB.api || !SW_HAS(NOB.api, call) || !NOB.ss || NOB.ss->pause_state != 0x7001e1611cull) return false;  // (not bound yet / not 1.9.0)
    NMFX.ok = 1;
    for (int i = 0; i < 5; i++)
        for (int w = 0; w < 4; w++)
            if (no_rd32(NMFX_CODE[i].a + 4 * w) != NMFX_CODE[i].w[w]) NMFX.ok = -1;
    LOG("[net] magfx: %s\n", NMFX.ok > 0 ? "BotW 1.9.0's Magnesis beam / highlight code found" : "NOT the 1.9.0 code at the Magnesis beam addresses: netmagfx / netstasisfx do nothing");
    return NMFX.ok > 0;
}
static bool nmfx_can(void) { return NOB.api && NOB.api->in_frame() && nmfx_ok(); }
static bool nmfx_live(uint64_t inst, uint32_t id) { return inst && rd_ok_no(inst + 0x20, 4) && no_rd32(inst + 0x20) == id; }
// one of the three manager functions on our fake manager (scratch): emit -> *inst / *id; place: m + len; kill
static bool nmfx_mgr_call(uint64_t fn, uint64_t *inst, uint32_t *id, float strain, const float *m, float len) {
    uint8_t buf[NMFX_SCRATCH], out[0x58];
    nmfx_mgr_fill(buf, *inst, *id, strain, m);
    SwArgs a;
    memset(&a, 0, sizeof a);
    a.x[0] = 0, a.nx = 1, a.x_scratch = 1, a.scratch = NMFX_SCRATCH, a.init = buf, a.init_len = NMFX_SCRATCH;
    if (m) a.x[1] = NMFX_MGR_LEN, a.nx = 2, a.x_scratch |= 2, memcpy(&a.s[0], &len, 4), a.nv = 1;
    if (fn == NMFX_EMIT_190) a.out = out, a.out_len = sizeof out;
    SwRet r;
    if (!NOB.api->call(NULL, fn, &a, &r)) return false;
    if (fn == NMFX_EMIT_190) memcpy(inst, out + 0x48, 8), memcpy(id, out + 0x50, 4);
    return true;
}
static bool nmfx_sys_actor_ok(void) {  // (the emit reads *(*(*GOT) + 0x30) itself, unchecked: looked at first)
    uint64_t gp = no_rd64(NMFX_SYS_GOT_190), mgr = NO_VALID(gp) ? no_rd64(gp) : 0;
    return NO_VALID(mgr) && NO_VALID(no_rd64(mgr + 0x30));
}
// the game's beam globals: dir (beam, unit) at +0x192cc, up (the glove's up, unit) at +0x192d8; not while our own Magnesis beam is up
static void nmfx_env(const float *m) {
    uint64_t g = no_rd64(NMFX_MAG_MGR_PP_190), own = NO_VALID(g) ? no_rd64(g + 0x48) : 0;
    if (own && nmfx_live(own, no_rd32(g + 0x50))) return;
    uint64_t e = no_rd64(NMFX_ENV_PP_190);
    if (!NO_VALID(e) || !rd_ok_no(e + NMFX_ENV_OFF, 24) || !SW_HAS(NOB.api, write)) return;
    // (col 2 = the beam; the glove's y axis: the lab's own beam (s292mfx) had it = the aim, within ~0.03 of the beam: the beam's dir again.
    // (0, 1, 0) there drew the arc up into the sky)
    float v[6] = {m[2], m[6], m[10], m[2], m[6], m[10]};
    NOB.api->write(e + NMFX_ENV_OFF, v, sizeof v);
}
static void nmfx_bits(uint64_t actor, uint32_t bits, bool on) {
    SwArgs a;
    memset(&a, 0, sizeof a);
    a.x[0] = actor, a.x[1] = bits, a.nx = 2;
    SwRet r;
    NOB.api->call(NULL, on ? NMFX_GLOW_ON_190 : NMFX_GLOW_OFF_190, &a, &r);
}
// light (bits) on actor a of ours, the one lit before (another / gone) goes dark. a 0 = only dark. call = guest calls allowed now
static void nmfx_glow(NmfxGlow *g, uint64_t a, uint64_t u, uint32_t id, uint32_t h, uint32_t bits, bool call) {
    if (g->a && (g->a != a || g->id != id)) {
        if (call && no_alive(g->a, g->u, g->id)) nmfx_bits(g->a, bits, false);
        memset(g, 0, sizeof *g);
    }
    if (!a || !call) return;
    if (!g->a) {
        g->a = a, g->u = u, g->id = id, g->h = h;
        NMFX.n.glows++;
    }
    nmfx_bits(a, bits, true);  // (every frame: 0x710152a08c only writes when the bit is not set: our own Magnesis part may clear it)
}
static void nmfx_beam_off(int k, bool call, const char *why) {
    if (NMFX.b[k].inst) {
        if (call && nmfx_live(NMFX.b[k].inst, NMFX.b[k].id)) nmfx_mgr_call(NMFX_KILL_190, &NMFX.b[k].inst, &NMFX.b[k].id, 0, NULL, 0), NMFX.n.kills++;
        if (g_net_magfx_log) LOG("[net] magfx: slot %d's beam off (%s)\n", k + 1, why);
    }
    NMFX.b[k].inst = 0, NMFX.b[k].id = 0;
}

// (netobjs' receive loop, a kind-1 record of slot k's that we follow) HELD = he holds it with Magnesis now
static void nmfx_heard(int k, uint32_t h, uint8_t flags, const NoTrk *t, uint64_t now) {
    if (!g_net_magfx || k < 0 || k >= NET_MAX_PEERS || !(flags & NORF_HELD) || !t) return;
    if (NMFX.held[k].h != h && g_net_magfx_log) LOG("[net] magfx: slot %d holds %s %#x with Magnesis\n", k + 1, t->name, h);
    nmfx_heard_core(&NMFX.held[k], h, t->actor, t->unit, t->id, now);
    NMFX.n.heard++;
}

// our copy of a map object by HashId (the known / watched lists), 0 = not loaded here
static uint64_t nmfx_copy_of(uint32_t h, uint64_t *u, uint32_t *id) {
    for (int i = 0; i < NO_TRK_N; i++)
        if (NOB.tk[i].h == h && NOB.tk[i].actor) { *u = NOB.tk[i].unit, *id = NOB.tk[i].id; return NOB.tk[i].actor; }
    for (int i = 0; i < NOB.nkn; i++)
        if (NOB.kn[i].h == h) { *u = NOB.kn[i].unit, *id = NOB.kn[i].id; return NOB.kn[i].actor; }
    return 0;
}

#include "sora_net_stasisfx.h"  // (s311 stasisfx: a friend's Stasis look / chains / countdown / end burst; needs the helpers above)

// slot k's beam this frame: on (m / len placed, actor a lit) or off (why)
static void nmfx_draw(int k, bool mag, const float *m, float len, const float *feet, const float *obj, uint64_t a, uint64_t u, uint32_t id,
                      uint32_t h, const char *why, uint64_t now) {
    if (mag) {
        if (!nmfx_live(NMFX.b[k].inst, NMFX.b[k].id)) {
            if (NMFX.b[k].inst) NMFX.n.lost++, NMFX.b[k].inst = 0, NMFX.b[k].id = 0;  // (the game ended it: emitted again)
            if (now >= NMFX.b[k].retry_at && nmfx_sys_actor_ok()) {
                NMFX.b[k].retry_at = now + NMFX_EMIT_RETRY_MS;
                uint64_t inst = 0;
                uint32_t fid = 0;
                if (nmfx_mgr_call(NMFX_EMIT_190, &inst, &fid, 0, NULL, 0) && nmfx_live(inst, fid)) {
                    NMFX.b[k].inst = inst, NMFX.b[k].id = fid, NMFX.n.emits++;
                    if (g_net_magfx_log) LOG("[net] magfx: slot %d's beam on (BotW's MagneConnect %#llx, %.1f m to %#x)\n", k + 1, (unsigned long long)inst, len, h);
                } else NMFX.n.emit_fail++;
            }
        }
        if (NMFX.b[k].inst) {
            nmfx_mgr_call(NMFX_PLACE_190, &NMFX.b[k].inst, &NMFX.b[k].id, nmfx_strain(feet, obj), m, len);
            nmfx_env(m);
            NMFX.b[k].len = len, NMFX.n.frames++;
        }
        nmfx_glow(&NMFX.b[k].glow, g_net_magfx_glow ? a : 0, u, id, h, NMFX_GLOW_MAG, true);  // (0: a lit one goes dark)
    } else {
        nmfx_beam_off(k, true, why);
        nmfx_glow(&NMFX.b[k].glow, 0, 0, 0, 0, NMFX_GLOW_MAG, true);
    }
}

// every mod frame (net_objs_frame, before its early returns): ok = driven, not loading
static void nmfx_frame(bool ok, const float link_pos[3], uint64_t now) {
    bool any = false;
    for (int k = 0; k <= NMFX_SELF; k++) any |= NMFX.b[k].inst || NMFX.b[k].glow.a;
    any |= nsfx_any();
    if (!g_net_magfx && !g_net_stasisfx && !g_net_magfx_self && !any) return;
    no_bind();
    bool call = nmfx_can();          // (guest calls: inside linkpos_frame, 1.9.0 code)
    bool go = call && ok && link_pos && NET.on && NOB.room && !NET.loading;
    if (!call || NET.loading) {     // (no calls now: a load takes the game's effects / actors with it; ours are forgotten)
        for (int k = 0; k <= NMFX_SELF && any; k++) {
            if (NMFX.b[k].inst) NMFX.n.lost++;
            NMFX.b[k].inst = 0, NMFX.b[k].id = 0;
            memset(&NMFX.b[k].glow, 0, sizeof NMFX.b[k].glow);
        }
        nsfx_forget();
        return;
    }
    bool scall = (g_net_stasisfx || nsfx_any()) && nsfx_ok();  // (s311 stasisfx: its own code check; off + nothing lit = not looked)
    for (int k = 0; k < NET_MAX_PEERS; k++) {
        const NetPeerSlot *sl = &NET.slot[k];
        PeerPose q = {0};
        bool him = go && sl->used && !sl->hidden && sl->p.st == PEER_LIVE;
        if (him) q = peer_sample(&sl->p, now), him = q.valid && nmfx_fin3(q.feet);
        if (him) {
            float dx = q.feet[0] - link_pos[0], dy = q.feet[1] - link_pos[1], dz = q.feet[2] - link_pos[2];
            him = dx * dx + dy * dy + dz * dz <= NMFX_FAR_M * NMFX_FAR_M;
        }
        // ---- Magnesis: the beam + the highlight ----
        NmfxHeld *H = &NMFX.held[k];
        bool mag = him && g_net_magfx && nmfx_holds(H, now) && no_alive(H->actor, H->unit, H->id) && H->h != no_mag_h;
        float m[12], len = 0, obj[3] = {0, 0, 0};
        if (mag) {
            float om[12];
            mag = no_mtx(H->actor, om);
            if (mag) {
                obj[0] = om[3], obj[1] = om[7], obj[2] = om[11];
                float hand[3], ref[3];
                nmfx_ref(q.yaw, true, ref);
                nmfx_hand(q.feet, q.yaw, q.bones_ok ? q.bones.j[NMFX_WRIST_R] : NULL, NMFX_TO_U, hand);
                mag = nmfx_beam_mtx(hand, obj, ref, m, &len);
            }
        }
        nmfx_draw(k, mag, m, len, q.feet, obj, H->actor, H->unit, H->id, H->h, !g_net_magfx ? "netmagfx 0" : !him ? "not drawn / far / no room" : "let go", now);
        // ---- Stasis: his stopped object's look (s311 stasisfx) ----
        const NetRunes *r = him && g_net_stasisfx ? net_runes_of(k, now) : NULL;
        nsfx_slot(k, r && (r->flags & NRF_STOP) ? r->stop.hashid : 0, r != NULL, scall, now);
    }
    nsfx_slot(NMFX_SELF, g_net_stasisfx && ok ? g_net_stasisfx_self : 0, true, scall, now);  // (LAB netstasisfxself)
    // ---- LAB netmagfxself: our own Link -> our copy of that object ----
    {
        uint64_t a = 0, u = 0;
        uint32_t id = 0;
        float m[12], len = 0, obj[3] = {0, 0, 0}, om[12];
        bool mag = g_net_magfx_self && ok && link_pos && (a = nmfx_copy_of(g_net_magfx_self, &u, &id)) && no_alive(a, u, id) && no_mtx(a, om);
        if (mag) {
            float hand[3] = {link_pos[0], link_pos[1] + NMFX_HAND_UP, link_pos[2]};
            obj[0] = om[3], obj[1] = om[7], obj[2] = om[11];
            float ref[3];
            nmfx_ref(0, false, ref);
            mag = nmfx_beam_mtx(hand, obj, ref, m, &len);
        }
        nmfx_draw(NMFX_SELF, mag, m, len, link_pos, obj, a, u, id, g_net_magfx_self, g_net_magfx_self ? "netmagfxself: object not here / too near / far" : "netmagfxself 0", now);
    }
}

// sora_mod_unload (inside linkpos_frame): no beam / highlight of ours outlives this DLL copy
static void nmfx_unload(void) {
    bool call = NOB.api && NOB.api->in_frame() && NMFX.ok > 0;
    for (int k = 0; k <= NMFX_SELF; k++) {
        nmfx_beam_off(k, call, "this DLL copy goes");
        nmfx_glow(&NMFX.b[k].glow, 0, 0, 0, 0, NMFX_GLOW_MAG, call);
    }
    nsfx_unload(call);
}

static void nmfx_diag(void) {
    nsfx_diag();  // (s311 stasisfx)
    if (!g_net_magfx && !g_net_magfx_self && !NMFX.n.heard) return;
    LOG("[net] magfx: netmagfx %d (%s): HELD records heard %u; beams emitted %u (failed %u), placed %u frames, killed %u, "
        "ended by the game %u; objects lit %u (Magnesis)\n", g_net_magfx,
        NMFX.ok > 0 ? "1.9.0 code" : NMFX.ok < 0 ? "NOT 1.9.0 code: off" : "not looked yet", NMFX.n.heard, NMFX.n.emits, NMFX.n.emit_fail,
        NMFX.n.frames, NMFX.n.kills, NMFX.n.lost, NMFX.n.glows);
    for (int k = 0; k <= NMFX_SELF; k++)
        if (NMFX.b[k].inst || NMFX.b[k].glow.a)
            LOG("[net] magfx:   slot %d%s: beam %s (%.1f m), lit %#x\n", k + 1, k == NMFX_SELF ? " (netmagfxself)" : "", NMFX.b[k].inst ? "on" : "off", NMFX.b[k].len,
                NMFX.b[k].glow.h);
    {
        uint64_t g = no_rd64(NMFX_MAG_MGR_PP_190), i = NO_VALID(g) ? no_rd64(g + 0x48) : 0, e = no_rd64(NMFX_ENV_PP_190);
        if (nmfx_live(i, no_rd32(g + 0x50)) && rd_ok_no(i + 0xc0, 0x60)) {
            float f[12], ev[6] = {0}, l;
            for (int j = 0; j < 12; j++) { uint32_t w = no_rd32(i + 0xc0 + 4 * j); memcpy(&f[j], &w, 4); }
            for (int j = 0; j < 6 && NO_VALID(e); j++) { uint32_t w = no_rd32(e + NMFX_ENV_OFF + 4 * j); memcpy(&ev[j], &w, 4); }
            uint32_t w = no_rd32(i + 0x110); memcpy(&l, &w, 4);
            LOG("[net] magfx:   OUR Magnesis beam %#llx (the game's): col0 %.2f %.2f %.2f, col1 %.2f %.2f %.2f, col2 %.2f %.2f %.2f, at %.2f %.2f %.2f, "
                "len %.2f; globals dir %.2f %.2f %.2f up %.2f %.2f %.2f\n", (unsigned long long)i, f[0], f[4], f[8], f[1], f[5], f[9], f[2], f[6], f[10],
                f[3], f[7], f[11], l, ev[0], ev[1], ev[2], ev[3], ev[4], ev[5]);
        }
    }
    for (int k = 0; k <= NMFX_SELF; k++) {
        uint64_t i = NMFX.b[k].inst;
        if (!nmfx_live(i, NMFX.b[k].id) || !rd_ok_no(i + 0xa8, 0xf0)) continue;
        float f[12], sc[3], l, one, st = -1;
        for (int j = 0; j < 12; j++) { uint32_t w = no_rd32(i + 0xc0 + 4 * j); memcpy(&f[j], &w, 4); }
        for (int j = 0; j < 3; j++) { uint32_t w = no_rd32(i + 0xb4 + 4 * j); memcpy(&sc[j], &w, 4); }
        uint32_t w = no_rd32(i + 0x110); memcpy(&l, &w, 4);
        w = no_rd32(i + 0x10c); memcpy(&one, &w, 4);
        uint64_t p = no_rd64(i + 0x190);
        if (NO_VALID(p)) { w = no_rd32(p + 0x18); memcpy(&st, &w, 4); }
        LOG("[net] magfx:   slot %d's effect %#llx: flags +0x180 %#x, at %.2f %.2f %.2f, dir %.2f %.2f %.2f, scale %.2f %.2f %.2f, +0x110 %.2f, +0x10c %.2f, strain %.2f\n",
            k + 1, (unsigned long long)i, no_rd32(i + 0x180), f[3], f[7], f[11], f[2], f[6], f[10], sc[0], sc[1], sc[2], l, one, st);
    }
}

static bool nmfx_live_set(const char *key, int v) {
    if (NO_KEYIS(key, "netmagfx")) {
        if (g_net_magfx == (v != 0)) return true;
        g_net_magfx = v != 0;
        if (!g_net_magfx) memset(NMFX.held, 0, sizeof NMFX.held);  // (its beams / highlights go at the next frame)
        LOG("[net] magfx: netmagfx %d (%s)\n", g_net_magfx, g_net_magfx ? "a friend's Magnesis: BotW's beam from his hand to the object he holds (netmagfxglow: + a highlight bit)"
                                                                     : "off: no beam / highlight for a friend's Magnesis (as before)");
    } else if (nsfx_live_set(key, v)) {  // (s311 stasisfx: netstasisfx / netstasisfxself / netstasisfxb / netstasisfxlog)
    } else if (NO_KEYIS(key, "netmagfxself")) {
        if (g_net_magfx_self == (uint32_t)v) return true;
        g_net_magfx_self = (uint32_t)v;
        LOG("[net] magfx: netmagfxself %#x (LAB: %s)\n", g_net_magfx_self, g_net_magfx_self ? "BotW's Magnesis beam from our Link to our copy of that object + its highlight" : "off");
    } else if (NO_KEYIS(key, "netmagfxglow")) {
        if (g_net_magfx_glow == (v != 0)) return true;
        g_net_magfx_glow = v != 0;
        LOG("[net] magfx: netmagfxglow %d (%s)\n", g_net_magfx_glow, g_net_magfx_glow ? "GUESS: the rune's aim highlight bit on a friend's held object too" : "no highlight bit (the beam only)");
    } else if (NO_KEYIS(key, "netmagfxref")) {
        if (g_net_magfx_ref == v) return true;
        g_net_magfx_ref = v < 0 || v > 2 ? 0 : v;
        LOG("[net] magfx: netmagfxref %d (LAB: the beam's reference axis = %s)\n", g_net_magfx_ref,
            g_net_magfx_ref == 1 ? "the friend's facing" : g_net_magfx_ref == 2 ? "world down" : "world up");
    } else if (NO_KEYIS(key, "netmagfxlog")) {
        if (g_net_magfx_log == (v != 0)) return true;
        g_net_magfx_log = v != 0;
        LOG("[net] magfx log %d\n", g_net_magfx_log);
    } else return false;
    return true;
}
