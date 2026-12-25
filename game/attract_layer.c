/* The attract's 2D layer: game/attract_layer.h.
 *
 * The layer is upstream's (include/attract_2d.h: tile layer A as the arcade writes it, 8x8 characters on a 62 x 48
 * screen of 496 x 384 pixels, and its hidden scanlines). The arcade here is set to free play, as START is the coin
 * on the N64: the footer reads FREEPLAY and the blinking line PUSH START BUTTON (the arcade's own strings) in place
 * of the factory CREDIT 0/3 and INSERT COIN(S). Drawn as runs of characters that follow each other in the atlas, each
 * one rectangle copied 1:1 from the atlas stored at half size (4x4 a character: tools/scene/convert_attract_2d.py),
 * so the whole 496x384 layer is 248x192 at (LAYER_X, LAYER_Y): whole pixels, inside the title-safe area; stretched
 * with the picture at sizes other than 320x240 (screen2d_mode). */
#include <libdragon.h>
#include <string.h>
#include "attract_layer.h"
#include "screen2d.h"
#include "game_settings.h"
#include "attract_2d.h"         /* upstream's include/attract_2d.h (with the generated attract_2d_data.h) */

enum { CELL = 4, LAYER_X = (320 - 62 * CELL) / 2, LAYER_Y = (240 - 48 * CELL) / 2 };

static nm_a2d_t layer;
static void put_text(nm_a2d_t *l, const char *text, uint32_t at);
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

static int trials;
void attract_layer_begin(unsigned course, const nm_race_record_t *records, int time_trials) {
    trials = time_trials;
    if (records) {
        memcpy(shown, records, sizeof shown);
        for (unsigned i = 0; i < 24; ++i) shown[i].name = __builtin_bswap32(shown[i].name);
        records = shown;
    }
    nm_a2d_phase2(&layer, course, records, game_country() & 1u, 0u);   /* 53e59a & 1: the demo's Japanese text */
    free_play(0, 0);
}

void attract_layer_tick(unsigned phase, uint32_t counter, int last) {
    if (phase >= 3 && phase <= 5) {
        nm_a2d_cinematic(&layer, phase, counter, last);
        if (trials && phase == 5 && !last) {   /* left of the ranking's sign */
            put_text(&layer, "TIME", 0x1000000u + 2u * 6 + 128u * 1);
            put_text(&layer, "TRIAL", 0x1000000u + 2u * 5 + 128u * 5);
        }
    }
    else if (phase == 6 || phase == 7) nm_a2d_demo(&layer, phase, counter);
    else return;
    free_play(phase == 3 || phase == 5 || phase == 7, counter);
}

/* A run of characters: n atlas tiles from `slot`, rows [t0, t0 + h) of their 8, at screen column `col`, row `row`. */
typedef struct { uint16_t slot; uint8_t n, col, row, t0, h; } run_t;

static void draw_layer(const nm_a2d_t *l);
void attract_layer_draw(void) { draw_layer(&layer); }

/* The characters its font lacks (tools/scene/extra_font.py, in this order: in the atlas from tile row 48 on, 16 of 2x3
 * tiles a row): their tiles' words are their own slots, over every word the arcade's hold. */
static const char extras[] = "abcdefghijklmnopqrstuvwxyz()!&?:/#+<>4";
enum { EXTRA_WORD = 0x7800 };
static int slot_of(uint16_t word) { return (word & 0x7800) == EXTRA_WORD ? word & 0x7ff : nm_a2d_slot(word); }
static void put_text(nm_a2d_t *l, const char *text, uint32_t at) {
    for (; *text; ++text, at += 4) {
        const char *extra = strchr(extras, *text);
        if (!extra) { nm_a2d_char(l, *text == '[' ? '#' : *text == ']' ? '$' : (uint8_t)*text, at); continue; }
        const unsigned i = (unsigned)(extra - extras), first = (48 + i / 16 * 3) * 32 + i % 16 * 2;
        for (unsigned k = 0; k < 6; ++k) *nm_a2d_cell(l, at + 128 * (k / 2) + 2 * (k & 1)) = (uint16_t)(EXTRA_WORD | (first + k / 2 * 32 + (k & 1)));
    }
}

/* A word in the arcade's own characters (its font, as the footer's), centred across the screen at character row
 * `row` (each 3 rows tall; PAUSE at 22 is about the middle); the layer is rewritten only when the word changes. */
void attract_layer_text(const char *word, unsigned row) {
    static nm_a2d_t text;
    static const char *written;
    if (word != written) {
        memset(&text, 0, sizeof text);
        put_text(&text, word, 0x1000000u + 2u * (31u - (unsigned)strlen(word)) + 128u * row);
        written = word;
    }
    draw_layer(&text);
}

static nm_a2d_t text_now;   /* written anew by each of the two below */
void attract_layer_lines(const char *const *words, const uint8_t *rows, unsigned count) {
    nm_a2d_t *const text = &text_now;
    memset(text, 0, sizeof *text);
    for (unsigned i = 0; i < count; ++i)
        if (words[i]) put_text(text, words[i], 0x1000000u + 2u * (31u - (unsigned)strlen(words[i])) + 128u * rows[i]);
    draw_layer(text);
}

void attract_layer_corner(const char *word, int right) {
    nm_a2d_t *const text = &text_now;
    memset(text, 0, sizeof *text);
    put_text(text, word, 0x1000000u + 128u * 45 + (right ? 2u * (62u - 2u * (unsigned)strlen(word)) : 0));
    draw_layer(text);
}

static void draw_layer(const nm_a2d_t *l) {
    const screen2d_part_t *p = screen2d_part(&atlas, 0);
    if (!p) return;
    /* The ranking is hundreds of runs: each atlas row of 32 tiles (128x4 RGBA16) is loaded once and
     * all its runs drawn from it, not one load per run (a blit each: the high scores' lag). */
    enum { RUNS = 48 * 62 + 62 };      /* one tile a run at worst; two pieces only in the row the hidden lines sit inside */
    run_t *const runs = malloc(RUNS * sizeof *runs);   /* for this call: no screen but the attract's and the ranking's holds them */
    assert(runs);
    static uint8_t used[256];
    unsigned count = 0;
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
            const int slot = slot_of(l->tiles[row * 64 + col]);
            if (slot < 0) { ++col; continue; }
            unsigned n = 1;
            while (col + n < 62 && (unsigned)slot % 32u + n < 32u &&
                   slot_of(l->tiles[row * 64 + col + n]) == slot + (int)n) ++n;
            for (unsigned k = 0; k < npieces && count < RUNS; ++k) {
                runs[count++] = (run_t){ (uint16_t)slot, (uint8_t)n, (uint8_t)col, (uint8_t)row,
                                         (uint8_t)pieces[k][0], (uint8_t)pieces[k][1] };
                used[(unsigned)slot / 32u] = 1;
            }
            col += n;
        }
    }
    if (!count) { free(runs); return; }
    screen2d_mode(1);
    const int whole_size = display_get_width() == 320 && display_get_height() == 240;
    const unsigned strips = (unsigned)p->image.height / CELL, pitch = (unsigned)p->image.width * 2;
    for (unsigned strip = 0; strip < strips && strip < 256; ++strip) {
        if (!used[strip]) continue;
        used[strip] = 0;
        rdpq_tex_upload_sub(TILE0, &p->image, NULL, 0, (int)strip * CELL, p->image.width, (int)(strip + 1) * CELL);
        unsigned next = 0;   /* tiles 1..7 in turn: rewriting the tile the last rectangle used costs a sync */
        for (unsigned i = 0; i < count; ++i) {
            const run_t *r = &runs[i];
            if (r->slot / 32u != strip) continue;
            /* The run's arcade rows [t0, t0 + h) of 8 as rows of its 4. */
            const unsigned t0 = r->t0 / 2u, t1 = (r->t0 + r->h + 1u) / 2u;
            if (t1 <= t0) continue;
            const rdpq_tile_t tile = (rdpq_tile_t)(TILE1 + next); next = (next + 1) % 7u;
            rdpq_set_tile(tile, FMT_RGBA16, (int)((r->slot % 32u) * CELL * 2 + t0 * pitch), (int)pitch, NULL);
            rdpq_set_tile_size(tile, 0, 0, r->n * CELL, (int)(t1 - t0));
            const int x = LAYER_X + r->col * CELL, y = LAYER_Y + r->row * CELL + (int)t0, w = r->n * CELL, h = (int)(t1 - t0);
            if (whole_size) rdpq_texture_rectangle(tile, x, y, x + w, y + h, 0, 0);
            else rdpq_texture_rectangle_scaled(tile, screen2d_x(x), screen2d_y(y), screen2d_x(x + w), screen2d_y(y + h), 0, 0, w, h);
        }
    }
    free(runs);
}
