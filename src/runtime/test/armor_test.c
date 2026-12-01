// armor_test.c (s120): sora_armor.h armor_rows (pure). Build: clang -I.. armor_test.c -o armor_test.exe
#define SORA_ARMOR_PURE
#include "../sora_armor.h"
#include "../sora_armfix_core.h"  // (s293 armor) one worn mark per armor slot
static int fails, runs;
#define CHECK(c) do { runs++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
int main(void) {
    for (int i = 1; i < SORA_ARMOR_N; i++) CHECK(strcmp(SORA_ARMOR[i - 1].actor, SORA_ARMOR[i].actor) < 0);  // bsearch order
    char nm[3][24]; int df[3];
    const char w1[4][40] = {"Armor_001_Lower", "Armor_Default_Extra_00", "Armor_002_Head", "Armor_060_Upper"};
    int n = armor_rows(w1, 4, nm, df);
    CHECK(n == 3);
    CHECK(!strcmp(nm[0], "Hylian Hood") && df[0] == 5);
    CHECK(!strcmp(nm[1], "Tunic of the Wild") && df[1] == 18);
    CHECK(!strcmp(nm[2], "Hylian Trousers") && df[2] == 3);
    const char w2[1][40] = {"Armor_001_Head_B"};
    CHECK(armor_rows(w2, 1, nm, df) == 1 && !strcmp(nm[0], "Hylian Hood") && df[0] == 3);
    CHECK(armor_rows(w2, 0, nm, df) == 0);
    // (s293 armor) the KH2 pick: the other worn marks of that slot go first (lab: 3 picks = "worn marks 3 1 1")
    {
        uint64_t it[4] = {0x100, 0x200, 0x300, 0x400};
        uint8_t eq[4] = {0, 0, 0, 0};
        int cl[4];
        // pick A, B, C in turn: the plan applied like sora_armfix.h, then BotW's equip setting the target's mark
        uint64_t picks[3] = {0x100, 0x200, 0x300};
        for (int p = 0; p < 3; p++) {
            int n = armfix_plan_pick(it, eq, 4, picks[p], cl, 4);
            CHECK(n == (p ? 1 : 0));
            for (int i = 0; i < n; i++) eq[cl[i]] = 0;
            for (int i = 0; i < 4; i++) if (it[i] == picks[p]) eq[i] = 1;
            CHECK(armfix_marks(eq, 4) == 1);
        }
        CHECK(eq[2] == 1);  // the last pick is the one worn
        CHECK(armfix_plan_pick(it, eq, 4, 0x300, cl, 4) == 0);  // the same piece again: nothing to take off
        uint8_t e3[4] = {1, 1, 1, 0};  // an old save with 3 marks + a pick
        CHECK(armfix_plan_pick(it, e3, 4, 0x400, cl, 4) == 3 && cl[0] == 0 && cl[1] == 1 && cl[2] == 2);
        CHECK(armfix_plan_pick(it, e3, 4, 0x200, cl, 4) == 2 && cl[0] == 0 && cl[1] == 2);
        CHECK(armfix_plan_pick(it, e3, 4, 0x200, cl, 1) == 1);  // (max respected)
        CHECK(armfix_plan_pick(it, e3, 0, 0x200, cl, 4) == 0);
    }
    // (s293 armor) the repair: which piece a slot with several marks keeps
    {
        const char ac[4][40] = {"Armor_001_Head", "Armor_006_Head", "Armor_012_Head", "Armor_005_Head"};
        uint8_t e3[4] = {1, 1, 1, 0};
        const char none[1][40] = {""};
        CHECK(armfix_keep(e3, ac, 4, none, 0) == 2);  // nothing drawn: the last worn in pouch order (BotW 0x7100d969d0)
        const char d1[3][40] = {"Armor_001_Upper", "Armor_006_Head", "Armor_001_Lower"};
        CHECK(armfix_keep(e3, ac, 4, d1, 3) == 1);    // exactly one worn piece drawn: that one
        const char d2[2][40] = {"Armor_006_Head", "Armor_001_Head"};
        CHECK(armfix_keep(e3, ac, 4, d2, 2) == 2);    // two drawn (a swap inside the 1 s window): the last worn
        const char d3[1][40] = {"Armor_005_Head"};
        CHECK(armfix_keep(e3, ac, 4, d3, 1) == 2);    // the drawn piece is not worn in the pouch: the last worn
        uint8_t e0[4] = {0, 0, 0, 0};
        CHECK(armfix_keep(e0, ac, 4, d1, 3) == -1);
        int cl[4];
        CHECK(armfix_plan_repair(e3, 4, 2, cl, 4) == 2 && cl[0] == 0 && cl[1] == 1);
        CHECK(armfix_plan_repair(e3, 4, 1, cl, 4) == 2 && cl[0] == 0 && cl[1] == 2);
        uint8_t e1[4] = {0, 1, 0, 0};
        CHECK(armfix_plan_repair(e1, 4, 1, cl, 4) == 0);  // one mark: nothing to repair
        CHECK(armfix_plan_repair(e3, 4, -1, cl, 4) == 0);
        CHECK(armfix_plan_repair(e3, 4, 4, cl, 4) == 0);
        int keep = armfix_keep(e3, ac, 4, d1, 3), n = armfix_plan_repair(e3, 4, keep, cl, 4);  // repaired = one mark, the kept one
        for (int i = 0; i < n; i++) e3[cl[i]] = 0;
        CHECK(armfix_marks(e3, 4) == 1 && e3[1] == 1);
    }
    printf("armor_test %d/%d\n", runs - fails, runs);
    return fails != 0;
}
