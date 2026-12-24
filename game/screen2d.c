/* 2D screens: game/screen2d.h. */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "screen2d.h"
#include "game_settings.h"

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* Each part in its own buffer, read from the file in turn: a whole screen (the results' 940 KiB) needs no
 * single block that large, which after a long race the heap may no longer have in one piece. */
int screen2d_load(screen2d_t *s, const char *path) {
    memset(s, 0, sizeof *s);
    int size = 0;
    FILE *f = asset_fopen(path, &size);
    uint8_t head[10];
    if (!f || fread(head, 1, sizeof head, f) != sizeof head || memcmp(head, "T2D1", 4)) {
        debugf("SCREEN2D %s: not a T2D1 file\n", path);
        if (f) fclose(f);
        return 0;
    }
    const unsigned count = be16(head + 4), data_count = be16(head + 6);
    uint32_t body = 10 + 14 * count + 2 * data_count;
    body += (8 - body % 8) % 8;
    if (body > (uint32_t)size || !count) { fclose(f); return 0; }
    /* The header, the part records and the data table (small); s->file also marks the screen loaded. */
    s->file = malloc(body);
    memcpy(s->file, head, sizeof head);
    s->parts = calloc(count, sizeof *s->parts);
    s->count = count;
    int ok = fread(s->file + sizeof head, 1, body - sizeof head, f) == body - sizeof head;
    uint32_t at = 0;   /* the read position past the body */
    for (unsigned i = 0; ok && i < count; ++i) {
        const uint8_t *r = s->file + 10 + 14 * i;
        screen2d_part_t *p = &s->parts[i];
        const unsigned w = be16(r + 6), h = be16(r + 8);
        const uint32_t offset = be32(r + 10), bytes = 2 * w * h;
        if (body + offset + bytes > (uint32_t)size) { ok = 0; break; }
        p->role = r[0];
        p->x = (int16_t)be16(r + 2);
        p->y = (int16_t)be16(r + 4);
        if (offset < at) {   /* the picture of a part before it */
            unsigned j = 0;
            while (j < i && (be32(s->file + 10 + 14 * j + 10) != offset || s->parts[j].image.width != w || s->parts[j].image.height != h)) ++j;
            if (j == i) { ok = 0; break; }
            p->image = s->parts[j].image;
            continue;
        }
        void *pixels = malloc(bytes);
        if (!pixels) { debugf("SCREEN2D %s: no memory for part %u (%lu bytes)\n", path, i, (unsigned long)bytes); ok = 0; break; }
        p->image = surface_make_linear(pixels, FMT_RGBA16, w, h);
        /* asset_fopen's files read forward only: the converters write the parts back to back, in order. */
        ok = offset == at && fread(pixels, 1, bytes, f) == bytes;
        at = offset + bytes;
        data_cache_hit_writeback(pixels, bytes);
    }
    fclose(f);
    if (!ok) { debugf("SCREEN2D %s: not loaded\n", path); screen2d_free(s); return 0; }
    s->data_count = data_count;
    s->data = (const int16_t *)(s->file + 10 + 14 * count);   /* big-endian, as the CPU reads it */
    return 1;
}

void screen2d_free(screen2d_t *s) {
    if (!s->file) return;
    rspq_wait();
    uint32_t at = 0;
    for (unsigned i = 0; i < s->count; ++i) {   /* each picture where it was loaded: the parts after share it */
        const uint32_t offset = be32(s->file + 10 + 14 * i + 10);
        if (i && offset < at) continue;
        free(s->parts[i].image.buffer);
        at = offset + 1;
    }
    free(s->parts);
    free(s->file);
    memset(s, 0, sizeof *s);
}

/* The picture's size over the 320x240 the art is laid out for. */
static int whole_size(void) { return display_get_width() == 320 && display_get_height() == 240; }
int screen2d_x(int x) { return (int)lrintf(x * (display_get_width() / 320.0f)); }
int screen2d_y(int y) { return (int)lrintf(y * (display_get_height() / 240.0f)); }

void screen2d_mode(int transparent) {
    if (whole_size()) { rdpq_set_mode_copy(transparent); return; }
    rdpq_set_mode_standard();
    rdpq_mode_filter(settings.unfiltered ? FILTER_POINT : FILTER_BILINEAR);
    if (transparent) rdpq_mode_alphacompare(128);
}

void screen2d_blit(const surface_t *image, int x, int y, int s0, int t0, int w, int h) {
    rdpq_blitparms_t p = { .s0 = s0, .t0 = t0, .width = w, .height = h };
    if (whole_size()) { rdpq_tex_blit(image, x, y, &p); return; }
    /* Both edges on whole pixels: parts that touch still do. */
    const int x0 = screen2d_x(x), y0 = screen2d_y(y), x1 = screen2d_x(x + w), y1 = screen2d_y(y + h);
    if (x1 <= x0 || y1 <= y0) return;
    p.scale_x = (float)(x1 - x0) / w; p.scale_y = (float)(y1 - y0) / h; p.filtering = !settings.unfiltered;
    rdpq_tex_blit(image, x0, y0, &p);
}

void screen2d_darken(uint8_t a) {
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(RGBA32(0, 0, 0, a));
    rdpq_fill_rectangle(0, 0, display_get_width(), display_get_height());
}

void screen2d_draw(const screen2d_t *s, unsigned role, int dx, int dy) {
    for (unsigned i = 0; i < s->count; ++i) {
        const screen2d_part_t *p = &s->parts[i];
        if (p->role != role) continue;
        int x = p->x + dx, y = p->y + dy, s0 = 0, t0 = 0, w = p->image.width, h = p->image.height;
        if (x < 0) { s0 = -x; w += x; x = 0; }
        if (y < 0) { t0 = -y; h += y; y = 0; }
        if (x + w > 320) w = 320 - x;
        if (y + h > 240) h = 240 - y;
        if (w <= 0 || h <= 0) continue;
        screen2d_blit(&p->image, x, y, s0, t0, w, h);
    }
}

void screen2d_draw_wiped(const screen2d_t *s, unsigned role, int dx, int dy, int shift) {
    if (!shift) { screen2d_draw(s, role, dx, dy); return; }
    for (unsigned i = 0; i < s->count; ++i) {
        const screen2d_part_t *p = &s->parts[i];
        if (p->role != role) continue;
        for (int row = 0; row < p->image.height; ++row) {
            const int y = p->y + dy + row;
            if (y < 0 || y >= 240) continue;
            int x = p->x + dx + (y & 1 ? -shift : shift), s0 = 0, w = p->image.width;
            if (x < 0) { s0 = -x; w += x; x = 0; }
            if (x + w > 320) w = 320 - x;
            if (w <= 0) continue;
            screen2d_blit(&p->image, x, y, s0, row, w, 1);
        }
    }
}

void screen2d_draw_scaled(const screen2d_t *s, unsigned role, float cx, float cy, float scale) {
    const float kx = display_get_width() / 320.0f, ky = display_get_height() / 240.0f;
    for (unsigned i = 0; i < s->count; ++i) {
        const screen2d_part_t *p = &s->parts[i];
        if (p->role != role) continue;
        rdpq_tex_blit(&p->image, cx * kx, cy * ky, &(rdpq_blitparms_t){
            .cx = p->image.width / 2, .cy = p->image.height / 2, .scale_x = scale * kx, .scale_y = scale * ky });
    }
}

const screen2d_part_t *screen2d_part(const screen2d_t *s, unsigned role) {
    for (unsigned i = 0; i < s->count; ++i) if (s->parts[i].role == role) return &s->parts[i];
    return NULL;
}
