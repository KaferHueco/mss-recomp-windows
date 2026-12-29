/* Drawing button icons (glyphs.c) and the prompts on the screen (prompts.c). Renderer thread only, unless noted. */
#pragma once
typedef struct { float *px; int w, h; } Canvas;   /* premultiplied RGBA, 0..1 */
typedef struct { float r, g, b; } Rgb;
Canvas canvas_new(int w, int h);
unsigned char *canvas_bytes(Canvas *c, int premultiplied);   /* RGBA8, malloc'd; frees the canvas */
float text_width(const char *s, float h);
void draw_text(Canvas *c, float cx, float cy, float maxw, float h, const char *s, Rgb g);
void draw_binding(Canvas *c, float cx, float cy, float r, float maxhw, const char *b, int style);
void draw_movement(Canvas *c, float cx, float cy, float r, float maxhw, char bind[4][48], int style);
void draw_pad(Canvas *c, float cx, float cy, float w, const char *const *lit, int nlit);
void draw_bar(Canvas *c, float x0, float y0, float x1, float y1, float radius, Rgb g, float alpha);
void draw_badge(Canvas *c, float cx, float cy, float r, int kind);   /* 0: a question mark, 1: a cog */
int glyph_icon(int icon, int part);  /* the icon that does the same in this part */
int glyphs_font_cell(float u, float v);
int glyphs_on(void);                 /* player 1 has button controls: icons are redrawn */
int glyph_bindings(int part, int icon, char bind[4][48]);
int prompts_guide_part(void);        /* the control guide shows this part's page (P_*), -1: it doesn't */
int prompts_close_now(void);
