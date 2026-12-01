// sora_wake_guard.h (s293 lootcrash): may we call BotW's actor wake (sora_sites.h objs_wake, 1.9.0 guest 0x7001515988) on this actor?
// Every caller of objs_wake asks here first (sora_net_loot.h lt_take_out, sora_net_objs.h, sora_net_movers.h, sora_labhorse.h).
//
// The crash it stops (lab s292mfx, sb/s264/trial/room/logs/pc_mfx2.log line 23073, "exception c0000005 accessing 0", while copy2
// warped near pc and pc's world was loading new actors): lt_take_out woke a map item that a friend had taken (state byte != 1),
// and BotW's own wake ran into a null table. The chain, VERIFIED (Ghidra on our 1.9.0 main190_flat.bin + swgame.dll's own
// function table; guest address = Ghidra address - 0x100000000):
//   objs_wake 0x7001515988 (actor): state +0x64 == 3 -> return; flags +0x78 bit 0 -> return; actor->vt[0x50] (the wake hook);
//                                   then state = 1
//   vt[0x50] = 0x70015212e0 (x19 = the actor): at 0x70015219dc root = actor+0x558 (its root AI), when not null
//              0x7001075f34(root, 0, ...) = the AI's enter -> root->vt[0x60] = 0x70010c95f0 -> 0x7001537200(root, 1|0, 0)
//   0x700153751c (crash): the AI's change of child: count = root+0x28 (u32), table = root+0x30; idx >= count -> 0; then reads
//              table[idx] = *(root+0x30 + 0) with the table NULL (count 0): "accessing 0". The root AI had no children yet.
//   (0x70010765d0 writes *(*(ai+8)+0x558)+0x16c: ai+8 = its actor, actor+0x558 = the root AI: the same field.)
// The state byte +0x64, VERIFIED: objs_wake sets 1; BotW's sleep 0x700151591c leaves 2 / 3 alone, else sets 2; 3 = being
// deleted (both return at once). 0 = none of them: GUESS (the uking decomp's BaseProc::State Init = 0, Calc = 1, Sleep = 2,
// Delete = 3): an actor still being made (its resources / AI loading). The game itself wakes only what sleeps (2).
// The rule: wake only an actor that sleeps (2) and whose root AI, when it has one, has its children (count > 0, table set).
// Awake (1): nothing to wake. Anything else (0 still being made, 3 being deleted, unreadable) and a root AI without children:
// REFUSED, the caller skips what needs the actor awake this time and tries again on a later look / frame.
// GUESS: every root AI is an Ai with children at +0x28 / +0x30 (the crash path's root is; the uking RootAi is an Ai).
// No live key: a guard that only refuses a call the game would crash in (and the game's own wake does nothing on 3 anyway).
// Pure: the reader is the caller's (lt_rd = sw_api read; never faults). Host test runtime/test/wakeguard_test.c.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SWG_STATE 0x64    // u8 the proc state (VERIFIED 1.9.0, above)
#define SWG_ROOT_AI 0x558 // the root AI pointer (VERIFIED 1.9.0, above)
#define SWG_AI_N 0x28     // root AI: u32 children count (VERIFIED: the crash function's read)
#define SWG_AI_TAB 0x30   // root AI: the children table pointer (VERIFIED: the null read)

enum { SWG_AWAKE = 0, SWG_WAKE = 1, SWG_REFUSE = 2 };
enum { SWGR_NONE = 0, SWGR_MAKING, SWGR_DELETING, SWGR_UNREAD, SWGR_STATE, SWGR_AI };

// state: the byte, or -1 unreadable; root: actor+0x558 (0 = none: the game's hook skips the AI then); root_ok: root's two fields
// were read; n / tab: them. -> SWG_*; *why = SWGR_* for a refusal
static inline int swg_rule(int state, uint64_t root, bool root_ok, uint32_t n, uint64_t tab, int *why) {
    int w = SWGR_NONE, r;
    if (state == 1) r = SWG_AWAKE;
    else if (state != 2) r = SWG_REFUSE, w = state < 0 ? SWGR_UNREAD : state == 0 ? SWGR_MAKING : state == 3 ? SWGR_DELETING : SWGR_STATE;
    else if (root && (!root_ok || !n || !tab)) r = SWG_REFUSE, w = SWGR_AI;
    else r = SWG_WAKE;
    if (why) *why = w;
    return r;
}
static inline const char *swg_why_txt(int why) {
    switch (why) {
    case SWGR_MAKING: return "still being made (state 0)";
    case SWGR_DELETING: return "being deleted (state 3)";
    case SWGR_UNREAD: return "its state unreadable";
    case SWGR_STATE: return "an unknown state";
    case SWGR_AI: return "its root AI has no children yet";
    default: return "-";
    }
}
// the reads, through the caller's reader (true = read): -> SWG_*
typedef bool (*SwgRead)(uint64_t a, void *out, size_t n);
static inline int swg_check(SwgRead rd, uint64_t actor, int *why) {
    uint8_t st = 0;
    uint64_t root = 0, tab = 0;
    uint32_t n = 0;
    int state = actor && rd(actor + SWG_STATE, &st, 1) ? st : -1;
    if (state == 2 && !rd(actor + SWG_ROOT_AI, &root, 8)) state = -1;  // (its root AI unreadable: not woken either)
    bool root_ok = root && rd(root + SWG_AI_N, &n, 4) && rd(root + SWG_AI_TAB, &tab, 8);
    return swg_rule(state, root, root_ok, n, tab, why);
}
