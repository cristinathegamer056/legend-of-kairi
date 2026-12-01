// sora_net_magfake.h (s311 magcarry): "magfake", a LAB-ONLY stand-in for our Magnesis grab (why + the pure part:
// sora_net_magfake_core.h, host test runtime/test/magfake_test.c). Included at the end of sora_net_objs.h (NOB, no_*).
//   set magfake 0|1 (default 0)   1 = the lines below work. 0 = no_our_mag reads BotW's rune only (as before), the lines are
//                                 ignored with one log line each, a hold still on is let go.
//   mag grab <hashid hex> | mag grab near [<actor name>]   (near: the nearest bodied one of that name, default Obj_BreakBoxIron,
//                                 within NMF_REACH_M of our Link) -> our Magnesis "holds" it (no_our_mag returns it)
//   mag move <dx> <dy> <dz> [ms] | mag to <x> <y> <z> [ms]   carry it along a straight line (ms 0 = NMF_SPEED_MPS); it is driven
//                                 every frame through its body (objs_body_to), also when still: it hangs where the line ends
//   mag drop                      let go (it falls with what speed it has: stop first, a move's end is a stop)
//   mag diag                      one line
// Lines: "[magfake] ..." always (lab only); EV lines (evlog 1): magfake.grab / magfake.at / magfake.drop.
#pragma once
#include "sora_net_magfake_core.h"

static int g_mag_fake;  // live "set magfake 0|1" (s311 magcarry, default 0: lab only)
static struct {
    NmfHold s;
    NmfCmd pend;
    bool pend_grab;
    char name[NMF_NAME];
    uint32_t grabs, drops, refused;
} NMF;

static uint64_t nmf_our(uint32_t *hid) {
    if (!g_mag_fake || !NMF.s.on) return 0;  // (key 0: nothing read)
    if (!no_alive(NMF.s.actor, NMF.s.unit, NMF.s.id)) return 0;
    if (hid) *hid = NMF.s.h;
    return NMF.s.actor;
}
static void nmf_drop(const char *why) {
    if (!NMF.s.on) return;
    float m[12], p[3] = {NAN, NAN, NAN};
    if (no_alive(NMF.s.actor, NMF.s.unit, NMF.s.id) && no_mtx(NMF.s.actor, m)) p[0] = m[3], p[1] = m[7], p[2] = m[11];
    LOG("[magfake] let go of %s %#x at %.2f %.2f %.2f (%s) after %u frames, %u driven through its body\n", NMF.name, NMF.s.h,
        (double)p[0], (double)p[1], (double)p[2], why, NMF.s.frames, NMF.s.driven);
    EV_LOG("magfake.drop", "h=%08x pos=%.2f,%.2f,%.2f frames=%u driven=%u", NMF.s.h, (double)p[0], (double)p[1], (double)p[2], NMF.s.frames, NMF.s.driven);
    memset(&NMF.s, 0, sizeof NMF.s), NMF.drops++;
}
// the grab, in the frame (the actors' walk): by HashId, or the nearest bodied one of a name within reach of L
static void nmf_grab(const float L[3], uint64_t now) {
    const NmfCmd *c = &NMF.pend;
    uint64_t la = no_link_actor();
    int n = la ? no_all_actors(no_rd64(la + 0x68), g_no_act, NO_MAX_ACTORS) : 0;
    uint64_t best = 0;
    float bd = NMF_REACH_M, bm[12];
    for (int i = 0; i < n; i++) {
        uint64_t a = g_no_act[i];
        if (a == la || no_rd8(a + 0x64) == 3 || !no_has_body(a)) continue;
        if (c->h && no_hid(a) != c->h) continue;
        if (!c->h) {
            const char *an = NOB.api->actor_name(a);
            if (!an || strcmp(an, c->name)) continue;
        }
        float m[12];
        if (!no_mtx(a, m)) continue;
        float d = no_d3(L, (float[3]){m[3], m[7], m[11]});
        if (!(d <= bd)) continue;
        best = a, bd = d, memcpy(bm, m, sizeof bm);
        if (c->h) break;
    }
    uint32_t h = best ? no_hid(best) : 0;
    if (!best || !h) {
        NMF.refused++;
        LOG("[magfake] grab %s%s: none found within %.0f m of our Link (%d actors looked at)\n", c->h ? "hashid " : "near ",
            c->h ? "" : c->name, (double)NMF_REACH_M, n);
        if (c->h) LOG("[magfake]   (hashid %#x)\n", c->h);
        return;
    }
    if (NMF.s.on) nmf_drop("a new grab");
    nmf_begin(&NMF.s, h, best, no_rd64(best + 0x68), no_rd32(best + 0x60), bm, now);
    const char *nm = NOB.api->actor_name(best);
    snprintf(NMF.name, sizeof NMF.name, "%s", nm && nm[0] ? nm : "?");
    NMF.grabs++;
    LOG("[magfake] grab %s %#x at %.2f %.2f %.2f (%.1f m from our Link): our Magnesis reads it as held now (lab stand-in, no rune)\n",
        NMF.name, h, (double)bm[3], (double)bm[7], (double)bm[11], (double)bd);
    EV_LOG("magfake.grab", "h=%08x name=%s pos=%.2f,%.2f,%.2f d=%.1f", h, NMF.name, (double)bm[3], (double)bm[7], (double)bm[11], (double)bd);
}
// every driven frame in a room (net_objs_frame, inside linkpos_frame: the calls need it)
static void nmf_frame(const float L[3], uint64_t now) {
    if (!g_mag_fake) { if (NMF.s.on) nmf_drop("magfake 0"); NMF.pend_grab = false; return; }
    if (NMF.pend_grab) NMF.pend_grab = false, nmf_grab(L, now);
    if (!NMF.s.on) return;
    if (!no_alive(NMF.s.actor, NMF.s.unit, NMF.s.id)) { nmf_drop("it went"); return; }
    if (nmf_expired(&NMF.s, now)) { nmf_drop("held 3 min: let go"); return; }
    NMF.s.frames++;
    float m[12];
    nmf_target(&NMF.s, now, m);
    if (no_wake(NMF.s.actor, "magfake")) {
        uint64_t u = no_rd64(NMF.s.actor + 0x68);
        if (NO_VALID(u) && no_rd64(u + 0x48) == NMF.s.actor && no_rd32(NMF.s.actor + 0x60) == NMF.s.id) NMF.s.unit = u;
        uint64_t body = no_rd64(NMF.s.actor + 0x190);
        if (body && no_has_body(NMF.s.actor) && no_body_to(body, m, false)) NMF.s.driven++;
    }
    if (nmf_arrived(&NMF.s, now)) {
        float c[12], p[3] = {NAN, NAN, NAN};
        if (no_mtx(NMF.s.actor, c)) p[0] = c[3], p[1] = c[7], p[2] = c[11];
        LOG("[magfake] %#x at %.2f %.2f %.2f: the line's end %.2f %.2f %.2f, %.2f m off\n", NMF.s.h, (double)p[0], (double)p[1], (double)p[2],
            (double)NMF.s.to[0], (double)NMF.s.to[1], (double)NMF.s.to[2], (double)nmf_d3(p, NMF.s.to));
        EV_LOG("magfake.at", "h=%08x pos=%.2f,%.2f,%.2f off=%.2f", NMF.s.h, (double)p[0], (double)p[1], (double)p[2], (double)nmf_d3(p, NMF.s.to));
    }
}
// "mag ..." lines (sora_net.h net_live_line) -> true = one of ours
static bool nmf_live_line(const char *ln) {
    if (strncmp(ln, "mag ", 4)) return false;
    NmfCmd c;
    int op = nmf_parse(ln, &c);
    if (!g_mag_fake) { LOG("[magfake] magfake 0: \"%.60s\" ignored (lab only: set magfake 1)\n", ln); return true; }
    if (op == NMF_BAD) {
        LOG("[magfake] bad line \"%.60s\" (mag grab <hashid>|near [name], mag move dx dy dz [ms], mag to x y z [ms], mag drop, mag diag)\n", ln);
        return true;
    }
    uint64_t now = GetTickCount64();
    if (op == NMF_GRAB) NMF.pend = c, NMF.pend_grab = true;  // (the walk runs in the frame)
    else if (op == NMF_DROP) {
        if (NMF.s.on) nmf_drop("mag drop");
        else LOG("[magfake] mag drop: nothing held\n");
    } else if (op == NMF_DIAG) {
        float p[3];
        nmf_point(&NMF.s, now, p);
        LOG("[magfake] magfake %d: %s %s %#x, line point %.2f %.2f %.2f%s, %u frames, %u driven; grabs %u, drops %u, refused %u\n", g_mag_fake,
            NMF.s.on ? "holds" : "holds nothing", NMF.s.on ? NMF.name : "", NMF.s.h, (double)p[0], (double)p[1], (double)p[2],
            NMF.s.moving ? " (moving)" : "", NMF.s.frames, NMF.s.driven, NMF.grabs, NMF.drops, NMF.refused);
    } else if (!NMF.s.on) LOG("[magfake] \"%.60s\": nothing held (mag grab first)\n", ln);
    else if (!nmf_move(&NMF.s, &c, NOB.our_at ? NOB.our_feet : NULL, now)) {
        NMF.refused++;
        LOG("[magfake] \"%.60s\" refused: the end is over %.0f m from our Link\n", ln, (double)NMF_REACH_M);
    } else
        LOG("[magfake] %#x: line %.2f %.2f %.2f -> %.2f %.2f %.2f over %u ms\n", NMF.s.h, (double)NMF.s.from[0], (double)NMF.s.from[1],
            (double)NMF.s.from[2], (double)NMF.s.to[0], (double)NMF.s.to[1], (double)NMF.s.to[2], NMF.s.dur);
    return true;
}
static bool nmf_live_set(const char *key, int v) {
    if (!NO_KEYIS(key, "magfake")) return false;
    if (g_mag_fake == (v != 0)) return true;
    g_mag_fake = v != 0;
    LOG("[magfake] magfake %d (%s)\n", g_mag_fake, g_mag_fake ? "LAB: \"mag grab / move / to / drop\" lines stand in for our Magnesis grab"
                                                               : "off: our Magnesis is BotW's rune only");
    if (!g_mag_fake && NMF.s.on) nmf_drop("magfake 0");
    return true;
}
