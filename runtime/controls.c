/* Controls: what the runtime adds on top of the players' remotes (wpad.c builds them from the bindings).
 *
 * Button controls (MODE_PAD, the default). The game has a style of its own that needs no motion: the Wii Remote held
 * sideways (2 swings, pitches, throws and jumps; 1 bunts, dashes and sends the runners; the d-pad moves). Players with
 * button controls always get that style, in every part of the game, so nothing the game asks for is out of reach, and
 * their buttons are laid out by what is being played: the same button can throw while fielding and call the runners back
 * while running. Which part that is follows from the game's own code: fn_8015BA5C ("control type of player n": 0 upright,
 * 1 Nunchuk, 2 sideways) is asked by the batting, pitching, fielding and running code, each from its own functions.
 *
 * Everything written to the game's memory here depends only on the remotes' frames (g_wii[].mode), which netplay shares:
 * every machine does the same. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime.h"
#include "gpu.h"
#include "mod_api.h"
#include "input.h"
#include "names.h"

#define LIVE_SETTINGS 0x807956C0u   /* -> live per-player settings: style at +0x3A+p, Nunchuk at +0x3E+p */
#define STYLE_TABLE 0x8063B7F0u     /* the Controls screen's table: 4 x [style, guide, cursor] */
#define MATCH_INPUT 0x80794C20u     /* -> the match's player input object: only there during a match (paused or not) */
#define PROMPT_ASKS 0x803133B8u     /* fn_8031335C: "does player n get the motion prompts?" (no with a sideways remote) */

enum { WII_LEFT = 0x0001, WII_RIGHT = 0x0002, WII_DOWN = 0x0004, WII_UP = 0x0008, WII_PLUS = 0x0010,
       WII_2 = 0x0100, WII_1 = 0x0200, WII_B = 0x0400, WII_A = 0x0800, WII_MINUS = 0x1000, WII_HOME = 0x8000 };
/* the d-pad as a player holding the remote sideways sees it (its top to the left) */
enum { SIDE_LEFT = WII_UP, SIDE_RIGHT = WII_DOWN, SIDE_UP = WII_RIGHT, SIDE_DOWN = WII_LEFT };

/* callers of the control-type query, per part of a match */
static const u32 BAT_CALLERS[] = {0x800B9B34, 0x800BBA7C, 0x800BBEFC, 0x800BC094, 0x800BC1C8, 0x800BC8BC, 0x800BDEB4, 0x800BE77C};
static const u32 PITCH_CALLERS[] = {0x8015D3DC, 0x8015D620, 0x801647A4};
static const u32 FIELD_CALLERS[] = {0x800C8384, 0x800CE0E4, 0x800E5A58, 0x800E5C00, 0x80110D1C, 0x8011B288, 0x801225DC};
static const u32 RUN_CALLERS[] = {0x80157AA8, 0x80159190, 0x8032CFAC};
static const u32 MATCH_CALLERS[] = {0x8031335C, 0x800C8AFC};   /* every frame of a match, any part */
#define N(a) (sizeof a / sizeof *a)

extern const u32 g_fn_count;
extern const u32 g_fn_addr[];

/* ---------------------------------------------------------------- which part of the game */

static u64 now, seen[4][P_COUNT], seen_match[4];   /* per player: in Toy Field the CPU pitches to you while you field */
#define RECENT(t) ((t) && now - (t) < 20)
static int last_specific(int pl) {
    int best = P_MENU;
    u64 t = 0;
    for (int p = P_BAT; p <= P_RUN; p++) if (seen[pl][p] > t) { best = p; t = seen[pl][p]; }
    return best;
}
static int in_match(void) { u32 m = mr32(MATCH_INPUT); return m >= 0x80000000u; }
/* the part whose code asked last. It stays while the match runs (the batting code, for one, doesn't ask every frame);
 * P_OTHER: a match, but none of them (paused, a minigame); P_MENU: no match */
static int part_of(int pl) {
    if (!in_match()) return P_MENU;
    int best = last_specific(pl);
    return best != P_MENU && (RECENT(seen[pl][best]) || RECENT(seen_match[pl])) ? best : P_OTHER;
}
/* replays, highlights, celebrations, scene changes: the match runs, but no part of it asks about this player */
static int cutscene(int pl) { int p = last_specific(pl); return in_match() && RECENT(seen_match[pl]) && !RECENT(seen[pl][p]); }

static u32 fn_containing(u32 addr) {
    u32 lo = 0, hi = g_fn_count;
    while (hi - lo > 1) { u32 mid = (lo + hi) / 2; if (g_fn_addr[mid] <= addr) lo = mid; else hi = mid; }
    return g_fn_addr[lo];
}
static int in(const u32 *set, unsigned n, u32 fn) { for (unsigned i = 0; i < n; i++) if (set[i] == fn) return 1; return 0; }
enum { C_MATCH = P_COUNT, C_NONE };
static int caller_part(u32 lr) {   /* call site -> part (P_*) or C_*; cached */
    static struct { u32 lr; u8 p; } cache[512];
    static int n;
    for (int i = 0; i < n; i++) if (cache[i].lr == lr) return cache[i].p;
    u32 f = fn_containing(lr - 4);
    int p = in(BAT_CALLERS, N(BAT_CALLERS), f) ? P_BAT : in(PITCH_CALLERS, N(PITCH_CALLERS), f) ? P_PITCH
          : in(FIELD_CALLERS, N(FIELD_CALLERS), f) ? P_FIELD : in(RUN_CALLERS, N(RUN_CALLERS), f) ? P_RUN
          : in(MATCH_CALLERS, N(MATCH_CALLERS), f) ? C_MATCH : C_NONE;
    if (n < 512) { cache[n].lr = lr; cache[n].p = (u8)p; n++; }
    return p;
}

static int pad_channel(int ch) { return ch >= 0 && ch < 4 && g_wii[ch].mode == MODE_PAD; }
static u32 live_settings(void) { u32 live = mr32(LIVE_SETTINGS); return live >= 0x80000000u && live < 0x81800000u ? live : 0; }

/* fn_8015BA5C(this, s8 player): control type */
void FN_fn_8015BA5C(CPU *c) {
    int pl = (s32)(s8)c->r[4];
    u32 live = mr32(LIVE_SETTINGS) + (u32)pl;
    int p = caller_part(c->lr), type = mr8(live + 0x3A) ? 2 : mr8(live + 0x3E) ? 1 : 0;
    if (p <= P_RUN) seen[pl & 3][p] = now;
    else if (p == C_MATCH) seen_match[pl & 3] = now;
    /* the prompts over the player's head: the game has none for the sideways remote. It is told "upright" here, and
     * prompts.c draws a card with the player's button in the place of each */
    if (c->lr == PROMPT_ASKS && pad_channel(pl)) type = 0;
    c->r[3] = (u32)type;
}
/* the running code doesn't say for whom: the batting side's players (the batter becomes a runner) */
static int running(CPU *c, void *user) {
    (void)c; (void)user;
    for (int pl = 0; pl < 4; pl++) { int p = last_specific(pl); if (p == P_BAT || p == P_RUN) seen[pl][P_RUN] = now; }
    return 0;
}

/* KPADRead(chan, KPADStatus *buf, len) -> samples: the pointer is exactly where the mouse / stick put it.
 * KPAD smooths and lags the position it computes from the sensor-bar dots (a Wii Remote shakes in the
 * hand); a mouse doesn't need that. KPADStatus is 0x84 bytes: pos at +0x20 / +0x24, dpd_valid at +0x5E. */
static int exact_pointer(CPU *c, void *user) {
    (void)user;
    s32 chan = (s32)c->r[3];
    u32 buf = c->r[4];
    void rt_call_original(CPU *c, u32 addr);
    rt_call_original(c, 0x805FCE10u);
    s32 n = (s32)c->r[3];
    if (chan < 0 || chan > 3 || !(g_wii[chan].flags & WF_IR)) return 1;   /* real remotes: KPAD's own pointer */
    for (s32 i = 0; i < n && i < 16; i++) {
        u32 st = buf + 0x84 * (u32)i;
        if ((s8)mr8(st + 0x5E) <= 0) continue;   /* KPAD doesn't see the pointer (off screen) */
        mw32(st + 0x20, f2u(g_wii[chan].ir_x));
        mw32(st + 0x24, f2u(g_wii[chan].ir_y));
    }
    return 1;
}

void controls_init(void) {
    input_init();
    int rt_hook(u32 addr, MssHook fn, void *user);
    if (!ENV("RT_POINTER_SMOOTH")) rt_hook(0x805FCE10u, exact_pointer, NULL);
    if (rt_hook(0x8032D154u, running, NULL)) fprintf(stderr, "controls: could not hook the running code\n");
}

/* once per retrace, after the frames are in: the players with button controls are on the sideways style */
void controls_begin_tick(void) {
    now++;
    u32 live = live_settings();
    for (int ch = 0; ch < 4; ch++) {
        if (!pad_channel(ch)) continue;
        mw8(STYLE_TABLE + 3 * ch, 1);
        if (live) { mw8(live + 0x3A + ch, 1); mw8(live + 0x3E + ch, 0); }
    }
}

/* ---------------------------------------------------------------- buttons -> the sideways remote */

/* the close play ("press the button shown") is on the screen: prompts.c sees its buttons being drawn. Only what this
 * player's own buttons mean depends on it, never the game's memory */
static int close_play(void) { u64 f = prompts_close_play(); return f && g_gpu.frames - f < 12; }
int controls_part(int pl) {   /* what the buttons mean now, for player pl (the icons ask too) */
    int ch = wpad_channel_of(pl);
    if (ch < 0) return P_MENU;
    int p = part_of(ch);
    return p != P_MENU && close_play() ? P_OTHER : p;
}

void controls_tick(int pl, int ch, ControlsOut *out) {
    memset(out, 0, sizeof *out);
    int p = controls_part(pl);
    u16 b = 0;
#define V(a) input_value_p(pl, ACT_##a)
#define HELD(a) input_pressed_p(pl, ACT_##a)
    static u32 tick[4];
    u32 t = ++tick[pl];
    int beat = (t / 3) % 2 == 0;   /* for the game's "tap repeatedly": 10 taps a second */
    /* dashing is tapping; holding the button taps by itself */
    static u8 dash_held[4];
    int dash = HELD(FIELD_DASH) || HELD(RUN_DASH);
    dash_held[pl] = (u8)(!dash ? 0 : dash_held[pl] < 255 ? dash_held[pl] + 1 : 255);
    int tapping = dash_held[pl] < 15 || beat;
    if (HELD(MENU_PAUSE)) b |= WII_PLUS;
    if (HELD(MENU_MINUS)) b |= WII_MINUS;
    if (HELD(MENU_HOME)) b |= WII_HOME;
    out->ptr_dx = V(PT_RIGHT) - V(PT_LEFT);
    out->ptr_dy = V(PT_DOWN) - V(PT_UP);
    /* a stick as a d-pad: the stronger direction, both near the diagonal */
    float x = V(MOVE_RIGHT) - V(MOVE_LEFT), y = V(MOVE_DOWN) - V(MOVE_UP), ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    int l = 0, r = 0, u = 0, d = 0;
    if (ax > 0.3f || ay > 0.3f) {
        if (ax > ay * 0.45f) { l = x < 0; r = x > 0; }
        if (ay > ax * 0.45f) { u = y < 0; d = y > 0; }
    }
    static u32 steal_held[4];
    static u32 let_go[4];   /* the pitch button's release */
    static u8 pitching[4], going_back[4];
    if (p != P_RUN) going_back[pl] = 0;
    u16 dir = (u16)((l ? SIDE_LEFT : 0) | (r ? SIDE_RIGHT : 0) | (u ? SIDE_UP : 0) | (d ? SIDE_DOWN : 0));
    switch (p) {
    case P_MENU:   /* menus read the remote upright */
        b |= (u16)((l ? WII_LEFT : 0) | (r ? WII_RIGHT : 0) | (u ? WII_UP : 0) | (d ? WII_DOWN : 0));
        if (HELD(MENU_OK)) b |= WII_A;
        if (HELD(MENU_BACK)) b |= WII_B;
        if (HELD(MENU_STAR)) b |= WII_2;
        if (HELD(MENU_ABILITY)) b |= WII_1;
        break;
    case P_BAT:
        if (!HELD(BAT_STEAL)) steal_held[pl] = 0;
        if (HELD(BAT_SWING)) b |= HELD(BAT_STAR) ? WII_1 | WII_2 : WII_2;   /* a star swing is 1 + 2 */
        if (HELD(BAT_BUNT)) b |= WII_1;
        if (HELD(BAT_STEAL) && !HELD(BAT_SWING)) {
            /* a steal is 1 and the base's direction (up 2nd, left 3rd, down home) pressed together: again and again while
             * the button is held. Without a direction 2nd and 3rd take turns, so whoever can go goes */
            u32 n = steal_held[pl]++;
            u16 to = dir & (SIDE_UP | SIDE_LEFT | SIDE_DOWN) ? dir : (n / 12) % 2 ? SIDE_LEFT : SIDE_UP;
            if (n % 12 < 6) b |= (u16)(to | WII_1);
        } else if (HELD(BAT_CENTER)) b |= SIDE_DOWN;
        else b |= dir & (SIDE_LEFT | SIDE_RIGHT | SIDE_DOWN);   /* down: the middle too */
        break;
    case P_PITCH: {
        int hold = HELD(PITCH_THROW);
        if (!hold && pitching[pl]) let_go[pl] = t;
        pitching[pl] = (u8)hold;
        if (hold) b |= WII_2;
        if (HELD(PITCH_STAR)) b |= WII_1;
        if (HELD(PITCH_PICKOFF)) b |= (u16)(WII_A | (dir ? dir : SIDE_RIGHT));
        if (HELD(PITCH_CENTER)) b |= SIDE_DOWN;
        b |= dir & (SIDE_LEFT | SIDE_RIGHT);   /* on the mound, and curving the ball */
        /* the changeup: down (or up) while the pitch goes. Down on its own is the middle of the mound */
        if ((u || d) && (hold || (let_go[pl] && t - let_go[pl] < 30))) b |= SIDE_UP;
        else if (d) b |= SIDE_DOWN;
        break;
    }
    case P_FIELD:
        b |= dir;
        if (HELD(FIELD_THROW)) b |= WII_2;
        if (HELD(FIELD_DASH) && (tapping || HELD(FIELD_THROW))) b |= WII_1;   /* (with the throw button: an attack) */
        if (HELD(FIELD_SWAP)) b |= WII_A;
        if (HELD(FIELD_ATTACK)) b |= WII_1 | WII_2;
        break;
    case P_RUN:
        b |= dir;
        if (HELD(RUN_ADVANCE)) { b |= WII_1; going_back[pl] = 0; }
        if (HELD(RUN_RETURN)) { b |= WII_2; going_back[pl] = 1; }
        if (HELD(RUN_DASH) && tapping) {
            /* the game dashes by tapping the button that sends the runners, which would also send the ones on a base: only
             * while somebody is running, and with others standing, for that runner alone (with the base's direction) */
            int to = prompts_runner_moving(), others = prompts_runner_standing();
            if (to && going_back[pl]) b |= WII_2;
            else if (to) b |= (u16)(WII_1 | (!others || dir ? 0 : to & 8 ? SIDE_DOWN : to & 4 ? SIDE_LEFT : to & 2 ? SIDE_UP : SIDE_RIGHT));
        }
        break;
    default:   /* paused, a minigame, a close play: the game's four buttons */
        b |= dir;
        if (HELD(EX_2)) b |= WII_2;
        if (HELD(EX_1)) b |= WII_1;
        if (HELD(EX_A)) b |= WII_A;
        if (HELD(EX_B)) b |= WII_B;
    }
    if (p != P_MENU && cutscene(ch))   /* any button skips it (the game wants A) */
        for (int a = ACT_EX_2; a <= ACT_EX_B; a++) if (input_pressed_p(pl, (Action)a)) b |= WII_A;
#undef V
#undef HELD
    out->buttons = b;
    static int last_p[4] = {-1, -1, -1, -1};
    if (p != last_p[pl] && ENV("RT_CTLLOG")) {
        static const char *NAME[] = {"menu", "batting", "pitching", "fielding", "running", "other"};
        fprintf(stderr, "controls: player %d %s (frame %llu)\n", pl + 1, NAME[p], (unsigned long long)g_gpu.frames);
    }
    last_p[pl] = p;
}

/* ---------------------------------------------------------------- the button icons */

/* the actions one of the game's Wii Remote icons stands for in this part of the game (what controls_tick makes of them,
 * backwards); the d-pad gets the four directions. Returns how many were written */
int controls_glyph_actions(int part, int icon, int out[4]) {
    static const s16 T[][GI_COUNT] = {
#define A(x) (ACT_##x + 1)
        [P_MENU] = {[GI_A] = A(MENU_OK), [GI_B] = A(MENU_BACK), [GI_2] = A(MENU_STAR), [GI_1] = A(MENU_ABILITY), [GI_C] = A(MENU_STAR), [GI_Z] = A(MENU_ABILITY)},
        [P_BAT] = {[GI_2] = A(BAT_SWING), [GI_1] = A(BAT_BUNT)},
        [P_PITCH] = {[GI_2] = A(PITCH_THROW), [GI_1] = A(PITCH_STAR)},
        [P_FIELD] = {[GI_2] = A(FIELD_THROW), [GI_1] = A(FIELD_DASH), [GI_A] = A(FIELD_SWAP)},
        [P_RUN] = {[GI_2] = A(RUN_RETURN), [GI_1] = A(RUN_ADVANCE)},
        [P_OTHER] = {[GI_2] = A(EX_2), [GI_1] = A(EX_1), [GI_A] = A(EX_A), [GI_B] = A(EX_B)}};
    if (icon == GI_DPAD) { out[0] = ACT_MOVE_UP; out[1] = ACT_MOVE_DOWN; out[2] = ACT_MOVE_LEFT; out[3] = ACT_MOVE_RIGHT; return 4; }
    int a = icon == GI_PLUS ? A(MENU_PAUSE) : icon == GI_MINUS ? A(MENU_MINUS) : icon == GI_HOME ? A(MENU_HOME) : T[part][icon];
    if (!a) a = T[P_OTHER][icon];
#undef A
    if (!a) return 0;
    out[0] = a - 1;
    return 1;
}
