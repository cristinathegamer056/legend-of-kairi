// sora_net_rel.h (s292 mpcore, GitHub multiplayer phase 1a: A1 + A3 + A4's wire, docs/GITHUB_MP_PLAN_2026-11-27.md).
// The UDP FRAME around the mod's own packets, used only on the mod's UDP path (!NET.melty; the glue is sora_net_udp.h).
// A Melty room never sees a frame: its packets stay the plain "SN" NET_VERSION 12 packets, byte for byte as before.
// Pure: no socket, no game, no Windows call; host-tested by runtime/test/rel_test.c.
//
// (s292 crypt) NET_UDP_VERSION 16: the frames are ENCRYPTED. A Noise handshake (sora_noise.h: why that pattern, the Argon2id
// room key) makes a fresh key for each direction of each pair of copies; every frame after it is ChaCha20-Poly1305 (RFC 8439)
// under that key. Before: SipHash tags under the room key itself (signed, not secret).
// (s293 mpsec5) NET_UDP_VERSION 17: the pattern is Noise_IXpsk2_25519_ChaChaPoly_BLAKE2b (was NNpsk0): every copy has a
// static X25519 key of its own (fresh per run) and each handshake proves it; a slot is bound to the static key that made it
// (sora_net_udp.h nudp_slot_bind), so a room-key holder cannot speak as another player (review S293 F4).
// (s293 mpsec6) NET_UDP_VERSION 18: a C frame may say why 2 = "the player id you name is taken here" (review 2 N6: his copy
// picks a new one while it has no slot anywhere); a slot's player id is fixed at its binding (sora_net_udp.h nudp_id_check_k).
//
// FRAME (little-endian):
//   [0] 'K' [1] 'R'  magic ("Kairi Room"; an old build's raw "SN" packet is told apart by it)
//   [2] NET_UDP_VERSION (18; the inner packets keep NET_VERSION 12, which Melty's path pins)
//   [3] kind, [4..7] u32 session (per kind below)
//  Before a session (no key of this pair yet), the room key's MAC key (BLAKE2b-128, keyed) signs the whole frame (last 16 bytes):
//   'H' message 1 of the handshake (the initiator's): [4..7] the session it starts (random, per handshake);
//       [8] release length (0..NUF_REL_MAX), the release text ([A-Za-z0-9._+-]). THIS LAYOUT NEVER CHANGES (also 13-15's), so a
//       copy of another NET_UDP_VERSION can still read whose release it is ("your friend runs X, you run Y");
//       then u64 cookie (the receiver's address cookie for the sender's address, as its last C said; 0 = none; NOT in the
//       Noise transcript, so a resend with a new cookie is the same message 1), then Noise message 1 (e 32 + the sealed
//       static key 32 + 16 + the sealed u32 run id + 16 = 100), then the MAC. The Noise prologue = bytes [0 .. 9 + release length): head + release.
//   'Y' message 2 (the responder's): [4..7] the session it answers; Noise message 2 (e 32 + the sealed static key 32 + 16 + the
//       sealed empty payload's tag 16 = 96); the MAC. 120 bytes.
//   'C' an address cookie: [4..7] the session it answers (his handshake's, or his live session's); [8..15] u64 cookie for the
//       address it goes to; [16] why (0 = show it from this address, 1 = I have no key for that session: start a new
//       handshake, 2 = the player id your packets name is another copy's here: pick a new one); the MAC. 33 bytes (smaller than every frame that earns one: no amplification).
//  After the handshake (the sender's key towards this receiver): [4..7] = the sender's session (the handshake's), then the
//   ENCRYPTED body, then the TRAILER u32 to_sess (the receiver's session towards the sender, as last heard; 0 = none) + u32 ctr
//   (the sender's frame counter on this key: 1 up, every frame and every resend its own = the nonce), then the 16-byte tag.
//   Associated data = head (8) + trailer (8); nonce = 4 zero bytes + u64 ctr (Noise's ChaChaPoly). Bodies:
//   'U' one packet, no resend | 'R' u16 seq, u16 base (the sender's oldest packet it still resends) + a reliable packet |
//   'A' u16 ack (every seq below it is here), u64 sack (bit i = ack + 1 + i is here too), u32 the reliable stream these acks
//       are for (the receiver's run id) | 'V' u64 cookie (his cookie for our address: "this frame really came from here")
//       + one packet, no resend.
// REPLAY: a key's frames are taken once each (nrep_take: a 64-frame window, NREP_JUMP max step); a key from another handshake
//   cannot open them. Message 1 replays: sora_net_udp.h (cookie + the seen-e ring).
// THE ROOM KEY (A3): SAVAGEWIND_SORA_NET_KEY, a passphrase (spaces / tabs / CR / LF around it trimmed) -> Argon2id -> psk
//   (sora_noise.h nns_psk); the MAC key = keyed BLAKE2b of the psk. No key = the glue sends / takes nothing.
// RELIABLE (A1): per address one NRel: tx window NREL_WIN packets (resent every NREL_RESEND_MS until acked, given up
//   after NREL_GIVEUP_MS), rx window NREL_WIN (in order, each packet once: what Melty's room events promise the
//   features, sora_net_loot.h "reliable, in order and once"). A gap the sender gave up (base past it) is skipped.
//   (s292 crypt) Its stream id is the sender's RUN id towards that address (in message 1), not the key's session: a rekey
//   keeps the windows (no packet lost, none twice); a restart (a new run id) starts them over.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "sora_noise.h"

#ifndef NET_PKT_MAX
#define NET_PKT_MAX 768  // (= sora_net_proto.h's; rel_test includes this header alone too)
#endif

#define NET_UDP_VERSION 18  // (s293 mpsec6: 18, the C why 2 (id taken), fixed slot ids; s293 mpsec5: 17, Noise IXpsk2 + per-copy static keys; s292 mpsec: 13 -> 14, the replay trailer; mpsec3: 15, the H cookie + the C frame; s292 crypt: 16, Noise +
                            // ChaCha20-Poly1305. Copies of different versions say "update both" and do not play; 0.2.4 and older have no frames at all)
#define NUF_MAGIC0 'K'
#define NUF_MAGIC1 'R'
enum { NUF_U = 'U', NUF_R = 'R', NUF_A = 'A', NUF_H = 'H', NUF_C = 'C', NUF_Y = 'Y', NUF_V = 'V' };
#define NUF_HEAD 8
#define NUF_TRAIL 8  // u32 to_sess + u32 ctr, right before the tag
#define NUF_TAG 16   // Poly1305
#define NUF_SEAL (NUF_TRAIL + NUF_TAG)
#define NUF_MAC 16   // BLAKE2b-128 under the room's MAC key (H / Y / C)
#define NUF_CK 8
#define NUF_E 32
#define NUF_R_BODY 4                               // seq + base
#define NUF_A_BODY 14
#define NUF_A_LEN (NUF_HEAD + NUF_A_BODY + NUF_SEAL)  // 46
#define NUF_S (NUF_E + NNS_TAG)                    // 48: a static key, sealed
#define NUF_H_NOISE (NUF_E + NUF_S + 4 + NNS_TAG)  // 100: e + s + the run id + tag
#define NUF_Y_NOISE (NUF_E + NUF_S + NNS_TAG)      // 96: e + s + the empty payload's tag
#define NUF_Y_LEN (NUF_HEAD + NUF_Y_NOISE + NUF_MAC)  // 120
#define NUF_C_LEN (NUF_HEAD + NUF_CK + 1 + NUF_MAC)   // 33
#define NUF_REL_MAX 32
#define NUF_H_MAX (NUF_HEAD + 1 + NUF_REL_MAX + NUF_CK + NUF_H_NOISE + NUF_MAC)  // 165
#define NUF_MAX (NET_PKT_MAX + NUF_HEAD + NUF_CK + NUF_SEAL)  // (the biggest frame: a V around a full packet)
#define NUF_PRO "KairiRoom/v17"  // (the run id / prologue labels)

#define NREL_WIN 256          // packets in flight per address, each way (a power of 2, far below the u16 half range)
#define NREL_RESEND_MS 200
#define NREL_GIVEUP_MS 10000

// ---- the room key ----
// set: a passphrase was given; psk: Argon2id of it (sora_noise.h); mac: the MAC key of H / Y / C frames; ph: BLAKE2b of the
// passphrase (tells "the same passphrase again" apart without a new Argon2 run: the live file re-applies its lines).
// Never logged, never sent (s292 mpsec L6: a log is often posted).
typedef struct { bool set; uint8_t psk[NNS_KEY], mac[NNS_KEY], ph[NNS_KEY]; } NetKey;
static inline void nkey_w64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static inline uint64_t nkey_r64(const uint8_t *p) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | p[i]; return v; }
static inline void nkey_wipe(NetKey *k) { crypto_wipe(k, sizeof *k); }
// the passphrase trimmed: -> its length (0 = no key), *out = its start
static inline size_t nkey_trim(const char *pass, const char **out) {
    *out = pass;
    if (!pass) return 0;
    while (*pass == ' ' || *pass == '\t' || *pass == '\r' || *pass == '\n') pass++;
    size_t n = strlen(pass);
    while (n && (pass[n - 1] == ' ' || pass[n - 1] == '\t' || pass[n - 1] == '\r' || pass[n - 1] == '\n')) n--;
    *out = pass;
    return n;
}
static inline void nkey_ph(uint8_t ph[NNS_KEY], const char *p, size_t n) {
    crypto_blake2b_ctx c;
    crypto_blake2b_init(&c, NNS_KEY);
    crypto_blake2b_update(&c, (const uint8_t *)"KairiKeyLine/v16", 16);
    crypto_blake2b_update(&c, (const uint8_t *)p, n);
    crypto_blake2b_final(&c, ph);
}
// (s293 mpsec5, user decision "Require 12+ typed") a typed room key has 12+ characters (after the trim); shorter = refused
// where a key comes in (the env key, the live line; the installer, the Deck script). The made key kairi-xxxx-xxxx-xxxx is 20
#define NKEY_MIN 12
static inline bool nkey_too_short(const char *pass) { const char *p; size_t n = nkey_trim(pass, &p); return n > 0 && n < NKEY_MIN; }
// the same passphrase (or none both)?
static inline bool nkey_same_pass(const NetKey *k, const char *pass) {
    const char *p;
    size_t n = nkey_trim(pass, &p);
    if (!n || !k->set) return !n && !k->set;
    uint8_t ph[NNS_KEY];
    nkey_ph(ph, p, n);
    bool same = crypto_verify32(ph, k->ph) == 0;
    crypto_wipe(ph, sizeof ph);
    return same;
}
#ifdef NKEY_MEMO  // (host tests only: one passphrase -> psk kept, so 40 simulated copies do not run Argon2 40 times; never in the game)
static struct { bool any; uint8_t ph[NNS_KEY], psk[NNS_KEY]; } g_nkey_memo[8];  // (8 passphrases: tests switch between a few)
static uint32_t g_nkey_argon_runs;
#endif
// pass NULL / "" / blanks only = no key. false also when Argon2's work area could not be allocated (k->set false then)
static inline bool nkey_derive(NetKey *k, const char *pass) {
    nkey_wipe(k);
    const char *p;
    size_t n = nkey_trim(pass, &p);
    if (!n) return false;
    nkey_ph(k->ph, p, n);
#ifdef NKEY_MEMO
    int mi = -1;
    for (int i = 0; i < 8 && mi < 0; i++) if (g_nkey_memo[i].any && !memcmp(g_nkey_memo[i].ph, k->ph, NNS_KEY)) mi = i;
    if (mi >= 0) memcpy(k->psk, g_nkey_memo[mi].psk, NNS_KEY);
    else {
        if (!nns_psk(k->psk, (const uint8_t *)p, n)) { nkey_wipe(k); return false; }
        mi = (int)(g_nkey_argon_runs++ % 8);
        g_nkey_memo[mi].any = true, memcpy(g_nkey_memo[mi].ph, k->ph, NNS_KEY), memcpy(g_nkey_memo[mi].psk, k->psk, NNS_KEY);
    }
#else
    if (!nns_psk(k->psk, (const uint8_t *)p, n)) { nkey_wipe(k); return false; }
#endif
    nns_sub(k->mac, NNS_KEY, k->psk, NUF_PRO " mac");
    k->set = true;
    return true;
}

// ---- frames ----
static inline void nuf_w16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static inline uint16_t nuf_r16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline void nuf_w32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static inline uint32_t nuf_r32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline bool nuf_rel_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '+' || c == '-';
}
static inline bool nuf_rel_ok(const char *s, int n) {
    if (n < 0 || n > NUF_REL_MAX) return false;
    for (int i = 0; i < n; i++) if (!nuf_rel_char(s[i])) return false;
    return true;
}
static inline void nuf_head(uint8_t *o, int kind, uint32_t sess) {
    o[0] = NUF_MAGIC0, o[1] = NUF_MAGIC1, o[2] = NET_UDP_VERSION, o[3] = (uint8_t)kind;
    nuf_w32(o + 4, sess);
}
static inline void nuf_mac(const NetKey *k, const uint8_t *f, int n, uint8_t out[NUF_MAC]) { crypto_blake2b_keyed(out, NUF_MAC, k->mac, NNS_KEY, f, (size_t)n); }
static inline bool nuf_mac_ok(const NetKey *k, const uint8_t *f, int n) {  // (the last NUF_MAC bytes of f[0..n))
    if (!k || !k->set || n < NUF_HEAD + NUF_MAC) return false;
    uint8_t m[NUF_MAC];
    nuf_mac(k, f, n - NUF_MAC, m);
    return crypto_verify16(m, f + n - NUF_MAC) == 0;
}
static inline bool nuf_transport(int kind) { return kind == NUF_U || kind == NUF_R || kind == NUF_A || kind == NUF_V; }

// a transport frame: head (kind, sess) + body (bn bytes, encrypted) + trailer + tag under `key` (the sender's key towards the
// receiver). -> the frame length, -1 = no room
static inline int nuf_seal_t(const uint8_t key[NNS_KEY], int kind, uint32_t sess, const uint8_t *body, int bn, uint8_t *o, int cap,
                             uint32_t to_sess, uint32_t ctr) {
    if (!key || !o || bn < 0 || NUF_HEAD + bn + NUF_SEAL > cap || (bn && !body) || !ctr) return -1;  // (s293 mpsec5 F6: counter 0 = no frame: never a nonce)
    nuf_head(o, kind, sess);
    uint8_t *t = o + NUF_HEAD + bn;
    nuf_w32(t, to_sess), nuf_w32(t + 4, ctr);
    uint8_t ad[NUF_HEAD + NUF_TRAIL];
    memcpy(ad, o, NUF_HEAD), memcpy(ad + NUF_HEAD, t, NUF_TRAIL);
    nns_seal(key, ctr, ad, sizeof ad, body, (size_t)bn, o + NUF_HEAD, t + NUF_TRAIL);
    return NUF_HEAD + bn + NUF_SEAL;
}
// U / R / V around `inner` (n bytes); R: seq + base; V: the cookie
static inline int nuf_pack_t(const uint8_t key[NNS_KEY], int kind, uint32_t sess, uint16_t seq, uint16_t base, uint64_t cookie,
                             const uint8_t *inner, int n, uint8_t *o, int cap, uint32_t to_sess, uint32_t ctr) {
    if (n < 1 || n > NET_PKT_MAX || !inner) return -1;
    uint8_t b[NUF_CK + NET_PKT_MAX];
    int h = 0;
    if (kind == NUF_R) nuf_w16(b, seq), nuf_w16(b + 2, base), h = NUF_R_BODY;
    else if (kind == NUF_V) nkey_w64(b, cookie), h = NUF_CK;
    else if (kind != NUF_U) return -1;
    memcpy(b + h, inner, (size_t)n);
    int r = nuf_seal_t(key, kind, sess, b, h + n, o, cap, to_sess, ctr);
    crypto_wipe(b, (size_t)(h + n));
    return r;
}
static inline int nuf_pack_ack_t(const uint8_t key[NNS_KEY], uint32_t sess, uint16_t ack, uint64_t sack, uint32_t for_sess, uint8_t *o, int cap,
                                 uint32_t to_sess, uint32_t ctr) {
    uint8_t b[NUF_A_BODY];
    nuf_w16(b, ack), nkey_w64(b + 2, sack), nuf_w32(b + 10, for_sess);
    return nuf_seal_t(key, NUF_A, sess, b, NUF_A_BODY, o, cap, to_sess, ctr);
}
// message 1 as an H frame: the release (cut / checked), the cookie, the Noise bytes (NUF_H_NOISE, made by nuh_start) + MAC
static inline int nuf_pack_h(const NetKey *k, uint32_t sess, const char *rel, uint64_t cookie, const uint8_t noise[NUF_H_NOISE], uint8_t *o, int cap) {
    if (!k || !k->set || !o) return -1;
    int rl = rel ? (int)strlen(rel) : 0;
    if (rl > NUF_REL_MAX) rl = NUF_REL_MAX;
    if (!nuf_rel_ok(rel, rl)) rl = 0;
    int n = NUF_HEAD + 1 + rl + NUF_CK + NUF_H_NOISE + NUF_MAC;
    if (n > cap) return -1;
    nuf_head(o, NUF_H, sess);
    o[NUF_HEAD] = (uint8_t)rl;
    if (rl) memcpy(o + NUF_HEAD + 1, rel, (size_t)rl);
    nkey_w64(o + NUF_HEAD + 1 + rl, cookie);
    memcpy(o + NUF_HEAD + 1 + rl + NUF_CK, noise, NUF_H_NOISE);
    nuf_mac(k, o, n - NUF_MAC, o + n - NUF_MAC);
    return n;
}
// the H prologue = head + release, made the same way as nuf_pack_h writes it (the initiator builds it before the frame)
static inline int nuf_h_prologue(uint32_t sess, const char *rel, uint8_t *o) {  // o: >= NUF_HEAD + 1 + NUF_REL_MAX
    int rl = rel ? (int)strlen(rel) : 0;
    if (rl > NUF_REL_MAX) rl = NUF_REL_MAX;
    if (!nuf_rel_ok(rel, rl)) rl = 0;
    nuf_head(o, NUF_H, sess);
    o[NUF_HEAD] = (uint8_t)rl;
    if (rl) memcpy(o + NUF_HEAD + 1, rel, (size_t)rl);
    return NUF_HEAD + 1 + rl;
}
static inline int nuf_pack_y(const NetKey *k, uint32_t sess, const uint8_t noise[NUF_Y_NOISE], uint8_t *o, int cap) {
    if (!k || !k->set || !o || cap < NUF_Y_LEN) return -1;
    nuf_head(o, NUF_Y, sess);
    memcpy(o + NUF_HEAD, noise, NUF_Y_NOISE);
    nuf_mac(k, o, NUF_Y_LEN - NUF_MAC, o + NUF_Y_LEN - NUF_MAC);
    return NUF_Y_LEN;
}
enum { NUFC_PROVE = 0, NUFC_NOKEY = 1, NUFC_ID = 2 };  // (s293 mpsec6: NUFC_ID)
static inline int nuf_pack_c(const NetKey *k, uint32_t sess, uint64_t cookie, int why, uint8_t *o, int cap) {
    if (!k || !k->set || !o || cap < NUF_C_LEN) return -1;
    nuf_head(o, NUF_C, sess);
    nkey_w64(o + NUF_HEAD, cookie), o[NUF_HEAD + NUF_CK] = (uint8_t)why;
    nuf_mac(k, o, NUF_C_LEN - NUF_MAC, o + NUF_C_LEN - NUF_MAC);
    return NUF_C_LEN;
}

enum { NUFV_OK = 0, NUFV_NOT_OURS, NUFV_OLD_SN, NUFV_OTHER_VER, NUFV_BAD_TAG, NUFV_BAD };
typedef struct {
    int kind, ver;
    uint32_t sess;
    uint16_t seq, base;               // R
    uint16_t ack; uint64_t sack; uint32_t for_sess;  // A
    uint32_t to_sess, ctr;            // the trailer (transport kinds)
    uint64_t cookie; int why;         // H / V: the cookie he echoes; C: the cookie he gives + why
    char rel[NUF_REL_MAX + 1];        // H (also read from another version's H, before any check)
    const uint8_t *pro; int npro;     // H: the Noise prologue (in the frame)
    const uint8_t *noise; int nnoise; // H / Y: the Noise message
    const uint8_t *inner; int ninner; // U / R / V: the packet (in the caller's plaintext buffer)
} NufView;
// step 1, before any key: what the datagram is. NUFV_OK (v->kind, sess; the trailer of a transport kind, NOT yet checked),
// NOT_OURS (no KR magic), OLD_SN (an "SN" packet: a copy without frames = an older release), OTHER_VER (KR of another
// NET_UDP_VERSION; v->ver, and v->rel when its kind is H), BAD (short / malformed / an unknown kind)
static inline int nuf_peek(const uint8_t *in, int n, NufView *v) {
    memset(v, 0, sizeof *v);
    if (!in || n < 2) return NUFV_BAD;
    if (in[0] == 'S' && in[1] == 'N') return NUFV_OLD_SN;
    if (in[0] != NUF_MAGIC0 || in[1] != NUF_MAGIC1) return NUFV_NOT_OURS;
    if (n < NUF_HEAD) return NUFV_BAD;
    v->ver = in[2], v->kind = in[3], v->sess = nuf_r32(in + 4);
    if (v->ver != NET_UDP_VERSION) {
        if (v->kind == NUF_H && n >= NUF_HEAD + 1 && in[NUF_HEAD] <= NUF_REL_MAX && NUF_HEAD + 1 + in[NUF_HEAD] <= n &&
            nuf_rel_ok((const char *)in + NUF_HEAD + 1, in[NUF_HEAD])) {
            memcpy(v->rel, in + NUF_HEAD + 1, in[NUF_HEAD]);
            v->rel[in[NUF_HEAD]] = 0;
        }
        return NUFV_OTHER_VER;
    }
    if (nuf_transport(v->kind)) {
        if (n < NUF_HEAD + NUF_SEAL) return NUFV_BAD;
        v->to_sess = nuf_r32(in + n - NUF_SEAL), v->ctr = nuf_r32(in + n - NUF_SEAL + 4);
        return NUFV_OK;
    }
    if (v->kind == NUF_Y) return n == NUF_Y_LEN ? NUFV_OK : NUFV_BAD;
    if (v->kind == NUF_C) return n == NUF_C_LEN ? NUFV_OK : NUFV_BAD;
    if (v->kind == NUF_H) {
        if (n < NUF_HEAD + 1) return NUFV_BAD;
        int rl = in[NUF_HEAD];
        if (rl > NUF_REL_MAX || n != NUF_HEAD + 1 + rl + NUF_CK + NUF_H_NOISE + NUF_MAC || !nuf_rel_ok((const char *)in + NUF_HEAD + 1, rl)) return NUFV_BAD;
        return NUFV_OK;
    }
    return NUFV_BAD;
}
// step 2 for H / Y / C (after nuf_peek said OK): the MAC under the room key, then the fields. NUFV_OK / BAD_TAG (a wrong room key)
static inline int nuf_open_m(const NetKey *k, const uint8_t *in, int n, NufView *v) {
    if (!nuf_mac_ok(k, in, n)) return NUFV_BAD_TAG;
    if (v->kind == NUF_H) {
        int rl = in[NUF_HEAD];
        memcpy(v->rel, in + NUF_HEAD + 1, (size_t)rl), v->rel[rl] = 0;
        v->pro = in, v->npro = NUF_HEAD + 1 + rl;
        v->cookie = nkey_r64(in + NUF_HEAD + 1 + rl);
        v->noise = in + NUF_HEAD + 1 + rl + NUF_CK, v->nnoise = NUF_H_NOISE;
    } else if (v->kind == NUF_Y) v->noise = in + NUF_HEAD, v->nnoise = NUF_Y_NOISE;
    else if (v->kind == NUF_C) v->cookie = nkey_r64(in + NUF_HEAD), v->why = in[NUF_HEAD + NUF_CK];
    else return NUFV_BAD;
    return NUFV_OK;
}
// step 2 for a transport frame (after nuf_peek said OK): open it under `key` (the sender's key towards us) into pt (>= n bytes,
// the caller's; v->inner points into it). NUFV_OK / BAD_TAG (another key: not this session's, or damaged) / BAD (a bad body)
static inline int nuf_open_t(const uint8_t key[NNS_KEY], const uint8_t *in, int n, NufView *v, uint8_t *pt) {
    if (!key || n < NUF_HEAD + NUF_SEAL) return NUFV_BAD;
    int bn = n - NUF_HEAD - NUF_SEAL;
    uint8_t ad[NUF_HEAD + NUF_TRAIL];
    memcpy(ad, in, NUF_HEAD), memcpy(ad + NUF_HEAD, in + n - NUF_SEAL, NUF_TRAIL);
    if (!nns_open(key, v->ctr, ad, sizeof ad, in + NUF_HEAD, (size_t)bn, in + n - NUF_TAG, pt)) return NUFV_BAD_TAG;
    int h;
    switch (v->kind) {
    case NUF_U: h = 0; break;
    case NUF_R:
        if (bn < NUF_R_BODY) return NUFV_BAD;
        v->seq = nuf_r16(pt), v->base = nuf_r16(pt + 2), h = NUF_R_BODY;
        break;
    case NUF_V:
        if (bn < NUF_CK) return NUFV_BAD;
        v->cookie = nkey_r64(pt), h = NUF_CK;
        break;
    case NUF_A:
        if (bn != NUF_A_BODY) return NUFV_BAD;
        v->ack = nuf_r16(pt), v->sack = nkey_r64(pt + 2), v->for_sess = nuf_r32(pt + 10);
        return NUFV_OK;
    default: return NUFV_BAD;
    }
    v->inner = pt + h, v->ninner = bn - h;
    if (v->ninner < 1 || v->ninner > NET_PKT_MAX) return NUFV_BAD;
    return NUFV_OK;
}

// ---- the handshake on frames (sora_noise.h's IXpsk2; the glue keeps the state) ----
// The initiator: a new handshake for session `sess` (its H frame's), our run id towards that address (the reliable stream)
// in the payload. sp = OUR static private key (sora_net_udp.h: one per run), e_priv: 32 random bytes (the OS's).
// -> hi = the state for nuh_finish, noise = the H frame's Noise bytes
typedef struct { NnsSym s; uint8_t e[NNS_DH], sp[NNS_DH]; } NuhInit;
static inline bool nuh_start(NuhInit *hi, const NetKey *k, const uint8_t sp[NNS_DH], uint32_t sess, const char *rel, uint32_t run,
                             const uint8_t e_priv[NNS_DH], uint8_t noise[NUF_H_NOISE]) {
    if (!k || !k->set || !sp) return false;
    uint8_t pro[NUF_HEAD + 1 + NUF_REL_MAX], pl[4];
    int pn = nuf_h_prologue(sess, rel, pro);
    nuf_w32(pl, run);
    memcpy(hi->e, e_priv, NNS_DH), memcpy(hi->sp, sp, NNS_DH);
    return nns_w1(&hi->s, hi->sp, hi->e, pro, (size_t)pn, pl, 4, noise) == NUF_H_NOISE;
}
// the initiator reads his Y (v: nuf_open_m said OK): -> true = key (initiator -> responder) filled, rs = the responder's static
// key (proven: es + the psk opened message 2) and hi wiped; false = hi kept (a damaged / forged Y leaves it for the real one)
static inline bool nuh_finish(NuhInit *hi, const NetKey *k, const NufView *v, uint8_t key[NNS_KEY], uint8_t rs[NNS_DH]) {
    NnsSym s = hi->s;
    uint8_t pl[4], st[NNS_DH];
    if (!k || !k->set || nns_r2(&s, k->psk, hi->sp, hi->e, v->noise, (size_t)v->nnoise, st, pl) != 0) { crypto_wipe(&s, sizeof s); return false; }
    nns_split(&s, key, NULL);  // (the 2nd key, responder -> initiator, is never used: that way runs its own handshake)
    if (rs) memcpy(rs, st, NNS_DH);
    crypto_wipe(hi, sizeof *hi);
    return true;
}
// the responder: message 1 (v: nuf_open_m said OK) -> *run = his run id, re = his e (the replay ring), rs = his static key (NOT
// proven by message 1: his key towards us depends on it (se), so his first frame that opens under `key` proves it; the glue
// takes the key into use only then, rule 2), y = the Y frame's Noise bytes, key = his key towards us (initiator -> responder).
// sp = OUR static private key, e_priv: 32 random bytes. false = refused (a tag of another room key cannot reach here: the MAC
// said so; a key holder's bad e / s / tag)
static inline bool nuh_answer(const NetKey *k, const uint8_t sp[NNS_DH], const NufView *v, const uint8_t e_priv[NNS_DH], uint32_t *run,
                              uint8_t re[NNS_DH], uint8_t rs[NNS_DH], uint8_t y[NUF_Y_NOISE], uint8_t key[NNS_KEY]) {
    NnsSym s;
    uint8_t pl[4];
    if (!k || !k->set || !sp || nns_r1(&s, v->pro, (size_t)v->npro, v->noise, (size_t)v->nnoise, re, rs, pl) != 4 ||
        nns_w2(&s, k->psk, sp, e_priv, re, rs, NULL, 0, y) != NUF_Y_NOISE) {
        crypto_wipe(&s, sizeof s);
        return false;
    }
    *run = nuf_r32(pl);
    nns_split(&s, key, NULL);
    return true;
}

// ---- replay: one window per key (s292 mpsec L2 + L3; s292 crypt: frames of another key cannot be opened at all) ----
#define NREP_WIN 64   // frames: a frame more than this far behind the newest one seen is refused (reordering deeper = lost)
// (s292 mpsec2 L4) the biggest step forward on one key: a real gap is at most what he sends in our 30 s idle time
#define NREP_JUMP (1u << 20)
typedef struct { bool any; uint32_t sess, top; uint64_t bits; } NRep;
enum { NREP_OK = 0, NREP_ZERO, NREP_OLD, NREP_DUP, NREP_FAR, NREP_NOKEY, NREP_UNPROVEN };
static inline void nrep_reset(NRep *w, uint32_t sess) { memset(w, 0, sizeof *w), w->sess = sess; }
// -> NREP_OK (taken: the window moved), else refused: ZERO (counter 0: never sent), OLD (too far behind), DUP (seen), FAR
// (more than NREP_JUMP ahead of the newest; nothing moved)
static inline int nrep_peek(const NRep *w, uint32_t ctr) {
    if (!ctr) return NREP_ZERO;
    if (!w->any) return NREP_OK;
    if (ctr > w->top) return ctr - w->top > NREP_JUMP ? NREP_FAR : NREP_OK;
    uint32_t d = w->top - ctr;
    if (d >= NREP_WIN) return NREP_OLD;
    return (w->bits >> d & 1) ? NREP_DUP : NREP_OK;
}
static inline int nrep_take(NRep *w, uint32_t ctr) {
    int r = nrep_peek(w, ctr);
    if (r != NREP_OK) return r;
    if (!w->any) { w->any = true, w->top = ctr, w->bits = 1; return NREP_OK; }
    if (ctr > w->top) {
        uint32_t d = ctr - w->top;
        w->bits = d >= 64 ? 1 : (w->bits << d) | 1;
        w->top = ctr;
        return NREP_OK;
    }
    w->bits |= 1ull << (w->top - ctr);
    return NREP_OK;
}

// ---- the reliable windows (one NRel per address) ----
typedef struct { bool used; uint16_t len, tries; uint64_t first, last; uint8_t b[NET_PKT_MAX]; } NRelTx;
typedef struct {
    uint32_t tx_sess; uint16_t tx_next, tx_base; NRelTx tx[NREL_WIN];
    bool rx_any; uint32_t rx_sess; uint16_t rx_next, rx_skip; uint8_t rx_have[NREL_WIN]; uint16_t rx_len[NREL_WIN];
    uint8_t rx_b[NREL_WIN][NET_PKT_MAX];
    bool ack_due;
    struct { uint32_t sent, resent, acked, gaveup, full, rx_new, rx_dup, rx_old, rx_ahead, rx_skip, rx_reset, delivered, ack_stale; } st;
} NRel;

static inline bool nrel_newer(uint16_t a, uint16_t b) { uint16_t d = (uint16_t)(a - b); return d != 0 && d < 0x8000; }
static inline void nrel_reset(NRel *r, uint32_t tx_sess) {
    memset(r, 0, sizeof *r);
    r->tx_sess = tx_sess;
}
static inline int nrel_inflight(const NRel *r) { return (uint16_t)(r->tx_next - r->tx_base); }
static inline void nrel_base_fix(NRel *r) {  // base = the oldest packet still held (tx_next when none)
    while (r->tx_base != r->tx_next && !r->tx[r->tx_base % NREL_WIN].used) r->tx_base++;
}
// a new reliable packet: -> its seq, -1 = the window is full (nothing stored), -2 = bad size
static inline int nrel_tx_push(NRel *r, const uint8_t *p, int n, uint64_t now) {
    if (!p || n < 1 || n > NET_PKT_MAX) return -2;
    if (nrel_inflight(r) >= NREL_WIN) { r->st.full++; return -1; }
    uint16_t s = r->tx_next++;
    NRelTx *t = &r->tx[s % NREL_WIN];
    t->used = true, t->len = (uint16_t)n, t->tries = 1, t->first = t->last = now;
    memcpy(t->b, p, (size_t)n);
    r->st.sent++;
    return s;
}
static inline void nrel_tx_free(NRel *r, uint16_t s) {
    NRelTx *t = &r->tx[s % NREL_WIN];
    if (t->used) t->used = false, r->st.acked++;
}
// an ack from the receiver: every seq below `ack` and each sack bit is there
static inline void nrel_tx_ack(NRel *r, uint32_t for_sess, uint16_t ack, uint64_t sack) {
    if (for_sess != r->tx_sess) { r->st.ack_stale++; return; }
    if (nrel_newer(ack, r->tx_next)) return;  // (acks past what we sent: nonsense, ignored)
    for (uint16_t s = r->tx_base; s != r->tx_next && nrel_newer(ack, s); s++) nrel_tx_free(r, s);
    for (int i = 0; i < 64; i++) {
        uint16_t s = (uint16_t)(ack + 1 + i);
        if (!(sack >> i & 1)) continue;
        if ((uint16_t)(s - r->tx_base) < (uint16_t)(r->tx_next - r->tx_base)) nrel_tx_free(r, s);
    }
    nrel_base_fix(r);
}
// the resend pass: packets older than NREL_GIVEUP_MS since their first send are given up (*gave counts them); else the
// next one due (NREL_RESEND_MS since its last send) -> its seq (its last / tries updated), -1 = none more (the base moves
// past what was freed then). *cur starts at 0 and is the pass's place: call again until -1.
static inline int nrel_tx_due(NRel *r, uint64_t now, int *cur, int *gave) {
    while (*cur >= 0 && *cur < nrel_inflight(r)) {
        uint16_t s = (uint16_t)(r->tx_base + *cur);
        (*cur)++;
        NRelTx *t = &r->tx[s % NREL_WIN];
        if (!t->used) continue;
        if (now >= t->first + NREL_GIVEUP_MS) {
            t->used = false, r->st.gaveup++;
            if (gave) (*gave)++;
            continue;
        }
        if (now >= t->last + NREL_RESEND_MS) {
            t->last = now, t->tries++, r->st.resent++;
            return s;
        }
    }
    nrel_base_fix(r);
    *cur = -1;  // (the pass is over)
    return -1;
}
static inline const NRelTx *nrel_tx_at(const NRel *r, uint16_t s) { return &r->tx[s % NREL_WIN]; }

enum { NRX_NEW = 0, NRX_DUP, NRX_OLD, NRX_AHEAD };
// a reliable frame came: stored for nrel_rx_pop (NEW), already here (DUP), older than what we delivered (OLD), or past the
// window (AHEAD: dropped, not acked: the sender resends it). Every verdict but AHEAD asks for an ack.
static inline int nrel_rx_take(NRel *r, uint32_t sess, uint16_t seq, uint16_t base, const uint8_t *p, int n) {
    if (!r->rx_any || sess != r->rx_sess) {  // (a new sender session, or the first frame: start at its base)
        if (r->rx_any) r->st.rx_reset++;
        r->rx_any = true, r->rx_sess = sess, r->rx_next = r->rx_skip = base;
        memset(r->rx_have, 0, sizeof r->rx_have);
    }
    if (nrel_newer(base, r->rx_skip)) r->rx_skip = base;  // (the sender gave up what is below its base)
    if (n < 1 || n > NET_PKT_MAX) return NRX_AHEAD;
    if (nrel_newer(r->rx_next, seq)) { r->ack_due = true, r->st.rx_old++; return NRX_OLD; }
    if ((uint16_t)(seq - r->rx_next) >= NREL_WIN) { r->st.rx_ahead++; return NRX_AHEAD; }
    r->ack_due = true;
    int i = seq % NREL_WIN;
    if (r->rx_have[i]) { r->st.rx_dup++; return NRX_DUP; }
    r->rx_have[i] = 1, r->rx_len[i] = (uint16_t)n;
    memcpy(r->rx_b[i], p, (size_t)n);
    r->st.rx_new++;
    return NRX_NEW;
}
// the next packet in order (gaps below the sender's base skipped) -> its length, 0 = none ready
static inline int nrel_rx_pop(NRel *r, uint8_t *out, int cap) {
    if (!r->rx_any) return 0;
    for (int guard = 0; guard <= NREL_WIN; guard++) {
        int i = r->rx_next % NREL_WIN;
        if (r->rx_have[i]) {
            int n = r->rx_len[i];
            r->rx_have[i] = 0, r->rx_next++;
            if (!out || n > cap) continue;  // (too big for the caller: dropped, as a UDP datagram would be)
            memcpy(out, r->rx_b[i], (size_t)n);
            r->st.delivered++;
            return n;
        }
        if (!nrel_newer(r->rx_skip, r->rx_next)) return 0;
        r->rx_next++, r->st.rx_skip++;  // (given up by the sender: never coming)
    }
    return 0;
}
// the ack to send: every seq below *ack is here; sack bit i = *ack + 1 + i is here
static inline void nrel_ack_fields(const NRel *r, uint16_t *ack, uint64_t *sack) {
    uint16_t a = r->rx_next;
    for (int g = 0; g < NREL_WIN && r->rx_have[a % NREL_WIN] && (uint16_t)(a - r->rx_next) < NREL_WIN; g++) a++;
    uint64_t b = 0;
    for (int i = 0; i < 64; i++) {
        uint16_t s = (uint16_t)(a + 1 + i);
        if ((uint16_t)(s - r->rx_next) < NREL_WIN && r->rx_have[s % NREL_WIN]) b |= 1ull << i;
    }
    *ack = a, *sack = b;
}
