// sora_net_roomnote.h (s292 udpfollow): two small things of the GitHub UDP path (never a Melty room, never netloop).
// Report: recon/s292/S292_HELPER_UDPFOLLOW.md (the UDP lab's "Problems found" 2 and 5, recon/s292/S292_HELPER_UDPLAB.md).
//
// 1. keepalive, live "set netkeepalive 0|1" (compiled default 1 since s311; 0 = the old HELLO interval, untouched).
//    The cause of the leader / noauto / clock flap while a friend loads (VERIFIED from the code + the lab's pc_e1.log 65-83 s):
//    a copy on the title screen or its first loading screen has no feet yet (NET.have_feet false), so net_tick sends it NO
//    SNAP, only HELLOs, and once it sees a live friend those come every NET_HELLO_LIVE_MS (5 s). The friend's peer_tick
//    fades it to PEER_FADING after NET_FADE_MS (2 s) quiet, the next HELLO makes it PEER_LIVE again; every room rule that
//    counts PEER_LIVE (nudp_slot_member -> the leader, noauto's hold, the room clock's guest / leader state) followed it:
//    a flip every ~2 s for as long as the load took (lab: 15-20 s, the leader changed at 66 / 68.5 / 70.5 / 72.5 ... s).
//    It is never the 10 s time-out (a HELLO comes every 5 s). Once the copy is in the world it has feet and sends a SNAP
//    every 50 ms (with NF_LOADING during later loads), so it settles at once.
//    With the key: while we have no feet (and a friend in a slot), our HELLO round runs every NET_HELLO_MS (1 s) instead,
//    under the 2 s fade: the friend keeps us live, no flap. It is the sender's key: a lab sets it on every copy. Nothing
//    else changes (the same HELLO packet, to the same addresses; a Melty room has no HELLO at all).
//    Why not "count a member until its slot times out" (the lab helper's guess): it would also keep a crashed leader the
//    leader for 10 s (the story / clock wait on him), and it needs edits in the handshake file sora_net_udp.h.
//
// 2. "<name> joined the room" / "<name> left the room" on the HUD's net note line (user s292: yes, joined + left, the same
//    style as the other MP notes = sora_warp.h net_hud_say, through nudp_hud). No key (user decision). Joined: a slot's
//    first HELLO that carries his name (a fresh slot; his name is cleaned by net_name_clean = Melty's cleanName rule).
//    Left: that slot's BYE or 10 s time-out, only for a slot we said joined. Our own net off / Sora off / netloop frees the
//    slots without a note. A note waits while another note shows (g_net_note_busy, set by sora_warp.h warp_tick), one at a
//    time, up to NRN_Q waiting; one older than NRN_STALE_MS is dropped (counted). Melty rooms: the mod shows no join / leave
//    note there today (VERIFIED from the code: sora_net.h net_melty_pump only logs "left (Melty room)"); unchanged.
//
// Glue: sora_net.h includes this after sora_net_udp.h (NET, g_net_loop, nudp_hud, NET_HELLO_MS / NET_HELLO_LIVE_MS, LOG).
#pragma once

#define NRN_Q 4              // join / leave notes waiting for the note line
#define NRN_STALE_MS 15000   // GUESS: a note that waited this long is old news: dropped
#define NRN_TEXT_MAX 112     // room notes + one-time UDP 10 s timeout hint (matches sora_warp.h WP.note / NU.hud_pend)

static int g_net_keepalive = 1;  // live netkeepalive (default 1 since s311: lab keepalive PASS, recon/s311/S311_HELPER_KEEPALIVE.md; title-screen room flap gone)
static bool (*g_net_note_busy)(void);  // (sora_warp.h: another note still shows; NULL = never busy)
static struct {
    uint64_t said[NET_MAX_PEERS];  // the slot's joined_ms + 1 when its "joined" note was queued (0 = none)
    struct { char t[NRN_TEXT_MAX]; uint64_t at; } q[NRN_Q];
    int nq;
    bool timeout_hint_said;        // (neon s304-5) one-time UDP 10 s quiet timeout hint emitted this session
    uint32_t joined, left, shown, dropped, timeout_hints;
} NRN;

static bool nrn_path(void) { return NET.on && !NET.melty && !g_net_loop; }

// net_tick's next HELLO round: waiting (nobody live / a target without a slot) = 1 s as ever; else 5 s, or 1 s with the
// key while we send no SNAP (no feet yet: the title / the first load)
static uint64_t nrn_hello_ms(bool waiting) {
    if (waiting) return NET_HELLO_MS;
    return g_net_keepalive && !NET.melty && !NET.have_feet ? NET_HELLO_MS : NET_HELLO_LIVE_MS;
}

static void nrn_push(const char *txt, uint64_t now) {
    if (NRN.nq == NRN_Q) {  // (full: the oldest goes)
        memmove(&NRN.q[0], &NRN.q[1], sizeof NRN.q[0] * (NRN_Q - 1));
        NRN.nq--, NRN.dropped++;
    }
    snprintf(NRN.q[NRN.nq].t, sizeof NRN.q[0].t, "%s", txt);
    NRN.q[NRN.nq++].at = now ? now : 1;
}

// sora_net.h, every HELLO of slot k (cheap when said already)
static void nrn_joined(int k, uint64_t now) {
    if (!nrn_path() || k < 0 || k >= NET_MAX_PEERS) return;
    const NetPeerSlot *s = &NET.slot[k];
    uint64_t j = s->joined_ms + 1;
    if (!s->used || !s->p.name[0] || NRN.said[k] == j) return;
    NRN.said[k] = j, NRN.joined++;
    char h[48];
    snprintf(h, sizeof h, "%.15s joined the room", s->p.name);
    nrn_push(h, now);
}

// sora_net.h, right before net_slot_free(k) of a BYE / a 10 s time-out
static void nrn_left(int k, uint64_t now) {
    if (k < 0 || k >= NET_MAX_PEERS) return;
    const NetPeerSlot *s = &NET.slot[k];
    bool said = NRN.said[k] && NRN.said[k] == s->joined_ms + 1;
    NRN.said[k] = 0;
    if (!said || !nrn_path()) return;
    NRN.left++;
    char h[48];
    snprintf(h, sizeof h, "%.15s left the room", s->p.name[0] ? s->p.name : "A friend");
    nrn_push(h, now);
}

// (neon s304-5) sora_net.h, right before net_slot_free(k) of a 10 s quiet timeout (never BYE, never Melty, never netloop):
// one-time HUD hint per UDP session so a player knows to check Tailscale / Windows Firewall.
static void nrn_timeout_hint(int k, uint64_t now) {
    if (!nrn_path() || NRN.timeout_hint_said || k < 0 || k >= NET_MAX_PEERS) return;
    const NetPeerSlot *s = &NET.slot[k];
    NRN.timeout_hint_said = true;
    NRN.timeout_hints++;
    char h[NRN_TEXT_MAX];
    snprintf(h, sizeof h, "No answer from %.15s: check Tailscale is on and the firewall allowed Savage Wind",
             s->p.name[0] ? s->p.name : "a friend");
    nrn_push(h, now);
}

static void nrn_session_end(void) { NRN.timeout_hint_said = false; }

// once a net_tick: the oldest waiting note, when the note line is free
static void nrn_tick(uint64_t now) {
    while (NRN.nq && now >= NRN.q[0].at && now - NRN.q[0].at > NRN_STALE_MS) {
        memmove(&NRN.q[0], &NRN.q[1], sizeof NRN.q[0] * (NRN_Q - 1));
        NRN.nq--, NRN.dropped++;
    }
    if (!NRN.nq || (g_net_note_busy && g_net_note_busy())) return;
    if (!g_nudp_hud && NU.hud_pend[0]) return;  // (no note line yet and another note waits for it: ours would take its place)
    LOG("[net] room note: %s\n", NRN.q[0].t);
    nudp_hud(NRN.q[0].t);
    NRN.shown++;
    memmove(&NRN.q[0], &NRN.q[1], sizeof NRN.q[0] * (NRN_Q - 1));
    NRN.nq--;
}

static void nrn_diag(void) {
    LOG("[net] room notes: joined %u, left %u, shown %u, dropped %u, waiting %d; keepalive %s\n", NRN.joined, NRN.left, NRN.shown,
        NRN.dropped, NRN.nq, g_net_keepalive ? "on" : "off (set netkeepalive 1)");
}

// live "set netkeepalive <v>": true = ours
static bool nrn_live_set(const char *key, int v) {
    if (strcmp(key, "netkeepalive")) return false;
    if (g_net_keepalive == (v != 0)) return true;
    g_net_keepalive = v != 0;
    LOG("[net] keepalive %s\n", g_net_keepalive ? "on: on the title / loading screen (no SNAP yet) our HELLOs go every 1 s, so a friend keeps us live (no leader / noauto / clock flap)"
                                                 : "off: HELLOs every 5 s once a friend is here, as before (set netkeepalive 1)");
    return true;
}
