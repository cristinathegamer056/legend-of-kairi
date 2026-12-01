// host test for runtime/sora_net_magfake_core.h (s311 magcarry, lab "magfake"): the "mag ..." line parser (good + malformed
// lines), the straight-line carry (point over time, a move during a move, the reach refusal, the time clamp), the target matrix
// keeps the crate's rotation, the once-only "arrived" line, the 3 min hold limit.
//   clang -O1 -g -Wall -Wextra -Iruntime runtime/test/magfake_test.c -o build_h/magfake_test.exe
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "sora_net_magfake_core.h"

static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("  FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, e) (fabs((double)(a) - (double)(b)) < (e))

static void parse(void) {
    NmfCmd c;
    CHECK(nmf_parse("mag grab c8697ebb", &c) == NMF_GRAB && c.h == 0xc8697ebbu && !c.name[0]);
    CHECK(nmf_parse("mag grab 0xa888e8d3\r\n", &c) == NMF_GRAB && c.h == 0xa888e8d3u);
    CHECK(nmf_parse("mag grab near", &c) == NMF_GRAB && c.h == 0 && !strcmp(c.name, "Obj_BreakBoxIron"));
    CHECK(nmf_parse("mag grab near FldObj_PushRockIron_A_M_01", &c) == NMF_GRAB && !strcmp(c.name, "FldObj_PushRockIron_A_M_01"));
    CHECK(nmf_parse("mag move 0 2.5 0", &c) == NMF_MOVE && c.v[1] == 2.5f && c.ms == 0);
    CHECK(nmf_parse("mag move -1.5 0 6 3000", &c) == NMF_MOVE && c.v[0] == -1.5f && c.v[2] == 6.0f && c.ms == 3000);
    CHECK(nmf_parse("mag to -702.17 174.3 1549.30", &c) == NMF_TO && NEAR(c.v[0], -702.17, 1e-3) && NEAR(c.v[2], 1549.30, 1e-3));
    CHECK(nmf_parse("mag drop", &c) == NMF_DROP);
    CHECK(nmf_parse("mag diag\n", &c) == NMF_DIAG);
    // malformed / not ours
    CHECK(nmf_parse("magslam 1", &c) == NMF_BAD);
    CHECK(nmf_parse("net diag", &c) == NMF_BAD);
    CHECK(nmf_parse("mag grab", &c) == NMF_BAD);
    CHECK(nmf_parse("mag grab 0", &c) == NMF_BAD);
    CHECK(nmf_parse("mag grab zz", &c) == NMF_BAD);
    CHECK(nmf_parse("mag grab c8697ebb x", &c) == NMF_BAD);
    CHECK(nmf_parse("mag grab ffffffff", &c) == NMF_BAD);  // (the "no HashId" value)
    CHECK(nmf_parse("mag grab near a b", &c) == NMF_BAD);
    CHECK(nmf_parse("mag move 1 2", &c) == NMF_BAD);
    CHECK(nmf_parse("mag move 1 2 nan", &c) == NMF_BAD);
    CHECK(nmf_parse("mag move 1 2 3 -5", &c) == NMF_BAD);
    CHECK(nmf_parse("mag move 1 2 3 99999", &c) == NMF_BAD);
    CHECK(nmf_parse("mag move 1 2 3 100 7", &c) == NMF_BAD);
    CHECK(nmf_parse("mag drops", &c) == NMF_BAD);
    CHECK(nmf_parse("mag fly", &c) == NMF_BAD);
}

static void carry(void) {
    NmfHold s;
    float m[12] = {0.8f, 0, -0.6f, -702.18f, 0, 1, 0, 171.71f, 0.6f, 0, 0.8f, 1535.47f};
    nmf_begin(&s, 0xc8697ebbu, 0x7100001000ull, 0x7100002000ull, 77, m, 1000);
    CHECK(s.on && s.h == 0xc8697ebbu && s.id == 77 && !nmf_arrived(&s, 1000));
    float p[3], t[12];
    nmf_point(&s, 5000, p);
    CHECK(NEAR(p[0], -702.18, 1e-4) && NEAR(p[1], 171.71, 1e-4) && NEAR(p[2], 1535.47, 1e-3));  // (held still where it was)
    float L[3] = {-698.2f, 172.5f, 1553.2f};
    NmfCmd c;
    nmf_parse("mag move 0 2.5 0", &c);
    CHECK(nmf_move(&s, &c, L, 2000));
    CHECK(s.dur == 1250);  // (2.5 m at 2 m/s)
    nmf_point(&s, 2000 + 625, p);
    CHECK(NEAR(p[1], 171.71 + 1.25, 1e-3));
    CHECK(!nmf_arrived(&s, 3000) && nmf_arrived(&s, 3250) && !nmf_arrived(&s, 4000));  // (once)
    nmf_target(&s, 4000, t);
    CHECK(t[0] == 0.8f && t[2] == -0.6f && t[8] == 0.6f && t[10] == 0.8f && NEAR(t[7], 174.21, 1e-3));  // (its rotation kept)
    // a move during a move starts where the line is
    nmf_parse("mag to -702.17 174.21 1549.30", &c);
    CHECK(nmf_move(&s, &c, L, 5000));
    CHECK(NEAR(s.dur, 13830 / 2 * 1, 20));  // (13.83 m at 2 m/s ~ 6915 ms)
    nmf_parse("mag move 0 0 -10 1000", &c);
    CHECK(nmf_move(&s, &c, L, 5000 + s.dur / 2));
    CHECK(NEAR(s.from[2], (1535.47 + 1549.30) / 2, 0.05) && s.dur == 1000 && NEAR(s.to[2], s.from[2] - 10, 1e-3));
    // reach: an end over 30 m from our Link is refused, nothing changed
    float to_was = s.to[2];
    nmf_parse("mag move 0 0 -40", &c);
    CHECK(!nmf_move(&s, &c, L, 20000) && s.to[2] == to_was);
    CHECK(nmf_move(&s, &c, NULL, 20000));  // (our Link not known: no check)
    // time clamps
    CHECK(nmf_dur_ms(0.0f, 0) == NMF_MIN_MS && nmf_dur_ms(1000.0f, 0) == NMF_MAX_MOVE_MS && nmf_dur_ms(1.0f, 50) == NMF_MIN_MS);
    CHECK(nmf_dur_ms(NAN, 0) == NMF_MIN_MS);
    // the hold limit
    CHECK(!nmf_expired(&s, 1000 + NMF_MAX_HOLD_MS) && nmf_expired(&s, 1001 + NMF_MAX_HOLD_MS));
    NmfHold off;
    memset(&off, 0, sizeof off);
    CHECK(!nmf_expired(&off, 1ull << 40));
}

int main(void) {
    parse();
    carry();
    printf("magfake: %d/%d passed\n", runs - fails, runs);
    return fails ? 1 : 0;
}
