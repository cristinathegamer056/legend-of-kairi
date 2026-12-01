// sora_net_room.h (s292 mpcore, A2): the pure parts of the UDP room (the glue is sora_net_udp.h): the leader rule, the
// story copy each game keeps, the room time. No socket / game / Windows call; host-tested by runtime/test/rel_test.c.
// Needs sora_net_proto.h (NET_STORY_KEY_MAX / NET_STORY_VAL_MAX).
//
// LEADER = the lowest player id among us and the live peers (no election messages: every copy sees the same ids, so
// every copy picks the same one; the leader leaving = the next lowest leads at once). Melty's room picks its own leader
// (the host's game); the features only ask "am I the leader" (sora_melty_story_leader's meaning).
// THE STORY: keys (printable, up to 63) -> values (up to 512 bytes; Melty allows 32 KB: the clock's value is 27). Every
//   copy keeps a copy; a set / clear goes to every peer (reliable, in order), and each change of a key is one event for
//   the drain (story_next), our own writes excepted (Melty's room does not echo them back either). The value handed out
//   is the key's value when it is drained (two quick sets = the drain sees the second one; the clock reads only the last).
//   A joiner gets the leader's whole copy: BEGIN, every key, END; at END the keys the leader does not have go (deleted).
// ROOM TIME: the leader's ms (its own clock + the offset it took while it was a guest, so a new leader goes on where the
//   room was). A guest asks for it and takes, from its last NRT_SAMPLES answers, the one with the shortest round trip:
//   room = the leader's answer + half the round trip. GUESS on the numbers (1 s asks, 8 samples): a round trip on
//   Tailscale is ~10-100 ms, so the clock is within ~50 ms, far below the clock's 1 game minute (1 s) step.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static inline uint8_t nroom_leader(uint8_t me, const uint8_t *ids, int n) {
    uint8_t l = me;
    for (int i = 0; i < n; i++) if (ids[i] < l) l = ids[i];
    return l;
}

#define NROOM_KEYS 64
#define NROOM_EVQ 64
typedef struct { bool used, synced; char key[NET_STORY_KEY_MAX + 1]; uint16_t len; uint8_t v[NET_STORY_VAL_MAX]; } NRoomEnt;
typedef struct {
    NRoomEnt e[NROOM_KEYS];
    char ev[NROOM_EVQ][NET_STORY_KEY_MAX + 1]; int nev;  // keys changed since the last drain (each once)
    uint32_t lost;                                         // events that did not fit (the drain hands out what is there)
} NRoomStory;

static inline int nst_find(const NRoomStory *s, const char *k) {
    for (int i = 0; i < NROOM_KEYS; i++) if (s->e[i].used && !strcmp(s->e[i].key, k)) return i;
    return -1;
}
static inline void nst_event(NRoomStory *s, const char *k) {
    for (int i = 0; i < s->nev; i++) if (!strcmp(s->ev[i], k)) return;
    if (s->nev == NROOM_EVQ) { s->lost++; return; }
    snprintf(s->ev[s->nev++], sizeof s->ev[0], "%s", k);
}
static inline bool nst_key_ok(const char *k) {
    int n = 0;
    while (k && n <= NET_STORY_KEY_MAX && k[n]) n++;
    return k && net_story_key_ok((const uint8_t *)k, n);
}
// set: 1 = done (event: a change the drain hands out; the same value again is no change), 0 = refused (bad key, too big, full)
static inline int nst_set(NRoomStory *s, const char *k, const void *v, int n, bool event) {
    if (!nst_key_ok(k) || n < 0 || n > NET_STORY_VAL_MAX || (n && !v)) return 0;
    int i = nst_find(s, k);
    if (i < 0) {
        for (int j = 0; j < NROOM_KEYS && i < 0; j++) if (!s->e[j].used) i = j;
        if (i < 0) return 0;
        memset(&s->e[i], 0, sizeof s->e[i]);
        s->e[i].used = true;
        snprintf(s->e[i].key, sizeof s->e[i].key, "%s", k);
    } else if (s->e[i].len == n && !memcmp(s->e[i].v, v, (size_t)n)) {
        s->e[i].synced = true;
        return 1;
    }
    s->e[i].len = (uint16_t)n, s->e[i].synced = true;
    if (n) memcpy(s->e[i].v, v, (size_t)n);
    if (event) nst_event(s, k);
    return 1;
}
static inline int nst_clear(NRoomStory *s, const char *prefix, bool event) {
    if (!nst_key_ok(prefix)) return 0;
    size_t pl = strlen(prefix);
    for (int i = 0; i < NROOM_KEYS; i++)
        if (s->e[i].used && !strncmp(s->e[i].key, prefix, pl)) {
            if (event) nst_event(s, s->e[i].key);
            s->e[i].used = false;
        }
    return 1;
}
// get: the value's length, -1 = no such key (Melty's story_get), buffer too small = -1 too
static inline int nst_get(const NRoomStory *s, const char *k, void *b, int cap) {
    int i = k ? nst_find(s, k) : -1;
    if (i < 0 || !b || cap < s->e[i].len) return -1;
    memcpy(b, s->e[i].v, s->e[i].len);
    return s->e[i].len;
}
// the drain (Melty's story_next): 1 = one change (*deleted 1 = the key is gone), 0 = none
static inline int nst_next(NRoomStory *s, char *key, int kcap, void *val, int vcap, int *vlen, int *deleted) {
    while (s->nev) {
        char k[NET_STORY_KEY_MAX + 1];
        snprintf(k, sizeof k, "%s", s->ev[0]);
        memmove(s->ev, s->ev + 1, sizeof s->ev[0] * (size_t)(s->nev - 1)), s->nev--;
        if (!key || kcap <= (int)strlen(k)) continue;
        snprintf(key, (size_t)kcap, "%s", k);
        int i = nst_find(s, k);
        if (vlen) *vlen = 0;
        if (deleted) *deleted = i < 0;
        if (i >= 0 && val && vcap >= s->e[i].len) {
            memcpy(val, s->e[i].v, s->e[i].len);
            if (vlen) *vlen = s->e[i].len;
        }
        return 1;
    }
    return 0;
}
// the leader's whole copy: BEGIN marks every key unsynced, each SET marks its key, END deletes the rest (events)
static inline void nst_sync_begin(NRoomStory *s) { for (int i = 0; i < NROOM_KEYS; i++) s->e[i].synced = false; }
static inline int nst_sync_end(NRoomStory *s) {
    int gone = 0;
    for (int i = 0; i < NROOM_KEYS; i++)
        if (s->e[i].used && !s->e[i].synced) nst_event(s, s->e[i].key), s->e[i].used = false, gone++;
    return gone;
}
static inline int nst_count(const NRoomStory *s) {
    int c = 0;
    for (int i = 0; i < NROOM_KEYS; i++) c += s->e[i].used;
    return c;
}

// ---- room time ----
#define NRT_SAMPLES 8
#define NRT_RTT_MAX 2000.0  // an answer later than this is no use
typedef struct { double off, rtt; } NRtSample;
typedef struct { double off; bool have; NRtSample s[NRT_SAMPLES]; int n, w; } NRoomTime;
static inline void nrt_reset_samples(NRoomTime *t) { t->n = t->w = 0, t->have = false; }  // (the offset stays: the room time goes on)
// an answer: t0 = our ms when we asked, room = the leader's room ms, now = our ms now. -> true = taken
static inline bool nrt_answer(NRoomTime *t, double t0, double room, double now) {
    double rtt = now - t0;
    if (!(rtt >= 0) || rtt > NRT_RTT_MAX || room != room) return false;
    // (s293 mpsec5 F5) the room ms and ours within 1e13 (net_unpack_rtime's NRT_T_MAX, repeated: this header stands alone),
    // so the offset (|off| < 2e13) and nrt_room (now + off) stay finite and exact to the ms
    if (!(fabs(room) < 1e13 && fabs(t0) < 1e13 && fabs(now) < 1e13)) return false;
    t->s[t->w] = (NRtSample){room + rtt / 2 - now, rtt};
    t->w = (t->w + 1) % NRT_SAMPLES;
    if (t->n < NRT_SAMPLES) t->n++;
    int best = 0;
    for (int i = 1; i < t->n; i++) if (t->s[i].rtt < t->s[best].rtt) best = i;
    t->off = t->s[best].off, t->have = true;
    return true;
}
static inline double nrt_room(const NRoomTime *t, double now) { return now + t->off; }
