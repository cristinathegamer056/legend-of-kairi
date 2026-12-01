// host tests for s292 mpcore (GitHub multiplayer phase 1a): runtime/sora_net_rel.h (frames, room key, reliable windows),
// runtime/sora_net_room.h (leader, story copy, room time), the NET_STORY / NET_RTIME wire (sora_net_proto.h) and the
// glue runtime/sora_net_udp.h, run as 2-4 simulated copies over a FAKE network (no socket, no firewall prompt: the fake
// nsock_send / nsock_recv below are a queue with loss / duplicates / reordering).
//   clang -std=c11 -Wall -Wextra -O1 -Iruntime runtime/test/rel_test.c -o rel_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <windows.h>
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#define NKEY_MEMO  // (s292 crypt: one Argon2id run per passphrase in this exe; never in the game)
#define NNS_KEEP_NN  // (s293 mpsec5: the v16 NNpsk0 functions too, for their old known-answer test below)
#include "sora_net_proto.h"
#include "sora_net_peer.h"
#include "sora_net_rel.h"
#include "sora_net_room.h"
static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint64_t g_rng = 0x1234567887654321ull;
static uint32_t rnd(void) { g_rng = g_rng * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(g_rng >> 33); }
static int rndn(int n) { return (int)(rnd() % (uint32_t)n); }
static int hx(const char *s, uint8_t *o) {
    int n = 0;
    for (; s[0] && s[1]; s += 2) {
        int v = 0;
        for (int j = 0; j < 2; j++) { char c = s[j]; v = v * 16 + (c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0'); }
        o[n++] = (uint8_t)v;
    }
    return n;
}

// ============================== 1. the crypto: known answers + the room key (s292 crypt) ==============================
// Monocypher 4.0.3's own suite (tests/test.c + vectors.h) also passed on these sources: runtime/third_party/monocypher/UPSTREAM.txt
static void test_kat(void) {
    uint8_t a[256], b[256], c[256], d[256];
    // X25519, RFC 7748 6.1 (Alice / Bob)
    uint8_t ap[32], bp[32], s1[32], s2[32];
    hx("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", a);
    hx("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb", b);
    crypto_x25519_public_key(ap, a), crypto_x25519_public_key(bp, b);
    hx("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a", c);
    hx("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f", d);
    CHECK(!memcmp(ap, c, 32) && !memcmp(bp, d, 32));
    crypto_x25519(s1, a, bp), crypto_x25519(s2, b, ap);
    hx("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742", c);
    CHECK(!memcmp(s1, c, 32) && !memcmp(s2, c, 32));
    uint8_t zero[32] = {0};
    CHECK(!nns_dh(s1, a, zero));  // (a low-order point: refused)
    // BLAKE2b-512("abc"), RFC 7693 appendix A
    crypto_blake2b(a, 64, (const uint8_t *)"abc", 3);
    hx("ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d17d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923", c);
    CHECK(!memcmp(a, c, 64));
    // ChaCha20-Poly1305, RFC 8439 2.8.2
    const char *pt = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.";
    uint8_t key[32], nonce[12], ad[12], tag[16];
    for (int i = 0; i < 32; i++) key[i] = (uint8_t)(0x80 + i);
    hx("070000004041424344454647", nonce), hx("50515253c0c1c2c3c4c5c6c7", ad);
    crypto_aead_ctx x;
    crypto_aead_init_ietf(&x, key, nonce);
    crypto_aead_write(&x, a, tag, ad, 12, (const uint8_t *)pt, strlen(pt));
    int cn = hx("d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc3ff4def08e4b7a9de576d26586cec64b6116", c);
    hx("1ae10b594f09e26a7e902ecbd0600691", d);
    CHECK(cn == (int)strlen(pt) && !memcmp(a, c, (size_t)cn) && !memcmp(tag, d, 16));
    // Argon2id, RFC 9106 5.3 (with secret + ad: Monocypher's extras)
    uint8_t pw[32], salt[16], sec[8], ad2[12];
    memset(pw, 1, 32), memset(salt, 2, 16), memset(sec, 3, 8), memset(ad2, 4, 12);
    static uint8_t work[32 * 1024];
    crypto_argon2_config cfg = {CRYPTO_ARGON2_ID, 32, 3, 4};
    crypto_argon2_inputs in = {pw, salt, 32, 16};
    crypto_argon2_extras ex = {sec, ad2, 8, 12};
    crypto_argon2(a, 32, work, cfg, in, ex);
    hx("0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659", c);
    CHECK(!memcmp(a, c, 32));
    // Noise_NNpsk0_25519_ChaChaPoly_BLAKE2b, the cacophony vector (handshake hash, both messages, 4 transport messages)
    uint8_t pro[64], psk[32], ie[32], re_priv[32], hh[64], buf[256], want[256], out[256], rpub[32];
    int pn = hx("4a6f686e2047616c74", pro);
    hx("54686973206973206d7920417573747269616e20706572737065637469766521", psk);
    hx("893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a", ie);
    hx("bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b", re_priv);
    hx("ed5e9692d0ab507b6c2beec3f584fd5b127817a9d20b26cd50aa72c507260fa31aa7d88dd3723316338af37ce0b4cfb2923aeb848bbf2b934911306f01ffc963", hh);
    NnsSym I, R, W;
    uint8_t p0[64], p1[64];
    int p0n = hx("4c756477696720766f6e204d69736573", p0), p1n = hx("4d757272617920526f746862617264", p1);
    int n = nnn_w1(&I, psk, ie, pro, (size_t)pn, p0, (size_t)p0n, buf);
    int wn = hx("ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c7944ed63df2f5a12aee1185ee9c50305f2ecf12421dcb53c047a63b784cf7c54a105", want);
    CHECK(n == wn && !memcmp(buf, want, (size_t)n));
    int m = nnn_r1(&R, psk, pro, (size_t)pn, buf, (size_t)n, rpub, out);
    CHECK(m == p0n && !memcmp(out, p0, (size_t)p0n));
    uint8_t psk2[32];
    memcpy(psk2, psk, 32), psk2[0] ^= 1;
    CHECK(nnn_r1(&W, psk2, pro, (size_t)pn, buf, (size_t)n, rpub, out) < 0);  // (another room key: message 1 refused)
    uint8_t pro2[64];
    memcpy(pro2, pro, (size_t)pn), pro2[0] ^= 1;
    CHECK(nnn_r1(&W, psk, pro2, (size_t)pn, buf, (size_t)n, rpub, out) < 0);  // (another prologue = another release / session: refused)
    n = nnn_w2(&R, re_priv, rpub, p1, (size_t)p1n, buf);
    wn = hx("95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f1448088430e0fe7d5c0c9b92f7478716c8852f1b4f389edb75e3ebe546fafafd5b6f0f7", want);
    CHECK(n == wn && !memcmp(buf, want, (size_t)n));
    NnsSym I2 = I;
    buf[40] ^= 1;
    CHECK(nnn_r2(&I2, ie, buf, (size_t)n, out) < 0);  // (a changed message 2: refused)
    buf[40] ^= 1, I2 = I;
    m = nnn_r2(&I2, ie, buf, (size_t)n, out);
    CHECK(m == p1n && !memcmp(out, p1, (size_t)p1n));
    CHECK(!memcmp(I2.h, hh, 64) && !memcmp(R.h, hh, 64));
    uint8_t i1[32], i2[32], r1[32], r2[32];
    nns_split(&I2, i1, i2), nns_split(&R, r1, r2);
    CHECK(!memcmp(i1, r1, 32) && !memcmp(i2, r2, 32));
    const char *tp[4] = {"462e20412e20486179656b", "4361726c204d656e676572", "4a65616e2d426170746973746520536179", "457567656e2042f6686d20766f6e2042617765726b"};
    const char *tc[4] = {"0fe04b26dcfbb69f8a6a94c61f1a26ef88769218d32f5d17c068a6", "2239e0c540c01f09eb1f4cc5258fd5acfefff18a5a3773f21b7bfe",
                         "f216cb03d30fb8af1e561fe02a07552d09b416e27a75e62c77d193718b0bdaae9f", "6e8baf98b944184dd7dc5ef14d8108cbeca626de118a5460f3308e294d61e17238bce29bd9"};
    for (int i = 0; i < 4; i++) {
        uint8_t p[64];
        int pl = hx(tp[i], p);
        wn = hx(tc[i], want);
        const uint8_t *k = (i & 1) ? r2 : r1;
        nns_seal(k, (uint64_t)(i / 2), NULL, 0, p, (size_t)pl, buf, buf + pl);
        CHECK(pl + 16 == wn && !memcmp(buf, want, (size_t)wn));
        CHECK(nns_open(k, (uint64_t)(i / 2), NULL, 0, want, (size_t)pl, want + pl, out) && !memcmp(out, p, (size_t)pl));
        CHECK(!nns_open(k, (uint64_t)(i / 2 + 1), NULL, 0, want, (size_t)pl, want + pl, out));  // (another nonce)
        want[0] ^= 1;
        CHECK(!nns_open(k, (uint64_t)(i / 2), NULL, 0, want, (size_t)pl, want + pl, out));
    }
}
// (s293 mpsec5) Noise_IXpsk2_25519_ChaChaPoly_BLAKE2b, the cacophony vector (vectors/cacophony.txt, the entry of that protocol
// name; read as data, sha256 of the file 3bde7c09...cae): both messages, the handshake hash, both statics learned, 4 transport messages
static void test_kat_ix(void) {
    uint8_t pro[64], psk[32], is[32], ie[32], rs_priv[32], re_priv[32], hh[64], buf[256], want[256], out[256], rpub[32], rst[32], ist[32], pub[32];
    int pn = hx("4a6f686e2047616c74", pro);
    hx("54686973206973206d7920417573747269616e20706572737065637469766521", psk);
    hx("e61ef9919cde45dd5f82166404bd08e38bceb5dfdfded0a34c8df7ed542214d1", is);
    hx("893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a", ie);
    hx("4a3acbfdb163dec651dfa3194dece676d437029c62a408b4c5ea9114246e4893", rs_priv);
    hx("bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b", re_priv);
    hx("daa574827e5ab1e022c7fecf460b867af505b279fb481c0a693c62adbe5150a0b8ec0e340a21fc948204a0929b4a9995508c41234aa27418a604c3a480526e5c", hh);
    NnsSym I, R, W;
    uint8_t p0[64], p1[64];
    int p0n = hx("4c756477696720766f6e204d69736573", p0), p1n = hx("4d757272617920526f746862617264", p1);
    int n = nns_w1(&I, is, ie, pro, (size_t)pn, p0, (size_t)p0n, buf);
    int wn = hx("ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c7944728775ed5c824bb1faa17046c14f08b2f626828c198eadbff89add621895514001704158aba43b30c410a45eb8462fcc0075a2c32428d3acce348cbc594a3de964eead831a057f8070aa6e759a65bf5f", want);
    CHECK(n == wn && !memcmp(buf, want, (size_t)n));
    CHECK(n == NNS_DH + NNS_DH + NNS_TAG + p0n + NNS_TAG);
    int m = nns_r1(&R, pro, (size_t)pn, buf, (size_t)n, rpub, ist, out);
    crypto_x25519_public_key(pub, is);
    CHECK(m == p0n && !memcmp(out, p0, (size_t)p0n) && !memcmp(ist, pub, 32));  // (the responder reads the initiator's static key)
    uint8_t pro2[64];
    memcpy(pro2, pro, (size_t)pn), pro2[0] ^= 1;
    CHECK(nns_r1(&W, pro2, (size_t)pn, buf, (size_t)n, rpub, rst, out) < 0);  // (another prologue = another release / session: refused)
    buf[40] ^= 1;
    CHECK(nns_r1(&W, pro, (size_t)pn, buf, (size_t)n, rpub, rst, out) < 0);  // (a changed static key in message 1: refused)
    buf[40] ^= 1;
    n = nns_w2(&R, psk, rs_priv, re_priv, rpub, ist, p1, (size_t)p1n, buf);
    wn = hx("95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f144808843d9bc45934f0a6f6dd2f1e2a372eb9d6d7a1b053b821824b9261230c98f8c59a7fa1f29199c21c79662965018e0aa88c27076b43779cbffde560ab8b8a4db5f53d303ad02c8db9353130027110da1c6", want);
    CHECK(n == wn && !memcmp(buf, want, (size_t)n));
    NnsSym I2 = I;
    uint8_t psk2[32];
    memcpy(psk2, psk, 32), psk2[0] ^= 1;
    CHECK(nns_r2(&I2, psk2, is, ie, buf, (size_t)n, rst, out) < 0);  // (another room key: message 2 refused by the initiator)
    I2 = I;
    uint8_t is2[32];
    memcpy(is2, is, 32), is2[5] ^= 1;
    CHECK(nns_r2(&I2, psk, is2, ie, buf, (size_t)n, rst, out) < 0);  // (another static key than message 1 said: se differs, refused)
    I2 = I;
    buf[40] ^= 1;
    CHECK(nns_r2(&I2, psk, is, ie, buf, (size_t)n, rst, out) < 0);  // (a changed message 2: refused)
    buf[40] ^= 1, I2 = I;
    m = nns_r2(&I2, psk, is, ie, buf, (size_t)n, rst, out);
    crypto_x25519_public_key(pub, rs_priv);
    CHECK(m == p1n && !memcmp(out, p1, (size_t)p1n) && !memcmp(rst, pub, 32));  // (the initiator learns the responder's static key)
    CHECK(!memcmp(I2.h, hh, 64) && !memcmp(R.h, hh, 64));
    uint8_t i1[32], i2[32], r1[32], r2[32];
    nns_split(&I2, i1, i2), nns_split(&R, r1, r2);
    CHECK(!memcmp(i1, r1, 32) && !memcmp(i2, r2, 32));
    const char *tp[4] = {"462e20412e20486179656b", "4361726c204d656e676572", "4a65616e2d426170746973746520536179", "457567656e2042f6686d20766f6e2042617765726b"};
    const char *tc[4] = {"418a907d6ccc14f732f53041d0f86e065142bb1bf386cd24f73931", "4aec50037e7564a543ea2d664c054f035c54d58d0493417cf900ce",
                         "bd3d66455f787bd8df2d62b1fee2febb00411a5977d475c2c61f9cc6e9dfb78c49", "e05c12e527a0038a29dd1fa17849d1500d2d034eb59d761c1168a1b49135046f7311f1f487"};
    for (int i = 0; i < 4; i++) {
        uint8_t p[64];
        int pl = hx(tp[i], p);
        wn = hx(tc[i], want);
        const uint8_t *k = (i & 1) ? r2 : r1;
        nns_seal(k, (uint64_t)(i / 2), NULL, 0, p, (size_t)pl, buf, buf + pl);
        CHECK(pl + 16 == wn && !memcmp(buf, want, (size_t)wn));
        CHECK(nns_open(k, (uint64_t)(i / 2), NULL, 0, want, (size_t)pl, want + pl, out) && !memcmp(out, p, (size_t)pl));
    }
    // a low-order point as his e or s: refused (an all-zero DH), never a key
    NnsSym R3;
    uint8_t zero[32] = {0}, m1[256];
    memset(m1, 0, sizeof m1);
    n = nns_w1(&I, is, ie, pro, (size_t)pn, NULL, 0, m1);
    memset(m1, 0, 32);  // (his e = 0: message 1 decrypts (its keys come from public bytes) but every DH with it is zero)
    NnsSym tmp;
    nns_init(&tmp, NNS_NAME, pro, (size_t)pn);
    nns_mix_hash(&tmp, zero, 32), nns_mix_key(&tmp, zero, 32);
    int sn = (int)nns_enc_hash(&tmp, pub, 32, m1 + 32);
    nns_enc_hash(&tmp, NULL, 0, m1 + 32 + sn);
    CHECK(nns_r1(&R3, pro, (size_t)pn, m1, (size_t)(32 + sn + 16), rpub, rst, out) == 0);
    CHECK(nns_w2(&R3, psk, rs_priv, re_priv, rpub, rst, NULL, 0, buf) < 0);
    CHECK(strlen(NNS_NAME) == 37 && !strcmp(NNS_NAME, "Noise_IXpsk2_25519_ChaChaPoly_BLAKE2b"));
}
static void test_key(void) {
    NetKey a, b, c, d;
    CHECK(!nkey_derive(&a, NULL) && !a.set);
    CHECK(!nkey_derive(&a, "") && !a.set);
    CHECK(!nkey_derive(&a, " \t\r\n ") && !a.set);
    uint32_t runs0 = g_nkey_argon_runs;
    CHECK(nkey_derive(&a, "blue moon 7") && a.set);
    CHECK(nkey_derive(&b, "  blue moon 7\r\n") && b.set);  // (blanks around it trimmed: a key file / .bat line end)
    CHECK(!memcmp(a.psk, b.psk, 32) && !memcmp(a.mac, b.mac, 32) && memcmp(a.psk, a.mac, 32));
    CHECK(g_nkey_argon_runs == runs0 + 1);  // (the test memo: the same passphrase runs Argon2 once)
    CHECK(nkey_derive(&c, "blue moon 8") && memcmp(c.psk, a.psk, 32));
    CHECK(nkey_derive(&c, "Blue moon 7") && memcmp(c.psk, a.psk, 32));  // (case counts)
    nkey_derive(&d, "blue moon 7");
    CHECK(!memcmp(d.psk, a.psk, 32));  // (the same on every copy)
    uint8_t direct[32];
    CHECK(nns_psk(direct, (const uint8_t *)"blue moon 7", 11) && !memcmp(direct, a.psk, 32));  // (the memo = a real Argon2id run)
    CHECK(nkey_same_pass(&a, " blue moon 7\n") && !nkey_same_pass(&a, "blue moon 8") && !nkey_same_pass(&a, NULL));
    NetKey none = {0};
    CHECK(nkey_same_pass(&none, NULL) && nkey_same_pass(&none, " ") && !nkey_same_pass(&none, "x"));
    nkey_wipe(&d);
    uint8_t z[sizeof d] = {0};
    CHECK(!memcmp(&d, z, sizeof d));
}

// ============================== 2. frames ==============================
static NetKey K1, K2;
static int mk_inner(uint8_t *p, int type, uint8_t player, uint16_t seq, int body) {
    p[0] = 'S', p[1] = 'N', p[2] = NET_VERSION, p[3] = (uint8_t)type, p[4] = player, p[5] = (uint8_t)seq, p[6] = (uint8_t)(seq >> 8);
    for (int i = 0; i < body; i++) p[NET_HDR + i] = (uint8_t)(i * 7 + seq);
    return NET_HDR + body;
}
static void rand_bytes(uint8_t *b, int n) { for (int i = 0; i < n; i++) b[i] = (uint8_t)rnd(); }
// any frame: peek, then the MAC (H / Y / C, room key k) or the AEAD (transport, session key)
static int open_any(const NetKey *k, const uint8_t key[32], const uint8_t *f, int n, NufView *v, uint8_t *pt) {
    int r = nuf_peek(f, n, v);
    if (r != NUFV_OK) return r;
    return nuf_transport(v->kind) ? nuf_open_t(key, f, n, v, pt) : nuf_open_m(k, f, n, v);
}
// one handshake over frames: initiator room key ki, responder room key kr. -> true = both keys made (ti = initiator's, tr = responder's)
static uint8_t g_h[NUF_H_MAX], g_y[NUF_Y_LEN];
static int g_hn;
static uint8_t g_si[32], g_sr[32], g_si_seen[32], g_sr_seen[32];  // (s293 mpsec5) the two copies' static keys; what each side learned of the other's
static bool hs_frames(const NetKey *ki, const NetKey *kr, uint32_t sess, const char *rel, uint32_t run, uint8_t ti[32], uint8_t tr[32], uint32_t *got_run) {
    NuhInit hi;
    uint8_t ei[32], er[32], noise[NUF_H_NOISE], yn[NUF_Y_NOISE], re[32];
    rand_bytes(ei, 32), rand_bytes(er, 32);
    if (!g_si[0]) rand_bytes(g_si, 32), rand_bytes(g_sr, 32), g_si[0] |= 1;
    if (!nuh_start(&hi, ki, g_si, sess, rel, run, ei, noise)) return false;
    g_hn = nuf_pack_h(ki, sess, rel, 0x1122334455667788ull, noise, g_h, (int)sizeof g_h);
    NufView v;
    if (nuf_peek(g_h, g_hn, &v) != NUFV_OK || nuf_open_m(kr, g_h, g_hn, &v) != NUFV_OK) return false;
    if (v.cookie != 0x1122334455667788ull || v.sess != sess) return false;
    if (!nuh_answer(kr, g_sr, &v, er, got_run, re, g_si_seen, yn, tr)) return false;
    if (memcmp(re, noise, 32)) return false;
    if (nuf_pack_y(kr, sess, yn, g_y, (int)sizeof g_y) != NUF_Y_LEN) return false;
    if (nuf_peek(g_y, NUF_Y_LEN, &v) != NUFV_OK || nuf_open_m(ki, g_y, NUF_Y_LEN, &v) != NUFV_OK) return false;
    return nuh_finish(&hi, ki, &v, ti, g_sr_seen);
}
static void test_frames(void) {
    nkey_derive(&K1, "room one");
    nkey_derive(&K2, "room two");
    uint8_t in[NET_PKT_MAX], f[NUF_MAX], pt[NUF_MAX], ti[32], tr[32], t2[32], t3[32];
    uint32_t run = 0;
    NufView v;
    // the handshake: both sides get the same key; the run id arrives; a 2nd handshake = another key
    CHECK(hs_frames(&K1, &K1, 0xA1B2C3D4u, "0.3.0-alpha", 0x5151u, ti, tr, &run) && !memcmp(ti, tr, 32) && run == 0x5151u);
    CHECK(g_hn == NUF_HEAD + 1 + 11 + NUF_CK + NUF_H_NOISE + NUF_MAC);
    {  // (s293 mpsec5) each side learned the other's static key; message 2 stays smaller than the smallest message 1 (no amplification)
        uint8_t pi[32], pr[32];
        crypto_x25519_public_key(pi, g_si), crypto_x25519_public_key(pr, g_sr);
        CHECK(!memcmp(g_si_seen, pi, 32) && !memcmp(g_sr_seen, pr, 32));
        CHECK(NUF_H_NOISE == 100 && NUF_Y_NOISE == 96 && NUF_Y_LEN == 120 && NUF_Y_LEN < NUF_HEAD + 1 + 0 + NUF_CK + NUF_H_NOISE + NUF_MAC && NUF_C_LEN < NUF_Y_LEN);
    }
    CHECK(hs_frames(&K1, &K1, 0xA1B2C3D4u, "0.3.0-alpha", 0x5151u, t2, t3, &run) && memcmp(t2, ti, 32));  // (fresh e keys: a new key)
    // A WRONG ROOM KEY NEVER COMPLETES A HANDSHAKE: its H / Y fail the MAC; and with the MAC passed by hand, Noise refuses too
    CHECK(!hs_frames(&K1, &K2, 7, "r", 1, t2, t3, &run) && !hs_frames(&K2, &K1, 7, "r", 1, t2, t3, &run));
    {
        NuhInit hi;
        uint8_t e1[32], e2[32], noise[NUF_H_NOISE], yn[NUF_Y_NOISE], re[32], k[32];
        rand_bytes(e1, 32), rand_bytes(e2, 32);
        uint8_t rs[32];
        nuh_start(&hi, &K1, g_si, 9, "r", 1, e1, noise);
        int hn = nuf_pack_h(&K1, 9, "r", 0, noise, f, (int)sizeof f);
        CHECK(nuf_peek(f, hn, &v) == NUFV_OK && nuf_open_m(&K2, f, hn, &v) == NUFV_BAD_TAG);
        nuf_open_m(&K1, f, hn, &v);
        {  // (s293 mpsec5, IXpsk2: message 1 carries no psk; a Y made under K2's psk (with K1's MAC) is refused by the initiator)
            uint8_t yb[NUF_Y_NOISE], yf[NUF_Y_LEN], kb[32];
            NetKey K2m = K2;
            memcpy(K2m.mac, K1.mac, 32);
            CHECK(nuh_answer(&K2m, g_sr, &v, e2, &run, re, rs, yb, kb));
            nuf_pack_y(&K1, 9, yb, yf, (int)sizeof yf);
            NufView vy;
            nuf_peek(yf, NUF_Y_LEN, &vy), nuf_open_m(&K1, yf, NUF_Y_LEN, &vy);
            NuhInit hb = hi;
            CHECK(!nuh_finish(&hb, &K1, &vy, t3, rs) && !memcmp(&hb, &hi, sizeof hi));
        }
        CHECK(nuh_answer(&K1, g_sr, &v, e2, &run, re, rs, yn, k));
        NuhInit h2 = hi;
        uint8_t y[NUF_Y_LEN];
        nuf_pack_y(&K1, 9, yn, y, (int)sizeof y);
        nuf_peek(y, NUF_Y_LEN, &v), nuf_open_m(&K1, y, NUF_Y_LEN, &v);
        NetKey K1b = K1;  // (a Y made with K2's psk but K1's MAC: the Noise layer alone refuses it)
        memcpy(K1b.psk, K2.psk, 32);
        nuf_peek(f, hn, &v), nuf_open_m(&K1, f, hn, &v);
        nuf_peek(y, NUF_Y_LEN, &v), nuf_open_m(&K1, y, NUF_Y_LEN, &v);
        CHECK(!nuh_finish(&h2, &K1b, &v, t2, rs));  // (the initiator under K2's psk: the Y of K1's refused)
        h2 = hi;
        CHECK(nuh_finish(&h2, &K1, &v, t2, rs));
        y[NUF_HEAD + 3] ^= 1;  // (a changed Y with a good MAC (a key holder): Noise refuses; the state stays for the real one)
        nuf_mac(&K1, y, NUF_Y_LEN - NUF_MAC, y + NUF_Y_LEN - NUF_MAC);
        nuf_peek(y, NUF_Y_LEN, &v), nuf_open_m(&K1, y, NUF_Y_LEN, &v);
        NuhInit h3 = hi;
        CHECK(!nuh_finish(&h3, &K1, &v, t3, rs) && !memcmp(&h3, &hi, sizeof hi));
    }
    // U under the session key
    int n = mk_inner(in, NET_LOOT, 5, 77, 40);
    int fn = nuf_pack_t(ti, NUF_U, 0xA1B2C3D4u, 0, 0, 0, in, n, f, sizeof f, 0xCAFEF00Du, 0x01020304u);
    CHECK(fn == NUF_HEAD + n + NUF_SEAL);
    CHECK(open_any(&K1, tr, f, fn, &v, pt) == NUFV_OK && v.kind == NUF_U && v.sess == 0xA1B2C3D4u && v.to_sess == 0xCAFEF00Du && v.ctr == 0x01020304u &&
          v.ninner == n && !memcmp(v.inner, in, (size_t)n));
    CHECK(memcmp(f + NUF_HEAD, in, (size_t)n));  // (the packet is not in the frame in plain text)
    CHECK(open_any(&K1, t2, f, fn, &v, pt) == NUFV_BAD_TAG);  // (another handshake's key)
    CHECK(nuf_pack_t(NULL, NUF_U, 1, 0, 0, 0, in, n, f, sizeof f, 0, 1) == -1);
    fn = nuf_pack_t(ti, NUF_U, 0xA1B2C3D4u, 0, 0, 0, in, n, f, sizeof f, 0xCAFEF00Du, 0x01020304u);
    int bad = 0;  // every byte flipped (head, body, trailer, tag): never OK
    for (int i = 0; i < fn; i++) {
        f[i] ^= 0x10;
        if (open_any(&K1, tr, f, fn, &v, pt) == NUFV_OK) bad++;
        f[i] ^= 0x10;
    }
    CHECK(bad == 0);
    for (int cut = 0; cut < fn; cut++) CHECK(open_any(&K1, tr, f, cut, &v, pt) != NUFV_OK);
    // R, A, V
    fn = nuf_pack_t(ti, NUF_R, 42, 65535, 65530, 0, in, n, f, sizeof f, 0, 9);
    CHECK(fn == NUF_HEAD + NUF_R_BODY + n + NUF_SEAL);
    CHECK(open_any(&K1, tr, f, fn, &v, pt) == NUFV_OK && v.kind == NUF_R && v.seq == 65535 && v.base == 65530 && v.ninner == n && !memcmp(v.inner, in, (size_t)n));
    fn = nuf_pack_ack_t(ti, 9, 300, 0x8000000000000005ull, 0xDEADBEEFu, f, sizeof f, 77, 78);
    CHECK(fn == NUF_A_LEN && open_any(&K1, tr, f, fn, &v, pt) == NUFV_OK && v.kind == NUF_A && v.ack == 300 && v.sack == 0x8000000000000005ull &&
          v.for_sess == 0xDEADBEEFu && v.to_sess == 77 && v.ctr == 78 && v.ninner == 0);
    CHECK(open_any(&K1, t2, f, fn, &v, pt) == NUFV_BAD_TAG);
    fn = nuf_pack_t(ti, NUF_V, 42, 0, 0, 0xABCDEF0123456789ull, in, n, f, sizeof f, 0, 10);
    CHECK(fn == NUF_HEAD + NUF_CK + n + NUF_SEAL && open_any(&K1, tr, f, fn, &v, pt) == NUFV_OK && v.kind == NUF_V && v.cookie == 0xABCDEF0123456789ull &&
          v.ninner == n && !memcmp(v.inner, in, (size_t)n));
    // H: the release (plain text: read before any key), its checks
    uint8_t noise[NUF_H_NOISE];
    rand_bytes(noise, (int)sizeof noise);
    fn = nuf_pack_h(&K1, 7, "0.3.0-alpha", 5, noise, f, sizeof f);
    CHECK(open_any(&K1, NULL, f, fn, &v, pt) == NUFV_OK && v.kind == NUF_H && !strcmp(v.rel, "0.3.0-alpha") && v.cookie == 5 && v.nnoise == NUF_H_NOISE &&
          !memcmp(v.noise, noise, NUF_H_NOISE) && v.npro == NUF_HEAD + 1 + 11);
    CHECK(open_any(&K2, NULL, f, fn, &v, pt) == NUFV_BAD_TAG);
    bad = 0;
    for (int i = 0; i < fn; i++) {
        f[i] ^= 0x01;
        if (open_any(&K1, NULL, f, fn, &v, pt) == NUFV_OK) bad++;
        f[i] ^= 0x01;
    }
    CHECK(bad == 0);  // (the cookie too: signed)
    fn = nuf_pack_h(&K1, 7, "bad rel\"x", 0, noise, f, sizeof f);  // (not [A-Za-z0-9._+-]: no release sent)
    CHECK(open_any(&K1, NULL, f, fn, &v, pt) == NUFV_OK && v.rel[0] == 0);
    fn = nuf_pack_h(&K1, 7, "0123456789012345678901234567890123456789", 0, noise, f, sizeof f);  // (40: cut to 32)
    CHECK(fn == NUF_H_MAX && open_any(&K1, NULL, f, fn, &v, pt) == NUFV_OK && strlen(v.rel) == NUF_REL_MAX);
    // another NET_UDP_VERSION: its H release is still read (A4: "your friend runs X"), also without the key
    fn = nuf_pack_h(&K1, 7, "0.4.0-alpha", 0, noise, f, sizeof f);
    f[2] = NET_UDP_VERSION + 1;
    CHECK(nuf_peek(f, fn, &v) == NUFV_OTHER_VER && v.ver == NET_UDP_VERSION + 1 && !strcmp(v.rel, "0.4.0-alpha"));
    f[2] = NET_UDP_VERSION - 1;
    CHECK(nuf_peek(f, fn, &v) == NUFV_OTHER_VER && !strcmp(v.rel, "0.4.0-alpha"));  // (15's H has the same release layout)
    // Y, C
    uint8_t yn[NUF_Y_NOISE];
    rand_bytes(yn, (int)sizeof yn);
    fn = nuf_pack_y(&K1, 7, yn, f, sizeof f);
    CHECK(fn == NUF_Y_LEN && open_any(&K1, NULL, f, fn, &v, pt) == NUFV_OK && v.kind == NUF_Y && v.sess == 7 && !memcmp(v.noise, yn, NUF_Y_NOISE));
    CHECK(open_any(&K2, NULL, f, fn, &v, pt) == NUFV_BAD_TAG && open_any(&K1, NULL, f, fn - 1, &v, pt) == NUFV_BAD);
    fn = nuf_pack_c(&K1, 7, 0x0102030405060708ull, NUFC_NOKEY, f, sizeof f);
    CHECK(fn == NUF_C_LEN && open_any(&K1, NULL, f, fn, &v, pt) == NUFV_OK && v.kind == NUF_C && v.cookie == 0x0102030405060708ull && v.why == NUFC_NOKEY);
    CHECK(open_any(&K2, NULL, f, fn, &v, pt) == NUFV_BAD_TAG);
    NetKey none = {0};
    CHECK(nuf_pack_c(&none, 7, 1, 0, f, sizeof f) == -1 && nuf_pack_y(&none, 7, yn, f, sizeof f) == -1 && nuf_pack_h(&none, 7, "", 0, noise, f, sizeof f) == -1);
    // an old raw packet (0.2.4 and older), and junk
    int hn = mk_inner(in, NET_HELLO, 5, 1, 10);
    CHECK(nuf_peek(in, hn, &v) == NUFV_OLD_SN);
    uint8_t junk[20] = "GET / HTTP/1.1";
    CHECK(nuf_peek(junk, 14, &v) == NUFV_NOT_OURS && nuf_peek(junk, 1, &v) == NUFV_BAD);
    // sizes
    CHECK(nuf_pack_t(ti, NUF_U, 1, 0, 0, 0, in, NET_PKT_MAX + 1, f, sizeof f, 0, 1) == -1);
    CHECK(nuf_pack_t(ti, NUF_V, 1, 0, 0, 1, in, NET_PKT_MAX, f, sizeof f, 0, 1) == NUF_MAX);
    CHECK(nuf_pack_t(ti, NUF_U, 1, 0, 0, 0, in, n, f, NUF_HEAD + n + NUF_SEAL - 1, 0, 1) == -1);
    CHECK(nuf_pack_t(ti, 'Z', 1, 0, 0, 0, in, n, f, sizeof f, 0, 1) == -1 && nuf_pack_t(ti, NUF_A, 1, 0, 0, 0, in, n, f, sizeof f, 0, 1) == -1);
    // an empty U (nothing inside) is never OK, nor a short R / V / a long A
    fn = nuf_seal_t(ti, NUF_U, 1, NULL, 0, f, sizeof f, 0, 1);
    CHECK(fn > 0 && open_any(&K1, tr, f, fn, &v, pt) == NUFV_BAD);
    fn = nuf_seal_t(ti, NUF_R, 1, in, 3, f, sizeof f, 0, 1);
    CHECK(fn > 0 && open_any(&K1, tr, f, fn, &v, pt) == NUFV_BAD);
    fn = nuf_seal_t(ti, NUF_V, 1, in, 8, f, sizeof f, 0, 1);
    CHECK(fn > 0 && open_any(&K1, tr, f, fn, &v, pt) == NUFV_BAD);
    fn = nuf_seal_t(ti, NUF_A, 1, in, NUF_A_BODY + 1, f, sizeof f, 0, 1);
    CHECK(fn > 0 && open_any(&K1, tr, f, fn, &v, pt) == NUFV_BAD);
}

// (s292 mpsec L2 + L3; s292 crypt) the replay window of one key
static void test_replay(void) {
    NRep w;
    nrep_reset(&w, 7);
    CHECK(w.sess == 7 && nrep_take(&w, 1) == NREP_OK && nrep_take(&w, 1) == NREP_DUP);
    CHECK(nrep_take(&w, 3) == NREP_OK && nrep_take(&w, 2) == NREP_OK);  // (reordered: taken, once)
    CHECK(nrep_take(&w, 2) == NREP_DUP && nrep_take(&w, 200) == NREP_OK);
    CHECK(nrep_take(&w, 136) == NREP_OLD);  // (64 behind)
    CHECK(nrep_peek(&w, 137) == NREP_OK && nrep_peek(&w, 137) == NREP_OK);  // (a peek moves nothing)
    CHECK(nrep_take(&w, 137) == NREP_OK && nrep_take(&w, 137) == NREP_DUP);  // (63 behind, not seen)
    CHECK(nrep_take(&w, 0) == NREP_ZERO);
    CHECK(nrep_take(&w, 100000) == NREP_OK && nrep_take(&w, 99999) == NREP_OK);  // (a far jump, then one behind it)
    // 64 frames in reverse order: each taken once; then a second pass: all seen
    nrep_reset(&w, 300);
    CHECK(nrep_take(&w, 1) == NREP_OK);
    int took = 0, dup = 0;
    for (uint32_t c = 65; c >= 2; c--) took += nrep_take(&w, c) == NREP_OK;
    for (uint32_t c = 2; c <= 65; c++) dup += nrep_take(&w, c) == NREP_DUP;
    CHECK(took == 64 && dup == 64);
    // (s292 mpsec2, review L4b) a counter more than NREP_JUMP ahead is refused and moves nothing; a real jump up to it is taken
    CHECK(nrep_take(&w, 0xFFFFFFFFu) == NREP_FAR && nrep_take(&w, 66) == NREP_OK);
    CHECK(nrep_take(&w, 66 + NREP_JUMP + 1) == NREP_FAR && nrep_take(&w, 66 + NREP_JUMP) == NREP_OK);
    // a random order of 0..4999 (+ copies): every counter taken exactly once while it is in the window
    nrep_reset(&w, 1);
    static uint8_t seen[5001];
    memset(seen, 0, sizeof seen);
    int twice = 0;
    for (int it = 0; it < 20000; it++) {
        uint32_t c = 1 + (uint32_t)rndn(5000);
        if (nrep_take(&w, c) == NREP_OK) twice += seen[c]++ != 0;
    }
    CHECK(twice == 0);
}

// ============================== 3. fuzz: frames + net_unpack_ex + the story / rtime readers ==============================
static void fuzz_unpack(const uint8_t *b, int n, int *ok) {
    int type = 0, npa = 0;
    uint8_t player = 0;
    uint16_t seq = 0;
    static NetSnap snap;
    char name[NET_NAME_MAX + 1];
    NetAddr pa[NET_HELLO_PEERS];
    if (net_unpack_ex(b, n, &type, &player, &seq, &snap, name, pa, &npa)) {
        (*ok)++;
        if (type == NET_STORY) {
            static NetStoryMsg m;
            uint8_t pl; uint16_t sq;
            CHECK(net_unpack_story(b, n, &pl, &sq, &m));
            CHECK(m.vlen <= NET_STORY_VAL_MAX && strlen(m.key) <= NET_STORY_KEY_MAX);
        } else if (type == NET_RTIME) {
            uint8_t pl, tg; int op; double t0, room;
            net_unpack_rtime(b, n, &pl, &op, &tg, &t0, &room);  // (may refuse a NaN; must not read past n)
        }
    }
}
static void test_fuzz(void) {
    static uint8_t b[NUF_MAX + 64], f[NUF_MAX], pt[NUF_MAX + 64];
    uint8_t key[32];
    rand_bytes(key, 32);
    int ok = 0, open_ok = 0;
    NufView v;
    // random bytes, also with a good head of every kind
    for (int it = 0; it < 200000; it++) {
        int n = rndn((int)sizeof b);
        for (int i = 0; i < n; i++) b[i] = (uint8_t)rnd();
        if (it & 1 && n >= 7) b[0] = 'S', b[1] = 'N', b[2] = NET_VERSION, b[3] = (uint8_t)(1 + rndn(22));
        if (it % 3 == 0 && n >= 4) b[0] = 'K', b[1] = 'R', b[2] = NET_UDP_VERSION, b[3] = "URAHCYV"[rndn(7)];
        if (it % 5 == 0) n = (int[]){NUF_Y_LEN, NUF_C_LEN, NUF_A_LEN, NUF_H_MAX}[rndn(4)];
        if (open_any(&K1, key, b, n, &v, pt) == NUFV_OK) open_ok++;
        fuzz_unpack(b, n, &ok);
    }
    CHECK(open_ok == 0);  // (a 128-bit MAC / Poly1305 tag is never guessed)
    // good STORY / RTIME packets, then mutated
    static NetStoryMsg m;
    for (int it = 0; it < 60000; it++) {
        int n;
        memset(&m, 0, sizeof m);
        int kind = rndn(6);
        if (kind < 4) {
            m.op = (uint8_t)(1 + (kind == 3 && rndn(2) ? NST_MEMBER - 1 : kind));
            int kl = 1 + rndn(NET_STORY_KEY_MAX);
            for (int i = 0; i < kl; i++) m.key[i] = (char)(0x21 + rndn(0x5e));
            m.vlen = (uint16_t)rndn(NET_STORY_VAL_MAX + 1), m.count = (uint16_t)rnd();
            for (int i = 0; i < m.vlen; i++) m.v[i] = (uint8_t)rnd();
            n = net_pack_story(9, (uint16_t)it, &m, b, NET_PKT_MAX);
            CHECK(n > 0);
            if (n > 0 && !(it % 7)) {  // (round trip)
                static NetStoryMsg r;
                uint8_t pl; uint16_t sq;
                CHECK(net_unpack_story(b, n, &pl, &sq, &r) && r.op == m.op && pl == 9 && sq == (uint16_t)it);
                if (m.op == NST_SET) CHECK(!strcmp(r.key, m.key) && r.vlen == m.vlen && !memcmp(r.v, m.v, m.vlen));
                if (m.op == NST_CLEAR) CHECK(!strcmp(r.key, m.key));
                if (m.op == NST_BEGIN || m.op == NST_END || m.op == NST_MEMBER) CHECK(r.count == m.count);
            }
        } else {
            int op = kind == 4 ? (rndn(2) ? NRT_ASK : NRT_ASK_SYNC) : NRT_ANS;
            n = net_pack_rtime(3, (uint16_t)it, op, 4, rnd() * 1.5, rnd() * 3.25, b, NET_PKT_MAX);
            CHECK(n == (op == NRT_ANS ? NET_RTIME_ANS_LEN : NET_RTIME_ASK_LEN));
        }
        if (n <= 0) continue;
        int muts = rndn(4);
        for (int j = 0; j < muts; j++) {
            int w = rndn(4);
            if (w == 0) b[rndn(n)] ^= (uint8_t)(1 << rndn(8));
            else if (w == 1 && n > NET_HDR) n -= 1 + rndn(n - NET_HDR);
            else if (w == 2 && n < NET_PKT_MAX) b[n++] = (uint8_t)rnd();
            else b[NET_HDR + rndn(n - NET_HDR > 0 ? n - NET_HDR : 1)] = (uint8_t)rnd();
        }
        fuzz_unpack(b, n, &ok);
    }
    // mutated good frames of every kind: never OK
    uint8_t in[NET_PKT_MAX], noise[NUF_H_NOISE];
    if (!K1.set) nkey_derive(&K1, "room one");  // (as test_frames: RT_ONLY=test_fuzz runs this alone)
    int bad_ok = 0, good_ok = 0;
    for (int it = 0; it < 30000; it++) {
        int n = mk_inner(in, 1 + rndn(20), 5, (uint16_t)it, rndn(200)), fn = -1, k = rndn(7);
        rand_bytes(noise, (int)sizeof noise);
        if (k < 3) fn = nuf_pack_t(key, "URV"[k], rnd(), (uint16_t)rnd(), (uint16_t)rnd(), ((uint64_t)rnd() << 32) | rnd(), in, n, f, sizeof f, rnd(), rnd() | 1);
        else if (k == 3) fn = nuf_pack_ack_t(key, rnd(), (uint16_t)rnd(), rnd(), rnd(), f, sizeof f, rnd(), rnd() | 1);
        else if (k == 4) fn = nuf_pack_h(&K1, rnd(), "rel", rnd(), noise, f, sizeof f);
        else if (k == 5) fn = nuf_pack_y(&K1, rnd(), noise, f, sizeof f);
        else fn = nuf_pack_c(&K1, rnd(), rnd(), rndn(2), f, sizeof f);
        if (fn <= 0) continue;
        good_ok += open_any(&K1, key, f, fn, &v, pt) == NUFV_OK;
        int pos = rndn(fn);
        f[pos] ^= (uint8_t)(1 + rndn(255));
        if (open_any(&K1, key, f, fn, &v, pt) == NUFV_OK) bad_ok++;
    }
    CHECK(bad_ok == 0 && good_ok > 29000);
    printf("  fuzz: %d packets taken by net_unpack_ex (no crash; the ubsan build traps on a bad read)\n", ok);
}

// ============================== 4. the reliable windows ==============================
// a lossy link between two NRel (A sends, B receives): frames as (seq, base, payload), acks back
typedef struct { uint16_t seq, base; uint32_t sess; int n; uint8_t b[16]; uint64_t at; } LFrame;
typedef struct { uint16_t ack; uint64_t sack; uint32_t for_sess; uint64_t at; } LAck;
static LFrame g_lf[8192]; static int g_nlf;
static LAck g_la[8192]; static int g_nla;
static int g_loss, g_dup, g_jit;  // percent, percent, ms
static void lf_put(const NRel *a, uint16_t s, uint64_t now) {
    const NRelTx *t = nrel_tx_at(a, s);
    int copies = rndn(100) < g_loss ? 0 : rndn(100) < g_dup ? 2 : 1;
    for (int c = 0; c < copies && g_nlf < 8192; c++) {
        LFrame *f = &g_lf[g_nlf++];
        f->seq = s, f->base = a->tx_base, f->sess = a->tx_sess, f->n = t->len > 16 ? 16 : t->len;
        memcpy(f->b, t->b, (size_t)f->n);
        f->at = now + 5 + (g_jit ? (uint64_t)rndn(g_jit) : 0);
    }
}
static void la_put(const NRel *b, uint64_t now) {
    if (rndn(100) < g_loss || g_nla >= 8192) return;
    LAck *a = &g_la[g_nla++];
    nrel_ack_fields(b, &a->ack, &a->sack);
    a->for_sess = b->rx_sess, a->at = now + 5 + (g_jit ? (uint64_t)rndn(g_jit) : 0);
}
static NRel RA, RB;
// one 10 ms step: A's new packets (want of them), resends, B takes + pops, acks; delivered payload seqs into got[]
static int g_got[20000], g_ngot;
static void link_step(uint64_t now, int *next_payload, int total, bool drop_seq7) {
    uint8_t p[16];
    while (*next_payload < total) {
        int v = *next_payload;
        memset(p, 0, sizeof p);
        memcpy(p, &v, sizeof v);
        int s = nrel_tx_push(&RA, p, 16, now);
        if (s < 0) break;
        (*next_payload)++;
        if (!(drop_seq7 && v == 7)) lf_put(&RA, (uint16_t)s, now);
        if (rndn(3) == 0) break;  // (a few a step)
    }
    int cur = 0, gave = 0, s;
    while ((s = nrel_tx_due(&RA, now, &cur, &gave)) >= 0) {
        int v;
        memcpy(&v, nrel_tx_at(&RA, (uint16_t)s)->b, sizeof v);
        if (!(drop_seq7 && v == 7)) lf_put(&RA, (uint16_t)s, now);
    }
    // deliver frames due now, in a shuffled order (reordering)
    for (int i = 0; i < g_nlf; i++) {
        int j = i + rndn(g_nlf - i);
        LFrame t = g_lf[i]; g_lf[i] = g_lf[j]; g_lf[j] = t;
    }
    int keep = 0;
    for (int i = 0; i < g_nlf; i++) {
        if (g_lf[i].at > now) { g_lf[keep++] = g_lf[i]; continue; }
        nrel_rx_take(&RB, g_lf[i].sess, g_lf[i].seq, g_lf[i].base, g_lf[i].b, g_lf[i].n);
    }
    g_nlf = keep;
    uint8_t out[NET_PKT_MAX];
    int n;
    while ((n = nrel_rx_pop(&RB, out, sizeof out)) > 0) {
        int v;
        memcpy(&v, out, sizeof v);
        if (g_ngot < 20000) g_got[g_ngot++] = v;
    }
    if (RB.ack_due) la_put(&RB, now), RB.ack_due = false;
    keep = 0;
    for (int i = 0; i < g_nla; i++) {
        if (g_la[i].at > now) { g_la[keep++] = g_la[i]; continue; }
        nrel_tx_ack(&RA, g_la[i].for_sess, g_la[i].ack, g_la[i].sack);
    }
    g_nla = keep;
}
static bool got_in_order(int total, int skip) {
    int want = 0;
    for (int i = 0; i < g_ngot; i++) {
        if (want == skip) want++;
        if (g_got[i] != want) return false;
        want++;
    }
    if (want == skip) want++;
    return want == total;
}
static void rel_run(int loss, int dup, int jit, int total, uint16_t start_seq, bool drop7, uint64_t ms) {
    nrel_reset(&RA, 0x11112222u), nrel_reset(&RB, 0);
    RA.tx_next = RA.tx_base = start_seq;
    g_nlf = g_nla = g_ngot = 0, g_loss = loss, g_dup = dup, g_jit = jit;
    int next = 0;
    for (uint64_t now = 1000; now < 1000 + ms; now += 10) link_step(now, &next, total, drop7);
}
static void test_rel(void) {
    // a clean link: everything, in order, once
    rel_run(0, 0, 0, 2000, 0, false, 60000);
    CHECK(got_in_order(2000, -1) && RA.st.gaveup == 0 && nrel_inflight(&RA) == 0);
    // 30 % loss each way, 10 % doubled, up to 80 ms jitter (= reordering), over the u16 wrap
    rel_run(30, 10, 80, 3000, 65000, false, 120000);
    CHECK(got_in_order(3000, -1));
    CHECK(RA.st.resent > 0 && RB.st.rx_dup > 0 && RA.st.gaveup == 0 && nrel_inflight(&RA) == 0);
    printf("  rel 30%% loss: resent %u, dups %u, old %u, ahead %u, delivered %u\n", RA.st.resent, RB.st.rx_dup, RB.st.rx_old, RB.st.rx_ahead, RB.st.delivered);
    // payload 7 never arrives: given up after 10 s, the rest goes on (in order, 7 skipped once)
    rel_run(10, 5, 40, 400, 100, true, 60000);
    CHECK(got_in_order(400, 7) && RA.st.gaveup == 1 && RB.st.rx_skip == 1);
    // the window: 256 unacked, the 257th refused (counted), an ack makes room
    nrel_reset(&RA, 5);
    uint8_t p[4] = {1, 2, 3, 4};
    for (int i = 0; i < NREL_WIN; i++) CHECK(nrel_tx_push(&RA, p, 4, 100) == i);
    CHECK(nrel_tx_push(&RA, p, 4, 100) == -1 && RA.st.full == 1);
    CHECK(nrel_tx_push(&RA, p, 0, 100) == -2 && nrel_tx_push(&RA, p, NET_PKT_MAX + 1, 100) == -2);
    nrel_tx_ack(&RA, 4, 10, 0);  // (a stale session: ignored)
    CHECK(RA.st.ack_stale == 1 && nrel_inflight(&RA) == NREL_WIN);
    nrel_tx_ack(&RA, 5, 10, 0x5);  // (0..9 here, and 11, 13)
    CHECK(nrel_inflight(&RA) == NREL_WIN - 10 && RA.st.acked == 12 && RA.tx_base == 10);
    CHECK(nrel_tx_push(&RA, p, 4, 100) == NREL_WIN);
    nrel_tx_ack(&RA, 5, 2000, 0);  // (past what we sent: nonsense, ignored)
    CHECK(RA.tx_base == 10);
    // the resend pass: nothing due before 200 ms, then each once; give-up at 10 s
    int cur = 0, gave = 0, c = 0;
    while (nrel_tx_due(&RA, 299, &cur, &gave) >= 0) c++;
    CHECK(c == 0);
    cur = 0;
    while (nrel_tx_due(&RA, 300, &cur, &gave) >= 0) c++;
    CHECK(c == NREL_WIN + 1 - 12 && gave == 0);
    cur = 0, c = 0;
    while (nrel_tx_due(&RA, 350, &cur, &gave) >= 0) c++;
    CHECK(c == 0);
    cur = 0;
    while (nrel_tx_due(&RA, 100 + NREL_GIVEUP_MS, &cur, &gave) >= 0) {}
    CHECK(gave == NREL_WIN + 1 - 12 && nrel_inflight(&RA) == 0);
    // receiver: a new sender session starts over at its base; old / dup / ahead
    nrel_reset(&RB, 0);
    uint8_t out[NET_PKT_MAX];
    CHECK(nrel_rx_take(&RB, 77, 10, 10, p, 4) == NRX_NEW && nrel_rx_pop(&RB, out, sizeof out) == 4);
    CHECK(nrel_rx_take(&RB, 77, 10, 10, p, 4) == NRX_OLD);
    CHECK(nrel_rx_take(&RB, 77, 12, 10, p, 4) == NRX_NEW && nrel_rx_take(&RB, 77, 12, 10, p, 4) == NRX_DUP);
    CHECK(nrel_rx_pop(&RB, out, sizeof out) == 0);  // (11 missing)
    uint16_t ack; uint64_t sack;
    nrel_ack_fields(&RB, &ack, &sack);
    CHECK(ack == 11 && sack == 1);  // (12 = ack + 1 + 0)
    CHECK(nrel_rx_take(&RB, 77, (uint16_t)(11 + NREL_WIN), 10, p, 4) == NRX_AHEAD);
    CHECK(nrel_rx_take(&RB, 77, 11, 10, p, 4) == NRX_NEW && nrel_rx_pop(&RB, out, sizeof out) == 4 && nrel_rx_pop(&RB, out, sizeof out) == 4);
    CHECK(nrel_rx_take(&RB, 78, 500, 500, p, 4) == NRX_NEW && RB.st.rx_reset == 1);  // (he restarted: a new session)
    CHECK(nrel_rx_pop(&RB, out, sizeof out) == 4 && RB.rx_next == 501);
    // his base past a gap: skipped
    CHECK(nrel_rx_take(&RB, 78, 505, 503, p, 4) == NRX_NEW);
    CHECK(nrel_rx_pop(&RB, out, sizeof out) == 0);  // (501, 502 may still come)
    CHECK(nrel_rx_take(&RB, 78, 506, 505, p, 4) == NRX_NEW);
    CHECK(nrel_rx_pop(&RB, out, sizeof out) == 4 && nrel_rx_pop(&RB, out, sizeof out) == 4 && RB.st.rx_skip == 4 && RB.rx_next == 507);
}

// ============================== 5. the room's pure parts ==============================
static void test_room(void) {
    uint8_t ids[3] = {9, 4, 12};
    CHECK(nroom_leader(7, ids, 3) == 4 && nroom_leader(2, ids, 3) == 2 && nroom_leader(7, ids, 0) == 7);
    static NRoomStory s;
    memset(&s, 0, sizeof s);
    char k[64]; uint8_t v[512]; int len = 0, del = 0;
    CHECK(nst_set(&s, "clock", "abc", 3, true) == 1 && nst_count(&s) == 1);
    CHECK(nst_set(&s, "clock", "abc", 3, true) == 1 && s.nev == 1);  // (the same value: no 2nd event)
    CHECK(nst_set(&s, "clock", "abd", 3, true) == 1 && s.nev == 1);  // (a key changed twice before the drain: one event)
    CHECK(nst_next(&s, k, sizeof k, v, sizeof v, &len, &del) == 1 && !strcmp(k, "clock") && len == 3 && !memcmp(v, "abd", 3) && !del);
    CHECK(nst_next(&s, k, sizeof k, v, sizeof v, &len, &del) == 0);
    CHECK(nst_set(&s, "bad key", "x", 1, true) == 0 && nst_set(&s, "", "x", 1, true) == 0 && nst_set(&s, "k", v, 513, true) == 0);
    CHECK(nst_get(&s, "clock", v, sizeof v) == 3 && nst_get(&s, "nope", v, sizeof v) == -1 && nst_get(&s, "clock", v, 2) == -1);
    CHECK(nst_set(&s, "loot.1", "a", 1, false) && nst_set(&s, "loot.2", "b", 1, false) && s.nev == 0);  // (our own: no events)
    CHECK(nst_clear(&s, "loot.", true) == 1 && nst_count(&s) == 1 && s.nev == 2);
    CHECK(nst_next(&s, k, sizeof k, v, sizeof v, &len, &del) == 1 && del == 1 && !strncmp(k, "loot.", 5));
    nst_next(&s, k, sizeof k, v, sizeof v, &len, &del);
    // a whole copy: BEGIN, keys, END: keys he does not have go
    nst_set(&s, "mine", "1", 1, false);
    nst_sync_begin(&s);
    nst_set(&s, "clock", "abd", 3, true);  // (same value: no event, but kept)
    nst_set(&s, "his", "2", 1, true);
    CHECK(nst_sync_end(&s) == 1 && nst_find(&s, "mine") < 0 && nst_find(&s, "clock") >= 0 && nst_find(&s, "his") >= 0);
    int evs = 0, dels = 0;
    while (nst_next(&s, k, sizeof k, v, sizeof v, &len, &del)) evs++, dels += del;
    CHECK(evs == 2 && dels == 1);
    // full table / full event queue
    memset(&s, 0, sizeof s);
    for (int i = 0; i < NROOM_KEYS; i++) { snprintf(k, sizeof k, "k%d", i); CHECK(nst_set(&s, k, "v", 1, true) == 1); }
    CHECK(nst_set(&s, "one.more", "v", 1, true) == 0 && s.nev == NROOM_EVQ && s.lost == 0);
    memset(&s, 0, sizeof s);
    for (int i = 0; i < NROOM_KEYS; i++) { snprintf(k, sizeof k, "k%d", i); nst_set(&s, k, "v", 1, false); }
    nst_clear(&s, "k", true);  // (64 deletions waiting)
    for (int i = 0; i < 5; i++) { snprintf(k, sizeof k, "n%d", i); nst_set(&s, k, "v", 1, true); }
    CHECK(s.nev == NROOM_EVQ && s.lost == 5);
    // room time: the shortest round trip wins; a late / negative one is not taken
    NRoomTime t;
    memset(&t, 0, sizeof t);
    CHECK(nrt_answer(&t, 1000, 50000, 1100));  // rtt 100: room 50050 at 1100 -> off 48950
    CHECK(t.have && fabs(t.off - 48950) < 1e-9);
    CHECK(nrt_answer(&t, 2000, 51000, 2020));  // rtt 20 -> off 48990 (better)
    CHECK(fabs(t.off - 48990) < 1e-9);
    CHECK(nrt_answer(&t, 3000, 52000, 3300) && fabs(t.off - 48990) < 1e-9);  // (rtt 300: worse, kept the 20)
    CHECK(!nrt_answer(&t, 3000, 52000, 2999) && !nrt_answer(&t, 3000, 52000, 6000) && !nrt_answer(&t, 0, NAN, 10));
    CHECK(fabs(nrt_room(&t, 10000) - 58990) < 1e-9);
    nrt_reset_samples(&t);
    CHECK(!t.have && fabs(t.off - 48990) < 1e-9);  // (the offset stays: a new leader's time goes on from it)
    // the wire: sizes refused
    uint8_t b[NET_PKT_MAX];
    static NetStoryMsg m;
    memset(&m, 0, sizeof m);
    m.op = NST_SET, snprintf(m.key, sizeof m.key, "clock"), m.vlen = 27;
    int n = net_pack_story(4, 1, &m, b, sizeof b);
    int type; uint8_t pl; uint16_t sq;
    CHECK(n == NET_HDR + 2 + 5 + 2 + 27 && net_unpack(b, n, &type, &pl, &sq, NULL, NULL) && type == NET_STORY);
    CHECK(!net_unpack(b, n - 1, &type, &pl, &sq, NULL, NULL) && !net_unpack(b, n + 0 > 0 ? n - 2 : 0, &type, &pl, &sq, NULL, NULL));
    m.vlen = NET_STORY_VAL_MAX + 1;
    CHECK(net_pack_story(4, 1, &m, b, sizeof b) == -1);
    m.vlen = 1, snprintf(m.key, sizeof m.key, "two words");
    CHECK(net_pack_story(4, 1, &m, b, sizeof b) == -1);
    m.op = 9, snprintf(m.key, sizeof m.key, "k");
    CHECK(net_pack_story(4, 1, &m, b, sizeof b) == -1);
    double t0, room; int op; uint8_t tg;
    n = net_pack_rtime(4, 2, NRT_ANS, 7, 1234.5, 99999.25, b, sizeof b);
    CHECK(n == NET_RTIME_ANS_LEN && net_unpack_rtime(b, n, &pl, &op, &tg, &t0, &room) && op == NRT_ANS && tg == 7 && t0 == 1234.5 && room == 99999.25);
    CHECK(!net_unpack_rtime(b, n - 1, &pl, &op, &tg, &t0, &room));
    n = net_pack_rtime(4, 2, NRT_ASK_SYNC, 7, 10, 0, b, sizeof b);
    CHECK(n == NET_RTIME_ASK_LEN && net_unpack_rtime(b, n, &pl, &op, &tg, &t0, &room) && op == NRT_ASK_SYNC);
    n = net_pack_rtime(4, 2, NRT_ANS, 7, INFINITY, 1, b, sizeof b);
    CHECK(n > 0 && !net_unpack_rtime(b, n, &pl, &op, &tg, &t0, &room));
    CHECK(net_pack_rtime(4, 2, 9, 7, 1, 1, b, sizeof b) == -1);
}

// ============================== 6. the glue, as simulated copies ==============================
// sora_net_udp.h's needs (sora_net.h's NET + helpers), faked
static char g_log[1 << 20];
static int g_cur;  // the copy that runs now
#define NCOPY 4
typedef struct {
    bool on; uint32_t ip; uint16_t port; uint8_t id; char name[16];
    unsigned char *net, *nu;  // its NET / NU while another copy runs
    char log[1 << 16]; char hud[2048]; int nhud;
    uint64_t next_hello, deaf_until; uint16_t seq, evseq;
    int pins[NCOPY]; int npins;
    int got[NCOPY][2048]; int ngot[NCOPY]; uint32_t ev_dupes, ev_order;  // events from copy j, in arrival order
    int nsend; int sent_to[NCOPY];
    char drained[64][64]; int ndrained;
    uint32_t strangers;
    uint32_t id_refused;  // (s293 mpsec5) packets nudp_id_claim refused (another copy's static key)
} Copy;
static Copy CP[NCOPY];
static void test_log(const char *f, ...) {
    va_list a;
    char line[1024];
    va_start(a, f);
    vsnprintf(line, sizeof line, f, a);
    va_end(a);
    size_t n = strlen(g_log);
    if (n + strlen(line) + 8 < sizeof g_log) snprintf(g_log + n, sizeof g_log - n, "[%d] %s", g_cur, line);
    char *l = CP[g_cur].log;
    n = strlen(l);
    if (n + strlen(line) + 1 < sizeof CP[0].log) memcpy(l + n, line, strlen(line) + 1);
}
#define LOG test_log
typedef struct { int copy; } NetSock;
static struct {
    bool on, melty;
    uint8_t me;
    NetSock sock;
    NetPeerSlot slot[NET_MAX_PEERS];
} NET;
static bool g_net_loop;
static const char *net_ip_txt(uint32_t ip, char t[16]) {
    snprintf(t, 16, "10.0.0.%u", ip & 0xff);
    return t;
}
static int net_slot_at(uint32_t ip, uint16_t port) {
    for (int k = 0; k < NET_MAX_PEERS; k++) if (NET.slot[k].used && NET.slot[k].ip == ip && NET.slot[k].port == port) return k;
    return -1;
}
// Melty's calls: never reached in these tests (NET.melty stays false); counted to prove it
static int g_melty_calls;
static double sora_melty_now_ms(void) { g_melty_calls++; return 0; }
static int sora_melty_story_ready(void) { g_melty_calls++; return 0; }
static int sora_melty_story_leader(void) { g_melty_calls++; return 0; }
static int sora_melty_story_set(const char *k, const void *v, int n) { g_melty_calls++; return 0; }
static int sora_melty_story_clear(const char *p) { g_melty_calls++; return 0; }
static int sora_melty_story_get(const char *k, void *b, int cap) { g_melty_calls++; return -1; }
static int sora_melty_connected(void) { g_melty_calls++; return 0; }

// the fake network
typedef struct { bool used; int from, to; uint32_t fip; uint16_t fport; int n; uint64_t at; uint32_t wseq; uint8_t b[NUF_MAX + 64]; } Dgram;
static uint32_t g_wseq, g_wtop, g_wdepth;  // (s292 mpsec2) copy0 -> copy1: send order; the latest one delivered; the deepest reorder seen (frames)
static Dgram g_q[4096];
static uint64_t g_now;
static int g_nloss, g_ndup, g_njit;  // percent, percent, ms
static bool g_cut[NCOPY][NCOPY];     // [from][to]: everything lost
static uint32_t g_wire_tx, g_wire_drop;
static int copy_at(uint32_t ip, uint16_t port) {
    for (int c = 0; c < NCOPY; c++) if (CP[c].on && CP[c].ip == ip && CP[c].port == port) return c;
    return -1;
}
static Dgram g_tap[512]; static int g_ntap; static bool g_tap_on;  // (s292 mpsec) a recording of copy0 -> copy1's frames
// (s292 mpsec3) the attacker of re-review N1 (no room key) for test_glue_attack: copy0 = X (the friend), copy1 = B (us). He sees
// every frame from / to copy0 (on X's Wi-Fi: before any loss on the way), gets datagrams at his own address AIP:APORT (not a
// copy) and can send datagrams with any source address. g_lag: extra ms on a path (his copies can come first).
#define AIP 0x0A0000AAu
#define APORT 4444
static Dgram g_arx[256]; static int g_narx;        // frames sent to his address (ring; g_narx = all so far)
static Dgram g_sn[1024]; static int g_nsn; static bool g_sn_on;  // what he sees (ring)
static int g_atk_nonc; static uint64_t g_atk_bytes;  // frames to him that are no C frame (a session frame: what N1 passed on); bytes to him
static bool g_relay_x;    // every copy0 -> copy1 frame also comes from his address
static bool g_relay_b;    // every frame to his address is passed on to copy0 with copy1's address as its source
static bool g_relay_xh, g_relay_bc; static int g_relay_late;  // (s292 mpsec4, the review's two/ harness) X's H frames only / B's C frames only; his copies this many ms after the direct ones
static int g_lag[NCOPY][NCOPY];
static void wire_raw(uint32_t fip, uint16_t fport, int to, const uint8_t *b, int n, int lag);
static void atk_got(const uint8_t *b, int n) {
    Dgram *d = &g_arx[g_narx++ & 255];
    d->n = n, memcpy(d->b, b, (size_t)n);
    g_atk_bytes += (uint64_t)n;
    if (n < 4 || b[3] != 'C') g_atk_nonc++;
}
static void wire_put(int from, int to, const uint8_t *b, int n) {
    if (g_tap_on && from == 0 && to == 1 && g_ntap < 512) g_tap[g_ntap].n = n, memcpy(g_tap[g_ntap++].b, b, (size_t)n);
    if (g_sn_on && (from == 0 || to == 0)) { Dgram *s = &g_sn[g_nsn++ & 1023]; s->from = from, s->to = to, s->n = n, memcpy(s->b, b, (size_t)n); }
    if ((g_relay_x || (g_relay_xh && n > 3 && b[3] == 'H')) && from == 0 && to == 1) wire_raw(AIP, APORT, 1, b, n, g_relay_late);
    int copies = rndn(100) < g_nloss ? 0 : rndn(100) < g_ndup ? 2 : 1;
    if (to < 0 || g_cut[from][to]) copies = 0;
    if (!copies) g_wire_drop++;
    for (int c = 0; c < copies; c++)
        for (int i = 0; i < 4096; i++)
            if (!g_q[i].used) {
                Dgram *d = &g_q[i];
                d->used = true, d->from = from, d->to = to, d->fip = CP[from].ip, d->fport = CP[from].port, d->n = n, d->wseq = from == 0 && to == 1 ? ++g_wseq : 0;
                d->at = g_now + 2 + (to >= 0 ? (uint64_t)g_lag[from][to] : 0) + (g_njit ? (uint64_t)rndn(g_njit) : 0);
                memcpy(d->b, b, (size_t)n);
                break;
            }
}
static void wire_raw(uint32_t fip, uint16_t fport, int to, const uint8_t *b, int n, int lag) {  // (any source address; never lost)
    for (int i = 0; i < 4096; i++)
        if (!g_q[i].used) {
            Dgram *d = &g_q[i];
            d->used = true, d->from = -1, d->to = to, d->fip = fip, d->fport = fport, d->n = n, d->wseq = 0, d->at = g_now + 2 + (uint64_t)lag;
            memcpy(d->b, b, (size_t)n);
            return;
        }
}
static int nsock_send(NetSock *s, uint32_t ip, uint16_t port, const uint8_t *b, int n) {
    g_wire_tx++;
    if (ip == AIP && port == APORT) {
        atk_got(b, n);
        if (g_relay_b || (g_relay_bc && n > 3 && b[3] == 'C')) wire_raw(CP[1].ip, CP[1].port, 0, b, n, g_relay_late);
    }
    wire_put(s->copy, copy_at(ip, port), b, n);
    return n;
}
static int nsock_recv(NetSock *s, uint8_t *b, int cap, uint32_t *ip, uint16_t *port) {
    int best = -1;
    for (int i = 0; i < 4096; i++)
        if (g_q[i].used && g_q[i].to == s->copy && g_q[i].at <= g_now && (best < 0 || g_q[i].at < g_q[best].at)) best = i;
    if (best < 0) return 0;
    Dgram *d = &g_q[best];
    d->used = false;
    if (d->from == 0 && d->to == 1) {
        if (d->wseq > g_wtop) g_wtop = d->wseq;
        else if (g_wtop - d->wseq > g_wdepth) g_wdepth = g_wtop - d->wseq;
    }
    if (d->n > cap) return 0;
    memcpy(b, d->b, (size_t)d->n);
    if (ip) *ip = d->fip;
    if (port) *port = d->fport;
    return d->n;
}
static int nsock_recv_ex(NetSock *s, uint8_t *b, int cap, uint32_t *ip, uint16_t *port) { return nsock_recv(s, b, cap, ip, port); }  // (s292 mpsec)
static void net_send_to(uint32_t ip, uint16_t port, const uint8_t *buf, int n);
static int net_alias_player(uint32_t ip, uint16_t port) { (void)ip, (void)port; return -2; }  // (s292 review M1: no 2nd addresses here)
static bool nudp_wanted(uint32_t ip, uint16_t port);
static uint8_t net_roll_free(uint8_t avoid) {  // (s293 mpsec6: sora_net.h's re-roll, simplified: an id no live slot here has)
    uint8_t id = avoid;
    for (int tries = 0; tries < 256; tries++) {
        id = (uint8_t)(id * 37u + 101u);
        bool clash = id == avoid;
        for (int k = 0; k < NET_MAX_PEERS; k++) clash = clash || (NET.slot[k].used && NET.slot[k].p.st != PEER_NONE && NET.slot[k].p.player == id);
        if (!clash) break;
    }
    return id;
}
#include "sora_net_udp.h"
// (s293 mpsec6) a slot goes: = sora_net.h net_slot_free (nudp_forget_slot keeps a NEW copy's key at its address; older trees: nudp_forget)
#ifdef NUDP_ID_FIXED
#define SIM_BIND(k, ip, port, pl) nudp_slot_bind(k, ip, port, pl)
#define SIM_FORGET_SLOT(k) nudp_forget_slot(k)
#else
#define SIM_BIND(k, ip, port, pl) nudp_slot_bind(k, ip, port)
#define SIM_FORGET_SLOT(k) nudp_forget(NET.slot[k].ip, NET.slot[k].port)
#endif
#ifndef NUDP_TX_SESS  // (s292 mpsec2: these tests also build on 1755e2e7's headers, where the session sat in the window)
#define NUDP_TX_SESS(e) ((e)->r.tx_sess)
#define NUDP_REL(e) (&(e)->r)
#define NUDP_HS NUDP_PEERS
#endif
static bool nudp_wanted(uint32_t ip, uint16_t port) {  // (s292 mpsec2: = sora_net.h's: a pin of the copy that runs)
    int to = copy_at(ip, port);
    for (int i = 0; to >= 0 && i < CP[g_cur].npins; i++) if (CP[g_cur].pins[i] == to) return true;
    return false;
}
static int nudp_pack_answer(uint8_t *b, int cap) { return net_pack_hello(NET.me, ++CP[g_cur].seq, CP[g_cur].name, b, cap); }  // (= sora_net.h's: no peer list)
static void net_send_to(uint32_t ip, uint16_t port, const uint8_t *buf, int n) {
    nudp_send(ip, port, buf, n);  // (= sora_net.h's on the UDP path)
}
static void hud_rec(const char *t) {
    Copy *c = &CP[g_cur];
    size_t n = strlen(c->hud);
    if (n + strlen(t) + 2 < sizeof c->hud) snprintf(c->hud + n, sizeof c->hud - n, "%s|", t);
    c->nhud++;
}

static void swap_in(int c) {
    g_cur = c;
    memcpy(&NET, CP[c].net, sizeof NET);
    memcpy(&NU, CP[c].nu, sizeof NU);
}
static void swap_out(int c) {
    memcpy(CP[c].net, &NET, sizeof NET);
    memcpy(CP[c].nu, &NU, sizeof NU);
}
static void sim_reset(void) {
    for (int c = 0; c < NCOPY; c++) {
        if (!CP[c].net) CP[c].net = calloc(1, sizeof NET), CP[c].nu = calloc(1, sizeof NU);
        unsigned char *a = CP[c].net, *b = CP[c].nu;
        memset(&CP[c], 0, sizeof CP[c]);
        CP[c].net = a, CP[c].nu = b;
        memset(a, 0, sizeof NET), memset(b, 0, sizeof NU);
    }
    memset(g_q, 0, sizeof g_q), memset(g_cut, 0, sizeof g_cut), memset(g_lag, 0, sizeof g_lag);
    g_narx = g_nsn = g_atk_nonc = 0, g_atk_bytes = 0, g_sn_on = g_relay_x = g_relay_b = false, g_relay_xh = g_relay_bc = false, g_relay_late = 0;
    g_nloss = g_ndup = g_njit = 0, g_wire_tx = g_wire_drop = 0, g_log[0] = 0, g_now = 100000;
    g_net_rel = 1, g_net_udproom = 1, g_net_rel_log = false, g_nudp_hud = hud_rec;
}
// copy c: player id, room key (NULL = none), release; pins = every other copy that is on
static void copy_up(int c, uint8_t id, const char *key, const char *rel) {
    CP[c].on = true, CP[c].ip = 0x0A000001u + (uint32_t)c, CP[c].port = 7790, CP[c].id = id;
    snprintf(CP[c].name, sizeof CP[c].name, "copy%d", c);
    swap_in(c);
    memset(NET.slot, 0, sizeof NET.slot);  // (a fresh game)
    NET.on = true, NET.melty = false, NET.me = id, NET.sock.copy = c;
    NU.key_read = true;
#ifdef NUDP_ID_RULES
    NU.sk_set = false;  // (s293 mpsec5: a (re)started copy = a new run = a new static key, as a new process makes one)
#endif
#ifdef NUDP_ID_FIXED
    // (s293 mpsec6: the leader is the member with the lowest static key; these tests want the lowest id to lead, so each new
    // static key is made until its public key's first byte is the copy's id: the same order, still a fresh key each run)
    for (int t = 0; t < 4096; t++) {
        NU.sk_set = false;
        nudp_static();
        if (NU.spub[0] == id) break;
    }
#endif
    nkey_derive(&NU.key, key);
    NU.release_read = true;
    snprintf(NU.release, sizeof NU.release, "%s", rel);
    nudp_session(true);
    nudp_on_log();
    swap_out(c);
}
static void pin(int c, int to) { CP[c].pins[CP[c].npins++] = to; }
#define T_EV NET_LOOT  // (a reliable type: Melty's split sends it as an event)
static void copy_send_ev(int c) {  // one numbered event to each live slot
    swap_in(c);
    for (int k = 0; k < NET_MAX_PEERS; k++) {
        NetPeerSlot *s = &NET.slot[k];
        if (!s->used || s->p.st != PEER_LIVE) continue;
        int to = copy_at(s->ip, s->port);
        uint8_t b[NET_PKT_MAX];
        int v = CP[c].sent_to[to]++;
        int n = mk_inner(b, T_EV, NET.me, ++CP[c].evseq, 0);
        memcpy(b + NET_HDR, &v, sizeof v), n += (int)sizeof v;
        if (nudp_send(s->ip, s->port, b, n) == n) CP[c].nsend++;
    }
    swap_out(c);
}
static void copy_tick(int c) {
    if (!CP[c].on) return;
    swap_in(c);
    Copy *me = &CP[c];
    uint8_t b[NET_PKT_MAX];
    uint32_t ip; uint16_t port;
    int n;
    for (int guard = 0; guard < 256 && (n = nudp_recv(b, (int)sizeof b, &ip, &port, g_now)) > 0; guard++) {
        if (n < NET_HDR || b[0] != 'S' || b[1] != 'N') continue;
#ifdef NUDP_ID_RULES
        if (!nudp_id_claim(ip, port, b[4], g_now)) { me->id_refused++; continue; }  // (s293 mpsec5: = sora_net.h net_recv_all)
#endif
        int type = b[3], k = netslot_find(NET.slot, NET_MAX_PEERS, ip, port, b[4]), from = copy_at(ip, port);  // (s292 mpsec4: = sora_net.h)
        if (k >= 0 && NET.slot[k].ip == ip && NET.slot[k].port != port) NET.slot[k].port = port;  // (= sora_net.h: "peer moved" on the same ip)
        if (k < 0) {  // (s292 mpsec4: = sora_net.h net_recv_all's 2nd-address rule: the same player id live in a slot is that slot)
            for (int j = 0; j < NET_MAX_PEERS && k < 0; j++)
                if (NET.slot[j].used && NET.slot[j].p.st == PEER_LIVE && NET.slot[j].p.player == b[4]) k = j;
#ifdef NUDP_SLOT_FOLLOW
            if (k >= 0 && !nudp_slot_follow(k, ip, port, g_now)) continue;  // (re-review R1: a silent slot follows his live address)
#endif
        }
        if (type == NET_BYE) {  // (s293 mpsec5: = sora_net.h: he left, his slot goes at once)
            if (k >= 0) SIM_FORGET_SLOT(k), memset(&NET.slot[k], 0, sizeof NET.slot[k]);
            continue;
        }
        if (type == NET_HELLO) {
            if (g_now < me->deaf_until) continue;
            if (k < 0) {
                for (int j = 0; j < NET_MAX_PEERS && k < 0; j++) if (!NET.slot[j].used) k = j;
                if (k < 0) continue;
                memset(&NET.slot[k], 0, sizeof NET.slot[k]);
                NET.slot[k].used = true, NET.slot[k].ip = ip, NET.slot[k].port = port, NET.slot[k].joined_ms = g_now;
                me->next_hello = g_now;  // (s292 mpsec3: = sora_net.h, a fresh slot: our HELLO round at once)
            }
#ifdef NUDP_ID_RULES
            SIM_BIND(k, ip, port, b[4]);  // (s293 mpsec5: = sora_net.h)
#endif
            NET.slot[k].p.player = b[4], NET.slot[k].p.st = PEER_LIVE, NET.slot[k].p.last_ms = g_now;
            snprintf(NET.slot[k].p.name, sizeof NET.slot[k].p.name, "copy%d", from);
            continue;
        }
        if (k < 0) { me->strangers++; continue; }  // (= sora_net.h: STORY / RTIME / LOOT from nobody we know: dropped)
#ifdef NUDP_ID_RULES
        SIM_BIND(k, ip, port, b[4]);
#endif
        NET.slot[k].p.last_ms = g_now;
        if (type == NET_STORY) nudp_story_recv(k, b, n);
        else if (type == NET_RTIME) nudp_rtime_recv(k, b, n, g_now);
        else if (type == T_EV && from >= 0) {
            int v;
            memcpy(&v, b + NET_HDR, sizeof v);
            if (me->ngot[from] && v <= me->got[from][me->ngot[from] - 1]) me->ev_dupes++;
            else if (v != (me->ngot[from] ? me->got[from][me->ngot[from] - 1] + 1 : 0)) me->ev_order++;
            if (me->ngot[from] < 2048) me->got[from][me->ngot[from]++] = v;
        }
    }
    // a slot quiet for 3 s goes (sora_net.h: BYE / 10 s; shorter here)
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used && g_now > NET.slot[k].p.last_ms + 3000) {
            SIM_FORGET_SLOT(k);
            memset(&NET.slot[k], 0, sizeof NET.slot[k]);
        }
    // the story drain (sora_net.h net_story_pump_udp)
    char key[NET_STORY_KEY_MAX + 1];
    uint8_t val[NET_STORY_VAL_MAX];
    int len, del;
    while (nst_next(&NU.story, key, (int)sizeof key, val, (int)sizeof val, &len, &del))
        if (me->ndrained < 64) snprintf(me->drained[me->ndrained++], 64, "%s%s=%.*s", del ? "-" : "", key, del ? 0 : len, (const char *)val);
    // HELLOs to the slots + the pins without one every 500 ms (s292 mpsec3: + the slots, = sora_net.h net_dests)
    if (g_now >= me->next_hello) {
        me->next_hello = g_now + 500;
        for (int k = 0; k < NET_MAX_PEERS; k++) {
            if (!NET.slot[k].used) continue;
            int hn = net_pack_hello(NET.me, ++me->seq, me->name, b, (int)sizeof b);
            net_send_to(NET.slot[k].ip, NET.slot[k].port, b, hn);
        }
        for (int i = 0; i < me->npins; i++) {
            int to = me->pins[i];
            if (net_slot_at(CP[to].ip, CP[to].port) >= 0) continue;
            int hn = net_pack_hello(NET.me, ++me->seq, me->name, b, (int)sizeof b);
            net_send_to(CP[to].ip, CP[to].port, b, hn);
        }
    }
    nudp_pump(g_now);
    swap_out(c);
}
static void copy_bye(int c) {  // (s293 mpsec5) copy c quits the normal way: a BYE to each slot (sora_net.h net_set_on(false))
    swap_in(c);
    uint8_t b[NET_PKT_MAX];
    for (int k = 0; k < NET_MAX_PEERS; k++)
        if (NET.slot[k].used) net_send_to(NET.slot[k].ip, NET.slot[k].port, b, net_pack_bye(NET.me, ++CP[c].seq, b, (int)sizeof b));
    swap_out(c);
}
static void sim_run(int ms) {
    for (int t = 0; t < ms; t += 16) {
        g_now += 16;
        for (int c = 0; c < NCOPY; c++) copy_tick(c);
    }
}
static int live_slots(int c) {
    int n = 0;
    NetPeerSlot *s = ((typeof(NET) *)CP[c].net)->slot;
    for (int k = 0; k < NET_MAX_PEERS; k++) n += s[k].used && s[k].p.st == PEER_LIVE;
    return n;
}
// run a call in copy c's context
#define RUNIN(c, expr) (swap_in(c), _rv = (expr), swap_out(c), _rv)
static long long _rv;
static bool drained_has(int c, const char *s) {
    for (int i = 0; i < CP[c].ndrained; i++) if (!strcmp(CP[c].drained[i], s)) return true;
    return false;
}

static void test_glue_pair(void) {
    sim_reset();
    copy_up(0, 5, "blue moon 7", "0.3.0-alpha");
    copy_up(1, 9, " blue moon 7\r\n", "0.3.0-alpha");
    pin(0, 1), pin(1, 0);
    CHECK(strstr(CP[0].log, "room key set: only copies") && !strstr(CP[0].log, "blue moon") && !strstr(CP[0].log, "(room "));  // (the passphrase is never logged; s292 mpsec L6: nor key bits)
    sim_run(2000);
    CHECK(RUNIN(0, nudp_story_leader()) == 0 && RUNIN(1, nudp_story_ready()) == 0);  // (nobody founded yet: nobody leads)
    sim_run(4000);
    CHECK(strstr(CP[0].log, "this copy founds the room"));
    CHECK(live_slots(0) == 1 && live_slots(1) == 1);
    CHECK(RUNIN(0, nudp_story_leader()) == 1 && RUNIN(1, nudp_story_leader()) == 0);  // (the lowest id leads: 5)
    CHECK(strstr(CP[0].log, "room: leader is us") && strstr(CP[1].log, "room: leader copy0 (player 5)"));
    CHECK(RUNIN(0, net_room_up()) && RUNIN(1, net_room_up()) && RUNIN(0, net_rel_path()) && RUNIN(0, nudp_room_with_friend()));
    CHECK(RUNIN(1, nudp_story_ready()) == 1);  // (the leader's copy (empty) + the room time came)
    CHECK(CP[0].nhud == 0 && CP[1].nhud == 0);  // (same release: nothing said)
    // the leader writes the clock; the guest gets it once
    CHECK(RUNIN(0, nroom_story_set("clock", "day 3 06:00", 11)) == 1);
    sim_run(500);
    CHECK(drained_has(1, "clock=day 3 06:00") && CP[0].ndrained == 0);  // (our own write: no event for us, as Melty)
    char v[64] = {0};
    CHECK(RUNIN(1, nroom_story_get("clock", v, sizeof v)) == 11 && !memcmp(v, "day 3 06:00", 11));
    // room time: the guest's clock is the leader's (+- the link's half round trip)
    double a = RUNIN(0, (long long)nroom_now_ms()), b = RUNIN(1, (long long)nroom_now_ms());
    CHECK(fabs(a - b) < 20);
    // events over a bad link: 25 % loss, 10 % doubled, 0-120 ms jitter: each once, in order
    g_nloss = 25, g_ndup = 10, g_njit = 120;
    for (int i = 0; i < 300; i++) { copy_send_ev(0); copy_send_ev(1); sim_run(16); }
    g_nloss = g_ndup = g_njit = 0;
    sim_run(3000);
    CHECK(CP[1].ngot[0] == 300 && CP[0].ngot[1] == 300 && CP[1].ev_dupes == 0 && CP[1].ev_order == 0 && CP[0].ev_dupes == 0 && CP[0].ev_order == 0);
    printf("  glue pair: %u frames on the wire, %u lost; copy1 got %d of copy0's 300 events (dupes %u, out of order %u)\n",
           g_wire_tx, g_wire_drop, CP[1].ngot[0], CP[1].ev_dupes, CP[1].ev_order);
    CHECK(g_melty_calls == 0);  // (a UDP room never asks Melty)
    // netrel 0: every packet once as before, the room features off
    swap_in(0);
    nudp_live_set("netrel", 0);
    CHECK(!net_rel_path() && !net_room_up() && !net_room_path() && nroom_story_leader() == 0 && nroom_story_set("x", "1", 1) == 0);
    nudp_live_set("netrel", 1);
    nudp_live_set("udproom", 0);
    CHECK(net_rel_path() && !net_room_up() && !net_room_path());
    nudp_live_set("udproom", 1);
    CHECK(net_room_up());
    swap_out(0);
    CHECK(g_melty_calls == 0);
}

static void test_glue_keys(void) {
    // a wrong key: dropped + counted, said once a minute (log) / once a minute (HUD); never a slot; nothing taken
    sim_reset();
    copy_up(0, 5, "blue moon 7 sky", "0.3.0-alpha");
    copy_up(1, 9, "blue moon 8", "0.3.0-alpha");
    pin(0, 1), pin(1, 0);
    sim_run(5000);
    CHECK(live_slots(0) == 0 && live_slots(1) == 0);
    swap_in(0);
    CHECK(NU.st.badtag >= 9 && NU.st.rx == 0);
    swap_out(0);
    CHECK(strstr(CP[0].hud, "Someone with a wrong room key tried to join") && CP[0].nhud == 1);
    const char *l1 = strstr(CP[0].log, "wrong room key tried to join");
    CHECK(l1 && !strstr(l1 + 1, "wrong room key tried to join"));
    sim_run(61000);
    CHECK(CP[0].nhud == 2);  // (a minute later: said again)
    // the right key from the live file: they meet
    swap_in(1);
    nudp_key_line("blue moon");  // (s293 mpsec5: 9 characters: refused, its wrong key "blue moon 8" stays)
    CHECK(NU.key.set && strstr(CP[1].log, "live room key refused: too short (9 characters, 12 or more needed)"));
    nudp_key_line("blue moon 7 sky");
    swap_out(1);
    CHECK(strstr(CP[1].log, "room key set by the live file") && !strstr(CP[1].log, "blue moon"));
    sim_run(2000);
    CHECK(live_slots(0) == 1 && live_slots(1) == 1);
    // no key: nothing sent, nothing taken, one line + one HUD line
    sim_reset();
    copy_up(0, 5, "blue moon 7", "0.3.0-alpha");
    copy_up(1, 9, NULL, "0.3.0-alpha");
    pin(0, 1), pin(1, 0);
    CHECK(strstr(CP[1].log, "NO ROOM KEY") && strstr(CP[1].hud, "No room key: multiplayer is off") && CP[1].nhud == 1);
    uint32_t tx0 = g_wire_tx;
    sim_run(3000);
    swap_in(1);
    CHECK(NU.st.nokey_tx > 0 && NU.st.nokey_rx > 0 && NU.st.tx == 0 && !nudp_room() && !net_rel_path() && !net_room_up());
    swap_out(1);
    CHECK(live_slots(0) == 0 && live_slots(1) == 0 && g_wire_tx - tx0 > 0);  // (copy0's HELLOs went; copy1 sent none)
    CHECK(strstr(CP[1].log, "this copy has no room key"));
    swap_in(0);
    CHECK(NU.st.rx == 0);
    swap_out(0);
}

static void test_glue_versions(void) {
    // another release, same UDP net: played, said once (log + HUD) on both sides
    sim_reset();
    copy_up(0, 5, "k", "0.3.0-alpha");
    copy_up(1, 9, "k", "0.3.1-alpha");
    pin(0, 1), pin(1, 0);
    sim_run(3000);
    CHECK(live_slots(0) == 1 && live_slots(1) == 1);
    CHECK(strstr(CP[0].hud, "Friend runs 0.3.1-alpha, you run 0.3.0-alpha") && CP[0].nhud == 1);
    CHECK(strstr(CP[1].hud, "Friend runs 0.3.0-alpha, you run 0.3.1-alpha") && CP[1].nhud == 1);
    CHECK(strstr(CP[0].log, "runs release 0.3.1-alpha, this copy runs 0.3.0-alpha"));
    // another NET_UDP_VERSION (a future build's HELLO): not taken, its release said
    uint8_t in[NET_PKT_MAX], f[NUF_MAX];
    int n = mk_inner(in, NET_HELLO, 30, 1, 4);
    swap_in(0);
    uint8_t noise[NUF_H_NOISE] = {1, 2, 3};
    int fn = nuf_pack_h(&NU.key, 1, "0.5.0-alpha", 0, noise, f, sizeof f);  // (s292 crypt: a message 1)
    swap_out(0);
    f[2] = NET_UDP_VERSION + 1;
    CP[2].on = true, CP[2].ip = 0x0A000003u, CP[2].port = 7790;
    g_now += 61000;  // (past copy0's HUD minute)
    wire_put(2, 0, f, fn);
    sim_run(1100);  // (s292 review M2: one refused line a second for all addresses together)
    // and an old raw "SN" packet (0.2.3 and older) from a 4th address
    CP[3].on = true, CP[3].ip = 0x0A000004u, CP[3].port = 7790;
    wire_put(3, 0, in, n);
    sim_run(200);
    char want[160];  // (s292 mpsec: the versions from the macro: 14 + 15 now)
    // (s292 mpsec3, re-review N3) copy2 is no pin / slot of copy0: its release text (read before any key check) reaches
    // neither the log nor the HUD; "Someone runs another release" instead. FAILS on 0e8e39c7 (the text was shown).
    snprintf(want, sizeof want, "runs another release (UDP net %d), this copy runs 0.3.0-alpha (UDP net %d)", NET_UDP_VERSION + 1, NET_UDP_VERSION);
    CHECK(strstr(CP[0].log, want));
    CHECK(!strstr(CP[0].hud, "another release"));  // (s293 mpsec6 N7: no HUD line for a datagram from an address we did not choose)
    CHECK(!strstr(CP[0].log, "0.5.0-alpha") && !strstr(CP[0].hud, "0.5.0-alpha"));
    CHECK(strstr(CP[0].log, "runs an older release (0.2.3 or before"));
    swap_in(0);
    CHECK(NU.st.otherver == 1 && NU.st.oldsn == 1);
    swap_out(0);
    CHECK(live_slots(0) == 1);  // (neither got a slot)
    // a PIN that runs another UDP version: its release is said (an address we chose)
    pin(0, 2);
    g_now += 61000;  // (past copy0's HUD minute + the per-address note)
    wire_put(2, 0, f, fn);
    sim_run(1100);
    snprintf(want, sizeof want, "runs release 0.5.0-alpha (UDP net %d), this copy runs 0.3.0-alpha (UDP net %d): they cannot play together", NET_UDP_VERSION + 1, NET_UDP_VERSION);
    CHECK(strstr(CP[0].log, want));
    CHECK(strstr(CP[0].hud, "A friend runs another release: update both") && !strstr(CP[0].hud, "0.5.0"));  // (s293 mpsec6 N7: a fixed line, no text from the datagram)
}

// (s292 mpfix) runs the copies until cond holds, at most max_ms (250 ms steps): the ms it took. A lossy run's leader change
// waits for a slot to time out (3 s here) and for one time answer to get through (RTIME is not resent): a fixed 4 s window
// failed for 31 of 60 seeds before the M1 fix, 15 of 60 after (seeds.c in sb/s292/mpfix)
// (s293 mpsec5: -> the sim's real ms: sim_run(250) runs 16 steps of 16 = 256 ms; counting 250 a step made glue_leader's room-time
// check fail once the wait was 7+ steps: 11 steps = 2750 counted, 2816 run, the 66 ms "error" was this count)
#define SIM_UNTIL(cond, max_ms) ({ uint64_t _t0 = g_now; int _ms = 0; while (!(cond) && _ms < (max_ms)) sim_run(250), _ms = (int)(g_now - _t0); _ms; })
static void glue_leader(int loss, int jit) {
    // three copies: 5 leads; it writes; 5 leaves: 9 leads at once with the same story, 12 follows it
    sim_reset();
    g_nloss = loss, g_njit = jit;
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    copy_up(2, 12, "k", "r");
    pin(0, 1), pin(0, 2), pin(1, 0), pin(1, 2), pin(2, 0), pin(2, 1);
    sim_run(7000);
    SIM_UNTIL(RUNIN(1, nudp_story_ready()) && RUNIN(2, nudp_story_ready()), 8000);
    CHECK(live_slots(0) == 2 && live_slots(1) == 2 && live_slots(2) == 2);
    CHECK(RUNIN(0, nudp_story_leader()) && !RUNIN(1, nudp_story_leader()) && !RUNIN(2, nudp_story_leader()));
    CHECK(RUNIN(0, nroom_story_set("clock", "A1", 2)) == 1);
    sim_run(500);
    CHECK(drained_has(1, "clock=A1") && drained_has(2, "clock=A1"));
    CHECK(RUNIN(1, nudp_story_ready()) && RUNIN(2, nudp_story_ready()));
    // 5 leaves (its game closes: nothing more from it)
    CP[0].on = false;
    for (int i = 0; i < 4096; i++) if (g_q[i].from == 0 || g_q[i].to == 0) g_q[i].used = false;
    sim_run(4000);
    SIM_UNTIL(RUNIN(2, nudp_story_ready()), 8000);
    CHECK(live_slots(1) == 1 && live_slots(2) == 1);
    CHECK(RUNIN(1, nudp_story_leader()) == 1 && RUNIN(2, nudp_story_leader()) == 0);
    CHECK(strstr(CP[1].log, "the leader changed: no election, the member with the lowest static key leads"));
    char v[8] = {0};
    CHECK(RUNIN(1, nroom_story_get("clock", v, sizeof v)) == 2 && !memcmp(v, "A1", 2));  // (the story went on)
    CHECK(RUNIN(2, nudp_story_ready()) == 1);  // (12 has 9's copy + its time)
    CHECK(RUNIN(1, nroom_story_set("clock", "B1", 2)) == 1);
    sim_run(500);
    CHECK(drained_has(2, "clock=B1"));
    // 5 comes back (a fresh game: empty story, its own clock): it takes the room's copy first (9 still leads it), is a
    // member then, and leads (lowest member id) with the room's story: nothing wiped, the room time goes on
    double t9 = (double)RUNIN(1, (long long)nroom_now_ms());
    CP[0].on = true;
    copy_up(0, 5, "k", "r");
    CHECK(!RUNIN(0, nudp_story_leader()));  // (fresh: never leads)
    sim_run(4000);
    int more = SIM_UNTIL(RUNIN(0, nudp_story_leader()) == 1 && RUNIN(1, nudp_story_ready()) && RUNIN(2, nudp_story_ready()), 8000);
    CHECK(RUNIN(0, nudp_story_leader()) == 1 && RUNIN(1, nudp_story_ready()) && RUNIN(2, nudp_story_ready()));
    CHECK(drained_has(0, "clock=B1"));
    if (!drained_has(0, "clock=B1")) for (int c = 0; c < 3; c++) printf("---- copy%d log:\n%s", c, CP[c].log);
    memset(v, 0, sizeof v);
    CHECK(RUNIN(0, nroom_story_get("clock", v, sizeof v)) == 2 && !memcmp(v, "B1", 2));
    CHECK(RUNIN(2, nroom_story_get("clock", v, sizeof v)) == 2 && !memcmp(v, "B1", 2) && !drained_has(2, "-clock="));
    double t5 = (double)RUNIN(0, (long long)nroom_now_ms()), t12 = (double)RUNIN(2, (long long)nroom_now_ms());
    CHECK(fabs(t5 - (t9 + 4000 + more)) < 40 && fabs(t12 - t5) < 40);  // (the room time went on through two handovers)
    if (!(fabs(t5 - (t9 + 4000 + more)) < 40 && fabs(t12 - t5) < 40)) printf("  room times: t9 %.0f + 4000 + %d, t5 %.0f, t12 %.0f\n", t9, more, t5, t12);
}

static void test_glue_leader(void) {
    glue_leader(0, 0);
    int f0 = fails;
    glue_leader(20, 60);  // (the same through 20 % loss + 0-60 ms jitter)
    if (fails != f0) printf("  (the failures above: the lossy run)\n");
}

static void test_glue_heal(void) {
    // the leader's copy reached a guest before the guest knew the leader (its slot): the guest's time ask says so, the
    // leader sends it again
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1), pin(1, 0);
    CP[1].deaf_until = g_now + 7000;  // (copy1 drops copy0's HELLOs for 7 s: copy0 knows it first, both found the room)
    swap_in(0);
    nst_set(&NU.story, "clock", "X", 1, false);  // (the leader's story before the guest came)
    swap_out(0);
    sim_run(6000);
    // (s292 review M1) the copy came before copy1 had a slot for copy0: not taken and NOT acked (before: acked + dropped),
    // so copy0 sends it again until the slot is there
    CHECK(live_slots(0) == 1 && live_slots(1) == 0 && CP[1].strangers == 0 && RUNIN(1, (long long)NU.st.noslot) > 0);
    sim_run(8000);
    CHECK(live_slots(1) == 1 && RUNIN(1, nudp_story_ready()) == 1 && drained_has(1, "clock=X"));
}

// (s292 mpsec L2 + L3) someone records copy0's frames to copy1 and sends them again later from copy0's address (a spoofed
// source): refused in the same session (seen / too old), after copy1 renewed its entry for copy0 (they name copy1's old
// session; a HELLO among them is one more HELLO), and after copy0 restarted (its old session); no event reaches copy1 twice
static void tap_replay(void) { for (int i = 0; i < g_ntap; i++) wire_put(0, 1, g_tap[i].b, g_tap[i].n); }
static long long rx_resets_1_0(void) { NudpPeer *e = nudp_find(CP[0].ip, CP[0].port); return e && NUDP_REL(e) ? NUDP_REL(e)->st.rx_reset : e ? 0 : -1; }
static void test_glue_replay(void) {
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1), pin(1, 0);
    sim_run(6000);
    CHECK(live_slots(0) == 1 && live_slots(1) == 1);
    g_ntap = 0, g_tap_on = true;
    for (int i = 0; i < 40; i++) copy_send_ev(0), sim_run(16);
    sim_run(1000);
    g_tap_on = false;
    int nh = 0;
    for (int i = 0; i < g_ntap; i++) nh += g_tap[i].b[3] == NUF_V || g_tap[i].b[3] == NUF_U;  // (s292 crypt: HELLOs ride in U / V frames)
    CHECK(CP[1].ngot[0] == 40 && g_ntap > 40 && nh > 0);
    // 1. the same session
    long long r0 = RUNIN(1, (long long)NU.st.replay), z0 = RUNIN(1, rx_resets_1_0());
    tap_replay();
    sim_run(500);
    CHECK(CP[1].ngot[0] == 40 && CP[1].ev_dupes == 0 && RUNIN(1, (long long)NU.st.replay) - r0 == g_ntap && RUNIN(1, rx_resets_1_0()) == z0);
    for (int i = 0; i < 10; i++) copy_send_ev(0), sim_run(16);
    sim_run(1000);
    CHECK(CP[1].ngot[0] == 50 && CP[1].ev_dupes == 0 && CP[1].ev_order == 0);
    // 2. copy1 renews its entry for copy0 (as after a quiet slot): the link heals; the recording names copy1's old session
    RUNIN(1, (nudp_forget(CP[0].ip, CP[0].port), 0));
    sim_run(2000);
    for (int i = 0; i < 10; i++) copy_send_ev(0), sim_run(16);
    sim_run(1000);
    CHECK(CP[1].ngot[0] == 60 && live_slots(1) == 1);
    r0 = RUNIN(1, (long long)(NU.st.replay + NU.st.unbound)), z0 = RUNIN(1, rx_resets_1_0());
    tap_replay();
    sim_run(500);
    CHECK(CP[1].ngot[0] == 60 && CP[1].ev_dupes == 0 && RUNIN(1, (long long)(NU.st.replay + NU.st.unbound)) - r0 == g_ntap && RUNIN(1, rx_resets_1_0()) == z0);
    for (int i = 0; i < 10; i++) copy_send_ev(0), sim_run(16);
    sim_run(1000);
    CHECK(CP[1].ngot[0] == 70 && CP[1].ev_dupes == 0 && CP[1].ev_order == 0);  // (the replayed HELLOs broke nothing)
    // 3. copy0 restarts at once (copy1 still has its entry): its old frames are a replaced session, refused for good
    // (s293 mpsec5: a crash restart = a new static key: copy1's slot of the old copy refuses it until that slot frees, 3 s here)
    copy_up(0, 5, "k", "r");
#ifdef NUDP_ID_RULES
    sim_run(4500);
#else
    sim_run(2000);
#endif
    for (int i = 0; i < 10; i++) copy_send_ev(0), sim_run(16);
    sim_run(1000);
    CHECK(CP[1].ngot[0] == 80 && live_slots(1) == 1);
    r0 = RUNIN(1, (long long)(NU.st.replay + NU.st.unbound)), z0 = RUNIN(1, rx_resets_1_0());
    tap_replay();
    sim_run(500);
    CHECK(CP[1].ngot[0] == 80 && CP[1].ev_dupes == 0 && RUNIN(1, (long long)(NU.st.replay + NU.st.unbound)) - r0 == g_ntap && RUNIN(1, rx_resets_1_0()) == z0);
    for (int i = 0; i < 10; i++) copy_send_ev(0), sim_run(16);
    sim_run(1000);
    CHECK(CP[1].ngot[0] == 90 && CP[1].ev_dupes == 0 && CP[1].ev_order == 0);
    printf("  glue replay: %d recorded frames (%d HELLOs) sent again 3 times: none taken twice\n", g_ntap, nh);
}

// (s293 mpsec6, review 2 N6 + N5) three REAL copies:
//  squat: M (copy2) holds the room key and joins the host (copy0) first under B's player id; then B (copy1) comes. Before:
//   B's packets were refused for good ("the player id of another copy"); now the host's C "id taken" makes B (no slot that
//   has him) pick a new id and he joins. FAILS on da506309 (live_slots(0) stays 1, B's id stays 9).
//  restart: B crashes and starts again inside the host's old slot (3 s here), the host does NOT pin him. Before: the host
//   wiped his new key with the old slot and never answered him again; now he is back.
static void test_glue_mpsec6(void) {
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(2, 9, "k", "r");
    pin(0, 2), pin(2, 0);
    sim_run(3000);
    CHECK(live_slots(0) == 1 && live_slots(2) == 1);
    copy_up(1, 9, "k", "r");
    pin(1, 0), pin(0, 1);
    uint64_t t0 = g_now;
    while (live_slots(0) < 2 && g_now < t0 + 20000) sim_run(256);
    long long bid = RUNIN(1, (long long)NET.me);
    printf("  mpsec6 squat: M (copy2) holds B's id 9 at the host; B joins the host after %llu ms as player %lld (host slots %d)\n",
           (unsigned long long)(g_now - t0), bid, live_slots(0));
    CHECK(live_slots(0) == 2 && bid != 9);
    // restart, the host does not pin B (only B pins the host)
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(1, 0);
    sim_run(3000);
    CHECK(live_slots(0) == 1 && live_slots(1) == 1);
    copy_up(1, 9, "k", "r");  // (a crash: no BYE; a new static key)
    t0 = g_now;
    uint64_t back = 0;
    for (; g_now < t0 + 60000; sim_run(256)) {
        if (g_now > t0 + 3500 && live_slots(0) == 1 && live_slots(1) == 1 && RUNIN(0, (long long)net_slot_at(CP[1].ip, CP[1].port)) >= 0) { back = g_now - t0; break; }
    }
    for (int i = 0; i < 10; i++) copy_send_ev(1), sim_run(16);
    sim_run(1500);
    printf("  mpsec6 restart (the host does not pin B): B back after %llu ms (0 = never in 60 s); events after it %d of 10\n", (unsigned long long)back, CP[0].ngot[1]);
    CHECK(back > 0 && CP[0].ngot[1] >= 10);
}

// (s292 mpsec2) the join and the link after the H1 change (an unbound HELLO is answered, not taken): either side restarting,
// a copy that moved to another port, 64+ frames reordered with loss (resends), and our frame counter reaching its end
static void test_glue_rejoin(void) {
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1), pin(1, 0);
    sim_run(3000);
    CHECK(live_slots(0) == 1 && live_slots(1) == 1);
    int f0 = fails;
    // a. copy1 restarts (a new session that has not heard copy0's)
    copy_up(1, 9, "k", "r");
    sim_run(3000);
    for (int i = 0; i < 10; i++) copy_send_ev(0), copy_send_ev(1), sim_run(16);
    sim_run(1500);
    CHECK(live_slots(0) == 1 && live_slots(1) == 1 && CP[1].ngot[0] >= 10 && CP[0].ngot[1] == 10);
    // b. copy0 restarts
    int g1 = CP[1].ngot[0];
    copy_up(0, 5, "k", "r");
    sim_run(3000);
    for (int i = 0; i < 10; i++) copy_send_ev(0), sim_run(16);
    sim_run(1500);
    CHECK(live_slots(0) == 1 && live_slots(1) == 1 && CP[1].ngot[0] == g1 + 10 && CP[1].ev_dupes == 0);
    printf("  rejoin: restarts %s\n", fails == f0 ? "ok" : "FAILED");
    // c. copy1 moved: the same PC, another port (copy0's pin follows it: CP[1].port); its old entry at copy0 goes quiet
    f0 = fails;
    CP[1].port = 7795;
    g1 = CP[1].ngot[0];
    uint64_t t0 = g_now;
    while (live_slots(1) < 1 || RUNIN(0, (long long)net_slot_at(CP[1].ip, 7795)) < 0) { sim_run(16); if (g_now > t0 + 10000) break; }
    printf("  rejoin: moved port: copy0 has it at the new port after %llu ms\n", (unsigned long long)(g_now - t0));
    CHECK(g_now <= t0 + 2000);  // (one HELLO round: the answer, then his next HELLO names us)
    sim_run(3000);
    for (int i = 0; i < 10; i++) copy_send_ev(0), sim_run(16);
    sim_run(1500);
    CHECK(live_slots(0) == 1 && CP[1].ngot[0] >= g1 + 10 && CP[1].ev_dupes == 0);
    printf("  rejoin: moved %s\n", fails == f0 ? "ok" : "FAILED");
    // d. 1000 ms jitter (a frame up to 1 s late: more than 64 frames sent after it, resends + acks + both ways counted, overtake it)
    // + 30 % loss + 10 % doubled: 300 events (one per 32 ms), each one taken by nudp_send arrives once (none lost, none twice)
    f0 = fails;
    g1 = CP[1].ngot[0];
    g_nloss = 30, g_ndup = 10, g_njit = 1000;
    g_wtop = g_wdepth = 0;
    uint32_t w0 = g_wire_tx;
    int ns0 = CP[0].nsend;
    for (int i = 0; i < 300; i++) { copy_send_ev(0); sim_run(32); }
    uint32_t wn = g_wire_tx - w0;
    g_nloss = g_ndup = g_njit = 0;
    sim_run(4000);
    long long full = RUNIN(0, (long long)NU.st.full);
    int took = CP[0].nsend - ns0;  // (a full window (256 unacked: 2 s late acks, 30 % lost) says NOT sent, as in the game: counted)
    if (CP[1].ngot[0] != g1 + took || took < 270) printf("  rejoin d: got %d of 300, dupes %u order %u, window full %lld\n", CP[1].ngot[0] - g1, CP[1].ev_dupes, CP[1].ev_order, full);
    CHECK(CP[1].ngot[0] == g1 + took && took >= 270 && CP[1].ev_dupes == 0 && (full || CP[1].ev_order == 0));
    CHECK(g_wdepth >= 64);  // (measured on the wire: a copy0 -> copy1 frame came after this many sent later than it)
    printf("  rejoin: reorder + loss %s (%u frames in those 9.6 s; deepest reorder copy0 -> copy1: %u frames)\n", fails == f0 ? "ok" : "FAILED", wn, g_wdepth);
    // e. (s292 crypt) copy0's frame counter towards copy1 near its end: a new handshake while the old key runs on (NUDP_CTR_END - 4),
    // and at NUDP_CTR_STOP the old key stops at once (nothing more on it) and the events wait for the new one: copy1 takes every one
    for (int how = 0; how < 2; how++) {
        f0 = fails;
        g1 = CP[1].ngot[0];
        uint32_t at = how ? NUDP_CTR_STOP : NUDP_CTR_END - 4;
        swap_in(0);
        NudpPeer *e = nudp_find(CP[1].ip, CP[1].port);
        uint32_t s0 = e ? NUDP_TX_SESS(e) : 0;
        if (e) e->tx_ctr = at;
        swap_out(0);
        swap_in(1);  // (copy1 has seen frame `at` of that key: as after months of play)
        NudpPeer *e1 = nudp_find(CP[0].ip, CP[0].port);
        if (e1) nrep_take(&e1->rep, at);
        swap_out(1);
        for (int i = 0; i < 40; i++) copy_send_ev(0), sim_run(16);
        sim_run(2000);
        swap_in(0);
        e = nudp_find(CP[1].ip, CP[1].port);
        bool renewed = e && NUDP_TX_SESS(e) != s0 && e->tx_ctr < 0x10000u && e->tx_ok;
        swap_out(0);
        CHECK(renewed && CP[1].ngot[0] == g1 + 40 && CP[1].ev_dupes == 0 && CP[1].ev_order == 0 && live_slots(1) == 1);
        printf("  rejoin: counter %s %s\n", how ? "stop" : "end", fails == f0 ? "ok" : "FAILED");
    }
}

// ---- (s292 mpsec3) re-review N1 (recon/s292/S292_REREVIEW_MPSEC2.md): the two/ harness's cases on two real copies of the
// glue. copy0 = X (the friend), copy1 = B (us); the attacker as above. Each case FAILS on 0e8e39c7 (sb/s292/mpsec3/old_run.sh)
// and passes after. "Together" = a 250 ms step in which an event got through each way, both have the other's slot at its
// own address and B has no slot at the attacker's.
static bool atk_b_slot_at_a(void) { return RUNIN(1, (long long)net_slot_at(AIP, APORT)) >= 0; }
static bool atk_b_bound_at_a(void) { return RUNIN(1, (long long)(nudp_find(AIP, APORT) && nudp_find(AIP, APORT)->rx_ok)) != 0; }
static int g_atk_slot_at_a;  // steps in which B had a slot at his address
static int atk_together(int ms, int every_ms, void (*fn)(void)) {
    int ok = 0, steps = 0;
    for (int t = 0; t < ms; t += 250, steps++) {
        if (fn && every_ms && t % every_ms == 0) fn();
        int a0 = CP[1].ngot[0], b0 = CP[0].ngot[1];
        copy_send_ev(0), copy_send_ev(1);
        sim_run(250);
        g_atk_slot_at_a += atk_b_slot_at_a();
        bool st = CP[1].ngot[0] > a0 && CP[0].ngot[1] > b0 && RUNIN(1, (long long)net_slot_at(CP[0].ip, CP[0].port)) >= 0 && !atk_b_slot_at_a() &&
              RUNIN(0, (long long)net_slot_at(CP[1].ip, CP[1].port)) >= 0;
        ok += st;
    }
    return steps ? ok * 100 / steps : 0;
}
static void atk_shot(void) {  // ONE shot: X's newest message 1 (H) + newest HELLO frame (V / U) to B from his address; B's answer(s) there passed to X as if from B
    int lo = g_nsn > 1024 ? g_nsn - 1024 : 0, na = g_narx;
    for (int w = 0; w < 2; w++) {
        int i = g_nsn - 1;
        while (i >= lo && !(g_sn[i & 1023].from == 0 && g_sn[i & 1023].to == 1 && (w ? g_sn[i & 1023].b[3] == 'V' || g_sn[i & 1023].b[3] == 'U' : g_sn[i & 1023].b[3] == 'H'))) i--;
        if (i >= lo) wire_raw(AIP, APORT, 1, g_sn[i & 1023].b, g_sn[i & 1023].n, 0);
    }
    sim_run(16), sim_run(16);
    for (int j = na; j < g_narx; j++) wire_raw(CP[1].ip, CP[1].port, 0, g_arx[j & 255].b, g_arx[j & 255].n, 0);
}
static void atk_pair(void) {
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1), pin(1, 0);
    g_sn_on = true;
    sim_run(3000);
    CHECK(live_slots(0) == 1 && live_slots(1) == 1);
    g_atk_nonc = 0, g_atk_bytes = 0, g_atk_slot_at_a = 0;
}
static void test_glue_attack(void) {
    int f0 = fails, p;
    // 0. no attacker, 20 s
    atk_pair();
    p = atk_together(20000, 0, NULL);
    printf("  attack 0: no attacker: together %d %%\n", p);
    CHECK(p == 100);
    // 1. ONE shot (1 datagram to B, 1 to X)
    atk_pair();
    atk_shot();
    p = atk_together(30000, 0, NULL);
    printf("  attack 1: one shot: together %d %% of 30 s, frames to him %d (not C: %d, %llu bytes)\n", p, g_narx, g_atk_nonc, (unsigned long long)g_atk_bytes);
    CHECK(p == 100 && g_atk_nonc == 0 && g_atk_slot_at_a == 0);
    // 2. one shot a second for 60 s
    atk_pair();
    p = atk_together(60000, 1000, atk_shot);
    printf("  attack 2: a shot a second: together %d %% of 60 s, frames to him %d (not C: %d, %llu bytes)\n", p, g_narx, g_atk_nonc, (unsigned long long)g_atk_bytes);
    CHECK(p == 100 && g_atk_nonc == 0 && g_atk_slot_at_a == 0 && g_narx <= 2 * 60 + 2);
    // 3. one shot, then every frame of X to B also from his address (1 ms behind X's own) for 20 s: B takes none of them
    atk_pair();
    atk_shot();
    g_relay_x = true;
    p = atk_together(20000, 0, NULL);
    g_relay_x = false;
    printf("  attack 3: shot + X's frames passed on: together %d %%, B bound at his address %d, frames to him %d (not C: %d)\n", p, atk_b_bound_at_a(), g_narx, g_atk_nonc);
    CHECK(p == 100 && g_atk_nonc == 0 && g_atk_slot_at_a == 0 && !atk_b_bound_at_a());
    // 4. one shot, X's next 10 s recorded, X gone, B drops X (3 s here), the recording replayed from his address (24 in 60 s)
    atk_pair();
    atk_shot();
    int r0 = g_nsn;
    atk_together(10000, 0, NULL);
    int r1 = g_nsn;
    CP[0].on = false;
    sim_run(4000);
    CHECK(live_slots(1) == 0);
    int na = g_narx, nonc = g_atk_nonc, slot_a = 0;
    for (int k = 0; k < 24; k++) {
        for (int i = r0 + k * (r1 - r0) / 24; i < r1; i++)
            if (g_sn[i & 1023].from == 0 && g_sn[i & 1023].to == 1) { wire_raw(AIP, APORT, 1, g_sn[i & 1023].b, g_sn[i & 1023].n, 0); break; }
        for (int u = 0; u < 2500; u += 250) sim_run(250), slot_a += atk_b_slot_at_a();
    }
    printf("  attack 4: X's frames replayed after B dropped X: B's slot at his address %d steps, frames to him %d (not C: %d, %llu bytes)\n",
           slot_a, g_narx - na, g_atk_nonc - nonc, (unsigned long long)g_atk_bytes);
    CHECK(slot_a == 0 && g_atk_nonc == nonc && g_narx - na <= 24 && !atk_b_bound_at_a());
    printf("  attack 1-4 %s\n", fails == f0 ? "ok" : "FAILED");

    // 5. the first-HELLO race (left open by the review's trial): B does not pin X; X's very first HELLO is lost on the way,
    // his copy of it comes first, and B's answer to him is passed to X as if from B
    f0 = fails;
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1);
    g_sn_on = true, g_cut[0][1] = true;
    for (int t = 0; t < 2000 && g_nsn == 0; t += 16) sim_run(16);
    int i = 0;
    while (i < g_nsn && !(g_sn[i].from == 0 && g_sn[i].to == 1 && g_sn[i].b[3] == 'H')) i++;
    CHECK(i < g_nsn);
    na = g_narx;
    if (i < g_nsn) wire_raw(AIP, APORT, 1, g_sn[i].b, g_sn[i].n, 0);
    sim_run(16), sim_run(16);
    for (int j = na; j < g_narx; j++) wire_raw(CP[1].ip, CP[1].port, 0, g_arx[j & 255].b, g_arx[j & 255].n, 0);
    g_cut[0][1] = false;
    uint64_t t0 = g_now;
    slot_a = 0;
    while (g_now < t0 + 6000 && !(RUNIN(1, (long long)net_slot_at(CP[0].ip, CP[0].port)) >= 0 && live_slots(0) == 1)) sim_run(16), slot_a += atk_b_slot_at_a();
    printf("  attack 5: first-HELLO race: X joined at his own address after %llu ms; B's slot at his address %d ticks, frames to him %d (not C: %d)\n",
           (unsigned long long)(g_now - t0), slot_a, g_narx, g_atk_nonc);
    CHECK(g_now < t0 + 3000 && slot_a == 0 && g_atk_nonc == 0);
    p = atk_together(10000, 0, NULL);
    CHECK(p == 100 && !atk_b_bound_at_a());
    printf("  attack 5 %s\n", fails == f0 ? "ok" : "FAILED");

    // 6. while they play: a full relay for 20 s. His copy of each X -> B frame comes FIRST (X's own 5 ms later), everything B
    // sends to him goes on to X as if from B (cookies too): nothing changes, B takes nothing from his address
    f0 = fails;
    atk_pair();
    g_lag[0][1] = 5, g_relay_x = g_relay_b = true;
    p = atk_together(20000, 0, NULL);
    g_relay_x = g_relay_b = false, g_lag[0][1] = 0;
    printf("  attack 6: full relay, his copies first: together %d %%, B bound at his address %d, frames to him %d (not C: %d, %llu bytes)\n", p, atk_b_bound_at_a(),
           g_narx, g_atk_nonc, (unsigned long long)g_atk_bytes);
    CHECK(p == 100 && g_atk_nonc == 0 && g_atk_slot_at_a == 0 && !atk_b_bound_at_a() && g_narx <= 5 * 20 + 2);
    printf("  attack 6 %s\n", fails == f0 ? "ok" : "FAILED");

    // 7. (the limit, measured) the full relay of 6 from the very start (X's join): he can become the PATH of X's session
    // (a relay of X's real frames: never a 2nd slot); when he stops, X's session comes back to X's own address
    f0 = fails;
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1);
    g_sn_on = true, g_lag[0][1] = 5, g_relay_x = g_relay_b = true;
    int two = 0;
    for (int t = 0; t < 3000; t += 16) sim_run(16), two += live_slots(1) > 1;
    bool via_a = atk_b_slot_at_a();
    int e0 = CP[1].ngot[0], e1 = CP[0].ngot[1];
    p = atk_together(5000, 0, NULL);
    printf("  attack 7: while he relays from the join: events X -> B %d of 20, B -> X %d of 20 (through him)\n", CP[1].ngot[0] - e0, CP[0].ngot[1] - e1);
    g_relay_x = g_relay_b = false, g_lag[0][1] = 0;
    t0 = g_now;
    while (g_now < t0 + 15000 && !(RUNIN(1, (long long)net_slot_at(CP[0].ip, CP[0].port)) >= 0 && live_slots(0) == 1 && !atk_b_slot_at_a())) sim_run(16), two += live_slots(1) > 1;
    uint64_t heal = g_now - t0;
    int p2 = atk_together(5000, 0, NULL);
    printf("  attack 7 (limit): relay from X's join: B's slot via his address %d, together while he relays %d %%; he stops: back at X's address after %llu ms, then together %d %%; 2 slots at once %d ticks\n",
           via_a, p, (unsigned long long)heal, p2, two);
    CHECK(two == 0 && heal <= 3000 && p2 == 100);
    printf("  attack 7 %s\n", fails == f0 ? "ok" : "FAILED");
}

// ---- (s292 mpsec4) re-review 3 (recon/s292/S292_REREVIEW_MPSEC3.md) R1, R3, R4. Each FAILS on 627b0e80 (sb/s292/mpsec4/old_run.sh)
// and passes after. R1: the join steered to his address (as attack 7: the R2 limit), then the review's three cases, with and
// without B's pin on X. "Back" = B has X's slot at X's own address, X has B's, and B has no slot at his address.
static bool atk_back(void) {
    return RUNIN(1, (long long)net_slot_at(CP[0].ip, CP[0].port)) >= 0 && RUNIN(0, (long long)net_slot_at(CP[1].ip, CP[1].port)) >= 0 && !atk_b_slot_at_a();
}
static uint64_t atk_back_ms(int ms_max) {  // ms until back (ms_max + 1 = never); events go both ways all the time (a game sends them)
    uint64_t t0 = g_now;
    while (g_now < t0 + (uint64_t)ms_max) {
        copy_send_ev(0), copy_send_ev(1);
        sim_run(16);
        if (atk_back()) return g_now - t0;
    }
    return (uint64_t)ms_max + 1;
}
static bool atk_steer(bool bpin) {  // the join steered his way (attack 7's relay from X's join): true = B's slot for X at his address
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1);
    if (bpin) pin(1, 0);
    g_sn_on = true, g_lag[0][1] = 5, g_relay_x = g_relay_b = true;
    for (int t = 0; t < 3000; t += 16) sim_run(16);
    g_atk_nonc = 0, g_atk_bytes = 0, g_atk_slot_at_a = 0;
    return atk_b_slot_at_a();
}
// the review's own way (sb/s292/rerev3/two/main3.c join_race): X waits for B (HELLOs into the void); B comes up off ms later;
// ONE sniffed HELLO of X from his address 1 ms after B is up; B's C frames to him go on to X as if from B, X's HELLOs to B
// also come from his address; his copies always come AFTER the direct ones. Tries offsets until it works (-1 = none did).
// (s292 crypt) full = all 63 start offsets (an offset that steers is searched); else offset 0 only (the join, for the cell's
// later steps: v16 no longer steers at any offset, and 12 tries x 63 offsets took 160 s of the 300 s run_tests limit)
static int atk_steer_join(bool bpin, bool full) {
    for (int off = 0; off < (full ? 1000 : 16); off += 16) {
        sim_reset();
        copy_up(0, 5, "k", "r");
        pin(0, 1);
        CP[1].ip = 0x0A000002u, CP[1].port = 7790;  // (B not up yet: X sends to its address into the void, as copy_up will set it)
        g_sn_on = true;
        sim_run(3000 + off);
        copy_up(1, 9, "k", "r");
        if (bpin) pin(1, 0);
        g_relay_late = 1, g_relay_bc = g_relay_xh = true;
        int i = g_nsn - 1, lo = g_nsn > 1024 ? g_nsn - 1024 : 0;
        while (i >= lo && !(g_sn[i & 1023].from == 0 && g_sn[i & 1023].to != 0 && g_sn[i & 1023].b[3] == 'H')) i--;
        if (i >= lo) wire_raw(AIP, APORT, 1, g_sn[i & 1023].b, g_sn[i & 1023].n, -1);  // (at now + 1 ms)
        for (int t = 0; t < 3000; t += 16) {
            sim_run(16);
            if (atk_b_slot_at_a()) { g_atk_nonc = 0, g_atk_bytes = 0, g_atk_slot_at_a = 0; return off; }
            if (RUNIN(1, (long long)net_slot_at(CP[0].ip, CP[0].port)) >= 0) break;
        }
    }
    return -1;
}
static void atk_off(void) { g_relay_x = g_relay_b = g_relay_xh = g_relay_bc = false, g_lag[0][1] = 0; }
static void test_glue_mpsec4(void) {
    int f0 = fails;
    // R1: the six cells of the review's table (a. he stops at once; b. 20 s of passing on, then he stops; c. passing on one way
    // until X dropped B, then he is gone for good), each back within 3 s and then together 100 %, nothing more to his address.
    // Two ways to steer the join: the review's (join race) and attack 7's (relay from X's join)
    for (int way = 0; way < 2; way++)
    for (int bpin = 0; bpin < 2; bpin++) {
        for (int cell = 0; cell < 3; cell++) {
          int tries = cell == 1 ? 12 : 1, nvia = 0, worst_p = 100, worst_extra = 0, worst_na = 0;
          uint64_t worst = 0;
          for (int tr = 0; tr < tries; tr++) {  // (case b: he stops after 1 s, 4.5 s ... 39.7 s of passing on: past 30 s our idle pin entry is renewed, the review's 30 s case)
            bool via = way == 0 ? atk_steer_join(bpin, cell == 0 || nvia > 0) >= 0 : atk_steer(bpin);  // (way 0: all offsets in case a)
            if (cell == 1) atk_off(), g_relay_late = 1, g_relay_x = g_relay_b = true;
            if (cell == 1) atk_together(1000 + tr * 3517, 0, NULL);
            if (cell == 2) {
                atk_off(), g_relay_late = 1, g_relay_x = g_relay_b = true;
                atk_together(2000, 0, NULL);
                g_relay_b = false;  // (B's frames no longer reach X; X's still reach B from his address too)
                uint64_t t0 = g_now;
                while (g_now < t0 + 15000 && live_slots(0) > 0) copy_send_ev(0), copy_send_ev(1), sim_run(16);
                sim_run(1000);
            }
            atk_off();
            uint64_t back = atk_back_ms(30000);
            int na = g_narx, nonc = g_atk_nonc;
            int p = atk_together(5000, 0, NULL);
            int extra = g_atk_nonc - nonc;
            nvia += via;
            if (back > worst) worst = back;
            if (p < worst_p) worst_p = p;
            if (extra > worst_extra) worst_extra = extra, worst_na = g_narx - na;
          }
          printf("  R1 %s, %s, case %c: steered %d of %d; back at X's own address after %llu ms (worst), then together %d %%, frames to him after that %d (not C: %d)\n",
                 way ? "relay from the join" : "the review's join race", bpin ? "B pins X   " : "B has no pin", 'a' + cell, nvia, tries,
                 (unsigned long long)worst, worst_p, worst_na, worst_extra);
          // (s292 crypt, re-review 3 R2) the review's join race no longer steers the join (his copies come after X's own: X's own
          // address shows its cookie first); attack 7's relay (his copies FIRST) still can: the limit, back once he stops
          // (s292 crypt) case c after attack 7's relay with B pinning X: both reliable windows were full (256 unacked each way) and B
          // held two keyed entries towards X; the move brings one handshake (a new key for X) before the backlog drains: one or two
          // 250 ms steps of catch-up after "back" (measured 90-95 %; v15 without handshakes: 100 %). Every other cell: 100 %
          int want_p = way == 1 && bpin && cell == 2 ? 90 : 100;
          CHECK((way == 0 ? nvia == 0 : nvia == tries) && worst <= 3000 && worst_p >= want_p && worst_extra == 0);
        }
    }
    printf("  R1 %s\n", fails == f0 ? "ok" : "FAILED");

    // R3: B does not pin X. X plays 3 s (his HELLOs recorded), is gone, B drops him (3 s here); his recorded HELLOs from X's own
    // address (inside the cookie's 16-32 s): no new slot at B
    f0 = fails;
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1);
    g_sn_on = true;
    sim_run(3000);
    CHECK(live_slots(1) == 1);
    int hs = 0, r1 = g_nsn;
    CP[0].on = false;
    sim_run(4000);
    CHECK(live_slots(1) == 0);
    int ghost = 0;
    for (int i = r1 - 1; i >= 0 && i >= r1 - 1024 && hs < 6; i--) {
        Dgram *s = &g_sn[i & 1023];
        if (s->from != 0 || s->to != 1 || (s->b[3] != 'H' && s->b[3] != 'V' && s->b[3] != 'U')) continue;  // (s292 crypt: his messages 1 + HELLO frames)
        hs++;
        wire_raw(CP[0].ip, CP[0].port, 1, s->b, s->n, 0);
        sim_run(64);
        ghost += live_slots(1) > 0;
        sim_run(4000);  // (a ghost slot would time out: the next one is a fresh try)
    }
    printf("  R3: %d recorded HELLO(s) of the gone X from his own address: a slot for him at B %d time(s)\n", hs, ghost);
    CHECK(hs >= 3 && ghost == 0);
    printf("  R3 %s\n", fails == f0 ? "ok" : "FAILED");

    // R4 (s292 crypt: C frames name a handshake / key of ours, no counters): after a new key of ours (counter end, his "no key"),
    // his C for the NEW key's session is taken and one for the old session is not; his "no key" starts at most one handshake a second
    f0 = fails;
    for (int how = 0; how < 2; how++) {
        sim_reset();
        copy_up(0, 5, "k", "r");
        copy_up(1, 9, "k", "r");
        pin(0, 1), pin(1, 0);
        sim_run(3000);
        swap_in(0);
        NudpPeer *e = nudp_find(CP[1].ip, CP[1].port);
        uint32_t s0 = e ? e->tx_sess : 0;
        uint32_t ring0 = NU.st.ring;
        if (e && how == 0) e->tx_ctr = NUDP_CTR_END, nudp_ctr_check(e);
        if (e && how == 1) {
            uint8_t f[NUF_C_LEN];
            NufView v;
            for (int i = 0; i < 3; i++) {  // (3 "no key" in a row: one handshake)
                int fn = nuf_pack_c(&NU.key, s0, 0x4321, NUFC_NOKEY, f, (int)sizeof f);
                if (fn > 0 && nuf_peek(f, fn, &v) == NUFV_OK && nuf_open_m(&NU.key, f, fn, &v) == NUFV_OK) nudp_c_take(&v, CP[1].ip, CP[1].port, g_now);
            }
        }
        bool started = e && e->hi_on;
        swap_out(0);
        sim_run(1000);
        swap_in(0);
        e = nudp_find(CP[1].ip, CP[1].port);
        bool taken = false, old_refused = false;
        if (e && e->tx_ok && e->tx_sess != s0) {
            uint8_t f[NUF_C_LEN];
            NufView v;
            uint32_t bad0 = NU.st.c_bad;
            int fn = nuf_pack_c(&NU.key, s0, 0x1111, NUFC_PROVE, f, (int)sizeof f);
            if (fn > 0 && nuf_peek(f, fn, &v) == NUFV_OK && nuf_open_m(&NU.key, f, fn, &v) == NUFV_OK) nudp_c_take(&v, CP[1].ip, CP[1].port, g_now);
            old_refused = NU.st.c_bad == bad0 + 1 && e->ck != 0x1111;
            fn = nuf_pack_c(&NU.key, e->tx_sess, 0x1234, NUFC_PROVE, f, (int)sizeof f);
            if (fn > 0 && nuf_peek(f, fn, &v) == NUFV_OK && nuf_open_m(&NU.key, f, fn, &v) == NUFV_OK) nudp_c_take(&v, CP[1].ip, CP[1].port, g_now);
            taken = e->ck == 0x1234;
        }
        uint32_t rings = NU.st.ring - ring0;
        swap_out(0);
        printf("  R4 (%s): handshake started %d; his C for our new key's session %s, for the old one %s%s\n", how ? "his no key x3" : "counter end", started,
               taken ? "taken" : "NOT taken", old_refused ? "refused" : "TAKEN", how ? (rings == 1 ? "; one handshake" : "; NOT one handshake") : "");
        CHECK(started && taken && old_refused && (how == 0 || rings == 1));
    }
    printf("  R4 %s\n", fails == f0 ? "ok" : "FAILED");

    // R6: the cookie key's random bytes come from the OS (BCryptGenRandom here)
#ifdef NUDP_OS_RANDOM
    uint8_t ra[16] = {0}, rb[16] = {0};
    bool oa = nudp_os_random(ra, 16), ob = nudp_os_random(rb, 16);
    printf("  R6: OS random %s, two draws %s\n", oa && ob ? "read" : "NOT read", memcmp(ra, rb, 16) ? "differ" : "THE SAME");
    CHECK(oa && ob && memcmp(ra, rb, 16) != 0);
#else
    printf("  R6: no OS random in this tree\n");
    CHECK(!"no nudp_os_random");
#endif

    // (the review's note) junk (no key needed) in front of real frames: up to NUDP_READ_PER_TICK (1024) datagrams are read in
    // one tick (before: 64, and the tick stopped there), more wait for the next tick (the time stays bounded)
    f0 = fails;
    sim_reset();
    copy_up(0, 5, "k", "r");
    copy_up(1, 9, "k", "r");
    pin(0, 1), pin(1, 0);
    sim_run(3000);
    int left[2];
    for (int round = 0; round < 2; round++) {
        int nj = round ? 2000 : 600;
        uint8_t junk[40];
        memset(junk, 0x5a, sizeof junk);
        for (int i = 0; i < nj; i++) wire_raw(0x0A0000BBu, (uint16_t)(5000 + (i & 63)), 1, junk, (int)sizeof junk, 0);
        sim_run(16);
        left[round] = 0;
        for (int i = 0; i < 4096; i++) left[round] += g_q[i].used && g_q[i].to == 1 && g_q[i].fip == 0x0A0000BBu;
        sim_run(16 * 4);
    }
    printf("  recv cap: 600 junk datagrams: %d left after one tick; 2000: %d left (read 1024 a tick)\n", left[0], left[1]);
    CHECK(left[0] == 0 && left[1] >= 2000 - 1024 - 64 && left[1] <= 2000 - 1024 + 64);
    int pj = atk_together(3000, 0, NULL);
    CHECK(pj == 100);
    printf("  recv cap %s\n", fails == f0 ? "ok" : "FAILED");
}
// (s292 mpsec3) the rejoin times the brief asks for: a restart of either copy and a moved port, measured (ms until an event
// gets through again both ways); the trial of the re-review cost 2.5 s on a moved port, mpsec2 0.5 s
static uint64_t times_until_both(int ms_max) {
    uint64_t t0 = g_now;
    int a0 = CP[1].ngot[0], b0 = CP[0].ngot[1];
    while (g_now < t0 + (uint64_t)ms_max) {
        copy_send_ev(0), copy_send_ev(1);
        sim_run(16);
        if (CP[1].ngot[0] > a0 && CP[0].ngot[1] > b0) return g_now - t0;
    }
    return (uint64_t)ms_max;
}
// (s293 mpsec5) a restart = a new copy = a new static key: the normal quit sends BYE (each friend frees its slot at once), so
// "X / B restarts" below quit with a BYE first (the 2 s bound as before). A CRASH (no BYE) is measured on its own: a friend's
// slot of the old copy is bound to its old static key and refuses the new one until it frees (here 3 s quiet; the game 10 s),
// and (F3) an unpinned friend gets no "no key" answer from the new copy: also the slot's quiet time
static void test_glue_times(void) {
    int f0 = fails;
    uint64_t worst[3] = {0, 0, 0}, crash[2] = {0, 0};
    for (int run = 0; run < 8; run++) {
        sim_reset();
        copy_up(0, 5, "k", "r");
        copy_up(1, 9, "k", "r");
        if (run & 1) pin(0, 1); else pin(0, 1), pin(1, 0);  // (odd runs: B does not pin X)
        sim_run(3000 + 37 * run);
        CHECK(live_slots(0) == 1 && live_slots(1) == 1);
        copy_bye(0), copy_up(0, 5, "k", "r");  // X quits + starts again at once
        uint64_t a = times_until_both(6000);
        sim_run(1000 + 41 * run);
        copy_bye(1), copy_up(1, 9, "k", "r");  // B quits + starts again at once
        uint64_t b = times_until_both(6000);
        sim_run(1000 + 29 * run);
        CP[0].port = (uint16_t)(7800 + run);  // X's port changes (B's pin, if any, follows: X's PC told it)
        uint64_t c = times_until_both(6000);
        if (a > worst[0]) worst[0] = a;
        if (b > worst[1]) worst[1] = b;
        if (c > worst[2]) worst[2] = c;
        sim_run(1000);
        copy_up(0, 5, "k", "r");  // X crashes + starts again (no BYE)
        uint64_t xa = times_until_both(9000);
        sim_run(1000);
        copy_up(1, 9, "k", "r");  // B crashes + starts again (no BYE)
        uint64_t xb = times_until_both(9000);
        if (xa > crash[0]) crash[0] = xa;
        if (xb > crash[1]) crash[1] = xb;
        printf("  times run %d (%s): X restarts %llu ms, B restarts %llu ms, X's port moved %llu ms; crash (no BYE): X %llu ms, B %llu ms\n", run,
               run & 1 ? "B no pin" : "both pin", (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)xa, (unsigned long long)xb);
    }
    CHECK(worst[0] <= 2000 && worst[1] <= 2000 && worst[2] <= 2000);
#ifdef NUDP_ID_RULES
    CHECK(crash[0] <= 3000 + 2000 && crash[1] <= 3000 + 2000);  // (the slot's quiet time here + the 2 s of a fresh join)
#endif
    printf("  times: worst X restart %llu ms, B restart %llu ms, moved port %llu ms; crash restarts (no BYE) X %llu ms, B %llu ms (the old slot's quiet time, 3 s here, 10 s in the game): %s\n",
           (unsigned long long)worst[0], (unsigned long long)worst[1], (unsigned long long)worst[2], (unsigned long long)crash[0], (unsigned long long)crash[1],
           fails == f0 ? "ok" : "FAILED");
}

static bool only(const char *name) {  // (s292 crypt) RT_ONLY=<test name> runs one glue test (a debug aid; all by default)
    const char *o = getenv("RT_ONLY");
    return !o || !*o || strstr(name, o);
}
#define RUN(fn) do { if (only(#fn)) fn(); } while (0)
int main(void) {
    RUN(test_kat);
    RUN(test_kat_ix);
    RUN(test_key);
    RUN(test_frames);
    RUN(test_replay);
    RUN(test_fuzz);
    RUN(test_rel);
    RUN(test_room);
    RUN(test_glue_pair);
    RUN(test_glue_keys);
    RUN(test_glue_versions);
    RUN(test_glue_leader);
    RUN(test_glue_heal);
    RUN(test_glue_replay);
    RUN(test_glue_rejoin);
    RUN(test_glue_mpsec6);
    RUN(test_glue_attack);
    RUN(test_glue_mpsec4);
    RUN(test_glue_times);
    printf("rel_test: %d checks, %d failed: %s\n", runs, fails, fails ? "FAIL" : "PASS");
    return fails != 0;
}
