/* The title screen: four parts (background, logo, INSERT COIN, footer), each
 * an RGBA5551 image at the N64's scale, copied 1:1 (the RDP's copy mode); the
 * logo moved and the prompt shown as upstream's title_pose has them. */
#include <libdragon.h>
#include <string.h>
#include "title_screen.h"
#include "title.h"          /* upstream's include/title.h: title_pose */

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

enum { PARTS = 4 };
static uint8_t *file;
static struct { int x, y; surface_t image; } parts[PARTS];
static int16_t motion[64];
static unsigned motion_count;

int title_load(const char *path) {
    title_unload();
    int size;
    file = asset_load(path, &size);
    if (!file || memcmp(file, "T2D1", 4)) { debugf("TITLE %s: not a title file\n", path); return 0; }
    const unsigned count = be16(file + 4);
    motion_count = be16(file + 6);
    if (count != PARTS || motion_count > 64) return 0;
    const uint8_t *table = file + 10, *m = table + 14 * count;
    for (unsigned i = 0; i < motion_count; ++i) motion[i] = (int16_t)be16(m + 2 * i);
    uint32_t body = 10 + 14 * count + 2 * motion_count;
    body += (8 - body % 8) % 8;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *r = table + 14 * i;
        const unsigned role = r[0];
        if (role >= PARTS) return 0;
        parts[role].x = (int16_t)be16(r + 2); parts[role].y = (int16_t)be16(r + 4);
        parts[role].image = surface_make_linear(file + body + be32(r + 10), FMT_RGBA16, be16(r + 6), be16(r + 8));
    }
    data_cache_hit_writeback(file, size);
    return 1;
}

void title_unload(void) {
    if (!file) return;
    rspq_wait();
    free(file);
    file = NULL;
}

/* A part copied at (x, y), clipped to the screen (copy mode wants its rectangle on screen). */
static void blit(const surface_t *s, int x, int y) {
    int s0 = 0, t0 = 0, w = s->width, h = s->height;
    if (x < 0) { s0 = -x; w += x; x = 0; }
    if (y < 0) { t0 = -y; h += y; y = 0; }
    if (x + w > 320) w = 320 - x;
    if (y + h > 240) h = 240 - y;
    if (w <= 0 || h <= 0) return;
    rdpq_tex_blit(s, x, y, &(rdpq_blitparms_t){ .s0 = s0, .t0 = t0, .width = w, .height = h });
}

void title_draw(uint64_t tick) {
    if (!file) return;
    const title_pose_t pose = title_pose(motion, motion_count, tick);
    rdpq_set_mode_copy(false);
    blit(&parts[TITLE_STATIC].image, parts[TITLE_STATIC].x, parts[TITLE_STATIC].y);
    rdpq_set_mode_copy(true);   /* the rest over it, transparent where alpha is 0 */
    blit(&parts[TITLE_LOGO].image, parts[TITLE_LOGO].x + (int)(pose.logo_x * 320 / 496), parts[TITLE_LOGO].y);
    if (pose.prompt) blit(&parts[TITLE_PROMPT].image, parts[TITLE_PROMPT].x, parts[TITLE_PROMPT].y);
    if (pose.footer) blit(&parts[TITLE_FOOTER].image, parts[TITLE_FOOTER].x, parts[TITLE_FOOTER].y);
}
