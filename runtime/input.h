/* Input bindings: every game action is bound to any number of host inputs (keys, mouse buttons,
 * controller buttons / sticks / triggers / hats). Controllers are read through SDL: XInput pads and
 * other known pads by name (pad:a, pad:lx+ ...), any DirectInput device raw (joy:b3, joy:a1-, joy:h0up).
 *
 * Bindings live in %APPDATA%\mss-recomp\controls.ini (Linux: ~/.local/share/mss-recomp/controls.ini),
 * one line per action: `bat_swing = pad:a, key:Space`. The file is written with the defaults on first
 * run; the launcher edits it. wpad.c turns them into each player's Wii Remote. */
#pragma once

#define ACTIONS(X)                                                                                  \
    /* id                label                        group */                                     \
    /* button controls (MODE_PAD, the default): what the buttons do in each part of the game; controls.c turns them into \
     * the game's own buttons-only style */ \
    X(MENU_OK,        "OK", "Menus") \
    X(MENU_BACK,      "Back", "Menus") \
    X(MENU_STAR,      "Star player (character select)", "Menus") \
    X(MENU_ABILITY,   "Special ability (character select)", "Menus") \
    X(MENU_PAUSE,     "Pause", "Menus") \
    X(MENU_MINUS,     "Minus", "Menus") \
    X(MENU_HOME,      "HOME menu", "Menus") \
    X(MOVE_UP,        "Move up / 2nd base", "Moving and aiming") \
    X(MOVE_DOWN,      "Move down / home plate", "Moving and aiming") \
    X(MOVE_LEFT,      "Move left / 3rd base", "Moving and aiming") \
    X(MOVE_RIGHT,     "Move right / 1st base", "Moving and aiming") \
    X(BAT_SWING,      "Swing (hold to charge)", "Batting") \
    X(BAT_BUNT,       "Bunt (hold)", "Batting") \
    X(BAT_STAR,       "Star swing (hold, then swing)", "Batting") \
    X(BAT_CENTER,     "Back to the middle of the box", "Batting") \
    X(BAT_STEAL,      "Steal (aim at a base)", "Batting") \
    X(PITCH_THROW,    "Pitch (hold to charge)", "Pitching") \
    X(PITCH_STAR,     "Star pitch (hold, then pitch)", "Pitching") \
    X(PITCH_CENTER,   "Back to the middle of the mound", "Pitching") \
    X(PITCH_PICKOFF,  "Pick off a runner (aim at a base)", "Pitching") \
    X(FIELD_THROW,    "Throw, jump, dive", "Fielding") \
    X(FIELD_DASH,     "Dash (hold or tap)", "Fielding") \
    X(FIELD_SWAP,     "Switch fielder", "Fielding") \
    X(FIELD_ATTACK,   "Attack", "Fielding") \
    X(RUN_ADVANCE,    "Advance", "Running") \
    X(RUN_RETURN,     "Go back", "Running") \
    X(RUN_DASH,       "Dash (hold or tap)", "Running") \
    X(EX_2,           "Prompt button 1", "Minigames and close plays") \
    X(EX_1,           "Prompt button 2", "Minigames and close plays") \
    X(EX_A,           "Prompt button 3", "Minigames and close plays") \
    X(EX_B,           "Prompt button 4", "Minigames and close plays") \
    X(PT_UP,          "Pointer up", "Pointer") \
    X(PT_DOWN,        "Pointer down", "Pointer") \
    X(PT_LEFT,        "Pointer left", "Pointer") \
    X(PT_RIGHT,       "Pointer right", "Pointer") \
    /* the Wii Remote and Nunchuk themselves, as in an emulator; the group is the launcher's category */ \
    X(WM_A,            "A", "Wiimote Buttons") \
    X(WM_B,            "B", "Wiimote Buttons") \
    X(WM_1,            "1", "Wiimote Buttons") \
    X(WM_2,            "2", "Wiimote Buttons") \
    X(WM_PLUS,         "Plus (+)", "Wiimote Buttons") \
    X(WM_MINUS,        "Minus (-)", "Wiimote Buttons") \
    X(WM_HOME,         "HOME", "Wiimote Buttons") \
    X(WM_UP,           "D-pad up", "Wiimote Buttons") \
    X(WM_DOWN,         "D-pad down", "Wiimote Buttons") \
    X(WM_LEFT,         "D-pad left", "Wiimote Buttons") \
    X(WM_RIGHT,        "D-pad right", "Wiimote Buttons") \
    X(WM_ROTATE,       "Sideways D-Pad Toggle", "Wiimote Buttons") \
    X(NC_C,            "Nunchuk C", "Nunchuk") \
    X(NC_Z,            "Nunchuk Z", "Nunchuk") \
    X(NC_UP,           "Nunchuk stick up", "Nunchuk") \
    X(NC_DOWN,         "Nunchuk stick down", "Nunchuk") \
    X(NC_LEFT,         "Nunchuk stick left", "Nunchuk") \
    X(NC_RIGHT,        "Nunchuk stick right", "Nunchuk") \
    X(WM_POINT_UP,     "Pointer up", "Pointer") \
    X(WM_POINT_DOWN,   "Pointer down", "Pointer") \
    X(WM_POINT_LEFT,   "Pointer left", "Pointer") \
    X(WM_POINT_RIGHT,  "Pointer right", "Pointer") \
    X(WM_SWING,        "Swing", "Motion") \
    X(WM_SHAKE,        "Shake", "Motion") \
    X(WM_PITCH_UP,     "Pitch Up", "Motion") \
    X(WM_THROW,        "Pitch Down", "Motion") \
    X(WM_CHARGE,       "Wind up (hold) and release", "Motion") \
    X(WM_TILT_LEFT,    "Tilt left", "Motion") \
    X(WM_TILT_RIGHT,   "Tilt right", "Motion") \
    X(WM_TILT_UP,      "Tilt Up", "Motion") \
    X(WM_TILT_DOWN,    "Tilt Down", "Motion")

typedef enum {
#define X(id, label, group) ACT_##id,
    ACTIONS(X)
#undef X
    ACT_COUNT
} Action;

void input_init(void);              /* load bindings (writing the defaults file if there is none) */
void input_poll(void);              /* read every device (window / GPU thread, with the window's events) */
float input_value(Action a);        /* 0..1: strongest of the action's bindings (sticks and triggers are analog) */
int input_pressed(Action a);        /* held (value > 0.5) */
const char *input_action_id(Action a);
int input_capture_main(void);       /* `mss --capture-pad`: print the next controller input as a binding */

/* players 1-4 (index 0-3): each has a control mode, a device and their own bindings ([Player n] in
 * controls.ini). In netplay every machine uses its player 1 settings for its own remote. */
#define ACT_IS_PAD(a) ((a) < ACT_WM_A)   /* an action of the button controls (the others: the emulated remote's) */
enum { MODE_OFF, MODE_PAD, MODE_WIIMOTE, MODE_REAL };   /* button controls (controls.c), an emulated Wii Remote, a real one */
int input_player_mode(int pl);
int input_player_nunchuk(int pl);    /* emulated remote: a Nunchuk is plugged in */
int input_player_present(int pl);    /* the remote is on (an automatic player 2-4 comes in with their controller) */
int input_player_auto(int pl);       /* no controller input bound: the automatic layout (input.c, AUTO_PAD) is used */
int input_pointer_hidden(int pl);    /* automatic layout: moving in menus with the stick / d-pad puts the pointer away */
int input_player_wiimote(int pl);    /* real remote: which paired Wii Remote (0-3) */
int input_player_mouse(int pl);      /* the keyboard and mouse belong to this player */
float input_value_p(int pl, Action a);
int input_pressed_p(int pl, Action a);
/* the button icons on the screen (glyphs.c, prompts.c): the kind of device last used, and an action's input on it */
enum { GS_KEYBOARD, GS_XBOX, GS_PLAYSTATION, GS_NINTENDO };
int input_glyph_style(void);
int input_binding_for(int pl, Action a, int style, char *out, int n);   /* "pad:a", "key:Space" ...; 0: none */
int input_watch_main(void);         /* `mss --watch-pads`: controllers and presses as they happen, for the launcher */
int input_list_pads_main(void);      /* `mss --list-pads`: the connected controllers, in order */
int input_motion(int pl, int n, float acc[][3], float ptr[2]);   /* controller motion (RT_MOTION=1): n samples, pointer move */
