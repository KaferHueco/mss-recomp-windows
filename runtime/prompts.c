/* The prompts on the screen, for players with button controls: where the game draws a picture of a Wii Remote, or one of
 * its buttons, the player's own controller is shown.
 *
 * The renderer (gfx_draw) asks prompts_draw about each small 2D draw. The pictures all come from a few sprite sheets,
 * known by the hash of their data; which picture a draw shows follows from its texture coordinates. A draw can be left
 * out, or get another picture (drawn by glyphs.c) in the same place, so it moves, fades and is covered just as the
 * game's was. Nothing here touches the game's memory. RT_GLYPHS=off keeps the game's own pictures. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime.h"
#include "gpu.h"
#include "glapi.h"
#include "input.h"
#include "glyphs.h"
#include "prompts.h"

enum { S_NONE, S_HUD, S_PANELS, S_GUIDE, S_RULES, S_ICONS, S_FONT, S_TEAMS, S_STRAP };
static const struct { u8 sheet, fmt; u16 w, h; u32 hash; } SHEETS[] = {
    {S_HUD, 8, 1024, 1024, 0xF1571C2Eu}, {S_PANELS, 9, 1024, 1024, 0xD718B0B4u}, {S_GUIDE, 8, 1024, 512, 0x0AE46982u}, {S_RULES, 8, 1024, 1024, 0x3FAE95BBu},
    {S_ICONS, 9, 512, 1024, 0xFC20D091u}, {S_FONT, 8, 128, 128, 0x373663DAu}, {S_TEAMS, 8, 1024, 1024, 0xE3D45678u},
    {S_STRAP, 9, 1024, 1024, 0x5D12E713u}};
static int sheet_of(const SpriteDraw *d) {
    int size = 0;
    for (size_t i = 0; i < sizeof SHEETS / sizeof *SHEETS; i++) size |= d->fmt == SHEETS[i].fmt && d->w == SHEETS[i].w && d->h == SHEETS[i].h;
    if (!size) return S_NONE;
    static struct { u32 addr; u64 frame; u8 sheet; } seen[64];   /* a texture's data is looked at once a frame */
    int k = (int)((d->addr >> 5) * 2654435761u >> 26);
    if (seen[k].frame != g_gpu.frames + 1 || seen[k].addr != d->addr) {
        u32 h = gfx_texture_hash(d->addr, d->fmt, d->w, d->h);
        seen[k].addr = d->addr; seen[k].frame = g_gpu.frames + 1; seen[k].sheet = S_NONE;
        for (size_t i = 0; i < sizeof SHEETS / sizeof *SHEETS; i++) if (SHEETS[i].hash == h && SHEETS[i].fmt == d->fmt) seen[k].sheet = SHEETS[i].sheet;
    }
    return seen[k].sheet;
}

/* ---------------------------------------------------------------- the replacement pictures, by what they show */

typedef void (*Painter)(Canvas *c, const void *arg);
static unsigned picture(const char *key, int w, int h, Painter paint, const void *arg) {
    static struct { char key[256]; GLuint tex; u64 used; } cache[96];
    int slot = 0;
    for (int i = 0; i < 96; i++) {
        if (cache[i].tex && !strcmp(cache[i].key, key)) { cache[i].used = g_gpu.frames; return cache[i].tex; }
        if (cache[i].used < cache[slot].used) slot = i;
    }
    Canvas c = canvas_new(w, h);
    if (!c.px) return 0;
    paint(&c, arg);
    u8 *px = canvas_bytes(&c, 0);
    if (!px) return 0;
    gfx_batch_flush();   /* (what is waiting to be drawn needs the textures bound now) */
    if (!cache[slot].tex) glGenTextures(1, &cache[slot].tex);
    snprintf(cache[slot].key, sizeof cache[slot].key, "%s", key);
    cache[slot].used = g_gpu.frames;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, cache[slot].tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    gfx_textures_changed();
    free(px);
    return cache[slot].tex;
}
typedef struct { const char *word; char bind[4][48]; int n, style; } Prompt;
static void paint_button(Canvas *c, float cx, float cy, float r, float maxhw, const Prompt *p) {
    char b[4][48];
    memcpy(b, p->bind, sizeof b);
    if (p->n == 4) draw_movement(c, cx, cy, r, maxhw, b, p->style);
    else if (p->n) draw_binding(c, cx, cy, r, maxhw, b[0], p->style);
}
static void paint_card(Canvas *c, const void *arg) {   /* a word over a big button */
    const Prompt *p = arg;
    static const Rgb INK = {0.10f, 0.08f, 0.10f};
    draw_text(c, c->w * 0.5f, c->h * 0.15f, c->w * 0.86f, c->h * 0.17f, p->word, INK);
    paint_button(c, c->w * 0.5f, c->h * 0.63f, c->h * 0.30f, c->w * 0.44f, p);
}
static void paint_disc(Canvas *c, const void *arg) {
    paint_button(c, c->w * 0.5f, c->h * 0.5f, (c->w < c->h ? c->w : c->h) * 0.47f, c->w * 0.5f, arg);
}
static void paint_strip(Canvas *c, const void *arg) {   /* a button and a word on a dark bar */
    const Prompt *p = arg;
    static const Rgb BAR = {0.10f, 0.11f, 0.14f}, WHITE = {1, 1, 1};
    float h = c->h, y = h * 0.5f;
    draw_bar(c, h * 0.35f, y - h * 0.30f, c->w - h * 0.04f, y + h * 0.30f, h * 0.12f, BAR, 0.82f);
    float r = h * 0.40f, hw = p->n == 1 && (!strcmp(p->bind[0], "pad:start") || !strncmp(p->bind[0], "key:", 4)) ? h * 0.62f : r;
    paint_button(c, h * 0.04f + (hw > r ? hw : r), y, r, hw, p);
    float x0 = h * 0.12f + 2 * (hw > r ? hw : r), x1 = c->w - h * 0.14f;
    draw_text(c, (x0 + x1) / 2, y, x1 - x0, h * 0.30f, p->word, WHITE);
}
typedef struct { const char *lit[16]; int nlit; Prompt p[2]; int np; } PadPicture;
static void paint_pad(Canvas *c, const void *arg) {   /* the controller, and the buttons beside it */
    const PadPicture *a = arg;
    float w = a->np ? c->w * 0.60f : c->w * 0.96f;
    if (w * 0.64f > c->h) w = c->h / 0.64f;
    draw_pad(c, a->np ? w * 0.5f + c->w * 0.01f : c->w * 0.5f, c->h * 0.5f - w * 0.02f, w, a->lit, a->nlit);
    float left = w + c->w * 0.03f, room = c->w - left;
    for (int i = 0; i < a->np; i++) {
        float r = a->np == 1 ? c->h * 0.36f : c->h * 0.24f;
        if (r > room * 0.48f) r = room * 0.48f;
        paint_button(c, left + room * 0.5f, a->np == 1 ? c->h * 0.5f : c->h * (i ? 0.75f : 0.25f), r, room * 0.5f, &a->p[i]);
    }
}
static void paint_pad_icon(Canvas *c, const void *arg) {   /* for the pause menu: the controller with a "?" or a cog */
    int kind = *(const int *)arg;
    draw_pad(c, c->w * 0.46f, c->h * 0.56f, c->w * 0.80f, NULL, 0);
    draw_badge(c, c->w * 0.78f, c->h * 0.26f, c->w * 0.17f, kind);
}

static int prompt_for(Prompt *p, int pl, int part, int icon, const char *word) {   /* 0: nothing is bound to it */
    int acts[4];
    memset(p, 0, sizeof *p);
    p->word = word;
    p->style = input_glyph_style();
    int n = controls_glyph_actions(part, glyph_icon(icon, part), acts);
    for (int i = 0; i < n; i++) if (!input_binding_for(pl, (Action)acts[i], p->style, p->bind[i], 48)) return 0;
    return p->n = n;
}
static int prompt_action(Prompt *p, int pl, Action a, const char *word) {
    memset(p, 0, sizeof *p);
    p->word = word;
    p->style = input_glyph_style();
    return p->n = input_binding_for(pl, a, p->style, p->bind[0], 48);
}
static void prompt_key(char *key, size_t n, const char *what, const Prompt *p) {
    snprintf(key, n, "%s %s %d %s %s %s %s", what, p->word ? p->word : "", p->style, p->bind[0], p->bind[1], p->bind[2], p->bind[3]);
}

/* ---------------------------------------------------------------- which picture a draw shows */

static int is_cell(const SpriteDraw *d, int u0, int v0, int u1, int v1) {
    return fabsf(d->u0 - u0) < 3.5f && fabsf(d->v0 - v0) < 3.5f && fabsf(d->u1 - u1) < 3.5f && fabsf(d->v1 - v1) < 3.5f;
}
static int inside(const SpriteDraw *d, int u0, int v0, int u1, int v1) {
    return d->u0 > u0 - 3 && d->v0 > v0 - 3 && d->u1 < u1 + 3 && d->v1 < v1 + 3;
}
static volatile u64 close_at;       /* the frame a close play's buttons were last drawn in */
static volatile u64 moving_at[4], standing_at;   /* ... and the little field's marks: a runner on the way to 1st, 2nd, 3rd, home; one on a base */
static volatile u64 guide_at;       /* ... and a page of the control guide */
static volatile int guide_part;
unsigned long long prompts_close_play(void) { return close_at; }
int prompts_runner_moving(void) { int m = 0; for (int i = 0; i < 4; i++) m |= (moving_at[i] && g_gpu.frames - moving_at[i] < 4) << i; return m; }
int prompts_runner_standing(void) { return standing_at && g_gpu.frames - standing_at < 4; }
int prompts_close_now(void) { return close_at && g_gpu.frames - close_at < 12; }
int prompts_guide_part(void) { return guide_at && g_gpu.frames - guide_at < 6 ? guide_part : -1; }

/* the local player whose remote the game's player number is; -1: not button controls (their pictures stay) */
static int local_player(int ch) {
    if (ch < 0 || ch > 3 || g_wii[ch].mode != MODE_PAD) return -1;
    for (int pl = 0; pl < 4; pl++) if (wpad_channel_of(pl) == ch && input_player_mode(pl) == MODE_PAD) return pl;
    return 0;   /* somebody elsewhere (netplay): shown with our buttons */
}

/* put a picture of w x h pixels over the draw's whole quad */
static int show(SpriteSwap *s, unsigned tex) {
    if (!tex) return SPRITE_KEEP;
    s->tex = tex;
    s->x0 = s->y0 = 0;
    s->x1 = s->y1 = 1;
    return SPRITE_SWAP;
}

/* the cards over the players' heads: a panel, the pieces of a moving hand with a Wii Remote, the word, whose it is. The
 * word gets the whole panel, for our word and button */
static struct { u64 frame; int n, on, left, player[8]; float x0, y0, x1, y1; } card;
static int card_draw(int sheet, const SpriteDraw *d, SpriteSwap *s) {
    if (card.frame != g_gpu.frames) { card.frame = g_gpu.frames; card.n = card.on = 0; }
    if (sheet == S_PANELS) {
        if (d->n == 4 && card.on && card.left) { card.left--; return SPRITE_HIDE; }   /* (some of the hands are from this sheet) */
        if (d->n != 12 || !inside(d, 792, 78, 806, 152)) return SPRITE_KEEP;
        card.on = card.n < 8 && local_player(card.player[card.n]) >= 0;
        card.left = 10;
        card.x0 = d->x0; card.y0 = d->y0; card.x1 = d->x1; card.y1 = d->y1;
        card.n++;
        return SPRITE_KEEP;
    }
    if (card.n && d->n == 4 && inside(d, 884, 472, 1024, 504) && d->u1 - d->u0 > 28 && card.left) {   /* P1 .. P4 */
        if (card.n <= 8) card.player[card.n - 1] = (int)((d->u0 + d->u1 - 2 * 884) / 2 / 35);
        card.left = card.on = 0;
        return SPRITE_KEEP;
    }
    if (!card.on || !card.left) return SPRITE_KEEP;
    card.left--;
    if (d->n != 4) return SPRITE_KEEP;
    if (is_cell(d, 456, 594, 550, 644)) { card.on = 0; return SPRITE_KEEP; }   /* "Point at the screen": still so */
    if (!inside(d, 80, 818, 212, 1006)) return SPRITE_HIDE;
    card.on = 0;
    int pl = local_player(card.player[card.n - 1]), part = pl < 0 ? P_FIELD : controls_part(pl);
    float y = (d->v0 + d->v1) / 2;
    static const struct { short y; Action pitch, field, bat, run; const char *word, *pitching; } W[] = {
        {833, ACT_PITCH_THROW, ACT_FIELD_THROW, ACT_BAT_SWING, ACT_FIELD_THROW, "THROW", "RELEASE"},
        {853, ACT_PITCH_THROW, ACT_FIELD_THROW, ACT_BAT_SWING, ACT_BAT_SWING, "SWING", NULL},
        {873, ACT_PITCH_THROW, ACT_FIELD_THROW, ACT_BAT_SWING, ACT_RUN_ADVANCE, "NEXT", NULL},
        {893, ACT_FIELD_THROW, ACT_FIELD_THROW, ACT_FIELD_THROW, ACT_FIELD_THROW, "JUMP", NULL},
        {953, ACT_PITCH_THROW, ACT_FIELD_THROW, ACT_BAT_SWING, ACT_BAT_SWING, "SWING", NULL},
        {973, ACT_FIELD_DASH, ACT_FIELD_DASH, ACT_RUN_DASH, ACT_RUN_DASH, "DASH", NULL},
        {993, ACT_PITCH_THROW, ACT_FIELD_THROW, ACT_BAT_SWING, ACT_FIELD_THROW, "PITCH", NULL}};
    for (size_t i = 0; i < sizeof W / sizeof *W; i++) {
        if (fabsf(y - W[i].y) > 8) continue;
        Action a = part == P_PITCH ? W[i].pitch : part == P_BAT ? W[i].bat : part == P_RUN ? W[i].run : W[i].field;
        Prompt p;
        char key[256];
        if (!prompt_action(&p, pl < 0 ? 0 : pl, a, part == P_PITCH && W[i].pitching ? W[i].pitching : W[i].word)) return SPRITE_KEEP;
        prompt_key(key, sizeof key, "card", &p);
        s->tex = picture(key, 424, 312, paint_card, &p);
        /* the quad to draw, in the word's own directions: the panel's place around it */
        float w = d->x1 - d->x0, h = d->y1 - d->y0;
        if (!s->tex || w == 0 || h == 0) return SPRITE_KEEP;
        int fx = (card.x1 - card.x0) * w < 0, fy = (card.y1 - card.y0) * h < 0;
        s->x0 = ((fx ? card.x1 : card.x0) - d->x0) / w; s->x1 = ((fx ? card.x0 : card.x1) - d->x0) / w;
        s->y0 = ((fy ? card.y1 : card.y0) - d->y0) / h; s->y1 = ((fy ? card.y0 : card.y1) - d->y0) / h;
        return SPRITE_SWAP;
    }
    return SPRITE_KEEP;
}

static int disc_draw(SpriteSwap *s, const SpriteDraw *d, int part, int icon) {
    Prompt p;
    char key[256];
    if (!prompt_for(&p, 0, part, icon, NULL)) return SPRITE_KEEP;
    int w = (int)(d->u1 - d->u0) * 4, h = (int)(d->v1 - d->v0) * 4;
    prompt_key(key, sizeof key, w > h * 5 / 4 ? "wide" : "disc", &p);
    return show(s, picture(key, w, h, paint_disc, &p));
}
static int hud_draw(const SpriteDraw *d, SpriteSwap *s) {
    if (d->n == 4 && inside(d, 554, 618, 614, 708) && d->u1 - d->u0 > 45) moving_at[(d->v0 > 655) * 2 + (d->x1 > d->x0)] = g_gpu.frames;   /* (an arrow up right, or down left; or mirrored) */
    if (d->n == 4 && inside(d, 612, 650, 654, 692) && d->u1 - d->u0 > 25) standing_at = g_gpu.frames;
    int r = card_draw(S_HUD, d, s);
    if (r != SPRITE_KEEP || d->n != 4) return r;
    static const struct { u8 icon, close; s16 u0, v0, u1, v1; } DISC[] = {
        {GI_A, 1, 712, 590, 750, 630}, {GI_1, 1, 754, 590, 792, 630}, {GI_2, 1, 796, 590, 836, 630}, {GI_Z, 1, 714, 634, 768, 682}, {GI_B, 1, 772, 664, 814, 718},
        {GI_A, 0, 154, 648, 176, 672}, {GI_B, 0, 179, 648, 201, 673}, {GI_A, 0, 774, 636, 797, 660}};
    for (size_t i = 0; i < sizeof DISC / sizeof *DISC; i++)
        if (is_cell(d, DISC[i].u0, DISC[i].v0, DISC[i].u1, DISC[i].v1)) {
            if (DISC[i].close) close_at = g_gpu.frames;
            return disc_draw(s, d, controls_part(0), DISC[i].icon);
        }
    static const struct { u8 icon; s16 u0, v0, u1, v1; const char *word; } STRIP[] = {
        {GI_A, 208, 794, 308, 836, "OK"}, {GI_PLUS, 208, 836, 308, 878, "TIME"}, {GI_PLUS, 208, 878, 308, 922, "SKIP"}};
    for (size_t i = 0; i < sizeof STRIP / sizeof *STRIP; i++)
        if (is_cell(d, STRIP[i].u0, STRIP[i].v0, STRIP[i].u1, STRIP[i].v1)) {
            Prompt p;
            char key[256];
            if (!prompt_for(&p, 0, P_OTHER, STRIP[i].icon, STRIP[i].word)) return SPRITE_KEEP;
            prompt_key(key, sizeof key, "strip", &p);
            return show(s, picture(key, 480, 200, paint_strip, &p));
        }
    return SPRITE_KEEP;
}

/* the control guide: every line has a Wii Remote with rings around the buttons to press. The rings come after the
 * remote, so its picture shows the ones of the frame before */
static int pad_picture(SpriteSwap *s, int part, int buttons, int w, int h) {
    PadPicture a;
    char key[256];
    memset(&a, 0, sizeof a);
    size_t k = (size_t)snprintf(key, sizeof key, "pad %dx%d %d", w, h, input_glyph_style());
    static const u8 ORDER[] = {GI_DPAD, GI_2, GI_1, GI_A, GI_B, GI_PLUS};
    for (int i = 0; i < 6; i++) {
        if (!(buttons >> ORDER[i] & 1)) continue;
        Prompt p;
        if (!prompt_for(&p, 0, part, ORDER[i], NULL)) continue;
        if (a.np < 2) {
            a.p[a.np] = p;
            for (int q = 0; q < p.n && a.nlit < 16; q++) a.lit[a.nlit++] = a.p[a.np].bind[q];
            a.np++;
        }
        for (int q = 0; q < p.n; q++) k += (size_t)snprintf(key + k, k < sizeof key ? sizeof key - k : 0, " %s", p.bind[q]);
        if (k >= sizeof key) k = sizeof key - 1;
    }
    return show(s, picture(key, w, h, paint_pad, &a));
}
static int guide_draw(const SpriteDraw *d, SpriteSwap *s) {
    static struct { u64 frame; int n; struct { float x0, y0, x1, y1; int now, last; } at[8]; } g;
    if (g.frame != g_gpu.frames) {
        for (int i = 0; i < 8; i++) { g.at[i].last = g.at[i].now; g.at[i].now = 0; }
        g.frame = g_gpu.frames;
        g.n = 0;
    }
    if (d->n != 4) return SPRITE_KEEP;
    static const s16 PAGE[4][2] = {{302, P_PITCH}, {346, P_BAT}, {392, P_FIELD}, {436, P_RUN}};
    if (d->u0 > 780 && d->u1 - d->u0 > 180) for (int i = 0; i < 4; i++) if (fabsf(d->v0 - PAGE[i][0]) < 8) { guide_part = PAGE[i][1]; guide_at = g_gpu.frames; }
    int part = prompts_guide_part();
    if (part < 0) part = P_OTHER;
    if (is_cell(d, 158, 398, 284, 452)) {   /* the remote */
        if (g.n >= 8) return SPRITE_HIDE;
        int i = g.n++;
        g.at[i].x0 = d->x0; g.at[i].y0 = d->y0; g.at[i].x1 = d->x1; g.at[i].y1 = d->y1;
        return pad_picture(s, part, g.at[i].last, 126 * 4, 54 * 4);
    }
    float cx = (d->x0 + d->x1) / 2, cy = (d->y0 + d->y1) / 2;
    for (int i = 0; i < g.n; i++) {   /* a ring on it (or the small one on the d-pad) */
        float w = g.at[i].x1 - g.at[i].x0, h = g.at[i].y1 - g.at[i].y0, x = (cx - g.at[i].x0) / w, y = (cy - g.at[i].y0) / h;
        if (x < 0 || x > 1 || y < 0 || y > 1 || d->u0 < 155 || d->u1 > 192 || d->v1 > 32) continue;
        g.at[i].now |= 1 << (x < 0.28f ? GI_DPAD : x < 0.45f ? GI_A : x < 0.62f ? GI_PLUS : x < 0.79f ? GI_1 : GI_2);
        return SPRITE_HIDE;
    }
    if (is_cell(d, 222, 342, 272, 396) || is_cell(d, 184, 342, 212, 396) || is_cell(d, 114, 342, 166, 396)) return pad_picture(s, P_OTHER, 0, (int)(d->u1 - d->u0) * 6, (int)(d->v1 - d->v0) * 6);
    if (is_cell(d, 350, 66, 392, 108)) return disc_draw(s, d, P_OTHER, GI_A);   /* on the last page */
    static const u8 ROW[4] = {GI_A, GI_B, GI_1, GI_2};
    for (int i = 0; i < 4; i++) if (is_cell(d, 673 + 30 * i, 342, 703 + 30 * i, 371)) return disc_draw(s, d, P_OTHER, ROW[i]);
    return SPRITE_KEEP;
}

/* the button font. In the control guide the icons in the explanations are about the page's part of the game, the ones in
 * the bar below about the guide itself. And where the game says "A 2: OK" (either button) one icon is enough */
static int font_draw(const SpriteDraw *d, SpriteSwap *s) {
    static struct { u64 frame; int n, last; float now[16][2], was[16][2]; } f;
    if (f.frame != g_gpu.frames) {
        memcpy(f.was, f.now, sizeof f.was);
        f.last = f.frame + 1 == g_gpu.frames ? f.n : 0;
        f.n = 0;
        f.frame = g_gpu.frames;
    }
    if (d->n != 4) return SPRITE_KEEP;
    float x = (d->x0 + d->x1) / 2, y = (d->y0 + d->y1) / 2;
    s->page = prompts_guide_part() >= 0 && fabsf(y) < 160;
    int icon = glyphs_font_cell((d->u0 + d->u1) / 2, (d->v0 + d->v1) / 2);
    if (s->page || controls_part(0) != P_OTHER || prompts_close_now()) return SPRITE_KEEP;
    if ((icon == GI_1 || icon == GI_2) && f.n < 16) { f.now[f.n][0] = x; f.now[f.n][1] = y; f.n++; }
    if (icon == GI_A || icon == GI_B)
        for (int i = 0; i < f.last; i++) if (fabsf(f.was[i][0] - x) < 45 && fabsf(f.was[i][1] - y) < 4) return SPRITE_HIDE;
    return SPRITE_KEEP;
}

/* instead of the wrist strap: the controller and what its buttons do */
typedef struct { Prompt p[8]; int n; } Sheet;
static void paint_strap(Canvas *c, const void *arg) {
    const Sheet *a = arg;
    static const Rgb PAPER = {1, 1, 1}, INK = {0.13f, 0.16f, 0.20f};
    draw_bar(c, 0, 0, c->w, c->h, 0, PAPER, 1);
    draw_text(c, c->w * 0.5f, c->h * 0.11f, c->w * 0.8f, c->h * 0.055f, "CONTROLS", INK);
    draw_pad(c, c->w * 0.24f, c->h * 0.53f, c->w * 0.38f, NULL, 0);
    for (int i = 0; i < a->n; i++) {
        float y = c->h * (0.22f + 0.70f * ((float)i + 0.5f) / (float)a->n), h = c->h * 0.034f, x = c->w * 0.56f, w = text_width(a->p[i].word, h);
        paint_button(c, c->w * 0.505f, y, c->h * 0.036f, c->w * 0.042f, &a->p[i]);
        if (w > c->w * 0.40f) w = c->w * 0.40f;
        draw_text(c, x + w / 2, y, w, h, a->p[i].word, INK);
    }
}
static int strap_screen(SpriteSwap *s) {
    static const struct { Action a; const char *what; } ROW[] = {
        {ACT_MOVE_UP, "MOVE - CURVE - PICK A BASE"}, {ACT_BAT_SWING, "SWING - PITCH - THROW - JUMP"}, {ACT_FIELD_DASH, "DASH - BUNT - PICK OFF"},
        {ACT_RUN_ADVANCE, "RUNNERS ADVANCE - STEAL"}, {ACT_RUN_RETURN, "RUNNERS GO BACK - SWITCH FIELDER"}, {ACT_BAT_STAR, "STAR SWING - STAR PITCH"},
        {ACT_PT_UP, "POINTER"}, {ACT_MENU_PAUSE, "PAUSE"}};
    Sheet a;
    char key[256];
    memset(&a, 0, sizeof a);
    size_t k = (size_t)snprintf(key, sizeof key, "strap %d", input_glyph_style());
    for (size_t i = 0; i < sizeof ROW / sizeof *ROW; i++) {
        Prompt *p = &a.p[a.n];
        int stick = ROW[i].a == ACT_MOVE_UP || ROW[i].a == ACT_PT_UP, ok = 1;
        if (!prompt_action(p, 0, ROW[i].a, ROW[i].what)) continue;
        for (int d = 1; stick && d < 4; d++) ok &= input_binding_for(0, (Action)(ROW[i].a + d), p->style, p->bind[d], 48);
        if (stick && ok) p->n = 4;
        k += (size_t)snprintf(key + k, k < sizeof key ? sizeof key - k : 0, " %s", p->bind[0]);
        if (k >= sizeof key) k = sizeof key - 1;
        a.n++;
    }
    return show(s, picture(key, 1280, 896, paint_strap, &a));
}

int prompts_draw(const SpriteDraw *d, SpriteSwap *s) {
    if (!d->w) return SPRITE_KEEP;
    int sheet = sheet_of(d);
    static long log_at = -2;   /* debugging: RT_PROMPTLOG=<frame>: the sprites drawn in that frame */
    if (log_at == -2) log_at = ENV("RT_PROMPTLOG") ? atol(ENV("RT_PROMPTLOG")) : -1;
    if (log_at >= 0 && (long)g_gpu.frames == log_at)
        fprintf(stderr, "sprite sheet %d %08X %dx%d n %d (%.0f,%.0f)-(%.0f,%.0f) at %.2f %.2f %.2f %.2f\n", sheet, gfx_texture_hash(d->addr, d->fmt, d->w, d->h), d->w, d->h,
                d->n, d->u0, d->v0, d->u1, d->v1, d->x0, d->y0, d->x1, d->y1);
    if (sheet == S_NONE) return SPRITE_KEEP;
    if (!glyphs_on()) return SPRITE_KEEP;
    switch (sheet) {
    case S_HUD: return hud_draw(d, s);
    case S_PANELS: return card_draw(sheet, d, s);
    case S_GUIDE: return guide_draw(d, s);
    case S_RULES:   /* the "Controls" button */
        if (d->n == 4 && is_cell(d, 964, 958, 1012, 1022)) return pad_picture(s, P_OTHER, 0, 48 * 6, 64 * 6);
        return SPRITE_KEEP;
    case S_TEAMS:   /* the loading screen: what each player holds (Nunchuk, upright, sideways) */
        if (d->n == 4 && (inside(d, 474, 580, 552, 658) || inside(d, 552, 580, 630, 658) || inside(d, 474, 650, 552, 728)))
            return pad_picture(s, P_OTHER, 0, (int)(d->u1 - d->u0) * 5, (int)(d->v1 - d->v0) * 5);
        return SPRITE_KEEP;
    case S_STRAP:   /* the wrist strap's safety screen, while the game starts: nothing to strap on */
        if (d->n != 4 || d->u1 - d->u0 < 500) return SPRITE_KEEP;
        return strap_screen(s);
    case S_FONT: return font_draw(d, s);
    case S_ICONS:
        for (int kind = 0; kind < 2; kind++)
            if (d->n == 4 && is_cell(d, kind ? 168 : 86, 312, kind ? 250 : 166, 394))
                return show(s, picture(kind ? "icon settings" : "icon guide", 320, 320, paint_pad_icon, &kind));
        return SPRITE_KEEP;
    }
    return SPRITE_KEEP;
}
