// sora_gotosafe.h (s307 gotosafe): the "safe goto", live "set gotosafe 1" (default 1 since s308; 0 = the goto exactly as before, none of
// this runs). Included in sora.c right before goto_start (uses GT, GT_ABOVE, linkpos_raycast, link_water_depth, g_rag_swim).
// The pure parts (ring spots, safe test, order, stay check) are in sora_gotosafe_core.h (host test gotosafe_test.c).
//
// With it on, a goto (live "goto x y z", "goto lynel n", the Debug page's Warp to Friend / lab spots: all go through
// goto_start) works like this:
//  1. held above the target as before; when the ground ray has hit for 1 s, the target's ground is tested BEFORE he is put
//     down: normal y >= gotosafen, the hit's material not in gotosafemat (Water / Lava), a footprint (4 rays gotosafefp cm
//     around it all hit within gotosafefps cm of its height = no cliff edge), and not held in water (Link's water depth
//     while held over it: the water surface is above the held spot). Safe = put down as before.
//  2. unsafe: a ring search around the target (gotosafer1..8 dm radii, gotosafedirs directions; one ring per frame), the
//     same tests + |ground - target ground| <= gotosafedy m; the hold moves to the nearest safe spot (3D) and step 1 runs
//     there again (1 s of ray hits, tested again). No safe spot at all = put down on the target as before + one line.
//     No ground ray hit for gotosafewait ms while held = the same ring search (a steep target never gets a hit > 0.5).
//  3. after the drop, a stay check of gotosafestay ms: the swim latch / swim word, Link's water depth > gotosafewd cm,
//     moved > gotosafedrift dm sideways or dropped > gotosafedrop dm = failed -> a new goto to the next safe ring spot (at
//     least gotosafesep dm from every failed one, gotosafedsep dm after a drop through the ground; after a swim its ground
//     must be gotosafedry cm above the water surface met there: Link's +0x6f0), at most gotosafetries times; then it
//     gives up (one line, he stays where he is). After a drop the next search adds the drop-only rings (gotosafer6..8 dm,
//     20 / 30 / 45 m) and skips every spot whose ground is within gotosafeddy cm of a ground he fell through.
//  4. (round 3) landing settle: right after the drop the body falls at gotosafelandv cm/s only (x/z held) until the game says
//     ground for gotosafelandf frames in a row (after gotosafelandmin ms) or gotosafeland ms is over (0 = off). Lab round 2:
//     every failed stay was a 1.6-2.9 m dip in the first frame after DONE, under the terrain (camp W: the floor ray from
//     there found no hit for 40 m), then into the water under it. The stay check judges nothing before gotosafejudge ms
//     (an early dip is logged, the sample at that time decides: the water depth is read by then).
//  Held in water (step 1) counts only when Link's water surface read is not more than gotosafewetb cm under the body and the
//  body has been over the held spot gotosafewetf frames (or a dry reading came first): a goto started while swimming reads
//  the old pond's depth for a while (round 2: the dry loot spot was called "water").
//  (s310 gotobug) gotosafewword 1 (default 0): a lone swim word (depth <= 0.02, no surface read) is stale = dry while held: a
//  retry after a swim refused a dry ring spot on it (lab r11, -641.7 128.8 1422.0); gsf_held_wet_reading in the core.
// Headroom: the ground ray comes down from 44 m above the held spot, so the hit is the topmost static surface there: no
// ceiling over it within that height (no extra ray). Water: the ground ray's layers do not include water (it sees the
// riverbed, see the watersplash notes), so a pond is only seen as material Water (a wet floor), as "held in water"
// (GUESS: Link's +0x6f4 depth is updated while the body is held) or by the stay check (swim word 0x410 = VERIFIED s46,
// depth +0x6f4 = VERIFIED s48).
// Lines: "[goto] safe: ..." once per goto (the end: ok / gave up, target test, where, tries); "[goto] safe step: ..." for
// each decision; gotosafelog 1 = every tested spot. EV goto.safe ok=1|0 tries=N reason=... (evlog). The existing
// "[goto] DONE" / "EV goto.done" lines are unchanged (one per drop: a retry adds its own DONE).
#include "sora_gotosafe_core.h"

static int g_gsf = 1, g_gsf_log;  // s308: default ON (two-copy lab s308 R1-R6 PASS)
static GsfCfg GSFC;
static bool GSFC_init;
static int g_gsf_wait_ms = 5000;
enum { GSFS_IDLE, GSFS_HOLD, GSFS_STAY };
static struct {
    int st;
    bool retry_start;             // goto_start called by the stay check (keeps the state)
    float tgt0[3], ref_y;         // the user's target, its ground (or its y without a hit)
    bool have_ref;
    int why0;                     // the target's test result (-1 = not tested yet)
    float n0;
    uint32_t mat0;
    GsfCand c[GSF_MAX_CANDS];
    int n, ci, k;                 // candidates, next to try, next spot to sample (search)
    bool built, searching;
    int search_for;               // 0 = the target failed its test, 1 = no ground hit while held, 2 = a failed stay
    int cur;                      // the candidate being held over / tried (-1 = the target)
    GsfMemo memo;                 // the failed stays (spots to keep away from, the water surface met)
    int tries, fallback;
    float placed[3];
    ULONGLONG t_drop, t_hold;
    bool held_wet, nohit_searched;
    int last_stay;                // the last failed stay's reason
    int not_over;                 // gate calls with the body not over the ring spot (logged once)
    bool ext, ext_built;          // this search / the list has the drop-only rings
    GsfCand at;                   // the ring spot he was last held over / put on (at_set)
    bool at_set;
    GsfWet wet;                   // the held-in-water gate
    int wet_ign;                  // ignored water readings this hold (logged once)
    int wword_ign;                // (s310 gotobug) lone swim words not counted this hold (logged once, gotosafelog)
    bool settling;                // the landing settle runs
    int land_ground;
    bool dip_logged;              // an early failure (before judge_ms) was logged after this drop
} GSF;

static void goto_start(const float p[3], float x, float y, float z, const char *why);

static void gsf_cfg(void) {
    if (!GSFC_init) GSFC_init = true, gsf_cfg_default(&GSFC);
}

typedef bool (*GsfRayMat)(const float *, const float *, float *, float *, uint32_t *);
static GsfSample gsf_ray(void *ctx, float x, float top, float bot, float z) {  // (GsfRayFn: the game's ground ray + material)
    static GsfRayMat rm;
    static int tried;
    (void)ctx;
    if (!tried) tried = 1, rm = (GsfRayMat)(void *)GetProcAddress(GetModuleHandleA(NULL), "linkpos_raycast_mat");
    float a[3] = {x, top, z}, b[3] = {x, bot, z}, h[3] = {0}, n[3] = {0};
    GsfSample s = {0};
    uint32_t m = 0;
    s.hit = rm ? rm(a, b, h, n, &m) : linkpos_raycast(a, b, h, n);
    if (s.hit) s.y = h[1], s.ny = n[1], s.mat = m & 63u;
    return s;
}

// the landing settle's velocity (drive_off in sora.c holds it while gsf_settling(); its clock end is a safety net)
static void gsf_settle_set(bool on, ULONGLONG now) {
    GSF.settling = on;
    g_gsf_settle = on, g_gsf_settle_end = now + (ULONGLONG)GSFC.land_ms + 500, g_gsf_settle_vy = -GSFC.land_v;
    if (on) linkpos_set_velocity(true, 0, 0), linkpos_set_velocity_y(true, g_gsf_settle_vy);
    else drive_off();
}

static void gsf_end(int ok, const char *reason, const float p[3]) {
    char w[64], at[112] = "on the target";
    const GsfCand *c = GSF.at_set ? &GSF.at : NULL;
    if (GSF.settling) gsf_settle_set(false, GetTickCount64());
    if (c) snprintf(at, sizeof at, "on ring %.1f m dir %d (normal %.2f, mat %u, %.1f m from the target)", c->rr, c->deg, c->ny, c->mat, c->d);
    LOG("[goto] safe: %s (%s), %d retr%s: target %.2f %.2f %.2f %s (normal %.2f, mat %u)%s, put %s, now at %.2f %.2f %.2f\n",
        ok ? "OK" : "GAVE UP", reason, GSF.tries, GSF.tries == 1 ? "y" : "ies", GSF.tgt0[0], GSF.tgt0[1], GSF.tgt0[2],
        GSF.why0 < 0 ? "untested" : gsf_why_txt(GSF.why0, w, sizeof w), GSF.n0, GSF.mat0, GSF.fallback ? " (no safe ring spot: the old drop)" : "",
        at, p[0], p[1], p[2]);
    EV_LOG("goto.safe", "ok=%d tries=%d reason=%s target=%s ring=%.1f dir=%d pos=%.2f,%.2f,%.2f", ok, GSF.tries, reason,
           GSF.why0 < 0 ? "untested" : gsf_why_txt(GSF.why0, w, sizeof w), c ? c->rr : 0.0f, c ? c->deg : -1, p[0], p[1], p[2]);
    GSF.st = GSFS_IDLE;
}

// goto_start: a new goto (not our retry) resets the state
static void gsf_on_start(float x, float y, float z) {
    if (!g_gsf) { GSF.st = GSFS_IDLE, GSF.retry_start = false; return; }
    gsf_cfg();
    if (GSF.settling) GSF.settling = false, g_gsf_settle = false;  // (the hold's zero velocity takes over)
    if (GSF.retry_start) {
        GSF.retry_start = false, GSF.st = GSFS_HOLD, GSF.t_hold = GetTickCount64(), GSF.held_wet = false, GSF.nohit_searched = true;
        gsf_wet_reset(&GSF.wet, false), GSF.wet_ign = 0, GSF.wword_ign = 0;
        return;
    }
    if (GSF.st != GSFS_IDLE) LOG("[goto] safe step: the last goto's check ends (a new goto)\n");
    memset(&GSF, 0, sizeof GSF);
    GSF.st = GSFS_HOLD, GSF.why0 = -1, GSF.cur = -1, GSF.t_hold = GetTickCount64();
    gsf_memo_init(&GSF.memo);
    GSF.tgt0[0] = x, GSF.tgt0[1] = y, GSF.tgt0[2] = z, GSF.ref_y = y;
}

static void gsf_search_begin(int purpose, bool ext) {
    GSF.searching = true, GSF.search_for = purpose, GSF.k = 1, GSF.n = 0, GSF.ci = 0, GSF.built = false, GSF.ext = ext;
    LOG("[goto] safe step: ring search around %.2f %.2f %.2f (%d spots%s, for %s)\n", GSF.tgt0[0], GSF.tgt0[1], GSF.tgt0[2],
        gsf_nspots_ext(&GSFC, ext) - 1, ext ? " with the drop rings" : "",
        purpose == 0 ? "an unsafe target" : purpose == 1 ? "no ground hit" : purpose == 3 ? "a drop through the ground" : "a failed stay");
}
// one ring per call (spot 0 = the target is never a candidate: it is tested at the drop); true = done (GSF.built)
static bool gsf_search_step(void) {
    int total = gsf_nspots_ext(&GSFC, GSF.ext), end = GSF.k + GSFC.dirs;
    float top = GSF.tgt0[1] + GT_ABOVE + 40, bot = GSF.tgt0[1] + GT_ABOVE - 80;  // (goto_tick's ray, from the held height)
    for (; GSF.k < end && GSF.k < total && GSF.n < GSF_MAX_CANDS; GSF.k++) {
        GsfSample s;
        GsfCand c = gsf_eval_spot(&GSFC, gsf_ray, NULL, GSF.tgt0, GSF.ref_y, GSF.k, top, bot, &s);
        if (g_gsf_log) {
            char w[64];
            LOG("[goto] safe spot %d (ring %.1f dir %d) %.2f %.2f: %s y %.2f normal %.2f mat %u -> %s%s\n", GSF.k, c.rr, c.deg, c.x,
                c.z, s.hit ? "hit" : "no hit", s.y, s.ny, s.mat, gsf_why_txt(c.why, w, sizeof w),
                !c.why && gsf_memo_skip(&GSF.memo, &GSFC, &c) ? " (skipped: near a failed spot / its ground / under water met)" : "");
        }
        GSF.c[GSF.n++] = c;
    }
    if (GSF.k < total && GSF.n < GSF_MAX_CANDS) return false;
    gsf_sort(GSF.c, GSF.n);
    int safe = 0;
    while (safe < GSF.n && !GSF.c[safe].why) safe++;
    GSF.searching = false, GSF.built = true, GSF.ci = 0, GSF.ext_built = GSF.ext;
    LOG("[goto] safe step: ring search done: %d of %d spots safe\n", safe, GSF.n);
    return true;
}

// the next untried safe spot (not near a failed one); -1 = none left
static int gsf_pick(void) { return gsf_next(GSF.c, GSF.n, &GSF.ci, &GSF.memo, &GSFC); }

// move the hold over candidate i AND the body there now (1 s of ray hits there + the drop test again, then DONE).
// goto_tick's own hold correction never fires (its 2-frame test reads linkpos_world_frame(), a constant: s307 lab, copy2
// held over the target for 20 s, err 12.24, TIMEOUT), so the move is made here, like goto_start's.
static void gsf_retarget(int i, const float p[3], ULONGLONG now) {
    const GsfCand *c = &GSF.c[i];
    float mv[3];
    GSF.cur = i, GSF.at = *c, GSF.at_set = true;
    GT.tgt[0] = c->x, GT.tgt[1] = c->y, GT.tgt[2] = c->z;
    gsf_hold_move(p, c, GT_ABOVE, GT.hold, mv);
    linkpos_move(mv[0], mv[1], mv[2]);
    linkpos_set_velocity(true, 0, 0), linkpos_set_velocity_y(true, 0);
    GT.nmv++;
    GT.ok0 = 0, GT.lasth = -1e9f, GT.t0 = now, GT.last_log = now;
    GSF.held_wet = false, GSF.wet_ign = 0, GSF.wword_ign = 0;
    gsf_wet_reset(&GSF.wet, false);
    LOG("[goto] safe step: held over ring spot %.1f m dir %d instead: %.2f %.2f %.2f (normal %.2f, mat %u, %.1f m from the target), body moved %.2f %.2f %.2f\n",
        c->rr, c->deg, c->x, c->y, c->z, c->ny, c->mat, c->d, mv[0], mv[1], mv[2]);
}

// held, the list is ready: 1 = the hold moved to a ring spot, 0 = none left
static int gsf_held_next(const float p[3], ULONGLONG now) {
    int i = gsf_pick();
    if (i < 0) return 0;
    gsf_retarget(i, p, now);
    return 1;
}

// every held frame (goto_tick, right before its DONE test)
static void gsf_hold_tick(const float p[3], bool hit, ULONGLONG now) {
    if (!g_gsf || GSF.st != GSFS_HOLD) return;
    float wd = link_water_depth(), surf = link_water_surface();
    bool sw = wd <= 0.02f && linkpos_link_state_word() == 0x410;
    bool wet = gsf_held_wet_reading(&GSFC, wd, sw, surf);  // (GUESS: the held body still gets its water depth; s310: it does)
    if (sw && !wet && g_gsf_log && !GSF.wword_ign++)  // (s310 gotobug, gotosafewword 1: once per hold)
        LOG("[goto] safe step: swim word with no water read (depth %.2f, surface %.2f, body y %.2f): stale, counted as dry\n", wd, surf, p[1]);
    if (gsf_wet_gate(&GSF.wet, &GSFC, gsf_over(p, GT.hold, 1.0f), wet, surf, p[1])) {
        if (!GSF.held_wet) LOG("[goto] safe step: held in water (depth %.2f, surface %.2f, body y %.2f, %d frames over the spot): the water surface is above the held spot\n",
                               wd, surf, p[1], GSF.wet.over);
        GSF.held_wet = true;
    } else if (wet && !GSF.wet_ign++)
        LOG("[goto] safe step: water reading ignored (depth %.2f, surface %.2f, body y %.2f, %d frames over the spot, dry seen %d): stale from before the goto?\n",
            wd, surf, p[1], GSF.wet.over, GSF.wet.dry_seen);
    if (GSF.searching) {
        if (!gsf_search_step()) return;
        if (gsf_held_next(p, now)) return;
        if (GSF.search_for == 0) GSF.fallback = 1, LOG("[goto] safe step: no safe ring spot: put down on the target as before\n");
        else LOG("[goto] safe step: no safe ring spot either: still waiting over the target\n");
        return;
    }
    if (!hit && !GSF.nohit_searched && GSF.cur < 0 && now - GSF.t_hold >= (ULONGLONG)g_gsf_wait_ms) {
        GSF.nohit_searched = true;
        LOG("[goto] safe step: no ground ray hit at the target for %d ms\n", g_gsf_wait_ms);
        gsf_search_begin(1, false);
    }
}

// goto_tick would drop him now (its ray hit for 1 s): true = not yet (searching, or the hold moved to a ring spot)
static bool gsf_hold_gate(const float p[3], const float h[3], const float n[3], ULONGLONG now) {
    if (!g_gsf || GSF.st != GSFS_HOLD) return false;
    if (GSF.searching) return true;
    if (GSF.fallback) return false;
    if (GSF.cur >= 0 && !gsf_over(p, GT.hold, 1.0f)) {  // (the body is not over the ring spot (yet): never test the wrong spot)
        if (!GSF.not_over++) LOG("[goto] safe step: the body is %.2f m from the ring spot: waiting\n",
                                 sqrtf((p[0] - GT.hold[0]) * (p[0] - GT.hold[0]) + (p[2] - GT.hold[2]) * (p[2] - GT.hold[2])));
        GT.ok0 = 0;
        return true;
    }
    GsfSample s = gsf_ray(NULL, p[0], GT.hold[1] + 40, GT.hold[1] - 80, p[2]);  // (goto_tick's ray again, with the material)
    if (!s.hit) s.hit = true, s.y = h[1], s.ny = n[1], s.mat = 0;
    int why = gsf_test_spot(&GSFC, gsf_ray, NULL, p[0], p[2], &s, GSF.ref_y, GSF.cur >= 0);
    if (GSF.held_wet) why |= GSF_WET;
    char w[64];
    if (GSF.cur < 0 && GSF.why0 < 0) {
        GSF.why0 = why, GSF.n0 = s.ny, GSF.mat0 = s.mat, GSF.ref_y = s.y, GSF.have_ref = true;
        LOG("[goto] safe step: target ground y %.2f normal %.2f mat %u: %s\n", s.y, s.ny, s.mat, gsf_why_txt(why, w, sizeof w));
    } else if (why) LOG("[goto] safe step: this spot is not safe at the drop (%s, y %.2f normal %.2f mat %u): next\n",
                        gsf_why_txt(why, w, sizeof w), s.y, s.ny, s.mat);
    if (!why) return false;
    if (!GSF.built) { gsf_search_begin(0, false); return true; }
    if (gsf_held_next(p, now)) return true;
    GSF.fallback = 1;
    LOG("[goto] safe step: no safe ring spot left: put down here as before\n");
    return false;
}

// the drop happened (goto_tick's DONE, he was put at x y z): start the stay check
static void gsf_dropped(float x, float y, float z, ULONGLONG now) {
    if (!g_gsf || GSF.st != GSFS_HOLD) return;
    GSF.st = GSFS_STAY, GSF.placed[0] = x, GSF.placed[1] = y, GSF.placed[2] = z, GSF.t_drop = now;
    GSF.land_ground = 0, GSF.dip_logged = false;
    if (GSFC.land_ms > 0) gsf_settle_set(true, now);  // (after goto_tick's drive_off: the slow fall replaces the release)
}

// a failed stay with the list ready: a new goto to the next safe spot, or give up
static void gsf_retry(const float p[3]) {
    int i = gsf_pick();
    if (i < 0) { gsf_end(0, gsf_stay_txt(GSF.last_stay), p); return; }
    GSF.tries++, GSF.cur = i, GSF.at = GSF.c[i], GSF.at_set = true;
    LOG("[goto] safe step: retry %d/%d at ring spot %.1f m dir %d (%.2f %.2f %.2f)\n", GSF.tries, GSFC.tries, GSF.c[i].rr,
        GSF.c[i].deg, GSF.c[i].x, GSF.c[i].y, GSF.c[i].z);
    GSF.retry_start = true;
    goto_start(p, GSF.c[i].x, GSF.c[i].y, GSF.c[i].z, "goto safe retry");
}

// every frame with no goto held (goto_tick's first line): the stay check, or the end of a hold that ended without a drop
static void gsf_stay_tick(const float p[3]) {
    if (GSF.st == GSFS_IDLE) return;
    if (!g_gsf) { GSF.st = GSFS_IDLE; if (GSF.settling) gsf_settle_set(false, GetTickCount64()); return; }
    if (GSF.st == GSFS_HOLD) { gsf_end(0, GT.timeout ? "timeout" : "cancelled", p); return; }  // (TIMEOUT / goto off)
    if (GSF.searching) {
        if (gsf_search_step()) gsf_retry(p);
        return;
    }
    ULONGLONG now = GetTickCount64();
    int ms = (int)(now - GSF.t_drop);
    if (GSF.settling) {
        int ls = gsf_land_step(&GSF.land_ground, &GSFC, linkpos_link_state() == LINK_GROUND, ms);
        if (ls == GSF_LAND_ON) linkpos_set_velocity(true, 0, 0), linkpos_set_velocity_y(true, g_gsf_settle_vy);
        else {
            gsf_settle_set(false, now);
            LOG("[goto] safe step: landing settle %s after %d ms (state word %#x, y %.2f, put at %.2f): let go\n",
                ls == GSF_LAND_DONE ? "on the ground" : "ran out, no ground state", ms, linkpos_link_state_word(), p[1], GSF.placed[1]);
        }
    }
    bool swim = g_rag_swim || linkpos_link_state_word() == 0x410;
    float wd = link_water_depth();
    float surf = link_water_surface();
    if (!GSF.dip_logged && ms < GSFC.judge_ms) {  // (round 2's failures were all here: logged, judged at judge_ms)
        int r0 = gsf_stay_raw(&GSFC, GSF.placed, p, swim, wd);
        if (r0 != GSF_STAY_WAIT)
            GSF.dip_logged = true, LOG("[goto] safe step: early %s after %d ms%s: now %.2f %.2f %.2f, put at %.2f, water depth %.2f surface %.2f, state word %#x: judged at %d ms\n",
                                       gsf_stay_txt(r0), ms, GSF.settling ? " (settling)" : "", p[0], p[1], p[2], GSF.placed[1], wd, surf,
                                       linkpos_link_state_word(), GSFC.judge_ms);
    }
    int r = gsf_stay_eval(&GSFC, GSF.placed, p, swim, wd, ms);
    if (r == GSF_STAY_WAIT) return;
    if (r == GSF_STAY_OK) { gsf_end(1, GSF.fallback ? "fallback" : GSF.tries ? "retry" : GSF.cur >= 0 ? "ring" : "target", p); return; }
    GSF.last_stay = r;
    LOG("[goto] safe step: stay check failed after %d ms (%s%s): now %.2f %.2f %.2f, put at %.2f %.2f %.2f, water depth %.2f surface %.2f, state word %#x\n", ms,
        gsf_stay_txt(r), GSF.settling ? ", while settling" : "", p[0], p[1], p[2], GSF.placed[0], GSF.placed[1], GSF.placed[2], wd, surf,
        linkpos_link_state_word());
    gsf_memo_add(&GSF.memo, &GSFC, GSF.placed, r, surf);
    if (GSF.tries >= GSFC.tries) { gsf_end(0, gsf_stay_txt(r), p); return; }
    if (GSF.settling) gsf_settle_set(false, now);  // (the retry's hold holds him; a give-up above let him go)
    if (r == GSF_STAY_DROP && GSFC.nr_ext > 0 && !GSF.ext_built) { gsf_search_begin(3, true); return; }  // (wider, after a drop)
    if (!GSF.built) { gsf_search_begin(2, false); return; }  // (the ring search runs over the next frames, then gsf_retry)
    gsf_retry(p);
}

static bool gsf_live_key(const char *key, int v) {
    gsf_cfg();
    if (!strcmp(key, "gotosafe")) {
        g_gsf = v != 0;
        if (!g_gsf && GSF.settling) gsf_settle_set(false, GetTickCount64());  // (never leave the slow fall on)
        LOG("[goto] gotosafe %d (%s)\n", g_gsf, g_gsf ? "safe goto: target test, ring search, stay check, landing settle" : "off: the goto as before");
    } else if (!strcmp(key, "gotosafelog")) g_gsf_log = v != 0, LOG("[goto] gotosafelog %d\n", g_gsf_log);
    else if (!strcmp(key, "gotosafen")) GSFC.n_min = (v < 50 ? 50 : v > 100 ? 100 : v) / 100.0f, LOG("[goto] gotosafen %.2f (normal y)\n", GSFC.n_min);
    else if (!strncmp(key, "gotosafer", 9) && key[9] >= '1' && key[9] <= '8' && !key[10]) {  // (r1..r5 rings, r6..r8 drop-only rings)
        int i = key[9] - '1';
        float r = (v < 0 ? 0 : v > 1000 ? 1000 : v) / 10.0f;
        GSFC.radii[i] = r;
        int nr = 0, ne = 0;  // (rings = the leading non-zero radii of each group)
        while (nr < GSF_EXT0 && GSFC.radii[nr] > 0) nr++;
        while (GSF_EXT0 + ne < GSF_MAX_RINGS && GSFC.radii[GSF_EXT0 + ne] > 0) ne++;
        GSFC.nr = nr, GSFC.nr_ext = ne;
        LOG("[goto] gotosafer%d %.1f m (%d rings, %d drop-only rings)\n", i + 1, r, GSFC.nr, GSFC.nr_ext);
    } else if (!strcmp(key, "gotosafedirs")) GSFC.dirs = v < 4 ? 4 : v > GSF_MAX_DIRS ? GSF_MAX_DIRS : v, LOG("[goto] gotosafedirs %d\n", GSFC.dirs);
    else if (!strcmp(key, "gotosafefp")) GSFC.fp_r = (v < 0 ? 0 : v > 300 ? 300 : v) / 100.0f, LOG("[goto] gotosafefp %.2f m (0 = no footprint rays)\n", GSFC.fp_r);
    else if (!strcmp(key, "gotosafefps")) GSFC.fp_step = (v < 5 ? 5 : v > 300 ? 300 : v) / 100.0f, LOG("[goto] gotosafefps %.2f m\n", GSFC.fp_step);
    else if (!strcmp(key, "gotosafedy")) GSFC.max_dy = (float)(v < 1 ? 1 : v > 100 ? 100 : v), LOG("[goto] gotosafedy %.0f m\n", GSFC.max_dy);
    else if (!strcmp(key, "gotosafemat")) GSFC.mat_mask = (uint32_t)v, LOG("[goto] gotosafemat %#x (unsafe ray materials)\n", GSFC.mat_mask);
    else if (!strcmp(key, "gotosafedrift")) GSFC.drift_h = (v < 2 ? 2 : v > 200 ? 200 : v) / 10.0f, LOG("[goto] gotosafedrift %.1f m\n", GSFC.drift_h);
    else if (!strcmp(key, "gotosafedrop")) GSFC.drift_down = (v < 2 ? 2 : v > 200 ? 200 : v) / 10.0f, LOG("[goto] gotosafedrop %.1f m\n", GSFC.drift_down);
    else if (!strcmp(key, "gotosafewd")) GSFC.wet_depth = (v < 2 ? 2 : v > 500 ? 500 : v) / 100.0f, LOG("[goto] gotosafewd %.2f m\n", GSFC.wet_depth);
    else if (!strcmp(key, "gotosafestay")) GSFC.stay_ms = v < 200 ? 200 : v > 20000 ? 20000 : v, LOG("[goto] gotosafestay %d ms\n", GSFC.stay_ms);
    else if (!strcmp(key, "gotosafetries")) GSFC.tries = v < 0 ? 0 : v > GSF_MAX_FAILS - 1 ? GSF_MAX_FAILS - 1 : v, LOG("[goto] gotosafetries %d\n", GSFC.tries);
    else if (!strcmp(key, "gotosafesep")) GSFC.sep = (v < 0 ? 0 : v > 300 ? 300 : v) / 10.0f, LOG("[goto] gotosafesep %.1f m\n", GSFC.sep);
    else if (!strcmp(key, "gotosafedsep")) GSFC.sep_drop = (v < 0 ? 0 : v > 300 ? 300 : v) / 10.0f, LOG("[goto] gotosafedsep %.1f m (after a drop)\n", GSFC.sep_drop);
    else if (!strcmp(key, "gotosafedry")) GSFC.dry_up = (v < 0 ? 0 : v > 300 ? 300 : v) / 100.0f, LOG("[goto] gotosafedry %.2f m above the water met\n", GSFC.dry_up);
    else if (!strcmp(key, "gotosafejudge")) GSFC.judge_ms = v < 0 ? 0 : v > 2000 ? 2000 : v, LOG("[goto] gotosafejudge %d ms (no stay failure before)\n", GSFC.judge_ms);
    else if (!strcmp(key, "gotosafeddy")) GSFC.drop_dy = (v < 0 ? 0 : v > 300 ? 300 : v) / 100.0f, LOG("[goto] gotosafeddy %.2f m (spots this near a ground he fell through are skipped)\n", GSFC.drop_dy);
    else if (!strcmp(key, "gotosafewetf")) GSFC.wet_frames = v < 0 ? 0 : v > 600 ? 600 : v, LOG("[goto] gotosafewetf %d frames\n", GSFC.wet_frames);
    else if (!strcmp(key, "gotosafewword")) GSFC.wet_word_dry = v != 0, LOG("[goto] gotosafewword %d (%s)\n", GSFC.wet_word_dry,
        GSFC.wet_word_dry ? "held: the swim word alone, no depth / surface read, is stale = dry (s310)" : "held: the swim word alone is wet (as before)");
    else if (!strcmp(key, "gotosafewetb"))GSFC.wet_below = (v < 0 ? 0 : v > 10000 ? 10000 : v) / 100.0f, LOG("[goto] gotosafewetb %.2f m\n", GSFC.wet_below);
    else if (!strcmp(key, "gotosafeland")) GSFC.land_ms = v < 0 ? 0 : v > 5000 ? 5000 : v, LOG("[goto] gotosafeland %d ms (0 = no landing settle)\n", GSFC.land_ms);
    else if (!strcmp(key, "gotosafelandmin")) GSFC.land_min_ms = v < 0 ? 0 : v > 5000 ? 5000 : v, LOG("[goto] gotosafelandmin %d ms\n", GSFC.land_min_ms);
    else if (!strcmp(key, "gotosafelandf")) GSFC.land_frames = v < 1 ? 1 : v > 60 ? 60 : v, LOG("[goto] gotosafelandf %d frames\n", GSFC.land_frames);
    else if (!strcmp(key, "gotosafelandv")) GSFC.land_v = (v < 0 ? 0 : v > 2000 ? 2000 : v) / 100.0f, LOG("[goto] gotosafelandv %.2f u/s down\n", GSFC.land_v);
    else if (!strcmp(key, "gotosafewait")) g_gsf_wait_ms = v < 1000 ? 1000 : v > 19000 ? 19000 : v, LOG("[goto] gotosafewait %d ms\n", g_gsf_wait_ms);
    else return false;
    return true;
}
