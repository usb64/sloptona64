/* 2D screens: game/screen2d.h. */
#include <string.h>
#include "screen2d.h"

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

int screen2d_load(screen2d_t *s, const char *path) {
    memset(s, 0, sizeof *s);
    int size;
    uint8_t *file = asset_load(path, &size);
    if (!file || size < 10 || memcmp(file, "T2D1", 4)) {
        debugf("SCREEN2D %s: not a T2D1 file\n", path);
        free(file);
        return 0;
    }
    const unsigned count = be16(file + 4), data_count = be16(file + 6);
    uint32_t body = 10 + 14 * count + 2 * data_count;
    body += (8 - body % 8) % 8;
    if (body > (uint32_t)size || !count) { free(file); return 0; }
    s->parts = malloc(count * sizeof *s->parts);
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *r = file + 10 + 14 * i;
        screen2d_part_t *p = &s->parts[i];
        const unsigned w = be16(r + 6), h = be16(r + 8);
        const uint32_t offset = be32(r + 10);
        if (body + offset + 2 * w * h > (uint32_t)size) { free(s->parts); free(file); return 0; }
        p->role = r[0];
        p->x = (int16_t)be16(r + 2);
        p->y = (int16_t)be16(r + 4);
        p->image = surface_make_linear(file + body + offset, FMT_RGBA16, w, h);
    }
    s->file = file;
    s->count = count;
    s->data_count = data_count;
    s->data = (const int16_t *)(file + 10 + 14 * count);   /* big-endian, as the CPU reads it */
    data_cache_hit_writeback(file, size);
    return 1;
}

void screen2d_free(screen2d_t *s) {
    if (!s->file) return;
    rspq_wait();
    free(s->parts);
    free(s->file);
    memset(s, 0, sizeof *s);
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
        rdpq_tex_blit(&p->image, x, y, &(rdpq_blitparms_t){ .s0 = s0, .t0 = t0, .width = w, .height = h });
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
            rdpq_tex_blit(&p->image, x, y, &(rdpq_blitparms_t){ .s0 = s0, .t0 = row, .width = w, .height = 1 });
        }
    }
}

void screen2d_draw_scaled(const screen2d_t *s, unsigned role, float cx, float cy, float scale) {
    for (unsigned i = 0; i < s->count; ++i) {
        const screen2d_part_t *p = &s->parts[i];
        if (p->role != role) continue;
        rdpq_tex_blit(&p->image, cx, cy, &(rdpq_blitparms_t){
            .cx = p->image.width / 2, .cy = p->image.height / 2, .scale_x = scale, .scale_y = scale });
    }
}

const screen2d_part_t *screen2d_part(const screen2d_t *s, unsigned role) {
    for (unsigned i = 0; i < s->count; ++i) if (s->parts[i].role == role) return &s->parts[i];
    return NULL;
}
