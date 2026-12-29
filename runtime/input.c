/* Input bindings (see input.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "runtime.h"
#include "gpu.h"
#include "input.h"
#include "platform.h"

static const struct { const char *id, *label, *group; } ACT[ACT_COUNT] = {
#define X(id, label, group) {#id, label, group},
    ACTIONS(X)
#undef X
};
const char *input_action_id(Action a) { return ACT[a].id; }

/* default bindings: none, every player binds their own (the launcher warns about an unbound remote) */
static const char *DEFAULTS[ACT_COUNT];

/* The automatic controller layout: what any controller does for a player who hasn't bound a controller input
 * themselves, so a controller works as soon as it's connected. Binding any controller input (of the player's mode)
 * turns it off for that player; keyboard and mouse bindings live next to it.
 * Button controls: the way baseball games of the GameCube's time are played: one button to swing, pitch, throw and jump,
 * one to dash, two for the runners, a shoulder button for star moves. */
static const char *AUTO_PAD[ACT_COUNT] = {
    [ACT_MENU_OK] = "pad:a",
    [ACT_MENU_BACK] = "pad:b",
    [ACT_MENU_STAR] = "pad:x",
    [ACT_MENU_ABILITY] = "pad:y",
    [ACT_MENU_PAUSE] = "pad:start",
    [ACT_MENU_MINUS] = "pad:back",
    [ACT_MENU_HOME] = "pad:guide",
    [ACT_MOVE_UP] = "pad:ly-, pad:up",
    [ACT_MOVE_DOWN] = "pad:ly+, pad:down",
    [ACT_MOVE_LEFT] = "pad:lx-, pad:left",
    [ACT_MOVE_RIGHT] = "pad:lx+, pad:right",
    [ACT_BAT_SWING] = "pad:a",
    [ACT_BAT_BUNT] = "pad:b",
    [ACT_BAT_STAR] = "pad:rt, pad:rb",
    [ACT_BAT_CENTER] = "pad:lt, pad:lb",
    [ACT_BAT_STEAL] = "pad:y",
    [ACT_PITCH_THROW] = "pad:a",
    [ACT_PITCH_STAR] = "pad:rt, pad:rb",
    [ACT_PITCH_CENTER] = "pad:lt, pad:lb",
    [ACT_PITCH_PICKOFF] = "pad:b",
    [ACT_FIELD_THROW] = "pad:a",
    [ACT_FIELD_DASH] = "pad:b",
    [ACT_FIELD_SWAP] = "pad:x, pad:lt, pad:lb",
    [ACT_FIELD_ATTACK] = "pad:y, pad:rt, pad:rb",
    [ACT_RUN_ADVANCE] = "pad:y",
    [ACT_RUN_RETURN] = "pad:x",
    [ACT_RUN_DASH] = "pad:b",
    [ACT_EX_2] = "pad:a",
    [ACT_EX_1] = "pad:b",
    [ACT_EX_A] = "pad:x",
    [ACT_EX_B] = "pad:y",
    [ACT_PT_UP] = "pad:ry-",
    [ACT_PT_DOWN] = "pad:ry+",
    [ACT_PT_LEFT] = "pad:rx-",
    [ACT_PT_RIGHT] = "pad:rx+",
    /* emulated Wii Remote: the game's Wii Remote + Nunchuk scheme, so the Nunchuk counts as plugged in (auto_nunchuk) */
    [ACT_WM_A] = "pad:a, pad:rb",          /* RB is A + B together (title screen, star moves) */
    [ACT_WM_B] = "pad:b, pad:rb",
    [ACT_WM_1] = "pad:ls",
    [ACT_WM_2] = "pad:rs",
    [ACT_WM_PLUS] = "pad:start",
    [ACT_WM_MINUS] = "pad:back",
    [ACT_WM_HOME] = "pad:guide",
    [ACT_WM_UP] = "pad:up", [ACT_WM_DOWN] = "pad:down", [ACT_WM_LEFT] = "pad:left", [ACT_WM_RIGHT] = "pad:right",
    [ACT_NC_UP] = "pad:ly-", [ACT_NC_DOWN] = "pad:ly+", [ACT_NC_LEFT] = "pad:lx-", [ACT_NC_RIGHT] = "pad:lx+",
    [ACT_NC_Z] = "pad:lb",
    [ACT_NC_C] = "pad:lt",
    [ACT_WM_POINT_UP] = "pad:ry-", [ACT_WM_POINT_DOWN] = "pad:ry+", [ACT_WM_POINT_LEFT] = "pad:rx-", [ACT_WM_POINT_RIGHT] = "pad:rx+",
    [ACT_WM_THROW] = "pad:x",              /* at once: quick swing, throw the ball */
    [ACT_WM_SHAKE] = "pad:y",
    [ACT_WM_CHARGE] = "pad:rt",            /* hold: wind up / charge; let go: pitch / swing */
};

/* ---------------------------------------------------------------- bindings */

enum { B_KEY, B_MOUSE, B_PAD_BUTTON, B_PAD_AXIS, B_JOY_BUTTON, B_JOY_AXIS, B_JOY_HAT };
typedef struct { u8 kind, index; s8 dir; u8 hat; } Binding;   /* dir: +1 / -1 half of an axis */
#define MAXB 8
#define NPL 4
static Binding binds[NPL][ACT_COUNT][MAXB];
static int nbinds[NPL][ACT_COUNT];
/* per player: control mode, device (DEV_*), Nunchuk plugged in (emulated remote) */
enum { DEV_ANY, DEV_KEYBOARD, DEV_PAD1, DEV_WIIMOTE1 = DEV_PAD1 + 4, DEV_NONE = DEV_WIIMOTE1 + 4, DEV_AUTO };
/* DEV_AUTO, the default for everybody: controllers join in the order they're first used (a button or a pushed stick, so
 * a device that is connected but idle takes nobody's place): the first is player 1's, the next player 2's ... Player 1
 * is always there and has the keyboard and mouse too; players 2-4 come in when their controller does. A controller that
 * goes leaves its player free for the next one used, so reconnecting picks up where it was. */
static int pmode[NPL] = {MODE_PAD, MODE_PAD, MODE_PAD, MODE_PAD};
#define BOUND(m) ((m) == MODE_PAD || (m) == MODE_WIIMOTE)          /* a mode that reads bindings */
#define IN_MODE(a, m) (ACT_IS_PAD(a) == ((m) == MODE_PAD))         /* ... and which of them */
static int pdev[NPL] = {DEV_AUTO, DEV_AUTO, DEV_AUTO, DEV_AUTO};
static volatile int joined[NPL];              /* DEV_AUTO: a controller has joined as this player (stays set) */
static int pnunchuk[NPL];          /* off by default: the sideways scheme */
static const char *MODE_NAMES[] = {"off", "pad", "wiimote", "real"};   /* by MODE_* */
int input_player_mode(int pl) { return pl >= 0 && pl < NPL ? pmode[pl] : MODE_OFF; }
static int autopad[NPL], unbound[NPL], haskeys[NPL];        /* the automatic layout is on; the player has no bindings at all */
static volatile int auto_nunchuk[NPL];        /* set for good once the automatic layout is in use */
static volatile int ptr_hidden[NPL];
int input_player_nunchuk(int pl) { return pl >= 0 && pl < NPL && (pnunchuk[pl] || auto_nunchuk[pl]); }
/* is this player's remote switched on? (automatic players 2-4: once their controller is here, or with keys bound) */
int input_player_present(int pl) { return pl >= 0 && pl < NPL && (pdev[pl] != DEV_AUTO || pl == 0 || joined[pl] || haskeys[pl]); }
int input_player_auto(int pl) { return pl >= 0 && pl < NPL && autopad[pl]; }
int input_pointer_hidden(int pl) { return pl >= 0 && pl < NPL && ptr_hidden[pl]; }
int input_player_wiimote(int pl) { return pl >= 0 && pl < NPL && pdev[pl] >= DEV_WIIMOTE1 && pdev[pl] < DEV_NONE ? pdev[pl] - DEV_WIIMOTE1 : pl; }
int input_player_mouse(int pl) {   /* the first player whose device takes in the keyboard and mouse */
    for (int i = 0; i < NPL; i++)
        if (BOUND(pmode[i]))
            if (pdev[i] == DEV_ANY || pdev[i] == DEV_KEYBOARD || pdev[i] == DEV_AUTO) return i == pl;
    return 0;
}
static void dev_name(int d, char *out, size_t n) {
    if (d == DEV_AUTO) snprintf(out, n, "auto");
    else if (d == DEV_ANY) snprintf(out, n, "any");
    else if (d == DEV_KEYBOARD) snprintf(out, n, "keyboard");
    else if (d < DEV_WIIMOTE1) snprintf(out, n, "controller%d", d - DEV_PAD1 + 1);
    else if (d < DEV_NONE) snprintf(out, n, "wiimote%d", d - DEV_WIIMOTE1 + 1);
    else snprintf(out, n, "none");
}
static int dev_parse(const char *s) {
    if (!strcasecmp(s, "auto")) return DEV_AUTO;
    if (!strcasecmp(s, "any")) return DEV_ANY;
    if (!strcasecmp(s, "keyboard")) return DEV_KEYBOARD;
    if (!strncasecmp(s, "controller", 10) && s[10] >= '1' && s[10] <= '4') return DEV_PAD1 + s[10] - '1';
    if (!strncasecmp(s, "wiimote", 7) && s[7] >= '1' && s[7] <= '4') return DEV_WIIMOTE1 + s[7] - '1';
    return DEV_NONE;
}

static const char *PAD_BUTTONS[] = {"a", "b", "x", "y", "back", "guide", "start", "ls", "rs", "lb", "rb", "up", "down", "left", "right"};
static const char *PAD_AXES[] = {"lx", "ly", "rx", "ry", "lt", "rt"};
static const char *MOUSE[] = {"left", "middle", "right", "x1", "x2"};
static const char *HATS[] = {"up", "right", "down", "left"};

/* SDL (loaded by window.c; the capture mode loads its own) */
static void *sdl;
static const u8 *(*SDL_GetKeyboardState_)(int *);
static u32 (*SDL_GetMouseState_)(int *, int *);
static int (*SDL_GetScancodeFromName_)(const char *);
static const char *(*SDL_GetScancodeName_)(int);
static int (*SDL_NumJoysticks_)(void);
static int (*SDL_IsGameController_)(int);
static void *(*SDL_GameControllerOpen_)(int);
static u8 (*SDL_GameControllerGetButton_)(void *, int);
static short (*SDL_GameControllerGetAxis_)(void *, int);
static void *(*SDL_JoystickOpen_)(int);
static u8 (*SDL_JoystickGetButton_)(void *, int);
static short (*SDL_JoystickGetAxis_)(void *, int);
static u8 (*SDL_JoystickGetHat_)(void *, int);
static int (*SDL_JoystickNumButtons_)(void *);
static int (*SDL_JoystickNumAxes_)(void *);
static int (*SDL_JoystickNumHats_)(void *);
static u8 (*SDL_JoystickGetAttached_)(void *);
static void (*SDL_JoystickUpdate_)(void);
static void (*SDL_GameControllerUpdate_)(void);
static const char *(*SDL_JoystickName_)(void *);
static int (*SDL_GameControllerRumble_)(void *, u16, u16, u32);   /* optional (SDL 2.0.9+) */
static int (*SDL_JoystickRumble_)(void *, u16, u16, u32);
#define SYM(n) (*(void **)&n##_ = plat_dlsym(sdl, #n))
static int sdl_syms(void) {
    return SYM(SDL_GetKeyboardState) && SYM(SDL_GetMouseState) && SYM(SDL_GetScancodeFromName) && SYM(SDL_GetScancodeName) &&
           SYM(SDL_NumJoysticks) && SYM(SDL_IsGameController) && SYM(SDL_GameControllerOpen) && SYM(SDL_GameControllerGetButton) &&
           SYM(SDL_GameControllerGetAxis) && SYM(SDL_JoystickOpen) && SYM(SDL_JoystickGetButton) && SYM(SDL_JoystickGetAxis) &&
           SYM(SDL_JoystickGetHat) && SYM(SDL_JoystickNumButtons) && SYM(SDL_JoystickNumAxes) && SYM(SDL_JoystickNumHats) &&
           SYM(SDL_JoystickGetAttached) && SYM(SDL_JoystickUpdate) && SYM(SDL_GameControllerUpdate) && SYM(SDL_JoystickName) &&
           (SYM(SDL_GameControllerRumble), SYM(SDL_JoystickRumble), 1);
}

static int find(const char *const *names, int n, const char *s) {
    for (int i = 0; i < n; i++) if (!strcmp(names[i], s)) return i;
    return -1;
}

/* "pad:a", "pad:lx-", "key:Space", "mouse:left", "joy:b3", "joy:a1+", "joy:h0up" */
static int parse(const char *s, Binding *b) {
    memset(b, 0, sizeof *b);
    if (!strncmp(s, "key:", 4)) {
        if (!SDL_GetScancodeFromName_) return 0;
        int sc = SDL_GetScancodeFromName_(s + 4);
        if (sc <= 0) return 0;
        b->kind = B_KEY; b->index = (u8)sc;
        return 1;
    }
    if (!strncmp(s, "mouse:", 6)) {
        int i = find(MOUSE, 5, s + 6);
        if (i < 0) return 0;
        b->kind = B_MOUSE; b->index = (u8)i;
        return 1;
    }
    if (!strncmp(s, "pad:", 4)) {
        char name[16];
        snprintf(name, sizeof name, "%s", s + 4);
        size_t l = strlen(name);
        int i = find(PAD_BUTTONS, 15, name);
        if (i >= 0) { b->kind = B_PAD_BUTTON; b->index = (u8)i; return 1; }
        if (l && (name[l - 1] == '+' || name[l - 1] == '-')) { b->dir = name[l - 1] == '+' ? 1 : -1; name[l - 1] = 0; }
        i = find(PAD_AXES, 6, name);
        if (i < 0) return 0;
        if (i >= 4) b->dir = 1;   /* triggers only go one way */
        if (!b->dir) return 0;
        b->kind = B_PAD_AXIS; b->index = (u8)i;
        return 1;
    }
    if (!strncmp(s, "joy:", 4)) {
        const char *p = s + 4;
        if (*p == 'b') { b->kind = B_JOY_BUTTON; b->index = (u8)atoi(p + 1); return 1; }
        if (*p == 'a') {
            b->kind = B_JOY_AXIS; b->index = (u8)atoi(p + 1);
            b->dir = strchr(p, '-') ? -1 : 1;
            return 1;
        }
        if (*p == 'h') {
            char *e;
            b->kind = B_JOY_HAT; b->index = (u8)strtol(p + 1, &e, 10);
            int d = find(HATS, 4, e);
            if (d < 0) return 0;
            b->hat = (u8)(1 << d);
            return 1;
        }
    }
    return 0;
}

static void add_bindings(int pl, Action a, const char *list) {
    char buf[512];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *t = strtok(buf, ","); t; t = strtok(NULL, ",")) {
        while (isspace((unsigned char)*t)) t++;
        char *e = t + strlen(t);
        while (e > t && isspace((unsigned char)e[-1])) *--e = 0;
        if (!*t) continue;
        Binding b;
        if (!strncmp(t, "key:", 4) && !sdl) continue;   /* key names need SDL (no window: scripted input only) */
        if (nbinds[pl][a] < MAXB && parse(t, &b)) binds[pl][a][nbinds[pl][a]++] = b;
        else fprintf(stderr, "input: %s: can't use binding '%s'\n", ACT[a].id, t);
    }
}

static void set_bindings(int pl, Action a, const char *list) { nbinds[pl][a] = 0; add_bindings(pl, a, list); }

static void config_path(char *out, size_t n) { snprintf(out, n, "%s/controls.ini", plat_data_dir()); }

static void write_defaults(const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "# Mario Super Sluggers controls: action = bindings, separated by commas.\n"
               "# key:<name> (SDL key names: A, Space, Return, Left Shift, Up ...), mouse:left/right/middle/x1/x2,\n"
               "# pad:<a b x y back guide start ls rs lb rb up down left right lx+ lx- ly+ ly- rx+ rx- ry+ ry- lt rt>\n"
               "#   (Xbox / XInput and other known controllers; a = bottom face button),\n"
               "# joy:b<n> joy:a<n>+ joy:a<n>- joy:h<n>up/down/left/right (any DirectInput device, raw).\n"
               "# A player with no pad: / joy: binding at all gets the automatic controller layout.\n"
               "# The launcher edits this file; delete it to get the defaults back.\n"
               "# Each player: mode = off / pad (button controls) / wiimote (emulated) / real (a real Wii Remote),\n"
               "# device = auto (controllers join as they are used) / any / keyboard / controller1-4 / wiimote1-4, nunchuk = 1 / 0 (emulated remote).\n"
               "version = 3\n");
    for (int pl = 0; pl < NPL; pl++) {
        char dn[16];
        dev_name(pdev[pl], dn, sizeof dn);
        fprintf(f, "\n[Player %d]\nmode = %s\ndevice = %s\nnunchuk = %d\n", pl + 1, MODE_NAMES[pmode[pl]], dn, pnunchuk[pl]);
        const char *group = "";
        for (int a = 0; a < ACT_COUNT; a++) {
            if (strcmp(group, ACT[a].group)) { group = ACT[a].group; fprintf(f, "\n# %s\n", group); }
            char id[64];
            int k = 0;
            for (const char *p = ACT[a].id; *p && k < 63; p++) id[k++] = (char)tolower((unsigned char)*p);
            id[k] = 0;
            fprintf(f, "%s = %s\n", id, DEFAULTS[a] ? DEFAULTS[a] : "");
        }
    }
    fclose(f);
}

static int inited, with_sdl;
/* (re)load the bindings: first at startup, again once the window (and SDL) exists */
void input_init(void) {
    void *window_sdl_lib(void);
    void *lib = window_sdl_lib();
    if (inited && (with_sdl || !lib)) return;
    sdl = lib;
    if (sdl && !sdl_syms()) sdl = NULL;
    inited = 1;
    with_sdl = sdl != NULL;
    char path[600];
    config_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) {
        mkdir(plat_data_dir(), 0755);
        write_defaults(path);
        f = fopen(path, "r");
    }
    for (int pl = 0; pl < NPL; pl++)
        for (int a = 0; a < ACT_COUNT; a++) set_bindings(pl, (Action)a, DEFAULTS[a] ? DEFAULTS[a] : "");
    char line[600];
    int pl = 0, version = 1;   /* lines before any [Player n] section (older files) are player 1's */
    while (f && fgets(line, sizeof line, f)) {
        if (line[0] == '[') {
            int n;
            if (sscanf(line, "[Player %d]", &n) == 1 && n >= 1 && n <= NPL) pl = n - 1;
            continue;
        }
        char *eq = strchr(line, '=');
        if (line[0] == '#' || !eq) continue;
        *eq = 0;
        char *k = line, *e = eq, *v = eq + 1;
        while (isspace((unsigned char)*k)) k++;
        while (e > k && isspace((unsigned char)e[-1])) *--e = 0;
        v[strcspn(v, "\r\n")] = 0;
        while (isspace((unsigned char)*v)) v++;
        if (!strcasecmp(k, "version")) { version = atoi(v); continue; }
        if (!strcasecmp(k, "mode")) {   /* files from before the button controls (version 3): everybody gets those */
            pmode[pl] = !strcasecmp(v, "off") ? MODE_OFF : !strcasecmp(v, "real") ? MODE_REAL : !strcasecmp(v, "wiimote") && version >= 3 ? MODE_WIIMOTE : MODE_PAD;
            continue;
        }
        if (!strcasecmp(k, "device")) { pdev[pl] = dev_parse(v); continue; }
        if (!strcasecmp(k, "nunchuk")) { pnunchuk[pl] = atoi(v) != 0; continue; }
        for (int a = 0; a < ACT_COUNT; a++)
            if (!strcasecmp(k, ACT[a].id)) set_bindings(pl, (Action)a, v);
    }
    if (f) fclose(f);
    for (int p = 0; p < NPL; p++) {   /* no controller input bound: the automatic layout */
        int pads = 0, any = 0, keys = 0;
        for (int a = 0; a < ACT_COUNT; a++)
            for (int k = 0; k < nbinds[p][a] && IN_MODE(a, pmode[p]); k++) { any = 1; pads |= binds[p][a][k].kind >= B_PAD_BUTTON; keys |= binds[p][a][k].kind < B_PAD_BUTTON; }
        unbound[p] = !any;
        haskeys[p] = keys;
        autopad[p] = !pads && BOUND(pmode[p]);
        if (autopad[p]) for (int a = 0; a < ACT_COUNT; a++) if (AUTO_PAD[a] && IN_MODE(a, pmode[p])) add_bindings(p, (Action)a, AUTO_PAD[a]);
    }
    if (sdl) fprintf(stderr, "input: bindings from %s\n", path);
    static int told;
    if (!told++)
        for (int i = 0; i < NPL; i++)
            if (pmode[i] != MODE_OFF) {
                char dn[16];
                dev_name(pdev[i], dn, sizeof dn);
                fprintf(stderr, "input: player %d: %s, %s%s\n", i + 1, MODE_NAMES[pmode[i]], dn, autopad[i] ? ", automatic controller layout" : "");
            }
}

/* ---------------------------------------------------------------- devices */

#define MAXPAD 8
static void *joys[MAXPAD], *gcs[MAXPAD];
static u8 raw_ready[MAXPAD];           /* raw axes seen near the middle (see raw_axis) */
static float value[NPL][ACT_COUNT];   /* written on the window thread, read on the game thread */

static float axis01(short v, int dir) {
    float f = v / 32767.0f * dir;
    const float dead = 0.25f;
    return f <= dead ? 0 : f >= 1 ? 1 : (f - dead) / (1 - dead);
}

/* ---------------------------------------------------------------- motion (RT_MOTION=1, the launcher's "Controller motion")
 *
 * DualShock 4, DualSense, Switch Pro Controller and Joy-Cons, through SDL's sensors: the accelerometer becomes the
 * player's Wii Remote accelerometer, every sample (SDL sends each one as an event: 200 Hz Switch, 250 / 1000 Hz
 * PlayStation), and the gyro moves the pointer. SDL's axes (SDL_sensor.h), the pad held in front of you: x right,
 * y out of the face, z toward you. The remote's (WPAD): x left, y toward its tip, z out of its face. So the pad's
 * far edge is the remote's tip: a Joy-Con held upright like a remote (buttons up, top end forward) is the same.
 * A Joy-Con pair reports the right Joy-Con's sensors as the pad's (SDL_hidapi_switch.c). */
#define MRING 256   /* power of two; a second of 250 Hz samples */
typedef struct { float acc[3], ang[2]; } MSample;
static struct {
    MSample ring[MRING];
    volatile u32 head;   /* samples written (window thread) */
    u32 tail;            /* samples taken (game thread) */
    float ang[2];        /* gyro integrated: turned left, tilted up (radians) */
    float seen[2];       /* ang when the pointer last moved (game thread) */
    u64 gyro_us;
    int id;              /* SDL joystick instance id, -1: none */
    int unswap;          /* a single Joy-Con in SDL's sideways layout: 1 left, 2 right */
} mot[MAXPAD];
static int motion_on;
static int dev_has_pad(int pl, int i);
static int (*SDL_GameControllerHasSensor_)(void *, int);
static int (*SDL_GameControllerSetSensorEnabled_)(void *, int, int);
static int (*SDL_GameControllerGetType_)(void *);
static int (*SDL_JoystickInstanceID_)(void *);
enum { SENSOR_ACCEL = 1, SENSOR_GYRO = 2, EV_CONTROLLERSENSORUPDATE = 0x659 };

/* SDL_ControllerSensorEvent: u32 type, u32 timestamp, s32 which, s32 sensor, float data[3], u64 timestamp_us.
 * Event watches run on the thread that pumps the controllers (the window thread, input_poll / SDL_PollEvent). */
static int motion_watch(void *ud, void *ev) {
    (void)ud;
    const u8 *e = ev;
    u32 type; s32 which, sensor; float d[3]; u64 us;
    memcpy(&type, e, 4);
    if (type != EV_CONTROLLERSENSORUPDATE) return 1;
    memcpy(&which, e + 8, 4); memcpy(&sensor, e + 12, 4); memcpy(d, e + 16, 12); memcpy(&us, e + 32, 8);
    for (int i = 0; i < MAXPAD; i++) {
        if (!gcs[i] || mot[i].id != which) continue;
        float t;   /* undo SDL's sideways single Joy-Con axes (SendSensorUpdate's "mini-gamepad mode" swap) */
        if (mot[i].unswap == 1) { t = d[0]; d[0] = -d[2]; d[2] = t; }
        else if (mot[i].unswap == 2) { t = d[0]; d[0] = d[2]; d[2] = -t; }
        if (sensor == SENSOR_GYRO) {
            float dt = mot[i].gyro_us && us > mot[i].gyro_us ? (float)(us - mot[i].gyro_us) * 1e-6f : 0.004f;
            if (dt > 0.05f) dt = 0.05f;   /* a gap (reconnect): don't jump */
            mot[i].ang[0] += d[1] * dt;   /* yaw, counter-clockwise from above: turning left */
            mot[i].ang[1] += d[0] * dt;   /* pitch about x: far edge up */
            mot[i].gyro_us = us;
        } else if (sensor == SENSOR_ACCEL) {
            u32 h = mot[i].head;
            MSample *m = &mot[i].ring[h & (MRING - 1)];
            const float G = 9.80665f;
            m->acc[0] = -d[0] / G; m->acc[1] = -d[2] / G; m->acc[2] = d[1] / G;
            m->ang[0] = mot[i].ang[0]; m->ang[1] = mot[i].ang[1];
            __atomic_store_n(&mot[i].head, h + 1, __ATOMIC_RELEASE);
        }
        break;
    }
    return 1;
}

static void motion_init(void) {
    static int done;
    for (int i = 0; i < MAXPAD && !done; i++) mot[i].id = -1;
    if (done++ || !sdl) return;
    const char *e = ENV("RT_MOTION");
    int (*SDL_SetHint_)(const char *, const char *) = (int (*)(const char *, const char *))plat_dlsym(sdl, "SDL_SetHint");
    void (*SDL_AddEventWatch_)(int (*)(void *, void *), void *) = (void (*)(int (*)(void *, void *), void *))plat_dlsym(sdl, "SDL_AddEventWatch");
    if (!e || strcmp(e, "1") || !SDL_SetHint_ || !SDL_AddEventWatch_ || !SYM(SDL_GameControllerHasSensor) ||
        !SYM(SDL_GameControllerSetSensorEnabled) || !SYM(SDL_GameControllerGetType) || !SYM(SDL_JoystickInstanceID))
        return;
    /* PlayStation pads on Bluetooth only send motion in their full report mode (SDL's PS4 / PS5 "rumble" hints) */
    SDL_SetHint_("SDL_JOYSTICK_HIDAPI_PS4_RUMBLE", "1");
    SDL_SetHint_("SDL_JOYSTICK_HIDAPI_PS5_RUMBLE", "1");
    SDL_AddEventWatch_(motion_watch, NULL);
    motion_on = 1;
    fprintf(stderr, "input: controller motion on\n");
}

/* a newly opened controller i: turn its sensors on */
static void motion_open(int i) {
    if (!motion_on || !gcs[i] || !joys[i]) return;
    if (!SDL_GameControllerHasSensor_(gcs[i], SENSOR_ACCEL)) return;
    int (*SDL_GetHintBoolean_)(const char *, int) = (int (*)(const char *, int))plat_dlsym(sdl, "SDL_GetHintBoolean");
    int vertical = SDL_GetHintBoolean_ && SDL_GetHintBoolean_("SDL_JOYSTICK_HIDAPI_VERTICAL_JOY_CONS", 0);
    int type = SDL_GameControllerGetType_(gcs[i]);
    mot[i].unswap = vertical ? 0 : type == 11 ? 1 : type == 12 ? 2 : 0;   /* SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT / _RIGHT */
    mot[i].gyro_us = 0;
    mot[i].id = SDL_JoystickInstanceID_(joys[i]);
    SDL_GameControllerSetSensorEnabled_(gcs[i], SENSOR_ACCEL, 1);
    if (SDL_GameControllerHasSensor_(gcs[i], SENSOR_GYRO)) SDL_GameControllerSetSensorEnabled_(gcs[i], SENSOR_GYRO, 1);
    fprintf(stderr, "input: controller %d motion%s\n", i + 1, SDL_GameControllerHasSensor_(gcs[i], SENSOR_GYRO) ? " and gyro" : "");
}

/* player pl's controller motion this retrace (game thread): n accelerometer samples (g, the remote's axes) from
 * everything since the last call, and the pointer's move (-1..1 is the screen); 0: none */
int input_motion(int pl, int n, float acc[][3], float ptr[2]) {
    if (!motion_on || pl < 0 || pl >= NPL || pmode[pl] != MODE_WIIMOTE) return 0;
    for (int i = 0; i < MAXPAD; i++) {
        if (mot[i].id < 0 || !dev_has_pad(pl, i)) continue;
        u32 h = __atomic_load_n(&mot[i].head, __ATOMIC_ACQUIRE), t = mot[i].tail;
        if (!h) continue;   /* nothing yet */
        if (h - t > MRING / 2) t = h - MRING / 2;   /* first call, or behind: the latest half (the rest may be rewritten) */
        u32 k = h - t;
        for (int j = 0; j < n; j++) {
            /* this sample's share of the new ones; the one farthest from 1 g keeps a swing's peaks */
            u32 a = t + k * (u32)j / (u32)n, b = t + k * (u32)(j + 1) / (u32)n;
            if (b <= a) b = a + 1;
            if (b > h) { a = h - 1; b = h; }   /* none new: hold the last */
            float best = -1;
            for (u32 x = a; x < b; x++) {
                const float *v = mot[i].ring[x & (MRING - 1)].acc;
                float dev = fabsf(sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) - 1);
                if (dev > best) { best = dev; for (int c = 0; c < 3; c++) acc[j][c] = v[c] < -5.12f ? -5.12f : v[c] > 5.11f ? 5.11f : v[c]; }
            }
        }
        const float *ang = mot[i].ring[(h - 1) & (MRING - 1)].ang;
        const float RANGE = 0.35f;   /* radians (20 degrees) per half screen */
        ptr[0] = mot[i].tail ? -(ang[0] - mot[i].seen[0]) / RANGE : 0;
        ptr[1] = mot[i].tail ? -(ang[1] - mot[i].seen[1]) / RANGE : 0;
        mot[i].seen[0] = ang[0]; mot[i].seen[1] = ang[1];
        mot[i].tail = h;
        return 1;
    }
    return 0;
}

/* A controller keeps its slot ("Controller 1-4") until it's unplugged. SDL renumbers its device indices when one goes,
 * so a device is recognised by its instance id: without that, one that comes back could be missed. */
static void open_devices(void) {
    static int tick;
    if (tick++ % 60) return;   /* hot-plug: look about once a second */
    static int (*DeviceInstanceID)(int), (*InstanceID)(void *);
    if (!DeviceInstanceID) {
        DeviceInstanceID = (int (*)(int))plat_dlsym(sdl, "SDL_JoystickGetDeviceInstanceID");
        InstanceID = (int (*)(void *))plat_dlsym(sdl, "SDL_JoystickInstanceID");
    }
    for (int i = 0; i < MAXPAD; i++)
        if (joys[i] && !SDL_JoystickGetAttached_(joys[i])) {
            fprintf(stderr, "input: controller %d disconnected\n", i + 1);
            joys[i] = gcs[i] = NULL; mot[i].id = -1; raw_ready[i] = 0;
        }
    int n = SDL_NumJoysticks_();
    for (int d = 0; d < n; d++) {
        int i = d, known = 0;
        if (DeviceInstanceID && InstanceID) {
            int id = DeviceInstanceID(d);
            for (int k = 0; k < MAXPAD; k++) known |= joys[k] && InstanceID(joys[k]) == id;
            for (i = 0; i < MAXPAD && joys[i]; i++) ;
        }
        if (known || i >= MAXPAD || joys[i]) continue;
        if (SDL_IsGameController_(d)) gcs[i] = SDL_GameControllerOpen_(d);
        joys[i] = SDL_JoystickOpen_(d);
        if (joys[i]) fprintf(stderr, "input: controller %d: %s%s\n", i + 1, SDL_JoystickName_(joys[i]), gcs[i] ? "" : " (raw / DirectInput)");
        motion_open(i);
    }
}

/* ---------------------------------------------------------------- controllers SDL has no layout for
 * The automatic layout still works on them, by the usual button orders: 15 or more buttons is the Bluetooth / HID gamepad
 * numbering (A B C X Y Z L R L2 R2 ...), 12 to 14 the DirectInput one (triggers are buttons 6 and 7), fewer XInput's.
 * Sticks are axes 0 1 and 2 3 (or 5 when there are more), the d-pad hat 0. */
static int raw_button(int i, int b) {
    static const signed char HID[11] = {0, 1, 3, 4, 10, 12, 11, 13, 14, 6, 7}, DI[11] = {0, 1, 2, 3, 8, 12, 9, 10, 11, 4, 5},
                             XI[11] = {0, 1, 2, 3, 6, 10, 7, 8, 9, 4, 5};
    int n = SDL_JoystickNumButtons_(joys[i]);
    if (b >= 11) {   /* up down left right */
        static const u8 HAT[4] = {1, 4, 8, 2};
        return SDL_JoystickNumHats_(joys[i]) > 0 && (SDL_JoystickGetHat_(joys[i], 0) & HAT[b - 11]) != 0;
    }
    int r = (n >= 15 ? HID : n >= 12 ? DI : XI)[b];
    return r < n && SDL_JoystickGetButton_(joys[i], r);
}
static float raw_axis(int i, int a, int dir) {
    int n = SDL_JoystickNumButtons_(joys[i]), na = SDL_JoystickNumAxes_(joys[i]);
    if (a >= 4) {
        int r = n >= 15 ? a + 4 : n >= 12 ? a + 2 : -1;
        return r >= 0 && SDL_JoystickGetButton_(joys[i], r) ? 1 : 0;
    }
    int r = a == 3 && na >= 6 ? 5 : a;
    if (r >= na || r >= 8) return 0;
    short v = SDL_JoystickGetAxis_(joys[i], r);
    if (v > -8000 && v < 8000) raw_ready[i] |= (u8)(1 << r);   /* not a stick until it has been seen at rest */
    return raw_ready[i] >> r & 1 ? axis01(v, dir) : 0;
}

static int pad_owner[MAXPAD] = {-1, -1, -1, -1, -1, -1, -1, -1};   /* DEV_AUTO: the player a controller joined as */
/* does player pl's device include controller i / the keyboard and mouse? */
static int dev_has_pad(int pl, int i) {
    int d = pdev[pl];
    return d == DEV_AUTO ? pad_owner[i] == pl : d == DEV_ANY || (d >= DEV_PAD1 && d < DEV_WIIMOTE1 && i == d - DEV_PAD1);
}
static int dev_has_keys(int d) { return d == DEV_AUTO || d == DEV_ANY || d == DEV_KEYBOARD; }

/* controller i's buttons (PAD_BUTTONS) and axes (PAD_AXES, one direction, 0..1), whether SDL knows its layout or not */
static int pad_button(int i, int b) { return gcs[i] ? SDL_GameControllerGetButton_(gcs[i], b) : joys[i] ? raw_button(i, b) : 0; }
static float pad_axis(int i, int a, int dir) {
    return gcs[i] ? axis01(SDL_GameControllerGetAxis_(gcs[i], a), dir) : joys[i] ? raw_axis(i, a, dir) : 0;
}
/* is somebody using controller i? A stick only counts once it has been at rest (a stuck axis is nobody) */
static int pad_in_use(int i) {
    static u8 rest[MAXPAD];
    if (!joys[i]) { rest[i] = 0; return 0; }
    for (int b = 0; b < 15; b++) if (pad_button(i, b)) return 1;
    int moved = 0;
    for (int a = 0; a < 6; a++) {
        float v = pad_axis(i, a, 1), w = a < 4 ? pad_axis(i, a, -1) : 0;
        if (w > v) v = w;
        if (v < 0.1f) rest[i] |= (u8)(1 << a);
        else if (v > 0.6f && rest[i] >> a & 1) moved = 1;
    }
    return moved;
}
static void join_pads(void) {
    void window_osd(const char *text);
    for (int i = 0; i < MAXPAD; i++) {
        int used = pad_in_use(i);
        if (!joys[i]) { pad_owner[i] = -1; continue; }
        if (pad_owner[i] >= 0 || !used) continue;
        int pl = -1, taken = 0;
        for (int p = 0; p < NPL; p++)   /* a controller somebody picked in the launcher is theirs */
            taken |= BOUND(pmode[p]) && pdev[p] != DEV_AUTO && dev_has_pad(p, i);
        if (taken) continue;
        for (int p = NPL - 1; p >= 0; p--) {
            if (!BOUND(pmode[p]) || pdev[p] != DEV_AUTO) continue;
            int has = 0;
            for (int k = 0; k < MAXPAD; k++) has |= joys[k] && pad_owner[k] == p;
            if (!has) pl = p;
        }
        if (net_active()) pl = BOUND(pmode[0]) && pdev[0] == DEV_AUTO ? 0 : -1;   /* only player 1 plays here */
        if (pl < 0) continue;
        pad_owner[i] = pl;
        joined[pl] = 1;
        if (autopad[pl] && pmode[pl] == MODE_WIIMOTE) auto_nunchuk[pl] = 1;
        fprintf(stderr, "input: controller %d plays as player %d\n", i + 1, pl + 1);
        if (pl > 0) { char msg[16]; snprintf(msg, sizeof msg, "Player %d", pl + 1); window_osd(msg); }
    }
}

static float binding_value(const Binding *b, const u8 *keys, u32 mouse, int pl) {
    float v = 0;
    int dev = pdev[pl];
    switch (b->kind) {
    case B_KEY: return dev_has_keys(dev) && keys && keys[b->index] ? 1 : 0;
    case B_MOUSE: return dev_has_keys(dev) && (mouse >> b->index) & 1 ? 1 : 0;   /* SDL: left 1, middle 2, right 4, x1 8, x2 16 */
    case B_PAD_BUTTON:
        for (int i = 0; i < MAXPAD; i++) if (dev_has_pad(pl, i) && pad_button(i, b->index)) return 1;
        return 0;
    case B_PAD_AXIS:
        for (int i = 0; i < MAXPAD; i++)
            if (dev_has_pad(pl, i)) { float f = pad_axis(i, b->index, b->dir); if (f > v) v = f; }
        return v;
    case B_JOY_BUTTON:
        for (int i = 0; i < MAXPAD; i++)
            if (dev_has_pad(dev, i) && joys[i] && !gcs[i] && b->index < SDL_JoystickNumButtons_(joys[i]) && SDL_JoystickGetButton_(joys[i], b->index)) return 1;
        return 0;
    case B_JOY_AXIS:
        for (int i = 0; i < MAXPAD; i++)
            if (dev_has_pad(dev, i) && joys[i] && !gcs[i] && b->index < SDL_JoystickNumAxes_(joys[i])) { float f = axis01(SDL_JoystickGetAxis_(joys[i], b->index), b->dir); if (f > v) v = f; }
        return v;
    case B_JOY_HAT:
        for (int i = 0; i < MAXPAD; i++)
            if (dev_has_pad(dev, i) && joys[i] && !gcs[i] && b->index < SDL_JoystickNumHats_(joys[i]) && (SDL_JoystickGetHat_(joys[i], b->index) & b->hat)) return 1;
        return 0;
    }
    return 0;
}

/* the game's rumble (each player's Wii Remote motor) on that player's controllers; RT_RUMBLE=0 turns it off.
 * Real Wii Remotes (mode 3) rumble themselves (wiimote_hid.c). */
static void rumble(void) {
    static int was[NPL], tick;
    const char *e = ENV("RT_RUMBLE");
    tick++;
    for (int pl = 0; pl < NPL; pl++) {
        if (!BOUND(pmode[pl])) continue;
        int ch = wpad_channel_of(pl);
        if (ch < 0) continue;   /* netplay: only player 1 plays here */
        int on = g_motor[ch] && !(e && !strcmp(e, "0"));
        if (!on && !was[pl]) continue;
        if (on && was[pl] && tick % 4) continue;   /* renew about every 4 polls; each call lasts 150 ms */
        for (int i = 0; i < MAXPAD; i++) {
            if (!dev_has_pad(pl, i)) continue;
            if (gcs[i] && SDL_GameControllerRumble_) SDL_GameControllerRumble_(gcs[i], on ? 0x6000 : 0, on ? 0xC000 : 0, on ? 150 : 0);
            else if (joys[i] && SDL_JoystickRumble_) SDL_JoystickRumble_(joys[i], on ? 0x6000 : 0, on ? 0xC000 : 0, on ? 150 : 0);
        }
        was[pl] = on;
    }
}

/* ---------------------------------------------------------------- which kind of device: for the icons on the screen */

static volatile int last_style = -1;
static int pad_style(int i) {
    static int (*type)(void *);
    if (!type) type = (int (*)(void *))plat_dlsym(sdl, "SDL_GameControllerGetType");
    int t = gcs[i] && type ? type(gcs[i]) : 0;
    return t == 3 || t == 4 || t == 7 ? GS_PLAYSTATION : t == 5 || (t >= 11 && t <= 13) ? GS_NINTENDO : GS_XBOX;   /* SDL_GameControllerType */
}
static void note_style(const u8 *keys, u32 mouse) {   /* what player 1 used last */
    for (int i = 0; i < MAXPAD; i++) if (joys[i] && dev_has_pad(0, i) && pad_in_use(i)) { last_style = pad_style(i); return; }
    if (haskeys[0] && dev_has_keys(pdev[0])) {
        if (mouse & 7) { last_style = GS_KEYBOARD; return; }
        for (int k = 4; keys && k < 232; k++) if (keys[k]) { last_style = GS_KEYBOARD; return; }
    }
    if (last_style < 0) for (int i = 0; i < MAXPAD; i++) if (joys[i]) { last_style = pad_style(i); return; }
}
int input_glyph_style(void) {
    const char *f = ENV("RT_GLYPHS");
    if (f) return !strcmp(f, "keyboard") ? GS_KEYBOARD : !strcmp(f, "ps") ? GS_PLAYSTATION : !strcmp(f, "nintendo") ? GS_NINTENDO : GS_XBOX;
    return last_style < 0 ? GS_XBOX : last_style;
}
static int binding_name(const Binding *b, char *out, int n) {
    switch (b->kind) {
    case B_KEY: { const char *k = SDL_GetScancodeName_ ? SDL_GetScancodeName_(b->index) : NULL; return k && *k ? snprintf(out, n, "key:%s", k) : 0; }
    case B_MOUSE: return snprintf(out, n, "mouse:%s", MOUSE[b->index]);
    case B_PAD_BUTTON: return snprintf(out, n, "pad:%s", PAD_BUTTONS[b->index]);
    case B_PAD_AXIS: return snprintf(out, n, "pad:%s%s", PAD_AXES[b->index], b->index >= 4 ? "" : b->dir > 0 ? "+" : "-");
    case B_JOY_BUTTON: return snprintf(out, n, "joy:b%d", b->index);
    case B_JOY_AXIS: return snprintf(out, n, "joy:a%d%c", b->index, b->dir > 0 ? '+' : '-');
    case B_JOY_HAT: for (int d = 0; d < 4; d++) if (b->hat == 1 << d) return snprintf(out, n, "joy:h%d%s", b->index, HATS[d]);
    }
    return 0;
}
int input_binding_for(int pl, Action a, int style, char *out, int n) {
    if (pl < 0 || pl >= NPL) pl = 0;
    for (int pass = 0; pass < 2; pass++)   /* the kind of device in use first, else whatever is bound */
        for (int k = 0; k < nbinds[pl][a]; k++) {
            const Binding *b = &binds[pl][a][k];
            if ((b->kind >= B_PAD_BUTTON) != (pass ? style == GS_KEYBOARD : style != GS_KEYBOARD)) continue;
            if (binding_name(b, out, n) > 0) return 1;
        }
    return 0;
}

void input_poll(void) {
    input_init();
    if (!sdl) return;
    motion_init();
    open_devices();
    SDL_GameControllerUpdate_();
    SDL_JoystickUpdate_();
    const u8 *keys = SDL_GetKeyboardState_(NULL);
    int mx = 0, my = 0;
    static int lmx = -1, lmy = -1;
    u32 mouse = SDL_GetMouseState_(&mx, &my);
    int mouse_moved = lmx >= 0 && (mx != lmx || my != lmy);
    lmx = mx; lmy = my;
    rumble();
    join_pads();
    note_style(keys, mouse);
    for (int pl = 0; pl < NPL; pl++) {
        int on = BOUND(pmode[pl]), used = 0, nav = 0;
        for (int a = 0; a < ACT_COUNT; a++) {
            float v = 0;
            if (on && IN_MODE(a, pmode[pl])) for (int k = 0; k < nbinds[pl][a]; k++) {
                float f = binding_value(&binds[pl][a][k], keys, mouse, pl);
                if (f > v) v = f;
                if (f > 0.5f && binds[pl][a][k].kind >= B_PAD_BUTTON) {
                    used = 1;
                    nav |= (a >= ACT_MOVE_UP && a <= ACT_MOVE_RIGHT) || (a >= ACT_WM_UP && a <= ACT_WM_RIGHT) || (a >= ACT_NC_UP && a <= ACT_NC_RIGHT);
                }
            }
            value[pl][a] = v;
        }
        if (!on) continue;
        /* the Nunchuk of the automatic layout: from the start for a player with no bindings, otherwise once the
         * controller is used (their keyboard may be set up for the sideways remote) */
        if (unbound[pl]) for (int i = 0; i < MAXPAD; i++) used |= joys[i] && (dev_has_pad(pl, i) || (pl == 0 && pdev[pl] == DEV_AUTO));
        if (used && autopad[pl] && pmode[pl] == MODE_WIIMOTE) auto_nunchuk[pl] = 1;
        /* the pointer goes away while the controller moves the menu's selection, and comes back when it's used */
#define V(a) value[pl][ACT_##a]
        if ((mouse_moved && input_player_mouse(pl)) || V(WM_POINT_UP) > 0 || V(WM_POINT_DOWN) > 0 || V(WM_POINT_LEFT) > 0 || V(WM_POINT_RIGHT) > 0 ||
            V(PT_UP) > 0 || V(PT_DOWN) > 0 || V(PT_LEFT) > 0 || V(PT_RIGHT) > 0) ptr_hidden[pl] = 0;
        else if (nav) ptr_hidden[pl] = 1;
#undef V
    }
}

/* `mss --watch-pads`, for the launcher: the connected controllers and what is pressed on them, a line for each change:
 * "pad <slot> <name>", "gone <slot>", "down <slot> <binding>", "up <slot> <binding>" (tab-separated; "." once a second,
 * so a launcher that is gone is noticed: the write fails) */
int input_watch_main(void) {
    sdl = plat_dlopen(PLAT_SDL2_LIB);
    if (!sdl || !sdl_syms()) return 2;
    int (*SDL_Init_)(u32) = (int (*)(u32))plat_dlsym(sdl, "SDL_Init");
    int (*SDL_SetHint_)(const char *, const char *) = (int (*)(const char *, const char *))plat_dlsym(sdl, "SDL_SetHint");
    void (*SDL_Delay_)(u32) = (void (*)(u32))plat_dlsym(sdl, "SDL_Delay");
    if (!SDL_Init_ || !SDL_SetHint_ || !SDL_Delay_) return 2;
    SDL_SetHint_("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
    if (SDL_Init_(0x200 | 0x2000) != 0) return 2;   /* JOYSTICK | GAMECONTROLLER */
    static u32 was[MAXPAD];
    static int here[MAXPAD];
    for (int t = 0;; t++) {
        SDL_GameControllerUpdate_();
        SDL_JoystickUpdate_();
        open_devices();
        for (int i = 0; i < MAXPAD; i++) {
            if (!joys[i]) { if (here[i]) printf("gone\t%d\n", i + 1); here[i] = 0; was[i] = 0; continue; }
            if (!here[i]) { const char *n = SDL_JoystickName_(joys[i]); printf("pad\t%d\t%s\n", i + 1, n && *n ? n : "Controller"); here[i] = 1; }
            u32 now = 0;
            for (int b = 0; b < 15; b++) now |= (u32)(pad_button(i, b) != 0) << b;
            for (int a = 0; a < 6; a++) {
                now |= (u32)(pad_axis(i, a, 1) > 0.5f) << (15 + 2 * a);
                if (a < 4) now |= (u32)(pad_axis(i, a, -1) > 0.5f) << (16 + 2 * a);
            }
            for (int k = 0; k < 27; k++) {
                if (!((now ^ was[i]) >> k & 1)) continue;
                printf("%s\t%d\tpad:%s%s\n", now >> k & 1 ? "down" : "up", i + 1, k < 15 ? PAD_BUTTONS[k] : PAD_AXES[(k - 15) / 2],
                       k < 15 || k >= 23 ? "" : (k - 15) & 1 ? "-" : "+");
            }
            was[i] = now;
        }
        if (t % 100 == 0) printf(".\n");
        if (fflush(stdout) || ferror(stdout)) return 0;
        SDL_Delay_(10);
    }
}

/* RT_ACTIONS="from-to:id,id;...": scripted actions by presented frame, for tests without a window */
static float scripted(Action a) {
    const char *s = ENV("RT_ACTIONS");
    if (!s) return 0;
    u64 now = g_gpu.frames;
    while (*s) {
        unsigned long lo = strtoul(s, (char **)&s, 10), hi = lo;
        if (*s == '-') hi = strtoul(s + 1, (char **)&s, 10);
        if (*s == ':') s++;
        size_t len = strcspn(s, ";");
        if (now >= lo && now <= hi) {
            const char *id = ACT[a].id;
            size_t il = strlen(id);
            for (const char *p = s; p < s + len; ) {
                size_t tl = strcspn(p, ",;");
                if (tl > s + len - p) tl = (size_t)(s + len - p);
                if (tl == il && !strncasecmp(p, id, il)) return 1;
                p += tl + (p[tl] == ',');
                if (!tl) break;
            }
        }
        s += len;
        if (*s == ';') s++;
    }
    return 0;
}

float input_value_p(int pl, Action a) {
    if (pl < 0 || pl >= NPL) return 0;
    float v = value[pl][a], s = pl == 0 ? scripted(a) : 0;
    return s > v ? s : v;
}
int input_pressed_p(int pl, Action a) { return input_value_p(pl, a) > 0.5f; }
float input_value(Action a) { return input_value_p(0, a); }
int input_pressed(Action a) { return input_value(a) > 0.5f; }

/* `mss --list-pads`: the controllers SDL sees, in the order "Controller 1-4" refer to */
int input_list_pads_main(void) {
    sdl = plat_dlopen(PLAT_SDL2_LIB);
    if (!sdl || !sdl_syms()) return 2;
    int (*SDL_Init_)(u32) = (int (*)(u32))plat_dlsym(sdl, "SDL_Init");
    if (!SDL_Init_ || SDL_Init_(0x200 | 0x2000) != 0) return 2;
    int n = SDL_NumJoysticks_();
    for (int i = 0; i < n && i < MAXPAD; i++) {
        void *j = SDL_JoystickOpen_(i);
        printf("%d\t%s\n", i + 1, j && SDL_JoystickName_(j) ? SDL_JoystickName_(j) : "?");
    }
    return 0;
}

/* ---------------------------------------------------------------- for the launcher */

/* `mss --list-actions`: id, group, label, default bindings and automatic controller layout, tab-separated, one action per line */
int input_list_main(void) {
    for (int a = 0; a < ACT_COUNT; a++) {
        char id[64];
        int k = 0;
        for (const char *p = ACT[a].id; *p && k < 63; p++) id[k++] = (char)tolower((unsigned char)*p);
        id[k] = 0;
        printf("%s\t%s\t%s\t%s\t%s\n", id, ACT[a].group, ACT[a].label, DEFAULTS[a] ? DEFAULTS[a] : "", AUTO_PAD[a] ? AUTO_PAD[a] : "");
    }
    return 0;
}

/* ---------------------------------------------------------------- capture (for the launcher) */

/* the first controller input that changes from its resting state, printed as a binding; 1 on timeout */
int input_capture_main(void) {
    sdl = plat_dlopen(PLAT_SDL2_LIB);
    if (!sdl || !sdl_syms()) { fprintf(stderr, "capture: SDL2 not found\n"); return 2; }
    int (*SDL_Init_)(u32) = (int (*)(u32))plat_dlsym(sdl, "SDL_Init");
    int (*SDL_SetHint_)(const char *, const char *) = (int (*)(const char *, const char *))plat_dlsym(sdl, "SDL_SetHint");
    void (*SDL_Delay_)(u32) = (void (*)(u32))plat_dlsym(sdl, "SDL_Delay");
    if (!SDL_Init_ || !SDL_SetHint_ || !SDL_Delay_) return 2;
    SDL_SetHint_("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
    if (SDL_Init_(0x200 | 0x2000) != 0) return 2;   /* JOYSTICK | GAMECONTROLLER */
    short rest_axis[MAXPAD][16] = {{0}};
    int opened = 0;
    for (int t = 0; t < 30 * 100; t++) {   /* 30 s */
        SDL_GameControllerUpdate_();
        SDL_JoystickUpdate_();
        int n = SDL_NumJoysticks_();
        for (int i = 0; i < n && i < MAXPAD; i++)
            if (!joys[i]) {
                if (SDL_IsGameController_(i)) gcs[i] = SDL_GameControllerOpen_(i);
                joys[i] = SDL_JoystickOpen_(i);
                if (joys[i]) for (int a = 0; a < SDL_JoystickNumAxes_(joys[i]) && a < 16; a++) rest_axis[i][a] = SDL_JoystickGetAxis_(joys[i], a);
                opened = 1;
                t = t < 20 ? t : 0;   /* let a new device settle */
            }
        if (t < 20) { SDL_Delay_(10); continue; }
        for (int i = 0; i < MAXPAD; i++) {
            if (gcs[i]) {
                for (int b = 0; b < 15; b++)
                    if (SDL_GameControllerGetButton_(gcs[i], b)) { printf("pad:%s\n", PAD_BUTTONS[b]); return 0; }
                for (int a = 0; a < 6; a++) {
                    short v = SDL_GameControllerGetAxis_(gcs[i], a);
                    if (v > 20000) { printf("pad:%s%s\n", PAD_AXES[a], a < 4 ? "+" : ""); return 0; }
                    if (v < -20000 && a < 4) { printf("pad:%s-\n", PAD_AXES[a]); return 0; }
                }
            } else if (joys[i]) {
                for (int b = 0; b < SDL_JoystickNumButtons_(joys[i]); b++)
                    if (SDL_JoystickGetButton_(joys[i], b)) { printf("joy:b%d\n", b); return 0; }
                for (int h = 0; h < SDL_JoystickNumHats_(joys[i]); h++) {
                    u8 v = SDL_JoystickGetHat_(joys[i], h);
                    for (int d = 0; d < 4; d++) if (v & (1 << d)) { printf("joy:h%d%s\n", h, HATS[d]); return 0; }
                }
                for (int a = 0; a < SDL_JoystickNumAxes_(joys[i]) && a < 16; a++) {
                    int d = SDL_JoystickGetAxis_(joys[i], a) - rest_axis[i][a];
                    if (d > 20000 || d < -20000) { printf("joy:a%d%c\n", a, d > 0 ? '+' : '-'); return 0; }
                }
            }
        }
        SDL_Delay_(10);
    }
    (void)opened;
    return 1;
}
