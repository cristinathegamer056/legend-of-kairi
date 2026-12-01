// host test for runtime/sora_net_magfx_core.h (s292 magfx): a friend's Magnesis beam matrix (BotW 0x7101547100's math),
// its strain, the HELD-record timing, his Slate hand, and the fake manager's layout for the game's three beam functions.
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/magfx_test.c -o build_h/magfx_test.exe
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sora_net_magfx_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, e) (fabs((double)(a) - (double)(b)) < (e))

// 0x7101547100 as decompiled (s292 magfx, gh/out/a13.c), written out again: out = Matrix34f, d = dir, r = ref, p = pos
static void game_mtx(float *o, const float *d, const float *r, const float *p) {
    float f3 = -(r[2] * d[1]) + d[2] * r[1], f1 = -(r[0] * d[2]) + d[0] * r[2], f2 = -(r[1] * d[0]) + d[1] * r[0];
    float l = sqrtf(f1 * f1 + f3 * f3 + f2 * f2);
    if (l > 0) f3 /= l, f1 /= l, f2 /= l;
    float f7 = -(d[2] * f1) + f2 * d[1], f4 = -(d[0] * f2) + f3 * d[2], f5 = -(d[1] * f3) + f1 * d[0];
    float l2 = sqrtf(f4 * f4 + f7 * f7 + f5 * f5);
    if (l2 > 0) f7 /= l2, f4 /= l2, f5 /= l2;
    o[0] = f3, o[1] = f7, o[4] = f1, o[5] = f4, o[8] = f2, o[9] = f5;
    o[2] = d[0], o[6] = d[1], o[10] = d[2], o[3] = p[0], o[7] = p[1], o[11] = p[2];
}
static float col_dot(const float *m, int a, int b) { return m[a] * m[b] + m[4 + a] * m[4 + b] + m[8 + a] * m[8 + b]; }

static void mtx_tests(void) {
    float from[3] = {1, 2, 3}, to[3] = {4, 6, 3}, ref[3] = {0, 0, 1}, m[12], len = 0;
    CHECK(nmfx_beam_mtx(from, to, ref, m, &len));
    CHECK(NEAR(len, 5, 1e-5));
    // the same numbers as the game's own function
    float d[3] = {0.6f, 0.8f, 0}, g[12];
    game_mtx(g, d, ref, from);
    for (int i = 0; i < 12; i++) CHECK(NEAR(m[i], g[i], 1e-5));
    // col 2 = the beam direction, col 3 = the start, orthonormal, right-handed (x cross y = z)
    CHECK(NEAR(m[2], 0.6, 1e-5) && NEAR(m[6], 0.8, 1e-5) && NEAR(m[10], 0, 1e-5));
    CHECK(m[3] == 1 && m[7] == 2 && m[11] == 3);
    for (int a = 0; a < 3; a++)
        for (int b = 0; b < 3; b++) CHECK(NEAR(col_dot(m, a, b), a == b ? 1 : 0, 1e-5));
    float cx = m[4] * m[9] - m[8] * m[5], cy = m[8] * m[1] - m[0] * m[9], cz = m[0] * m[5] - m[4] * m[1];
    CHECK(NEAR(cx, m[2], 1e-5) && NEAR(cy, m[6], 1e-5) && NEAR(cz, m[10], 1e-5));
    // ref along the beam (he faces the object, level): world up is used; still orthonormal, along the beam
    float t2[3] = {1, 2, 13};
    CHECK(nmfx_beam_mtx(from, t2, ref, m, &len) && NEAR(len, 10, 1e-5));
    CHECK(NEAR(m[10], 1, 1e-5));
    for (int a = 0; a < 3; a++)
        for (int b = 0; b < 3; b++) CHECK(NEAR(col_dot(m, a, b), a == b ? 1 : 0, 1e-5));
    // straight up, ref straight up: world x is used
    float up[3] = {0, 1, 0}, t3[3] = {1, 12, 3};
    CHECK(nmfx_beam_mtx(from, t3, up, m, &len) && NEAR(m[6], 1, 1e-5));
    for (int a = 0; a < 3; a++)
        for (int b = 0; b < 3; b++) CHECK(NEAR(col_dot(m, a, b), a == b ? 1 : 0, 1e-5));
    // NULL ref = world up
    CHECK(nmfx_beam_mtx(from, to, NULL, m, &len));
    // too short, too long, not finite: no beam
    float near_[3] = {1.1f, 2, 3}, far_[3] = {1, 2, 3 + NMFX_MAX_LEN + 1}, bad[3] = {NAN, 0, 0};
    CHECK(!nmfx_beam_mtx(from, near_, ref, m, &len));
    CHECK(!nmfx_beam_mtx(from, far_, ref, m, &len));
    CHECK(!nmfx_beam_mtx(from, bad, ref, m, &len));
    CHECK(!nmfx_beam_mtx(bad, to, ref, m, &len));
    float inf[3] = {INFINITY, 0, 0};
    CHECK(!nmfx_beam_mtx(from, inf, ref, m, &len));
}

static void strain_tests(void) {
    float him[3] = {0, 0, 0}, a[3] = {5, 30, 0}, b[3] = {15, 0, 0}, c[3] = {0, -4, 30}, n[3] = {NAN, 0, 0};
    CHECK(nmfx_strain(him, a) == 0);           // (5 m flat: a height does not count here)
    CHECK(NEAR(nmfx_strain(him, b), 0.5, 1e-6));
    CHECK(nmfx_strain(him, c) == 1);           // (30 m: clamped)
    CHECK(nmfx_strain(him, n) == 0);
}

static void held_tests(void) {
    NmfxHeld h;
    memset(&h, 0, sizeof h);
    CHECK(!nmfx_holds(&h, 1000));
    nmfx_heard_core(&h, 0, 0x7012345678ull, 1, 2, 1000);  // (no HashId / no actor: nothing)
    nmfx_heard_core(&h, 0x73d193e2u, 0, 1, 2, 1000);
    CHECK(!nmfx_holds(&h, 1000) && h.h == 0);
    nmfx_heard_core(&h, 0x73d193e2u, 0x7012345678ull, 0x7000001000ull, 77, 1000);
    CHECK(nmfx_holds(&h, 1000) && nmfx_holds(&h, 1000 + NMFX_STALE_MS));
    CHECK(!nmfx_holds(&h, 1000 + NMFX_STALE_MS + 1));  // (no HELD record for 400 ms: he let go)
    CHECK(!nmfx_holds(&h, 999));                       // (a clock before the record: not trusted)
    CHECK(h.actor == 0x7012345678ull && h.unit == 0x7000001000ull && h.id == 77);
    nmfx_heard_core(&h, 0xa888e8d3u, 0x7022222222ull, 3, 4, 1300);  // (another object: he holds that one now)
    CHECK(h.h == 0xa888e8d3u && h.actor == 0x7022222222ull && nmfx_holds(&h, 1600));
    nmfx_heard_core(&h, 0xa888e8d3u, 0x7022222222ull, 3, 4, 0);  // (now 0 is kept as 1: still "heard")
    CHECK(h.held_at == 1);
}

static void hand_tests(void) {
    float feet[3] = {10, 20, 30}, o[3];
    nmfx_hand(feet, 0, NULL, 0.01f, o);  // (yaw 0 faces +z)
    CHECK(NEAR(o[0], 10, 1e-5) && NEAR(o[1], 20 + NMFX_HAND_UP, 1e-5) && NEAR(o[2], 30 + NMFX_HAND_FWD, 1e-5));
    nmfx_hand(feet, (float)M_PI / 2, NULL, 0.01f, o);  // (yaw pi/2 faces +x)
    CHECK(NEAR(o[0], 10 + NMFX_HAND_FWD, 1e-5) && NEAR(o[2], 30, 1e-5));
    float w[3] = {-10, 120, 30};  // (KH cm, x left)
    nmfx_hand(feet, 0, w, 0.01f, o);
    CHECK(NEAR(o[0], 9.9, 1e-5) && NEAR(o[1], 21.2, 1e-5) && NEAR(o[2], 30.3, 1e-5));
    nmfx_hand(feet, 0, w, 0.012f, o);  // (g_k 1.2)
    CHECK(NEAR(o[1], 21.44, 1e-5));
    float wn[3] = {NAN, 0, 0};
    nmfx_hand(feet, 0, wn, 0.01f, o);  // (a bad wrist: the fallback)
    CHECK(NEAR(o[1], 20 + NMFX_HAND_UP, 1e-5));
    // the same frame as net_from_local (sora_net_proto.h): facing +x (yaw pi/2), 1 m to his left = -z
    float wl[3] = {100, 0, 0};
    nmfx_hand(feet, (float)M_PI / 2, wl, 0.01f, o);
    CHECK(NEAR(o[0], 10, 1e-5) && NEAR(o[2], 29, 1e-5));
}

static void mgr_tests(void) {
    uint8_t b[NMFX_SCRATCH];
    memset(b, 0xcc, sizeof b);
    float m[12];
    for (int i = 0; i < 12; i++) m[i] = (float)i;
    nmfx_mgr_fill(b, 0x7031415926ull, 0xdeadbeefu, 0.25f, m);
    uint64_t inst;
    uint32_t id;
    float s, mm[12];
    memcpy(&inst, b + 0x48, 8), memcpy(&id, b + 0x50, 4), memcpy(&s, b + 0x13c, 4), memcpy(mm, b + NMFX_MGR_LEN, 48);
    CHECK(inst == 0x7031415926ull && id == 0xdeadbeefu && s == 0.25f && !memcmp(mm, m, 48));
    CHECK(b[0] == 0 && b[0x47] == 0 && b[0x54] == 0 && b[0x138] == 0);  // (everything else zero: the emit sees no live handle)
    nmfx_mgr_fill(b, 0, 0, 0, NULL);
    int nz = 0;
    for (size_t i = 0; i < sizeof b; i++) nz += b[i] != 0;
    CHECK(nz == 0);  // (emit / kill: no matrix)
    CHECK(NMFX_MGR_LEN >= 0x13c + 4 && NMFX_MGR_LEN % 16 == 0 && NMFX_SCRATCH <= 0x1000);  // (SW_SCRATCH_MAX)
}

int main(void) {
    mtx_tests();
    strain_tests();
    held_tests();
    hand_tests();
    mgr_tests();
    printf("magfx_test: %d / %d passed%s\n", runs - fails, runs, fails ? " (FAILURES)" : "");
    return fails != 0;
}
