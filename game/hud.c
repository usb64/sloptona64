/* The race HUD: upstream's native HUD (include/hud.h: what the arcade's HUD
 * shows each tick, from the race) and its layout (include/render/ui/hud_draw.h:
 * the list of sprites placed in the arcade's 496x384), drawn with rdpq from
 * the HUD art upstream's tools/prepare_hud.py extracts from your ROM set.
 *
 * The sheets are the Dreamcast's twiddled 4-bit textures; they are untwiddled
 * into linear CI4 at load with upstream's own texel function. Each sprite is
 * a texture rectangle drawn from a copy reduced to its size on screen
 * (small_sprite), 1:1 on whole pixels, in the title-safe area (HUD_K); turned ones (the map
 * markers, the needle) two triangles from the sheet, point sampled, with the
 * palette bank of its sheet. Not yet: the CONDITION panel's translucent
 * background. */
#include <libdragon.h>
#include "rint.h"
#include <string.h>
#include "hud_game.h"
#include "hud_scene.h"
#include "render.h"
#include "game_settings.h"
/* The HUD's tables by the country (game_country): the build's own (hud_data.h) or the Japanese board's (hud_data_jp.h, from
 * its header: Makefile). The names upstream's layout reads stand for the ones in use. */
#include "hud_data.h"
#include "hud_data_jp.h"
_Static_assert(sizeof nm_hud_sprites == sizeof nm_hud_sprites_jp, "the same sprites in both");
_Static_assert(NM_HUD_SHEET_BANKS, "a palette bank a sheet");
static int japanese;
static const nm_hud_sprite_t *sprite_table(void) { return japanese ? nm_hud_sprites_jp : nm_hud_sprites; }
static const uint16_t (*sheet_table(void))[2] { return japanese ? nm_hud_sheets_jp : nm_hud_sheets; }
static const uint8_t *bank_table(void) { return japanese ? nm_hud_sheet_banks_jp : nm_hud_sheet_banks; }
static int reverse_x(void) { return japanese ? NM_HUD_REVERSE_X_JP : NM_HUD_REVERSE_X; }
#define nm_hud_sprites sprite_table()
#define nm_hud_sheets sheet_table()
#define nm_hud_sheet_banks bank_table()
#define NM_HUD_REVERSE_X reverse_x()
#include "render/ui/hud_draw.h"
#include <t3d/t3d.h>

static struct seat { nm_hud_t hud; nm_hud_race_t race; nm_hud_cars_t cars; } seats[2], *seat = seats;   /* hud_seat */
#define hud (seat->hud)
#define hud_race (seat->race)
#define hud_cars (seat->cars)
void hud_seat(unsigned driver) { seat = &seats[driver]; }
static surface_t sheets[NM_HUD_SHEET_COUNT];
static uint16_t *tlut;          /* NM_HUD bank count x 16 colours, RGBA5551 */
static unsigned banks;
static int loaded;

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* Reduced copies (small_sprite) gone: another size, other art. */
static void small_free(void);

int hud_country(void) {
    const int want = game_country() == 1;
    if (loaded && japanese == want) return 1;
    japanese = want;
    loaded = 0;
    small_free();
    const char *const root = japanese ? "rom:/jp/" : "rom:/";
    char path[128];
    /* Palettes: "DPAL", the count, ARGB8888 little-endian, 16 a bank. */
    snprintf(path, sizeof path, "%shud/hud.dp", root);
    int size;
    uint8_t *pal = asset_load(path, &size);
    if (!pal || le32(pal) != 0x4c415044) { debugf("HUD no palette\n"); return 0; }
    const unsigned colours = le32(pal + 4);
    banks = colours / 16;
    if (!tlut) tlut = malloc_uncached_aligned(16, colours * 2 + 16);   /* the same number in both */
    for (unsigned i = 0; i < colours; ++i) {
        const uint32_t c = le32(pal + 8 + 4 * i);
        const unsigned a = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
        tlut[i] = (uint16_t)((r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | (a >= 128));
    }
    free(pal);
    for (unsigned i = 0; i < NM_HUD_SHEET_COUNT; ++i) {
        const unsigned w = nm_hud_sheets[i][0], h = nm_hud_sheets[i][1];
        snprintf(path, sizeof path, "%shud/sheet-%u.dt", root, i);
        uint8_t *data = asset_load(path, &size);
        if (!data || (unsigned)size < 32 + w * h / 2) { debugf("HUD no sheet %u\n", i); return 0; }
        /* Kept for good, with room for either country's (one sheet is twice as high in Japan). */
        const unsigned room = sizeof(char[256 * 256 / 2]);
        uint8_t *texels = sheets[i].buffer ? sheets[i].buffer : malloc_uncached_aligned(8, i < NM_HUD_SHEET_COUNT - 1 ? room : room / 4);
        assertf(w * h / 2 <= (i < NM_HUD_SHEET_COUNT - 1 ? room : room / 4), "HUD sheet %u: %ux%u", i, w, h);
        for (unsigned y = 0; y < h; ++y)
            for (unsigned x = 0; x < w; x += 2)
                texels[(y * w + x) / 2] = (uint8_t)(nm_hud_sheet_texel(data + 32, w, h, x, y) << 4 |
                                                    nm_hud_sheet_texel(data + 32, w, h, x + 1, y));
        free(data);
        sheets[i] = surface_make_linear(texels, FMT_CI4, w, h);
    }
    loaded = 1;
    return 1;
}

extern uint8_t nm_race_solo;   /* game/race.c: the time trial */
static void small_sprites(void);
static nm_hud_t other;      /* spectator mode: the HUD while the picture follows another car */
static int following;

void hud_race_start(const nm_race_scene_t *race, const nm_drive_params_t *math, unsigned course, unsigned manual) {
    /* Every reduced sprite now (115 KiB in all), not the first time each shows: building one mid-race cost
     * a frame up to 10 ms (a digit or a message appearing). */
    if (loaded) small_sprites();
    memset(&hud_cars, 0, sizeof hud_cars);
    hud_cars.math = math;
    hud_cars.manual = (uint8_t)manual;
    nm_hud_observe(race, &hud_race, &hud_cars);
    nm_hud_reset(&hud, &hud_race, &hud_cars);
    if (settings.multiplayer && nm_race_solo) {   /* head to head: "/2" */
        nm_hud_number(2, hud.count, 2);
        hud.count[0] = hud.count[1]; hud.count[1] = NM_HUD_BLANK;
    } else if (nm_race_solo) memset(hud.count, NM_HUD_BLANK, sizeof hud.count);   /* time trial: no "/40" field */
    hud.course = course;
    following = 0;
}

/* b1e4: the car's speed (+34) x 230.4 (28b5740), km/h, and in the USA (53e59a == 0) / 1.6, mph, rounded; its unit is the SPEED_UNIT
 * art (tools/native/prepare_hud_region.py). Three digits: a car pushed back shows 0, Superspeed's 1260 km/h 999. */
static void speed_digits(float speed, uint8_t cells[3]) {
    const float shown = speed * (game_country() == 0 ? 230.4f / 1.6f : 230.4f);
    nm_hud_number(shown < 0 ? 0 : shown > 999 ? 999 : (uint32_t)lrintf(shown), cells, 3);
}

void hud_race_tick(const nm_race_scene_t *race, uint32_t views_held, unsigned watched) {
    nm_hud_observe(race, &hud_race, &hud_cars);
    hud_race.held = views_held;
    nm_hud_tick(&hud, &hud_race, &hud_cars);
    if (nm_race_solo && !settings.multiplayer) hud.rank_drawn = 0;   /* time trial: no place */
    if (hud.speed_drawn) speed_digits(race->cars[0].car.boundary.speed * nm_race_pace.player, hud.speed);
    following = watched != 0;
    if (!following) return;
    /* Its place and speed; no lap times, nor what else is the player's own: the lap's and pit's messages, the tachometer. */
    const nm_race_car_t *car = &race->cars[watched];
    other = hud;
    other.rows = other.lap_label = other.reverse = other.pit = other.needle = 0;
    other.gear_lever = NM_HUD_BLANK; other.gear_digit = 0;
    nm_hud_number(car->rank + 1u, other.rank, 2);
    other.suffix = nm_hud_suffix(car->rank + 1u);
    speed_digits(car->car.boundary.speed * nm_race_pace.field, other.speed);
}

static void hud_sincos(uint16_t angle, float *sine, float *cosine) {
    const float a = angle * (6.28318530717958647692f / 65536.0f);
    *sine = sinf(a); *cosine = cosf(a);
}

/* Where the HUD goes: the arcade's whole 496x384 layout scaled by one factor and moved so that everything it ever
 * draws (arcade x 24..487: the lap times' rows to the count's last digit; y 8..294: the timer to the map's foot)
 * lies in the title-safe area: nothing in a CRT's overscan, and the elements keep their sizes and spacing. */
enum { SAFE_X0 = 16, SAFE_X1 = 304, SAFE_Y0 = 12, SAFE_Y1 = 228, HUD_X0 = 24, HUD_X1 = 487, HUD_Y0 = 8 };
#define HUD_K ((float)(SAFE_X1 - SAFE_X0) / (HUD_X1 - HUD_X0))

/* Each sprite reduced once to the size it is drawn at, by averaging (4x4
 * samples a pixel; opaque where at least half the samples are), as RGBA16:
 * point sampling the arcade's art at 0.645 dropped whole rows and columns of
 * its thin strokes, which a CRT then blurs away. */
typedef struct {
    uint32_t texels;        /* physical address, rows of w; 0: not made yet */
    uint16_t w, h;
    float ox, oy;           /* its corner from the element's place, arcade pixels */
} small_t;
static small_t small[NM_HUD_SPRITE_COUNT];
static float kx = 1, ky = 1;    /* the picture's size over 320x240 (hud_resolution) */

/* ---- Two drivers: a HUD in each half of the picture (hud_draw 1 the top, 2 the bottom). ---- */
/* The arcade's elements moved to fit 120 rows: the lap and the last times on the left, the tachometer, small, with the
 * speed and the gear under them, the clock in the middle, the place on the right with the map, smaller, under it. No traffic
 * panel: it takes the map's room. */
static int halves;              /* hud_resolution */
#define SPLIT_MAP 0.75f
#define SPLIT_TACH 0.6f
enum { SPLIT_ROWS = 4 };        /* lap times shown */
static int course_map(unsigned sprite) {
    for (unsigned c = 0; c < 3; ++c) if (nm_hud_course_maps[c].player && sprite == nm_hud_course_maps[c].sprite) return 1;
    return 0;
}
static float split_size(unsigned sprite) {
    if (!halves) return 1.0f;
    if (course_map(sprite)) return SPLIT_MAP;
    return sprite == NM_HUD_TACH ? SPLIT_TACH : 1.0f;
}
/* Where the arcade's point (x, y) of an element goes; 0: not shown. rows: the lap times' in all. */
static int split_place(unsigned sprite, unsigned rows, float *x, float *y) {
    switch (sprite) {
    case NM_HUD_CONDITION_FRAME: case NM_HUD_CONDITION_LABEL: case NM_HUD_RADAR_OPPONENT: case NM_HUD_RADAR_PLAYER: return 0;
    case NM_HUD_TACH: case NM_HUD_NEEDLE:
        *x = 24 + (*x - NM_HUD_TACH_X) * SPLIT_TACH; *y = 98 + (*y - NM_HUD_TACH_Y) * SPLIT_TACH;
        return 1;
    case NM_HUD_MARKER_LEADER: case NM_HUD_MARKER_PLAYER: case NM_HUD_MARKER_SECOND: case NM_HUD_MARKER_TOP: break;
    default:
        if (split_size(sprite) != 1.0f) break;   /* a map */
        if (*y >= 184) *y -= 72;                                    /* the rolling start's banner */
        else if (*y >= 96 && *x >= 130) *y -= *y >= 144 ? 80 : 56;   /* the messages, ACCEL ON lower */
        else if (*y >= 64 && *x >= 200) { *x -= 155; *y += 54; }    /* the speed, the gear */
        else if (*y >= NM_HUD_LAP_ROW_Y && *x < 130 && rows > SPLIT_ROWS) {
            *y -= 16 * (rows - SPLIT_ROWS);
            return *y >= NM_HUD_LAP_ROW_Y;
        }
        return 1;
    }
    *x = HUD_X1 + (*x - HUD_X1) * SPLIT_MAP; *y = 54 + (*y - NM_HUD_MAP_C1_Y) * SPLIT_MAP;
    return 1;
}

/* TIME EXTENSION!! for the pictures of 192 and 240 rows: the arcade's letters, two pixels thick in eight rows, and the
 * checkered ground they stand on come out of any reduction as mud. Its letters again, five rows high. */
static const char *const EXTENSION[5] = {
    "########.##.##....##.#######......#######.##....##.########.#######.##....##.#######.##..######..##....##.##.##",
    "...##....##.###..###.##...........##.......##..##.....##....##......####..##.##......##.##....##.####..##.##.##",
    "...##....##.########.######.......######....####......##....######..##.##.##.#######.##.##....##.##.##.##.##.##",
    "...##....##.##.##.##.##...........##.......##..##.....##....##......##..####......##.##.##....##.##..####......",
    "...##....##.##....##.#######......#######.##....##....##....#######.##....##.#######.##..######..##....##.##.##",
};
enum { EXTENSION_W = 111 };
/* A sprite's texel, or 0. */
static uint16_t sprite_texel(const nm_hud_sprite_t *p, int x, int y) {
    if (x < 0 || y < 0 || x >= p->width || y >= p->height) return 0;
    const surface_t *const sheet = &sheets[p->sheet];
    const unsigned ux = p->u + (unsigned)x, uy = p->v + (unsigned)y;
    const uint8_t byte = ((const uint8_t *)sheet->buffer)[(uy * sheet->width + ux) / 2];
    return tlut[NM_HUD_SHEET_BANK(p->sheet) * 16 + (ux & 1 ? byte & 15 : byte >> 4)];
}
/* The banner in W x H pixels: its letters in the middle in the arcade's colours, a black edge round them, the ground a
 * checkerboard of the picture's own pixels. In the arcade's own picture, texel for pixel. */
static void extension_banner(const nm_hud_sprite_t *p, uint16_t *out, int W, int H) {
    const int x0 = (W - EXTENSION_W) / 2, y0 = (H - 5) / 2;
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        if (H == p->height) { out[y * W + x] = sprite_texel(p, x, y); continue; }
        int lit = 0, edge = 0;
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            const int gx = x - x0 + dx, gy = y - y0 + dy;
            if (gx < 0 || gy < 0 || gx >= EXTENSION_W || gy >= 5 || EXTENSION[gy][gx] != '#') continue;
            edge = 1;
            if (!dx && !dy) lit = 1;
        }
        uint16_t c = 1;
        if (lit) {   /* the arcade's colour there: its letters run through a gradient, column by column */
            const int at = 4 + (x - x0) * (p->width - 8) / EXTENSION_W;
            for (int d = 0; d < 12 && c == 1; ++d)
                for (int ty = 4; ty < 12 && c == 1; ++ty) {
                    const uint16_t t = sprite_texel(p, at + (d & 1 ? -(d + 1) / 2 : d / 2), ty);
                    if (t >> 11 > 8) c = t;
                }
        }
        out[y * W + x] = edge ? c : (x + y) & 1;
    }
}

static const small_t *small_sprite(unsigned sprite) {
    small_t *out = &small[sprite];
    if (out->texels) return out;
    const nm_hud_sprite_t *p = nm_hud_sprites + sprite;
    if (sprite == NM_HUD_EXTENSION) {
        const int W = ky > 1.5f ? p->width : EXTENSION_W + 8, H = ky > 1.5f ? p->height : 11;
        uint16_t *const made = malloc_uncached_aligned(64, W * H * 2);
        extension_banner(p, made, W, H);
        /* Its middle where the arcade's is. */
        *out = (small_t){ PhysicalAddr(made), W, H, (p->width - W / (HUD_K * kx)) / 2, (p->height - H / (HUD_K * ky)) / 2 };
        return out;
    }
    const float size = split_size(sprite), rx = size * HUD_K * kx / (float)p->scale, ry = size * HUD_K * ky / (float)p->scale;
    const int W = (int)ceilf(p->width * rx), H = (int)ceilf(p->height * ry);
    uint16_t *const made = malloc_uncached_aligned(64, W * H * 2), *dst = made;
    const surface_t *sheet = &sheets[p->sheet];
    const uint8_t *texels = sheet->buffer;
    const uint16_t *pal = tlut + NM_HUD_SHEET_BANK(p->sheet) * 16;
    /* Averaged over the pixel; but at the low resolution (half the arcade's) the small characters' two-pixel strokes
     * then melt into their ground (the lap times): there the pixel at its middle. */
    const float part = kx < 0.6f ? 0.7f : kx < 1 && p->width <= 24 * p->scale && p->height <= 16 * p->scale ? 0.0f : 1.0f;
    const int turned = settings.mirror && course_map(sprite);
    for (int y = 0; y < H; ++y) {
        if (y % 8 == 0) render_idle();   /* a second or so for all the sprites, at the load: the music fed on the way */
        for (int x = 0; x < W; ++x) {
            unsigned rs = 0, gs = 0, bs = 0, n = 0;
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx) {
                    int tx = (int)((x + 0.5f + (sx - 1.5f) / 4 * part) / rx), ty = (int)((y + 0.5f + (sy - 1.5f) / 4 * part) / ry);
                    if (tx >= p->width) tx = p->width - 1;
                    if (turned) tx = p->width - 1 - tx;
                    if (ty >= p->height) ty = p->height - 1;
                    const unsigned ux = p->u + tx, uy = p->v + ty;
                    const uint8_t byte = texels[(uy * sheet->width + ux) / 2];
                    const uint16_t c = pal[(ux & 1) ? byte & 15 : byte >> 4];
                    if (!(c & 1)) continue;
                    rs += c >> 11 & 31; gs += c >> 6 & 31; bs += c >> 1 & 31; ++n;
                }
            *dst++ = n >= 8 ? (uint16_t)((rs / n) << 11 | (gs / n) << 6 | (bs / n) << 1 | 1) : 0;
        }
    }
    *out = (small_t){ PhysicalAddr(made), W, H, size * p->origin_x / (float)p->scale, size * p->origin_y / (float)p->scale };
    return out;
}
static void small_sprites(void) { for (unsigned i = 0; i < NM_HUD_SPRITE_COUNT; ++i) small_sprite(i); }

/* The HUD for a w x h picture (render_resolution), before hud_race_start: its sprites, made here for that size and kept,
 * so before the race is loaded: after it they lay in the middle of the heap. */
void hud_resolution(unsigned w, unsigned h, int two) {
    if (kx != w / 320.0f || ky != h / 240.0f || halves != two) {
        kx = w / 320.0f; ky = h / 240.0f; halves = two;
        small_free();
    }
    if (loaded) small_sprites();
}
static void small_free(void) {
    rspq_wait();    /* the last frame may still draw them */
    for (unsigned i = 0; i < NM_HUD_SPRITE_COUNT; ++i) {
        if (small[i].texels) free_uncached(VirtualUncachedAddr(small[i].texels));
        small[i].texels = 0;
    }
}

/* The unturned sprites (nearly all of the HUD, 60 to 80 a frame) as raw RDP commands (plan row 73), four bands of a
 * sprite in one tiny3d command (t3d_rdp_send, of patches/tiny3d): rdpq_tex_upload_sub and
 * rdpq_texture_rectangle_scaled for each cost more than all the rest of the HUD's drawing. */
enum { BAND_WORDS = 14, SEND_WORDS = T3D_RDP_SEND_MAX / BAND_WORDS * BAND_WORDS };
static uint32_t words[SEND_WORDS];
static unsigned word_count;
static void bands_send(void) { if (word_count) t3d_rdp_send(words, word_count); word_count = 0; }
/* rdpq does not know what the bands use: its next commands need the syncs. */
static void bands_done(void) {
    if (!word_count) return;
    bands_send();
    rdpq_sync_pipe(); rdpq_sync_tile(); rdpq_sync_load();
}

/* A whole sprite with its corner at (x, y), 1:1, in bands of rows that fit TMEM; what lies left of or above the
 * screen is left out (a rectangle has no negative coordinates), the rest is the scissor's. */
static void sprite_rects(const small_t *sm, int x, int y) {
    const unsigned pitch = (sm->w * 2 + 7) & ~7u, rows = 4096 / pitch;
    const int left = x < 0 ? -x : 0;
    if (left >= sm->w || x >= (int)(320 * kx)) return;
    for (unsigned r = y < 0 ? -y : 0; r < sm->h; r += rows) {
        const int n = sm->h - r < rows ? sm->h - r : rows, top = y + (int)r;
        if (top >= (int)(240 * ky)) return;
        if (word_count == SEND_WORDS) bands_send();
        uint32_t *w = words + word_count;
        word_count += BAND_WORDS;
        w[0] = 0xe8000000; w[1] = 0;                                                       /* SYNC_TILE */
        w[2] = 0xe6000000; w[3] = 0;                                                       /* SYNC_LOAD */
        w[4] = 0xfd000000 | FMT_RGBA16 << 19 | (sm->w - 1); w[5] = sm->texels;             /* SET_TEXTURE_IMAGE */
        w[6] = 0xf5000000 | FMT_RGBA16 << 19 | (pitch / 8) << 9; w[7] = 1u << 19 | 1u << 9;   /* SET_TILE 0, clamped */
        w[8] = 0xf4000000 | r << 2; w[9] = (sm->w - 1u) << 14 | (r + n - 1) << 2;          /* LOAD_TILE */
        w[10] = 0xe4000000 | (uint32_t)(x + sm->w) << 14 | (uint32_t)(top + n) << 2;       /* TEXTURE_RECTANGLE */
        w[11] = (uint32_t)(x + left) << 14 | (uint32_t)top << 2;
        w[12] = (uint32_t)left << 21 | r << 5; w[13] = 1u << 26 | 1u << 10;
    }
}

/* The map with its markers and the traffic panel. */
static int guide_sprite(unsigned sprite) {
    switch (sprite) {
    case NM_HUD_CONDITION_FRAME: case NM_HUD_CONDITION_LABEL: case NM_HUD_RADAR_OPPONENT: case NM_HUD_RADAR_PLAYER:
    case NM_HUD_MARKER_LEADER: case NM_HUD_MARKER_PLAYER: case NM_HUD_MARKER_SECOND: case NM_HUD_MARKER_TOP: return 1;
    }
    return course_map(sprite);
}
/* MIRROR MODE: the panel a sprite moves in (0 the map, 1 the traffic's), whose middle it is turned about; -1: none. */
static int mirrored_in(unsigned sprite) {
    switch (sprite) {
    case NM_HUD_MARKER_LEADER: case NM_HUD_MARKER_PLAYER: case NM_HUD_MARKER_SECOND: case NM_HUD_MARKER_TOP: return 0;
    case NM_HUD_RADAR_OPPONENT: case NM_HUD_RADAR_PLAYER: return 1;
    }
    return -1;
}
/* The middle of a sprite at x, k times its size, in arcade pixels. */
static float middle(unsigned sprite, float x, float k) {
    const nm_hud_sprite_t *p = nm_hud_sprites + sprite;
    return x + k * split_size(sprite) * (p->origin_x + p->width * 0.5f) / (float)p->scale;
}

void hud_draw(unsigned half) {
    if (!loaded) return;
    if (half) hud_seat(half - 1);
    static nm_hud_quad_t quads[NM_HUD_MAX_QUADS];
    const unsigned count = nm_hud_place(following ? &other : &hud, quads, hud_sincos, 0);   /* 0: an unturned sprite by its place alone */
    rdpq_set_mode_standard();
    rdpq_mode_begin();
        rdpq_mode_alphacompare(1);
        rdpq_mode_filter(FILTER_POINT);
        rdpq_mode_combiner(RDPQ_COMBINER_TEX);
    rdpq_mode_end();
    /* The bottom half's top is no edge of the screen: no margin above. */
    const float top = half == 2 ? 125 : SAFE_Y0;
    float axis[2] = { 0, 0 };
    for (unsigned i = 0; settings.mirror && i < count; ++i) {
        const unsigned s = quads[i].sprite;
        float at[2] = { quads[i].at[0], quads[i].at[1] };
        if ((course_map(s) || s == NM_HUD_CONDITION_FRAME) && (!half || split_place(s, hud.rows, &at[0], &at[1])))
            axis[s == NM_HUD_CONDITION_FRAME] = middle(s, at[0], quads[i].turn[0]);
    }
    int tlut_mode = 0;   /* 1: the sheets' palettes are in */
    for (unsigned i = 0; i < count; ++i) {
        const nm_hud_quad_t *q = &quads[i];
        if (nm_race_solo && !half && (q->sprite == NM_HUD_BIG_SLASH || q->sprite == NM_HUD_POSITION_LABEL)) continue;
        if (settings.spectator && !settings.benchmark && guide_sprite(q->sprite)) continue;   /* the benchmark: as a race has it */
        float at[2] = { q->at[0], q->at[1] };
        if (half && !split_place(q->sprite, hud.rows, &at[0], &at[1])) continue;
        const int panel = settings.mirror ? mirrored_in(q->sprite) : -1;
        if (q->turn[0] == 1.0f && q->turn[1] == 0.0f) {
            if (panel >= 0) at[0] += 2 * (axis[panel] - middle(q->sprite, at[0], 1));
            if (tlut_mode) { rdpq_mode_tlut(TLUT_NONE); tlut_mode = 0; }
            const small_t *sm = small_sprite(q->sprite);
            sprite_rects(sm, (int)floorf((SAFE_X0 + (at[0] + sm->ox - HUD_X0) * HUD_K) * kx + 0.5f),
                             (int)floorf((top + (at[1] + sm->oy - HUD_Y0) * HUD_K) * ky + 0.5f));
            continue;
        }
        /* Turned sprites (the map's markers, the needle) and those at another size (the traffic panel's cars; the map, which the
         * arcade's START held with VR1 and another VR button makes larger or smaller): two triangles from the sheet, point
         * sampled, in bands of the rows that half of TMEM holds (the map is too high for one). */
        bands_done();
        if (!tlut_mode) {
            rdpq_mode_tlut(TLUT_RGBA16);
            rdpq_tex_upload_tlut(tlut, 0, banks * 16 > 256 ? 256 : banks * 16);
            tlut_mode = 1;
        }
        const nm_hud_sprite_t *p = nm_hud_sprites + q->sprite;
        const float sw = (float)nm_hud_sheets[q->sheet][0];
        const rdpq_texparms_t parms = { .palette = (int)NM_HUD_SHEET_BANK(q->sheet) };
        const float size = split_size(q->sprite);   /* a marker keeps its */
        /* A marker mirrored in its place is not in itself; the map stays in its place and is. */
        const int flip = settings.mirror && (panel >= 0 || course_map(q->sprite)) ? 2 : 0;
        const unsigned rows = 2048 / ((p->width / 2 + 8) & ~7u);
        for (unsigned r = 0; r < p->height; r += rows) {
            const unsigned end = r + rows < p->height ? r + rows : p->height;
            rdpq_tex_upload_sub(TILE0, &sheets[q->sheet], &parms, p->u, p->v + (int)r, p->u + p->width, p->v + (int)end);
            float v[4][5];
            for (int c = 0; c < 4; ++c) {   /* its corners: bit 0 the foot, bit 1 the right side */
                const unsigned row = c & 1 ? end : r;
                const float *const a = q->xy[c & 2], *const b = q->xy[c | 1], down = (float)row / p->height;
                float xy[2] = { a[0] + (b[0] - a[0]) * down, a[1] + (b[1] - a[1]) * down };
                if (half && q->sprite == NM_HUD_NEEDLE) split_place(NM_HUD_NEEDLE, 0, &xy[0], &xy[1]);
                else for (int k = 0; k < 2; ++k) xy[k] = at[k] + (xy[k] - q->at[k]) * size;
                if (panel >= 0) xy[0] = 2 * axis[panel] - xy[0];
                v[c][0] = (SAFE_X0 + (xy[0] - HUD_X0) * HUD_K) * kx; v[c][1] = (top + (xy[1] - HUD_Y0) * HUD_K) * ky;
                v[c][2] = q->uv[c ^ flip][0] * sw; v[c][3] = (float)(p->v + row); v[c][4] = 1.0f;
            }
            rdpq_triangle(&TRIFMT_TEX, v[0], v[1], v[3]);
            rdpq_triangle(&TRIFMT_TEX, v[0], v[3], v[2]);
        }
    }
    bands_done();
    hud_seat(0);
}
