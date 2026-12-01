// sora_net_udp.h (s292 mpcore, GitHub multiplayer phase 1a, docs/GITHUB_MP_PLAN_2026-11-27.md A1-A4): the mod's own UDP
// path as a ROOM, for the GitHub releases (Tailscale / LAN). A Melty room (NET.melty) never comes here: every function
// below that the Melty path could reach checks NET.melty first and does exactly what it did before.
// Included by sora_net.h right after net_send_all (needs NET, net_slot_at, net_send_to, LOG); the pure parts are
// sora_net_rel.h (frames, room key, reliable windows), sora_noise.h (the crypto) and sora_net_room.h (leader, story copy,
// room time). -DSORA_NO_UDPNET (the single-player package) leaves all of it out: sora_net_udp_off.h has the stubs.
//
// A3 ROOM KEY: env SAVAGEWIND_SORA_NET_KEY (a passphrase; the same on every copy; live "net key <passphrase>" for the lab).
//   No key = this copy sends nothing to anyone and takes nothing (every packet counted): no peers. One log line + one HUD
//   line when net goes on. (s292 crypt, NET_UDP_VERSION 16; s293 mpsec5: 17) With a key: a Noise_IXpsk2 handshake per
//   direction of each pair of copies (each copy has its own static X25519 key, made at its first handshake, new every run),
//   then every frame ChaCha20-Poly1305 under that direction's own key (sora_noise.h, sora_net_rel.h). A key of 12+ characters
//   only (s293: a shorter env / live key is refused, said in the log + HUD). IDENTITY (s293 mpsec5 F4): a slot belongs to the
//   static key that made it (nudp_slot_bind); a packet from an address whose static key is another copy's than its slot's,
//   or naming the player id of another copy's slot, is refused (nudp_id_claim); our frames to a slot go only under a key
//   whose handshake proved that slot's static key (nudp_tx_ready). A frame of
//   a wrong room key fails its MAC: dropped + counted, and "someone with a wrong room key tried to join" is said at most
//   once a minute per address (log) / once a minute (HUD). No LAN broadcast with a key (sora_net.h net_send_hellos): pins only.
// A1 RELIABLE: what Melty's room sends as a reliable event (every type but HELLO, SNAP, BYE, ESYNC, SHOTS, RUNES, OBJS,
//   RTIME: runtime/melty/sora_melty.cpp sora_melty_send's split) goes to a peer with a slot as a reliable frame: resent
//   every 200 ms until acked, given up after 10 s, delivered in order and once. Live "set netrel 0" = every packet once as
//   before (the room features below stay off then: they need Melty's promise). "set netrellog 1" = its lines.
// A2 ROOM: "a UDP room" = net on + a room key + netrel 1 + udproom 1 (live "set udproom 0" = the Melty-only features stay
//   Melty-only as before) + not the solo build / loopback. In a room the features that asked for a Melty room run as in
//   one (net_room_up / net_room_path in sora_net.h: netloot, netobjs / movers / nethorse / bump, nopause, networld (still
//   its own key, default OFF), the room clock (SAVAGEWIND_SORA_MCLOCK=1 / "set mclock 1", as outside Melty before)).
//   The room's story + leader are the nroom_* calls (sora_melty_story_*'s shape, below): Melty's in a Melty room, else
//   this file's (sora_net_room.h). Leader = the lowest player id among the room's MEMBERS (live); a joiner gets the
//   leader's whole story and is a member from then on (NST_MEMBER to every peer). A copy that sees no member for
//   NUDP_FOUND_MS (5 s, alone or with fresh peers: copies that start together) founds the room. Until then it leads nothing.
//   So a copy coming back with a low id does not wipe the room's story / time: it takes the room's copy first.
// A4 VERSION: frames carry NET_UDP_VERSION 17 (s292 mpsec: 14 = the replay trailer; mpsec3: 15 = the H cookie and the C frame;
//   s292 crypt: 16 = Noise + ChaCha20-Poly1305; s293 mpsec5: 17 = Noise IXpsk2 (a static key per copy); the inner packets
//   keep NET_VERSION 12 = Melty's, byte for byte); message 1
//   carries our release id in plain text (SAVAGEWIND_SORA_NET_RELEASE, else the "version" of <SORA_ROOT>/manifest.json, else
//   "dev"). Another release = one log line + "Friend runs X, you run Y" on the HUD (same NET_UDP_VERSION: still played);
//   another NET_UDP_VERSION or an old raw "SN" packet (0.2.3 and older) = not taken, said once per address.
#pragma once
#include "sora_net_rel.h"
#include "sora_net_room.h"

// (s292 mpsec2, review M1) two tables: NUDP_HS small per-address entries (our key + session towards the address, his key +
// replay window towards us, our handshake: ~600 bytes each) and NUDP_PEERS reliable windows (NRel, ~390 KB each), which only
// an address that sends / takes reliable packets (a slot, a 2nd address of one) holds. Entries: pins + learned targets
// (NET_TG_MAX 8) + slots (NET_MAX_PEERS) + 2nd addresses (12) <= 23 < NUDP_HS, so a stranger never evicts one of those
// ("protected"): he gets a free or a stranger's entry, else nothing.
#define NUDP_PEERS (NET_MAX_PEERS + 1)
#define NUDP_HS 32
// (s292 mpsec3, re-review N1 + N2) our answer to a frame we cannot take as it is (a message 1 without the cookie of its address,
// a frame of a session we have no key for, a frame of a live session from another address) is a C frame: a cookie for HIS
// address, signed with the room key, naming his session; it starts or replaces nothing at the copy it reaches. Budgets:
#define NUDP_ANS_LIVE_MS 200  // to an address with an entry of ours that has his key / a slot / a pin, or for a live session that moved: 5 a second
#define NUDP_ANS_IP 2         // (N2) to strangers: at most 2 a second per source IP (one PC cannot use the whole budget)
#define NUDP_ANS_ALL 16       // and at most 16 a second to all strangers together (each 33 bytes, smaller than every frame that earns one)
                              // (s292 mpsec4, re-review 3 R5, ACCEPTED limit) with false source addresses this total can be used up, so a
                              // friend we do not pin joins late while that lasts; pins, slots and keyed entries never use it: pin your friends
#define NUDP_CK_MS 16000      // a cookie is made for this time bucket: good for 16 to 32 s
#define NUDP_CKR_MS 50        // our message 1 / proof (V) in answer to a C: at most one per 50 ms per address
#define NUDP_MOVE_MS 500      // (N1) a session moves to a new address (proven by its cookie) only when NOTHING was taken at its address for 500 ms
                              // GUESS: a live copy sends a SNAP every NET_SNAP_MS (50 ms), so 10 in a row lost = gone; a moved port rejoins in ~0.5-0.7 s
// (s293 mpsec6, review 2 N1) ONE handshake budget for EVERY address, pins and slots too (as WireGuard: its handshake answers
// are rate-limited per source address, a token bucket, and under load only cheap work is done). Answering a message 1 costs us
// 5 X25519 (sora_noise.h nns_w2; its sender none: Noise does not sign message 1), a Y 2 (nns_r2), a C or a MAC check none.
// Measured (sb/s293/mpsec6, poc5 hflood): 1024 cookie-good message 1 in one tick took 415 ms with no budget for a slot.
#define NUDP_BIND_ALL 16      // (re-review note; s292 crypt: = X25519 work) at most 16 handshakes answered a second, all addresses together
#define NUDP_HS_IP_MS 250     // (mpsec6) and per source IP one every 250 ms (4 a second, a burst of NUDP_HS_IP_BURST): GCRA, below
#define NUDP_HS_IP_BURST 4    //   (a real copy sends one message 1 per handshake, again every 250 ms only while no Y came: that is the
                              //   SAME message 1, answered from NU.hp without X25519 (hs_dup); 4 new ones a second is 4 handshakes)
#define NUDP_YBAD_N 4         // (mpsec6) failed Y per entry in one second; the rest of that second's Y are dropped before any X25519
#define NUDP_X_TICK 32        // (mpsec6) X25519 operations per tick for handshake work (an answer 5, a Y 2): the rest waits for the
                              // sender's resend (250 ms); 32 = 6 answers + a Y, ~2.6 ms at the measured 0.08 ms per X25519
#define NUDP_HP_IP 3          // (mpsec6) waiting handshakes per source IP: his next one replaces his oldest (a flood from one PC
                              // never pushes another copy's waiting handshake out of the NUDP_HP places; 3: a lab of 4 copies on one PC)
#define NUDP_CTR_END 0xFFFF0000u  // (L4) our frame counter on a key this far: a new handshake (the old key runs on until it is done)
#define NUDP_CTR_STOP 0xFFFFFF00u // never a frame past this on one key (the nonce never repeats): nothing sent until the new key
                                  // (s293 mpsec5 F6: nudp_ctr itself refuses past it; 255 left before the u32 ends >= one pump round's
                                  // NUDP_RESEND_PER_TICK + 1 ack + a tick's sends checked one by one)
#define NUDP_HP 8             // (s292 crypt) handshakes answered and waiting for his first frame (responder side)
#define NUDP_HP_MS 20000      // a waiting handshake lives this long
#define NUDP_HI_MS 20000      // our message 1 is sent again (every 250 ms the first 2 s, then every second) this long, then a new one
#define NUDP_HI_RESEND_MS 250
#define NUDP_ESEEN 64         // the e keys of the last 64 messages 1 answered: a recorded one sent again is refused
#define NUDP_Y_MS 100         // a waiting handshake's Y sent again (his message 1 again: ours was lost) at most this often
#define NUDP_NOKEY_MS 1000    // at most one new handshake a second because he said he has no key for ours
#define NUDP_DEAF_MS 10000    // (s293 mpsec6 N5) we send, nothing comes back this long: a new handshake (WireGuard: 15 s; = the slot's 10 s quiet)
#define NUDP_REKEY_MS 600000  // GUESS (forward secrecy window): a key 10 minutes old is replaced while he plays (WireGuard: 2 min)
#define NUDP_RESEND_PER_TICK 64
#define NUDP_READ_PER_TICK 1024  // (s292 mpsec4) datagrams nudp_recv reads in one tick, all calls together
#define NUDP_IDLE_MS 30000
#define NUDP_NOTE_MS 60000
#define NUDP_NOTE_ALL_MS 1000  // (s292 review M2) all addresses together: at most one refused / no-key line this far apart
#define NUDP_ASK_FAST_MS 1000
#define NUDP_ASK_MS 3000
#define NUDP_FOUND_MS 5000   // GUESS: no member in sight this long = we found the room (a member says so within a round trip of seeing us)
#define NUDP_RESYNC_MS 2000
#define NUDP_MEMBER_MS 3000  // a guest without the leader's copy says so in its time ask; the leader sends it again this far apart

static int g_net_rel = 1;      // live netrel: the reliable layer on the UDP path (default 1)
static bool g_net_rel_log;     // live netrellog: give-ups / full window / resets / story / handshake lines
static int g_net_udproom = 1;  // live udproom: the Melty-only features also run in a UDP room (default 1)
static void (*g_nudp_hud)(const char *);  // (sora_warp.h warp_tick sets it to net_hud_say; NULL = the log only)
#ifdef NET_UDP_TEST_HOOKS
static bool g_nudp_raw;  // (host tests only: the s291 UDP path, no frame / key / room: net_glue_test's raw packets)
#define NUDP_RAW() g_nudp_raw
#else
#define NUDP_RAW() false
#endif

// one address. tx = our direction (our key towards him, made by OUR handshake: we are its initiator); rx = his direction (his
// key towards us, made by HIS handshake: we answered it). Each direction is its own Noise handshake, so two copies that start
// at once never collide and either side renews its own key alone. Key bytes are wiped when an entry goes (nudp_free).
typedef struct {
    bool used, rel_said, ver_said, old_said;
    bool member; uint32_t his_run;  // (A2: he said NST_MEMBER in his current run towards us; his run id = his handshake's: a new one = not known)
    uint32_t run;           // (s292 crypt) our run id towards this address (random per entry): our reliable stream, in our message 1
    bool tx_ok; uint8_t txk[NNS_KEY]; uint32_t tx_sess, tx_ctr; uint64_t tx_at;  // our key, its session (our frames' head), counter, when made
    bool hi_on; NuhInit hi; uint32_t hi_sess; uint8_t hi_noise[NUF_H_NOISE]; uint64_t hi_at, hi_sent, rekey_at;  // our handshake in progress
    bool rx_ok; uint8_t rxk[NNS_KEY]; NRep rep;  // his key towards us; its session = rep.sess, its window
    uint32_t echo;          // his session we name in our frames' to_sess (0 = none yet)
    uint32_t ip; uint16_t port;
    uint64_t last, gave_said;  // last: his last frame we took (made: when the entry was made)
    uint64_t seen, ans_at;     // seen: his last taken frame or our last send (who gives way); ans_at: our last C to it
    char rel[NUF_REL_MAX + 1];
    uint8_t ri;             // (s292 mpsec2 M1) its reliable window = NU.rel[ri - 1]; 0 = none
    uint64_t ck;            // (s292 mpsec3) the cookie HE gave us for our address (his last C): our H / V frames to him carry it
    uint64_t ck_at, mv_at;  // our last H / V in answer to his C; our last C for this session from another address (he moved)
    // (s293 mpsec5 F4) the static keys: rs = his (from his message 1 of the key in rx, proven by his first frame that opened);
    // tx_rs = the one that answered OUR handshake (proven by its Y). A slot is bound to one (nudp_slot_bind)
    bool rs_set, tx_rs_set; uint8_t rs[NNS_DH], tx_rs[NNS_DH]; uint64_t id_at;  // (id_at: our last re-handshake for a slot's other key)
    uint64_t yb_at; uint32_t yb_n;  // (s293 mpsec6 N1) failed Y from this address in the second that began at yb_at
    uint64_t sent_at, deaf_at;      // (s293 mpsec6 N5) our last frame to it; our last new handshake because nothing came back
    uint64_t idc_at;                // (s293 mpsec6 N6) our last C "id taken" to it
} NudpPeer;
// (s292 crypt) a message 1 we answered: his key towards us, waiting for his first frame from an address that showed its cookie
typedef struct {
    bool used; uint32_t sess, run; uint8_t key[NNS_KEY], rs[NNS_DH]; uint64_t e8; NRep rep;  // (rs: his static key, s293 mpsec5)
    uint8_t y[NUF_Y_LEN]; uint64_t at, y_at[2], c_at;  // (y_at: the last Y to ip[i])
    uint32_t ip[2]; uint16_t port[2]; int nproven;  // the addresses his message 1 came from with their cookie
    char rel[NUF_REL_MAX + 1];
} NudpPend;
#define NUDP_TX_SESS(e) ((e)->tx_sess)
#define NUDP_REL(e) ((e)->ri ? &NU.rel[(e)->ri - 1] : (NRel *)NULL)
static struct {
    bool key_read, on_said, nokey_hud, rnd_said, key_short;  // (key_short: s293 mpsec5, the key given was under NKEY_MIN: refused)
    NetKey key;
    bool release_read; char release[NUF_REL_MAX + 1];
    NudpPeer p[NUDP_HS];
    NudpPend hp[NUDP_HP];                               // (s292 crypt) answered handshakes waiting for his first frame
    uint64_t eseen[NUDP_ESEEN]; uint32_t ieseen;        // (s292 crypt) the e keys of the last messages 1 answered
    NRel rel[NUDP_PEERS]; uint8_t rel_own[NUDP_PEERS];  // (s292 mpsec2 M1) the reliable windows; rel_own = the entry's index + 1 (0 = free)
    uint64_t ans_all_at; uint32_t ans_all_n;            // (H1) the answers to strangers in this second
    struct { uint32_t ip; uint64_t at; uint32_t n; } ansip[32];  // (s292 mpsec3 N2) the answers per source IP in its second
    uint64_t bind_at; uint32_t bind_n;                  // (mpsec3) handshakes answered in this second (s293 mpsec6: every address)
    struct { uint32_t ip; uint64_t tat; } hsip[32];     // (s293 mpsec6 N1) per source IP: the GCRA's next allowed time (+ the burst)
    uint64_t xw_at; uint32_t xw_n;                      // (s293 mpsec6 N1) X25519 operations done in the tick of time xw_at
    bool ck_set; uint8_t ck_key[NNS_KEY];               // the cookie key: OS random bits of this run (never sent, never logged)
    bool sk_set; uint8_t sk[NNS_DH], spub[NNS_DH];      // (s293 mpsec5 F4) THIS copy's static X25519 key: made once per run (never sent but
                                                        // its public half; never logged; nudp_reset_all keeps it: one identity per run)
    uint64_t id_said_at; uint32_t id_quiet;             // (s293 mpsec5) the identity refusal lines: one a second at most, the rest counted
    uint32_t free_gen;                                  // (s292 mpsec4) raised by every nudp_free
    uint64_t rd_at; uint32_t rd_n;                      // (s292 mpsec4, re-review note) datagrams read in this tick (NUDP_READ_PER_TICK)
    struct { uint32_t ip; uint16_t port; uint64_t at; } note[8]; int nnote, inote;  // per-address notices (wrong key / no key here): entries used (<= 8), the next one to reuse
    uint64_t note_all_at; uint32_t note_quiet, note_quiet_said;  // (s292 review M2) the global budget's last line; lines not written (net diag)
    uint64_t hud_at;
    char hud_pend[112];
    uint32_t salt;
    uint32_t rp_why[8];  // (s292 mpsec) refused transport frames by verdict (NREP_*)
    uint64_t now;  // the tick's time (net_tick's now: nudp_recv / nudp_pump), so the windows run on the same clock as the tick
    struct { uint32_t tx, rx, nokey_tx, nokey_rx, badtag, oldsn, otherver, bad, junk, acks_tx, acks_rx, full, gaveup, resent,
             story_rx, story_bad, story_off, story_notlead, rt_rx, noslot, replay,
             unbound, ans, ans_quiet, unknown, hs_full, renew, jumps,
             c_rx, c_bad, c_stale, bound, bind_quiet, sess_live, elsewhere, moved, mv_wait, relay, ring,
             took_over, follow, follow_no, rd_cap,
             hs_tx, hs_rx, hs_dup, hs_replay, hs_bad, hs_ck, y_rx, y_bad, keyed, unproven, wait_tx, bad_aead, nokey_c, rekey_age, rnd_fallback,
             nokey_quiet, ctr_stop, id_bind, id_other, id_claim, id_tx, id_nokey,
             hs_ip, x_quiet, y_quiet, hp_ip, deaf, id_fixed, id_mine, id_echo, idc_tx, idc_rx, reroll, reroll_no,
             rt_unasked, rt_jump, ck_gate, lead_quiet; } st;
             // (s293 mpsec6: message 1 not answered: its IP's budget (N1) / the tick's X25519 budget; Y dropped (his address's
             // failed-Y budget); a waiting handshake replaced by the same IP's newer one; new handshakes because ours sent and
             // nothing came back for NUDP_DEAF_MS (N5); packets refused: a slot's fixed player id not named (N2) / our own id
             // named by another copy / our own packets back; C "id taken" sent / taken (N6); our id re-rolled / a re-roll refused;
             // room time answers we did not ask for / jumps refused; clock values refused by the gate; leader lines not written)
             // (s293 mpsec5: frames of an unknown session from an address we did not choose: no answer (F3); frames not sent at the
             // counter's stop (F6); slots bound to a static key; packets refused: another static key than the slot's / a live
             // player's id claimed from another static key / packets not sent: the key towards a slot answered by another static
             // key; packets of a keyed path without his static key)
             // (s292 crypt: messages 1 sent / answered / again (same e) / refused (an e seen before, a live session's) / bad / without
             // the cookie of their address; Y taken / not ours; our keys made; frames of a waiting handshake from an address not
             // proven yet; packets not sent while our key is being made; transport frames whose tag failed; C "no key" sent;
             // keys renewed by age; random bytes not from the OS. unbound = frames of a session we have no key for; bound = his
             // keys taken into use; renew = handshakes at the counter end; ring = handshakes because he had no key for ours)
             // (s292 mpsec4: his session taken here from a quiet entry at another address (R1); slots moved to his live address /
             // packets of a silent slot's 2nd address not taken (R1); ticks that hit the read budget)
             // (s292 mpsec3: C frames taken / not ours / stale; bindings made / not (16 a second); bindings refused: his session is
             // live at another address; frames for a session of ours from another address; sessions moved; moves waiting; 2nd
             // copies from another address of a frame already seen)
    // the room (A2)
    NRoomStory story;
    NRoomTime time;
    bool leader_known; uint8_t leader;
    bool synced; uint8_t synced_from;       // a guest: the whole copy of this leader came
    bool syncing; uint8_t sync_from;        // a BEGIN of this sender is in progress
    uint64_t sent_j[NET_MAX_PEERS];         // (the leader) the slot's joined_ms + 1 our copy went to
    uint64_t sync_at[NET_MAX_PEERS];        // (the leader) when a guest's ask last got our copy again (NUDP_RESYNC_MS apart)
    uint16_t seq_story, seq_rt;
    uint64_t next_ask; int asks;
    bool member; uint64_t found_at;         // we are in the room (founded it / have a leader's copy); since when no member is seen
    uint64_t mem_j[NET_MAX_PEERS];          // the slot's joined_ms + 1 our NST_MEMBER went to
    uint64_t mem_at[NET_MAX_PEERS];         // when it went last (again every NUDP_MEMBER_MS: one that came before he knew us was dropped)
    // (s293 mpsec6 N2) the leader by static key, its bounds
    uint8_t leader_key[NNS_DH];             // the static key of the leader we saw last (leader_known): a change = a new leader
    uint64_t lead_said_at; uint32_t lead_quiet;  // the "room: leader" line: one a second at most
    uint64_t reroll_at; int reroll_n;       // our last id re-roll; re-rolls this session (NUDP_REROLL_MAX)
    double ask_t0[4]; int ask_w;            // our last room time asks (t0 = our ms when sent): only an answer to one of them is taken
    bool rt_ever; uint64_t rt_jump_at;      // a room time was taken this session; the last time a new leader's moved it more than NRT_RTT_MAX
    struct { bool have; double at, hour, rate, drift; int moons; uint64_t win_at, jump_at, moon_at, drift_at; int win_n; } ckg;  // the clock gate's last value
} NU;

static uint32_t nudp_rand32(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    uint64_t x = (uint64_t)t.QuadPart ^ GetTickCount64() * 0x9E3779B97F4A7C15ull ^ (uint64_t)(++NU.salt) * 0xBF58476D1CE4E5B9ull ^ (uint64_t)(uintptr_t)&t;
    x ^= x >> 31, x *= 0x94D049BB133111EBull, x ^= x >> 29;
    return (uint32_t)x | 1;
}
// (s292 mpsec4, re-review R6) n random bytes from the OS: Windows BCryptGenRandom (bcrypt.dll, loaded at run time: no new link
// library), Linux getrandom, else /dev/urandom. true = all n came from the OS; false = none could be read
#ifndef _WIN32
#include <sys/random.h>
#endif
#define NUDP_OS_RANDOM 1  // (the host tests: this tree has nudp_os_random)
static bool nudp_os_random(uint8_t *b, int n) {
#ifdef _WIN32
    typedef LONG(WINAPI * GenRandom)(void *, unsigned char *, ULONG, ULONG);
    static GenRandom fn;
    static bool tried;
    if (!tried) {
        tried = true;
        HMODULE h = LoadLibraryA("bcrypt.dll");
        if (h) fn = (GenRandom)(void *)GetProcAddress(h, "BCryptGenRandom");
    }
    return fn && fn(NULL, b, (ULONG)n, 0x00000002u /* BCRYPT_USE_SYSTEM_PREFERRED_RNG */) >= 0;
#else
    int got = 0;
    while (got < n) {
        ssize_t r = getrandom(b + got, (size_t)(n - got), 0);
        if (r <= 0) break;
        got += (int)r;
    }
    if (got == n) return true;
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) return false;
    size_t r = fread(b, 1, (size_t)n, f);
    fclose(f);
    return r == (size_t)n;
#endif
}
// (s292 crypt) key material (X25519 private keys, the cookie key): the OS's bytes, hashed with clock bits (never weaker than
// either). No OS random = clock bits only: counted + one log line (a guessable e key would let a recording be opened)
static void nudp_random(uint8_t *b, int n) {
    uint8_t os[64], mix[16];
    bool ok = n <= 64 && nudp_os_random(os, n);
    for (int i = 0; i < 4; i++) nuf_w32(mix + 4 * i, nudp_rand32());
    if (!ok) {
        memset(os, 0, sizeof os), NU.st.rnd_fallback++;
        if (!NU.rnd_said) NU.rnd_said = true, LOG("[net] WARNING: no random bytes from the OS: the room's keys use clock bits only (weak)\n");
    }
    crypto_blake2b_keyed(b, (size_t)n, mix, sizeof mix, os, (size_t)(n <= 64 ? n : 64));
    crypto_wipe(os, sizeof os), crypto_wipe(mix, sizeof mix);
}
// (s293 mpsec5 F4, the user's "per-copy identity") this copy's static X25519 key: made from the OS's random bytes the first time
// a handshake needs it, then the same for the whole run (a restart = a new one). -> the private half (NU.spub = the public)
static const uint8_t *nudp_static(void) {
    if (!NU.sk_set) {
        nudp_random(NU.sk, NNS_DH);
        crypto_x25519_public_key(NU.spub, NU.sk);
        NU.sk_set = true;
    }
    return NU.sk;
}

// ---- the room key + the release id ----
static void nudp_key_read(void) {
    if (NU.key_read) return;
    NU.key_read = true;
    const char *k = getenv("SAVAGEWIND_SORA_NET_KEY"), *p;
    NU.key_short = nkey_too_short(k);
    if (NU.key_short) {
        nkey_wipe(&NU.key);
        LOG("[net] the room key (SAVAGEWIND_SORA_NET_KEY) is too short: %u characters, %d or more needed (the installer's Make one gives "
            "kairi-xxxx-xxxx-xxxx): this copy joins nobody\n", (unsigned)nkey_trim(k, &p), NKEY_MIN);
    } else if (!nkey_derive(&NU.key, k) && nkey_trim(k, &p))
        LOG("[net] the room key could not be made (64 MiB for Argon2 not available): this copy joins nobody\n");
}
static bool nudp_keyed(void) { nudp_key_read(); return NU.key.set; }
static const char *nudp_release(void) {
    if (NU.release_read) return NU.release;
    NU.release_read = true;
    char text[2048] = "", got[NUF_REL_MAX + 1] = "";
    const char *e = getenv("SAVAGEWIND_SORA_NET_RELEASE"), *src = NULL;
    if (e && *e) src = e;
    else {
        const char *root = getenv("SORA_ROOT");
        if (root && *root) {
            char path[600];
            size_t n = strlen(root);
            bool sep = n && (root[n - 1] == '/' || root[n - 1] == 0x5c);  // (0x5c: a backslash)
            snprintf(path, sizeof path, "%s%smanifest.json", root, sep ? "" : "/");
            FILE *f = fopen(path, "rb");
            if (f) {
                size_t r = fread(text, 1, sizeof text - 1, f);
                text[r] = 0;
                fclose(f);
                const char *k = strstr(text, "\"version\"");
                if (k) {
                    k += 9;
                    while (*k == ' ' || *k == '\t' || *k == '\r' || *k == '\n') k++;
                    if (*k == ':') {
                        k++;
                        while (*k == ' ' || *k == '\t' || *k == '\r' || *k == '\n') k++;
                        if (*k == '"') src = k + 1;
                    }
                }
            }
        }
    }
    int n = 0;
    for (const char *q = src; q && *q && *q != '"' && n < NUF_REL_MAX; q++)
        if (nuf_rel_char(*q)) got[n++] = *q;
    got[n] = 0;
    snprintf(NU.release, sizeof NU.release, "%s", n ? got : "dev");
    return NU.release;
}

static void nudp_hud(const char *txt) {
    if (g_nudp_hud) g_nudp_hud(txt), NU.hud_pend[0] = 0;
    else snprintf(NU.hud_pend, sizeof NU.hud_pend, "%s", txt);
}

// ---- per-address state ----
// (s292 mpsec2) an address we chose to talk to: a pin / learned target or a 2nd address of a live player (sora_net.h; the
// host tests without sora_net.h have their own). With a slot address these are "protected": a stranger never evicts them.
static bool nudp_wanted(uint32_t ip, uint16_t port);
static NudpPeer *nudp_find(uint32_t ip, uint16_t port) {
    for (int i = 0; i < NUDP_HS; i++) if (NU.p[i].used && NU.p[i].ip == ip && NU.p[i].port == port) return &NU.p[i];
    return NULL;
}
static void nudp_rel_drop(NudpPeer *e) {  // its reliable window is free again (what was in flight goes)
    if (e->ri && e->ri <= NUDP_PEERS) NU.rel_own[e->ri - 1] = 0;
    e->ri = 0;
}
static void nudp_tx_wipe(NudpPeer *e) { crypto_wipe(e->txk, sizeof e->txk), e->tx_ok = false; }
static void nudp_hi_wipe(NudpPeer *e) { crypto_wipe(&e->hi, sizeof e->hi), crypto_wipe(e->hi_noise, sizeof e->hi_noise), e->hi_on = false; }
static void nudp_rx_wipe(NudpPeer *e) { crypto_wipe(e->rxk, sizeof e->rxk), e->rx_ok = false; }
// (s292 crypt) an entry goes: its keys + handshake wiped (the whole entry); (s292 mpsec4 R3) free_gen raised
static void nudp_free(NudpPeer *e) { nudp_rel_drop(e), crypto_wipe(e, sizeof *e), NU.free_gen++; }
static void nudp_hp_free(NudpPend *p) { crypto_wipe(p, sizeof *p); }
static bool nudp_protected(const NudpPeer *e) {
    const NRel *r = NUDP_REL(e);
    return net_slot_at(e->ip, e->port) >= 0 || nudp_wanted(e->ip, e->port) || (r && nrel_inflight(r));
}
// a new entry for ip:port: a free one, else the quietest that is not protected (stranger = false: our own send, also takes
// the quietest of all when every one is protected; never happens: <= 23 protected of NUDP_HS). NULL = none for a stranger.
static NudpPeer *nudp_entry_new(uint32_t ip, uint16_t port, uint64_t now, bool stranger) {
    int pick = -1;
    for (int i = 0; i < NUDP_HS && pick < 0; i++) if (!NU.p[i].used) pick = i;
    if (pick < 0)
        for (int i = 0; i < NUDP_HS; i++)
            if (!nudp_protected(&NU.p[i]) && (pick < 0 || NU.p[i].seen < NU.p[pick].seen)) pick = i;
    if (pick < 0 && !stranger)
        for (int i = 0; i < NUDP_HS; i++)
            if (net_slot_at(NU.p[i].ip, NU.p[i].port) < 0 && (pick < 0 || NU.p[i].seen < NU.p[pick].seen)) pick = i;
    if (pick < 0) return NULL;
    NudpPeer *e = &NU.p[pick];
    if (e->used) nudp_free(e);
    memset(e, 0, sizeof *e);
    e->used = true, e->ip = ip, e->port = port, e->last = e->seen = now;
    e->run = nudp_rand32();
    return e;
}
// (the glue's own sends and the host tests: find or make, never NULL while a non-slot entry exists)
static NudpPeer *nudp_peer(uint32_t ip, uint16_t port, uint64_t now) {
    NudpPeer *e = nudp_find(ip, port);
    return e ? e : nudp_entry_new(ip, port, now, false);
}
// its reliable window, made when first needed (a slot's reliable send, a reliable frame we take): a free one, else the one of
// the quietest address that is not a slot (a slot always gets one: NUDP_PEERS > NET_MAX_PEERS). NULL = none (all slots).
// Our stream id in it = our run id towards that address (a new key keeps it: s292 crypt)
static NRel *nudp_rel_get(NudpPeer *e) {
    if (e->ri) return &NU.rel[e->ri - 1];
    int w = -1;
    for (int i = 0; i < NUDP_PEERS && w < 0; i++) if (!NU.rel_own[i]) w = i;
    if (w < 0) {
        int best = -1;
        for (int i = 0; i < NUDP_PEERS; i++) {
            NudpPeer *o = &NU.p[NU.rel_own[i] - 1];
            if (net_slot_at(o->ip, o->port) >= 0) continue;
            if (best < 0 || o->seen < NU.p[NU.rel_own[best] - 1].seen) best = i;
        }
        if (best < 0) return NULL;
        NU.p[NU.rel_own[best] - 1].ri = 0;
        w = best;
    }
    NU.rel_own[w] = (uint8_t)(e - NU.p + 1);
    e->ri = (uint8_t)(w + 1);
    nrel_reset(&NU.rel[w], e->run);
    return &NU.rel[w];
}
// a slot freed (BYE / 10 s quiet / net off): his reliable state goes; a later talk starts new handshakes both ways
static void nudp_forget(uint32_t ip, uint16_t port) {
    NudpPeer *e = nudp_find(ip, port);
    if (e) nudp_free(e);
}
// (s293 mpsec6, review 2 N5) slot k frees (sora_net.h net_slot_free): as nudp_forget, but when the key at its address is already
// ANOTHER copy's (his copy restarted there inside the slot's 10 s: its new handshake was taken, its packets refused as "not
// this slot's copy"), that key stays: his packets make a new slot at once (before: it was wiped with the old slot, and his
// frames were then of "a session we have no key for", unanswered for an address we did not pin: he never came back).
// What belonged to the old copy goes: the reliable window, our key towards the old copy, the room membership.
static void nudp_forget_slot(int k) {
    if (k < 0 || k >= NET_MAX_PEERS || !NET.slot[k].used) return;
    const NetPeerSlot *sl = &NET.slot[k];
    NudpPeer *e = nudp_find(sl->ip, sl->port);
    if (!e) return;
    if (NET.melty || NUDP_RAW() || !sl->sk_set || !e->rx_ok || !e->rs_set || crypto_verify32(e->rs, sl->sk) == 0) { nudp_free(e); return; }
    nudp_rel_drop(e);
    if (e->tx_ok && !(e->tx_rs_set && crypto_verify32(e->tx_rs, e->rs) == 0)) nudp_tx_wipe(e);  // (made with the old copy)
    e->member = false;
    if (g_net_rel_log) {
        char t[16];
        LOG("[net] %s:%u: its old slot went; the new copy there keeps its key (it joins as new now)\n", net_ip_txt(e->ip, t), e->port);
    }
}
static void nudp_reset_all(void) {
    for (int i = 0; i < NUDP_HS; i++) if (NU.p[i].used) nudp_free(&NU.p[i]);
    for (int i = 0; i < NUDP_HP; i++) nudp_hp_free(&NU.hp[i]);
    memset(NU.rel_own, 0, sizeof NU.rel_own);
    memset(NU.eseen, 0, sizeof NU.eseen), NU.ieseen = 0;
    crypto_wipe(NU.ck_key, sizeof NU.ck_key), NU.ck_set = false;  // (s292 mpsec3: a new cookie key; cookies given before are void)
}
// (s292 crypt) the entry that holds his key for session `sess` (his frames' head), wherever it lives; NULL = none
static NudpPeer *nudp_by_rx(uint32_t sess) {
    if (!sess) return NULL;
    for (int i = 0; i < NUDP_HS; i++) if (NU.p[i].used && NU.p[i].rx_ok && NU.p[i].rep.sess == sess) return &NU.p[i];
    return NULL;
}
static NudpPend *nudp_hp_find(uint32_t sess) {
    if (!sess) return NULL;
    for (int i = 0; i < NUDP_HP; i++) if (NU.hp[i].used && NU.hp[i].sess == sess) return &NU.hp[i];
    return NULL;
}
// (s292 mpsec3, re-review N1) the ADDRESS COOKIE (as DTLS's HelloVerifyRequest): a keyed hash (BLAKE2b, s292 crypt) of his
// address + a time bucket, under a key of random bits of this run (another copy's cookie for the same address is another
// value). It is sent only to that address, in a C frame. His message 1 echoes it: no X25519 work, no waiting handshake for a
// message 1 without the cookie of the address it came from (a datagram with a false source address never gets one). His
// V frame echoes it too: the proof that a frame of his session really came from a new address (a move, a first frame from an
// address his message 1 did not come from). Top byte = the bucket's low byte (a stale one is told apart without the hash).
// (s292 crypt: the cookie no longer covers our session / NU.free_gen, re-review R3 + R4: a recorded message 1 sent again
// makes nothing a key can confirm; the seen-e ring refuses it as well)
static uint64_t nudp_cookie(uint32_t ip, uint16_t port, uint64_t bucket) {
    if (!NU.ck_set) nudp_random(NU.ck_key, NNS_KEY), NU.ck_set = true;
    uint8_t m[14], h[8];
    nuf_w32(m, ip), nuf_w16(m + 4, port), nkey_w64(m + 6, bucket);
    crypto_blake2b_keyed(h, 8, NU.ck_key, NNS_KEY, m, sizeof m);
    uint64_t c = (nkey_r64(h) & 0x00FFFFFFFFFFFFFFull) | (bucket & 0xff) << 56;
    return c ? c : 1;
}
static bool nudp_cookie_ok(uint32_t ip, uint16_t port, uint64_t ck, uint64_t now) {
    uint64_t b = now / NUDP_CK_MS;
    if (!ck) return false;
    if ((ck >> 56) == (b & 0xff) && ck == nudp_cookie(ip, port, b)) return true;
    return b && (ck >> 56) == ((b - 1) & 0xff) && ck == nudp_cookie(ip, port, b - 1);
}


// the global budget (s292 review M2): one line per NUDP_NOTE_ALL_MS for all addresses together (a host sending from 9+
// source ports is "new" to the 8-entry table every time); the rest counted (net diag) and named in the next line written
static bool nudp_note_all_due(uint64_t now) {
    if (NU.note_all_at && now < NU.note_all_at + NUDP_NOTE_ALL_MS) { NU.note_quiet++; return false; }
    NU.note_all_at = now ? now : 1;
    if (NU.note_quiet != NU.note_quiet_said) {
        LOG("[net] (%u more refused-packet line(s) not written: rate limit, one a second; net diag counts them)\n", NU.note_quiet - NU.note_quiet_said);
        NU.note_quiet_said = NU.note_quiet;
    }
    return true;
}
// a notice for an address: true = say it now (its first, or a minute since; and the global budget has room)
static bool nudp_note_due(uint32_t ip, uint16_t port, uint64_t now) {
    for (int i = 0; i < NU.nnote && i < 8; i++)
        if (NU.note[i].ip == ip && NU.note[i].port == port) {
            if (now < NU.note[i].at + NUDP_NOTE_MS || !nudp_note_all_due(now)) return false;
            NU.note[i].at = now;
            return true;
        }
    if (!nudp_note_all_due(now)) return false;  // (not entered: said once the budget has room again)
    int i = NU.inote & 7;
    NU.inote = (i + 1) & 7;
    if (NU.nnote < 8) NU.nnote++;
    NU.note[i].ip = ip, NU.note[i].port = port, NU.note[i].at = now;
    return true;
}
static bool nudp_hud_due(uint64_t now) {
    if (NU.hud_at && now < NU.hud_at + NUDP_NOTE_MS) return false;
    NU.hud_at = now ? now : 1;
    return true;
}

// Melty's reliable / snapshot split (runtime/melty/sora_melty.cpp sora_melty_send), plus our own RTIME (late = no use)
static bool nudp_rel_type(int t) {
    return !(t == NET_HELLO || t == NET_SNAP || t == NET_BYE || t == NET_ESYNC || t == NET_SHOTS || t == NET_RUNES || t == NET_OBJS || t == NET_RTIME);
}
// the reliable layer carries this session's events (the UDP path with a key, netrel 1)
static bool nudp_rel_active(void) { return !NET.melty && !NUDP_RAW() && g_net_rel && nudp_keyed(); }

// ---- out ----
static int nudp_frame_send(const uint8_t *f, int fn, uint32_t ip, uint16_t port) {
    if (fn <= 0) return -1;
    int r = nsock_send(&NET.sock, ip, port, f, fn);
    if (r == fn) NU.st.tx++;
    return r == fn ? fn : -1;
}
// (s292 crypt) our message 1 to e (again: the same Noise bytes, the cookie he gave us last)
static void nudp_hi_send(NudpPeer *e, uint64_t now) {
    uint8_t f[NUF_H_MAX];
    int fn = nuf_pack_h(&NU.key, e->hi_sess, nudp_release(), e->ck, e->hi_noise, f, (int)sizeof f);
    if (nudp_frame_send(f, fn, e->ip, e->port) > 0) NU.st.hs_tx++;
    e->hi_sent = now ? now : 1;
}
// (s292 crypt) a new handshake of ours towards e (its first key, or a new one: the counter end, his "no key", the key's age).
// A fresh X25519 key from the OS's random bytes, a fresh session id; our key in use (if any) runs on until his Y comes.
static void nudp_hi_start(NudpPeer *e, uint64_t now) {
    uint8_t ep[NNS_DH];
    nudp_random(ep, NNS_DH);
    nudp_hi_wipe(e);
    e->yb_at = 0, e->yb_n = 0;  // (s293 mpsec6 N1: a new handshake: its failed-Y budget is new)
    do e->hi_sess = nudp_rand32(); while (e->hi_sess == e->tx_sess);
    if (nuh_start(&e->hi, &NU.key, nudp_static(), e->hi_sess, nudp_release(), e->run, ep, e->hi_noise)) {
        e->hi_on = true, e->hi_at = now ? now : 1;
        nudp_hi_send(e, now);
    } else nudp_hi_wipe(e);
    crypto_wipe(ep, sizeof ep);
}
// (s292 mpsec2 L4; s292 crypt) before a frame (or a pump round: <= 66 frames) to e: near the counter's end a new handshake (the
// key runs on to NUDP_CTR_STOP: 65520 frames for one round trip); at NUDP_CTR_STOP the key goes (nothing sent until the new one)
static void nudp_ctr_check(NudpPeer *e) {
    if (!e->tx_ok || e->tx_ctr < NUDP_CTR_END) return;
    if (!e->hi_on) {
        NU.st.renew++;
        char t[16];
        LOG("[net] %s:%u: our frame counter on this key reached its end: a new handshake towards it (%u so far)\n", net_ip_txt(e->ip, t), e->port, NU.st.renew);
        nudp_hi_start(e, NU.now);
    }
    if (e->tx_ctr >= NUDP_CTR_STOP) nudp_tx_wipe(e);
}
// the next frame counter on our key towards e (= the nonce). (s293 mpsec5 F6) at NUDP_CTR_STOP the key goes HERE and 0 comes back:
// nuf_seal_t makes no frame of counter 0, so no burst (a pump round's resends after one nudp_ctr_check) can wrap the u32 and use
// a nonce twice; the packets wait in the reliable window for the new key
static uint32_t nudp_ctr(NudpPeer *e) {
    if (!e->tx_ok) return 0;
    if (e->tx_ctr >= NUDP_CTR_STOP) {
        NU.st.ctr_stop++;
        nudp_tx_wipe(e);
        return 0;
    }
    return ++e->tx_ctr;
}
// (s293 mpsec5 F4) our key towards e may carry packets: made, and when e's address is a slot bound to a static key, made with
// THAT copy (its Y proved the same static key). Another static key answered (a key holder in the way, or a restarted copy at
// the slot's address): nothing goes on that key; a new handshake at most once a second (NUDP_NOKEY_MS)
static bool nudp_tx_ready(NudpPeer *e, uint64_t now) {
    if (!e->tx_ok) return false;
    int k = net_slot_at(e->ip, e->port);
    if (k < 0 || !NET.slot[k].sk_set || (e->tx_rs_set && crypto_verify32(e->tx_rs, NET.slot[k].sk) == 0)) return true;
    NU.st.id_tx++;
    if (!e->hi_on && (!e->id_at || now >= e->id_at + NUDP_NOKEY_MS || now < e->id_at)) e->id_at = now ? now : 1, nudp_hi_start(e, now);
    return false;
}
// one inner packet (buf, n) to ip:port: n = sent (or queued for resends), -1 = error / not sent (no key: counted nokey_tx;
// (s292 crypt) our key towards him not made yet: a reliable packet waits in its window, the rest is dropped (wait_tx))
static int nudp_send(uint32_t ip, uint16_t port, const uint8_t *buf, int n) {
    if (NUDP_RAW()) return nsock_send(&NET.sock, ip, port, buf, n);
    if (!nudp_keyed()) { NU.st.nokey_tx++; return -1; }
    if (!buf || n < NET_HDR || n > NET_PKT_MAX) return -1;
    uint64_t now = NU.now ? NU.now : GetTickCount64();
    uint8_t f[NUF_MAX];
    int type = buf[3], fn;
    NudpPeer *e = nudp_peer(ip, port, now);
    if (!e) { NU.st.hs_full++; return -1; }
    e->seen = now;
    if (e->tx_ok) e->sent_at = now ? now : 1;  // (s293 mpsec6 N5: our key carries frames to it)
    nudp_ctr_check(e);
    NRel *r = g_net_rel && nudp_rel_type(type) && net_slot_at(ip, port) >= 0 ? nudp_rel_get(e) : NULL;
    if (!e->tx_ok && !e->hi_on) nudp_hi_start(e, now);
    if (r) {
        int s = nrel_tx_push(r, buf, n, now);
        if (s < 0) {
            NU.st.full++;
            if (g_net_rel_log || NU.st.full == 1) {
                char t[16];
                LOG("[net] reliable: %d packets to %s:%u still unacked: type %d NOT sent (%u so far)\n", NREL_WIN, net_ip_txt(ip, t), port, type, NU.st.full);
            }
            return -1;
        }
        if (!nudp_tx_ready(e, now)) return n;  // (queued: sent once our key is made)
        fn = nuf_pack_t(e->txk, NUF_R, e->tx_sess, (uint16_t)s, r->tx_base, 0, buf, n, f, (int)sizeof f, e->echo, nudp_ctr(e));
        nudp_frame_send(f, fn, ip, port);
        return n;  // (queued: a failed send is resent in 200 ms)
    }
    if (!nudp_tx_ready(e, now)) { NU.st.wait_tx++; return -1; }
    if (type == NET_HELLO && e->ck)  // (s292 crypt: his cookie for our address inside: proves where it came from)
        fn = nuf_pack_t(e->txk, NUF_V, e->tx_sess, 0, 0, e->ck, buf, n, f, (int)sizeof f, e->echo, nudp_ctr(e));
    else fn = nuf_pack_t(e->txk, NUF_U, e->tx_sess, 0, 0, 0, buf, n, f, (int)sizeof f, e->echo, nudp_ctr(e));
    return nudp_frame_send(f, fn, ip, port) > 0 ? n : -1;
}

// ---- in ----
static void nudp_release_seen(NudpPeer *e, const char *rel) {
    if (e->rel_said && !strcmp(e->rel, rel)) return;
    snprintf(e->rel, sizeof e->rel, "%s", rel);
    const char *mine = nudp_release();
    char t[16];
    if (!strcmp(rel, mine)) {
        if (e->rel_said) LOG("[net] %s:%u now runs release %s (as we do)\n", net_ip_txt(e->ip, t), e->port, rel);
        e->rel_said = true;
        return;
    }
    e->rel_said = true;
    LOG("[net] %s:%u runs release %s, this copy runs %s (the same UDP net %d: playing; update both to the same release)\n",
        net_ip_txt(e->ip, t), e->port, rel[0] ? rel : "(none)", mine, NET_UDP_VERSION);
    char h[48];
    snprintf(h, sizeof h, "Friend runs %.12s, you run %.12s", rel[0] ? rel : "?", mine);
    nudp_hud(h);
}
static void nudp_refused(int why, const NufView *v, uint32_t ip, uint16_t port, uint64_t now) {
    char t[16], h[48];
    if (!nudp_note_due(ip, port, now)) return;
    net_ip_txt(ip, t);
    // (s293 mpsec6, review 2 N7) none of these frames can be checked (no key / another format): the HUD shows only a FIXED line,
    // only for an address we chose (a slot / pin / learned target), once a minute; an "SN" datagram (anyone can send one) the log only
    bool ours = net_slot_at(ip, port) >= 0 || nudp_wanted(ip, port);
    if (why == NUFV_BAD_TAG) {
        LOG("[net] %s:%u: someone with a wrong room key tried to join (packets dropped: %u so far; the same SAVAGEWIND_SORA_NET_KEY on every copy)\n", t, port, NU.st.badtag);
        if (ours && nudp_hud_due(now)) nudp_hud("Someone with a wrong room key tried to join");
    } else if (why == NUFV_OLD_SN) {
        LOG("[net] %s:%u runs an older release (0.2.3 or before: no room keys, no frames): not taken; update both copies to the same release\n", t, port);
    } else if (why == NUFV_OTHER_VER) {
        // (s292 mpsec3, re-review N3) its release text is read before any key check: shown only for an address we chose
        // (a pin / learned target / 2nd address) or a slot's; anyone else's text never reaches the log or the HUD
        if (ours) LOG("[net] %s:%u runs release %s (UDP net %d), this copy runs %s (UDP net %d): they cannot play together; update both to the same release\n",
                      t, port, v->rel[0] ? v->rel : "(unknown)", v->ver, nudp_release(), NET_UDP_VERSION);
        else LOG("[net] %s:%u runs another release (UDP net %d), this copy runs %s (UDP net %d): not taken (pin that address to see its release)\n",
                 t, port, v->ver, nudp_release(), NET_UDP_VERSION);
        if (ours && nudp_hud_due(now)) snprintf(h, sizeof h, "A friend runs another release: update both"), nudp_hud(h);
    }
}
// (s292 review M1) a reliable frame is stored + acked only when net_recv_all will take its packet: from a slot's address,
// or from an address net_recv_all maps to a live player's slot (his ip with a new port, or a 2nd address of his: netslot_find
// + the alias rule there, with the inner packet's player id). Else nothing is stored or acked: the sender resends in 200 ms,
// after the HELLO / SNAP that makes the slot (a join burst that overtook a lost HELLO is not lost for good).
static int net_alias_player(uint32_t ip, uint16_t port);  // (sora_net.h: -2 = no alias, -1 = our own address, else his player id)
static int nudp_id_check(uint32_t ip, uint16_t port, int player);
static bool nudp_rx_known(uint32_t ip, uint16_t port, const uint8_t *in, int n) {
    if (!in || n < NET_HDR) return false;
    if (nudp_id_check(ip, port, in[4]) != 0) return false;  // (s293 mpsec5 F4: a packet net_recv_all refuses is not stored or acked either: resent after his slot)
    if (net_slot_at(ip, port) >= 0) return true;
    int player = in[4], al = net_alias_player(ip, port);
    if (al != -2 && al != player) return false;  // (our own address / another player's 2nd address)
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used && NET.slot[k].p.st != PEER_NONE && NET.slot[k].p.player == player) return true;
    return false;
}
// SESSIONS (s292 mpsec3 re-review N1, s292 crypt NET_UDP_VERSION 16, s293 IXpsk2 17). His key towards us is made by HIS handshake (his message
// 1, our Y); a key lives at ONE address of ours (one entry), and only a frame that opens under it is taken:
//  1. His message 1 without the cookie of the address it came from earns a C (that cookie; no X25519 work, nothing kept).
//     With the cookie: our Y (a fresh X25519 key of ours), and his key WAITS (NU.hp) for his first frame. Message 1 itself
//     is never handed up (it carries no packet: his HELLO comes in his first frame). A message 1 seen before (its e is in
//     NU.eseen, or names a session we hold a key for) is refused; the same message 1 again (ours was lost) gets the same Y.
//  2. His first frame under a waiting key from an address his message 1 came from (with its cookie) takes the key into use
//     THERE. From any other address it moves the key's window (a later copy of it is refused) and earns a C: his next V frame
//     from there that shows its cookie takes the key there. (Re-review 3 R2: before, the join was steered by passing his
//     message 1 on from another address and our C to him; now that address has to bring his own frames first.)
//  3. His key lives at ONE address. A frame of it from another address is never taken (and moves no window: a copy that comes
//     first cannot spoil his own); it earns a C there. His V with that address's cookie MOVES the key there (+ its slot),
//     only once nothing was taken at its old address for NUDP_MOVE_MS: a copy still playing at its old address is never
//     moved; a copy whose port really changed comes back in about 0.5-1 s.
//  4. A frame of a session we hold no key for (we restarted, or forgot him) earns a C "no key": his copy makes a new handshake.
//     (s293 mpsec5 F3) Only to an address we chose (a slot / a pin / a learned target) or one that proved the room key (an
//     entry with a key, or our handshake towards it): a C to anyone was an offline passphrase check for one junk datagram.
//     Cost: an unpinned friend of a copy that crashed and started again rejoins after his old slot frees (10 s quiet).
//  On his side (nudp_c_take) a C counts only when it names his handshake in progress or his key in use towards that address.
// What that leaves: nobody without the room key can make or open a frame. Someone who sees a friend's datagrams, gets
// datagrams at an address of his own and sends datagrams with false source addresses can still, when HIS copies of the
// friend's frames arrive before the friend's own, become the PATH of a session (he passes on frames he cannot read or change);
// when he stops, the session moves back (rule 3) within about 1 s. A holder of the room key can do what any friend can.
static int nudp_pack_answer(uint8_t *b, int cap);
static bool nudp_reroll_ok(uint64_t now);  // (s293 mpsec6: the room part below)
static bool nudp_reroll_ok_but(uint64_t now, int skip);
static void nudp_reroll(const char *why, uint64_t now);
static void nudp_send_c(uint32_t ip, uint16_t port, uint32_t sess, int why, uint64_t now) {
    uint8_t f[NUF_C_LEN];
    int fn = nuf_pack_c(&NU.key, sess, nudp_cookie(ip, port, now / NUDP_CK_MS), why, f, (int)sizeof f);
    if (nudp_frame_send(f, fn, ip, port) > 0) {
        NU.st.ans++;
        if (why == NUFC_NOKEY) NU.st.nokey_c++;
    }
}
// a C to ip:port naming his session `sess`. e = our entry for that address (NULL = none). Budgets: an entry that has his key /
// is a slot / a pin: one per NUDP_ANS_LIVE_MS; anyone else (strangers, and pins with no entry yet): NUDP_ANS_IP a second per
// source IP (s292 mpsec3, re-review N2) and NUDP_ANS_ALL a second for all of them together.
static void nudp_answer(NudpPeer *e, uint32_t ip, uint16_t port, uint32_t sess, int why, uint64_t now) {
    if (e && (e->rx_ok || net_slot_at(ip, port) >= 0 || nudp_wanted(ip, port))) {
        if (e->ans_at && now < e->ans_at + NUDP_ANS_LIVE_MS && now >= e->ans_at) { NU.st.ans_quiet++; return; }
        e->ans_at = now ? now : 1;
        nudp_send_c(ip, port, sess, why, now);
        return;
    }
    int w = -1, old = 0;
    for (int i = 0; i < 32; i++) {
        if (NU.ansip[i].at && NU.ansip[i].ip == ip) { w = i; break; }
        if (NU.ansip[i].at < NU.ansip[old].at) old = i;
    }
    if (w < 0) w = old, NU.ansip[w].ip = ip, NU.ansip[w].n = 0, NU.ansip[w].at = 0;
    if (!NU.ansip[w].at || now >= NU.ansip[w].at + 1000 || now < NU.ansip[w].at) NU.ansip[w].at = now ? now : 1, NU.ansip[w].n = 0;
    if (NU.ansip[w].n >= NUDP_ANS_IP) { NU.st.ans_quiet++; return; }
    if (!NU.ans_all_at || now >= NU.ans_all_at + 1000 || now < NU.ans_all_at) NU.ans_all_at = now ? now : 1, NU.ans_all_n = 0;
    if (NU.ans_all_n >= NUDP_ANS_ALL) { NU.st.ans_quiet++; return; }
    NU.ansip[w].n++, NU.ans_all_n++;
    nudp_send_c(ip, port, sess, why, now);
}
// our HELLO now (an answer to his C / his Y): a V when we hold his cookie for our address
static void nudp_hello_now(NudpPeer *e) {
    uint8_t b[NET_PKT_MAX];
    int n = nudp_pack_answer(b, (int)sizeof b);
    if (n > 0) nudp_send(e->ip, e->port, b, n);
}
// a C frame from ip:port (we are the copy that sent there): its cookie is what our H / V frames to that address carry. It
// counts only when it names our handshake in progress (message 1 again at once, with the cookie) or our key in use towards
// that address (PROVE: our HELLO as a V at once; NOKEY: he cannot read us: a new handshake, at most one a second)
static void nudp_c_take(const NufView *v, uint32_t ip, uint16_t port, uint64_t now) {
    NudpPeer *e = nudp_find(ip, port);
    bool hs = e && e->hi_on && v->sess == e->hi_sess, live = e && e->tx_ok && v->sess == e->tx_sess;
    if (!e || !v->cookie || (!hs && !live)) { NU.st.c_bad++; return; }
    e->ck = v->cookie, NU.st.c_rx++;
    if (v->why == NUFC_ID) {  // (s293 mpsec6 N6: our id is another copy's there; we move only while no slot plays with us)
        if (live) {
            NU.st.idc_rx++;
            char t[16], w[96];
            snprintf(w, sizeof w, "%s:%u says another copy there plays under our id", net_ip_txt(ip, t), port);
            int sk = net_slot_at(ip, port);
            if (sk < 0 && e->rs_set)
                for (int j = 0; j < NET_MAX_PEERS; j++)
                    if (NET.slot[j].used && NET.slot[j].sk_set && crypto_verify32(NET.slot[j].sk, e->rs) == 0) sk = j;
            if (nudp_reroll_ok_but(now, sk)) nudp_reroll(w, now);
        }
        return;
    }
    if (live && v->why == NUFC_NOKEY) {
        if (e->hi_on || (e->rekey_at && now < e->rekey_at + NUDP_NOKEY_MS && now >= e->rekey_at)) { NU.st.c_stale++; return; }
        e->rekey_at = now ? now : 1, NU.st.ring++;
        if (g_net_rel_log) {
            char t[16];
            LOG("[net] %s:%u has no key for our session (it restarted or forgot us): a new handshake towards it\n", net_ip_txt(ip, t), port);
        }
        nudp_hi_start(e, now);
        return;
    }
    if (e->ck_at && now < e->ck_at + NUDP_CKR_MS && now >= e->ck_at) return;  // (his next C or our next round carries it)
    e->ck_at = now ? now : 1;
    if (hs) nudp_hi_send(e, now);
    else nudp_hello_now(e);
}
// (s292 crypt) his Y for our handshake towards ip:port: our key towards him. What waited in the reliable window goes at once
// (s293 mpsec6 N1) the tick's X25519 budget: true = `ops` more may run in this tick (then counted). No = nothing done: the
// sender's resend comes within 250 ms (his message 1 again; for a Y, ours again: our message 1 goes on every 250 ms / 1 s)
static bool nudp_xw_room(int ops, uint64_t now) {
    if (NU.xw_at != now || !now) NU.xw_at = now, NU.xw_n = 0;
    if (NU.xw_n + (uint32_t)ops > NUDP_X_TICK) { NU.st.x_quiet++; return false; }
    return true;
}
// (s293 mpsec6 N1) a message 1 from ip may get X25519 work now: the tick's budget, its IP's (GCRA: one every NUDP_HS_IP_MS, a
// burst of NUDP_HS_IP_BURST; for EVERY address, a slot / a pin too) and everybody's NUDP_BIND_ALL a second. All three are
// checked before any is used: a "no" uses nothing
static bool nudp_hs_budget(uint32_t ip, uint64_t now) {
    if (!nudp_xw_room(5, now)) return false;
    int w = -1, old = 0;
    for (int i = 0; i < 32; i++) {
        if (NU.hsip[i].tat && NU.hsip[i].ip == ip) { w = i; break; }
        if (NU.hsip[i].tat < NU.hsip[old].tat) old = i;
    }
    if (w < 0) w = old, NU.hsip[w].ip = ip, NU.hsip[w].tat = 0;  // (the IP whose bucket is fullest again gives its place)
    uint64_t tat = NU.hsip[w].tat > now ? NU.hsip[w].tat : now;
    if (tat > now + (uint64_t)(NUDP_HS_IP_BURST - 1) * NUDP_HS_IP_MS) { NU.st.hs_ip++; return false; }
    if (!NU.bind_at || now >= NU.bind_at + 1000 || now < NU.bind_at) NU.bind_at = now ? now : 1, NU.bind_n = 0;
    if (NU.bind_n >= NUDP_BIND_ALL) { NU.st.bind_quiet++; return false; }
    NU.bind_n++, NU.xw_n += 5, NU.hsip[w].tat = tat + NUDP_HS_IP_MS;
    return true;
}
static void nudp_y_take(const NufView *v, uint32_t ip, uint16_t port, uint64_t now) {
    NudpPeer *e = nudp_find(ip, port);
    if (!e || !e->hi_on || v->sess != e->hi_sess) { NU.st.y_bad++; return; }
    // (s293 mpsec6 N1) a Y costs 2 X25519 before it can fail: NUDP_YBAD_N failed ones a second per entry, then none until the
    // next second (or our next handshake); and the tick's budget
    if (!e->yb_at || now >= e->yb_at + 1000 || now < e->yb_at) e->yb_at = now ? now : 1, e->yb_n = 0;
    if (e->yb_n >= NUDP_YBAD_N) { NU.st.y_quiet++; return; }
    if (!nudp_xw_room(2, now)) return;
    NU.xw_n += 2;
    uint8_t k[NNS_KEY], rs[NNS_DH];
    if (!nuh_finish(&e->hi, &NU.key, v, k, rs)) { e->yb_n++, NU.st.y_bad++; return; }
    bool re = e->tx_ok;
    nudp_tx_wipe(e);
    memcpy(e->txk, k, NNS_KEY), crypto_wipe(k, sizeof k);
    memcpy(e->tx_rs, rs, NNS_DH), e->tx_rs_set = true;  // (s293 mpsec5: the static key that answered: nudp_send checks it against the slot's)
    e->tx_ok = true, e->tx_sess = e->hi_sess, e->tx_ctr = 0, e->tx_at = now ? now : 1;
    nudp_hi_wipe(e);
    NU.st.y_rx++, NU.st.keyed++;
    if (g_net_rel_log) {
        char t[16];
        LOG("[net] %s:%u: our key towards it is %s (handshake done)\n", net_ip_txt(ip, t), port, re ? "renewed" : "made");
    }
    NRel *r = NUDP_REL(e);
    if (r) for (int i = 0; i < NREL_WIN; i++) if (r->tx[i].used) r->tx[i].last = 0;  // (due now: the pump sends them this tick)
    nudp_hello_now(e);
}
static bool nudp_eseen(uint64_t e8) {
    for (int i = 0; i < NUDP_ESEEN; i++) if (NU.eseen[i] == e8) return true;
    return false;
}
// a waiting handshake that went without a first frame (expired / pushed out): its e may be answered again (the copy that
// sent it is still waiting for a Y). One taken into use stays in the ring: a recording of it is refused
static void nudp_eseen_drop(uint64_t e8) {
    for (int i = 0; i < NUDP_ESEEN; i++) if (NU.eseen[i] == e8) NU.eseen[i] = 0;
}
static int nudp_hp_index(const NudpPend *p, uint32_t ip, uint16_t port) {
    for (int i = 0; i < p->nproven && i < 2; i++) if (p->ip[i] == ip && p->port[i] == port) return i;
    return -1;
}
static bool nudp_hp_proven(const NudpPend *p, uint32_t ip, uint16_t port) { return nudp_hp_index(p, ip, port) >= 0; }
static void nudp_hp_prove(NudpPend *p, uint32_t ip, uint16_t port) {
    if (nudp_hp_proven(p, ip, port)) return;
    int i = p->nproven < 2 ? p->nproven++ : 1;  // (a 3rd address replaces the 2nd)
    p->ip[i] = ip, p->port[i] = port;
}
// (s292 crypt) his message 1 (MAC good) from ip:port: rule 1 above
static void nudp_h_take(const NufView *v, uint32_t ip, uint16_t port, uint64_t now) {
    NudpPeer *e = nudp_find(ip, port);
    uint64_t e8 = nkey_r64(v->noise);
    if (!v->sess) { NU.st.hs_bad++; return; }
    if (nudp_by_rx(v->sess)) { NU.st.hs_replay++; return; }  // (a session we hold a key for: a recorded message 1)
    NudpPend *p = nudp_hp_find(v->sess);
    if (p && p->e8 == e8) {  // (the same message 1 again: our Y was lost, or it comes from a 2nd address)
        NU.st.hs_dup++;
        // (s292 crypt, R2 harness case 1 with a pin: an on-path relayer sent his copy of this message 1 from his address, got
        // our C with HIS address's cookie and forwarded it to the friend, last: the friend's message 1 then always carried the
        // wrong cookie and our Y went only to the relayer, ~15 s lost) an address already proven for this handshake (it showed
        // its own cookie once) gets the Y without a fresh cookie: no amplification (Y 72 bytes < message 1); at most one Y per
        // NUDP_Y_MS PER proven address (his copies first cannot use up the friend's)
        int pi = nudp_hp_index(p, ip, port);
        if (pi < 0) {
            if (!nudp_cookie_ok(ip, port, v->cookie, now)) { nudp_answer(e, ip, port, v->sess, NUFC_PROVE, now); return; }
            nudp_hp_prove(p, ip, port);
            if ((pi = nudp_hp_index(p, ip, port)) < 0) return;
            p->y_at[pi] = 0;  // (a new address: its first Y now)
        }
        if (p->y_at[pi] && now < p->y_at[pi] + NUDP_Y_MS && now >= p->y_at[pi]) return;
        p->y_at[pi] = now ? now : 1;
        nudp_frame_send(p->y, NUF_Y_LEN, ip, port);
        return;
    }
    if (p || nudp_eseen(e8)) { NU.st.hs_replay++; return; }
    if (!nudp_cookie_ok(ip, port, v->cookie, now)) {
        NU.st.hs_ck++;
        nudp_answer(e, ip, port, v->sess, NUFC_PROVE, now);
        if (g_net_rel_log && (NU.st.hs_ck & (NU.st.hs_ck - 1)) == 0) {
            char t[16];
            LOG("[net] a handshake from %s:%u without the cookie of its address (%u so far): a cookie sent, not answered yet\n", net_ip_txt(ip, t), port, NU.st.hs_ck);
        }
        return;
    }
    if (!nudp_hs_budget(ip, now)) return;  // (s293 mpsec6 N1: was 16 a second for addresses we did not choose, none for a slot / pin)
    uint8_t ep[NNS_DH], re[NNS_DH], rs[NNS_DH], yn[NUF_Y_NOISE], k[NNS_KEY];
    uint32_t run = 0;
    nudp_random(ep, NNS_DH);
    bool ok = nuh_answer(&NU.key, nudp_static(), v, ep, &run, re, rs, yn, k);
    crypto_wipe(ep, sizeof ep);
    if (!ok) { crypto_wipe(k, sizeof k); NU.st.hs_bad++; return; }
    int w = -1, mine = 0;
    for (int i = 0; i < NUDP_HP; i++)  // (s293 mpsec6 N1: NUDP_HP_IP waiting from his IP already: his oldest goes, nobody else's)
        if (NU.hp[i].used && NU.hp[i].ip[0] == ip && (mine++, w < 0 || NU.hp[i].at < NU.hp[w].at)) w = i;
    if (mine < NUDP_HP_IP) w = -1;
    else NU.st.hp_ip++;
    for (int i = 0; i < NUDP_HP && w < 0; i++) if (!NU.hp[i].used) w = i;
    for (int pass = 0; pass < 2 && w < 0; pass++)  // (all waiting: the oldest goes; first one from an address we did not choose)
        for (int i = 0; i < NUDP_HP; i++) {
            const NudpPend *q = &NU.hp[i];
            if (!pass && (net_slot_at(q->ip[0], q->port[0]) >= 0 || nudp_wanted(q->ip[0], q->port[0]))) continue;
            if (w < 0 || q->at < NU.hp[w].at) w = i;
        }
    p = &NU.hp[w];
    if (p->used) nudp_eseen_drop(p->e8);  // (a waiting handshake that goes: his message 1 again is answered again)
    nudp_hp_free(p);
    p->used = true, p->sess = v->sess, p->run = run, p->e8 = e8, p->at = p->y_at[0] = now ? now : 1;
    memcpy(p->key, k, NNS_KEY), crypto_wipe(k, sizeof k);
    memcpy(p->rs, rs, NNS_DH);  // (s293 mpsec5: his static key; taken with the key at his first frame, nudp_hp_adopt)
    nrep_reset(&p->rep, v->sess);
    p->ip[0] = ip, p->port[0] = port, p->nproven = 1;
    snprintf(p->rel, sizeof p->rel, "%s", v->rel);
    nuf_pack_y(&NU.key, v->sess, yn, p->y, (int)sizeof p->y);
    NU.eseen[NU.ieseen++ % NUDP_ESEEN] = e8;
    NU.st.hs_rx++;
    nudp_frame_send(p->y, NUF_Y_LEN, ip, port);
}
// (s292 mpsec3 N1, rule 3) session e moves to ip:port: its slot too (sora_net.h's "peer moved"). false = not now (another
// copy's live slot at that address)
static bool nudp_move(NudpPeer *e, uint32_t ip, uint16_t port, uint64_t now) {
    NudpPeer *o = nudp_find(ip, port);
    int k = net_slot_at(e->ip, e->port);
    if (net_slot_at(ip, port) >= 0 || (o && o != e && nudp_protected(o) && !nudp_wanted(ip, port))) return false;
    // (s292 crypt) our own keyed entry at that address: both ran a handshake with the same copy, and that copy keeps one key
    // from us per address (the newest): it may hold the one that goes now. A new handshake from the moved entry at once, so his
    // copy has its key in one round trip (else: his "no key" first, at most one a second)
    bool twin = o && o != e && o->tx_ok;
    if (o && o != e) nudp_free(o);  // (our own entry for that address, or a stranger's: his session takes its place)
    char t[16], t2[16];
    LOG("[net] %s:%u moved to %s:%u (his session proved the new address; nothing came from the old one for %llu ms)%s\n", net_ip_txt(e->ip, t), e->port,
        net_ip_txt(ip, t2), port, (unsigned long long)(now - e->last), k >= 0 ? ": his slot follows" : "");
    if (k >= 0) NET.slot[k].ip = ip, NET.slot[k].port = port;
    e->ip = ip, e->port = port, e->ans_at = e->ck_at = 0, NU.st.moved++;
    if (twin && e->tx_ok && !e->hi_on) nudp_hi_start(e, now);
    return true;
}
// (s292 crypt) a waiting key taken into use at entry e (rule 2): an older key of his there goes; a new run id = a new copy
// of his (his reliable stream starts over, not a room member until he says so again)
static void nudp_hp_adopt(NudpPeer *e, NudpPend *p, uint64_t now) {
    nudp_rx_wipe(e);
    memcpy(e->rxk, p->key, NNS_KEY);
    e->rx_ok = true, e->rep = p->rep, e->echo = p->sess;
    memcpy(e->rs, p->rs, NNS_DH), e->rs_set = true;  // (s293 mpsec5: proven now: his frame opened under a key that needs his static's DH)
    if (e->his_run != p->run) {
        if (e->member && g_net_rel_log) {
            char t[16];
            LOG("[net] room: %s:%u started a new session: not a room member until it says so again\n", net_ip_txt(e->ip, t), e->port);
        }
        e->member = false, e->his_run = p->run;
    }
    NU.st.bound++;
    if (g_net_rel_log) {
        char t[16];
        LOG("[net] %s:%u: his key towards us taken into use (his handshake, his first frame from this address)\n", net_ip_txt(e->ip, t), e->port);
    }
    nudp_release_seen(e, p->rel);
    nudp_hp_free(p);
    (void)now;
}
// one inner packet in: n > 0 its length (*ip / *port = the sender), 0 = nothing more now, -1 = socket error
static int nudp_recv(uint8_t *buf, int cap, uint32_t *ip, uint16_t *port, uint64_t now) {
    if (NUDP_RAW()) return nsock_recv(&NET.sock, buf, cap, ip, port);
    NU.now = now;
    for (int i = 0; i < NUDP_PEERS; i++) {  // (reliable packets already here, in order)
        if (!NU.rel_own[i]) continue;
        NudpPeer *e = &NU.p[NU.rel_own[i] - 1];
        int n = e->used ? nrel_rx_pop(&NU.rel[i], buf, cap) : 0;
        if (n > 0) { *ip = e->ip, *port = e->port; return n; }
    }
    static uint8_t f[NUF_MAX + 64], pt[NUF_MAX + 64];
    // (s292 mpsec4, re-review note) up to NUDP_READ_PER_TICK datagrams a tick in all calls together. The time stays bounded:
    // one MAC or AEAD check each (no X25519 without a cookie + the budget), ~1024 a tick at most.
    if (NU.rd_at != now || !now) NU.rd_at = now, NU.rd_n = 0;  // (now 0: a host test without a clock)
    while (NU.rd_n < NUDP_READ_PER_TICK) {
        if (++NU.rd_n == NUDP_READ_PER_TICK) NU.st.rd_cap++;
        uint32_t fip = 0;
        uint16_t fport = 0;
        int n = nsock_recv_ex(&NET.sock, f, (int)sizeof f, &fip, &fport);
        if (n == -2) { NU.st.junk++; continue; }  // (s292 mpsec L7: one too-big datagram dropped: read on)
        if (n <= 0) return n;
        if (!nudp_keyed()) {
            NU.st.nokey_rx++;
            if (nudp_note_due(fip, fport, now)) {
                char t[16];
                LOG("[net] a packet from %s:%u: this copy has no room key (SAVAGEWIND_SORA_NET_KEY), nothing is taken\n", net_ip_txt(fip, t), fport);
            }
            continue;
        }
        NufView v;
        int r = nuf_peek(f, n, &v);
        if (r == NUFV_OK && !nuf_transport(v.kind)) r = nuf_open_m(&NU.key, f, n, &v);
        if (r != NUFV_OK) {
            if (r == NUFV_BAD_TAG) NU.st.badtag++;
            else if (r == NUFV_OLD_SN) NU.st.oldsn++;
            else if (r == NUFV_OTHER_VER) NU.st.otherver++;
            else if (r == NUFV_BAD) NU.st.bad++;
            else NU.st.junk++;
            if (r == NUFV_BAD_TAG || r == NUFV_OLD_SN || r == NUFV_OTHER_VER) nudp_refused(r, &v, fip, fport, now);
            continue;
        }
        if (v.kind == NUF_C) { nudp_c_take(&v, fip, fport, now); continue; }  // (never a session, never handed up)
        if (v.kind == NUF_Y) { nudp_y_take(&v, fip, fport, now); continue; }
        if (v.kind == NUF_H) { nudp_h_take(&v, fip, fport, now); continue; }
        // a transport frame: the key of its session (his frames' head names it)
        NudpPeer *e = nudp_find(fip, fport);
        int rp;
        if (e && e->rx_ok && e->rep.sess == v.sess) {  // (his key at this address: the usual case)
            if (nuf_open_t(e->rxk, f, n, &v, pt) != NUFV_OK) { NU.st.bad_aead++; continue; }
            rp = nrep_take(&e->rep, v.ctr);
        } else {
            NudpPend *p = nudp_hp_find(v.sess);
            NudpPeer *o = p ? NULL : nudp_by_rx(v.sess);
            if (p) {  // (rule 2) a waiting key: its first frames
                if (nuf_open_t(p->key, f, n, &v, pt) != NUFV_OK) { NU.st.bad_aead++; continue; }
                rp = nrep_take(&p->rep, v.ctr);  // (the first copy from ANY address moves it: a later copy from elsewhere is refused)
                if (rp == NREP_OK) {
                    bool proven = nudp_hp_proven(p, fip, fport) || (v.kind == NUF_V && nudp_cookie_ok(fip, fport, v.cookie, now));
                    if (!proven) {
                        NU.st.unproven++;
                        if (!p->c_at || now >= p->c_at + NUDP_ANS_LIVE_MS || now < p->c_at) p->c_at = now ? now : 1, nudp_send_c(fip, fport, v.sess, NUFC_PROVE, now);
                        if (g_net_rel_log && (NU.st.unproven & (NU.st.unproven - 1)) == 0) {
                            char t[16];
                            LOG("[net] the first frame of a new session came from %s:%u, not where its handshake came from (%u so far): a cookie for that address sent, not taken\n",
                                net_ip_txt(fip, t), fport, NU.st.unproven);
                        }
                        continue;
                    }
                    if (!e) {
                        e = nudp_entry_new(fip, fport, now, true);
                        if (!e) { NU.st.hs_full++; continue; }
                    }
                    nudp_hp_adopt(e, p, now);
                }
            } else if (o) {  // (rule 3) his key lives at ANOTHER address of ours
                if (nuf_open_t(o->rxk, f, n, &v, pt) != NUFV_OK) { NU.st.bad_aead++; continue; }
                if (nrep_peek(&o->rep, v.ctr) != NREP_OK) { NU.st.relay++; continue; }  // (taken already at his address)
                NU.st.elsewhere++;
                bool ck = v.kind == NUF_V && nudp_cookie_ok(fip, fport, v.cookie, now);
                if (ck && now >= o->last + NUDP_MOVE_MS && nudp_move(o, fip, fport, now)) {
                    e = o;  // (taken below, from the new address)
                    rp = nrep_take(&e->rep, v.ctr);
                } else {
                    if (ck) NU.st.mv_wait++;
                    if (!o->mv_at || now >= o->mv_at + NUDP_ANS_LIVE_MS || now < o->mv_at) o->mv_at = now ? now : 1, nudp_send_c(fip, fport, v.sess, NUFC_PROVE, now);  // (5 a second per session: he answers at once)
                    if (g_net_rel_log && (NU.st.elsewhere & (NU.st.elsewhere - 1)) == 0) {
                        char t[16], t2[16];
                        LOG("[net] a frame of %s:%u's session came from %s:%u (%u so far): not taken there; %s\n", net_ip_txt(o->ip, t), o->port, net_ip_txt(fip, t2), fport,
                            NU.st.elsewhere, ck ? "it moves there once its old address is quiet" : "a cookie for that address sent");
                    }
                    continue;
                }
            } else {  // (rule 4) a session we hold no key for: he restarted his side towards us, or we forgot him
                NU.st.unbound++, NU.rp_why[NREP_NOKEY]++;
                // (s293 mpsec5 F3) its tag cannot be checked (no key): anyone can send it. Our C is signed with the room's MAC key,
                // so a C to ANY sender would be an offline check of passphrase guesses for one junk datagram. Answered only to an
                // address we chose (a slot / a pin / a learned target) or one that proved the room key (an entry with his key, our
                // key towards it, or our handshake towards it in progress); anyone else: counted, nothing sent.
                bool ours = (e && (e->rx_ok || e->tx_ok || e->hi_on)) || net_slot_at(fip, fport) >= 0 || nudp_wanted(fip, fport);
                if (v.sess && ours) nudp_answer(e, fip, fport, v.sess, NUFC_NOKEY, now);
                else NU.st.nokey_quiet++;
                if (g_net_rel_log && (NU.st.unbound & (NU.st.unbound - 1)) == 0) {
                    char t[16];
                    LOG("[net] a frame from %s:%u of a session we have no key for (%u so far): %s, not taken\n", net_ip_txt(fip, t), fport, NU.st.unbound,
                        ours ? "\"no key\" sent" : "not answered (an address we did not choose)");
                }
                continue;
            }
        }
        if (rp != NREP_OK) {
            NU.st.replay++, NU.rp_why[rp & 7]++;
            if (rp == NREP_FAR) NU.st.jumps++;
            if (g_net_rel_log && (NU.st.replay & (NU.st.replay - 1)) == 0) {
                char t[16];
                LOG("[net] a frame from %s:%u refused (%s; %u so far): a late copy of an old one\n", net_ip_txt(fip, t), fport,
                    rp == NREP_DUP ? "seen already" : rp == NREP_OLD ? "too old" : rp == NREP_FAR ? "its counter jumps too far" : "no counter", NU.st.replay);
            }
            continue;
        }
        e->last = e->seen = now, NU.st.rx++;
        if (v.kind == NUF_A) {
            NRel *ar = NUDP_REL(e);
            if (ar) nrel_tx_ack(ar, v.for_sess, v.ack, v.sack);
            NU.st.acks_rx++;
            continue;
        }
        if (v.kind == NUF_R) {
            NRel *rr = nudp_rx_known(fip, fport, v.inner, v.ninner) ? nudp_rel_get(e) : NULL;
            if (!rr) {  // (M1: not stored, not acked: his resend comes after the slot)
                NU.st.noslot++;
                if (g_net_rel_log && (NU.st.noslot & (NU.st.noslot - 1)) == 0) {
                    char t[16];
                    LOG("[net] reliable: a packet from %s:%u before its slot: not taken, not acked (he sends it again; %u so far)\n", net_ip_txt(fip, t), fport, NU.st.noslot);
                }
                continue;
            }
            uint32_t resets = rr->st.rx_reset;
            nrel_rx_take(rr, e->his_run, v.seq, v.base, v.inner, v.ninner);  // (s292 crypt: his stream = his run id, kept over a new key)
            if (rr->st.rx_reset != resets && g_net_rel_log) {
                char t[16];
                LOG("[net] reliable: %s:%u started over (a new session): its packets count from seq %u\n", net_ip_txt(fip, t), fport, v.base);
            }
            int m = nrel_rx_pop(rr, buf, cap);
            if (m > 0) { *ip = fip, *port = fport; return m; }
            continue;
        }
        if (v.ninner > cap) continue;
        memcpy(buf, v.inner, (size_t)v.ninner);
        *ip = fip, *port = fport;
        return v.ninner;
    }
    return 0;
}

// (s292 mpsec4, re-review R1) THE SLOT FOLLOWS ITS PLAYER'S LIVE ADDRESS. net_recv_all hands a packet of his from ip:port (a
// frame nudp_recv took there: his key lives there) to his slot k at another address (sora_net.h's "2nd address" rule:
// gossip, a NAT hairpin, or the address a join was steered to). -> true = take it for slot k, false = drop it.
//  - his slot's own address took a frame in the last NUDP_MOVE_MS: the slot stays there (a live 2nd address, as before);
//  - else the slot moves to ip:port (our SNAPs + reliable events go where he really is) and its old entry goes.
// Melty rooms, the raw test path and a copy without a room key: true, nothing changes (today's rule).
#define NUDP_SLOT_FOLLOW 1  // (the host tests: this tree has nudp_slot_follow)
static bool nudp_slot_follow(int k, uint32_t ip, uint16_t port, uint64_t now) {
    if (NET.melty || NUDP_RAW() || !nudp_keyed() || k < 0 || k >= NET_MAX_PEERS || !NET.slot[k].used) return true;
    NetPeerSlot *s = &NET.slot[k];
    if (s->ip == ip && s->port == port) return true;
    NudpPeer *p = nudp_find(s->ip, s->port), *q = nudp_find(ip, port);
    if (!q || !q->rx_ok) return true;  // (never: a packet handed up came through an entry)
    if (p && p->rx_ok && now < p->last + NUDP_MOVE_MS && now >= p->last) return true;  // (his slot's address is live)
    if (net_slot_at(ip, port) >= 0) { NU.st.follow_no++; return false; }  // (another slot's address: never two slots at one)
    char t[16], t2[16];
    if (p && p->rx_ok)
        LOG("[net] peer %d moved to %s:%u (his packets come from there; nothing came from %s:%u for %llu ms): his slot follows\n", k + 1, net_ip_txt(ip, t), port,
            net_ip_txt(s->ip, t2), s->port, (unsigned long long)(now - p->last));
    else LOG("[net] peer %d moved to %s:%u (his packets come from there; no session of his at %s:%u any more): his slot follows\n", k + 1, net_ip_txt(ip, t), port,
             net_ip_txt(s->ip, t2), s->port);
    s->ip = ip, s->port = port, NU.st.follow++;
    if (p) nudp_free(p);
    return true;
}

// ---- the room (A2) ----
// (s293 mpsec5 F4, the user's "per-copy identity") A SLOT IS ONE COPY: the static key of the copy that made it (its first
// packet's: the key of the entry that took it, nudp_hp_adopt). net_recv_all asks two things, Melty rooms / the raw test path /
// no room key = yes, nothing changes:
//  nudp_id_claim (before its slot is looked up): a packet from ip:port is taken only when (1) the entry there holds his key
//   (a packet handed up always came through one), (2) the slot AT that address, if bound, has the same static key (a copy that
//   restarted there has a new one: refused until that slot frees, BYE or its 10 s quiet: then he joins as new), and (3) no live
//   slot whose player id the packet names is bound to ANOTHER static key (a key holder cannot speak as another player: his
//   packets never reach that slot, its 2nd-address rule, its port-move rule, or nudp_slot_follow). Two copies that rolled the
//   same id: the 2nd one's packets wait until one of them re-rolls (each re-rolls on seeing its own id, sora_net.h)
//   (s293 mpsec6, review 2 N2, the user's "Fixed") and (4) a static key bound to a slot speaks only as THAT slot's player id,
//   the id of the packet that bound it: a packet of that copy naming another id is refused (his id never changes in our game,
//   so a friend cannot flip ids to re-roll ours, take the lead or reset his slot). Rule 3 refusing a sender with no slot here
//   tells him so (a C "id taken", NUFC_ID: his copy picks a new id while it has no slot anywhere; review 2 N6)
//  nudp_slot_bind (once the slot is known: found or just made): an unbound slot takes the static key of the entry at ip:port
//   (+ its player id, fixed from now on)
// OUR OWN ID (s293 mpsec6 N2; sora_net.h asks nudp_own_id for a HELLO / SNAP / BYE naming it): from our own static key = our own
// packet back (dropped). From another copy: we re-roll only while we have NO live slot (nobody plays with us yet: our id is
// in nobody's game) and either his static key is lower than ours (of two lone copies on one id exactly one moves) or his copy
// told us with NUFC_ID; at most once per NUDP_REROLL_MS and NUDP_REROLL_MAX times a session. Else his packet is refused (and
// he is told: NUFC_ID). A copy in a room never changes its id, whoever asks.
#define NUDP_ID_RULES 1  // (the host tests: this tree has nudp_id_claim / nudp_slot_bind)
#define NUDP_ID_FIXED 1  // (s293 mpsec6: and rule 4, nudp_own_id, NUFC_ID, the leader by key)
#define NUDP_REROLL_MS 1000
#define NUDP_REROLL_MAX 8
#define NUDP_IDC_MS 1000  // a C "id taken" to one address at most this often
static const uint8_t *nudp_rs_at(uint32_t ip, uint16_t port) {
    const NudpPeer *e = nudp_find(ip, port);
    return e && e->rx_ok && e->rs_set ? e->rs : NULL;
}
static void nudp_id_said(const char *what, uint32_t ip, uint16_t port, int player, int k, uint64_t now) {
    if (NU.id_said_at && now < NU.id_said_at + NUDP_NOTE_ALL_MS && now >= NU.id_said_at) { NU.id_quiet++; return; }
    NU.id_said_at = now ? now : 1;
    char t[16];
    LOG("[net] a packet from %s:%u (player %d) refused: %s%s (%u refused so far, %u lines not written)\n", net_ip_txt(ip, t), port, player, what,
        k >= 0 ? (NET.slot[k].p.name[0] ? NET.slot[k].p.name : "a friend") : "", NU.st.id_other + NU.st.id_claim + NU.st.id_nokey + NU.st.id_fixed + NU.st.id_mine, NU.id_quiet);
}
// -> 0 = may go on; else 1 (no static key of his at ip:port), 2 (that address's slot is another copy), 3 (the player id of another
// copy's slot), 4 (s293 mpsec6: his copy's slot has another player id: fixed at its binding); *slot = the slot of 2 / 3 / 4.
// No count, no log (nudp_rx_known asks it too)
static int nudp_id_check_k(uint32_t ip, uint16_t port, int player, int *slot) {
    *slot = -1;
    if (NET.melty || NUDP_RAW() || !nudp_keyed()) return 0;
    const uint8_t *s = nudp_rs_at(ip, port);
    if (!s) return 1;
    int at = net_slot_at(ip, port);
    if (at >= 0 && NET.slot[at].sk_set && crypto_verify32(NET.slot[at].sk, s) != 0) { *slot = at; return 2; }
    for (int j = 0; j < NET_MAX_PEERS; j++) {  // (s293 mpsec6 N2: his own slot, wherever its address)
        const NetPeerSlot *o = &NET.slot[j];
        if (!o->used || !o->sk_set || !o->id_set || crypto_verify32(o->sk, s) != 0 || o->id == player) continue;
        *slot = j;
        return 4;
    }
    for (int j = 0; j < NET_MAX_PEERS; j++) {
        const NetPeerSlot *o = &NET.slot[j];
        if (!o->used || !o->sk_set || o->p.st == PEER_NONE || o->p.player != player || crypto_verify32(o->sk, s) == 0) continue;
        *slot = j;
        return 3;
    }
    return 0;
}
static int nudp_id_check(uint32_t ip, uint16_t port, int player) { int k; return nudp_id_check_k(ip, port, player, &k); }
// (s293 mpsec6 N6) the sender at ip:port has no slot here: no slot at that address and none bound to his static key
static bool nudp_no_slot_of(uint32_t ip, uint16_t port) {
    if (net_slot_at(ip, port) >= 0) return false;
    const uint8_t *s = nudp_rs_at(ip, port);
    for (int j = 0; s && j < NET_MAX_PEERS; j++)
        if (NET.slot[j].used && NET.slot[j].sk_set && crypto_verify32(NET.slot[j].sk, s) == 0) return false;
    return true;
}
// (s293 mpsec6 N6) tell the copy at ip:port (no slot here) that the id its packets name is another copy's here: a C NUFC_ID
// naming his session (signed with the room's MAC key, as every C; his copy takes it only for its live key towards us)
static void nudp_id_tell(uint32_t ip, uint16_t port, uint64_t now) {
    NudpPeer *e = nudp_find(ip, port);
    if (!e || !e->rx_ok || !e->rep.sess || !nudp_no_slot_of(ip, port)) return;
    if (e->idc_at && now < e->idc_at + NUDP_IDC_MS && now >= e->idc_at) return;
    e->idc_at = now ? now : 1, NU.st.idc_tx++;
    nudp_send_c(ip, port, e->rep.sess, NUFC_ID, now);
}
static bool nudp_id_claim(uint32_t ip, uint16_t port, int player, uint64_t now) {
    int k, w = nudp_id_check_k(ip, port, player, &k);
    if (w == 1) NU.st.id_nokey++, nudp_id_said("no static key of the sender here", ip, port, player, -1, now);
    else if (w == 2) NU.st.id_other++, nudp_id_said("another copy than the one of this address's slot (it restarted? it joins again once that slot frees): slot of ", ip, port, player, k, now);
    else if (w == 3) NU.st.id_claim++, nudp_id_said("it names the player id of another copy (another static key): ", ip, port, player, k, now), nudp_id_tell(ip, port, now);
    else if (w == 4) NU.st.id_fixed++, nudp_id_said("its copy plays here under another player id (fixed when it joined): ", ip, port, player, k, now);
    return w == 0;
}
static void nudp_slot_bind(int k, uint32_t ip, uint16_t port, int player) {
    if (NET.melty || NUDP_RAW() || !nudp_keyed() || k < 0 || k >= NET_MAX_PEERS || !NET.slot[k].used || NET.slot[k].sk_set) return;
    const uint8_t *s = nudp_rs_at(ip, port);
    if (!s) return;
    memcpy(NET.slot[k].sk, s, NNS_DH), NET.slot[k].sk_set = true, NU.st.id_bind++;
    NET.slot[k].id = (uint8_t)player, NET.slot[k].id_set = true;  // (s293 mpsec6 N2: the id of the packet that made / bound it)
}
// (s293 mpsec6 N2) our player id may change now (see OUR OWN ID above): no live slot (but `skip`: the copy that told us our id
// is taken there; it has no slot of ours, so our id is in no game of his yet), the rate, the session's count
static bool nudp_reroll_ok_but(uint64_t now, int skip) {
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (k != skip && NET.slot[k].used && NET.slot[k].p.st != PEER_NONE) { NU.st.reroll_no++; return false; }
    if ((NU.reroll_at && now < NU.reroll_at + NUDP_REROLL_MS && now >= NU.reroll_at) || NU.reroll_n >= NUDP_REROLL_MAX) { NU.st.reroll_no++; return false; }
    return true;
}
static bool nudp_reroll_ok(uint64_t now) { return nudp_reroll_ok_but(now, -1); }
static void nudp_reroll(const char *why, uint64_t now) {
    uint8_t was = NET.me;
    NET.me = net_roll_free(was);
    NU.reroll_at = now ? now : 1, NU.reroll_n++, NU.st.reroll++;
    LOG("[net] player id clash: %s: ours %u -> %u (%d of %d this session)\n", why, was, NET.me, NU.reroll_n, NUDP_REROLL_MAX);
    // our reliable packets still queued name the OLD id (a copy bound to us refuses them, rule 4, and never acks them: the
    // stream would wait on them for good): every reliable stream of ours starts over under a new run id, sent with a new key
    // (the run id rides in our message 1; the old key goes now, so no frame of the new stream goes under the old run)
    for (int i = 0; i < NUDP_HS; i++) {
        NudpPeer *e = &NU.p[i];
        if (!e->used) continue;
        nudp_rel_drop(e);
        e->run = nudp_rand32();
        if (e->tx_ok || e->hi_on) nudp_tx_wipe(e), nudp_hi_start(e, now);
    }
}
// sora_net.h: a HELLO / SNAP / BYE from ip:port names OUR id. -> -1 = not ours to say (Melty / raw / no key: the old rule),
// 0 = our own packet back (drop), 1 = we re-rolled (take it: it is his id now, not ours), 2 = refused (drop; he was told)
static int nudp_own_id(uint32_t ip, uint16_t port, int player, uint64_t now) {
    if (NET.melty || NUDP_RAW() || !nudp_keyed()) return -1;
    const uint8_t *s = nudp_rs_at(ip, port);
    if (!s) return 2;  // (nudp_id_claim refused it already: rule 1)
    nudp_static();
    if (crypto_verify32(s, NU.spub) == 0) { NU.st.id_echo++; return 0; }
    if (memcmp(s, NU.spub, NNS_DH) < 0 && nudp_reroll_ok(now)) {
        nudp_reroll("another copy uses it too and its static key is the lower one", now);
        return 1;
    }
    NU.st.id_mine++;
    nudp_id_said("it names OUR player id (a copy in a room keeps its id; he is told to pick another)", ip, port, player, -1, now);
    nudp_id_tell(ip, port, now);
    return 2;
}

static bool nudp_room(void) {
    if (NET.melty || !NET.on || g_net_loop || NUDP_RAW()) return false;
    return g_net_udproom && g_net_rel && nudp_keyed();
}
static int nudp_live_ids(uint8_t ids[NET_MAX_PEERS]) {
    int n = 0;
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used && NET.slot[k].ip && NET.slot[k].p.st == PEER_LIVE) ids[n++] = NET.slot[k].p.player;
    return n;
}
static bool nudp_slot_member(int k) {
    const NetPeerSlot *s = &NET.slot[k];
    if (!s->used || !s->ip || s->p.st != PEER_LIVE) return false;
    const NudpPeer *e = nudp_find(s->ip, s->port);
    return e && e->member;
}
// (s293 mpsec6, review 2 N2, the user's "Fixed: lowest bound key") WHO LEADS: the room member with the LOWEST static public
// key (32 bytes compared as a big-endian number), us included when we are one; only a slot bound to a static key counts (a
// member's key is proven by its handshake: nobody can name another copy's key, while a player id is a byte anyone writes).
// Every copy knows every member's key from its own handshakes with it, so all agree without an election, and a copy's key is
// fixed for its run: no id flip can move the lead. (Before: the lowest player id, any id a packet named: review 2 N2 part 2.)
// What it does NOT stop: a modified copy can make keys until one is low (about 2^8 tries beat one honest key's first byte):
// a friend gone bad can still lead. So the leader's powers are bounded too: the room time only answers our own asks and
// never jumps more than NRT_RTT_MAX after the first (nudp_rtime_recv), the clock key passes nudp_clock_gate.
// -> -1 = we lead (also: nobody is a member yet), else the slot
static int nudp_lead_slot(void) {
    int best = -1;
    const uint8_t *bk = NU.member ? (nudp_static(), NU.spub) : NULL;
    for (int k = 0; k < NET_MAX_PEERS; k++) {
        if (!nudp_slot_member(k) || !NET.slot[k].sk_set) continue;
        if (!bk || memcmp(NET.slot[k].sk, bk, NNS_DH) < 0) best = k, bk = NET.slot[k].sk;
    }
    return best;
}
static uint8_t nudp_leader(void) {  // the leader's player id (fixed: rule 4)
    int k = nudp_lead_slot();
    return k < 0 ? NET.me : NET.slot[k].p.player;
}
// a UDP room with a friend in it (the room clock's "in a room": alone there is nobody to share a clock with)
static bool nudp_room_with_friend(void) {
    uint8_t ids[NET_MAX_PEERS];
    return nudp_room() && nudp_live_ids(ids) > 0;
}
static double nudp_room_ms(void) { return nudp_room() ? nrt_room(&NU.time, (double)(NU.now ? NU.now : GetTickCount64())) : 0; }  // (the tick's clock, as the time asks)
static int nudp_story_leader(void) { return nudp_room() && NU.member && nudp_lead_slot() < 0; }  // (a fresh copy never leads)
static int nudp_story_ready(void) {
    if (!nudp_room()) return 0;
    int lk = nudp_lead_slot();
    return (lk < 0 && NU.member) || (lk >= 0 && NU.synced && NU.synced_from == NET.slot[lk].p.player && NU.time.have);
}
static void nudp_story_to(int k, const NetStoryMsg *m) {
    uint8_t b[NET_PKT_MAX];
    int n = net_pack_story(NET.me, ++NU.seq_story, m, b, (int)sizeof b);
    if (n > 0 && k >= 0 && k < NET_MAX_PEERS && NET.slot[k].used && NET.slot[k].ip) net_send_to(NET.slot[k].ip, NET.slot[k].port, b, n);
}
static void nudp_story_all(const NetStoryMsg *m) {
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used && NET.slot[k].ip && NET.slot[k].p.st == PEER_LIVE) nudp_story_to(k, m);
}
static int nudp_story_set(const char *key, const void *v, int n) {
    if (!nudp_room() || !nst_set(&NU.story, key, v, n, false)) return 0;
    static NetStoryMsg m;
    memset(&m, 0, sizeof m);
    m.op = NST_SET, m.vlen = (uint16_t)n;
    snprintf(m.key, sizeof m.key, "%s", key);
    if (n) memcpy(m.v, v, (size_t)n);
    nudp_story_all(&m);
    return 1;
}
static int nudp_story_clear(const char *prefix) {
    if (!nudp_room() || !nst_clear(&NU.story, prefix, false)) return 0;
    NetStoryMsg m;
    memset(&m, 0, sizeof m);
    m.op = NST_CLEAR;
    snprintf(m.key, sizeof m.key, "%s", prefix);
    nudp_story_all(&m);
    return 1;
}
static int nudp_story_get(const char *key, void *b, int cap) { return nudp_room() ? nst_get(&NU.story, key, b, cap) : -1; }
// the leader's whole copy to slot k
static void nudp_story_sync_to(int k) {
    static NetStoryMsg m;
    memset(&m, 0, sizeof m);
    m.op = NST_BEGIN, m.count = (uint16_t)nst_count(&NU.story);
    nudp_story_to(k, &m);
    for (int i = 0; i < NROOM_KEYS; i++) {
        const NRoomEnt *e = &NU.story.e[i];
        if (!e->used) continue;
        memset(&m, 0, sizeof m);
        m.op = NST_SET, m.vlen = e->len;
        snprintf(m.key, sizeof m.key, "%s", e->key);
        memcpy(m.v, e->v, e->len);
        nudp_story_to(k, &m);
    }
    memset(&m, 0, sizeof m);
    m.op = NST_END, m.count = (uint16_t)nst_count(&NU.story);
    nudp_story_to(k, &m);
    if (g_net_rel_log) LOG("[net] room: our story (%d key(s)) sent to peer %d \"%s\" (we lead)\n", m.count, k + 1, NET.slot[k].p.name);
}
// (s293 mpsec6 N2) WHAT A LEADER CAN DO TO OUR CLOCK. The leader writes the story key botw.clock:world (sora_clock.h's wire
// value: f64 at, f64 hour, f64 rate, u8 weather, u8 moons, u8 climate) and every guest holds its game's hour there. sora_clock.h
// clock_lead writes: rate = rate_cls ? CLOCK_RATE_NORMAL : 0 (exactly one of two values), the count + 1 for each Blood Moon its
// game plays, the hour at once when it jumps > 0.05 h (a sleep, a time skip) and else every 5 s, never more than 4 writes a
// second (CLOCK_GAP_MS). A value from a member that leads is taken only when:
//  - its rate is exactly 0 or 1/60000 (else: a guest's game would run its clock at the leader's speed: up to 1 h a second);
//  - at most NUDP_CK_PER_S values a second;
//  - its hour (run on to our room time) is within NUDP_CK_JUMP_H of the last value's (run on), or the last such jump was
//    NUDP_CK_JUMP_MS ago (the leader's next 5 s write carries a refused one);
//  - its count is the last one or the last one + 1, and a + 1 at most once per NUDP_CK_MOON_MS (a Blood Moon each value =
//    review 2 N2's "Blood Moon spam"; the next writes carry a refused + 1 again).
// The first value from a new leader is taken as it is (sora_clock.h's own rule: "the first count after a join is adopted").
// Weather / climate are not bounded here: sora_world_weather_force refuses a type >= WX_TYPES. Melty rooms: not here (Melty's
// own story path, unchanged).
#ifndef CLOCK_KEY
#define CLOCK_KEY "botw.clock:world"
#endif
#define NUDP_CK_RATE (1.0 / 60000.0)  // (= sora_clock.h CLOCK_RATE_NORMAL: this header also stands alone in rel_test)
#define NUDP_CK_PER_S 5
#define NUDP_CK_JUMP_H 0.25            // (= sora_clock.h CLOCK_BIG_H: a guest apply that jumps more is "big")
#ifndef CLOCK_WIRE_LEN
#define CLOCK_WIRE_LEN 27              // (= sora_clock.h: every copy of this build writes exactly 27 bytes)
#endif
#define NUDP_CK_DRIFT_H 0.5            // (s297 review 3 S1) small (non-jump) hour steps: at most this much in NUDP_CK_JUMP_MS
#define NUDP_CK_JUMP_MS 30000          // GUESS: sleeps / time skips are many seconds apart (s297 S1: 10 s -> 30 s; a refused jump is only late: the leader writes again every 5 s)
#define NUDP_CK_MOON_MS 600000         // GUESS: a Blood Moon plays at a game midnight: game days are 24 real minutes at the normal rate
static double nudp_ck_hour(double hour, double at, double rate, double now) {  // (sora_clock.h clock_at, standalone)
    double h = fmod(hour + (now - at) * rate, 24.0);
    if (h < 0) h += 24.0;
    return h;
}
static bool nudp_clock_gate(const uint8_t *v, int n, uint64_t now) {
    if (n < 24) return true;  // (sora_clock.h refuses it itself: too short)
    if (n != CLOCK_WIRE_LEN) {  // (s297 review 3 S1: a 24 / 25-byte value without the count reset the gate's last count -> any count passed)
        NU.st.ck_gate++;
        if (g_net_rel_log || (NU.st.ck_gate & (NU.st.ck_gate - 1)) == 0) LOG("[net] room: the leader's clock value not taken: it is not %d bytes (%u so far)\n", CLOCK_WIRE_LEN, NU.st.ck_gate);
        return false;
    }
    double at, hour, rate;
    memcpy(&at, v, 8), memcpy(&hour, v + 8, 8), memcpy(&rate, v + 16, 8);
    if (!isfinite(at) || !isfinite(hour) || !isfinite(rate) || !(fabs(at) < 1e13)) return true;  // (sora_clock.h's decode refuses it, logged once)
    int moons = n >= 26 ? v[25] : -1;
    const char *why = NULL;
    double rnow = nudp_room_ms();
    if (rate != 0.0 && rate != NUDP_CK_RATE) why = "its clock rate is not 0 or the normal one";
    else if (NU.ckg.have) {
        if (!NU.ckg.win_at || now >= NU.ckg.win_at + 1000 || now < NU.ckg.win_at) NU.ckg.win_at = now ? now : 1, NU.ckg.win_n = 0;
        double d = fabs(nudp_ck_hour(hour, at, rate, rnow) - nudp_ck_hour(NU.ckg.hour, NU.ckg.at, NU.ckg.rate, rnow));
        if (d > 12) d = 24 - d;
        bool jump = d > NUDP_CK_JUMP_H, moon = moons >= 0 && NU.ckg.moons >= 0 && moons != NU.ckg.moons;
        if (!NU.ckg.drift_at || now >= NU.ckg.drift_at + NUDP_CK_JUMP_MS || now < NU.ckg.drift_at) NU.ckg.drift_at = now ? now : 1, NU.ckg.drift = 0;
        if (NU.ckg.win_n >= NUDP_CK_PER_S) why = "more than 5 values a second";
        else if (!jump && NU.ckg.drift + d > NUDP_CK_DRIFT_H) why = "small hour steps add up to more than 0.5 h in 30 s";
        else if (jump && NU.ckg.jump_at && now < NU.ckg.jump_at + NUDP_CK_JUMP_MS && now >= NU.ckg.jump_at) why = "a 2nd big hour jump within 30 s";
        else if (moon && moons != ((NU.ckg.moons + 1) & 0xff)) why = "its Blood Moon count is not the last one + 1";
        else if (moon && NU.ckg.moon_at && now < NU.ckg.moon_at + NUDP_CK_MOON_MS && now >= NU.ckg.moon_at) why = "a 2nd Blood Moon within 10 minutes";
        if (!why) {
            NU.ckg.win_n++;
            if (jump) NU.ckg.jump_at = now ? now : 1;
            else NU.ckg.drift += d;
            if (moon) NU.ckg.moon_at = now ? now : 1;
        }
    } else if (rate == 0.0 || rate == NUDP_CK_RATE) {
        // (s298, review 4 M1) a new leader's first value (the gate was reset by a leader change, not a new session: moons >= 0 =
        // a value was taken before): its hour is taken as it is (his clock may differ), but the timers of the last leader hold
        // (kept at the change): a big hour jump within 30 s of the last one is refused, and another Blood Moon count (any:
        // the rooms may differ) is taken only 10 minutes after the last count change. Flipping who leads (2.5 s quiet, back)
        // reset the whole gate: count + 1 and a 6 h jump every 2.7 s (rev4 poc_flip).
        if (NU.ckg.moons >= 0) {
            double d = fabs(nudp_ck_hour(hour, at, rate, rnow) - nudp_ck_hour(NU.ckg.hour, NU.ckg.at, NU.ckg.rate, rnow));
            if (d > 12) d = 24 - d;
            bool jump = d > NUDP_CK_JUMP_H, moon = moons >= 0 && moons != NU.ckg.moons;
            if (!NU.ckg.drift_at || now >= NU.ckg.drift_at + NUDP_CK_JUMP_MS || now < NU.ckg.drift_at) NU.ckg.drift_at = now ? now : 1, NU.ckg.drift = 0;
            if (jump && NU.ckg.jump_at && now < NU.ckg.jump_at + NUDP_CK_JUMP_MS && now >= NU.ckg.jump_at) why = "a new leader's big hour jump within 30 s of the last";
            else if (!jump && NU.ckg.drift + d > NUDP_CK_DRIFT_H) why = "a new leader's small hour steps add up to more than 0.5 h in 30 s";  // (review 5 L5)
            else if (moon && NU.ckg.moon_at && now < NU.ckg.moon_at + NUDP_CK_MOON_MS && now >= NU.ckg.moon_at) why = "a new leader's other Blood Moon count within 10 minutes of the last";
            if (!why) {
                if (jump) NU.ckg.jump_at = now ? now : 1;
                else NU.ckg.drift += d;
                if (moon) NU.ckg.moon_at = now ? now : 1;
            }
        }
    }
    if (why) {
        NU.st.ck_gate++;
        if (g_net_rel_log || (NU.st.ck_gate & (NU.st.ck_gate - 1)) == 0) LOG("[net] room: the leader's clock value not taken: %s (%u so far)\n", why, NU.st.ck_gate);
        return false;
    }
    NU.ckg.have = true, NU.ckg.at = at, NU.ckg.hour = hour, NU.ckg.rate = rate;
    NU.ckg.moons = moons;  // (n == CLOCK_WIRE_LEN: always a count; s297 S1 removed the "no count = not known" reset)
    return true;
}
static void nudp_story_recv(int k, const uint8_t *b, int n) {
    if (!nudp_room()) { NU.st.story_off++; return; }
    static NetStoryMsg m;
    uint8_t pl = 0;
    uint16_t sq = 0;
    if (!net_unpack_story(b, n, &pl, &sq, &m)) { NU.st.story_bad++; return; }
    NU.st.story_rx++;
    uint8_t from = NET.slot[k].p.player;
    // (s293 mpsec5 F5) the story is the leader's (Melty's story_set: "the leader's writes"; sora_clock.h writes only as the
    // leader): a SET / CLEAR from any other member is refused, as BEGIN / END. A new leader's full copy (BEGIN..END) follows
    // when we see him lead, so a write refused in the handover window comes back in it
    bool lead = nudp_slot_member(k) && nudp_lead_slot() == k;  // (s293 mpsec6: the slot, by key; was its id == the lowest id)
    if ((m.op == NST_SET || m.op == NST_CLEAR) && !lead) NU.st.story_notlead++;
    else if (m.op == NST_SET && !strcmp(m.key, CLOCK_KEY) && !nudp_clock_gate(m.v, m.vlen, NU.now)) {}  // (s293 mpsec6 N2: counted there)
    else if (m.op == NST_SET) nst_set(&NU.story, m.key, m.v, m.vlen, true);
    else if (m.op == NST_CLEAR) nst_clear(&NU.story, m.key, true);
    else if (m.op == NST_BEGIN && lead) NU.syncing = true, NU.sync_from = from, nst_sync_begin(&NU.story);  // (s292 review L9: only the leader's, as END)
    else if (m.op == NST_MEMBER) {
        NudpPeer *e = nudp_find(NET.slot[k].ip, NET.slot[k].port);
        if (e && !e->member) {
            e->member = true;
            if (g_net_rel_log) LOG("[net] room: peer %d \"%s\" is a room member\n", k + 1, NET.slot[k].p.name);
        }
    }
    else if (m.op == NST_END && NU.syncing && NU.sync_from == from && lead) {  // (only the leader's copy: its MEMBER came before its BEGIN, same reliable stream)
        // (the leader as we see it now, even when our own room tick has not seen it lead yet)
        NU.syncing = false;
        int gone = nst_sync_end(&NU.story);
        bool was = NU.synced && NU.synced_from == from;
        NU.synced = true, NU.synced_from = from;
        if (!NU.member) NU.member = true, memset(NU.mem_j, 0, sizeof NU.mem_j);  // (in the room now: we say so to everyone)
        if (!was || g_net_rel_log)
            LOG("[net] room: the leader's story is here (peer %d \"%s\": %d key(s), %d of ours gone)\n", k + 1, NET.slot[k].p.name, nst_count(&NU.story), gone);
    }
}
static void nudp_rtime_recv(int k, const uint8_t *b, int n, uint64_t now) {
    if (!nudp_room()) { NU.st.story_off++; return; }
    uint8_t pl = 0, target = 0;
    int op = 0;
    double t0 = 0, room = 0;
    if (!net_unpack_rtime(b, n, &pl, &op, &target, &t0, &room) || target != NET.me) { NU.st.story_bad++; return; }
    NU.st.rt_rx++;
    if ((op == NRT_ASK || op == NRT_ASK_SYNC) && nudp_lead_slot() < 0 && NU.member) {
        if (op == NRT_ASK_SYNC && (!NU.sync_at[k] || now >= NU.sync_at[k] + NUDP_RESYNC_MS)) {  // (his ask says our copy has not reached him)
            NU.sync_at[k] = now ? now : 1;
            if (g_net_rel_log) LOG("[net] room: peer %d \"%s\" has no copy of our story yet: sent again\n", k + 1, NET.slot[k].p.name);
            nudp_story_sync_to(k);
        }
        uint8_t o[NET_RTIME_ANS_LEN];
        int m = net_pack_rtime(NET.me, ++NU.seq_rt, NRT_ANS, NET.slot[k].p.player, t0, nrt_room(&NU.time, (double)now), o, (int)sizeof o);
        if (m > 0) net_send_to(NET.slot[k].ip, NET.slot[k].port, o, m);
    } else if (op == NRT_ANS && nudp_lead_slot() == k) {
        // (s293 mpsec6 N2) only the answer to one of OUR asks (its t0 is the ms we sent: each one taken once): an answer nobody
        // asked for set the room time to anything (review 2: 285 years)
        int a = -1;
        for (int i = 0; i < 4; i++) if (NU.ask_t0[i] != 0 && NU.ask_t0[i] == t0) a = i;
        if (a < 0) { NU.st.rt_unasked++; return; }
        NU.ask_t0[a] = 0;
        // ... and after the first one, the leader's room time moves by the round trip's half at most (its clock is ITS
        // monotonic ms + its offset, which stays: off = room + rtt / 2 - now changes by < NRT_RTT_MAX / 2 between two answers).
        // A new leader's first answer may move it more (two rooms that met: their times differ by anything), once per 10 s
        double rtt = (double)now - t0, off = room + rtt / 2 - (double)now;
        bool big = NU.rt_ever && fabs(off - NU.time.off) > NRT_RTT_MAX;
        if (big && (NU.time.have || (NU.rt_jump_at && now < NU.rt_jump_at + 10000 && now >= NU.rt_jump_at))) {
            NU.st.rt_jump++;
            if (g_net_rel_log || (NU.st.rt_jump & (NU.st.rt_jump - 1)) == 0)
                LOG("[net] room: the leader's room time answer moves ours by %.0f ms: not taken (%u so far)\n", off - NU.time.off, NU.st.rt_jump);
            return;
        }
        bool first = !NU.time.have;
        if (nrt_answer(&NU.time, t0, room, (double)now)) {
            if (big) NU.rt_jump_at = now ? now : 1;
            NU.rt_ever = true;
            if (first || g_net_rel_log)
                LOG("[net] room: room time from the leader (peer %d \"%s\"): offset %.0f ms, round trip %.0f ms\n", k + 1, NET.slot[k].p.name, NU.time.off, (double)now - t0);
        }
    }
}
// once a net_tick: who leads, the leader's copy to new guests, a guest's time asks
static void nudp_room_tick(uint64_t now) {
    if (!nudp_room()) { NU.leader_known = false, NU.synced = NU.syncing = false; return; }
    if (!NU.member) {  // (founding: NUDP_FOUND_MS without a member in sight, alone or not: a copy coming back is alone at first)
        uint8_t ids[NET_MAX_PEERS];
        bool any = nudp_live_ids(ids) > 0, mem = false;
        for (int k = 0; k < NET_MAX_PEERS; k++) mem = mem || nudp_slot_member(k);
        if (mem) NU.found_at = 0;
        else if (!NU.found_at) NU.found_at = now ? now : 1;
        if (NU.found_at && now >= NU.found_at + NUDP_FOUND_MS) {
            NU.member = true, memset(NU.mem_j, 0, sizeof NU.mem_j);
            LOG("[net] room: no room member seen for %d s: this copy founds the room (%s)\n", NUDP_FOUND_MS / 1000, any ? "with its peers" : "alone so far");
        }
    }
    if (NU.member) {  // (every live slot hears it once per join)
        static NetStoryMsg mm;
        for (int k = 0; k < NET_MAX_PEERS; k++) {
            NetPeerSlot *s = &NET.slot[k];
            uint64_t j = s->used && s->ip && s->p.st == PEER_LIVE ? s->joined_ms + 1 : 0;
            if (j && (NU.mem_j[k] != j || now >= NU.mem_at[k] + NUDP_MEMBER_MS)) {
                NU.mem_j[k] = j, NU.mem_at[k] = now;
                memset(&mm, 0, sizeof mm), mm.op = NST_MEMBER;
                nudp_story_to(k, &mm);
            } else if (!j) NU.mem_j[k] = 0;
        }
    }
    int lk = nudp_lead_slot();  // (s293 mpsec6 N2: by static key)
    uint8_t l = lk < 0 ? NET.me : NET.slot[lk].p.player;
    const uint8_t *lkey = lk < 0 ? (nudp_static(), NU.spub) : NET.slot[lk].sk;
    if (!NU.leader_known || memcmp(lkey, NU.leader_key, NNS_DH) != 0 || l != NU.leader) {
        if (!NU.lead_said_at || now >= NU.lead_said_at + 1000 || now < NU.lead_said_at) {  // (s293 mpsec6: one line a second, the rest counted)
            LOG("[net] room: leader %s (player %u)%s%s%s\n", lk < 0 ? "is us" : NET.slot[lk].p.name, l,
                NU.leader_known ? " (the leader changed: no election, the member with the lowest static key leads)" : "",
                lk < 0 && !NU.member ? " (no room member seen yet: we lead nothing until we found the room)" : "",
                NU.lead_quiet ? " (earlier changes not logged: one line a second)" : "");
            NU.lead_said_at = now ? now : 1, NU.lead_quiet = 0;
        } else NU.lead_quiet++, NU.st.lead_quiet++;
        if (lk < 0) memset(NU.sent_j, 0, sizeof NU.sent_j), memset(NU.sync_at, 0, sizeof NU.sync_at);  // (every guest gets our copy)
        else {
            if (NU.synced && NU.synced_from != l) NU.synced = false;  // (a copy from the new leader that came first stays)
            nrt_reset_samples(&NU.time), NU.next_ask = now, NU.asks = 0;
        }
        memset(NU.ask_t0, 0, sizeof NU.ask_t0);  // (s293 mpsec6: asks to the old leader are not answered by the new one)
        NU.ckg.have = false;  // (a new leader's first clock value: its hour as it is; s298 review 4 M1 + review 5 L5: the last count, jump_at, moon_at and the small-step budget are KEPT, nudp_clock_gate's new-leader rule)
        NU.leader_known = true, NU.leader = l, memcpy(NU.leader_key, lkey, NNS_DH);
    }
    if (lk < 0 && NU.member) {
        for (int k = 0; k < NET_MAX_PEERS; k++) {
            NetPeerSlot *s = &NET.slot[k];
            uint64_t j = s->used && s->ip && s->p.st == PEER_LIVE ? s->joined_ms + 1 : 0;
            if (j && NU.sent_j[k] != j) NU.sent_j[k] = j, nudp_story_sync_to(k);
            else if (!j) NU.sent_j[k] = 0;
        }
    } else if (now >= NU.next_ask) {
        int k = lk;
        NU.next_ask = now + (NU.asks++ < 4 ? NUDP_ASK_FAST_MS : NUDP_ASK_MS);
        uint8_t o[NET_RTIME_ASK_LEN];
        int op = NU.synced && NU.synced_from == l ? NRT_ASK : NRT_ASK_SYNC;  // (SYNC = "your story has not reached me")
        int m = k >= 0 ? net_pack_rtime(NET.me, ++NU.seq_rt, op, l, (double)now, 0, o, (int)sizeof o) : -1;
        if (m > 0) {
            NU.ask_t0[NU.ask_w] = (double)now, NU.ask_w = (NU.ask_w + 1) & 3;  // (s293 mpsec6 N2: the answer must name one of these)
            net_send_to(NET.slot[k].ip, NET.slot[k].port, o, m);
        }
    }
}
// net_set_on: a new session (on) / the end of one (off): the reliable state, every key and the room go
static void nudp_session(bool on) {
    nudp_reset_all();
    memset(&NU.story, 0, sizeof NU.story);
    NU.leader_known = NU.synced = NU.syncing = false;
    memset(NU.sent_j, 0, sizeof NU.sent_j), memset(NU.sync_at, 0, sizeof NU.sync_at), memset(NU.mem_j, 0, sizeof NU.mem_j);
    NU.member = false, NU.found_at = 0;  // (a new session: fresh until it founds the room or takes a leader's copy)
    if (on) memset(&NU.time, 0, sizeof NU.time);  // (a fresh room's time is ours until a leader says otherwise)
    NU.reroll_at = 0, NU.reroll_n = 0, NU.rt_ever = false, NU.rt_jump_at = 0;  // (s293 mpsec6)
    memset(NU.ask_t0, 0, sizeof NU.ask_t0), memset(&NU.ckg, 0, sizeof NU.ckg), NU.ckg.moons = -1;
}
// net_set_on(true) on the UDP path: one line (+ the HUD once when there is no key)
static void nudp_on_log(void) {
    if (NUDP_RAW()) return;
    if (nudp_keyed())
        LOG("[net] room key set: only copies with the same SAVAGEWIND_SORA_NET_KEY can join (Noise IXpsk2 handshake, a static key per copy, ChaCha20-Poly1305 frames); no LAN broadcast (pins only); release %s, UDP net %d; reliable %s, UDP room %s\n",
            nudp_release(), NET_UDP_VERSION, g_net_rel ? "on" : "OFF (set netrel 1)", g_net_udproom ? "on" : "OFF (set udproom 1)");
    else {
        LOG("[net] NO ROOM KEY (SAVAGEWIND_SORA_NET_KEY is %s): this copy joins nobody and nobody can join it; set the same room key on every copy\n",
            NU.key_short ? "too short: 12 or more characters" : "not set");
        if (!NU.nokey_hud) NU.nokey_hud = true, nudp_hud(NU.key_short ? "Room key too short (12+ characters): multiplayer is off" : "No room key: multiplayer is off");
    }
}

// (s292 crypt) our handshake towards e: sent again while no Y came (every 250 ms the first 2 s, then every second); after
// NUDP_HI_MS a new one while he is still wanted (a slot, a pin, packets waiting), else it ends
static void nudp_hi_tick(NudpPeer *e, NRel *r, uint64_t now) {
    if (!e->hi_on) return;
    if (now >= e->hi_at + NUDP_HI_MS) {
        if (net_slot_at(e->ip, e->port) >= 0 || nudp_wanted(e->ip, e->port) || (r && nrel_inflight(r))) nudp_hi_start(e, now);
        else nudp_hi_wipe(e);
        return;
    }
    uint64_t gap = now < e->hi_at + 2000 ? NUDP_HI_RESEND_MS : 1000;
    if (now >= e->hi_sent + gap) nudp_hi_send(e, now);
}
// once a net_tick (after the receive and every send of the tick): handshakes, resends, give-ups, acks, the room, a waiting HUD line
static void nudp_pump(uint64_t now) {
    NU.now = now;
    if (NU.hud_pend[0] && g_nudp_hud) g_nudp_hud(NU.hud_pend), NU.hud_pend[0] = 0;
    if (NET.melty || NUDP_RAW() || !nudp_keyed()) return;
    for (int i = 0; i < NUDP_HP; i++)  // (answered handshakes whose first frame never came)
        if (NU.hp[i].used && now >= NU.hp[i].at + NUDP_HP_MS) nudp_eseen_drop(NU.hp[i].e8), nudp_hp_free(&NU.hp[i]);
    nudp_room_tick(now);
    for (int i = 0; i < NUDP_HS; i++) {
        NudpPeer *e = &NU.p[i];
        if (!e->used) continue;
        NRel *r = NUDP_REL(e);
        if (now > e->last + NUDP_IDLE_MS && now > e->seen + NUDP_IDLE_MS && !(r && nrel_inflight(r)) && net_slot_at(e->ip, e->port) < 0) { nudp_free(e); continue; }  // (an address gone quiet)
        nudp_ctr_check(e);  // (s292 mpsec2 L4: at most 64 resends + 1 ack below; the end is 65536 frames away)
        if (e->tx_ok && !e->hi_on && now >= e->tx_at + NUDP_REKEY_MS && now < e->last + NUDP_MOVE_MS) {  // (the key's age, while he plays)
            NU.st.rekey_age++;
            if (g_net_rel_log) {
                char t[16];
                LOG("[net] %s:%u: our key towards it is %d minutes old: a new handshake (%u so far)\n", net_ip_txt(e->ip, t), e->port, NUDP_REKEY_MS / 60000, NU.st.rekey_age);
            }
            nudp_hi_start(e, now);
        }
        // (s293 mpsec6, review 2 N5; WireGuard's rule: a handshake when data was sent and nothing came back for KEEPALIVE +
        // REKEY_TIMEOUT, 15 s there) our key carries frames to it (one in the last second) but nothing of his came for
        // NUDP_DEAF_MS: his copy may have no key for ours and no way to say so (it restarted and we are not an address it
        // chose: its "no key" C goes nowhere). A new handshake, at most one per NUDP_DEAF_MS (a friend's long load: harmless)
        if (e->tx_ok && !e->hi_on && e->sent_at && now < e->sent_at + 1000 && now >= e->last + NUDP_DEAF_MS && now >= e->tx_at + NUDP_DEAF_MS &&
            (!e->deaf_at || now >= e->deaf_at + NUDP_DEAF_MS || now < e->deaf_at)) {
            e->deaf_at = now ? now : 1, NU.st.deaf++;
            if (g_net_rel_log || (NU.st.deaf & (NU.st.deaf - 1)) == 0) {
                char t[16];
                LOG("[net] %s:%u: we send, nothing came back for %d s: a new handshake towards it (%u so far)\n", net_ip_txt(e->ip, t), e->port, NUDP_DEAF_MS / 1000, NU.st.deaf);
            }
            nudp_hi_start(e, now);
        }
        if (!e->tx_ok && !e->hi_on && r && (nrel_inflight(r) || r->ack_due)) nudp_hi_start(e, now);  // (reliable work waits for our key)
        nudp_hi_tick(e, r, now);
        if (!r || !nudp_tx_ready(e, now)) continue;
        uint8_t f[NUF_MAX];
        int cur = 0, gave = 0, s, budget = NUDP_RESEND_PER_TICK;
        while (budget > 0 && e->tx_ok && (s = nrel_tx_due(r, now, &cur, &gave)) >= 0) {  // (s293 mpsec5 F6: nudp_ctr may end the key mid-round)
            const NRelTx *t = nrel_tx_at(r, (uint16_t)s);
            int fn = nuf_pack_t(e->txk, NUF_R, e->tx_sess, (uint16_t)s, r->tx_base, 0, t->b, t->len, f, (int)sizeof f, e->echo, nudp_ctr(e));
            nudp_frame_send(f, fn, e->ip, e->port);
            NU.st.resent++, budget--;
        }
        if (gave) {
            NU.st.gaveup += (uint32_t)gave;
            if (g_net_rel_log || now >= e->gave_said + NUDP_NOTE_MS) {
                char t[16];
                e->gave_said = now;
                LOG("[net] reliable: %d packet(s) to %s:%u given up (no ack in %d s; %u so far)\n", gave, net_ip_txt(e->ip, t), e->port, NREL_GIVEUP_MS / 1000, NU.st.gaveup);
            }
        }
        if (r->ack_due && r->rx_any && e->tx_ok) {
            uint16_t ack;
            uint64_t sack;
            nrel_ack_fields(r, &ack, &sack);
            int fn = nuf_pack_ack_t(e->txk, e->tx_sess, ack, sack, r->rx_sess, f, (int)sizeof f, e->echo, nudp_ctr(e));
            if (nudp_frame_send(f, fn, e->ip, e->port) > 0) NU.st.acks_tx++;
            r->ack_due = false;
        }
    }
}

static void nudp_diag(void) {
    if (NET.melty) return;
    uint32_t sent = 0, acked = 0, rnew = 0, rdup = 0, rold = 0, rahead = 0, rskip = 0, rreset = 0, inflight = 0;
    int hs = 0, keyed = 0, hp = 0;
    for (int i = 0; i < NUDP_HS; i++) hs += NU.p[i].used, keyed += NU.p[i].used && NU.p[i].tx_ok && NU.p[i].rx_ok;
    for (int i = 0; i < NUDP_HP; i++) hp += NU.hp[i].used;
    for (int i = 0; i < NUDP_PEERS; i++) {
        if (!NU.rel_own[i]) continue;
        const NRel *r = &NU.rel[i];
        sent += r->st.sent, acked += r->st.acked, rnew += r->st.rx_new, rdup += r->st.rx_dup, rold += r->st.rx_old;
        rahead += r->st.rx_ahead, rskip += r->st.rx_skip, rreset += r->st.rx_reset, inflight += (uint32_t)nrel_inflight(r);
    }
    uint8_t l = nudp_leader();
    LOG("[net] udp: key %s, release %s, UDP net %d%s; frames tx %u rx %u; refused: no key tx %u rx %u, wrong key %u, bad seal %u, old release %u, other version %u, bad %u, junk %u, replayed / stale %u; lines not written %u%s\n",
        nudp_keyed() ? "set" : "NOT SET", nudp_release(), NET_UDP_VERSION, NUDP_RAW() ? " (raw test mode)" : "", NU.st.tx, NU.st.rx,
        NU.st.nokey_tx, NU.st.nokey_rx, NU.st.badtag, NU.st.bad_aead, NU.st.oldsn, NU.st.otherver, NU.st.bad, NU.st.junk, NU.st.replay, NU.note_quiet,
        NU.st.rnd_fallback ? "; NO OS RANDOM (weak keys)" : "");
    LOG("[net] udp handshake: addresses %d of %d (both keys %d), waiting %d of %d; ours sent %u, keys made %u (renewed: counter %u, age %u, he had none %u), Y not ours %u, waiting to send %u; "
        "his answered %u, again %u, refused (seen) %u, bad %u, without cookie %u, not answered (16 a second) %u, taken into use %u, first frame elsewhere %u; no key for %u (\"no key\" sent %u); cookies sent %u, not sent (rate) %u, no entry free %u, counter jumps %u\n",
        hs, NUDP_HS, keyed, hp, NUDP_HP, NU.st.hs_tx, NU.st.keyed, NU.st.renew, NU.st.rekey_age, NU.st.ring, NU.st.y_bad, NU.st.wait_tx,
        NU.st.hs_rx, NU.st.hs_dup, NU.st.hs_replay, NU.st.hs_bad, NU.st.hs_ck, NU.st.bind_quiet, NU.st.bound, NU.st.unproven, NU.st.unbound, NU.st.nokey_c,
        NU.st.ans, NU.st.ans_quiet, NU.st.hs_full, NU.st.jumps);
    LOG("[net] udp identity: this copy's static key %s; slots bound %u; refused: another copy at a slot's address %u, another copy's player id %u, no static key %u; "
        "packets not sent (a slot's key answered by another copy) %u; frames of an unknown session not answered (not our address) %u; keys ended at the counter stop %u\n",
        NU.sk_set ? "made" : "not yet", NU.st.id_bind, NU.st.id_other, NU.st.id_claim, NU.st.id_nokey, NU.st.id_tx, NU.st.nokey_quiet, NU.st.ctr_stop);
    LOG("[net] udp addresses: cookies taken %u, not ours %u, stale %u; frames of a session from another address %u (2nd copies %u), moved %u, waiting to move %u; slots moved to his live address %u (not: %u); ticks at the read cap %u\n",
        NU.st.c_rx, NU.st.c_bad, NU.st.c_stale, NU.st.elsewhere, NU.st.relay, NU.st.moved, NU.st.mv_wait, NU.st.follow, NU.st.follow_no, NU.st.rd_cap);
    LOG("[net] udp reliable %s: sent %u resent %u acked %u gave up %u full %u in flight %u; rx new %u dup %u old %u ahead %u skipped %u resets %u before a slot %u; acks tx %u rx %u\n",
        g_net_rel ? "on" : "OFF", sent, NU.st.resent, acked, NU.st.gaveup, NU.st.full, inflight, rnew, rdup, rold, rahead, rskip, rreset, NU.st.noslot, NU.st.acks_tx, NU.st.acks_rx);
    LOG("[net] udp room %s: leader %u%s, story %d key(s)%s, room time %s (offset %.0f ms), story rx %u bad %u off %u not the leader %u, time rx %u\n",
        nudp_room() ? "up" : g_net_udproom ? "down" : "OFF (set udproom 1)", l, l == NET.me ? " (us)" : "", nst_count(&NU.story),
        l == NET.me ? "" : NU.synced && NU.synced_from == l ? " (the leader's copy)" : " (waiting for the leader's copy)",
        l == NET.me ? "ours" : NU.time.have ? "synced" : "not yet", NU.time.off, NU.st.story_rx, NU.st.story_bad, NU.st.story_off, NU.st.story_notlead, NU.st.rt_rx);
    // (s293 mpsec6, review 2 N1 / N2 / N5 / N6) the new bounds' counts
    LOG("[net] udp bounds: handshakes not answered (one address over 4 a second) %u, (all over %d a second) %u, X25519 work over %d a tick %u; failed Y over 4 a second %u; "
        "an address's waiting handshakes replaced (over %d) %u; deaf keys renewed %u; ids: fixed-id refusals %u, our id named by another copy %u (told: id taken %u, heard %u), "
        "our packets back %u, re-rolls %u (refused %u); room time answers not asked for %u, jumps refused %u; the leader's clock values refused %u; leader lines not written %u\n",
        NU.st.hs_ip, NUDP_BIND_ALL, NU.st.bind_quiet, NUDP_X_TICK, NU.st.x_quiet, NU.st.y_quiet, NUDP_HP_IP, NU.st.hp_ip, NU.st.deaf, NU.st.id_fixed, NU.st.id_mine,
        NU.st.idc_tx, NU.st.idc_rx, NU.st.id_echo, NU.st.reroll, NU.st.reroll_no, NU.st.rt_unasked, NU.st.rt_jump, NU.st.ck_gate, NU.st.lead_quiet);
}

static bool nudp_live_set(const char *key, int v) {
    if (!strcmp(key, "netrel")) {
        if (g_net_rel == (v != 0)) return true;
        g_net_rel = v != 0;
        nudp_reset_all();  // (what was in flight goes; both ends start new sessions)
        LOG("[net] reliable layer %s\n", g_net_rel ? "on (events resent until acked, in order, once; the UDP room features can run)"
                                                   : "OFF (set netrel 0: every packet sent once as before; the UDP room features stay off)");
    } else if (!strcmp(key, "netrellog")) {
        g_net_rel_log = v != 0;
        LOG("[net] reliable log %s\n", g_net_rel_log ? "on" : "off");
    } else if (!strcmp(key, "udproom")) {
        if (g_net_udproom == (v != 0)) return true;
        g_net_udproom = v != 0;
        LOG("[net] UDP room %s\n", g_net_udproom ? "on (netloot / netobjs / nopause / the room clock... run in a UDP room as in a Melty one)"
                                                 : "OFF (set udproom 0: those features run in Melty rooms only, as before)");
    } else return false;
    return true;
}
// (s292 review L5) a live line for the log: everything after its first "key" (any case) is "***", so a mistyped
// "net Key x" / "net keyx" / "net key<TAB>x" never logs a passphrase
static const char *nudp_mask_key(const char *ln, char *out, int cap) {
    if (!out || cap < 8) return "";
    int n = 0;
    for (; ln && ln[n] && n < cap - 5; n++) {
        if ((ln[n] | 0x20) == 'k' && (ln[n + 1] | 0x20) == 'e' && (ln[n + 2] | 0x20) == 'y') {
            if (n + 3 < cap - 5) {
                memcpy(out, ln, (size_t)n + 3);
                n += 3;
                if (ln[n]) { memcpy(out + n, " ***", 4); n += 4; }
            } else if (ln[n]) { memcpy(out + n, "***", 3); n += 3; }  // ("key" itself does not fit: hide from here)
            out[n] = 0;
            return out;
        }
        out[n] = ln[n];
    }
    out[n] = 0;
    return out;
}
// live "net key <passphrase>" (lab): a new room key; every key + reliable session starts over (the passphrase is never logged).
// (s292 review M3) a live rewrite re-applies every line: the same key again (or no key again) = nothing happens, no log, and
// (s292 crypt) no Argon2 run (a keyed hash of the passphrase tells "the same" apart)
static void nudp_key_line(const char *pass) {
    nudp_key_read();  // (the env key first: a live line equal to it changes nothing)
    if (nkey_too_short(pass)) {  // (s293 mpsec5: 12+ typed; the key we have stays)
        const char *q;
        LOG("[net] live room key refused: too short (%u characters, %d or more needed); the room key stays as it was\n", (unsigned)nkey_trim(pass, &q), NKEY_MIN);
        return;
    }
    if (nkey_same_pass(&NU.key, pass)) return;
    bool had = NU.key.set;
    nkey_derive(&NU.key, pass);  // (wipes the old key first)
    NU.key_short = false;
    nudp_reset_all();
    const char *p;
    bool want = nkey_trim(pass, &p) > 0;
    LOG("[net] room key %s%s\n", NU.key.set ? "set by the live file" : want ? "NOT set (64 MiB for Argon2 not available): this copy joins nobody" : "cleared: this copy joins nobody",
        had && NU.key.set ? " (changed: every session starts over)" : "");
    // (s292 mpsec L6: no key-derived bits in the log: a posted log was an offline check for passphrase guesses)
}

// ---- the room's story calls (sora_melty_story_*'s shape): Melty's in a Melty room, else the UDP room's ----
static double nroom_now_ms(void) { return NET.melty ? sora_melty_now_ms() : nudp_room_ms(); }
static int nroom_story_ready(void) { return NET.melty ? sora_melty_story_ready() : nudp_story_ready(); }
static int nroom_story_leader(void) { return NET.melty ? sora_melty_story_leader() : nudp_story_leader(); }
static int nroom_story_set(const char *k, const void *v, int n) { return NET.melty ? sora_melty_story_set(k, v, n) : nudp_story_set(k, v, n); }
static int nroom_story_clear(const char *p) { return NET.melty ? sora_melty_story_clear(p) : nudp_story_clear(p); }
static int nroom_story_get(const char *k, void *b, int cap) { return NET.melty ? sora_melty_story_get(k, b, cap) : nudp_story_get(k, b, cap); }

// ---- for the features (sora_net.h): what kind of session this is ----
// the transport delivers events once and in order (Melty's room, or the UDP path's reliable layer): no own repeats
static bool net_rel_path(void) { return NET.melty || nudp_rel_active(); }
// this session is a room (Melty's, or a UDP room) - connected or not yet
static bool net_room_path(void) { return NET.melty || nudp_room(); }
// a room that is up now (Melty: connected; UDP: a room as above)
static bool net_room_up(void) { return NET.melty ? sora_melty_connected() : nudp_room(); }
