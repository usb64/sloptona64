/* The title screen: four parts (background, logo, INSERT COIN, footer), each
 * an RGBA5551 image copied 1:1 (game/screen2d.c): the background at the N64's
 * scale, the rest at TITLE_FG inside the title-safe area (tools/scene/convert_title.py);
 * the logo moved and the prompt shown as upstream's title_pose has them. */
#include <libdragon.h>
#include "title_screen.h"
#include "screen2d.h"
#include "title.h"          /* upstream's include/title.h: title_pose */

#define TITLE_FG (216.0f / 384.0f)   /* convert_title.py FG */

static screen2d_t title;

int title_load(const char *path) {
    title_unload();
    if (!screen2d_load(&title, path)) return 0;
    if (title.data_count > 64) { title_unload(); return 0; }
    return 1;
}

void title_unload(void) { screen2d_free(&title); }

void title_draw(uint64_t tick) {
    if (!title.file) return;
    const title_pose_t pose = title_pose(title.data, title.data_count, tick);
    rdpq_set_mode_copy(false);
    screen2d_draw(&title, TITLE_STATIC, 0, 0);
    rdpq_set_mode_copy(true);   /* the rest over it, transparent where alpha is 0 */
    screen2d_draw(&title, TITLE_LOGO, (int)(pose.logo_x * TITLE_FG), 0);
    if (pose.prompt) screen2d_draw(&title, TITLE_PROMPT, 0, 0);
    if (pose.footer) screen2d_draw(&title, TITLE_FOOTER, 0, 0);
}
