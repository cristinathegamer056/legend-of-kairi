// sora_dbgcoop.h (s293 dbgcoop): the KH2 pause menu Debug page's "Co-op Tests" rows, the game half (the rows, their text and
// the pure rules: sora_dbgcoop_core.h; the page: sora_camp_dbg.h cp_dbc_input_; the glue calls: sora_camp.h).
// Included in sora.c after sora_revive.h (it needs NET / NU, the net keys' handlers, du_live_key, the warp, goto, the world).
//   dbc_menu_vals(v)       the rows' values for the page: what is in force now (camp_vals at the menu's open, after a change)
//   dbc_menu_set(i, v, w)  a row was changed / pressed: a key = the live file's own handler (du_live_key, then net_live_set: the
//                          order of sora.c's "set <key> <v>" chain); an action = queued until the menu is closed
//   dbc_menu_tick(page, v) every present of an open Debug page: the status rows read again about twice a second, quietly (the
//                          page shows them at its next redraw: a cursor move or A; a forced redraw would cost a press)
//   dbc_world_tick(p)      sora.c, after goto_tick(p) in the driven frame: the packet loss windows, then a queued action
// SESSION ONLY: nothing here reaches dbgsave, the sidecar, the ini or the env. The keys start at their own defaults (all OFF).
// Every change writes one "[dbgcoop]" line (the key's own handler writes its usual line too).
#pragma once
#include "sora_dbgcoop_core.h"
#if SORA_COOPDBG
_Static_assert(NET_MAX_PEERS <= DBC_FRIENDS, "the page names every net slot");

static struct {
    DbcLoss loss[NET_MAX_PEERS];
    int loss_now;           // the worst friend's loss, permille (-1 = not known)
    int act, act_slot;      // the queued action: DBC_ROWS index (-1 = none); Warp to Friend's slot
    int tick;
} DBC = {.loss_now = -1, .act = -1, .act_slot = -1};

// Encrypted (b292-crypt, merged into sora-a41 before this branch's last merge): 1 = our traffic with friend slot k is sealed both
// ways = his UDP entry NU.p[e] at NET.slot[k]'s ip / port has our key (tx_ok) and his (rx_ok): since NET_UDP_VERSION 16 a UDP
// frame goes out only sealed (sora_net_udp.h: no key = not sent). 0 = a key missing (handshake not done), -1 = not known: a Melty
// room (Melty's own transport, no C accessor), the loopback slot, a build without the UDP room (-DSORA_NO_UDPNET).
static int dbc_hook_encrypted(int k) {
#ifndef SORA_NO_UDPNET
    const NetPeerSlot *sl = k >= 0 && k < NET_MAX_PEERS ? &NET.slot[k] : NULL;
    if (!sl || NET.melty || !NET.on || !sl->ip) return -1;
    for (int e = 0; e < NUDP_HS; e++)
        if (NU.p[e].used && NU.p[e].ip == sl->ip && NU.p[e].port == sl->port) return NU.p[e].tx_ok && NU.p[e].rx_ok;
    return 0;
#else
    (void)k;
    return -1;
#endif
}

static int dbc_key_get_(const char *key) {
#ifdef NO_MAGNE_190
    if (!strcmp(key, "magslamfree")) return g_magslam_free != 0;
#endif
    if (!strcmp(key, "magslamguard")) return g_mag_guard != 0;
    if (!strcmp(key, "netmagbrk")) return g_net_mag_brk != 0;
    if (!strcmp(key, "nethorsemane")) return g_net_horse_mane != 0;
    if (!strcmp(key, "netkeepalive")) return g_net_keepalive != 0;
    if (!strcmp(key, "netlootcatch")) return g_net_loot_catch ? 1 : 0;
    if (!strcmp(key, "netbodyeps")) return g_net_body_eps;
    if (!strcmp(key, "netmagfx")) return g_net_magfx != 0;  // (b292-magfx, sora_net_magfx.h)
    return -1;  // (not in this build: the row shows "--")
}
// the live file's own handler for "set <key> <v>" (sora.c live_poll: ... du_live_key, then net_live_set)
static bool dbc_key_set_(const char *key, int v) { return du_live_key(key, v) || net_live_set(key, v); }

static int dbc_fmask_(void) {
    int m = 0;
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used && NET.slot[k].p.st == PEER_LIVE) m |= 1 << k;
    return m;
}
static int dbc_room_(void) {
    if (NET.melty) return DBC_ROOM_MELTY;
    if (NET.on) return DBC_ROOM_UDP;
    return NET.parked ? DBC_ROOM_PARKED : DBC_ROOM_OFF;
}
// UDP: a guest's round trips to the leader (NU.time: the room-time asks; the best of the last NRT_SAMPLES). The leader asks
// nobody ("--"). Melty: sora_melty_rtt_ms (one round trip to the room server, the same for every friend)
static int dbc_ping_(void) {
#ifndef SORA_NO_UDPNET
    if (!NET.melty && NET.on && nudp_room() && NU.leader_known && nudp_leader() != NET.me && NU.time.n > 0) {
        double best = -1;
        for (int i = 0; i < NU.time.n && i < NRT_SAMPLES; i++)
            if (NU.time.s[i].rtt >= 0 && (best < 0 || NU.time.s[i].rtt < best)) best = NU.time.s[i].rtt;
        if (best >= 0) return (int)(best + 0.5);
    }
#endif
    if (NET.melty) return sora_melty_connected() ? sora_melty_rtt_ms() : -1;  // (s293) Melty: our round trip to the room server (-1 = none yet)
    return -1;
}
// UDP: every live friend's release string (his entry NU.p[] at the slot's address) = ours; -1 = none known (Melty: no strings)
static int dbc_release_(void) {
#ifndef SORA_NO_UDPNET
    if (NET.melty || !NET.on) return -1;
    const char *mine = nudp_release();
    int v[NET_MAX_PEERS], n = 0;
    for (int k = 0; k < NET_MAX_PEERS; k++) {
        const NetPeerSlot *sl = &NET.slot[k];
        if (!sl->used || sl->p.st != PEER_LIVE || !sl->ip) continue;
        int got = -1;
        for (int e = 0; e < NUDP_HS && got < 0; e++)
            if (NU.p[e].used && NU.p[e].ip == sl->ip && NU.p[e].port == sl->port && NU.p[e].rel[0]) got = mine && !strcmp(NU.p[e].rel, mine);
        v[n++] = got;
    }
    return dbc_all_of(v, n);
#else
    return -1;
#endif
}
static int dbc_crypt_(void) {
    int v[NET_MAX_PEERS], n = 0;
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used && NET.slot[k].p.st == PEER_LIVE) v[n++] = dbc_hook_encrypted(k);
    if (!n) return -1;
    for (int i = 0; i < n; i++) if (v[i] < 0) return -1;  // (one not known = "--")
    return dbc_all_of(v, n);
}
static int dbc_status_(int id) {
    switch (id) {
    case DBC_S_ROOM: return dbc_room_();
    case DBC_S_FRIENDS: return dbc_fmask_();
    case DBC_S_PING: return dbc_ping_();
    case DBC_S_LOSS: return DBC.loss_now;
    case DBC_S_RELEASE: return dbc_release_();
    case DBC_S_CRYPT: return dbc_crypt_();
    }
    return -1;
}

static void dbc_names_(CpVals *v) {
    memset(v->db_fname, 0, sizeof v->db_fname);
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used && NET.slot[k].p.st == PEER_LIVE)
            snprintf(v->db_fname[k], sizeof v->db_fname[k], "%s", NET.slot[k].p.name[0] ? NET.slot[k].p.name : "Friend");
}

static void dbc_menu_vals(CpVals *v) {
    int fm = dbc_fmask_();
    for (int i = 0; i < DBC_N; i++) {
        const DbcRow *r = &DBC_ROWS[i];
        int *o = &v->db_v[CP_DB_BASE_ROWS + i];
        if (r->kind == DBC_K_STATUS) *o = dbc_status_(r->id);
        else if (r->kind == DBC_K_TOGGLE || r->kind == DBC_K_LIST) *o = dbc_key_get_(r->key);
        else if (r->kind == DBC_K_FRIEND) *o = dbc_friend_step(DBC.act == i ? DBC.act_slot : *o, fm, 0);
        else *o = DBC.act == i;
    }
    dbc_names_(v);
}

static void dbc_menu_tick(CampPage *pg, CpVals *v) {
    if (pg->page != 5 || ++DBC.tick % 30) return;
    dbc_menu_vals(v);
    for (int i = 0; i < DBC_N; i++)
        if (DBC_ROWS[i].kind == DBC_K_STATUS) pg->db_v[CP_DB_BASE_ROWS + i] = v->db_v[CP_DB_BASE_ROWS + i];
    memcpy(pg->db_fname, v->db_fname, sizeof pg->db_fname);  // (the Friend row's pick stays the page's own)
}

static bool dbc_on_field_(void) { const char *a = area_now(); return a && !strcmp(a, "MainField"); }

// i = DBC_ROWS index. Returns what is in force: a status row = val (A = read again), a key = its global after the handler,
// Warp to Friend = the slot queued (-1 = refused), an action = 1 queued / 0 not
static int dbc_menu_set(int i, int val, const char *why) {
    if (i < 0 || i >= DBC_N) return -1;
    const DbcRow *r = &DBC_ROWS[i];
    if (r->kind == DBC_K_STATUS) {
        LOG("[dbgcoop] %s: %s read again\n", why, r->name);
        return val;
    }
    if (r->kind == DBC_K_TOGGLE || r->kind == DBC_K_LIST) {
        bool ok = dbc_key_set_(r->key, val);
        int got = dbc_key_get_(r->key);
        LOG("[dbgcoop] %s: \"%s\" = set %s %d -> %d%s (this session only)\n", why, r->name, r->key, val, got, ok ? "" : " (no handler in this build)");
        return got;
    }
    if (r->kind == DBC_K_FRIEND) {
        if (val < 0 || val >= NET_MAX_PEERS || !((dbc_fmask_() >> val) & 1)) {
            LOG("[dbgcoop] %s: Warp to Friend %d refused (nobody live in that slot)\n", why, val + 1);
            return -1;
        }
        DBC.act = i, DBC.act_slot = val;
        LOG("[dbgcoop] %s: Warp to Friend \"%s\" (slot %d) queued: it runs once the menu is closed\n", why, NET.slot[val].p.name, val + 1);
        return val;
    }
    if (!val) {
        if (DBC.act == i) DBC.act = -1, LOG("[dbgcoop] %s: %s called off\n", why, r->name);
        return 0;
    }
    if (r->id < DBC_A_SPOT0 + DBC_A_SPOT_N && !dbc_on_field_()) {
        LOG("[dbgcoop] %s: %s refused (the spot is on MainField; here: \"%s\")\n", why, r->name, area_now() ? area_now() : "");
        return 0;
    }
    DBC.act = i, DBC.act_slot = -1;
    LOG("[dbgcoop] %s: %s queued: it runs once the menu is closed\n", why, r->name);
    return 1;
}

static void dbc_go_(const float p[3], const float to[3], float deg, const char *what) {
    float d = dbc_dist(p, to);
    if (dbc_route(d) == DBC_GO_GOTO) {
        LOG("[dbgcoop] %s: %.0f m away: goto %.2f %.2f %.2f\n", what, d, to[0], to[1], to[2]);
        goto_start(p, to[0], to[1], to[2], what);
    } else {
        char ln[96];
        snprintf(ln, sizeof ln, "warpto %.2f %.2f %.2f %.1f", to[0], to[1], to[2], deg);
        LOG("[dbgcoop] %s: %.0f m away: BotW's warp (%s)\n", what, d, ln);
        warp_live_line(ln);
    }
}

static void dbc_run_(const float p[3], int i) {
    const DbcRow *r = &DBC_ROWS[i];
    if (r->kind == DBC_K_FRIEND) {
        int k = DBC.act_slot;
        const NetPeerSlot *sl = k >= 0 && k < NET_MAX_PEERS ? &NET.slot[k] : NULL;
        if (!sl || !sl->used || sl->p.st != PEER_LIVE || sl->p.n <= 0) { LOG("[dbgcoop] Warp to Friend %d: gone (no live friend there now)\n", k + 1); return; }
        const NetSnap *s = &sl->p.ring[sl->p.n - 1];
        uint64_t age = GetTickCount64() - sl->p.at[sl->p.n - 1];
        float to[3], d = dbc_dist(p, s->feet);
        if (!sl->hidden && age <= DBC_FRESH_MS && dbc_route(d) == DBC_GO_GOTO) {
            dbc_behind(s->feet, s->yaw, DBC_BEHIND_M, to);
            LOG("[dbgcoop] Warp to Friend \"%s\": %.0f m away, his feet %.2f %.2f %.2f (%llu ms old): goto %.1f m behind him at his y\n",
                sl->p.name, d, s->feet[0], s->feet[1], s->feet[2], (unsigned long long)age, DBC_BEHIND_M);
            goto_start(p, to[0], to[1], to[2], "Warp to Friend");
            return;
        }
        // far / another area / no fresh SNAP: BotW's warp to the spot HE reports (live feet on the ground, else his PlayerSavePos)
        char ln[32];
        snprintf(ln, sizeof ln, "warpfriend %d", k + 1);
        LOG("[dbgcoop] Warp to Friend \"%s\": %s: %s\n", sl->p.name, sl->hidden ? "another area" : age > DBC_FRESH_MS ? "no fresh SNAP" : "far", ln);
        warp_live_line(ln);
        return;
    }
    if (r->id == DBC_A_BLOODMOON) {
        LOG("[dbgcoop] Blood Moon now: set bmplay 1\n");
        world_set_key("bmplay", 1);
        return;
    }
    const DbcSpot *sp = &DBC_SPOT[r->id - DBC_A_SPOT0];
    if (!dbc_on_field_()) { LOG("[dbgcoop] %s: refused (not on MainField)\n", sp->what); return; }
    dbc_go_(p, sp->pos, sp->deg, sp->what);
}

static void dbc_world_tick(const float p[3]) {
    uint64_t now = GetTickCount64();
    int worst = -1;
    for (int k = 0; k < NET_MAX_PEERS; k++) {
        const NetPeerSlot *sl = &NET.slot[k];
        if (!sl->used || sl->p.st != PEER_LIVE) { DBC.loss[k].have = false; continue; }
        int l = dbc_loss_step(&DBC.loss[k], sl->joined_ms, sl->p.last_seq, sl->st.snap - sl->st.stale, now, DBC_LOSS_WIN_MS);
        if (l > worst) worst = l;
    }
    DBC.loss_now = worst;
    if (DBC.act < 0 || CAMP.page.state != CP_CLOSED || g_loading || TITLE.on) return;
    if (GT.on || WP.run.st != WR_IDLE) {  // (a goto / warp still running: this one waits for it)
        return;
    }
    int i = DBC.act;
    DBC.act = -1;
    dbc_run_(p, i);
}
#endif
