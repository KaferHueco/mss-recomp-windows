/* Button icons: drawn here, as signed distance functions, so they are smooth at any size and need no pictures or fonts.
 * An input ("pad:a", "pad:lt", "key:Space" ...) becomes a button of the kind of controller in use; draw_pad draws a
 * plain gamepad with some of its buttons lit. Used for
 *   - the game's button font (glyphs_build): the 128x128 texture its texts take the Wii Remote's icons from. For players
 *     with button controls the renderer loads a 4x copy with each icon redrawn as the input that does the same;
 *   - the prompts (prompts.c).
 * RT_GLYPHS=off keeps the game's own icons; RT_GLYPHS=keyboard|xbox|ps|nintendo fixes the kind of controller. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime.h"
#include "gpu.h"
#include "input.h"
#include "glyphs.h"

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
Canvas canvas_new(int w, int h) { Canvas c = {calloc((size_t)w * h * 4, sizeof(float)), w, h}; return c; }
unsigned char *canvas_bytes(Canvas *c, int premultiplied) {   /* RGBA8; frees the canvas */
    u8 *out = c->px ? malloc((size_t)c->w * c->h * 4) : NULL;
    if (out) for (int i = 0; i < c->w * c->h; i++) {
        float *p = c->px + 4 * i, a = p[3];
        for (int q = 0; q < 3; q++) out[4 * i + q] = (u8)lrintf(clamp01(premultiplied ? p[q] : a > 0 ? p[q] / a : 0) * 255);
        out[4 * i + 3] = (u8)lrintf(clamp01(a) * 255);
    }
    free(c->px);
    c->px = NULL;
    return out;
}
static void blend(Canvas *c, int x, int y, Rgb g, float a) {
    if (x < 0 || y < 0 || x >= c->w || y >= c->h || a <= 0) return;
    float *d = c->px + 4 * (y * c->w + x);
    d[0] = g.r * a + d[0] * (1 - a); d[1] = g.g * a + d[1] * (1 - a); d[2] = g.b * a + d[2] * (1 - a);
    d[3] = a + d[3] * (1 - a);
}

typedef float (*Sdf)(float x, float y, const float *p);
static float sd_circle(float x, float y, const float *p) { return hypotf(x - p[0], y - p[1]) - p[2]; }
static float sd_ring(float x, float y, const float *p) { return fabsf(hypotf(x - p[0], y - p[1]) - p[2]) - p[3]; }
static float sd_rbox(float x, float y, const float *p) {   /* cx cy hw hh radius */
    float qx = fabsf(x - p[0]) - p[2] + p[4], qy = fabsf(y - p[1]) - p[3] + p[4];
    return hypotf(qx > 0 ? qx : 0, qy > 0 ? qy : 0) + fminf(fmaxf(qx, qy), 0) - p[4];
}
static float sd_capsule(float x, float y, const float *p) {   /* ax ay bx by r */
    float px = x - p[0], py = y - p[1], bx = p[2] - p[0], by = p[3] - p[1], t = clamp01((px * bx + py * by) / (bx * bx + by * by + 1e-6f));
    return hypotf(px - bx * t, py - by * t) - p[4];
}
static float sd_tri(float x, float y, const float *p) {
    float d = -1e9f, s = (p[2] - p[0]) * (p[5] - p[1]) - (p[3] - p[1]) * (p[4] - p[0]) > 0 ? 1 : -1;
    for (int i = 0; i < 3; i++) {
        float ax = p[2 * i], ay = p[2 * i + 1], ex = p[2 * ((i + 1) % 3)] - ax, ey = p[2 * ((i + 1) % 3) + 1] - ay;
        float e = s * ((x - ax) * ey - (y - ay) * ex) / (hypotf(ex, ey) + 1e-6f);
        if (e > d) d = e;
    }
    return d;
}
static float sd_plus(float x, float y, const float *p) {   /* cx cy arm half-width radius */
    float a[5] = {p[0], p[1], p[2], p[3], p[4]}, b[5] = {p[0], p[1], p[3], p[2], p[4]};
    return fminf(sd_rbox(x, y, a), sd_rbox(x, y, b));
}
static float sd_body(float x, float y, const float *p) {   /* a gamepad's outline: cx cy unit */
    float u = p[2], X = fabsf(x - p[0]), Y = y - p[1];
    float box[5] = {0, -0.04f * u, 0.41f * u, 0.19f * u, 0.16f * u}, grip[5] = {0.33f * u, 0, 0.40f * u, 0.21f * u, 0.095f * u};
    float a = sd_rbox(X, Y, box), b = sd_capsule(X, Y, grip), k = 0.05f * u, h = clamp01(0.5f + 0.5f * (b - a) / k);
    return b * (1 - h) + a * h - k * h * (1 - h);   /* a smooth union */
}
static void shape(Canvas *c, Sdf f, const float *p, float cx, float cy, float reach, Rgb g, float alpha) {
    for (int y = (int)(cy - reach - 2); y <= (int)(cy + reach + 2); y++)
        for (int x = (int)(cx - reach - 2); x <= (int)(cx + reach + 2); x++)
            blend(c, x, y, g, alpha * clamp01(0.5f - f(x + 0.5f, y + 0.5f, p)));
}

/* ---------------------------------------------------------------- text: capitals and digits as strokes on a 4 x 6 grid */

static const char *STROKES(char ch) {
    static const char *AZ[26] = {
        "062046 1434", "0600 003041423303 3344453606", "41301001051636 45", "0600 002041452606", "40000646 0333", "400006 0333",
        "4130100105163645 432343", "0006 4046 0343", "2026", "4045361605", "0006 4003 0346", "000646", "0600234046", "06004640",
        "103041453616050110", "06003041423303", "103041453616050110 3446", "06003041423303 2346", "413010010213334445361605", "0040 2026",
        "000516364540", "002640", "0016233640", "0046 4006", "002340 2326", "00400646"};
    static const char *DIG[10] = {"103041453616050110", "112026", "01103041420646", "0110304142331333 3344453616 05", "36300444",
        "400003334445361605", "301001051636454433 1303", "004016", "10304142331302011 0 13334445361605041 3", "054516"};
    if (ch >= 'A' && ch <= 'Z') return ch == 'C' ? "4130100105163645" : AZ[ch - 'A'];
    if (ch == '3') return "01103041423313 33444536160 5";
    if (ch == '8') return "1030414233130201 0110 1333444536160504 0413";
    if (ch == '9') return "0516364541301001021343";
    if (ch >= '0' && ch <= '9') return DIG[ch - '0'];
    return ch == '+' ? "2125 0343" : ch == '-' ? "0343" : ch == '!' ? "2023 2626" : ch == '/' ? "4006" : ch == '.' ? "2626" : "";
}
static float advance(char ch) { return ch == ' ' ? 3 : ch == 'I' || ch == '1' || ch == '!' || ch == '.' ? 3.6f : 5.7f; }
float text_width(const char *s, float h) {
    float w = 0;
    for (; *s; s++) w += advance(*s);
    return (w - 1.7f) * h / 6;
}
/* height h (capitals), centred on cx, cy, narrowed to fit maxw */
void draw_text(Canvas *c, float cx, float cy, float maxw, float h, const char *s, Rgb g) {
    float w = text_width(s, h), sx = h / 6 * (w > maxw && w > 0 ? maxw / w : 1), sy = h / 6, r = h * 0.085f;
    if (w > maxw) { w = maxw; if (r > sx * 0.62f) r = sx * 0.62f; }
    if (r < 0.55f) r = 0.55f;
    float x0 = cx - w / 2, y0 = cy - h / 2;
    for (; *s; s++) {
        int narrow = *s == 'I' || *s == '1' || *s == '!' || *s == '.';
        float ox = x0 - (narrow ? sx : 0);
        int have = 0;
        float ax = 0, ay = 0;
        for (const char *p = STROKES(*s); *p; ) {
            if (*p == ' ' || !p[1] || p[1] == ' ') { have = 0; p++; continue; }
            float bx = ox + (p[0] - '0') * sx, by = y0 + (p[1] - '0') * sy;
            if (have || p[2] == ' ' || !p[2]) {
                float q[5] = {have ? ax : bx, have ? ay : by, bx, by, r};
                shape(c, sd_capsule, q, (q[0] + bx) / 2, (q[1] + by) / 2, hypotf(q[0] - bx, q[1] - by) / 2 + r, g, 1);
            }
            ax = bx; ay = by; have = 1;
            p += 2;
        }
        x0 += advance(*s) * sx;
    }
}

/* ---------------------------------------------------------------- buttons */

static const Rgb WHITE = {1, 1, 1}, INK = {0.09f, 0.11f, 0.14f}, DARK = {0.20f, 0.23f, 0.28f}, RIM = {0.05f, 0.06f, 0.08f};
static const float DX[4] = {0, 0, -1, 1}, DY[4] = {-1, 1, 0, 0};   /* up down left right */
static int dir_of(const char *s) { return !strcmp(s, "up") ? 0 : !strcmp(s, "down") ? 1 : !strcmp(s, "left") ? 2 : !strcmp(s, "right") ? 3 : -1; }

static void disc(Canvas *c, float cx, float cy, float r, Rgb g) {   /* a button: dark rim, coloured face */
    float o[3] = {cx, cy, r}, f[3] = {cx, cy, r * 0.88f};
    shape(c, sd_circle, o, cx, cy, r, RIM, 1);
    shape(c, sd_circle, f, cx, cy, r, g, 1);
}
static void pill(Canvas *c, float cx, float cy, float hw, float hh, float rad, Rgb g) {
    float e = hh * 0.13f, o[5] = {cx, cy, hw, hh, rad}, f[5] = {cx, cy, hw - e, hh - e, rad > e ? rad - e : 0};
    shape(c, sd_rbox, o, cx, cy, fmaxf(hw, hh), RIM, 1);
    shape(c, sd_rbox, f, cx, cy, fmaxf(hw, hh), g, 1);
}
static void arrow(Canvas *c, float cx, float cy, float s, int d, Rgb g) {
    float fx = DX[d], fy = DY[d], nx = -fy, ny = fx;
    float p[6] = {cx + fx * s, cy + fy * s, cx - fx * s * 0.5f + nx * s, cy - fy * s * 0.5f + ny * s, cx - fx * s * 0.5f - nx * s, cy - fy * s * 0.5f - ny * s};
    shape(c, sd_tri, p, cx, cy, s * 1.3f, g, 1);
}
static Rgb face_colour(int i, int style) {   /* a b x y, by position */
    static const Rgb X[4] = {{0.13f, 0.58f, 0.27f}, {0.80f, 0.20f, 0.19f}, {0.13f, 0.40f, 0.78f}, {0.85f, 0.58f, 0.05f}};
    return style == GS_XBOX ? X[i] : DARK;
}
static void face_button(Canvas *c, float cx, float cy, float r, int i, int style) {
    disc(c, cx, cy, r, face_colour(i, style));
    if (style != GS_PLAYSTATION) {
        static const char *XB[4] = {"A", "B", "X", "Y"}, *NIN[4] = {"B", "A", "Y", "X"};
        draw_text(c, cx, cy, r * 1.1f, r * 1.0f, style == GS_NINTENDO ? NIN[i] : XB[i], WHITE);
        return;
    }
    float t = r * 0.09f, s = r * 0.42f;   /* cross, circle, square, triangle */
    if (i == 1) { float p[4] = {cx, cy, s, t}; shape(c, sd_ring, p, cx, cy, r, WHITE, 1); return; }
    static const float SEG[4][4][4] = {{{-1, -1, 1, 1}, {-1, 1, 1, -1}}, {{0}}, {{-.9f, -.9f, .9f, -.9f}, {.9f, -.9f, .9f, .9f}, {.9f, .9f, -.9f, .9f}, {-.9f, .9f, -.9f, -.9f}},
                                       {{0, -1, .95f, .7f}, {.95f, .7f, -.95f, .7f}, {-.95f, .7f, 0, -1}}};
    for (int k = 0; k < 4; k++) {
        const float *q = SEG[i][k];
        if (!q[0] && !q[1] && !q[2] && !q[3]) continue;
        float p[5] = {cx + q[0] * s, cy + q[1] * s, cx + q[2] * s, cy + q[3] * s, t};
        shape(c, sd_capsule, p, cx, cy, r, WHITE, 1);
    }
}
static void wide(Canvas *c, float cx, float cy, float r, float maxhw, const char *s, int key) {
    size_t n = strlen(s);
    float hh = key ? r * 0.86f : r * 0.72f, hw = n <= 1 ? hh : fminf(fmaxf(r * 0.95f, text_width(s, hh) / 2 + r * 0.35f), maxhw);
    pill(c, cx, cy, hw, hh, key ? r * 0.25f : hh * 0.6f, key ? WHITE : DARK);
    draw_text(c, cx, cy, hw * 1.55f, hh * 0.95f, s, key ? INK : WHITE);
}
static void dpad(Canvas *c, float cx, float cy, float r, int d) {
    float o[5] = {cx, cy, r * 0.95f, r * 0.37f, r * 0.12f}, f[5] = {cx, cy, r * 0.84f, r * 0.26f, r * 0.06f};
    shape(c, sd_plus, o, cx, cy, r, RIM, 1);
    shape(c, sd_plus, f, cx, cy, r, DARK, 1);
    for (int k = 0; k < 4; k++) if (d < 0 || d == k) arrow(c, cx + DX[k] * r * 0.56f, cy + DY[k] * r * 0.56f, r * 0.17f, k, WHITE);
}
static void stick(Canvas *c, float cx, float cy, float r, const char *name, int d) {
    disc(c, cx, cy, r, DARK);
    float p[4] = {cx, cy, r * 0.52f, r * 0.06f};
    shape(c, sd_ring, p, cx, cy, r, WHITE, 0.9f);
    draw_text(c, cx, cy, r * 0.5f, r * 0.5f, name, WHITE);
    for (int k = 0; k < 4; k++) if (d < 0 || d == k) arrow(c, cx + DX[k] * r * 0.74f, cy + DY[k] * r * 0.74f, r * 0.11f, k, WHITE);
}
static const char *key_label(const char *k, char *buf, int n) {
    static const char *K[][2] = {{"Space", "SPACE"}, {"Return", "ENTER"}, {"Backspace", "BKSP"}, {"Escape", "ESC"}, {"Left Shift", "SHIFT"}, {"Right Shift", "SHIFT"},
        {"Left Ctrl", "CTRL"}, {"Right Ctrl", "CTRL"}, {"Left Alt", "ALT"}, {"Right Alt", "ALT"}, {"CapsLock", "CAPS"}, {"Delete", "DEL"}, {"Insert", "INS"}};
    for (size_t i = 0; i < sizeof K / sizeof *K; i++) if (!strcmp(k, K[i][0])) return K[i][1];
    if (!strncmp(k, "Keypad ", 7)) k += 7;
    int j = 0;
    for (; k[j] && j < n - 1 && j < 6; j++) buf[j] = (char)(k[j] >= 'a' && k[j] <= 'z' ? k[j] - 32 : k[j]);
    buf[j] = 0;
    return buf;
}

/* one input as a button of radius r; wide ones may take up to maxhw to each side */
void draw_binding(Canvas *c, float cx, float cy, float r, float maxhw, const char *b, int style) {
    char buf[32];
    if (!strncmp(b, "key:", 4)) {
        int d = dir_of(!strcmp(b + 4, "Up") ? "up" : !strcmp(b + 4, "Down") ? "down" : !strcmp(b + 4, "Left") ? "left" : !strcmp(b + 4, "Right") ? "right" : "");
        if (d >= 0) { pill(c, cx, cy, r * 0.86f, r * 0.86f, r * 0.25f, WHITE); arrow(c, cx, cy, r * 0.42f, d, INK); return; }
        wide(c, cx, cy, r, maxhw, key_label(b + 4, buf, sizeof buf), 1);
        return;
    }
    if (!strncmp(b, "mouse:", 6)) { wide(c, cx, cy, r, maxhw, !strcmp(b + 6, "left") ? "LMB" : !strcmp(b + 6, "right") ? "RMB" : !strcmp(b + 6, "middle") ? "MMB" : "MB", 1); return; }
    if (!strncmp(b, "joy:", 4)) {
        const char *s = b + 4;
        if (*s == 'b') { snprintf(buf, sizeof buf, "%d", atoi(s + 1) + 1); disc(c, cx, cy, r, DARK); draw_text(c, cx, cy, r * 1.2f, r * 0.95f, buf, WHITE); }
        else if (*s == 'h') { while (*++s >= '0' && *s <= '9') ; dpad(c, cx, cy, r, dir_of(s)); }
        else stick(c, cx, cy, r, "", -1);
        return;
    }
    const char *s = b + 4, *l = NULL;
    static const char *FACE[4] = {"a", "b", "x", "y"};
    for (int i = 0; i < 4; i++) if (!strcmp(s, FACE[i])) { face_button(c, cx, cy, r, i, style); return; }
    int d = dir_of(s), ps = style == GS_PLAYSTATION, nin = style == GS_NINTENDO;
    if (d >= 0) { dpad(c, cx, cy, r, d); return; }
    if (!strcmp(s, "lb")) l = ps ? "L1" : nin ? "L" : "LB";
    else if (!strcmp(s, "rb")) l = ps ? "R1" : nin ? "R" : "RB";
    else if (!strcmp(s, "lt")) l = ps ? "L2" : nin ? "ZL" : "LT";
    else if (!strcmp(s, "rt")) l = ps ? "R2" : nin ? "ZR" : "RT";
    else if (!strcmp(s, "start")) l = nin ? "+" : "START";
    else if (!strcmp(s, "back")) l = nin ? "-" : "BACK";
    else if (!strcmp(s, "guide")) l = "HOME";
    else if (!strcmp(s, "ls")) l = ps ? "L3" : "LS";
    else if (!strcmp(s, "rs")) l = ps ? "R3" : "RS";
    if (l) { wide(c, cx, cy, r, maxhw, l, 0); return; }
    if (s[1] == 'x' || s[1] == 'y') { size_t n = strlen(s); int neg = n && s[n - 1] == '-'; stick(c, cx, cy, r, s[0] == 'l' ? "L" : "R", s[1] == 'x' ? (neg ? 2 : 3) : (neg ? 0 : 1)); }
}
/* the four directions as one icon */
void draw_movement(Canvas *c, float cx, float cy, float r, float maxhw, char bind[4][48], int style) {
    if (!strncmp(bind[0], "pad:lx", 6) || !strncmp(bind[0], "pad:ly", 6)) stick(c, cx, cy, r, "L", -1);
    else if (!strncmp(bind[0], "pad:rx", 6) || !strncmp(bind[0], "pad:ry", 6)) stick(c, cx, cy, r, "R", -1);
    else if (!strncmp(bind[0], "key:", 4) && strlen(bind[0]) == 5 && strlen(bind[1]) == 5 && strlen(bind[2]) == 5 && strlen(bind[3]) == 5) {
        char s[5] = {bind[0][4], bind[2][4], bind[1][4], bind[3][4], 0};
        wide(c, cx, cy, r, maxhw, s, 1);
    } else { (void)style; dpad(c, cx, cy, r, -1); }
}

/* a plain gamepad, w wide, with the inputs in lit[] lit up */
void draw_pad(Canvas *c, float cx, float cy, float w, const char *const *lit, int nlit) {
    static const Rgb SHELL = {0.93f, 0.94f, 0.95f}, PART = {0.36f, 0.40f, 0.46f}, HOT = {0.98f, 0.52f, 0.08f};
    static const struct { const char *id; float x, y, r; } P[] = {
        {"a", 0.25f, 0.00f, 0.042f}, {"b", 0.33f, -0.08f, 0.042f}, {"x", 0.17f, -0.08f, 0.042f}, {"y", 0.25f, -0.16f, 0.042f},
        {"l", -0.25f, -0.08f, 0.085f}, {"d", -0.12f, 0.06f, 0.075f}, {"r", 0.12f, 0.06f, 0.075f},
        {"start", 0.05f, -0.10f, 0.022f}, {"back", -0.05f, -0.10f, 0.022f}, {"lb", -0.27f, -0.245f, 0.03f}, {"rb", 0.27f, -0.245f, 0.03f}};
    float o[3] = {cx, cy, w}, line = fmaxf(1.0f, w * 0.018f);
    int on[11] = {0};
    for (int i = 0; i < nlit; i++) {
        const char *s = !strncmp(lit[i], "pad:", 4) ? lit[i] + 4 : "";
        for (int k = 0; k < 11; k++)
            on[k] |= !strcmp(s, P[k].id) || (k == 4 && (!strncmp(s, "lx", 2) || !strncmp(s, "ly", 2) || !strcmp(s, "ls"))) || (k == 5 && dir_of(s) >= 0) ||
                     (k == 6 && (!strncmp(s, "rx", 2) || !strncmp(s, "ry", 2) || !strcmp(s, "rs"))) || (k == 9 && !strcmp(s, "lt")) || (k == 10 && !strcmp(s, "rt"));
    }
    for (int k = 9; k < 11; k++) {   /* the shoulders, behind the shell */
        float x = cx + P[k].x * w, y = cy + P[k].y * w, e[5] = {x - w * 0.07f, y, x + w * 0.07f, y, P[k].r * w + line}, q[5] = {x - w * 0.07f, y, x + w * 0.07f, y, P[k].r * w};
        shape(c, sd_capsule, e, x, y, w * 0.13f, RIM, 1);
        shape(c, sd_capsule, q, x, y, w * 0.13f, on[k] ? HOT : PART, 1);
    }
    for (int y = (int)(cy - w * 0.3f); y < cy + w * 0.36f; y++) for (int x = (int)(cx - w * 0.55f); x < cx + w * 0.55f; x++) {
        float d = sd_body(x + 0.5f, y + 0.5f, o);
        blend(c, x, y, RIM, clamp01(0.5f - d));
        blend(c, x, y, SHELL, clamp01(0.5f - d - line));
    }
    for (int k = 0; k < 9; k++) {
        float x = cx + P[k].x * w, y = cy + P[k].y * w, r = P[k].r * w * (on[k] ? 1.25f : 1);
        Rgb g = on[k] ? HOT : PART;
        if (k == 5) { float q[5] = {x, y, r, r * 0.36f, r * 0.1f}; shape(c, sd_plus, q, x, y, r, g, 1); continue; }
        float q[3] = {x, y, r};
        shape(c, sd_circle, q, x, y, r, g, 1);
        if (k == 4 || k == 6) { float i[4] = {x, y, r * 0.6f, fmaxf(0.5f, r * 0.08f)}; shape(c, sd_ring, i, x, y, r, WHITE, 0.8f); }
    }
}

void draw_bar(Canvas *c, float x0, float y0, float x1, float y1, float radius, Rgb g, float alpha) {
    float p[5] = {(x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2, radius};
    shape(c, sd_rbox, p, p[0], p[1], fmaxf(p[2], p[3]), g, alpha);
}
void draw_badge(Canvas *c, float cx, float cy, float r, int kind) {
    static const Rgb BLUE = {0.13f, 0.52f, 0.80f}, STEEL = {0.45f, 0.49f, 0.55f};
    if (!kind) {
        disc(c, cx, cy, r, BLUE);
        float a[5] = {cx - r * .3f, cy - r * .28f, cx, cy - r * .55f, r * .1f}, b[5] = {cx, cy - r * .55f, cx + r * .3f, cy - r * .25f, r * .1f},
              d[5] = {cx + r * .3f, cy - r * .25f, cx, cy + r * .12f, r * .1f}, e[5] = {cx, cy + r * .5f, cx, cy + r * .5f, r * .12f};
        shape(c, sd_capsule, a, cx, cy, r, WHITE, 1); shape(c, sd_capsule, b, cx, cy, r, WHITE, 1);
        shape(c, sd_capsule, d, cx, cy, r, WHITE, 1); shape(c, sd_capsule, e, cx, cy, r, WHITE, 1);
        return;
    }
    for (int pass = 0; pass < 2; pass++) {
        float g = pass ? 0 : r * 0.12f, q[3] = {cx, cy, r * 0.70f + g};
        for (int i = 0; i < 4; i++) {
            float a = 3.14159265f * i / 4, x = cosf(a) * r * 0.82f, y = sinf(a) * r * 0.82f, p[5] = {cx - x, cy - y, cx + x, cy + y, r * 0.16f + g};
            shape(c, sd_capsule, p, cx, cy, r * 1.1f, pass ? STEEL : RIM, 1);
        }
        shape(c, sd_circle, q, cx, cy, r, pass ? STEEL : RIM, 1);
    }
    float h[3] = {cx, cy, r * 0.3f};
    shape(c, sd_circle, h, cx, cy, r, WHITE, 1);
}

/* ---------------------------------------------------------------- the game's button font */

#define SC 4                        /* scale of the replacement */
#define FONT_HASH 0x373663DAu       /* tex_hash of its data */
static const struct { u8 icon; u8 x0, y0, x1, y1; } CELLS[] = {   /* where each icon sits (1x pixels) */
    {GI_A, 3, 3, 20, 20}, {GI_B, 24, 3, 41, 20}, {GI_1, 45, 3, 62, 20}, {GI_2, 66, 3, 83, 20},                     /* big */
    {GI_PLUS, 3, 24, 20, 41}, {GI_MINUS, 24, 24, 41, 41}, {GI_C, 45, 24, 62, 41}, {GI_Z, 66, 23, 84, 42},
    {GI_DPAD, 2, 44, 21, 63}, {GI_HOME, 23, 45, 41, 63},
    {GI_A, 3, 71, 18, 86}, {GI_B, 22, 71, 37, 86}, {GI_1, 41, 71, 56, 86}, {GI_2, 60, 71, 75, 86},                 /* small */
    {GI_PLUS, 3, 90, 18, 105}, {GI_MINUS, 22, 90, 37, 105}, {GI_C, 41, 90, 56, 105}, {GI_Z, 60, 90, 75, 105},
    {GI_DPAD, 2, 108, 19, 125}, {GI_HOME, 22, 109, 37, 124}};
#define NCELLS (int)(sizeof CELLS / sizeof *CELLS)

int glyphs_on(void) {
    static int off = -1;
    if (off < 0) off = ENV("RT_GLYPHS") && !strcmp(ENV("RT_GLYPHS"), "off");
    return !off && input_player_mode(0) == MODE_PAD;
}
int glyphs_font_cell(float u, float v) {   /* which icon is at u, v (1x pixels): GI_*, -1 none */
    for (int i = 0; i < NCELLS; i++) if (u > CELLS[i].x0 && u < CELLS[i].x1 && v > CELLS[i].y0 && v < CELLS[i].y1) return CELLS[i].icon;
    return -1;
}
int glyphs_is_button_font(int fmt, int w, int h, unsigned hash) { return fmt == 8 && w == 128 && h == 128 && hash == FONT_HASH && glyphs_on(); }

/* the inputs an icon stands for now: 0 (keep the game's), 1, or 4 (the d-pad) */
int glyph_bindings(int part, int icon, char bind[4][48]) {
    int acts[4], n = controls_glyph_actions(part, icon, acts), style = input_glyph_style();
    for (int i = 0; i < n; i++) if (!input_binding_for(0, (Action)acts[i], style, bind[i], 48)) return 0;
    return n;
}
static int font_part(int guide) { int p = guide ? prompts_guide_part() : -1; return p >= 0 ? p : controls_part(0); }
int glyph_icon(int ic, int part) {   /* outside a close play, "A" and "2" (and "B" and "1") are the same thing to press */
    return part == P_OTHER && !prompts_close_now() ? (ic == GI_A ? GI_2 : ic == GI_B ? GI_1 : ic) : ic;
}
unsigned glyphs_signature(int guide) {   /* changes when the icons should look different */
    static u64 at[2] = {~0ull, ~0ull};
    static unsigned sig[2];
    guide = !!guide;
    if (at[guide] == g_gpu.frames) return sig[guide];
    at[guide] = g_gpu.frames;
    unsigned h = 2166136261u ^ (unsigned)input_glyph_style();
    int p = font_part(guide);
    for (int i = GI_A; i < GI_COUNT; i++) {
        char b[4][48];
        int n = glyph_bindings(p, glyph_icon(i, p), b);
        h = (h ^ (unsigned)n) * 16777619u;
        for (int k = 0; k < n; k++) for (const char *q = b[k]; *q; q++) h = (h ^ (u8)*q) * 16777619u;
    }
    return sig[guide] = h | 1;
}
unsigned char *glyphs_build(const unsigned char *rgba, int w, int h, int guide, int *ow, int *oh) {
    Canvas c = canvas_new(w * SC, h * SC);
    if (!c.px) return NULL;
    for (int y = 0; y < c.h; y++)   /* the original, scaled up (bilinear), premultiplied: what isn't replaced */
        for (int x = 0; x < c.w; x++) {
            float fx = (x + 0.5f) / SC - 0.5f, fy = (y + 0.5f) / SC - 0.5f, acc[4] = {0};
            int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
            for (int k = 0; k < 4; k++) {
                int sx = x0 + (k & 1), sy = y0 + (k >> 1);
                sx = sx < 0 ? 0 : sx >= w ? w - 1 : sx; sy = sy < 0 ? 0 : sy >= h ? h - 1 : sy;
                float wt = ((k & 1) ? fx - x0 : 1 - fx + x0) * ((k >> 1) ? fy - y0 : 1 - fy + y0), a = rgba[4 * (sy * w + sx) + 3] / 255.0f;
                for (int q = 0; q < 3; q++) acc[q] += wt * rgba[4 * (sy * w + sx) + q] / 255.0f * a;
                acc[3] += wt * a;
            }
            memcpy(c.px + 4 * (y * c.w + x), acc, sizeof acc);
        }
    for (int i = 0; i < NCELLS; i++) {
        char b[4][48];
        int p = font_part(guide), n = glyph_bindings(p, glyph_icon(CELLS[i].icon, p), b);
        if (!n) continue;
        for (int y = CELLS[i].y0 * SC - SC; y < (CELLS[i].y1 + 2) * SC; y++)
            for (int x = CELLS[i].x0 * SC - SC; x < (CELLS[i].x1 + 2) * SC; x++)
                if (x >= 0 && y >= 0 && x < c.w && y < c.h) memset(c.px + 4 * (y * c.w + x), 0, 4 * sizeof(float));
        float cx = (CELLS[i].x0 + CELLS[i].x1 + 1) * SC / 2.0f, cy = (CELLS[i].y0 + CELLS[i].y1 + 1) * SC / 2.0f;
        float r = (CELLS[i].y1 - CELLS[i].y0 + 1) * SC / 2.0f, maxhw = (CELLS[i].x1 - CELLS[i].x0 + 2) * SC / 2.0f;
        if (n == 4) draw_movement(&c, cx, cy, r, maxhw, b, input_glyph_style());
        else draw_binding(&c, cx, cy, r, maxhw, b[0], input_glyph_style());
    }
    /* "shake [the remote]" and the like */
    for (int y = 108 * SC; y < 128 * SC; y++) for (int x = 82 * SC; x < 128 * SC; x++) memset(c.px + 4 * (y * c.w + x), 0, 4 * sizeof(float));
    draw_pad(&c, 104.5f * SC, 118 * SC, 27 * SC, NULL, 0);
    *ow = c.w; *oh = c.h;
    return canvas_bytes(&c, 0);
}
