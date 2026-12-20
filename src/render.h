#ifndef XCLOCK_TINY_RENDER_H
#define XCLOCK_TINY_RENDER_H

#include "app.h"
#include <stdint.h>

int parse_hex_color(const char *hex, uint8_t *r, uint8_t *g, uint8_t *b);
void normalize_hex_color(const char *in, char out[8], const char *fallback);
uint32_t hex_to_rgb_u32(const char *hex);

Visual *find_argb_visual(Display *d, int screen, int *out_depth,
                         XRenderPictFormat **out_fmt);

XftFont *load_clock_font(Display *d, int screen, const char *family, int size);
int alloc_xft_hex_color(Display *d, Visual *visual, Colormap cmap,
                        const char *hex, XftColor *out);

float sdf_rounded_box(float px, float py,
                      float rx, float ry, float rw, float rh,
                      float radius);

void canvas_draw_rounded_rect(uint32_t *canvas, int cw, int ch,
                              int rx, int ry, int rw, int rh,
                              float radius, uint32_t fill_rgb,
                              float fill_alpha,
                              int has_border, uint32_t border_rgb);

uint32_t pack_visual_rgb(const Visual *v, uint32_t rgb);
void blit_rgb_canvas(Display *d, Pixmap pix, GC gc, Visual *visual,
                     int depth, const uint32_t *canvas, int w, int h);

void compute_pill_metrics(Display *d, XftFont *font,
                          const char *primary_str,
                          const char *secondary_str,
                          int show_secondary,
                          PillMetrics *m);

void render_pill_background(Display *d, Pixmap pix, GC gc, Visual *visual,
                            int depth, const XRenderPictFormat *fmt,
                            int width, int height,
                            uint8_t bg_r, uint8_t bg_g, uint8_t bg_b,
                            float bg_opacity);

void draw_centered_text(Display *d, XftDraw *draw, XftColor *col,
                        XftFont *font, int rx, int ry, int rw, int rh,
                        const char *str);

void draw_truncated_text(Display *d, XftDraw *draw, XftColor *col,
                         XftFont *font, int tx, int ry, int max_w, int rh,
                         const char *str);

void refresh_pill_appearance(ClockSurface *cs, const VisualStyle *style,
                             int show_secondary, int win_x, int win_y,
                             const char *primary_str,
                             const char *secondary_str,
                             int reload_font, int reload_colors);

void draw_pill_contents(ClockSurface *cs, const char *primary_str,
                        const char *secondary_str, int show_secondary,
                        int center_secondary_xheight);

#endif
