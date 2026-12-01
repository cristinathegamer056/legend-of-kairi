// sora_noise.h (s292 crypt, NET_UDP_VERSION 16; s293 mpsec5: 17): the crypto of the GitHub UDP room, on Monocypher 4.0.3
// (runtime/third_party/monocypher, UPSTREAM.txt there). Pure: no socket, no game, no OS call (the caller gives the random
// bytes). Used only by sora_net_rel.h / sora_net_udp.h (the !NET.melty UDP path); compiled out with -DSORA_NO_UDPNET.
//
// THE HANDSHAKE (s293 mpsec5, NET_UDP_VERSION 17): Noise_IXpsk2_25519_ChaChaPoly_BLAKE2b (noiseprotocol.org/noise.html rev 34,
// section 7.5 "IX" + section 9 "psk2"; the pattern
//     -> e, s
//     <- e, ee, se, s, es, psk
//   ). WHY (review S293 F4, the user's decision "per-copy identity"): every copy makes a fresh static X25519 key pair per run
//   (sora_net_udp.h NU.sk); a slot is bound to the static key that made it, so a room-key holder cannot send as another player.
//   Why IXpsk2 and not XXpsk3 / IKpsk2 (all three are in the spec's psk list, section 9.4):
//    - IKpsk2 needs the responder's static key BEFORE the handshake: copies do not know each other's (per-run) keys. Out.
//    - XXpsk3 (-> e / <- e, ee, s, es / -> s, se, psk) is 3 messages. Our model is one handshake per DIRECTION (the initiator is
//      the only sender on its key; sora_net_rel.h), so the responder never sends on the c2 key and the 3rd message would need its
//      own resend path (a lost message 3 = a key the other side never gets). Its gain over IX is hiding the INITIATOR's static
//      key from a passive observer (spec 7.8, identity hiding): worthless for a key that lives one run and names no person (the
//      frames' addresses already link one copy's handshakes).
//    - IXpsk2 is ONE round trip, as NNpsk0 was: the H / Y frames, their resend + cookie rules stay as they are. Both statics are
//      proven inside that round trip: the responder's by es (the initiator decrypts message 2's payload only with it), the
//      initiator's by se (his transport key depends on DH(his s, our e): only his first frame that opens proves it; sora_net_udp.h
//      rule 2 takes a waiting key into use only then). The psk is mixed at the end of message 2: the transport key needs the
//      room key; message 1 alone is checked by the room key's MAC outside Noise (sora_net_rel.h), as before.
//   The ee DH of two fresh ephemeral keys still gives each session its own keys (forward secrecy as before).
//   (NNpsk0, the v16 pattern, is kept below only for rel_test's old known-answer test: -DNNS_KEEP_NN.)
// THE ROOM KEY -> PSK: Argon2id (RFC 9106's 2nd recommended setting: 64 MiB, 3 passes, 4 lanes) of the passphrase, under the
//   fixed salt "KairiRoomPSK/v16". Why Argon2 and not one BLAKE2b: a recorded message 1 (and its tag) checks a passphrase
//   guess offline; Argon2id makes each guess cost ~0.14 s of CPU and 64 MiB of memory on this PC (measured, -O2), not a
//   nanosecond. Why a fixed salt: there is no channel to share a random one before the key exists (every copy must derive the
//   same psk from the same passphrase); the salt names this protocol, so tables made for anything else do not apply.
//   Once per key set (net start / a new live "net key"), never per frame.
// FRAMES AFTER THE HANDSHAKE: ChaCha20-Poly1305 (RFC 8439; Noise's ChaChaPoly: nonce = 4 zero bytes + the 64-bit little-endian
//   counter), one key per direction, the counter = the frame's own counter (sora_net_rel.h), never reused under one key.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

// ---- Monocypher, in this translation unit (the DLL and every host test are one unit each). Its macros are its own: saved
// around the include and removed after it, so the mod's own MIN / MAX / ... (if any) stay as they were. Not exported: hidden
// visibility on ELF (the Deck .so); the Windows DLL exports only its dllexport functions.
#pragma push_macro("FOR_T")
#pragma push_macro("FOR")
#pragma push_macro("COPY")
#pragma push_macro("ZERO")
#pragma push_macro("WIPE_CTX")
#pragma push_macro("WIPE_BUFFER")
#pragma push_macro("MIN")
#pragma push_macro("MAX")
#pragma push_macro("QUARTERROUND")
#pragma push_macro("BLAKE2_G")
#pragma push_macro("BLAKE2_ROUND")
#pragma push_macro("LSB")
#pragma push_macro("G")
#pragma push_macro("ROUND")
#pragma push_macro("FE_CARRY")
#pragma push_macro("P_W_WIDTH")
#pragma push_macro("B_W_WIDTH")
#pragma push_macro("P_W_SIZE")
#undef FOR_T
#undef FOR
#undef COPY
#undef ZERO
#undef WIPE_CTX
#undef WIPE_BUFFER
#undef MIN
#undef MAX
#undef QUARTERROUND
#undef BLAKE2_G
#undef BLAKE2_ROUND
#undef LSB
#undef G
#undef ROUND
#undef FE_CARRY
#undef P_W_WIDTH
#undef B_W_WIDTH
#undef P_W_SIZE
#if defined(__GNUC__) && !defined(_WIN32)
#pragma GCC visibility push(hidden)
#endif
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wsign-compare"
#include "third_party/monocypher/monocypher.c"
#pragma clang diagnostic pop
#if defined(__GNUC__) && !defined(_WIN32)
#pragma GCC visibility pop
#endif
#undef FOR_T
#undef FOR
#undef COPY
#undef ZERO
#undef WIPE_CTX
#undef WIPE_BUFFER
#undef MIN
#undef MAX
#undef QUARTERROUND
#undef BLAKE2_G
#undef BLAKE2_ROUND
#undef LSB
#undef G
#undef ROUND
#undef FE_CARRY
#undef P_W_WIDTH
#undef B_W_WIDTH
#undef P_W_SIZE
#pragma pop_macro("FOR_T")
#pragma pop_macro("FOR")
#pragma pop_macro("COPY")
#pragma pop_macro("ZERO")
#pragma pop_macro("WIPE_CTX")
#pragma pop_macro("WIPE_BUFFER")
#pragma pop_macro("MIN")
#pragma pop_macro("MAX")
#pragma pop_macro("QUARTERROUND")
#pragma pop_macro("BLAKE2_G")
#pragma pop_macro("BLAKE2_ROUND")
#pragma pop_macro("LSB")
#pragma pop_macro("G")
#pragma pop_macro("ROUND")
#pragma pop_macro("FE_CARRY")
#pragma pop_macro("P_W_WIDTH")
#pragma pop_macro("B_W_WIDTH")
#pragma pop_macro("P_W_SIZE")

#define NNS_HASHLEN 64   // BLAKE2b
#define NNS_BLOCKLEN 128
#define NNS_KEY 32
#define NNS_TAG 16
#define NNS_DH 32
#define NNS_NAME_NN "Noise_NNpsk0_25519_ChaChaPoly_BLAKE2b"  // (v16; rel_test's old KAT only)
#define NNS_NAME "Noise_IXpsk2_25519_ChaChaPoly_BLAKE2b"     // (s293 mpsec5: v17)

// ---- HMAC-BLAKE2b + HKDF (Noise section 4.3) ----
static void nns_hmac(uint8_t out[NNS_HASHLEN], const uint8_t *key, size_t kn, const uint8_t *a, size_t an, const uint8_t *b, size_t bn) {
    uint8_t k[NNS_BLOCKLEN], pad[NNS_BLOCKLEN], inner[NNS_HASHLEN];
    memset(k, 0, sizeof k);
    if (kn > NNS_BLOCKLEN) crypto_blake2b(k, NNS_HASHLEN, key, kn);
    else if (kn) memcpy(k, key, kn);
    crypto_blake2b_ctx c;
    for (int i = 0; i < NNS_BLOCKLEN; i++) pad[i] = k[i] ^ 0x36;
    crypto_blake2b_init(&c, NNS_HASHLEN);
    crypto_blake2b_update(&c, pad, NNS_BLOCKLEN);
    if (an) crypto_blake2b_update(&c, a, an);
    if (bn) crypto_blake2b_update(&c, b, bn);
    crypto_blake2b_final(&c, inner);
    for (int i = 0; i < NNS_BLOCKLEN; i++) pad[i] = k[i] ^ 0x5c;
    crypto_blake2b_init(&c, NNS_HASHLEN);
    crypto_blake2b_update(&c, pad, NNS_BLOCKLEN);
    crypto_blake2b_update(&c, inner, NNS_HASHLEN);
    crypto_blake2b_final(&c, out);
    crypto_wipe(k, sizeof k), crypto_wipe(pad, sizeof pad), crypto_wipe(inner, sizeof inner);
}
// HKDF(ck, ikm) -> 2 or 3 outputs of NNS_HASHLEN (o3 NULL = 2)
static void nns_hkdf(const uint8_t ck[NNS_HASHLEN], const uint8_t *ikm, size_t n, uint8_t *o1, uint8_t *o2, uint8_t *o3) {
    uint8_t t[NNS_HASHLEN], one = 1, two = 2, three = 3;
    nns_hmac(t, ck, NNS_HASHLEN, ikm, n, NULL, 0);
    nns_hmac(o1, t, NNS_HASHLEN, &one, 1, NULL, 0);
    nns_hmac(o2, t, NNS_HASHLEN, o1, NNS_HASHLEN, &two, 1);
    if (o3) nns_hmac(o3, t, NNS_HASHLEN, o2, NNS_HASHLEN, &three, 1);
    crypto_wipe(t, sizeof t);
}

// ---- ChaChaPoly (RFC 8439), Noise's nonce. One context per message, wiped (Monocypher's own ratchet is never used) ----
static void nns_nonce(uint8_t n12[12], uint64_t n) {
    memset(n12, 0, 4);
    for (int i = 0; i < 8; i++) n12[4 + i] = (uint8_t)(n >> (8 * i));
}
// pt (len bytes) -> ct (len bytes) + tag (16); ct may be pt
static void nns_seal(const uint8_t key[NNS_KEY], uint64_t n, const uint8_t *ad, size_t adn, const uint8_t *pt, size_t len, uint8_t *ct, uint8_t tag[NNS_TAG]) {
    uint8_t n12[12];
    crypto_aead_ctx c;
    nns_nonce(n12, n);
    crypto_aead_init_ietf(&c, key, n12);
    crypto_aead_write(&c, ct, tag, ad, adn, pt, len);
    crypto_wipe(&c, sizeof c);
}
// true = the tag is good (pt filled); false = nothing written to pt
static bool nns_open(const uint8_t key[NNS_KEY], uint64_t n, const uint8_t *ad, size_t adn, const uint8_t *ct, size_t len, const uint8_t tag[NNS_TAG], uint8_t *pt) {
    uint8_t n12[12];
    crypto_aead_ctx c;
    nns_nonce(n12, n);
    crypto_aead_init_ietf(&c, key, n12);
    int bad = crypto_aead_read(&c, pt, tag, ad, adn, ct, len);
    crypto_wipe(&c, sizeof c);
    return bad == 0;
}

// ---- the symmetric state (Noise section 5.2) ----
typedef struct { uint8_t ck[NNS_HASHLEN], h[NNS_HASHLEN], k[NNS_KEY]; bool has_k; uint64_t n; } NnsSym;
static void nns_mix_hash(NnsSym *s, const uint8_t *d, size_t n) {
    crypto_blake2b_ctx c;
    crypto_blake2b_init(&c, NNS_HASHLEN);
    crypto_blake2b_update(&c, s->h, NNS_HASHLEN);
    if (n) crypto_blake2b_update(&c, d, n);
    crypto_blake2b_final(&c, s->h);
}
static void nns_mix_key(NnsSym *s, const uint8_t *ikm, size_t n) {
    uint8_t k[NNS_HASHLEN];
    nns_hkdf(s->ck, ikm, n, s->ck, k, NULL);
    memcpy(s->k, k, NNS_KEY), s->has_k = true, s->n = 0;
    crypto_wipe(k, sizeof k);
}
static void nns_mix_key_and_hash(NnsSym *s, const uint8_t *ikm, size_t n) {
    uint8_t th[NNS_HASHLEN], k[NNS_HASHLEN];
    nns_hkdf(s->ck, ikm, n, s->ck, th, k);
    nns_mix_hash(s, th, NNS_HASHLEN);
    memcpy(s->k, k, NNS_KEY), s->has_k = true, s->n = 0;
    crypto_wipe(th, sizeof th), crypto_wipe(k, sizeof k);
}
// the protocol name + the prologue
static void nns_init(NnsSym *s, const char *name, const uint8_t *prologue, size_t pn) {
    memset(s, 0, sizeof *s);
    size_t ln = strlen(name);  // (37 <= HASHLEN: padded with zeros)
    memcpy(s->h, name, ln);
    memcpy(s->ck, s->h, NNS_HASHLEN);
    nns_mix_hash(s, prologue, pn);
}
// EncryptAndHash: pt (n) -> out (n + 16 when a key is set, else n)
static size_t nns_enc_hash(NnsSym *s, const uint8_t *pt, size_t n, uint8_t *out) {
    if (!s->has_k) {
        if (n) memmove(out, pt, n);
        nns_mix_hash(s, out, n);
        return n;
    }
    nns_seal(s->k, s->n++, s->h, NNS_HASHLEN, pt, n, out, out + n);
    nns_mix_hash(s, out, n + NNS_TAG);
    return n + NNS_TAG;
}
// DecryptAndHash: in (n, with its 16-byte tag when a key is set) -> pt; -1 = bad tag
static int nns_dec_hash(NnsSym *s, const uint8_t *in, size_t n, uint8_t *pt) {
    if (!s->has_k) {
        if (n) memmove(pt, in, n);
        nns_mix_hash(s, in, n);
        return (int)n;
    }
    if (n < NNS_TAG) return -1;
    size_t m = n - NNS_TAG;
    if (!nns_open(s->k, s->n, s->h, NNS_HASHLEN, in, m, in + m, pt)) return -1;
    s->n++;
    nns_mix_hash(s, in, n);
    return (int)m;
}
// Split: c1 = initiator -> responder, c2 = responder -> initiator (either may be NULL: wiped)
static void nns_split(NnsSym *s, uint8_t c1[NNS_KEY], uint8_t c2[NNS_KEY]) {
    uint8_t a[NNS_HASHLEN], b[NNS_HASHLEN];
    nns_hkdf(s->ck, NULL, 0, a, b, NULL);
    if (c1) memcpy(c1, a, NNS_KEY);
    if (c2) memcpy(c2, b, NNS_KEY);
    crypto_wipe(a, sizeof a), crypto_wipe(b, sizeof b);
    crypto_wipe(s, sizeof *s);
}
static bool nns_dh(uint8_t out[NNS_DH], const uint8_t priv[NNS_DH], const uint8_t pub[NNS_DH]) {  // false = an all-zero result (a low-order point)
    crypto_x25519(out, priv, pub);
    uint8_t z = 0;
    for (int i = 0; i < NNS_DH; i++) z |= out[i];
    return z != 0;
}

// ---- IXpsk2 (s293 mpsec5). e_priv: 32 random bytes from the caller (a fresh key every handshake); s_priv: this copy's static
// key (fresh per run, sora_net_udp.h). Message 1 = e.pub (32) + s.pub sealed (32 + 16) + the payload sealed (+ 16); message 2 =
// e.pub (32) + s.pub sealed (32 + 16) + the payload sealed (+ 16). Every DH that gives all zeros (a low-order point) = refused.
// -> the message length, -1 = refused / bad. (In psk mode every `e` also does MixKey(e.pub), spec 9.2: so message 1's s and
// payload are sealed, but with a key from public bytes only: message 1 is NOT authenticated by Noise; the room key's MAC on the
// H frame (sora_net_rel.h) is what refuses a stranger's message 1, and the transport key needs the psk and both DHs anyway.) ----
static int nns_w1(NnsSym *s, const uint8_t s_priv[NNS_DH], const uint8_t e_priv[NNS_DH], const uint8_t *prologue, size_t pn,
                  const uint8_t *payload, size_t pl, uint8_t *out) {
    uint8_t e_pub[NNS_DH], s_pub[NNS_DH];
    nns_init(s, NNS_NAME, prologue, pn);
    crypto_x25519_public_key(e_pub, e_priv);  // e
    memcpy(out, e_pub, NNS_DH);
    nns_mix_hash(s, e_pub, NNS_DH);
    nns_mix_key(s, e_pub, NNS_DH);
    crypto_x25519_public_key(s_pub, s_priv);  // s
    size_t at = NNS_DH + nns_enc_hash(s, s_pub, NNS_DH, out + NNS_DH);
    return (int)(at + nns_enc_hash(s, payload, pl, out + at));
}
// the responder reads message 1: re (his e.pub), rs (his static, NOT proven yet: only his first transport frame proves it) +
// the payload -> its length, -1 = bad (damaged / another prologue)
static int nns_r1(NnsSym *s, const uint8_t *prologue, size_t pn, const uint8_t *in, size_t n, uint8_t re[NNS_DH], uint8_t rs[NNS_DH],
                  uint8_t *payload) {
    if (n < NNS_DH + NNS_DH + NNS_TAG + NNS_TAG) return -1;
    nns_init(s, NNS_NAME, prologue, pn);
    memcpy(re, in, NNS_DH);
    nns_mix_hash(s, re, NNS_DH);
    nns_mix_key(s, re, NNS_DH);
    int m = nns_dec_hash(s, in + NNS_DH, NNS_DH + NNS_TAG, rs);
    if (m == NNS_DH) m = nns_dec_hash(s, in + 2 * NNS_DH + NNS_TAG, n - 2 * NNS_DH - NNS_TAG, payload);
    else m = -1;
    if (m < 0) crypto_wipe(s, sizeof *s), crypto_wipe(rs, NNS_DH);
    return m;
}
// the responder writes message 2 (after nns_r1; re / rs = what nns_r1 read): -> its length, -1 = refused (a DH of all zeros)
static int nns_w2(NnsSym *s, const uint8_t psk[NNS_KEY], const uint8_t s_priv[NNS_DH], const uint8_t e_priv[NNS_DH], const uint8_t re[NNS_DH],
                  const uint8_t rs[NNS_DH], const uint8_t *payload, size_t pl, uint8_t *out) {
    uint8_t e_pub[NNS_DH], s_pub[NNS_DH], dh[NNS_DH];
    crypto_x25519_public_key(e_pub, e_priv);  // e
    memcpy(out, e_pub, NNS_DH);
    nns_mix_hash(s, e_pub, NNS_DH);
    nns_mix_key(s, e_pub, NNS_DH);
    bool ok = nns_dh(dh, e_priv, re);  // ee
    nns_mix_key(s, dh, NNS_DH);
    ok = nns_dh(dh, e_priv, rs) && ok;  // se (his s, our e)
    nns_mix_key(s, dh, NNS_DH);
    crypto_x25519_public_key(s_pub, s_priv);  // s
    size_t at = NNS_DH + nns_enc_hash(s, s_pub, NNS_DH, out + NNS_DH);
    ok = nns_dh(dh, s_priv, re) && ok;  // es (his e, our s)
    nns_mix_key(s, dh, NNS_DH);
    crypto_wipe(dh, sizeof dh);
    nns_mix_key_and_hash(s, psk, NNS_KEY);  // psk
    if (!ok) { crypto_wipe(s, sizeof *s); return -1; }
    return (int)(at + nns_enc_hash(s, payload, pl, out + at));
}
// the initiator reads message 2 (s = its state after nns_w1, copied: a damaged message 2 leaves the original for the real one)
// -> the payload length (rs = the responder's static, proven: es + the psk opened the payload), -1 = bad / wrong room key
static int nns_r2(NnsSym *s, const uint8_t psk[NNS_KEY], const uint8_t s_priv[NNS_DH], const uint8_t e_priv[NNS_DH], const uint8_t *in, size_t n,
                  uint8_t rs[NNS_DH], uint8_t *payload) {
    if (n < NNS_DH + NNS_DH + NNS_TAG + NNS_TAG) return -1;
    uint8_t re[NNS_DH], dh[NNS_DH];
    memcpy(re, in, NNS_DH);
    nns_mix_hash(s, re, NNS_DH);
    nns_mix_key(s, re, NNS_DH);
    bool ok = nns_dh(dh, e_priv, re);  // ee
    nns_mix_key(s, dh, NNS_DH);
    ok = nns_dh(dh, s_priv, re) && ok;  // se (our s, his e)
    nns_mix_key(s, dh, NNS_DH);
    int m = nns_dec_hash(s, in + NNS_DH, NNS_DH + NNS_TAG, rs);  // s
    if (m == NNS_DH) {
        ok = nns_dh(dh, e_priv, rs) && ok;  // es (our e, his s)
        nns_mix_key(s, dh, NNS_DH);
        nns_mix_key_and_hash(s, psk, NNS_KEY);  // psk
        m = ok ? nns_dec_hash(s, in + 2 * NNS_DH + NNS_TAG, n - 2 * NNS_DH - NNS_TAG, payload) : -1;
    } else
        m = -1;
    crypto_wipe(dh, sizeof dh);
    if (m < 0) crypto_wipe(s, sizeof *s), crypto_wipe(rs, NNS_DH);
    return m;
}

#ifdef NNS_KEEP_NN  // (v16 NNpsk0: rel_test's old known-answer test only; the room uses IXpsk2 below)
// ---- (v16) NNpsk0. e_priv: 32 random bytes from the caller (a fresh key every handshake). Message 1 = e.pub (32) + the encrypted
// payload + tag; message 2 = e.pub (32) + the encrypted payload + tag. -> the message length, -1 = refused ----
static int nnn_w1(NnsSym *s, const uint8_t psk[NNS_KEY], const uint8_t e_priv[NNS_DH], const uint8_t *prologue, size_t pn,
                  const uint8_t *payload, size_t pl, uint8_t *out) {
    uint8_t e_pub[NNS_DH];
    nns_init(s, NNS_NAME_NN, prologue, pn);
    nns_mix_key_and_hash(s, psk, NNS_KEY);  // psk
    crypto_x25519_public_key(e_pub, e_priv);  // e (psk mode: MixKey(e.pub) too)
    memcpy(out, e_pub, NNS_DH);
    nns_mix_hash(s, e_pub, NNS_DH);
    nns_mix_key(s, e_pub, NNS_DH);
    return NNS_DH + (int)nns_enc_hash(s, payload, pl, out + NNS_DH);
}
// the responder reads message 1: re (his e.pub) + the payload -> its length, -1 = bad (wrong room key / damaged)
static int nnn_r1(NnsSym *s, const uint8_t psk[NNS_KEY], const uint8_t *prologue, size_t pn, const uint8_t *in, size_t n,
                  uint8_t re[NNS_DH], uint8_t *payload) {
    if (n < NNS_DH + NNS_TAG) return -1;
    nns_init(s, NNS_NAME_NN, prologue, pn);
    nns_mix_key_and_hash(s, psk, NNS_KEY);
    memcpy(re, in, NNS_DH);
    nns_mix_hash(s, re, NNS_DH);
    nns_mix_key(s, re, NNS_DH);
    int m = nns_dec_hash(s, in + NNS_DH, n - NNS_DH, payload);
    if (m < 0) crypto_wipe(s, sizeof *s);
    return m;
}
// the responder writes message 2 (after nns_r1): -> its length, -1 = refused (his e is a low-order point)
static int nnn_w2(NnsSym *s, const uint8_t e_priv[NNS_DH], const uint8_t re[NNS_DH], const uint8_t *payload, size_t pl, uint8_t *out) {
    uint8_t e_pub[NNS_DH], dh[NNS_DH];
    crypto_x25519_public_key(e_pub, e_priv);
    memcpy(out, e_pub, NNS_DH);
    nns_mix_hash(s, e_pub, NNS_DH);
    nns_mix_key(s, e_pub, NNS_DH);
    bool ok = nns_dh(dh, e_priv, re);  // ee
    nns_mix_key(s, dh, NNS_DH);
    crypto_wipe(dh, sizeof dh);
    if (!ok) { crypto_wipe(s, sizeof *s); return -1; }
    return NNS_DH + (int)nns_enc_hash(s, payload, pl, out + NNS_DH);
}
// the initiator reads message 2 (s = its state after nns_w1, copied: a damaged message 2 leaves the original for the real one)
static int nnn_r2(NnsSym *s, const uint8_t e_priv[NNS_DH], const uint8_t *in, size_t n, uint8_t *payload) {
    if (n < NNS_DH + NNS_TAG) return -1;
    uint8_t re[NNS_DH], dh[NNS_DH];
    memcpy(re, in, NNS_DH);
    nns_mix_hash(s, re, NNS_DH);
    nns_mix_key(s, re, NNS_DH);
    bool ok = nns_dh(dh, e_priv, re);
    nns_mix_key(s, dh, NNS_DH);
    crypto_wipe(dh, sizeof dh);
    int m = ok ? nns_dec_hash(s, in + NNS_DH, n - NNS_DH, payload) : -1;
    if (m < 0) crypto_wipe(s, sizeof *s);
    return m;
}

#endif

// ---- the room key: passphrase -> psk (Argon2id) + its sub keys (keyed BLAKE2b of the psk, one label each) ----
#define NNS_ARGON_KIB 65536u  // 64 MiB (RFC 9106 section 4, 2nd recommended option)
#define NNS_ARGON_PASSES 3u
#define NNS_ARGON_LANES 4u
#define NNS_SALT "KairiRoomPSK/v16"  // 16 bytes, fixed: see the top of this file
// -> true = psk filled. false = the 64 MiB work area could not be allocated (no key then: the caller says so)
static bool nns_psk(uint8_t psk[NNS_KEY], const uint8_t *pass, size_t n) {
    void *w = malloc((size_t)NNS_ARGON_KIB * 1024u);
    if (!w) return false;
    crypto_argon2_config cfg = {CRYPTO_ARGON2_ID, NNS_ARGON_KIB, NNS_ARGON_PASSES, NNS_ARGON_LANES};
    crypto_argon2_inputs in = {pass, (const uint8_t *)NNS_SALT, (uint32_t)n, 16};
    crypto_argon2(psk, NNS_KEY, w, cfg, in, crypto_argon2_no_extras);
    crypto_wipe(w, (size_t)NNS_ARGON_KIB * 1024u);  // (the work area holds key-derived blocks)
    free(w);
    return true;
}
static void nns_sub(uint8_t *out, size_t on, const uint8_t psk[NNS_KEY], const char *label) {
    crypto_blake2b_keyed(out, on, psk, NNS_KEY, (const uint8_t *)label, strlen(label));
}
