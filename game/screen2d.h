#ifndef SLOPTONA64_SCREEN2D_H
#define SLOPTONA64_SCREEN2D_H
/* 2D screens of the arcade's art at the N64's scale (T2D1 files: tools/scene/convert_title.py,
 * convert_select.py): parts of RGBA5551 pixels, each with a role and a place on the 320x240 screen. At that
 * picture size copied 1:1 by the RDP's copy mode, at another (render_resolution) stretched to it, filtered. */
#include <libdragon.h>

typedef struct {
    uint8_t role;
    int16_t x, y;
    surface_t image;
} screen2d_part_t;

typedef struct {
    uint8_t *file;
    screen2d_part_t *parts;
    unsigned count, data_count;
    const int16_t *data;    /* the file's own values (the title's motion, the select's ring anchors) */
} screen2d_t;

int screen2d_load(screen2d_t *s, const char *path);
/* Waits for the RSP and RDP to be done with it first. */
void screen2d_free(screen2d_t *s);
/* The render mode for what follows; `transparent`: pixels of alpha 0 left out. */
void screen2d_mode(int transparent);
/* `w` x `h` pixels of an image from (s0, t0), at (x, y) of the 320x240 screen; screen2d_mode first. */
void screen2d_blit(const surface_t *image, int x, int y, int s0, int t0, int w, int h);
/* A place on the 320x240 screen in the picture's pixels. */
int screen2d_x(int x);
int screen2d_y(int y);
/* The whole picture darkened towards black by `a` of 255. */
void screen2d_darken(uint8_t a);
/* Every part of `role` at its place moved by (dx, dy), clipped to the screen; screen2d_mode first. */
void screen2d_draw(const screen2d_t *s, unsigned role, int dx, int dy);
/* As screen2d_draw, line by line: even screen lines `shift` pixels to the right, odd ones to the left (the
 * arcade's row-scroll wipe). */
void screen2d_draw_wiped(const screen2d_t *s, unsigned role, int dx, int dy, int shift);
/* Every part of `role` scaled by `scale` about the screen point (cx, cy) that its centre is placed at;
 * the caller sets a standard (1-cycle) mode. */
void screen2d_draw_scaled(const screen2d_t *s, unsigned role, float cx, float cy, float scale);
/* The first part of `role`, or NULL. */
const screen2d_part_t *screen2d_part(const screen2d_t *s, unsigned role);
#endif
