// host test for runtime/sora_gotosafe_core.h (s307 gotosafe: the safe goto): the ring spots, the spot test (slope /
// material / footprint edge / height), the order, the failed-stay memo (keep away + the water level) and the stay check,
// plus a small simulator of sora_gotosafe.h's flow (target test -> ring search -> hold over a spot -> drop -> stay check
// -> retries) over fake worlds: flat, slope, deep pond, shallow pond, cliff edge, all-unsafe, a camp-E-like surface he
// falls through into a pond.
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/gotosafe_test.c -o build_h/gotosafe_test.exe
#include <stdio.h>
#include <stdlib.h>
#include "sora_gotosafe_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) fails++, printf("FAIL line %d: %s\n", __LINE__, #c); } while (0)
#define NEAR(a, b, e) (fabsf((a) - (b)) <= (e))

// ---- fake worlds: ground (what the ground ray sees: no water), water surface, and what happens when he stands there
enum { W_FLAT, W_SLOPE, W_POND_DEEP, W_POND_SHALLOW, W_CLIFF, W_STEEP, W_PHANTOM, W_WETMAT, W_CAMPE };
typedef struct { int kind; int nrays; GsfSample last; } World;

// (round 3) camp E as the s307 lab round 2 logged it (copy2_s307.log 288145-288215, gotosafelog 1): the target -619 185 1742
// (ground 177.81, normal 0.78, mat 6) and its 40 ring spots, exactly; off the table (the drop-only rings) the shape the log
// shows: the 178.15 shelf east, the low ground (~172.3) west of x -625. The pond under the shelf: 171.1.
static const struct { int k; float x, z, y, ny; uint32_t mat; } CAMPE[] = {
    {1, -617.50f, 1742.00f, 178.24f, 0.99f, 6},  // safe
    {2, -617.94f, 1743.06f, 178.23f, 1.00f, 1},  // safe
    {3, -619.00f, 1743.50f, 178.19f, 0.99f, 1},  // safe
    {4, -620.06f, 1743.06f, 177.32f, 0.80f, 1},  // slope
    {5, -620.50f, 1742.00f, 176.46f, 0.73f, 6},  // slope
    {6, -620.06f, 1740.94f, 176.36f, 0.66f, 6},  // slope
    {7, -619.00f, 1740.50f, 177.25f, 0.74f, 6},  // slope
    {8, -617.94f, 1740.94f, 178.17f, 0.90f, 6},  // slope (0.90 printed, under 0.90 raw)
    {9, -616.00f, 1742.00f, 178.17f, 1.00f, 1},  // safe
    {10, -616.88f, 1744.12f, 178.16f, 1.00f, 1},  // safe
    {11, -619.00f, 1745.00f, 178.21f, 1.00f, 1},  // safe
    {12, -621.12f, 1744.12f, 176.88f, 0.93f, 6},  // safe
    {13, -622.00f, 1742.00f, 175.52f, 0.82f, 6},  // slope
    {14, -621.12f, 1739.88f, 174.82f, 0.86f, 1},  // slope
    {15, -619.00f, 1739.00f, 176.25f, 0.58f, 6},  // slope
    {16, -616.88f, 1739.88f, 178.18f, 0.97f, 6},  // safe
    {17, -614.00f, 1742.00f, 178.15f, 1.00f, 6},  // safe
    {18, -615.46f, 1745.54f, 178.16f, 1.00f, 6},  // safe
    {19, -619.00f, 1747.00f, 178.14f, 1.00f, 6},  // safe
    {20, -622.54f, 1745.54f, 176.40f, 0.89f, 1},  // slope
    {21, -624.00f, 1742.00f, 174.42f, 0.85f, 1},  // slope
    {22, -622.54f, 1738.46f, 173.83f, 0.93f, 1},  // safe
    {23, -619.00f, 1737.00f, 174.74f, 0.63f, 1},  // slope
    {24, -615.46f, 1738.46f, 177.95f, 0.89f, 6},  // slope
    {25, -611.00f, 1742.00f, 178.16f, 1.00f, 1},  // safe
    {26, -613.34f, 1747.66f, 178.15f, 1.00f, 6},  // safe
    {27, -619.00f, 1750.00f, 178.06f, 1.00f, 6},  // safe
    {28, -624.66f, 1747.66f, 174.54f, 0.83f, 1},  // slope
    {29, -627.00f, 1742.00f, 173.16f, 0.95f, 1},  // safe
    {30, -624.66f, 1736.34f, 172.89f, 0.99f, 1},  // safe
    {31, -619.00f, 1734.00f, 173.71f, 0.87f, 6},  // slope
    {32, -613.34f, 1736.34f, 177.34f, 0.95f, 1},  // safe
    {33, -607.00f, 1742.00f, 178.15f, 1.00f, 1},  // safe
    {34, -610.51f, 1750.49f, 178.16f, 1.00f, 6},  // safe
    {35, -619.00f, 1754.00f, 178.05f, 0.99f, 6},  // safe
    {36, -627.49f, 1750.49f, 173.26f, 0.95f, 1},  // safe
    {37, -631.00f, 1742.00f, 172.40f, 0.99f, 2},  // safe
    {38, -627.49f, 1733.51f, 172.27f, 1.00f, 1},  // safe
    {39, -619.00f, 1730.00f, 172.74f, 0.97f, 6},  // safe
    {40, -610.51f, 1733.51f, 175.44f, 0.72f, 1},  // slope
};
#define CAMPE_N (int)(sizeof CAMPE / sizeof CAMPE[0])
static const float CAMPE_TGT[3] = {-619.0f, 185.0f, 1742.0f};
static GsfSample w_campe(float x, float z) {
    if (fabsf(x - CAMPE_TGT[0]) < 0.05f && fabsf(z - CAMPE_TGT[2]) < 0.05f) return (GsfSample){true, 177.81f, 0.78f, 6};
    for (int i = 0; i < CAMPE_N; i++)
        if (fabsf(x - CAMPE[i].x) < 0.02f && fabsf(z - CAMPE[i].z) < 0.02f) {
            GsfSample s = {true, CAMPE[i].y, CAMPE[i].ny, CAMPE[i].mat};
            if (CAMPE[i].k == 8) s.ny = 0.899f;  // (logged "0.90 -> slope")
            return s;
        }
    return x <= -625.0f ? (GsfSample){true, 172.3f, 1.0f, 1} : (GsfSample){true, 178.15f, 1.0f, 6};
}

static GsfSample w_ground(const World *w, float x, float z) {
    GsfSample s = {true, 100.0f, 1.0f, 1};  // soil
    float r = sqrtf(x * x + z * z);
    switch (w->kind) {
    case W_CAMPE:
        return w_campe(x, z);
    case W_SLOPE:  // x < 2: a 0.78 slope rising to x = 2, then flat
        if (x < 2) s.y = 100 + 0.8f * x, s.ny = 0.78f;
        else s.y = 101.6f;
        break;
    case W_POND_DEEP:    // r < 6.5: flat bed at 95 under water at 100; shore at 100.5
    case W_POND_SHALLOW: // the same with the bed at 97.5
        if (r < 6.5f) s.y = w->kind == W_POND_DEEP ? 95.0f : 97.5f;
        else s.y = 100.5f;
        break;
    case W_CLIFF:  // plateau at 100 for x < 0.3, the cliff foot at 80
        if (x >= 0.3f) s.y = 80.0f;
        break;
    case W_STEEP:
        s.ny = 0.7f, s.y = 100 + 0.9f * x;
        break;
    case W_PHANTOM:  // camp E: r < 10 a flat surface at 178 the ray sees but Link falls through into a pond (171.1);
        s.y = r < 10 ? 178.0f : 172.0f;  // farther out real dry ground at 172; the target itself is a 0.78 slope
        if (r < 0.2f) s.ny = 0.78f;
        break;
    case W_WETMAT:  // the target hit is material Water (a wet floor), dry soil 1.5 m away
        if (r < 1.0f) s.mat = 8;
        break;
    }
    return s;
}
static float w_water(const World *w, float x, float z) {  // the water surface, -10000 = dry
    float r = sqrtf(x * x + z * z);
    if ((w->kind == W_POND_DEEP || w->kind == W_POND_SHALLOW) && r < 6.5f) return 100.0f;
    if (w->kind == W_PHANTOM && r < 10) return 171.1f;
    if (w->kind == W_CAMPE) return 171.1f;  // (the pond under the shelf, and west of it: below every ground in the table)
    return -10000.0f;
}
static GsfSample w_ray(void *ctx, float x, float top, float bot, float z) {
    World *w = ctx;
    w->nrays++;
    // camp E: the table has the spots, not the ground 0.6 m around them; a footprint ray (from y + 1.5 to y - 3, right after
    // its spot's ray) sees its spot's sample (the logged "safe" spots all passed their real footprints)
    if (w->kind == W_CAMPE && fabsf(top - bot - 4.5f) < 1e-3f) return w->last;
    GsfSample s = w_ground(w, x, z);
    if (w->kind == W_CAMPE) w->last = s;
    if (s.y > top || s.y < bot) s.hit = false;
    return s;
}

// ---- the flow of sora_gotosafe.h, without the game (one frame = one call there; here straight through)
typedef struct {
    int ok, tries, fallback, why0, cur_ring, cur_deg, stays_failed, last_stay;
    float at[3];
    float cur_rr;      // the ring radius he ended on (m)
    int ncand, nsafe0; // the last list's size, the first list's safe spots
    float tried[8][3]; // each spot he was put on (the first + retries)
    int ntried;
} SimOut;

// where he ends after standing at (x, ground y) for the stay: returns the stay result + the body position
static int sim_stay(const World *w, const GsfCfg *c, float x, float gy, float z, float body[3], float *water_y) {
    float placed[3] = {x, gy + 0.1f, z};
    float wy = w_water(w, x, z);
    *water_y = -10000.0f;
    body[0] = x, body[1] = placed[1], body[2] = z;
    bool swim = false;
    float depth = 0;
    if (w->kind == W_PHANTOM && gy > 177) body[1] = wy, swim = true;  // falls through, then swims
    else if (w->kind == W_CAMPE && fabsf(gy - 178.15f) < 0.3f) body[1] = wy, swim = true;  // (the coordinator's model: the shelf)
    else if (wy > gy) depth = wy - gy, swim = depth > 0.8f;              // wading / swimming (Link swims at ~0.8)
    if (w->kind == W_STEEP) body[0] += 4.0f, body[1] -= 3.6f;           // slides down the 0.7 slope
    if (swim || depth > 0.02f) *water_y = wy;
    // samples every 100 ms: the first 300 ms he is still on the spot (the slide / fall has not started), then where he ends
    int r = GSF_STAY_WAIT;
    for (int ms = 0; ms <= c->stay_ms + 100 && r == GSF_STAY_WAIT; ms += 100) {
        float now[3] = {body[0], body[1], body[2]};
        if (ms < 300) now[0] = placed[0], now[1] = ms == 0 ? placed[1] + 3.9f : placed[1], now[2] = placed[2];  // (ms 0: still held above)
        r = gsf_stay_eval(c, placed, now, ms >= 300 && swim, ms >= 300 ? depth : 0, ms);
    }
    return r;
}

static SimOut sim_goto(World *w, const GsfCfg *c, const float tgt[3]) {
    SimOut o = {0};
    o.cur_ring = -1;
    GsfCand cand[GSF_MAX_CANDS];
    int n = 0, ci = 0;
    bool built = false, ext_built = false;
    GsfMemo memo;
    gsf_memo_init(&memo);
    GsfSample s0 = w_ray(w, tgt[0], tgt[1] + 44, tgt[1] - 76, tgt[2]);
    float ref_y = s0.hit ? s0.y : tgt[1];
    float spot[3] = {tgt[0], ref_y, tgt[2]};
    int cur = -1;
    // drop test at the target: the spot test + held in water (the held spot is 4 m above the ground)
    int why = gsf_test_spot(c, w_ray, w, tgt[0], tgt[2], &s0, ref_y, false);
    if (w_water(w, tgt[0], tgt[2]) > ref_y + 4.0f) why |= GSF_WET;
    o.why0 = why;
    for (int guard = 0; guard < 200; guard++) {
        if (why) {  // not safe at the drop: the next ring spot (search first)
            if (!built) {
                for (int k = 1; k < gsf_nspots(c); k++) cand[n++] = gsf_eval_spot(c, w_ray, w, tgt, ref_y, k, tgt[1] + 44, tgt[1] - 76, NULL);
                gsf_sort(cand, n), built = true;
                o.ncand = n;
                for (int i = 0; i < n; i++) o.nsafe0 += !cand[i].why;
            }
            int i = gsf_next(cand, n, &ci, &memo, c);
            if (i < 0) { o.fallback = 1; }  // the old drop right here
            else {
                cur = i, spot[0] = cand[i].x, spot[1] = cand[i].y, spot[2] = cand[i].z;
                GsfSample s = w_ray(w, spot[0], spot[1] + 44, spot[1] - 76, spot[2]);
                why = gsf_test_spot(c, w_ray, w, spot[0], spot[2], &s, ref_y, true);
                if (w_water(w, spot[0], spot[2]) > s.y + 4.0f) why |= GSF_WET;
                spot[1] = s.y;
                continue;
            }
        }
        float body[3], wy;
        int r = sim_stay(w, c, spot[0], spot[1], spot[2], body, &wy);
        if (o.ntried < 8) o.tried[o.ntried][0] = spot[0], o.tried[o.ntried][1] = spot[1], o.tried[o.ntried][2] = spot[2], o.ntried++;
        o.at[0] = body[0], o.at[1] = body[1], o.at[2] = body[2];
        o.cur_ring = cur >= 0 ? cand[cur].ring : -1, o.cur_deg = cur >= 0 ? cand[cur].deg : 0, o.cur_rr = cur >= 0 ? cand[cur].rr : 0;
        if (r == GSF_STAY_OK) { o.ok = 1; return o; }
        o.stays_failed++, o.last_stay = r;
        float placed[3] = {spot[0], spot[1] + 0.1f, spot[2]};
        gsf_memo_add(&memo, c, placed, r, wy);
        if (o.tries >= c->tries) return o;
        if (r == GSF_STAY_DROP && c->nr_ext > 0 && !ext_built) {  // (as gsf_stay_tick: a drop = a new search with the drop rings)
            n = 0, ci = 0;
            for (int k = 1; k < gsf_nspots_ext(c, true); k++) cand[n++] = gsf_eval_spot(c, w_ray, w, tgt, ref_y, k, tgt[1] + 44, tgt[1] - 76, NULL);
            gsf_sort(cand, n), built = ext_built = true;
            o.ncand = n;
        }
        if (!built) {
            for (int k = 1; k < gsf_nspots(c); k++) cand[n++] = gsf_eval_spot(c, w_ray, w, tgt, ref_y, k, tgt[1] + 44, tgt[1] - 76, NULL);
            gsf_sort(cand, n), built = true;
            o.ncand = n;
        }
        int i = gsf_next(cand, n, &ci, &memo, c);
        if (i < 0) return o;  // gave up
        o.tries++, o.fallback = 0;
        cur = i, spot[0] = cand[i].x, spot[1] = cand[i].y, spot[2] = cand[i].z;
        GsfSample s = w_ray(w, spot[0], spot[1] + 44, spot[1] - 76, spot[2]);
        why = gsf_test_spot(c, w_ray, w, spot[0], spot[2], &s, ref_y, true);
        if (w_water(w, spot[0], spot[2]) > s.y + 4.0f) why |= GSF_WET;
        spot[1] = s.y;
    }
    return o;
}

static void unit_tests(void) {
    GsfCfg c;
    gsf_cfg_default(&c);
    CHECK(c.nr == 5 && c.dirs == 8 && gsf_nspots(&c) == 41 && NEAR(c.n_min, 0.9f, 1e-6f));
    float t[3] = {10, 50, -20}, x, z;
    int ring, deg;
    gsf_spot(&c, t, 0, &x, &z, &ring, &deg);
    CHECK(x == 10 && z == -20 && ring == -1);
    gsf_spot(&c, t, 1, &x, &z, &ring, &deg);
    CHECK(NEAR(x, 11.5f, 1e-4f) && NEAR(z, -20, 1e-4f) && ring == 0 && deg == 0);
    gsf_spot(&c, t, 3, &x, &z, &ring, &deg);  // ring 0 dir 2 = 90 deg = +z
    CHECK(NEAR(x, 10, 1e-4f) && NEAR(z, -18.5f, 1e-4f) && deg == 90);
    gsf_spot(&c, t, 1 + 8 * 4 + 4, &x, &z, &ring, &deg);  // ring 4 (12 m) dir 4 = 180
    CHECK(ring == 4 && deg == 180 && NEAR(x, -2, 1e-3f) && NEAR(z, -20, 1e-3f));

    GsfSample ok = {true, 100, 0.95f, 1}, slope = {true, 100, 0.78f, 1}, wet = {true, 100, 1, 8}, lava = {true, 100, 1, 11}, miss = {0};
    CHECK(gsf_classify(&c, &ok, NULL, 0, 100, true) == 0);
    CHECK(gsf_classify(&c, &slope, NULL, 0, 100, true) == GSF_SLOPE);
    CHECK(gsf_classify(&c, &wet, NULL, 0, 100, true) == GSF_MAT);
    CHECK(gsf_classify(&c, &lava, NULL, 0, 100, true) == GSF_MAT);
    CHECK(gsf_classify(&c, &miss, NULL, 0, 100, true) == GSF_NOHIT);
    CHECK(gsf_classify(&c, &ok, NULL, 0, 90, true) == GSF_DY);   // 10 m above the target's ground (limit 8)
    CHECK(gsf_classify(&c, &ok, NULL, 0, 90, false) == 0);       // (the target itself: no height limit)
    GsfSample fp[4] = {{true, 100.2f, 1, 1}, {true, 99.7f, 1, 1}, {true, 100, 1, 1}, {true, 100.4f, 1, 1}};
    CHECK(gsf_classify(&c, &ok, fp, 4, 100, true) == 0);
    fp[2].y = 98.0f;
    CHECK(gsf_classify(&c, &ok, fp, 4, 100, true) == GSF_EDGE);
    fp[2].hit = false, fp[2].y = 100;
    CHECK(gsf_classify(&c, &ok, fp, 4, 100, true) == GSF_EDGE);
    GsfSample nan_s = {true, NAN, 1, 1};
    CHECK(gsf_classify(&c, &nan_s, NULL, 0, 100, true) == GSF_NOHIT);
    c.mat_mask = 0;
    CHECK(gsf_classify(&c, &wet, NULL, 0, 100, true) == 0);  // (gotosafemat 0: materials ignored)
    gsf_cfg_default(&c);

    char b[64];
    CHECK(!strcmp(gsf_why_txt(0, b, sizeof b), "safe"));
    CHECK(!strcmp(gsf_why_txt(GSF_SLOPE | GSF_WET, b, sizeof b), "slope+water"));
    CHECK(!strcmp(gsf_why_txt(GSF_NOHIT, b, sizeof b), "no ground"));
    CHECK(!strcmp(gsf_stay_txt(GSF_STAY_DROP), "drop") && !strcmp(gsf_stay_txt(99), "?"));

    // order: safe before unsafe, nearer first, flatter on a tie, stable
    GsfCand k[5] = {
        {.x = 1, .d = 5, .ny = 0.95f, .why = 0}, {.x = 2, .d = 1, .ny = 0.7f, .why = GSF_SLOPE},
        {.x = 3, .d = 3, .ny = 0.92f, .why = 0}, {.x = 4, .d = 3, .ny = 0.99f, .why = 0}, {.x = 5, .d = 5, .ny = 0.95f, .why = 0}};
    gsf_sort(k, 5);
    CHECK(k[0].x == 4 && k[1].x == 3 && k[2].x == 1 && k[3].x == 5 && k[4].x == 2);

    // memo: keep away from failed spots (sep / sep_drop) and from ground below the water met
    GsfMemo m;
    gsf_memo_init(&m);
    GsfCand a = {.x = 2, .z = 0, .y = 100}, far_ = {.x = 20, .z = 0, .y = 100};
    CHECK(!gsf_memo_skip(&m, &c, &a));
    float pl[3] = {0, 100.1f, 0};
    gsf_memo_add(&m, &c, pl, GSF_STAY_DRIFT, -10000);
    CHECK(gsf_memo_skip(&m, &c, &a) && !gsf_memo_skip(&m, &c, &far_) && m.wet_y < -1e8f);
    gsf_memo_init(&m);
    gsf_memo_add(&m, &c, pl, GSF_STAY_DROP, -10000);  // after a drop: 10 m around
    GsfCand b9 = {.x = 9, .y = 105}, b11 = {.x = 11, .y = 105}, b11s = {.x = 11, .y = 100.2f};  // (b11s: the ground he fell through)
    CHECK(gsf_memo_skip(&m, &c, &b9) && !gsf_memo_skip(&m, &c, &b11) && gsf_memo_skip(&m, &c, &b11s));
    gsf_memo_init(&m);
    gsf_memo_add(&m, &c, pl, GSF_STAY_SWIM, 100.0f);
    GsfCand low = {.x = 20, .y = 100.2f}, high = {.x = 20, .y = 100.4f};
    CHECK(gsf_memo_skip(&m, &c, &low) && !gsf_memo_skip(&m, &c, &high) && m.wet_y == 100.0f);
    gsf_memo_add(&m, &c, pl, GSF_STAY_SWIM, -10000);  // (no surface read: the level stays)
    CHECK(m.wet_y == 100.0f);
    gsf_memo_add(&m, &c, pl, GSF_STAY_DROP, 101.0f);  // (a drop that ended in water raises it too)
    CHECK(m.wet_y == 101.0f && m.f[2].r == c.sep_drop);
    m.wet_y = 100.0f;
    CHECK(m.wet_y == 100.0f && m.n == 3);
    for (int i = 0; i < 20; i++) gsf_memo_add(&m, &c, pl, GSF_STAY_DRIFT, -10000);
    CHECK(m.n == GSF_MAX_FAILS);  // (bounded)

    // gsf_next walks the sorted list, skips memo'd ones, stops at the first unsafe
    GsfCand L[4] = {{.x = 1, .y = 100, .why = 0}, {.x = 20, .y = 100, .why = 0}, {.x = 30, .y = 100, .why = GSF_SLOPE}, {.x = 40, .y = 100, .why = 0}};
    gsf_memo_init(&m);
    int ci = 0;
    CHECK(gsf_next(L, 4, &ci, &m, &c) == 0 && ci == 1);
    CHECK(gsf_next(L, 4, &ci, &m, &c) == 1 && ci == 2);
    CHECK(gsf_next(L, 4, &ci, &m, &c) == -1);
    ci = 0;
    gsf_memo_add(&m, &c, pl, GSF_STAY_DRIFT, -10000);  // (0,0) fails: L[0] at 1 m is skipped
    CHECK(gsf_next(L, 4, &ci, &m, &c) == 1);

    // stay check
    float P[3] = {0, 100.1f, 0}, B[3] = {0, 100.0f, 0}, held[3] = {0, 104.0f, 0};
    CHECK(gsf_stay_eval(&c, P, held, false, 0, 0) == GSF_STAY_WAIT);  // (the drop move not landed yet: still above)
    CHECK(gsf_stay_eval(&c, P, B, false, 0, 500) == GSF_STAY_WAIT);
    CHECK(gsf_stay_eval(&c, P, B, false, 0, 2000) == GSF_STAY_OK);
    CHECK(gsf_stay_eval(&c, P, B, true, 0, 300) == GSF_STAY_SWIM && gsf_stay_eval(&c, P, B, true, 0, 100) == GSF_STAY_WAIT);  // (nothing judged before judge_ms)
    CHECK(gsf_stay_eval(&c, P, B, false, 0.7f, 300) == GSF_STAY_WATER);
    CHECK(gsf_stay_eval(&c, P, B, false, 0.5f, 2000) == GSF_STAY_OK);  // (wading 0.5 m is fine)
    float drift[3] = {2.5f, 100, 0}, drop[3] = {0, 98.4f, 0}, rise[3] = {0, 104, 0};
    CHECK(gsf_stay_eval(&c, P, drift, false, 0, 300) == GSF_STAY_DRIFT);
    CHECK(gsf_stay_eval(&c, P, drop, false, 0, 300) == GSF_STAY_DROP);
    CHECK(gsf_stay_eval(&c, P, drop, true, 1.0f, 300) == GSF_STAY_DROP);  // (fell through into water: a drop, not a swim)
    CHECK(gsf_stay_eval(&c, P, rise, false, 0, 2000) == GSF_STAY_OK);  // (up is not a failure: the move lands from above)
}

static void world_tests(void) {
    GsfCfg c;
    gsf_cfg_default(&c);
    float tgt[3] = {0, 100, 0};
    World w = {.kind = W_FLAT};
    SimOut o = sim_goto(&w, &c, tgt);
    CHECK(o.ok && o.tries == 0 && o.why0 == 0 && o.cur_ring == -1 && !o.fallback && w.nrays == 5);  // (1 + 4 footprint rays)
    printf("flat: ok %d tries %d rays %d\n", o.ok, o.tries, w.nrays);

    w = (World){.kind = W_SLOPE};
    o = sim_goto(&w, &c, tgt);
    CHECK(o.ok && o.tries == 0 && (o.why0 & GSF_SLOPE) && o.cur_ring == 1 && o.cur_deg == 0 && NEAR(o.at[0], 3, 0.01f));
    printf("slope: ok %d why0 %d ring %d dir %d at %.2f %.2f %.2f rays %d\n", o.ok, o.why0, o.cur_ring, o.cur_deg, o.at[0], o.at[1], o.at[2], w.nrays);

    w = (World){.kind = W_POND_DEEP};  // water 5 m over the bed: held in water at the target and over the pond spots
    o = sim_goto(&w, &c, tgt);
    CHECK(o.ok && o.tries == 0 && (o.why0 & GSF_WET) && o.cur_ring == 3 && sqrtf(o.at[0] * o.at[0] + o.at[2] * o.at[2]) > 6.5f && NEAR(o.at[1], 100.6f, 0.01f));
    printf("deep pond: ok %d why0 %d ring %d at %.2f %.2f %.2f\n", o.ok, o.why0, o.cur_ring, o.at[0], o.at[1], o.at[2]);

    w = (World){.kind = W_POND_SHALLOW};  // 2.5 m of water: not held in it, the bed looks safe -> swim -> the water level rule
    o = sim_goto(&w, &c, tgt);
    CHECK(o.ok && o.tries == 1 && o.why0 == 0 && o.stays_failed == 1 && o.cur_ring == 3 && NEAR(o.at[1], 100.6f, 0.01f));
    printf("shallow pond: ok %d tries %d ring %d at %.2f %.2f %.2f\n", o.ok, o.tries, o.cur_ring, o.at[0], o.at[1], o.at[2]);
    c.dry_up = 100;  // (no ground is ever dry enough: the retries give up)
    w = (World){.kind = W_POND_SHALLOW};
    o = sim_goto(&w, &c, tgt);
    CHECK(!o.ok && o.tries == 0 && o.last_stay == GSF_STAY_SWIM);
    gsf_cfg_default(&c);

    w = (World){.kind = W_CLIFF};
    o = sim_goto(&w, &c, tgt);
    CHECK(o.ok && o.tries == 0 && (o.why0 & GSF_EDGE) && o.cur_ring == 0 && o.at[0] < 0 && NEAR(o.at[1], 100.1f, 0.01f));
    printf("cliff edge: ok %d why0 %d ring %d dir %d at %.2f %.2f %.2f\n", o.ok, o.why0, o.cur_ring, o.cur_deg, o.at[0], o.at[1], o.at[2]);

    w = (World){.kind = W_STEEP};  // nothing flat: the old drop on the target, he slides, no spot to retry: gave up
    o = sim_goto(&w, &c, tgt);
    CHECK(!o.ok && o.fallback && o.tries == 0 && o.cur_ring == -1 && (o.why0 & GSF_SLOPE) && o.last_stay == GSF_STAY_DROP);
    printf("all unsafe: ok %d fallback %d last stay %s\n", o.ok, o.fallback, gsf_stay_txt(o.last_stay));

    float te[3] = {0, 185, 0};  // camp E: a 0.78 target, flat ring spots on a surface he falls through, real ground past 10 m
    w = (World){.kind = W_PHANTOM};
    o = sim_goto(&w, &c, te);
    CHECK(o.ok && o.tries == 1 && o.stays_failed == 1 && o.cur_ring == 4 && NEAR(o.at[1], 172.1f, 0.01f));
    printf("camp E like: ok %d tries %d ring %d at %.2f %.2f %.2f rays %d\n", o.ok, o.tries, o.cur_ring, o.at[0], o.at[1], o.at[2], w.nrays);
    c.sep_drop = 3, c.drop_dy = 0, c.nr_ext = 0;  // (round 2: a small keep-away after a drop, no drop memory: every retry
    w = (World){.kind = W_PHANTOM};                     //  lands on the same surface, gives up after 3)
    o = sim_goto(&w, &c, te);
    CHECK(!o.ok && o.tries == 3 && o.stays_failed == 4 && o.last_stay == GSF_STAY_DROP);
    c.drop_dy = 0.3f;  // (round 3: the fell-through ground's height alone keeps the retry off that surface)
    w = (World){.kind = W_PHANTOM};
    o = sim_goto(&w, &c, te);
    CHECK(o.ok && o.tries == 1 && NEAR(o.at[1], 172.1f, 0.01f));
    gsf_cfg_default(&c);
    c.tries = 0;  // (no retries: one stay check, then the line)
    w = (World){.kind = W_PHANTOM};
    o = sim_goto(&w, &c, te);
    CHECK(!o.ok && o.tries == 0 && o.stays_failed == 1);
    gsf_cfg_default(&c);

    w = (World){.kind = W_WETMAT};
    o = sim_goto(&w, &c, tgt);
    CHECK(o.ok && (o.why0 & GSF_MAT) && o.cur_ring == 0);
    c.mat_mask = 0;
    w = (World){.kind = W_WETMAT};
    o = sim_goto(&w, &c, tgt);
    CHECK(o.ok && o.why0 == 0 && o.cur_ring == -1);
    gsf_cfg_default(&c);

    // ray budget of a full search with footprints: 40 spots x (1 + 4) at most
    w = (World){.kind = W_SLOPE};
    GsfCand cand[GSF_MAX_CANDS];
    int n = 0;
    for (int k = 1; k < gsf_nspots(&c); k++) cand[n++] = gsf_eval_spot(&c, w_ray, &w, tgt, 100, k, 144, 24, NULL);
    CHECK(n == 40 && w.nrays <= 200);
    printf("search rays (slope): %d for %d spots\n", w.nrays, n);
    // a wider config stays inside the arrays (the live keys allow at most 5 rings + 3 drop rings, 16 directions)
    c.nr = GSF_EXT0, c.nr_ext = GSF_MAX_RINGS - GSF_EXT0, c.dirs = GSF_MAX_DIRS;
    for (int i = 0; i < GSF_MAX_RINGS; i++) c.radii[i] = 1.5f * (float)(i + 1);
    CHECK(gsf_nspots_ext(&c, true) == GSF_MAX_CANDS && gsf_nspots(&c) < GSF_MAX_CANDS);
    gsf_spot(&c, tgt, GSF_MAX_CANDS - 1, &(float){0}, &(float){0}, &(int){0}, &(int){0});
    CHECK(gsf_ring_r(&c, GSF_MAX_RINGS - 1) == c.radii[GSF_MAX_RINGS - 1] && gsf_ring_r(&c, GSF_MAX_RINGS) == 0);
}

// (round 3) camp E from the lab log: the drop memory + the drop-only rings (coordinator: "After a failed stay by 'drop'
// (fell through), widen the next ring search ... remember the fell-through surface height"), in the coordinator's model
// (the 178.15 shelf is a surface he falls through; see the landing settle below for what round 2's numbers say instead)
static void campe_tests(void) {
    GsfCfg c;
    gsf_cfg_default(&c);
    World w = {.kind = W_CAMPE};
    // round 2 as it ran (no drop memory, no drop rings): the log's spots in the log's order. (The lab's 4th spot, -619 172.74
    // 1730, is low ground, not the shelf: in this model it holds; in the lab it "dropped" 2.08 m in 62 ms all the same and the
    // goto GAVE UP: the dip on release, not the shelf - see land_tests.)
    c.drop_dy = 0, c.nr_ext = 0;
    SimOut o = sim_goto(&w, &c, CAMPE_TGT);
    CHECK(o.ncand == 40 && o.nsafe0 == 25);  // = "ring search done: 25 of 40 spots safe"
    CHECK(o.ok && o.tries == 3 && o.stays_failed == 3 && o.ntried == 4);
    CHECK(NEAR(o.tried[0][0], -619.00f, 0.01f) && NEAR(o.tried[0][2], 1743.50f, 0.01f));  // "held over ring spot 1.5 m dir 90"
    CHECK(NEAR(o.tried[1][0], -619.00f, 0.01f) && NEAR(o.tried[1][2], 1754.00f, 0.01f));  // "retry 1/3 ... (-619.00 178.05 1754.00)"
    CHECK(NEAR(o.tried[2][0], -607.00f, 0.01f) && NEAR(o.tried[2][2], 1742.00f, 0.01f));  // "retry 2/3 ... (-607.00 178.15 1742.00)"
    CHECK(NEAR(o.tried[3][0], -619.00f, 0.01f) && NEAR(o.tried[3][2], 1730.00f, 0.01f));  // "retry 3/3 ... (-619.00 172.74 1730.00)"
    printf("camp E round 2: ok %d tries %d spots %.2f %.2f | %.2f %.2f | %.2f %.2f | %.2f %.2f\n", o.ok, o.tries, o.tried[0][0], o.tried[0][2],
           o.tried[1][0], o.tried[1][2], o.tried[2][0], o.tried[2][2], o.tried[3][0], o.tried[3][2]);
    // round 3 (defaults): the drop at 178.19 -> a search with the drop rings (64 spots), every 178.15 +- 0.3 spot and every spot
    // within 10 m skipped -> the low ground 12 m out (ring 12 dir 135, 173.26: the nearest left), OK on the first retry
    gsf_cfg_default(&c);
    w = (World){.kind = W_CAMPE};
    o = sim_goto(&w, &c, CAMPE_TGT);
    CHECK(o.ok && o.tries == 1 && o.stays_failed == 1 && o.ncand == 64);
    CHECK(NEAR(o.cur_rr, 12.0f, 1e-3f) && o.cur_deg == 135 && NEAR(o.tried[1][1], 173.26f, 0.01f) && NEAR(o.at[1], 173.36f, 0.01f));
    printf("camp E round 3: ok %d tries %d spots %d, ring %.1f dir %d at %.2f %.2f %.2f\n", o.ok, o.tries, o.ncand, o.cur_rr, o.cur_deg,
           o.at[0], o.at[1], o.at[2]);
    // the drop memory on its own (no drop rings) picks the same spot; the drop rings on their own (no height memory) do not
    // help here (the nearest spot past 10 m is the shelf again: -619 1754): the height memory is the part that matters
    c.nr_ext = 0;
    w = (World){.kind = W_CAMPE};
    o = sim_goto(&w, &c, CAMPE_TGT);
    CHECK(o.ok && o.tries == 1 && o.cur_deg == 135 && NEAR(o.cur_rr, 12.0f, 1e-3f));
    gsf_cfg_default(&c);
    c.drop_dy = 0;
    w = (World){.kind = W_CAMPE};
    o = sim_goto(&w, &c, CAMPE_TGT);
    CHECK(o.ntried >= 2 && NEAR(o.tried[1][0], -619.00f, 0.01f) && NEAR(o.tried[1][2], 1754.00f, 0.01f));
    // everything near (rings 1.5-12) ruled out -> the drop rings carry it: 20 m west, the low ground (172.3)
    gsf_cfg_default(&c);
    c.sep_drop = 25;
    w = (World){.kind = W_CAMPE};
    o = sim_goto(&w, &c, CAMPE_TGT);
    CHECK(o.ok && o.tries == 1 && NEAR(o.cur_rr, 30.0f, 1e-3f) && NEAR(o.at[1], 172.4f, 0.01f) && o.at[0] <= -625);
    printf("camp E, 25 m keep-away: ok %d ring %.1f dir %d at %.2f %.2f %.2f\n", o.ok, o.cur_rr, o.cur_deg, o.at[0], o.at[1], o.at[2]);
    // the ring radii of a drop search: 1.5 3 5 8 12 then 20 30 45
    gsf_cfg_default(&c);
    CHECK(gsf_ring_r(&c, 4) == 12.0f && gsf_ring_r(&c, 5) == 20.0f && gsf_ring_r(&c, 6) == 30.0f && gsf_ring_r(&c, 7) == 45.0f && gsf_ring_r(&c, 8) == 0);
    CHECK(gsf_nspots(&c) == 41 && gsf_nspots_ext(&c, false) == 41 && gsf_nspots_ext(&c, true) == 65);
    // the memo's drop height
    GsfMemo m;
    gsf_memo_init(&m);
    float pl[3] = {-619.0f, 178.29f, 1743.5f};
    gsf_memo_add(&m, &c, pl, GSF_STAY_DROP, 171.1f);
    GsfCand shelf = {.x = -580, .z = 1742, .y = 178.05f}, low = {.x = -580, .z = 1742, .y = 177.85f}, hi = {.x = -580, .z = 1742, .y = 178.50f};
    CHECK(m.ndrop == 1 && NEAR(m.drop_y[0], 178.19f, 1e-4f) && gsf_memo_skip(&m, &c, &shelf) && !gsf_memo_skip(&m, &c, &low) && !gsf_memo_skip(&m, &c, &hi));
    gsf_memo_add(&m, &c, pl, GSF_STAY_SWIM, -10000);  // (only a drop is remembered as a height)
    CHECK(m.ndrop == 1);
}

// (round 3) held in water: the reading counts only when the surface read is not far below the body, and after wet_frames
// frames over the held spot or once a dry reading came. Lab round 2 copy2: started swimming (pond 171.1), held 4 m over the
// loot spot (ground 238.65): "held in water (depth 0.84)" on the first frame.
static void wet_gate_tests(void) {
    GsfCfg c;
    gsf_cfg_default(&c);
    GsfWet w;
    gsf_wet_reset(&w, true);
    // copy2's reading: depth 0.84, surface 171.1 (the pond he left), body 242.65 -> never counts, however long
    bool any = false;
    for (int f = 0; f < 100; f++) any |= gsf_wet_gate(&w, &c, true, true, 171.1f, 242.65f);
    CHECK(!any);
    // only the swim word (no surface read): not on the first frames, counts after wet_frames frames over the spot
    gsf_wet_reset(&w, true);
    int first = -1;
    for (int f = 0; f < 40 && first < 0; f++)
        if (gsf_wet_gate(&w, &c, true, true, -10000.0f, 242.65f)) first = f + 1;
    CHECK(first == c.wet_frames);
    // not over the spot (the body still on its way): the count restarts
    gsf_wet_reset(&w, true);
    for (int f = 0; f < 10; f++) gsf_wet_gate(&w, &c, true, true, -10000.0f, 100);
    CHECK(!gsf_wet_gate(&w, &c, false, true, -10000.0f, 100) && w.over == 0);
    for (int f = 0; f < 10; f++) CHECK(!gsf_wet_gate(&w, &c, true, true, -10000.0f, 100));
    // a dry reading first: the next wet one counts at once (a real pond under the held spot)
    gsf_wet_reset(&w, true);
    CHECK(!gsf_wet_gate(&w, &c, true, false, -10000.0f, 104) && w.dry_seen);
    CHECK(gsf_wet_gate(&w, &c, true, true, 105.0f, 104));
    // a deep pond (the surface over the held body): counts after wet_frames, or at once after a dry reading
    gsf_wet_reset(&w, true);
    first = -1;
    for (int f = 0; f < 40 && first < 0; f++)
        if (gsf_wet_gate(&w, &c, true, true, 105.0f, 104.0f)) first = f + 1;
    CHECK(first == c.wet_frames);
    CHECK(gsf_wet_gate(&w, &c, true, true, 103.5f, 104.0f));   // (surface 0.5 under the body: within wet_below 1 m)
    CHECK(!gsf_wet_gate(&w, &c, true, true, 102.9f, 104.0f));  // (1.1 m under: the old pond's)
    // a retarget keeps "dry seen", a new goto forgets it
    gsf_wet_reset(&w, true);
    gsf_wet_gate(&w, &c, true, false, -10000.0f, 104);
    gsf_wet_reset(&w, false);
    CHECK(w.dry_seen && w.over == 0 && gsf_wet_gate(&w, &c, true, true, -10000.0f, 104));
    gsf_wet_reset(&w, true);
    CHECK(!w.dry_seen && !gsf_wet_gate(&w, &c, true, true, -10000.0f, 104));
    c.wet_frames = 0;  // (gotosafewetf 0: no wait, round 2's behaviour for readings with no surface)
    gsf_wet_reset(&w, true);
    CHECK(gsf_wet_gate(&w, &c, true, true, -10000.0f, 104));
}

// (round 3) the landing settle: lab round 2's failed stays were all a dip of 1.64-2.9 m in the first sample after DONE
// (0-63 ms; camp W: then no floor under him for 40 m = under the terrain); a drop = > 1.5 m below the spot. Released at that
// speed one frame = a "drop"; settling at 2 u/s it is 7 cm. The settle ends on the game's ground state (3 frames in a row,
// after 250 ms) or after 1000 ms. Nothing is judged before judge_ms (300): a dip that comes back up is not a failure.
static void land_tests(void) {
    GsfCfg c;
    gsf_cfg_default(&c);
    float P[3] = {-957.10f, 238.77f, 1966.80f}, dip[3] = {-957.10f, 236.56f, 1966.80f};  // copy2 loot, "after 47 ms (drop)"
    CHECK(gsf_stay_raw(&c, P, dip, false, 0) == GSF_STAY_DROP && gsf_stay_eval(&c, P, dip, false, 0, 47) == GSF_STAY_WAIT);
    CHECK(gsf_stay_eval(&c, P, dip, false, 0, 300) == GSF_STAY_DROP);  // (still down at judge_ms: the drop)
    CHECK(gsf_stay_eval(&c, P, (float[3]){P[0], 238.70f, P[2]}, false, 0, 300) == GSF_STAY_WAIT);  // (came back up: no failure)
    float W[3] = {-736.00f, 172.25f, 1716.60f}, wsnk[3] = {-736.00f, 169.55f, 1716.60f};  // pc camp W, "after 62 ms (drop) ... depth 0.78"
    CHECK(gsf_stay_eval(&c, W, wsnk, true, 0.78f, 62) == GSF_STAY_WAIT && gsf_stay_eval(&c, W, wsnk, true, 0.78f, 300) == GSF_STAY_DROP);
    c.judge_ms = 0;  // (gotosafejudge 0: round 2's judging on the first sample)
    CHECK(gsf_stay_eval(&c, P, dip, false, 0, 47) == GSF_STAY_DROP);
    gsf_cfg_default(&c);
    float slow[3] = {P[0], P[1] - c.land_v * 0.047f, P[2]};
    CHECK(gsf_stay_raw(&c, P, slow, false, 0) == GSF_STAY_WAIT);
    int g = 0, r = GSF_LAND_ON, ms;
    for (ms = 0; ms <= 2000 && r == GSF_LAND_ON; ms += 33) r = gsf_land_step(&g, &c, true, ms);  // ground from the start
    CHECK(r == GSF_LAND_DONE && ms - 33 >= c.land_min_ms && ms - 33 < c.land_min_ms + 33);
    g = 0, r = GSF_LAND_ON;
    for (ms = 0; ms <= 2000 && r == GSF_LAND_ON; ms += 33) r = gsf_land_step(&g, &c, false, ms);  // never ground
    CHECK(r == GSF_LAND_TIMEOUT && ms - 33 >= c.land_ms && ms - 33 < c.land_ms + 33);
    g = 0, r = GSF_LAND_ON;
    for (ms = 0; ms <= 2000 && r == GSF_LAND_ON; ms += 33) r = gsf_land_step(&g, &c, ms >= 400 && ms != 466, ms);  // ground at 400, one blip
    CHECK(r == GSF_LAND_DONE && ms - 33 >= 400 + 2 * 33);
    CHECK(c.land_ms < c.stay_ms);  // (the stay check outlasts the settle: a dip after it is still judged)
}

// (s307 lab bug) goto_tick's hold, as in sora.c: the body moves only by linkpos_move (applied at the next frame), its own
// correction needs linkpos_world_frame() to grow by 2 since the last move, but that is a constant (the first world frame),
// so it never fires after goto_start. The ray is cast where the BODY is. Retargeting the hold alone left him over the
// target (copy2: "held over ring spot 5.0 m dir 225", then err 12.24 + no hit for 20 s, TIMEOUT); gsf_hold_move fixes it.
typedef struct { float body[3], hold[3], pend[3]; uint64_t mv_wf; } Hold;
static void hold_frame(Hold *h, uint64_t wf_const) {  // one game frame: the pending move lands, then goto_tick's correction
    for (int i = 0; i < 3; i++) h->body[i] += h->pend[i], h->pend[i] = 0;
    float e[3] = {h->hold[0] - h->body[0], h->hold[1] - h->body[1], h->hold[2] - h->body[2]};
    float err = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
    if (err > 0.05f && wf_const >= h->mv_wf + 2)
        for (int i = 0; i < 3; i++) h->pend[i] += e[i];
}
static void hold_retarget_tests(void) {
    const uint64_t WF = 1234;  // linkpos_world_frame(): constant
    GsfCand c = {.x = -622.54f, .y = 173.83f, .z = 1738.46f};
    // old: goto_start moved him over the target (-619 185 1742 + 4 m), the retarget changes only the hold
    Hold h = {{-619, 189, 1742}, {-619, 189, 1742}, {0}, WF};
    h.hold[0] = c.x, h.hold[1] = c.y + 4, h.hold[2] = c.z;
    for (int f = 0; f < 600; f++) hold_frame(&h, WF);  // 20 s at 30 fps
    float e[3] = {h.hold[0] - h.body[0], h.hold[1] - h.body[1], h.hold[2] - h.body[2]};
    CHECK(NEAR(sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]), 12.24f, 0.02f));  // = the lab's "err 12.24"
    CHECK(h.body[0] == -619 && h.body[2] == 1742 && !gsf_over(h.body, h.hold, 1.0f));
    // new: gsf_hold_move gives the hold AND the body move (linkpos_move), landed one frame later
    Hold g = {{-619, 189, 1742}, {-619, 189, 1742}, {0}, WF};
    float mv[3];
    gsf_hold_move(g.body, &c, 4.0f, g.hold, mv);
    CHECK(g.hold[0] == c.x && NEAR(g.hold[1], 177.83f, 1e-4f) && g.hold[2] == c.z);
    CHECK(!gsf_over(g.body, g.hold, 1.0f));  // (the gate waits until the move landed)
    for (int i = 0; i < 3; i++) g.pend[i] += mv[i];
    hold_frame(&g, WF);
    CHECK(NEAR(g.body[0], c.x, 1e-3f) && NEAR(g.body[1], 177.83f, 1e-3f) && NEAR(g.body[2], c.z, 1e-3f));
    CHECK(gsf_over(g.body, g.hold, 1.0f));
    for (int f = 0; f < 60; f++) hold_frame(&g, WF);  // (stays: nothing pulls him back to the target)
    CHECK(gsf_over(g.body, g.hold, 0.01f));
    // a second retarget (the next ring spot) from there
    GsfCand c2 = {.x = -615.46f, .y = 178.16f, .z = 1745.54f};
    gsf_hold_move(g.body, &c2, 4.0f, g.hold, mv);
    for (int i = 0; i < 3; i++) g.pend[i] += mv[i];
    hold_frame(&g, WF);
    CHECK(gsf_over(g.body, g.hold, 0.01f) && NEAR(g.body[1], 182.16f, 1e-3f));
    CHECK(gsf_over((float[3]){0, 0, 0.9f}, (float[3]){0, 50, 0}, 1.0f) && !gsf_over((float[3]){0.8f, 0, 0.8f}, (float[3]){0, 0, 0}, 1.0f));
}

// (s310 gotobug) the held reading: key off = s307's "wd > 0.02 || swim word"; key on = a lone swim word with no surface read is dry.
// Lab r11 (pc + copy2, 4 gotos to -641.7 128.8 1422.0): a retry after a swim, held 4 m over the dry ring spot -641.7 1434 (ground
// 129.34): frame 1 depth 1.00 surface 128.77 body 133.38 (stale), frame 3 depth 0.00 surface -10000 body 133.46, swim word still set.
static void held_reading_tests(void) {
    GsfCfg c;
    gsf_cfg_default(&c);
    CHECK(c.wet_word_dry == 1);  // (default ON since s311)
    // key off: every combination exactly as before
    for (int k = 0; k < 2; k++) {
        c.wet_word_dry = k;
        CHECK(gsf_held_wet_reading(&c, 0.84f, false, 171.1f));   // (a depth always counts as a reading)
        CHECK(gsf_held_wet_reading(&c, 1.00f, true, 128.77f));
        CHECK(!gsf_held_wet_reading(&c, 0.0f, false, -10000.0f));
        CHECK(!gsf_held_wet_reading(&c, 0.02f, false, 128.0f));
        CHECK(gsf_held_wet_reading(&c, 0.0f, true, 128.77f));    // (swim word + a surface read: still wet, the gate judges it)
    }
    c.wet_word_dry = 0;
    CHECK(gsf_held_wet_reading(&c, 0.0f, true, -10000.0f));      // (off: the lone swim word is wet, as before)
    c.wet_word_dry = 1;
    CHECK(!gsf_held_wet_reading(&c, 0.0f, true, -10000.0f));     // (on: stale, dry)
    // the r11 retry hold, frame by frame through the gate, "dry seen" carried from the hold before the swim
    for (int k = 0; k < 2; k++) {
        GsfWet w;
        gsf_wet_reset(&w, true);
        c.wet_word_dry = k;
        gsf_wet_gate(&w, &c, true, false, -10000.0f, 132.8f);  // (the first hold, over the river target: dry)
        gsf_wet_reset(&w, false);                               // (the retry keeps "dry seen")
        bool held_wet = false;
        held_wet |= gsf_wet_gate(&w, &c, true, gsf_held_wet_reading(&c, 1.00f, true, 128.77f), 128.77f, 133.38f);
        held_wet |= gsf_wet_gate(&w, &c, true, gsf_held_wet_reading(&c, 0.00f, true, -10000.0f), -10000.0f, 133.40f);
        held_wet |= gsf_wet_gate(&w, &c, true, gsf_held_wet_reading(&c, 0.00f, true, -10000.0f), -10000.0f, 133.46f);
        for (int f = 0; f < 60; f++) held_wet |= gsf_wet_gate(&w, &c, true, gsf_held_wet_reading(&c, 0.0f, false, -10000.0f), -10000.0f, 133.46f);
        CHECK(held_wet == (k == 0));  // (off: the dry spot is refused, today's r11 result; on: it stays a candidate)
    }
    // a real held-in-water body (s307 round 2 depths 0.78-0.99, surface over the body): wet with the key on too
    {
        GsfWet w;
        gsf_wet_reset(&w, true);
        c.wet_word_dry = 1;
        bool any = false;
        for (int f = 0; f < 20; f++) any |= gsf_wet_gate(&w, &c, true, gsf_held_wet_reading(&c, 0.80f, true, 105.0f), 105.0f, 104.0f);
        CHECK(any);
    }
}

int main(void) {
    unit_tests();
    held_reading_tests();
    hold_retarget_tests();
    world_tests();
    campe_tests();
    wet_gate_tests();
    land_tests();
    printf("gotosafe_test: %d/%d checks pass%s\n", runs - fails, runs, fails ? " (FAILED)" : "");
    return fails != 0;
}
