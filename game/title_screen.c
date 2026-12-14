/* The title screen: three of its four parts (background, logo, footer; not INSERT COIN), each
 * an RGBA5551 image copied 1:1 (game/screen2d.c), fitted at RENDER_FIT into the
 * title-safe area, the background out to the edges (tools/scene/convert_title.py);
 * the logo moved as upstream's title_pose has it. */
#include <libdragon.h>
#include "title_screen.h"
#include "screen2d.h"
#include "title.h"          /* upstream's include/title.h: title_pose */
#include "render.h"         /* RENDER_FIT: convert_title.py FG */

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
    screen2d_draw(&title, TITLE_LOGO, (int)(pose.logo_x * RENDER_FIT), 0);
    /* not its INSERT COIN(S) (pose.prompt): the N64 is in free play, as the footer says */
    if (pose.footer) screen2d_draw(&title, TITLE_FOOTER, 0, 0);
}
