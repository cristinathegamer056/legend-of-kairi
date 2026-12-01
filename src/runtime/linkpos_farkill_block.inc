// ======================================================================================================================
// s293 farkill (queue 1a1, the x1 "far-owner kill"): the exe glue of linkpos_farkill.h (read its header for the VERIFIED chain and the
// rule). Included by linkpos.c after the esync block (it uses g_dmg_q, g_enemy, the esync flag, guest_call).
// Start-time switch SAVAGEWIND_LINK_FARKILL=1 (default ON since s294, env_int default 1; =0 = off = no watch, no note, no guest call: exactly today's calls). Never in
// kairi_env.txt or player notes: a lab / dev switch. With it on, nothing happens either until the DLL asks every net tick
// (live key `set farkill 1|2`, sora_net_kills.h; linkpos_farkill_ask lapses EXE_ASK_FRESH frames after the last ask).
// Game thread only (farkill_frame runs inside linkpos_frame's g_in_frame block, next to esync_frame); g_enemy_lock is never held across
// a guest call (the addDamage / applyDamage hooks take it).
// ======================================================================================================================
#define FK_VT_ADD 47           // DamageManager addDamage (as DMG_VT_ADD)
#define FK_VT_ENEMY_UPDATE 160 // the Enemy class's damage update (Actor vslot 160, +0x500)
#define FK_DM_RESET_LO 0x40    // calcDamage's reset (0x7000b952a4): +0x40..+0x4f = 0, +0x50 / +0x54 = -1; then +0x5c = -1 (and +0x6c = -1)
static volatile uint64_t g_fk_ask;
static volatile int g_fk_level;
static bool g_fk_pup_said;
static bool g_fk_live_said;
static uint64_t g_fk_upd;  // (the VERIFIED Enemy damage update of this game version; 0 = none known: nothing is forced)

static void fk_init(void) {  // linkpos_init (after dmg_init / esync_init: before any guest code runs)
    memset(&g_fk, 0, sizeof g_fk);
    g_fk_ask = 0, g_fk_level = 0, g_fk_live_said = false, g_fk_pupf = 0, g_fk_pup_said = false;
    g_fk_on = env_int("SAVAGEWIND_LINK_FARKILL", 1) != 0;
    g_fk_upd = !strcmp(g_game_version, "1.9.0") ? 0x700057b8ccull : !strcmp(g_game_version, "1.8.2") ? 0x700046839cull : 0;
    if (!g_fk_on) return;
    if (!g_fk_upd || !dispatch_lookup(g_fk_upd)) {
        LOG("[linkpos] farkill: no Enemy damage update known for game version %s: OFF\n", g_game_version);
        g_fk_on = 0;
        return;
    }
    LOG("[linkpos] farkill on (SAVAGEWIND_LINK_FARKILL=1): a friend's kill on an enemy here that gets no damage call while its AI runs is put in "
        "through addDamage + the enemy's own damage update (%llx); needs shared HP (EDMG %s), enemy sync (ESYNC %s: the AI signal) and the DLL's "
        "`set farkill 1`\n", (unsigned long long)g_fk_upd, g_edmg_on ? "on" : "OFF", g_esync_on ? "on" : "OFF");
}

// for sora_mod.dll (GetProcAddress), every net tick while its key farkill is on: level 1 = on, 2 = on + a line per watch / force.
// -> 1 = asked, 0 = this exe has SAVAGEWIND_LINK_FARKILL off (nothing is done)
int linkpos_farkill_ask(int level) {
    if (!g_fk_on) return 0;
    g_fk_level = level < 1 ? 1 : level > 2 ? 2 : level;
    g_fk_pupf = 0;  // (s300: the old call = the puppet kill off)
    exe_ask(&g_fk_ask);
    return 1;
}
// (s300) the same + flags: bit 0 = the puppet kill (live key farkillpup 1). The DLL calls this one only while farkillpup is on.
int linkpos_farkill_ask2(int level, int flags) {
    if (!g_fk_on) return 0;
    g_fk_level = level < 1 ? 1 : level > 2 ? 2 : level;
    g_fk_pupf = flags & 1;  // (set straight, never 0 in between: the frame may read it)
    exe_ask(&g_fk_ask);
    return 1;
}
// counters for `net diag`: watched, forced, rode, died, gave_up, full, watches now, then the reasons (FK_N); -> the count written, -1 = off
int linkpos_farkill_stats(uint64_t *out, int n) {
    if (!out || n <= 0) return -1;
    // (s300) layout: 0-5 counters, 6 watches now, 7.. the FK_N reasons (FK_GO_FAR = 7 + 8 = 15), then die: added, called, refused,
    // table full, dies waiting now, then the FKD_N reasons (sora_net_farkill.h reads them by these numbers)
    uint64_t v[6 + 1 + FK_N + 5 + FKD_N];
    _Static_assert(7 + FK_N == 16 && 6 + 1 + FK_N + 5 + FKD_N == 28, "farkill stats layout: sora_net_farkill.h reads v[15..27] by number");  // (s302 review LOW-4)
    v[0] = g_fk.st.watched, v[1] = g_fk.st.forced, v[2] = g_fk.st.rode, v[3] = g_fk.st.died, v[4] = g_fk.st.gave_up, v[5] = g_fk.st.full;
    v[6] = (uint64_t)g_fk.n;
    for (int i = 0; i < FK_N; i++) v[7 + i] = g_fk.st.why[i];
    uint64_t *dv = v + 7 + FK_N;
    dv[0] = g_fk.st.die_add, dv[1] = g_fk.st.die_call, dv[2] = g_fk.st.die_refused, dv[3] = g_fk.st.die_full, dv[4] = (uint64_t)g_fk.nd;
    for (int i = 0; i < FKD_N; i++) dv[5 + i] = g_fk.st.die_why[i];
    int k = (int)(sizeof v / sizeof *v);
    if (k > n) k = n;
    memcpy(out, v, sizeof *v * (size_t)k);
    return g_fk_on ? k : -1;
}

static bool fk_rd(uint64_t a, void *out, size_t n) {  // (the wake guard's reader: never faults)
    if (!in_guest(a) || readable(a, n) < n) return false;
    memcpy(out, (const void *)(uintptr_t)a, n);
    return true;
}
static uint64_t fk_rd64(uint64_t a) { uint64_t v = 0; return fk_rd(a, &v, 8) ? v : 0; }

// the force (FK_GO): -> 1 = the kill rode (and the damage update ran), 0 = it did not ride (nothing more called), -1 = refused (why in *why)
static int fk_force(uint64_t a, int32_t *life_after, const char **why) {
    Cpu *c = g_in_frame ? kernel_current_cpu() : NULL;
    *why = "-";
    if (!c) return *why = "no guest cpu (outside linkpos_frame)", -1;
    uint64_t dm = fk_rd64(a + ACTOR_DAMAGE_MGR), dvt = dm ? fk_rd64(dm) : 0, avt = fk_rd64(a);
    if (!in_guest(dm) || readable(dm, 0x70) < 0x70 || !in_guest(dvt) || !in_guest(avt)) return *why = "no damage manager", -1;
    uint64_t add = fk_rd64(dvt + 8 * FK_VT_ADD), upd = fk_rd64(avt + 8 * FK_VT_ENEMY_UPDATE);
    if (add != DMG_ADD_ENEMY) return *why = "its addDamage is not the enemies' one", -1;
    if (upd != g_fk_upd) return *why = "its class has another damage update (not the VERIFIED Enemy one)", -1;
    uint64_t rides;
    AcquireSRWLockExclusive(&g_enemy_lock);
    rides = g_edmg_st.rides + g_edmg_st.ride_dead;
    ReleaseSRWLockExclusive(&g_enemy_lock);
    // calcDamage's start, as the game does it before a frame's gather (its totals may be from the last frame it was calced)
    uint8_t *d = (uint8_t *)(uintptr_t)dm;
    memset(d + FK_DM_RESET_LO, 0, 0x10);
    *(int32_t *)(d + 0x50) = -1, *(int32_t *)(d + 0x54) = -1, *(int32_t *)(d + 0x5c) = -1, *(int32_t *)(d + 0x6c) = -1;
    Cpu save = *c;
    c->x[0] = dm, c->x[1] = DMG_SLOT_WEAPON, c->x[2] = 0, c->x[3] = 0, c->x[4] = 0, c->x[5] = 0xffffffffu, c->x[6] = 0xffffffffu, c->x[7] = 0;
    guest_call(c, add);  // (the hooked addDamage: dmg_add_common's ride puts the queued kill in, with the echo guard, as for a near enemy)
    *c = save;
    AcquireSRWLockExclusive(&g_enemy_lock);
    bool rode = g_edmg_st.rides + g_edmg_st.ride_dead != rides;
    ReleaseSRWLockExclusive(&g_enemy_lock);
    if (!rode) return *why = "the queue entry was gone (no ride)", 0;
    c->x[0] = a;
    guest_call(c, upd);  // (the enemy's own damage update: applyDamage takes the life, then its reactions; its AI plays the death)
    *c = save;
    *life_after = in_guest(a) && readable(a + ACTOR_LIFE, 4) == 4 ? *(const int32_t *)(uintptr_t)(a + ACTOR_LIFE) : -1;
    return 1;
}

// (s300 puppet kill) the die its AI would call at the end of the death: Actor vslot 54 (x1 = reason 0), only when that slot is one of
// the game's own die functions we hook (the enemy die, its two overrides, the base die: die_note then logs "died" and queues it for
// the DLL as for any kill), and only past the game's own test of FUN_7100aa5330 (state byte +0x64 != 3, u32 +0x78 bit 0 clear).
// -> 1 = called, -1 = refused (why in *why)
#define FK_VT_DIE 54
#define FK_DELETE_FLAG 0x78
static int fk_die_call(uint64_t a, const char **why) {
    Cpu *c = g_in_frame ? kernel_current_cpu() : NULL;
    *why = "-";
    if (!c) return *why = "no guest cpu (outside linkpos_frame)", -1;
    uint64_t vt = fk_rd64(a), fn = in_guest(vt) ? fk_rd64(vt + 8 * FK_VT_DIE) : 0;
    if (!fn || !(fn == SS->die_enemy || fn == SS->die_enemy_caller_a || fn == SS->die_enemy_caller_b || fn == SS->die_base))
        return *why = "its vslot 54 is not one of the game's die functions we know", -1;
    if (!dispatch_lookup(fn)) return *why = "no function at its vslot 54", -1;
    uint8_t st = 3;
    uint32_t fl = 1;
    if (!fk_rd(a + BASEPROC_STATE, &st, 1) || !fk_rd(a + FK_DELETE_FLAG, &fl, 4) || st == 3 || (fl & 1u))
        return *why = "its delete is asked already (the game's own test)", -1;
    Cpu save = *c;
    c->sp = (c->sp - 0x40) & ~0xfull;
    c->x[0] = a, c->x[1] = 0;
    guest_call(c, fn);  // (the hooked die: die_note logs + queues it; then the game's report, Defeated counter, drops, delete)
    *c = save;
    return 1;
}

// (s300) the die stage, once a frame while entries wait (only the puppet kill adds them)
static void fk_die_frame(uint64_t now) {
    for (int i = 0; i < g_fk.nd;) {
        FkDie *e = &g_fk.d[i];
        int list = -1;
        int32_t llife = 1;
        AcquireSRWLockExclusive(&g_enemy_lock);
        for (int k = 0; k < g_nenemy; k++)
            if (g_enemy[k].actor == e->actor) {
                list = g_enemy[k].hid != e->hid ? -1 : now - g_enemy[k].seen > 3 ? 0 : g_enemy[k].life > 0 ? 1 : 2;
                llife = g_enemy[k].life;
                break;
            }
        ReleaseSRWLockExclusive(&g_enemy_lock);
        uint8_t st = 0;
        uint32_t fl = 0;
        int32_t life = 0;
        int awake = 0;
        if (list >= 1) {  // (read only an actor the list holds lately with this HashId)
            int gwhy = 0;
            if (!fk_rd(e->actor + BASEPROC_STATE, &st, 1)) st = 3;
            if (!fk_rd(e->actor + FK_DELETE_FLAG, &fl, 4)) fl = 1;
            if (!fk_rd(e->actor + ACTOR_LIFE, &life, 4)) life = 1;
            awake = swg_check(fk_rd, e->actor, &gwhy) == SWG_AWAKE;
        }
        int d = fk_die_decide(e, now, list, st, fl, life, awake);
        if (d == FKD_WAIT) { i++; continue; }
        if (d == FKD_GO && !esx_actor_ok(e->actor, e->hid, NULL)) d = FKD_GONE;  // (s302 review MED-1: the live HashId + state, not the list's copy)
        g_fk.st.die_why[d]++;
        const char *nm = list >= 1 ? actor_name(e->actor) : NULL;
        float dist = list >= 1 && g_servo_actor ? link_dist(e->actor) : -1;
        uint32_t hid = e->hid;
        uint64_t a = e->actor, waited = now - e->at;
        fk_die_del(&g_fk, i);  // (every outcome but waiting ends the entry: one die call at most)
        if (d != FKD_GO) {
            if (g_fk_level >= 2)
                LOG("[linkpos] farkill pup: hid=%08x %s: no die from us after %llu frames: %s (list life %d)\n", hid, nm ? nm : "?",
                    (unsigned long long)waited, fk_die_txt(d), llife);
            continue;
        }
        const char *why;
        int r = fk_die_call(a, &why);
        if (r > 0) g_fk.st.die_call++;
        else g_fk.st.die_refused++;
        uint8_t st2 = 0;
        uint32_t fl2 = 0;
        (void)fk_rd(a + BASEPROC_STATE, &st2, 1), (void)fk_rd(a + FK_DELETE_FLAG, &fl2, 4);
        LOG("[linkpos] farkill pup: hid=%08x %s %.1f m, %llu frames after the force: %s%s (state %u, +0x78 %#x after)\n", hid, nm ? nm : "?", dist,
            (unsigned long long)waited, r > 0 ? "its own die (vslot 54, reason 0) called" : "die refused: ", r > 0 ? "" : why, st2, fl2);
    }
}

static void farkill_frame(void) {  // (inside linkpos_frame's g_in_frame block, game thread)
    if (!g_fk_on) return;
    bool live = exe_asked(&g_fk_ask);
    if (live != g_fk_live_said) {
        g_fk_live_said = live;
        LOG("[linkpos] farkill: %s\n", live ? "the DLL asks (set farkill): watching queued remote kills" : "the DLL stopped asking: no watches (as before)");
    }
    if (!live) { g_fk.n = 0, g_fk.nd = 0; return; }
    int pup = g_fk_pupf;
    if ((pup != 0) != g_fk_pup_said) {
        g_fk_pup_said = pup != 0;
        LOG("[linkpos] farkill: puppet kill %s\n", pup ? "on (set farkillpup 1): an enemy the game does not calc here is forced, then its own die once the list has it dead"
                                                      : "off (as before)");
    }
    if (!pup) g_fk.nd = 0;  // (off = no die stage at all)
    uint64_t now = g_vel_frame_id, ca[FK_MAX];
    uint32_t ch[FK_MAX];
    int nc = 0;
    AcquireSRWLockExclusive(&g_enemy_lock);
    for (int i = 0; i < g_ndmg_q && nc < FK_MAX; i++) {
        if (!g_dmg_q[i].rkill || !g_dmg_q[i].rhid) continue;
        for (int k = 0; k < g_nenemy; k++)  // (only an actor in the enemy list lately, with the same HashId: never a freed one)
            if (g_enemy[k].actor == g_dmg_q[i].actor && g_enemy[k].hid == g_dmg_q[i].rhid && now - g_enemy[k].seen <= 3) {
                ca[nc] = g_dmg_q[i].actor, ch[nc++] = g_dmg_q[i].rhid;
                break;
            }
    }
    ReleaseSRWLockExclusive(&g_enemy_lock);
    fk_sync(&g_fk, ca, ch, nc, now);
    for (int i = 0; i < g_fk.n; i++) {
        FkWatch *w = &g_fk.w[i];
        if (w->last_cand != now) continue;  // (in its grace frames: nothing to do)
        uint64_t a = w->actor;
        int gwhy = 0, g = swg_check(fk_rd, a, &gwhy);  // (s293 wake guard: only an awake actor is called into; nothing is woken)
        int32_t life = 0;
        if (!fk_rd(a + ACTOR_LIFE, &life, 4)) life = 0;
        float dist = pup && g_servo_actor ? link_dist(a) : -1;  // (s300: read before the rule only with the puppet kill on)
        int d = pup ? fk_decide2(w, now, g_esync_on, g == SWG_AWAKE ? 1 : 0, life, 1, dist)  // (s300 puppet kill)
                    : fk_decide(w, now, g_esync_on, g == SWG_AWAKE ? 1 : 0, life);       // (off: exactly the s293 rule)
        if (d == FK_WAITING) continue;
        if (!pup) dist = g_servo_actor ? link_dist(a) : -1;  // (off: where s293 read it)
        bool first = !(w->said & (1u << d));
        if (first) w->said |= (uint16_t)(1u << d), g_fk.st.why[d]++;
        if (d == FK_GAVE_UP && first) g_fk.st.gave_up++;
        const char *nm = actor_name(a);
        if (first && g_fk_level >= 2) {  // (one line per watch and reason: which gate the lab sees)
            uint32_t fl = 0, f212 = 0;
            uint8_t f34 = 0;
            uint64_t dm = fk_rd64(a + ACTOR_DAMAGE_MGR);
            (void)fk_rd(a + 0x518, &fl, 4);
            if (dm) (void)fk_rd(dm + 0x34, &f34, 1), (void)fk_rd(dm + 0x212, &f212, 2);
            LOG("[linkpos] farkill: hid=%08x %s %.1f m: no a2=2 damage call for %llu frames, AI %s, any damage call %s (a2 seen %#x), wake guard %s, "
                "life %d; actor +0x518 %#x (bit 26 %u), dm +0x34 %u, dm +0x212 %#x (bit 2 %u) -> %s\n", w->hid, nm ? nm : "?", dist,
                (unsigned long long)(now - (w->dmg2 ? w->dmg2 : w->since)), w->ai ? (now - w->ai <= FK_AI_FRESH ? "runs" : "stopped") : "never seen",
                w->anyd ? "seen" : "none", (unsigned)w->a2mask, g == SWG_AWAKE ? "awake" : swg_why_txt(gwhy), life, fl, (fl >> 26) & 1u, f34, f212,
                (f212 >> 2) & 1u, fk_why_txt(d));
        }
        if (d != FK_GO && d != FK_GO_FAR) continue;
        fk_tried(w, now);
        int32_t after = life;
        const char *why;
        int r = fk_force(a, &after, &why);
        g_fk.st.forced++;
        if (r > 0) g_fk.st.rode++;
        if (r > 0 && after <= 0) g_fk.st.died++;
        int dq = d == FK_GO_FAR && r > 0 && after <= 0 ? fk_die_add(&g_fk, a, w->hid, now) : 0;  // (s300: its die waits for the list)
        if (g_fk_level >= 2 || d == FK_GO_FAR)
            LOG("[linkpos] farkill%s: hid=%08x %s %.1f m: try %d: %s (life %d -> %d)%s\n", d == FK_GO_FAR ? " pup" : "", w->hid, nm ? nm : "?", dist, w->tries,
                r > 0 ? (after <= 0 ? (d == FK_GO_FAR ? "the kill rode addDamage + the enemy's damage update: life 0 (the game does not calc it here)"
                                                      : "the kill rode addDamage + the enemy's damage update: life 0, its AI plays the death")
                                    : "it rode but the life is not 0 (GUESS: a damage callback took it down)")
                      : why, life, after,
                dq > 0 ? "; its die waits until the enemy list has it dead" : dq < 0 ? "; die table full: as before, it dies when we come near" : "");
    }
    if (g_fk.nd) fk_die_frame(now);
}
