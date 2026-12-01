// sora_duel_att.h (s311 duelprompt): BotW's own A action (Examine, Talk, Pick up, Open, Read, Ride, Cook ...) wins Triangle over
// the duel prompts. Bug (S311_HELPER_ELEVR2.md, shot sb/s310/lab/r10v2_k2_pad_s.png: "Examine" and "Duel" both up): a friend
// within duelnear in front + 0.75 s idle put up "Duel", which took Triangle (= BotW's A, pad_tap) away from the shrine elevator's
// Examine, talking, picking up, chests, signs, mounting, cooking. Now sora_duel.h du_input_prompt drops the "Duel" / "Accept Duel"
// prompt while BotW has an A action (this file says when), so Triangle goes on to BotW. The command menu's "Duel" (duelmenu) is the
// other way in and is not touched.
//
// VERIFIED static (Ghidra 12.1.4 headless on the 1.9.0 main, sb/s311/duelprompt/gh/out/att1.c + att2.c; Ghidra base 0x71..,
// runtime = Ghidra - 0x100000000). The engine class is the BotW decomp's ksys::act::Attention (1.5.0 names; enums in
// src/KingSystem/ActorSystem/Attention/actAttention.h):
//  - the singleton pointer [0x7101e39b60]: createInstance 0x71010d48a4 (new 0xe28 bytes, ctor 0x71010d4924, stores it there)
//  - Attention::calc 0x71010d61d4 (the 1.5.0 calc's shape: the lock-on state machine at +0xe20, the 8 AttType rows) refills, per
//    AttType t (0 = Action .. 7 = LookOnly), the CHOSEN list at +0x7a8 + t * 0x50 = a sead::PtrArray {s32 size, s32 cap (8, the
//    ctor's init), void **data @ +8} (calc: size = 0, then FUN_71010d6ed8(this, t, ...) pushes the best candidates)
//  - the A press: FUN_71010d6090 -> FUN_71010d52e0(this, 0, None) walks exactly this Action list (ldrsw [this + 0x7a8], ldr
//    [this + 0x7b0]) and takes the first entry whose action code != None (0x1800000); FUN_71010d60fc then runs it (+0xc10 = code)
//  - an entry e: [e + 0] = the actor (FUN_71010d3894), [e + 8] = its AttClient, [client + 0xa0] = the res::AttClient;
//    res + 0x2b0 = AttType (FUN_71010d389c), res + 0x2b4 = AttActionCode (FUN_71010d38ac); e + 0x14 = the float score calc sorts by
// GUESS: that BotW's on-screen prompt ("Examine") is drawn from this same list (the UI code reading it is not traced). The A press
// does use it, so "a real code in the list" = "A does something now" = the duel prompt yields. 1.9.0 only (another game version:
// sora_duel.h never reads, the prompts stay as before).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DU_ATT_INST_190 0x7001e39b60ull  // runtime address of ksys::act::Attention's instance pointer (1.9.0)
#define DU_ATT_LIST 0x7a8                // the chosen Action (AttType 0) list: s32 size, s32 cap, then the data pointer at +8
#define DU_ATT_LIST_MAX 8                // its capacity (the ctor's PtrArray init with 8)
#define DU_ATT_CLIENT_RES 0xa0           // AttClient -> res::AttClient
#define DU_ATT_RES_CODE 0x2b4            // res::AttClient AttActionCode
#define DU_ATT_NONE 0x1800000u           // AttActionCode::None
#define DU_ATT_HOLD_MS 300               // a seen action holds the yield this long (calc empties + refills the list every frame;
                                         // a read between the two must not hand Triangle back for one frame). GUESS value.

// AttActionCode None + 1 .. Dummy (actAttention.h AttActionType, same order)
static const char *const DU_ATT_NAMES[] = {"None", "Talk", "Listen", "Awake", "Grab", "Open", "Pick", "Catch", "CheckCatch", "CatchWeapon",
                                           "Skin", "Sleep", "Sit", "Lumber", "Pushpull", "Read", "Check", "Boot", "BootPStop", "Leave",
                                           "Remind", "Buy", "Ride", "Wakeboard", "WakeboardRide", "RideRito", "RideZora", "Cook", "KillTime",
                                           "Display", "DisplayBow", "DisplayShield", "PickUp", "Pray", "PullOut", "Waterfall", "CommandWait",
                                           "CommandCome", "Thrust", "Put", "PickToEvent", "Dummy"};
#define DU_ATT_NCODES ((uint32_t)(sizeof DU_ATT_NAMES / sizeof DU_ATT_NAMES[0]))

static inline bool du_att_real(uint32_t code) { return code > DU_ATT_NONE && code < DU_ATT_NONE + DU_ATT_NCODES; }
static inline const char *du_att_name(uint32_t code) { return du_att_real(code) ? DU_ATT_NAMES[code - DU_ATT_NONE] : "?"; }

typedef bool (*DuAttOk)(uint64_t a, size_t n);  // = sora.c's rd_ok in the game (each read is checked first)
static inline uint64_t du_att_u64(uint64_t a) { return *(const volatile uint64_t *)(uintptr_t)a; }
static inline uint32_t du_att_u32(uint64_t a) { return *(const volatile uint32_t *)(uintptr_t)a; }

// -> the AttActionCode of the first entry in BotW's chosen Action list with a real action (as the A press picks), 0 = none,
// an empty list, or anything unreadable / out of shape (no instance, size < 0 or > the cap of 8, a bad pointer, an odd code)
static inline uint32_t du_att_action(uint64_t inst, DuAttOk ok) {
    if (!inst || !ok || !ok(inst + DU_ATT_LIST, 16)) return 0;
    int32_t n = (int32_t)du_att_u32(inst + DU_ATT_LIST);
    uint64_t data = du_att_u64(inst + DU_ATT_LIST + 8);
    if (n <= 0 || n > DU_ATT_LIST_MAX || !data || !ok(data, (size_t)n * 8)) return 0;
    for (int i = 0; i < n; i++) {
        uint64_t e = du_att_u64(data + (uint64_t)i * 8);
        if (!e || !ok(e, 16)) continue;
        uint64_t cl = du_att_u64(e + 8);
        if (!cl || !ok(cl + DU_ATT_CLIENT_RES, 8)) continue;
        uint64_t res = du_att_u64(cl + DU_ATT_CLIENT_RES);
        if (!res || !ok(res + DU_ATT_RES_CODE, 4)) continue;
        uint32_t code = du_att_u32(res + DU_ATT_RES_CODE);
        if (du_att_real(code)) return code;
    }
    return 0;
}

// the yield with its hold: code = this frame's du_att_action; *seen_at = when one was last seen (0 = never). -> true = yield now
static inline bool du_att_hold(uint32_t code, uint64_t now, uint64_t *seen_at) {
    if (du_att_real(code)) *seen_at = now ? now : 1;
    return *seen_at && now >= *seen_at && now - *seen_at < DU_ATT_HOLD_MS;
}
