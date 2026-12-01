// sora_evlog.h (neon W3): machine-readable "EV <event> t=<ms> f=<frame> k=v ..." log lines
// emitted NEXT TO existing human log lines (never replacing them), behind live key "set evlog 0|1" (default 0).
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static int g_ev_log = 0;        // live "set evlog 0|1", default 0
static uint64_t g_ev_frame = 0; // updated each mod frame (sora.c g_drv_frame)

// Sanitize a value token so it never contains whitespace or '=' (empty -> "-").
static inline const char *ev_tok(const char *s, char *buf, size_t cap) {
    if (!buf || !cap) return "-";
    if (!s || !*s) { snprintf(buf, cap, "-"); return buf; }
    size_t n = 0;
    for (; s[n] && n + 1 < cap; n++) {
        unsigned char c = (unsigned char)s[n];
        buf[n] = (c <= ' ' || c == '=' || c == '(' || c == ')' || c == ':') ? '_' : (char)c;
    }
    while (n > 0 && buf[n - 1] == '_') n--;
    size_t start = 0;
    while (start < n && buf[start] == '_') start++;
    if (start >= n) { snprintf(buf, cap, "-"); return buf; }
    if (start > 0) memmove(buf, buf + start, n - start);
    buf[n - start] = 0;
    return buf;
}

#define EV_LOG(ev, fmt, ...) do { \
    if (g_ev_log) \
        LOG("EV " ev " t=%llu f=%llu " fmt "\n", \
            (unsigned long long)GetTickCount64(), (unsigned long long)g_ev_frame, ##__VA_ARGS__); \
} while (0)

static bool ev_live_set(const char *key, int v) {
    if (!strcmp(key, "evlog")) {
        int on = v != 0;
        if (g_ev_log == on) return true;
        g_ev_log = on;
        LOG("[net] evlog %d\n", g_ev_log);
        return true;
    }
    return false;
}
