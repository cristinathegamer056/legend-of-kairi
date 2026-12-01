// sora_net_udp_off.h (s292 crypt): what sora_net.h includes in place of sora_net_udp.h when built with -DSORA_NO_UDPNET (a
// package without the mod's own UDP multiplayer: no room key, no Noise / ChaCha20-Poly1305, no Monocypher in the DLL). The
// Melty path (NET.melty) is untouched: every call here that Melty's room reaches does what sora_net_udp.h does for it.
// The UDP path itself never turns on (sora_net.h net_set_on says so once), so the rest are no-ops.
#pragma once
#include "sora_net_room.h"  // (NRoomStory: sora_net.h's story drain reads NU.story; it stays empty)

#define NET_UDP_OFF 1
#define NUDP_RAW() false
static void (*g_nudp_hud)(const char *);  // (sora_warp.h warp_tick sets it to net_hud_say)
static struct {
    NRoomStory story;
    char hud_pend[48];
} NU;
static void nudp_hud(const char *txt) {
    if (g_nudp_hud) g_nudp_hud(txt), NU.hud_pend[0] = 0;
    else snprintf(NU.hud_pend, sizeof NU.hud_pend, "%s", txt);
}
static bool nudp_keyed(void) { return false; }
static int nudp_send(uint32_t ip, uint16_t port, const uint8_t *buf, int n) { (void)ip, (void)port, (void)buf, (void)n; return -1; }
static int nudp_recv(uint8_t *buf, int cap, uint32_t *ip, uint16_t *port, uint64_t now) { (void)buf, (void)cap, (void)ip, (void)port, (void)now; return 0; }
static void nudp_forget(uint32_t ip, uint16_t port) { (void)ip, (void)port; }
static void nudp_forget_slot(int k) { (void)k; }  // (s293 mpsec6)
static int nudp_own_id(uint32_t ip, uint16_t port, int player, uint64_t now) { (void)ip, (void)port, (void)player, (void)now; return -1; }  // (s293 mpsec6: the old rule)
static void nudp_session(bool on) { (void)on; }
static void nudp_on_log(void) {}
static void nudp_pump(uint64_t now) {
    (void)now;
    if (NU.hud_pend[0] && g_nudp_hud) g_nudp_hud(NU.hud_pend), NU.hud_pend[0] = 0;
}
static void nudp_diag(void) {
    if (!NET.melty) LOG("[net] udp: this build has no UDP multiplayer (SORA_NO_UDPNET)\n");
}
static bool nudp_live_set(const char *key, int v) {
    (void)v;
    if (strcmp(key, "netrel") && strcmp(key, "netrellog") && strcmp(key, "udproom")) return false;
    LOG("[net] %s: this build has no UDP multiplayer (SORA_NO_UDPNET)\n", key);
    return true;
}
static const char *nudp_mask_key(const char *ln, char *out, int cap) {  // (= sora_net_udp.h's: no passphrase in the log)
    if (!out || cap < 8) return "";
    int n = 0;
    for (; ln && ln[n] && n < cap - 5; n++) {
        if ((ln[n] | 0x20) == 'k' && (ln[n + 1] | 0x20) == 'e' && (ln[n + 2] | 0x20) == 'y') {
            if (n + 3 < cap - 5) {
                memcpy(out, ln, (size_t)n + 3);
                n += 3;
                if (ln[n]) { memcpy(out + n, " ***", 4); n += 4; }
            } else if (ln[n]) { memcpy(out + n, "***", 3); n += 3; }
            out[n] = 0;
            return out;
        }
        out[n] = ln[n];
    }
    out[n] = 0;
    return out;
}
static void nudp_key_line(const char *pass) { (void)pass; LOG("[net] net key: this build has no UDP multiplayer (SORA_NO_UDPNET)\n"); }
static bool nudp_slot_follow(int k, uint32_t ip, uint16_t port, uint64_t now) { (void)k, (void)ip, (void)port, (void)now; return true; }
static bool nudp_id_claim(uint32_t ip, uint16_t port, int player, uint64_t now) { (void)ip, (void)port, (void)player, (void)now; return true; }
static void nudp_slot_bind(int k, uint32_t ip, uint16_t port, int player) { (void)k, (void)ip, (void)port, (void)player; }
static bool nudp_slot_member(int k) { (void)k; return false; }
static int nudp_lead_slot(void) { return -1; }  // (s293 mpsec6: sora_net_loot.h asks; the UDP path never runs here)
static bool nudp_room_with_friend(void) { return false; }
static void nudp_story_recv(int k, const uint8_t *b, int n) { (void)k, (void)b, (void)n; }
static void nudp_rtime_recv(int k, const uint8_t *b, int n, uint64_t now) { (void)k, (void)b, (void)n, (void)now; }

static double nroom_now_ms(void) { return NET.melty ? sora_melty_now_ms() : 0; }
static int nroom_story_ready(void) { return NET.melty ? sora_melty_story_ready() : 0; }
static int nroom_story_leader(void) { return NET.melty ? sora_melty_story_leader() : 0; }
static int nroom_story_set(const char *k, const void *v, int n) { return NET.melty ? sora_melty_story_set(k, v, n) : 0; }
static int nroom_story_clear(const char *p) { return NET.melty ? sora_melty_story_clear(p) : 0; }
static int nroom_story_get(const char *k, void *b, int cap) { return NET.melty ? sora_melty_story_get(k, b, cap) : -1; }
static bool net_rel_path(void) { return NET.melty; }
static bool net_room_path(void) { return NET.melty; }
static bool net_room_up(void) { return NET.melty ? sora_melty_connected() != 0 : false; }
