/* The game's button prompts, shown for the player's own controller (prompts.c). Renderer thread. */
#pragma once
typedef struct {
    int n;                          /* vertices: 4 (a quad) or 12 (a stretched panel) */
    unsigned addr; int fmt, w, h;   /* its texture */
    float u0, v0, u1, v1;           /* the part of it shown, in texels */
    float x0, y0, x1, y1;           /* where, in eye space, at (u0, v0) and (u1, v1) */
} SpriteDraw;
typedef struct {
    unsigned tex;                   /* the picture to show instead */
    float x0, y0, x1, y1;           /* where: 0..1 is the draw's own quad */
    int page;                       /* the button font: in the control guide's explanations (glyphs_build) */
} SpriteSwap;
enum { SPRITE_KEEP, SPRITE_HIDE, SPRITE_SWAP };
int prompts_draw(const SpriteDraw *d, SpriteSwap *s);
unsigned gfx_texture_hash(unsigned addr, int fmt, int w, int h);   /* gfx.c */
void gfx_textures_changed(void);
