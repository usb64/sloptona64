/* The attract's 2D layer: game/attract_layer.h.
 *
 * The layer is upstream's (include/attract_2d.h: tile layer A as the arcade writes it, 8x8 characters on a 62 x 48
 * screen of 496 x 384 pixels, and its hidden scanlines). The arcade here is set to free play, as START is the coin
 * on the N64: the footer reads FREEPLAY and the blinking line PUSH START BUTTON (the arcade's own strings) in place
 * of the factory CREDIT 0/3 and INSERT COIN(S). Drawn as runs of characters that follow each other in the atlas, each
 * one rectangle scaled to the N64's screen (bilinear). */
#include <libdragon.h>
#include <string.h>
#include "attract_layer.h"
#include "screen2d.h"
#include "attract_2d.h"         /* upstream's include/attract_2d.h (with the generated attract_2d_data.h) */

#define K (320.0f / 496.0f)
#define CROP ((384.0f * K - 240.0f) / 2.0f)

static nm_a2d_t layer;
static screen2d_t atlas;

int attract_layer_load(void) {
    if (atlas.file) return 1;
    return screen2d_load(&atlas, "rom:/attract2d.t2d");
}

/* The footer and the line in free play (overwriting what the factory settings wrote). */
static void free_play(int line, uint32_t counter) {
    nm_a2d_string(&layer, "            ", 0x1001608u);
    nm_a2d_string(&layer, nm_a2d_text_free_play, 0x1001608u);
    if (line) nm_a2d_string(&layer, counter & 8u ? nm_a2d_text_push_start : nm_a2d_text_blank_line, 0x1001318u);
}

/* The records as the layer reads them: nm_a2d_record copies a name's word to its string as bytes, the first
 * character the lowest byte as on the little-endian Dreamcast; the N64's order is the other way round. */
static nm_race_record_t shown[24];

void attract_layer_begin(unsigned course, const nm_race_record_t *records) {
    if (records) {
        memcpy(shown, records, sizeof shown);
        for (unsigned i = 0; i < 24; ++i) shown[i].name = __builtin_bswap32(shown[i].name);
        records = shown;
    }
    nm_a2d_phase2(&layer, course, records, GAME_COUNTRY & 1u, 0u);   /* 53e59a & 1: the demo's Japanese text */
    free_play(0, 0);
}

void attract_layer_tick(unsigned phase, uint32_t counter, int last) {
    if (phase >= 3 && phase <= 5) nm_a2d_cinematic(&layer, phase, counter, last);
    else if (phase == 6 || phase == 7) nm_a2d_demo(&layer, phase, counter);
    else return;
    free_play(phase == 3 || phase == 5 || phase == 7, counter);
}

/* A run of characters, rows [t0, t0 + h) of its 8, at screen row `row`. */
static void run(const screen2d_part_t *p, unsigned slot, unsigned n, unsigned col, unsigned row, unsigned t0, unsigned h) {
    rdpq_tex_blit(&p->image, col * 8 * K, (row * 8 + t0) * K - CROP, &(rdpq_blitparms_t){
        .s0 = (int)(slot % 32u) * 8, .t0 = (int)(slot / 32u) * 8 + (int)t0, .width = (int)n * 8, .height = (int)h,
        .scale_x = K, .scale_y = K });
}

static void draw_layer(const nm_a2d_t *l);
void attract_layer_draw(void) { draw_layer(&layer); }

/* A word in the arcade's own characters (its font, as the footer's), centred across the screen at character row
 * `row` (each 3 rows tall; PAUSE at 22 is about the middle); the layer is rewritten only when the word changes. */
void attract_layer_text(const char *word, unsigned row) {
    static nm_a2d_t text;
    static const char *written;
    if (word != written) {
        memset(&text, 0, sizeof text);
        nm_a2d_string(&text, word, 0x1000000u + 2u * (31u - (unsigned)strlen(word)) + 128u * row);
        written = word;
    }
    draw_layer(&text);
}

static void draw_layer(const nm_a2d_t *l) {
    const screen2d_part_t *p = screen2d_part(&atlas, 0);
    if (!p) return;
    rdpq_set_mode_standard();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_alphacompare(1);
    const unsigned hidden_first = l->hidden_first, hidden_end = l->hidden_end;
    for (unsigned row = 0; row < 48; ++row) {
        /* The line table's hidden scanlines (the ranking's reveal): the row's visible pieces. */
        unsigned pieces[2][2], npieces = 0;
        const unsigned top = row * 8, bottom = top + 8;
        if (hidden_first >= hidden_end || bottom <= hidden_first || top >= hidden_end) {
            pieces[npieces][0] = 0; pieces[npieces++][1] = 8;
        } else {
            if (hidden_first > top) { pieces[npieces][0] = 0; pieces[npieces++][1] = hidden_first - top; }
            if (hidden_end < bottom) { pieces[npieces][0] = hidden_end - top; pieces[npieces++][1] = bottom - hidden_end; }
        }
        if (!npieces) continue;
        unsigned col = 0;
        while (col < 62) {
            const int slot = nm_a2d_slot(l->tiles[row * 64 + col]);
            if (slot < 0) { ++col; continue; }
            unsigned n = 1;
            while (col + n < 62 && (unsigned)slot % 32u + n < 32u &&
                   nm_a2d_slot(l->tiles[row * 64 + col + n]) == slot + (int)n) ++n;
            for (unsigned k = 0; k < npieces; ++k) run(p, (unsigned)slot, n, col, row, pieces[k][0], pieces[k][1]);
            col += n;
        }
    }
}
