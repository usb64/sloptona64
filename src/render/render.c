/* sloptona64 renderer: the arcade's course scenery, sky and objects, drawn
 * with tiny3d and rdpq (src/render/render.h).
 *
 * Scenery: the course's cells, converted from your ROM set
 * (tools/scene/convert_cells.py). Colours are the arcade's: each material
 * carries its colour ramps (64 light levels per channel, from the colour
 * translation tables) and, if textured, the luminance of each of its 16
 * texel values; a palette for any light level is computed here, as the
 * arcade's rasterizer computes each texel's colour; every face's light is
 * baked (convert_cells.py, the specular term averaged over the course's
 * views). Only the cells in the frame's draw bitmap are drawn. Behind
 * them, the sky panorama (tools/scene/convert_sky.py) at the arcade's scroll.
 * In front, the objects of the frame (cars, wheels, props:
 * tools/scene/convert_actors.py), each with its object-to-view matrix. */
#include <libdragon.h>
#include "render.h"
#include <t3d/t3d.h>
#if !defined T3D_SMALL_TRIANGLES || !defined T3D_FACE_LIGHT
#error "extern/tiny3d lacks the patches in patches/tiny3d (docs/building.md)"
#endif
#include <string.h>
#include "../platform/rint.h"
#include <malloc.h>
#include <rdpq_constants.h>
#include <rspq_constants.h>

typedef struct { uint16_t w, h, flags; const uint8_t *ramps, *texels; uint8_t sx_shift, sy_shift; } mat_rec_t;
/* A batch (convert_cells.py, SCNE): `tris` counts its quads, `steps` has a bit for each step any of them is drawn at
 * (draw_make). */
typedef struct { uint8_t kind, luma; uint16_t material, verts, tris; uint32_t vert_off; uint16_t steps, flags; } batch_rec_t;
/* Batch flags (convert_cells.py): one-sided faces, wound so that their normal faces the viewer, culled from behind as
 * the arcade's geometry board culls a face without attribute bit 17 (upstream src/runtime/geo.cpp check_culling). */
enum { BATCH_ONE_SIDED = 1, BATCH_NO_DEPTH = 2 };
enum { CHUNK_BYTES = 32 };
#ifndef SCENERY_CULL
/* render_set_mirror: the picture's left and right changed over by the projection. The faces then turn the other way round on
 * the screen, so what is culled does too. */
static int mirror;
#define SCENERY_CULL (mirror ? T3D_FLAG_CULL_FRONT : T3D_FLAG_CULL_BACK)
#define CULL_INSIDES (mirror ? T3D_FLAG_CULL_BACK : T3D_FLAG_CULL_FRONT)
#endif

enum { MAT_TEXTURED = 1, MAT_CUTOUT = 2, MAT_WRAP_S = 4, MAT_WRAP_T = 8, MAT_MIRROR_S = 16, MAT_MIRROR_T = 32,
       MAT_GLASS = 64 /* the actors' screen-checker faces: half alpha, depth not written */,
       MAT_HALF_S = 128, MAT_HALF_T = 256 /* the scenery's texels halved along s or t at load (render_set_small_textures):
                                             that coordinate shifted down 1 */,
       MAT_GLAZING = 512 /* the stands' glass, whose texture follows the camera (render_frame_t.glazing) */,
       MAT_SMALLER = 1024 /* and the two bits above: after the texels, the same halved along s, t, both (mat_smaller) */ };
/* Batch kinds (convert_cells.py): static, and static decals (faces on other
 * faces: drawn after their chunk's other batches, in decal depth mode); 1 was
 * the specular faces lit per frame, now baked; glass (the arcade's half-coverage
 * faces, untextured, alpha 0x80 in their vertices): last in their chunk, blended
 * by that alpha, depth tested but not written. */
enum { KIND_STATIC = 0, KIND_DECAL = 2, KIND_SET = 3, KIND_SET_DECAL = 4, KIND_GLASS = 5 };
/* Texture sets (kinds 3, 4): the batch's material field names a set, up to 7
 * materials whose textures share TMEM (each its own tile and palette); the
 * vertices' alpha names the tile (tiny3d's alpha-to-tile). */
#define KIND_IS_SET(k) ((k) == KIND_SET || (k) == KIND_SET_DECAL)
#define KIND_IS_DECAL(k) ((k) == KIND_DECAL || (k) == KIND_SET_DECAL)
#ifdef RENDER_STATS
unsigned render_stat_batches, render_stat_tris, render_stat_uploads;
uint64_t render_stat_time[4], render_stat_overlay;   /* actors: matrix+light, colours+palettes, submission */
#define STAT_MARK(i) do { const uint64_t n_ = get_ticks(); render_stat_time[i] += n_ - stat_t; stat_t = n_; } while (0)
#else
#define STAT_MARK(i) do { } while (0)
#endif

#ifndef RENDER_NEAR
#define RENDER_NEAR 1.0f
#endif
static const float RACE_LIGHT[3] = { -0.45f, -0.89f, -0.45f };
static const float AUTUMN_LIGHT[3] = { -0.64f, -0.42f, -0.64f };   /* from the same side, the sun low */

/* render_set_options; the counters of render_counts. */
static render_options_t opt;
static float opt_near = RENDER_NEAR, opt_far = 800.0f;
/* The free camera's distance for scenery the arcade does not show from the car's place (plan row 78). */
#ifndef RENDER_FREE_FAR
#define RENDER_FREE_FAR 200.0f
#endif
static render_counts_t counts;

static uint8_t *file;
static const uint8_t *blob;
static uint32_t nmat, nbatch, nchunk;
static float inv_scale, focus[2], center[2];
static const uint8_t *mat_table, *batch_table, *cell_table, *chunk_table, *set_table, *origin_table;
static const uint8_t *quad_steps;       /* a byte a quad, in the vertices' order: at which steps it is drawn (draw_make) */
static uint32_t nset;
static uint16_t *set_place;             /* per texture set: its first palette in static_palettes */


static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

/* Called after each long, uneven piece of a frame's work (an instance made, a cell read from the ROM) or of a load,
 * outside any block being recorded: the sound's top-up, so its buffers do not run dry (render_set_idle). */
static void (*idle_fn)(void);
void render_set_idle(void (*fn)(void)) { idle_fn = fn; }
void render_idle(void) { if (idle_fn) idle_fn(); }
static void read_fed(void *to, uint32_t size, FILE *f) {   /* fread, the sound fed on the way */
    enum { PIECE = 64 * 1024 };
    for (uint32_t at = 0; at < size; at += PIECE) {
        fread((uint8_t *)to + at, 1, size - at < PIECE ? size - at : PIECE, f);
        render_idle();
    }
}
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static float bef(const uint8_t *p) { uint32_t v = be32(p); float f; memcpy(&f, &v, 4); return f; }

/* The vertices of a scene or actor file, beside it (.vtx): their place in the ROM, for DMA. The file itself is packed
 * (Makefile) and read whole. */
static pi_addr_t vertices_rom(const char *name) {
    char path[64];
    snprintf(path, sizeof path, "%.*s.vtx", (int)(strrchr(name, '.') - name), name);
    const pi_addr_t rom = dfs_rom_addr(strncmp(path, "rom:/", 5) ? path : path + 5);
    assertf(rom, "%s: no ROM address", path);
    return rom;
}

/* A material record of a table, its ramps and texels in `data`. */
static mat_rec_t mat_read(const uint8_t *table, const uint8_t *data, uint32_t i) {
    const uint8_t *p = table + i * 16;
    return (mat_rec_t){ be16(p), be16(p + 2), be16(p + 4), data + be32(p + 8), data + be32(p + 12), p[6], p[7] };
}
static mat_rec_t mat_at(uint32_t i) { return mat_read(mat_table, blob, i); }
/* m with its texels halved along s (axes 1), t (2) or both (3), as convert_cells.py stored them. */
static mat_rec_t mat_smaller(mat_rec_t m, unsigned axes) {
    const unsigned size = m.w * m.h / 2u;
    m.texels += size + (axes > 1 && m.flags & MAT_SMALLER ? size / 2 : 0) + (axes > 2 && m.flags & MAT_SMALLER << 1 ? size / 2 : 0);
    if (axes & 1) { m.w /= 2; m.flags |= MAT_HALF_S; }
    if (axes & 2) { m.h /= 2; m.flags |= MAT_HALF_T; }
    return m;
}
static batch_rec_t batch_at(uint32_t i) {
    const uint8_t *p = batch_table + i * 16;
    return (batch_rec_t){ p[0], p[1], be16(p + 2), be16(p + 4), be16(p + 6), be32(p + 8), be16(p + 12), be16(p + 14) };
}

/* The scene's vertices, in cell order, are read a cell at a time (cell_load): where the ROM has them, a quad in QUAD_ROM
 * bytes, and the first's offset (batch_rec_t.vert_off counts from the blob, whose end they were, 64 bytes a quad). */
enum { QUAD_ROM = 44 };
enum { GROUP = 8 };   /* the quads drawn or left out together, by a box (group_t); convert_cells.py's too */
static pi_addr_t scene_rom;
static uint32_t scene_first;

/* Squares of the course (convert_cells.py zones; Beginner's alone, plan row 181): while a race's camera is in one, the groups of
 * quads (group_t) that are not drawn as elsewhere: a bit a quad for those left out, being hidden from there, and for those
 * with depth that need none and are drawn after their chunk's others that have none. */
typedef struct { uint32_t length; float lo[3], hi[3], ahead[3], turned; uint8_t groups[]; } zone_t;
static const uint8_t *zones, *zones_end;   /* in the scene file */
static const zone_t *zone_now;             /* whose groups zone_out and zone_early hold; NULL: none */
static uint8_t *zone_out, *zone_early;
static unsigned zone_groups;
/* The groups of batches i to end - 1. */
static unsigned groups_of(uint32_t i, uint32_t end) {
    unsigned groups = 0;
    for (; i < end; ++i) groups += (batch_at(i).tris + GROUP - 1u) / GROUP;
    return groups;
}
static void zones_load(const uint8_t *at) {
    zones = at + 4; zones_end = zones + be32(at);
    zone_now = NULL; zone_out = zone_early = NULL;
    if (zones == zones_end) return;
    zone_groups = groups_of(0, nbatch);
    zone_out = calloc(2, zone_groups);
    if (zone_out) zone_early = zone_out + zone_groups; else zones = zones_end;   /* no memory: everything drawn */
}
/* Whether the view (its matrix, its eye) is one the square's pictures were taken from: a car thrown about or off the road
 * sees what they did not. */
static int zone_holds(const zone_t *z, const float m[12], const float eye[3]) {
    for (int a = 0; a < 3; ++a) if (!(eye[a] >= z->lo[a] && eye[a] <= z->hi[a])) return 0;
    return m[2] * z->ahead[0] + m[5] * z->ahead[1] + m[8] * z->ahead[2] >= z->turned;
}
static int zone_find(const float m[12], const float eye[3]) {
    if (zone_now && zone_holds(zone_now, m, eye)) return 1;
    for (const uint8_t *at = zones; at < zones_end; at += sizeof(zone_t) + ((const zone_t *)at)->length) {
        const zone_t *const z = (const zone_t *)at;
        if (!zone_holds(z, m, eye)) continue;
        zone_now = z;
        memset(zone_out, 0, 2 * zone_groups);
        unsigned g = 0;
        for (uint32_t i = 0; i + 3 <= z->length; i += 3) {
            g += z->groups[i];
            if (g >= zone_groups) break;
            zone_out[g] |= z->groups[i + 1]; zone_early[g] |= z->groups[i + 2];
        }
        return 1;
    }
    return 0;
}

static void load_scene(const char *name) {
    int bytes = 0;
    FILE *const scene_file = asset_fopen(name, &bytes);
    setvbuf(scene_file, NULL, _IONBF, 0);
    const uint32_t size = (uint32_t)bytes;
    file = memalign(16, size);
    assertf(file, "%s: out of memory", name);
    read_fed(file, size, scene_file);
    fclose(scene_file);
    assertf(!memcmp(file, "SCNE", 4), "%s: not a scene file (SCNE: rebuild it)", name);
    nmat = be32(file + 4); nbatch = be32(file + 8); nchunk = be32(file + 12);
    nset = be32(file + 84);
    uint32_t table = 88 + nmat * 16 + nbatch * 16 + 256 * 4 + nchunk * CHUNK_BYTES + nset * 32 + nchunk * 12;
    quad_steps = file + table;
    for (uint32_t i = 0; i < nbatch; ++i) table += be16(file + 88 + nmat * 16 + 16 * i + 6);
    table = (table + 3) & ~3u;
    const uint8_t *const squares = file + table;
    table = (table + 4 + be32(squares) + 15) & ~15u;
    scene_rom = vertices_rom(name); scene_first = size - table;
    inv_scale = bef(file + 16);
    const uint8_t *cam = file + 20;
    focus[0] = bef(cam + 48); focus[1] = bef(cam + 52); center[0] = bef(cam + 56); center[1] = bef(cam + 60);
    mat_table = file + 88;
    batch_table = mat_table + nmat * 16;
    cell_table = batch_table + nbatch * 16;
    chunk_table = cell_table + 256 * 4;
    set_table = chunk_table + nchunk * CHUNK_BYTES;
    origin_table = set_table + nset * 32;
    blob = file + table;
    zones_load(squares);
    assertf(((uintptr_t)blob & 7) == 0, "scene data misaligned");
    data_cache_hit_writeback(file, size);
}

/* The part of the picture being drawn: all of it, or with two drivers a half (render_frame_t.half): its first row and its
 * height of the picture's 240; the focus across and down it, and how far the arcade's view reaches above and below its
 * centre, in the arcade's pixels (window_set). */
static struct { int y, h; float fx, fy, up, down; } window = { 0, 240, 0, 0, 0, 0 };
#define SPLIT (window.h < 240)

/* Whether a chunk's box can be on screen: not when all its corners are behind
 * the near plane or beyond one side of the view (the arcade's projection,
 * x = 248 + f x / z over 496 columns and y over 384 rows, with a margin). */
static int chunk_visible(const uint8_t *chunk, const float m[12], float *nearest_out, int *inside) {
    float nearest = 1e30f;
    float lo[3], hi[3];
    for (int a = 0; a < 3; ++a) { lo[a] = bef(chunk + 4 + 4 * a); hi[a] = bef(chunk + 16 + 4 * a); }
    const float kx = 264.0f / window.fx, ky_up = (window.up + 16.0f) / window.fy, ky_down = (window.down + 16.0f) / window.fy;
    unsigned behind = 0, left = 0, right = 0, above = 0, below = 0;
    for (int c = 0; c < 8; ++c) {
        const float p[3] = { c & 1 ? hi[0] : lo[0], c & 2 ? hi[1] : lo[1], c & 4 ? hi[2] : lo[2] };
        float v[3];
        for (int a = 0; a < 3; ++a) v[a] = m[a] * p[0] + m[3 + a] * p[1] + m[6 + a] * p[2] + m[9 + a];
        behind += v[2] < opt_near;
        if (v[2] < nearest) nearest = v[2];
        left += v[0] < -kx * v[2];
        right += v[0] > kx * v[2];
        above += v[1] > ky_up * v[2];
        below += v[1] < -ky_down * v[2];
    }
    *nearest_out = nearest;
    *inside = !(behind | left | right);   /* nothing of it beside the picture */
    return behind < 8 && left < 8 && right < 8 && above < 8 && below < 8 && nearest < opt_far;
}

/* ---- Weather (render_set_weather) ----------------------------------------- */
/* Each applied where the colours are made (cell_load, the scenery's palettes, load_sky, the objects' faces), so it
 * costs nothing a frame but what it draws (night's light pools, the snow and rain falling).
 * Night: the scenery and the cars at a moonlit blue (of 256 a channel), the sky darker still, the palettes left as
 * they are (textured faces are texel x vertex colour). Snow: the ground, grass, trees and earth (warm or green
 * colours) under snow, greys (the road, concrete) frosted. Rain: the scenery darker, wet; the cars as they are.
 * The sky's cloud rows give way to a gradient (draw_sky). Autumn: the greens turned (scenery_palette), all of it under
 * a warm low sun, the cars' light and dark sides farther apart (harsh). In autumn and at night the panorama's clouds and
 * mountains stay over the gradient, in its light. The cars' windows show their clouds in the sky's colours. */
int render_weather;
static int night;
#define weather render_weather
#define CLOUDS (night || weather == RENDER_AUTUMN)   /* the panorama's clouds and mountains stay, recoloured, over the gradient */
static int small_tex;   /* the scenery's 64-texel textures halved along one axis at load (plan row 47: no gain, off) */
static const uint8_t NIGHT[3] = { 72, 84, 122 }, NIGHT_SKY[3] = { 26, 34, 74 }, RAIN[3] = { 176, 180, 190 };
static const uint8_t SNOW_WHITE[3] = { 236, 240, 246 };
static const uint8_t AUTUMN[3] = { 255, 226, 192 };
/* Per weather (RENDER_CLEAR..RENDER_AUTUMN): the sky's gradient, its top and its horizon. */
/* Rain's top: (72, 76, 86) as its two fog sheets left it (70% their colour, the horizon's), now that they stop above
 * the horizon (submit_fog, plan row 59). */
static const uint8_t SKY_TOP[RENDER_WEATHERS][3] = { { 0 }, { 4, 6, 22 }, { 150, 154, 162 }, { 107, 111, 120 }, { 62, 34, 104 } };
static const uint8_t SKY_HORIZON[RENDER_WEATHERS][3] = { { 0 }, { 58, 70, 128 }, { 198, 202, 208 }, { 122, 126, 134 }, { 255, 196, 84 } };
static inline void night_rgb(uint8_t *c, const uint8_t k[3]) {
    for (int i = 0; i < 3; ++i) c[i] = (uint8_t)(c[i] * k[i] >> 8);
}
static uint32_t tint[256];   /* a grey face's colour (alpha 0) at each level: at night three multiplies a face otherwise */
static uint8_t harsh[256];    /* autumn: a face's light, its bright side brighter and its dark side darker */
static void tint_set(void) {
    const uint8_t *k = night ? NIGHT : weather == RENDER_AUTUMN ? AUTUMN : NULL;
    for (unsigned g = 0; g < 256; ++g) {
        tint[g] = k ? (g * k[0] >> 8) << 24 | (g * k[1] >> 8) << 16 | (g * k[2] >> 8) << 8 : g << 24 | g << 16 | g << 8;
        const int l = 120 + ((int)g - 120) * 7 / 4;
        harsh[g] = (uint8_t)(l < 20 ? (g < 20 ? g : 20) : l > 255 ? 255 : l);
    }
}
static inline void snow_rgb(uint8_t *c) {
    const int r = c[0], g = c[1], b = c[2];
    int k = ((r > g ? r : g) - b) * 3;   /* warm or green over blue: ground, grass, trees, earth */
    if (g * 10 < r * 7) k = 0;           /* saturated reds (paint) keep their colour */
    if (k < 0) k = 0;
    if (k > 192) k = 192;
    const int a = 64 + k;                /* of 256: greys a quarter of the way to white */
    for (int i = 0; i < 3; ++i) c[i] = (uint8_t)(c[i] + ((SNOW_WHITE[i] - c[i]) * a >> 8));
}
/* Autumn. v: the brightness kept, 0 to 255. Grass: from brown to straw as its green was nearer to yellow. */
static inline void dry_grass(uint8_t *c, int r, int g, int v) {
    const int t = r * 256 / (g ? g : 1);
    c[0] = (uint8_t)((176 + (62 * t >> 8)) * v / 255); c[1] = (uint8_t)((96 + (58 * t >> 8)) * v / 255); c[2] = (uint8_t)((34 + (20 * t >> 8)) * v / 255);
}
static int leafy(const uint8_t *c) { return c[1] > c[0] && c[1] > c[2]; }   /* convert_overhead.py's green() */
static inline void autumn_rgb(uint8_t *c) {   /* a vertex's: the green ones are grass without a texture */
    if (leafy(c)) dry_grass(c, c[0], c[1], c[1]);
    night_rgb(c, AUTUMN);
}
/* A colour of a ramp of 4 at t of 256. */
static void ramp_rgb(const uint8_t at[4][3], int t, uint8_t out[3]) {
    const int w = t * 3 >= 767 ? 767 : t * 3, k = w >> 8, f = w & 255;
    for (int i = 0; i < 3; ++i) out[i] = (uint8_t)(at[k][i] + ((at[k + 1 < 4 ? k + 1 : 3][i] - at[k][i]) * f >> 8));
}
/* What the panorama has blue to white, as bright as it was: in the sunset violet, rose, orange, gold; at night clouds and
 * mountains in the moon's light. */
static void cloud_rgb(uint8_t *c) {
    static const uint8_t SUNSET[4][3] = { { 104, 48, 124 }, { 226, 74, 98 }, { 255, 146, 70 }, { 255, 226, 160 } };
    static const uint8_t MOONLIT[4][3] = { { 20, 24, 64 }, { 44, 52, 104 }, { 76, 88, 142 }, { 148, 162, 204 } };
    const uint8_t (*const AT)[3] = night ? MOONLIT : SUNSET;
    int lo = c[0], hi = c[0];
    for (int i = 1; i < 3; ++i) { if (c[i] < lo) lo = c[i]; if (c[i] > hi) hi = c[i]; }
    ramp_rgb(AT, hi ? lo * 256 / hi : 0, c);
    for (int i = 0; i < 3; ++i) c[i] = (uint8_t)(c[i] * hi / 255);
}
/* The scenery's colour (a vertex's, a palette's) in the weather. */
static inline void scenery_rgb(uint8_t *c) {
    if (weather == RENDER_NIGHT) night_rgb(c, NIGHT);
    else if (weather == RENDER_SNOW) snow_rgb(c);
    else if (weather == RENDER_RAIN) night_rgb(c, RAIN);
    else if (weather == RENDER_AUTUMN) autumn_rgb(c);
}
static uint16_t rgb_5551(const uint8_t c[3], uint16_t alpha) {
    return (uint16_t)((c[0] >> 3) << 11 | (c[1] >> 3) << 6 | (c[2] >> 3) << 1 | (alpha & 1));
}
static void rgb_of_5551(uint16_t v, uint8_t c[3]) {
    c[0] = (uint8_t)((v >> 11 & 31) << 3); c[1] = (uint8_t)((v >> 6 & 31) << 3); c[2] = (uint8_t)((v >> 1 & 31) << 3);
}

/* ---- Colours: the arcade's rasterizer arithmetic ------------------------- */
static uint16_t rgba5551(uint8_t r, uint8_t g, uint8_t b, int opaque) {
    return (uint16_t)((r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | (opaque ? 1 : 0));
}

/* The 16 colours of a textured material at light level `luma`. */
static void palette(const mat_rec_t *m, unsigned luma, uint16_t out[16]) {
    const uint8_t *ramps = m->ramps, *lumas = ramps + 192;
    for (unsigned n = 0; n < 16; ++n) {
        unsigned l = (unsigned)lumas[n] * luma / 256;
        if (l > 63) l = 63;
        out[n] = rgba5551(ramps[l], ramps[64 + l], ramps[128 + l], !((m->flags & MAT_CUTOUT) && n == 15));
    }
}

/* In weather, a window reflecting the open sky has the same texture of clouds, gliding as in the clear, in the colours of the
 * weather's sky: from its deep blue, a level of 0, to its white (the author, 24 December: another texture, nothing over it). */
static const uint8_t WINDOW_SKY[RENDER_WEATHERS][4][3] = {
    [RENDER_NIGHT] = { { 2, 3, 10 }, { 18, 22, 58 }, { 46, 56, 106 }, { 176, 188, 222 } },
    [RENDER_SNOW] = { { 40, 44, 52 }, { 118, 126, 138 }, { 178, 184, 194 }, { 246, 248, 252 } },
    [RENDER_RAIN] = { { 20, 22, 28 }, { 68, 74, 86 }, { 112, 118, 130 }, { 186, 190, 198 } },
    [RENDER_AUTUMN] = { { 30, 12, 44 }, { 134, 50, 116 }, { 246, 104, 62 }, { 255, 226, 150 } },
};
static struct { const uint8_t *ramps; uint32_t flags; uint16_t colours[16]; } window_pal;   /* the last one: the cars share it */
static void sky_window_palette(const mat_rec_t *m, uint16_t out[16]) {
    if (window_pal.ramps != m->ramps || window_pal.flags != m->flags) {
        window_pal.ramps = m->ramps; window_pal.flags = m->flags;
        for (unsigned n = 0; n < 16; ++n) {
            uint8_t c[3];
            const int level = m->ramps[192 + n];
            ramp_rgb(WINDOW_SKY[weather], (level > 63 ? 63 : level) * 256 / 63, c);
            window_pal.colours[n] = rgba5551(c[0], c[1], c[2], !((m->flags & MAT_CUTOUT) && n == 15));
        }
    }
    memcpy(out, window_pal.colours, 32);
}

/* A scenery material's: in autumn a green one turned, the see-through ones (trees, bushes) each a leaf's colour of its
 * own, the rest as grass. The whole material by its brightest colour: its darker texels' hues wander. */
static void scenery_palette(const mat_rec_t *m, unsigned luma, uint16_t out[16]) {
    palette(m, luma, out);
    const uint8_t top[3] = { m->ramps[63], m->ramps[127], m->ramps[191] }, mid[3] = { m->ramps[32], m->ramps[96], m->ramps[160] };
    /* Advanced's grass is yellow at its brightest, full red and green: green only by its middle. */
    const int grass = mid[1] > mid[0] && mid[0] > mid[2] && mid[1] * 5 > mid[2] * 7;
    if (weather != RENDER_AUTUMN || !(leafy(top) || grass)) return;
    static const uint8_t LEAF[5][3] = { { 232, 92, 24 }, { 248, 144, 28 }, { 188, 62, 26 }, { 240, 184, 48 }, { 164, 100, 44 } };
    const uint8_t *leaf = LEAF[(top[0] / 16 + top[1] / 16 + top[2] / 16) % 5];
    for (unsigned n = 0; n < 16; ++n) {
        uint8_t c[3];
        rgb_of_5551(out[n], c);
        int v = c[1] * 340 / top[1];   /* a turned leaf is brighter than a green one */
        if (v > 255) v = 255;
        if (m->flags & MAT_CUTOUT) for (int i = 0; i < 3; ++i) c[i] = (uint8_t)(leaf[i] * v / 255);
        else if (grass) dry_grass(c, mid[0], mid[1], v);
        else dry_grass(c, top[0], top[1], v);
        out[n] = rgb_5551(c, out[n]);
    }
}

/* An untextured material's colour at light level `luma` (luma / 4). */
static uint32_t solid_rgba(const mat_rec_t *m, unsigned luma) {
    const uint8_t *ramps = m->ramps;
    const unsigned l = luma >> 2;
    return (tint[ramps[l]] & 0xff000000u) | (tint[ramps[64 + l]] & 0xff0000u) | (tint[ramps[128 + l]] & 0xff00u) | 0xff;
}

/* ---- The picture's size ---------------------------------------------------- */
/* render_resolution's over 320x240, the size 2D work here is laid out for: kx, ky; a rectangle of it at that size. */
static float kx = 1, ky = 1;
static int to_x(int x) { return (int)lrintf(x * kx); }
static int to_y(int y) { return (int)lrintf(y * ky); }
static void fill_rect(int x0, int y0, int x1, int y1) {
    x0 = to_x(x0); y0 = to_y(window.y + y0); x1 = to_x(x1); y1 = to_y(window.y + y1);
    if (x1 > x0 && y1 > y0) rdpq_fill_rectangle(x0, y0, x1, y1);
}

/* ---- Projection ------------------------------------------------------------ */
/* The arcade's projection, scaled to 320x240: on its 496x384 screen
 * x = 248 + f x / z and y = (384 - centre_y) + 128 - f y / z (raster.cpp
 * upstream); here at screen = o + s * arcade: the race's s = 320/496 with the
 * middle 240 rows kept, or a 2D screen's fit (RENDER_FIT). */
/* A half's picture: the arcade's, less high and a little less wide, so that the road ahead and the whole car fit its 120
 * rows; what they leave out is above the horizon. */
#define SPLIT_X RENDER_SPLIT_X
#define SPLIT_Y RENDER_SPLIT_Y
#define SPLIT_CROP 48.0f    /* rows cut off its top */
#define ARCADE_K (320.0f / 496.0f)
/* The row of the whole picture the view's axis is on. */
static float centre_row(float centre_y) { return ARCADE_K * (512.0f - centre_y) - (384.0f * ARCADE_K - 240.0f) * 0.5f; }
static void window_set(const render_frame_t *f) {
    window.y = f->half == 2 ? 120 : 0; window.h = f->half ? 120 : 240;
    window.fx = window.fy = f->focus;
    window.up = 512.0f - f->centre_y; window.down = f->centre_y - 128.0f;
    if (!SPLIT) return;
    const float row = SPLIT_Y * centre_row(f->centre_y) - SPLIT_CROP;
    window.fx *= SPLIT_X; window.fy *= SPLIT_Y;
    window.up = row / ARCADE_K; window.down = (120.0f - row) / ARCADE_K;
}

static void arcade_projection(T3DMat4 *p, float f, float near, float far, int fit) {
    const float s = fit == 1 ? RENDER_FIT : 320.0f / 496.0f, t = fit == 1 ? RENDER_FIT : fit == 2 ? 240.0f / 384.0f : s;
    const float ox = fit == 1 ? RENDER_FIT_X : 0.0f, oy = fit == 1 ? RENDER_FIT_Y : fit == 2 ? 0.0f : -(384.0f * s - 240.0f) * 0.5f;
    const float cy = (384.0f - center[1]) + 128.0f;
    memset(p, 0, sizeof *p);
    p->m[0][0] = s * f / 160.0f;
    p->m[2][0] = (160.0f - (ox + s * 248.0f)) / -160.0f;
    p->m[1][1] = t * f / 120.0f;
    p->m[2][1] = (120.0f - (oy + t * cy)) / 120.0f;
    p->m[2][2] = (far + near) / (far - near);
    p->m[3][2] = -2.0f * far * near / (far - near);
    p->m[2][3] = 1.0f;
    if (SPLIT) p->m[0][0] = s * window.fx / 160.0f;
    if (mirror) { p->m[0][0] = -p->m[0][0]; p->m[2][0] = -p->m[2][0]; }
    if (!SPLIT) return;
    p->m[1][1] = s * window.fy / 60.0f;
    p->m[2][1] = (60.0f - s * window.up) / 60.0f;
}

static void arcade_view(T3DMat4 *v, const float *m) {
    memset(v, 0, sizeof *v);
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) v->m[c][r] = m[c * 3 + r];
    for (int r = 0; r < 3; ++r) v->m[3][r] = m[9 + r];
    v->m[3][3] = 1.0f;
}

/* ---- Sky ------------------------------------------------------------------- */
/* The arcade's sky layer, as upstream's include/render/scene/sky.h lays it out
 * on the 496x384 screen: per 1024-row vertical period, rows 0..47 sky fill,
 * 48.. the panorama's authored rows (here: the sky rows, then the ground rows,
 * which repeat every ground_w pixels), then ground fill to row 671, then sky
 * fill; horizontally u = (x - heading >> 5) mod 2048. */
static struct {
    uint8_t *file;
    uint16_t w, sky_rows, ground_w, ground_rows;            /* reduced to the N64's scale */
    uint16_t aw, a_sky_rows, a_ground_w, a_ground_rows;     /* the arcade's */
    color_t fill_sky, fill_ground, fill_near;
    surface_t pages[4], ground;
    unsigned npages;
    uint16_t *tlut;
} sky;

static color_t from5551(uint16_t c) {
    return RGBA32((c >> 11 & 31) * 255 / 31, (c >> 6 & 31) * 255 / 31, (c >> 1 & 31) * 255 / 31, 255);
}
static uint16_t sky5551(uint16_t c) {   /* a colour of the panorama (its ground rows, its fills) in the weather */
    uint8_t k[3];
    rgb_of_5551(c, k);
    if (night && k[1] * 8 >= k[2] * 9) night_rgb(k, NIGHT_SKY);   /* the land */
    else if (night) cloud_rgb(k);
    else if (weather != RENDER_AUTUMN) scenery_rgb(k);
    else if (k[1] * 8 >= k[0] * 7 && k[1] > k[2] * 2) dry_grass(k, k[0], k[1], k[1] * 5 / 4);   /* the meadow, dark as it is */
    else cloud_rgb(k);
    if (weather == RENDER_RAIN)   /* behind all the fog (plan row 87): as far gone as at 200 units */
        for (int i = 0; i < 3; ++i) k[i] = (uint8_t)(k[i] + ((SKY_HORIZON[RENDER_RAIN][i] - k[i]) * 179 >> 8));
    return rgb_5551(k, c);
}

/* The panorama's open sky see-through, the gradient behind it, the clouds and mountains kept: in each row what is as
 * blue as its commonest colour, all as one entry of the palette, row 0's (open sky alone uses it). */
static void sky_cut(uint8_t *texels) {
    unsigned clear = 0;
    for (unsigned y = 0; y < sky.sky_rows; ++y) {
        uint16_t count[256] = { 0 };
        uint8_t cut[256], c[3], b[3];
        unsigned best = 0;
        for (unsigned x = 0; x < sky.w; ++x) ++count[texels[x / 512 * 512 * sky.sky_rows + y * 512 + x % 512]];
        for (unsigned i = 1; i < 256; ++i) if (count[i] > count[best]) best = i;
        if (!y) clear = best;
        rgb_of_5551(be16(sky.file + 32 + 2 * best), b);
        for (unsigned i = 0; i < 256; ++i) {
            rgb_of_5551(be16(sky.file + 32 + 2 * i), c);
            cut[i] = i == clear || (c[2] + 16 >= b[2] && c[0] <= b[0] + 24 && c[2] > c[0]);
        }
        for (unsigned x = 0; x < sky.w; ++x) {
            uint8_t *t = &texels[x / 512 * 512 * sky.sky_rows + y * 512 + x % 512];
            if (cut[*t]) *t = (uint8_t)clear;
        }
        if (y % 32 == 0) render_idle();
    }
    sky.file[33 + 2 * clear] &= 0xfe;
}

enum { SKY_GROUND_ROWS = 32 };   /* the ground's rows under the horizon drawn as they are (draw_sky) */
static void load_sky(const char *name) {
    int size;
    sky.file = asset_load(name, &size);
    assertf(sky.file && !memcmp(sky.file, "SKY2", 4), "%s: not a sky file (SKY2)", name);
    const uint8_t *p = sky.file;
    sky.w = be16(p + 4); sky.sky_rows = be16(p + 6); sky.ground_w = be16(p + 8); sky.ground_rows = be16(p + 10);
    if (CLOUDS) sky_cut(sky.file + 32 + 512);
    if (weather) {   /* the panorama's palette and fills (big-endian 5551, as the file holds them) */
        for (unsigned i = 0; i < 256; ++i) {
            const uint16_t c = sky5551(be16(sky.file + 32 + 2 * i));
            sky.file[32 + 2 * i] = (uint8_t)(c >> 8); sky.file[33 + 2 * i] = (uint8_t)c;
        }
        for (unsigned at = 12; at <= 14; at += 2) {
            const uint16_t c = sky5551(be16(sky.file + at));
            sky.file[at] = (uint8_t)(c >> 8); sky.file[at + 1] = (uint8_t)c;
        }
    }
    sky.fill_sky = from5551(be16(p + 12)); sky.fill_ground = from5551(be16(p + 14));
    sky.aw = be16(p + 18); sky.a_sky_rows = be16(p + 20); sky.a_ground_w = be16(p + 22); sky.a_ground_rows = be16(p + 24);
    sky.tlut = (uint16_t *)(sky.file + 32);
    uint8_t *texels = sky.file + 32 + 512;
    sky.npages = (sky.w + 511u) / 512u;
    assertf(sky.aw == 2048 && sky.npages <= 4, "%s: unexpected panorama", name);
    for (unsigned i = 0; i < sky.npages; ++i)
        sky.pages[i] = surface_make_linear(texels + (size_t)i * 512 * sky.sky_rows, FMT_CI8, 512, sky.sky_rows);
    /* the ground's colour where draw_sky leaves its texture out */
    const uint8_t *near = texels + (size_t)sky.npages * 512 * sky.sky_rows + (size_t)sky.ground_w * SKY_GROUND_ROWS;
    const unsigned npix = sky.ground_rows > SKY_GROUND_ROWS ? sky.ground_w * (sky.ground_rows - SKY_GROUND_ROWS) : 0;
    uint32_t sum[3] = { 0 };
    for (unsigned i = 0; i < npix; ++i) {
        uint8_t c[3];
        rgb_of_5551(sky.tlut[near[i]], c);
        for (int a = 0; a < 3; ++a) sum[a] += c[a];
    }
    if (npix) sky.fill_near = RGBA32(sum[0] / npix, sum[1] / npix, sum[2] / npix, 255);
    sky.ground = surface_make_linear(texels + (size_t)sky.npages * 512 * sky.sky_rows, FMT_CI8,
                                     sky.ground_w, sky.ground_rows);
    if (mirror) {   /* the panorama and its ground turned about: draw_sky's copies cannot be */
        for (unsigned y = 0; y < sky.sky_rows; ++y)
            for (unsigned x = 0, z = sky.w - 1u; x < z; ++x, --z) {
                uint8_t *const a = texels + x / 512 * 512 * sky.sky_rows + y * 512 + x % 512;
                uint8_t *const b = texels + z / 512 * 512 * sky.sky_rows + y * 512 + z % 512;
                const uint8_t c = *a; *a = *b; *b = c;
            }
        for (unsigned y = 0; y < SKY_GROUND_ROWS && y < sky.ground_rows; ++y) {
            uint8_t *const row = (uint8_t *)sky.ground.buffer + y * sky.ground_w;
            for (unsigned x = 0, z = sky.ground_w - 1u; x < z; ++x, --z) { const uint8_t c = row[x]; row[x] = row[z]; row[z] = c; }
        }
    }
    data_cache_hit_writeback(sky.file, size);
}

/* One run of panorama rows at screen rows y0.. (`rows` of them), from source
 * row t0 and column u (the source `period` wide, in `npages` pages of
 * `page_w`), copied 1:1 across the screen. */
/* The panorama's rows t0.. of a run across the screen from row y0, in copy mode with the palette loaded. Each piece (a
 * page, up to the period's wrap) goes as strips that fill TMEM's texel half: a load straight from the page and one
 * rectangle a strip, two commands (plan row 50: rdpq_tex_blit worked each strip out afresh, about seven commands
 * and its set-up: the console's report put the frame's start and sky at about 10 ms of CPU). */
static void sky_run(const surface_t *pages, unsigned page_w, int period, int u, int t0, int rows, int y0) {
    int x = 0;
    u %= period;
    while (x < 320) {
        const int at = (u + x) % period, page = at / (int)page_w, uu = at % (int)page_w;
        int w = 320 - x;
        if (w > (int)page_w - uu) w = (int)page_w - uu;
        if (w > period - at) w = period - at;
        if (opt.old_sky)
            rdpq_tex_blit(&pages[page], x, y0, &(rdpq_blitparms_t){ .s0 = uu, .t0 = t0, .width = w, .height = rows });
        else {
            const int pitch = (w + 7) & ~7, step = 2048 / pitch;   /* CI8 with its palette: 2 KiB of texels */
            rdpq_set_texture_image(&pages[page]);
            rdpq_set_tile(TILE0, FMT_CI8, 0, pitch, NULL);
            for (int r = 0; r < rows; r += step) {
                const int n = rows - r < step ? rows - r : step;
                rdpq_load_tile(TILE0, uu, t0 + r, uu + w, t0 + r + n);
                const int X0 = to_x(x), X1 = to_x(x + w), Y0 = to_y(window.y + y0 + r), Y1 = to_y(window.y + y0 + r + n);
                if (X1 > X0 && Y1 > Y0)
                    rdpq_texture_rectangle_scaled(TILE0, X0, Y0, X1, Y1, uu, t0 + r, uu + w, t0 + r + n);
            }
        }
        x += w;
    }
}

/* The weather's sky: the panorama's sky rows (its clouds) left out for a gradient, SKY_TOP above to SKY_HORIZON, by
 * the arcade's row v (so it follows the camera's pitch); at night a moon at a fixed bearing. */
#ifndef MOON_U
#define MOON_U 700      /* its bearing, in the panorama's 2048 a turn: over the trees left of Beginner's start */
#endif
#ifndef MOON_V
#define MOON_V 0.18f    /* its height, as a part of the sky rows from their top */
#endif
static color_t flat_sky(void) {   /* the sky of one colour behind the fog (opt.fog_to): the weather's horizon */
    static const uint8_t CLEAR[3] = { 0x8c, 0xb4, 0xdc };
    const uint8_t *c = weather ? SKY_HORIZON[weather] : CLEAR;
    return RGBA32(c[0], c[1], c[2], 255);
}
static color_t sky_gradient(float t) {   /* t: 0 the top, 1 the horizon */
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    const uint8_t *a = SKY_TOP[weather], *b = SKY_HORIZON[weather];
    if (CLOUDS) {   /* between them rose, then orange; at night two deeper blues */
        static const uint8_t MIDS[2][2][3] = { { { 214, 62, 96 }, { 255, 118, 40 } }, { { 12, 16, 48 }, { 28, 36, 84 } } };
        const uint8_t (*const MID)[3] = MIDS[night];
        if (t < 0.4f) { b = MID[0]; t *= 2.5f; }
        else if (t < 0.75f) { a = MID[0]; b = MID[1]; t = (t - 0.4f) / 0.35f; }
        else { a = MID[1]; t = (t - 0.75f) * 4.0f; }
    }
    return RGBA32(a[0] + (int)((b[0] - a[0]) * t), a[1] + (int)((b[1] - a[1]) * t), a[2] + (int)((b[2] - a[2]) * t), 255);
}

/* A disc of spans centred at (cx, cy), radius r, in the current fill or blend mode. */
static void disc(float cx, float cy, float r) {
    for (int y = (int)floorf(cy - r); y <= (int)ceilf(cy + r); ++y) {
        const float dy = y + 0.5f - cy, w2 = r * r - dy * dy;
        if (w2 <= 0 || y < 0 || y >= window.h) continue;
        const float w = sqrtf(w2);
        const int x0 = (int)lrintf(cx - w), x1 = (int)lrintf(cx + w);
        if (x1 > 0 && x0 < 320 && x1 > x0) fill_rect(x0 < 0 ? 0 : x0, y, x1 > 320 ? 320 : x1, y + 1);
    }
}

/* Night's stars behind the clouds, fixed in the sky: STARS over a turn, a pixel each in one of three lights. top: the screen
 * row of the panorama's row 0. */
static void draw_stars(int u0, float top, float k, int y0, int y1) {
    enum { STARS = 120 };
    static const uint8_t LIGHT[3][3] = { { 92, 104, 156 }, { 150, 160, 204 }, { 236, 240, 255 } };
    for (unsigned l = 0; l < 3; ++l) {
        rdpq_set_mode_fill(RGBA32(LIGHT[l][0], LIGHT[l][1], LIGHT[l][2], 255));
        for (unsigned i = l; i < STARS; i += 3) {
            const uint32_t at = i * 2654435761u ^ i * i * 40503u;
            int dx = ((int)(at >> 21) - u0) & 2047;
            if (dx > 1024) dx -= 2048;
            const int right = (int)(dx * (float)sky.w / sky.aw), x = mirror ? 319 - right : right, y = (int)(top + (48 + (at >> 8 & 255) * 0.0032f * sky.a_sky_rows) * k);
            if (x >= 0 && x < 320 && y >= y0 && y < y1) fill_rect(x, y, x + 1, y + 1);
        }
    }
}

/* The moon at night, autumn's sun low over the horizon where its light comes from. */
#ifndef SUN_U
#define SUN_U 504
#endif
static void draw_moon(int u0, uint16_t scroll, float k, float crop) {
    int dx = ((night ? MOON_U : SUN_U) - u0) & 2047;   /* arcade columns right of the screen's left edge */
    if (dx > 1024) dx -= 2048;
    const float right = dx * (float)sky.w / sky.aw, cx = mirror ? 320 - right : right, va = 48 + (night ? MOON_V : 0.8f) * sky.a_sky_rows;
    const float cy = (float)(((int)lrintf(va) - (int)(scroll & 1023) + 1024) & 1023) * k - crop;
    if (cx < -50 || cx > 370 || cy < -50 || cy > 290) return;
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(night ? RGBA32(150, 160, 200, 28) : RGBA32(255, 214, 110, 56));   /* the halo */
    disc(cx, cy, night ? 28.0f : 34.0f);
    disc(cx, cy, night ? 18.0f : 22.0f);
    rdpq_set_mode_fill(night ? RGBA32(236, 236, 214, 255) : RGBA32(255, 246, 204, 255));
    disc(cx, cy, night ? 10.0f : 13.0f);
    if (!night) return;
    rdpq_set_mode_fill(RGBA32(204, 204, 186, 255));   /* two darker patches */
    disc(cx - 3.0f, cy - 2.5f, 2.8f);
    disc(cx + 3.0f, cy + 3.0f, 2.0f);
}

/* The panorama copied 1:1 at 320x240 (4 pixels a cycle); at another size drawn scaled, which copy mode cannot.
 * cut: its see-through entry left out (sky_cut). */
static void sky_mode(int cut) {
    if (kx == 1 && ky == 1) rdpq_set_mode_copy(cut);
    else { rdpq_set_mode_standard(); rdpq_mode_combiner(RDPQ_COMBINER_TEX); if (cut) rdpq_mode_alphacompare(1); }
    rdpq_mode_tlut(TLUT_RGBA16);
}

/* The column of a picture `period` wide at the screen's left edge: mirrored, it lies the other way round. */
static int sky_column(int u, int period) { return mirror ? ((-320 - u) % period + period) % period : u; }

/* shift: a half's: the panorama's rows moved up by it, so that its horizon meets the scenery's. */
static void draw_sky(uint16_t heading5, uint16_t scroll, int shift, int whole_ground) {
    /* The arcade's rows (y on its 384, v in the layer's 1024) to the N64's: scaled by 320/496 and the
     * middle 240 kept, as the scenery is (arcade_projection). */
    const float k = ARCADE_K, crop = (384.0f * k - 240.0f) * 0.5f + shift;
    rdpq_mode_push();
    sky_mode(0);
    rdpq_tex_upload_tlut(sky.tlut, 0, 256);
    const int u0 = (int)((2048u - (heading5 & 2047u)) & 2047u);
    int y = 0, v = scroll & 1023;
    while (y < 384) {
        int end, kind;   /* 0 sky fill, 1 sky rows, 2 ground rows, 3 ground fill */
        const int sky_end = 48 + sky.a_sky_rows, ground_end = sky_end + sky.a_ground_rows;
        if (v < 48) { end = 48; kind = 0; }
        else if (v < sky_end) { end = sky_end; kind = 1; }
        else if (v < ground_end) { end = ground_end; kind = 2; }
        else if (v < 672) { end = 672; kind = 3; }
        else { end = 1024; kind = 0; }
        const int h = end - v < 384 - y ? end - v : 384 - y;
        int y0 = (int)floorf(y * k - crop + 0.5f), y1 = (int)floorf((y + h) * k - crop + 0.5f);
        int skip = 0;
        if (y0 < 0) { skip = -y0; y0 = 0; }
        if (y1 > window.h) y1 = window.h;
        if (y1 > y0) {
            if (weather && (kind == 1 || (kind == 0 && v < 48) || (kind == 0 && v >= 672))) {
                /* the gradient in bands of 4 rows (fill mode: one colour a rectangle) */
                for (int yy = y0; yy < y1; yy += 4) {
                    const float va = (yy + 2 + crop) / k - y + v;   /* the arcade's row v at this screen row */
                    const float t = kind == 1 ? (va - 48) / sky.a_sky_rows : v >= 672 ? 0.0f : 0.0f;
                    rdpq_set_mode_fill(sky_gradient(t));
                    fill_rect(0, yy, 320, yy + 4 < y1 ? yy + 4 : y1);
                }
                if (night && kind == 1) draw_stars(u0, (float)(y - v) * k - crop, k, y0, y1);
                sky_mode(CLOUDS);
            }
            if (kind == 2 || (kind == 1 && (!weather || CLOUDS))) {
                const int src_rows = kind == 1 ? sky.sky_rows : sky.ground_rows;
                const int a_rows = kind == 1 ? sky.a_sky_rows : sky.a_ground_rows;
                int t0 = (int)floorf((v - (kind == 1 ? 48 : sky_end)) * (float)src_rows / a_rows + 0.5f) + skip;
                int rows = y1 - y0;
                if (t0 >= src_rows) t0 = src_rows - 1;
                if (t0 + rows > src_rows) rows = src_rows - t0;
                /* In a race, rows this far under the horizon are behind the road and the land but for a glimpse (three laps
                 * in ares: 0.2% of the picture at most): their colour alone (a fill), not 28 KB of texture a frame (plan row
                 * 134). */
                if (kind == 2 && !whole_ground && t0 + rows > SKY_GROUND_ROWS) {
                    const int kept = t0 < SKY_GROUND_ROWS ? SKY_GROUND_ROWS - t0 : 0;
                    rdpq_set_mode_fill(sky.fill_near);
                    fill_rect(0, y0 + kept, 320, y0 + rows);
                    sky_mode(0);
                    rows = kept;
                }
                if (kind == 1)
                    sky_run(sky.pages, 512, sky.w, sky_column((int)(u0 * (float)sky.w / sky.aw + 0.5f), sky.w), t0, rows, y0);
                else if (rows > 0)
                    sky_run(&sky.ground, sky.ground_w, sky.ground_w,
                            sky_column((int)((u0 % sky.a_ground_w) * (float)sky.ground_w / sky.a_ground_w + 0.5f), sky.ground_w), t0, rows, y0);
            } else if (kind == 3 || !weather) {
                rdpq_set_mode_fill(kind == 0 ? sky.fill_sky : sky.fill_ground);
                fill_rect(0, y0, 320, y1);
            }
            sky_mode(0);
        }
        y += h; v = (v + h) & 1023;
    }
    if (CLOUDS) draw_moon(u0, scroll, k, crop);
    rdpq_mode_pop();
}

/* ---- Drawing --------------------------------------------------------------- */
/* mode: 0 vertex colour, 1 texture, 2 texture times vertex colour. TMEM
 * holds 16 palettes: a bank of up to 16 consecutive palettes is loaded at
 * once and each batch selects its own, as loading a palette stalls the RDP.
 * material: the texels in TMEM, or a texture set's number + 1 (mode 3). surface: SURFACE_* bits. */
typedef struct {
    const void *material; int mode, palette; unsigned surface;
    const uint16_t *bank; int bank_n;
} draw_state_t;
/* Added to the draw flags of the block being recorded: the objects' culling (record_instance). */
static int extra_drawflags;
#define DRAW_STATE_INIT { NULL, -1, -1, 0, NULL, 0 }

#ifdef RENDER_MEMORY
static unsigned count_mode, count_tlut, count_tex, count_tile;
#endif
/* Recording blocks. libdragon (preview 39d0d60, rdpq.c) doubles the size of a
 * recording block's next RDP buffer each time it goes back to the current one
 * after a command the RSP expands, which every triangle command is: a block
 * of a few dozen batches then allocates up to 16 KiB at its next buffer,
 * however little goes in it. block_cap keeps that size at BLOCK_RDP_WORDS.
 * It reaches into rdpq's block state, so render_init first checks that the
 * layout is the one assumed (block_cap_check); otherwise nothing is capped. */
typedef struct {
    volatile uint32_t *wptr, *wend, *pending_wptr, *pending_wend;
    void *last_node, *first_node;
    int bufsize;
} rdpq_block_state_view_t;
extern rdpq_block_state_view_t rdpq_block_state;
enum { BLOCK_RDP_WORDS = 256 };
static int block_cap_ok;

static inline void block_cap(void) {
    if (block_cap_ok && rdpq_block_state.bufsize > BLOCK_RDP_WORDS) rdpq_block_state.bufsize = BLOCK_RDP_WORDS;
}

static void block_cap_check(void) {
    rspq_block_begin();
    rdpq_set_env_color(RGBA32(0, 0, 0, 0));
    /* After the first RDP command: a buffer of RDPQ_BLOCK_MIN_SIZE words in use, the next one twice that. */
    block_cap_ok = rdpq_block_state.wptr && rdpq_block_state.wend > rdpq_block_state.wptr &&
                   rdpq_block_state.wend - rdpq_block_state.wptr < RDPQ_BLOCK_MIN_SIZE &&
                   !rdpq_block_state.pending_wptr && rdpq_block_state.bufsize == 2 * RDPQ_BLOCK_MIN_SIZE;
    rspq_block_free(rspq_block_end());
    if (!block_cap_ok) debugf("RENDER rdpq's block state is not as expected: block buffers uncapped\n");
}

/* libdragon asserts when a block being recorded cannot grow, so what records blocks (cell_load, instance_get) asks
 * first (heap_fits) and skips its draw for the frame. */
enum { HEAP_RESERVE = 256 * 1024 };   /* kept free: room for the heap to break up, and for the crash screen */

/* Whether `total` bytes more, in pieces the largest of which is `largest`, can be allocated with HEAP_RESERVE to
 * spare. The total is the heap's free bytes, wherever they are: on Expert the heap held a megabyte free in pieces of
 * 60 to 170 KiB, and asking for one piece the size of the whole (plus the reserve) skipped a scenery cell or
 * a car every few frames (ares, 18 December: the course and the player's car gone on the console). A long block
 * grows by chunks of up to RSPQ_BLOCK_MAX_SIZE words: one such after the largest piece.
 * Counting the free bytes walks the heap's whole free list (about 0.5 ms), and the cars' levels of detail make some 60
 * instances a second: 7% of the CPU in the race's first minute (plan row 74). So they are counted once a second or so,
 * and what is asked for in between is taken off; what is freed is not added until the next count, which comes at once
 * when the known bytes do not suffice. */
static int heap_known;               /* the free bytes at the last count, less all asked for since */
static uint32_t heap_counted;        /* the frame of it */
static uint32_t frame_count;
static void heap_count(void) {
    heap_stats_t h;
    sys_get_heap_stats(&h);
    heap_known = h.total - h.used; heap_counted = frame_count;
}
static int heap_fits(uint32_t total, uint32_t largest) {
    const int need = (int)(total + HEAP_RESERVE);
    if (heap_known < need || frame_count - heap_counted > 30) {
        heap_count();
        if (heap_known < need) return 0;
    }
    /* volatile: GCC removes a malloc that is only freed and takes the test as passed (plan row 56). */
    void *volatile a = malloc(largest);
    void *volatile b = a ? malloc(RSPQ_BLOCK_MAX_SIZE * 4) : NULL;
    const int ok = b != NULL;
    free(b);
    free(a);
    if (ok) heap_known -= (int)total;
    return ok;
}

/* Memory to spare: the cars' instances need no budget (Beginner's race never had less than 1.3 MB free, and held to
 * one it made 1,300 instances in 2,000 ticks, most of them made before). At 768 KB the attract was left 288 KB free, and
 * Beginner made as many instances as at 1 MB. */
static int heap_roomy(void) {
    enum { ROOMY = 1024 * 1024 };
    if (heap_known <= ROOMY && frame_count - heap_counted > 8) heap_count();
    return heap_known > ROOMY;
}

/* ---- Texture setups (plan row 71) ------------------------------------------ */
/* A batch's render mode, palettes, textures and tiles as raw RDP commands, sent in one tiny3d command (t3d_rdp_send, of
 * patches/tiny3d) in line with its triangles. Recorded with rdpq's own functions they went to the block's static
 * buffer, and the RSP waited at each switch between that and the triangles' buffer for the RDP to catch up: the two
 * took turns instead of working side by side. Each texture's address also went through rdpq's overlay: both programs
 * and their data swapped twice a load.
 * The commands are rdpq's (rdpq_tex.c, rdpq_tlut), its syncs where a resource is in use (autosync). */
enum { SETUP_WORDS = 7 * 12 + 16 };   /* a whole texture set's (setup_set): 7 textures, their palettes, a mode */
typedef struct { unsigned n; uint8_t tiles, internal, tmem, pipe; uint32_t w[SETUP_WORDS]; } setup_t;

static void setup_new(setup_t *s) { s->n = 0; s->tiles = s->tmem = s->pipe = 1; s->internal = 0; }   /* in use, by the batch before */
static void setup_send(const setup_t *s) {
    enum { MOST = T3D_RDP_SEND_MAX & ~1 };
    for (unsigned i = 0; i < s->n; i += MOST) t3d_rdp_send(s->w + i, s->n - i < MOST ? s->n - i : MOST);
}
static void setup_cmd(setup_t *s, uint32_t hi, uint32_t lo) {
    assertf(s->n + 2 <= SETUP_WORDS, "texture setup too long");
    s->w[s->n++] = hi; s->w[s->n++] = lo;
}
static void setup_image(setup_t *s, const void *data, unsigned width) {   /* RGBA16, as every load is made */
    if (s->pipe) { setup_cmd(s, 0xe7000000, 0); s->pipe = 0; }
    setup_cmd(s, 0xfd000000 | FMT_RGBA16 << 19 | (width - 1), PhysicalAddr(data));
}
static void setup_tile(setup_t *s, unsigned tile, unsigned format, unsigned tmem, unsigned pitch, uint32_t parms) {
    if (s->tiles || (s->internal && tile == RDPQ_TILE_INTERNAL)) { setup_cmd(s, 0xe8000000, 0); s->tiles = s->internal = 0; }
    setup_cmd(s, 0xf5000000 | format << 19 | (pitch / 8) << 9 | tmem / 8, tile << 24 | parms);
}
static void setup_load(setup_t *s, uint32_t hi, uint32_t lo) {   /* through the internal tile, then in use */
    if (s->tmem) { setup_cmd(s, 0xe6000000, 0); s->tmem = 0; }
    setup_cmd(s, hi, lo | RDPQ_TILE_INTERNAL << 24);
    s->internal = 1;
}
#define TILE_NO_MASK (1u << 19 | 1u << 9)   /* clamped: a tile without a mask */

/* The render mode of a batch: `mode` as draw_state_t's; decal: on other faces, at their depth; glass: half blended; no
 * depth: neither tested nor written (plan row 117).
 * What rdpq's mode functions make of render_begin's mode (no antialiasing, alpha compare) and use_material's. */
enum { SURFACE_DECAL = 1, SURFACE_GLASS = 2, SURFACE_NO_DEPTH = 4 };
#ifndef RENDER_FOG_NEAR   /* rain's fog, view depths: none, the horizon's colour alone */
#define RENDER_FOG_NEAR 30.0f
#define RENDER_FOG_FAR 280.0f
#endif
/* Rain's fog (plan row 87): tiny3d writes each vertex's fog over its alpha (its share of the surface's own colour) and
 * the blender mixes in the fog's colour by it: one cycle and no reading of the frame buffer, so no slower than without.
 * Glass blends by its vertices' alpha instead: no fog on it. */
static int foggy(void) { return weather == RENDER_RAIN || opt.fog_to > 0; }   /* rain, or the potato picture's (opt.fog_to) */
static int fogged(unsigned surface) { return foggy() && !(surface & SURFACE_GLASS); }
#define COMBINER_SETS RDPQ_COMBINER1((TEX0, 0, SHADE, 0), (0, 0, 0, TEX0))   /* alpha: the texture's */
static int lit_mode;            /* recording a mesh the RSP lights (lit_batch) */
static int lit_tinted;          /* the weather colours those: the primitive colour (submit_objects), lit_tints */
static void setup_mode(setup_t *s, int mode, unsigned surface) {
    const int fog = fogged(surface);   /* alpha then the texture's alone: the vertices' is the fog */
    const int tinted = lit_mode && !mode && lit_tinted;   /* no fog then */
    const uint64_t cc = tinted ? RDPQ_COMBINER1((SHADE, 0, PRIM, 0), (0, 0, 0, SHADE))
                      : fog && !mode ? RDPQ_COMBINER1((0, 0, 0, SHADE), (0, 0, 0, 1))
                      : mode == 3 || (fog && mode == 2) ? COMBINER_SETS : mode == 2 ? RDPQ_COMBINER_TEX_SHADE
                      : mode == 1 ? RDPQ_COMBINER_TEX : RDPQ_COMBINER_SHADE;
    const uint64_t som = SOM_CYCLE_1 | SOM_TEXTURE_PERSP | SOM_TF0_RGB | SOM_TF1_RGB | SOM_RGBDITHER_SQUARE |
        SOM_ALPHADITHER_NONE | SOM_COVERAGE_DEST_ZAP | SOM_ALPHACOMPARE_THRESHOLD |
        (mode ? SOM_TLUT_RGBA16 : SOM_TLUT_NONE) | (opt.point_filter ? SOM_SAMPLE_POINT : SOM_SAMPLE_BILINEAR) |
        (opt.no_zbuf || surface & SURFACE_NO_DEPTH ? 0 : surface ? SOM_Z_COMPARE : SOM_Z_COMPARE | SOM_Z_WRITE) |
        (surface & SURFACE_GLASS ? SOM_BLENDING | (RDPQ_BLENDER_MULTIPLY & SOM_BLEND0_MASK) : 0) |
        (fog ? SOM_BLENDING | (RDPQ_FOG_STANDARD & SOM_BLEND0_MASK) : 0) |
        (surface & SURFACE_DECAL ? SOM_ZMODE_DECAL : surface & SURFACE_GLASS ? SOM_ZMODE_TRANSPARENT : SOM_ZMODE_OPAQUE);
    if (s->pipe) { setup_cmd(s, 0xe7000000, 0); s->pipe = 0; }
    setup_cmd(s, 0xfc000000 | ((uint32_t)(cc >> 32) & 0xffffff), (uint32_t)cc);
    setup_cmd(s, 0xef000000 | ((uint32_t)(som >> 32) & 0xffffff), (uint32_t)som);
}

/* n palettes from pals on, into TLUT slots 0..n-1. */
static void setup_palettes(setup_t *s, const uint16_t *pals, unsigned n) {
    const unsigned skip = (PhysicalAddr(pals) & 7) / 2;
    setup_image(s, pals - skip, 256 + 4);
    setup_tile(s, RDPQ_TILE_INTERNAL, FMT_I4, 0x800, 256 + 8, TILE_NO_MASK);
    setup_load(s, 0xf0000000 | skip << 14, (skip + n * 16 - 1) << 14);
}
/* Tile `tile` for a material's CI4 texture at `tmem`, repeating, with palette `palette`; load: its texels too. */
static void setup_texture(setup_t *s, unsigned tile, const mat_rec_t *m, unsigned tmem, unsigned palette, int load) {
    const unsigned pitch = ((m->w / 2) + 7) & ~7, words = pitch / 8;
    if (load) {
        setup_image(s, m->texels, m->w / 4);
        setup_tile(s, RDPQ_TILE_INTERNAL, FMT_RGBA16, tmem, 0, TILE_NO_MASK);
    }
    setup_tile(s, tile, FMT_CI4, tmem, pitch, palette << 20 |
               (uint32_t)((m->flags & MAT_MIRROR_T) != 0) << 18 | (uint32_t)__builtin_ctz(m->h) << 14 |
               (uint32_t)((m->flags & MAT_HALF_T) != 0) << 10 |
               (uint32_t)((m->flags & MAT_MIRROR_S) != 0) << 8 | (uint32_t)__builtin_ctz(m->w) << 4 |
               (uint32_t)((m->flags & MAT_HALF_S) != 0));
    if (load) setup_load(s, 0xf3000000, (uint32_t)(m->w * m->h / 4 - 1) << 12 | (2048 + words - 1) / words);
    setup_cmd(s, 0xf2000000, tile << 24 | (uint32_t)(m->w * 4 - 4) << 12 | (uint32_t)(m->h * 4 - 4));
}

/* opt.one_texture: whether the one texture load it allows has been recorded since the option was set.
 * 1 applies it to everything, 2 to the scenery's texture sets only, 3 to the objects' materials only. */
#define ONE_TEX_OBJECTS (opt.one_texture == 1 || opt.one_texture == 3)
#define ONE_TEX_SCENERY (opt.one_texture == 1 || opt.one_texture == 2)
static int one_loaded;

static void block_end_fog(const draw_state_t *st) {   /* on again for the next block */
    if (fogged(0) && (st->surface & SURFACE_GLASS)) t3d_fog_set_enabled(true);
}

/* Render mode `mode` (draw_state_t's) on `surface`: into the setup, the triangles' flags with it. */
static void use_mode(draw_state_t *st, setup_t *setup, int mode, unsigned surface) {
    if (st->mode == mode && st->surface == surface) return;
#ifdef RENDER_MEMORY
    ++count_mode;
#endif
    setup_mode(setup, mode, surface);
    if (fogged(0) && ((st->surface ^ surface) & SURFACE_GLASS)) t3d_fog_set_enabled(!(surface & SURFACE_GLASS));
    st->surface = surface;
    if (st->mode == mode) return;
    if (st->mode == 3) t3d_state_set_alpha_to_tile(false);
    t3d_state_set_drawflags(extra_drawflags | (opt.no_zbuf || surface & SURFACE_NO_DEPTH ? 0 : T3D_FLAG_DEPTH) |
                            (mode ? T3D_FLAG_TEXTURED : 0) | (mode != 1 || fogged(surface) ? T3D_FLAG_SHADED : 0));
    if (mode == 3) t3d_state_set_alpha_to_tile(true);
    st->mode = mode;
}

/* Material m, with palette `pal` (textured) from the palettes up to `pal_end`. */
static void use_material(draw_state_t *st, const mat_rec_t *mp, int modulate, const uint16_t *pal,
                         const uint16_t *pal_end, unsigned surface) {
    mat_rec_t m = *mp;
#ifdef RENDER_NO_TEX
    m.flags &= ~MAT_TEXTURED;
#endif
    if (opt.no_textures) m.flags &= ~MAT_TEXTURED;
#ifdef RENDER_ONE_TEXTURE
    if (m.flags & MAT_TEXTURED) { static const uint8_t *one; if (!one) one = m.texels; m.texels = one; m.w = m.h = 32; }
#endif
    const int textured = (m.flags & MAT_TEXTURED) != 0;
    setup_t setup;
    setup_new(&setup);
    use_mode(st, &setup, textured ? (modulate ? 2 : 1) : 0, surface);
    if (!textured) { setup_send(&setup); return; }
    if (!(st->bank && pal >= st->bank && pal < st->bank + 16 * st->bank_n)) {
        int n = (int)(pal_end - pal) / 16;
        if (n > 16) n = 16;
        if (n < 1) n = 1;
        setup_palettes(&setup, pal, (unsigned)n);
#ifdef RENDER_MEMORY
        ++count_tlut;
#endif
        st->bank = pal; st->bank_n = n;
    }
    /* The arcade always repeats texture addresses (raster.cpp upstream
     * masks u and v by the size); its wrap bits only stop the bilinear
     * filter blending across the seam, which the RDP cannot do: here
     * every texture repeats. */
    const int palette = (int)(pal - st->bank) / 16;
    const int load = st->material != m.texels && !(ONE_TEX_OBJECTS && one_loaded);
    if (load || st->palette != palette) setup_texture(&setup, TILE0, &m, 0, (unsigned)palette, load);
    if (load) { one_loaded = ONE_TEX_OBJECTS; st->material = m.texels; }
    st->palette = palette;
    setup_send(&setup);
}

/* Texture set s: its palettes into TLUT slots 0..n-1, its textures into TMEM one after another (one shared copy for
 * materials with the same texels), tile i the i-th material's (palette i), and the vertices' alpha choosing the tile.
 * One pipeline stall for the set instead of one a material. `smaller`: which of its entries' bits say how far the
 * textures are halved (cell_textures; 0: whole). */
static void setup_set(setup_t *setup, unsigned s, const uint16_t *pals, unsigned smaller) {
    const uint8_t *p = set_table + 32 * s;
    const unsigned n = p[0];
    setup_palettes(setup, pals, n);
    const uint8_t *loaded[7];
    int addr[7], tmem = 0;
    for (unsigned i = 0; i < n; ++i) {
        mat_rec_t m = mat_read(mat_table, blob, be16(p + 4 + 4 * i));
        const unsigned axes = (p[4 + 4 * i + 3] & smaller) >> (smaller == 12 ? 2 : 0);
        if (axes) m = mat_smaller(m, axes);
        int at = -1;
        for (unsigned j = 0; j < i; ++j) if (loaded[j] == m.texels) at = addr[j];
        if (ONE_TEX_SCENERY && one_loaded) at = 0;   /* no load: whatever TMEM holds */
        loaded[i] = m.texels;
        if (at < 0) one_loaded = ONE_TEX_SCENERY;
        addr[i] = at < 0 ? tmem : at;
        setup_texture(setup, TILE0 + i, &m, (unsigned)addr[i], i, at < 0);
        if (at < 0) tmem += (((m.w / 2) + 7) & ~7) * m.h;
    }
}

/* The scenery's 64-texel textures halved along one axis, in place in the scene file at load (plan row 47: half the
 * texture loads, blurrier close up). Each new texel stands for a pair: the palette index whose light level is nearest
 * the pair's mean (a material's 16 indices are levels of one colour ramp: palette()); a cutout's see-through index
 * only where the pair's first texel has it. The axis is the one whose pairs differ least, so thin lines survive (the
 * road's lane marks run along t: halving across lost them). The material's size halves and MAT_HALF_S or MAT_HALF_T
 * shifts that coordinate down by one, so its texture coordinates stay as they are. Shared texels are halved once. */
static void halve_textures(uint32_t nmat) {
    const uint8_t **done = malloc((nmat ? nmat : 1) * sizeof *done);
    uint16_t *done_flag = malloc((nmat ? nmat : 1) * sizeof *done_flag);
    unsigned ndone = 0;
    for (uint32_t i = 0; i < nmat; ++i) {
        uint8_t *p = (uint8_t *)mat_table + i * 16;
        const mat_rec_t m = mat_read(mat_table, blob, i);
        if (!(m.flags & MAT_TEXTURED) || (m.w < 64 && m.h < 64)) continue;
        unsigned k = 0;
        while (k < ndone && done[k] != m.texels) ++k;
        uint8_t *t = (uint8_t *)m.texels;
        const unsigned pitch = m.w / 2;
        const uint8_t *lumas = m.ramps + 192;
#define TEXEL(x, y) ((t[(y) * pitch + (x) / 2] >> (((x) & 1) ? 0 : 4)) & 15)
        if (k == ndone) {   /* not yet halved: choose the axis, then halve */
            uint32_t err_s = UINT32_MAX, err_t = UINT32_MAX;
            if (m.w >= 64) {
                err_s = 0;
                for (unsigned y = 0; y < m.h; ++y)
                    for (unsigned x = 0; x < m.w; x += 2) err_s += abs((int)lumas[TEXEL(x, y)] - (int)lumas[TEXEL(x + 1, y)]);
            }
            if (m.h >= 64) {
                err_t = 0;
                for (unsigned y = 0; y < m.h; y += 2)
                    for (unsigned x = 0; x < m.w; ++x) err_t += abs((int)lumas[TEXEL(x, y)] - (int)lumas[TEXEL(x, y + 1)]);
            }
            const int along_s = err_s <= err_t;
            uint8_t pick[256];
            for (unsigned a = 0; a < 16; ++a)
                for (unsigned b = 0; b < 16; ++b) {
                    unsigned best = a;
                    if (!((m.flags & MAT_CUTOUT) && (a == 15 || b == 15))) {
                        const int want = (lumas[a] + lumas[b] + 1) / 2;
                        int err = 1 << 30;
                        for (unsigned n = 0; n < 16; ++n) {
                            if ((m.flags & MAT_CUTOUT) && n == 15) continue;
                            const int e = abs((int)lumas[n] - want);
                            if (e < err) { err = e; best = n; }
                        }
                    }
                    pick[a * 16 + b] = (uint8_t)best;
                }
            /* CI4, high nibble first. Across: row r's new bytes at r * pitch / 2; along: new row r from rows 2r and
             * 2r + 1, at r * pitch. Either way each byte written lies at or behind every byte still to be read. */
            if (along_s) {
                for (unsigned y = 0; y < m.h; ++y)
                    for (unsigned j = 0; j < m.w / 4; ++j) {
                        const unsigned x = 4 * j;
                        t[y * (pitch / 2) + j] = (uint8_t)(pick[TEXEL(x, y) * 16 + TEXEL(x + 1, y)] << 4 |
                                                           pick[TEXEL(x + 2, y) * 16 + TEXEL(x + 3, y)]);
                    }
            } else {
                for (unsigned y = 0; y < m.h / 2; ++y)
                    for (unsigned j = 0; j < pitch; ++j) {
                        const unsigned x = 2 * j;
                        t[y * pitch + j] = (uint8_t)(pick[TEXEL(x, 2 * y) * 16 + TEXEL(x, 2 * y + 1)] << 4 |
                                                     pick[TEXEL(x + 1, 2 * y) * 16 + TEXEL(x + 1, 2 * y + 1)]);
                    }
            }
            data_cache_hit_writeback(t, m.h * pitch);
            done[ndone] = m.texels;
            done_flag[ndone++] = along_s ? MAT_HALF_S : MAT_HALF_T;
        }
#undef TEXEL
        const uint16_t half = done_flag[k], flags = (uint16_t)(m.flags | half);
        const uint16_t w = half == MAT_HALF_S ? m.w / 2 : m.w, h = half == MAT_HALF_T ? m.h / 2 : m.h;
        p[0] = (uint8_t)(w >> 8); p[1] = (uint8_t)w; p[2] = (uint8_t)(h >> 8); p[3] = (uint8_t)h;
        p[4] = (uint8_t)(flags >> 8); p[5] = (uint8_t)flags;
    }
    free(done);
    free(done_flag);
}

/* Static palettes and solid-colour vertices, computed once at load. */
static uint16_t *static_palettes;       /* 16 entries a batch, uncached */
static uint32_t *set_batch;             /* per texture set: the batch whose lists cell_textures made last for it */
static uint32_t *place;                 /* each batch's place in its buffer */

/* A chunk's batches as they are drawn: by the CPU, a frame at a time, so that what is beside the picture costs the RSP and
 * the RDP nothing (plan row 167). Half the faces of the chunks in view are: a batch's quads are taken eight at a time, each
 * eight with its box, and a batch none of whose boxes is in the picture does not load its textures either.
 * A distance step: a race's (from STEP_FROM units on, by the chunk's nearest point), which leave out what no race's camera
 * would miss from there (tools/scene/draw_order.c choose_steps, plan row 154), or with all_depth, whose cameras are others,
 * the first two: every quad, or from FAR_DISTANCE on without the small ones. */
enum { STEPS = 4, FAR_DISTANCE = 200, FAR_BIT = 16, NEAR_BIT = 32 };   /* convert_cells.py's bits */
enum { LOAD_QUADS = 16 };   /* the quads in a vertex load, at most */
typedef struct { int16_t box[6]; uint8_t at[STEPS]; } group_t;   /* least, most, in the chunk's units; a bit a quad drawn at each step */
typedef struct {
    const uint8_t *verts;
    const group_t *groups;
    const uint32_t *textures[3];    /* the RDP commands for its palettes and textures (cell_textures): whole ones, those of
                                     * the third step, those of the last */
    uint8_t words[3];               /* their lengths */
    uint8_t steps, mode, surface, one_sided;
    uint16_t count, first;          /* of groups; the first one's place among the scene's (zone_out) */
} draw_t;
typedef struct { draw_t *draws; uint16_t free, count; } chunk_draws_t;   /* the first `free` without the depth buffer, farthest first */
static const float STEP_FROM[STEPS] = { -INFINITY, 30, 80, 150 };   /* draw_order.c's */
static int all_depth;   /* as the chunks in memory were made */
static unsigned step_at(float nearest) {
    if (all_depth) return nearest > (opt.far_from ? opt.far_from : FAR_DISTANCE) ? 1 : 0;
    if (opt.far_from && nearest > opt.far_from) return STEPS - 1;
    unsigned s = STEPS - 1;
    while (nearest <= STEP_FROM[s]) --s;
    return s;
}
static unsigned step_bit(unsigned s) { return !all_depth ? 1u << s : s == 0 ? NEAR_BIT : s == 1 ? FAR_BIT : 0; }
/* Far away the textures have more texels than the picture has pixels: at the last two steps they are loaded at half their
 * size (convert_cells.py small_axes), but not for a picture finer than 320 pixels across. */
static unsigned texture_step(unsigned s) { return small_tex || kx > 1 ? 0 : all_depth ? (s == 1) * 2u : s < 2 ? 0 : s - 1; }

/* Batch i ready to be drawn, but for its boxes (draw_boxes: when its vertices are read); its groups from g on. */
static void draw_make(draw_t *d, uint32_t i, const uint8_t *verts, group_t *g) {
    const batch_rec_t b = batch_at(i);
    const uint8_t *const quads = quad_steps + (b.vert_off - batch_at(0).vert_off) / 64;
    *d = (draw_t){ .verts = verts, .groups = g, .count = (uint16_t)((b.tris + GROUP - 1) / GROUP) };
#ifdef RENDER_DEBUG_HIDE   /* a material's batches left out (finding a course's surfaces in screenshots) */
    if ((b.material & 0x3fff) == RENDER_DEBUG_HIDE) return;
#endif
    for (unsigned s = 0; s < STEPS; ++s) {
        const unsigned bit = step_bit(s);
        if (b.steps & bit) d->steps |= (uint8_t)(1u << s);
        for (unsigned k = 0; k < d->count; ++k) {
            unsigned at = 0;
            for (unsigned q = 0; q < GROUP && k * GROUP + q < b.tris; ++q) at |= (quads[k * GROUP + q] & bit ? 1u : 0u) << q;
            g[k].at[s] = (uint8_t)at;
        }
    }
    d->one_sided = (b.flags & BATCH_ONE_SIDED) || opt.cull_scenery;
    /* shortcut: glass is drawn with its chunk, so scenery in a later chunk behind it covers it; a glass pass
     * after all the cells if that shows on the console. */
    d->surface = (uint8_t)((KIND_IS_DECAL(b.kind) ? SURFACE_DECAL : 0) | (b.kind == KIND_GLASS ? SURFACE_GLASS : 0) |
                           (b.flags & BATCH_NO_DEPTH && !all_depth ? SURFACE_NO_DEPTH : 0));
    /* Static batches carry their faces' colours in their vertices (convert_cells.py): solid ones exactly, textured ones as
     * each face's light over the palette's. */
    d->mode = opt.no_textures ? 0 : KIND_IS_SET(b.kind) ? 3 : mat_at(b.material).flags & MAT_TEXTURED ? 2 : 0;
}
/* The palettes and textures of a cell's batches, i0 to i1 - 1, as RDP commands (t3d_rdp_send_list), one list for all that
 * use the same set, from `out` on (NULL: only measured). Returns the words. */
static unsigned cell_textures(draw_t *draws, uint32_t i0, uint32_t i1, uint32_t *out) {
    static const uint8_t SMALLER[3] = { 0, 3, 12 };
    unsigned n = 0;
    for (uint32_t i = i0; i < i1; ++i) {
        draw_t *d = &draws[i - i0];
        if (!d->mode) continue;
        const batch_rec_t b = batch_at(i);
        unsigned small = 0;
        if (d->mode == 3) {
            const uint32_t like = set_batch[b.material];
            if (like >= i0 && like < i) {   /* made already */
                const draw_t *const e = &draws[like - i0];
                for (unsigned v = 0; v < 3; ++v) { d->textures[v] = e->textures[v]; d->words[v] = e->words[v]; }
                continue;
            }
            set_batch[b.material] = i;
            for (unsigned k = 0; k < set_table[32 * b.material]; ++k) small |= set_table[32 * b.material + 4 + 4 * k + 3];
        }
        for (unsigned v = 0; v < 3; ++v) {
            if (v && !(small & SMALLER[v])) { d->textures[v] = d->textures[0]; d->words[v] = d->words[0]; continue; }
            setup_t s;
            setup_new(&s);
            if (d->mode == 3) setup_set(&s, b.material, static_palettes + set_place[b.material] * 16, SMALLER[v]);
            else {
                const mat_rec_t m = mat_at(b.material);
                setup_palettes(&s, static_palettes + place[i] * 16, 1);
                setup_texture(&s, TILE0, &m, 0, 0, 1);
            }
            d->words[v] = (uint8_t)s.n;
            if (out) { d->textures[v] = out + n; memcpy(out + n, s.w, s.n * 4); }
            n += s.n;
        }
    }
    return n;
}
static void draw_boxes(const draw_t *d, group_t *g, unsigned quads) {
    for (unsigned k = 0; k < d->count; ++k) {
        const int16_t *v = (const int16_t *)(d->verts + k * GROUP * 64);   /* two vertices in 16 bytes, then their colours and texels */
        const unsigned n = quads - k * GROUP < GROUP ? quads - k * GROUP : GROUP;
        for (int a = 0; a < 3; ++a) {
            int least = INT16_MAX, most = INT16_MIN;
            for (unsigned p = 0; p < n * 2; ++p)
                for (int w = 0; w < 2; ++w) {
                    const int x = v[p * 16 + w * 4 + a];
                    if (x < least) least = x;
                    if (x > most) most = x;
                }
            g[k].box[a] = (int16_t)least; g[k].box[3 + a] = (int16_t)most;
        }
    }
}
/* ---- Actors ----------------------------------------------------------------- */
/* Everything the arcade draws besides the cells (tools/scene/convert_actors.py):
 * meshes in local coordinates, and per path frame the objects to draw with
 * their object-to-view matrices, read from the ROM a frame at a time. Every
 * face is lit each frame as the arcade lights it (lighting.h upstream), in
 * the object's own space: the light and the camera are moved there once per
 * object. Each draw of a mesh in a frame has its own vertex buffer (two
 * frames' worth, the RSP reading one while the CPU colours the other), so
 * only the colours are written. */
typedef struct { uint16_t first_batch, nbatch, first_face, nface; uint32_t vert_off; uint16_t nverts, shift; } amesh_t;
enum { ACT_ONE_SIDED = 0x4000 };   /* batch material bit 14: one-sided faces (convert_actors.py) */
typedef struct { uint16_t material, first_vert, nverts, ntris; uint32_t tri_off; uint16_t first_face, nface; } abatch_t;
typedef struct {
    int8_t n[3];                /* normal, times 127 (the lighting's vectors carry the 1/127) */
    uint8_t nverts;
    float nc;                   /* normal . centre (local units) */
    uint8_t diffuse, ambient, control, scale;
    uint16_t first_vert, pad;
} aface_t;

/* Frames the RDP has finished drawing (counted by render_end's detach
 * callback, in the RDP's order). A syncpoint only says the RSP got there: the
 * RDP, which reads textures, palettes and blocks' command buffers from RDRAM
 * itself, can be a frame or more behind on a console (not in ares, whose RDP
 * takes no time). Every buffer the RDP reads waits for this before it is
 * written again or freed. */
static volatile uint32_t rdp_frames_done;

/* Pass timing: when the RDP reaches the end of each pass (rdpq_sync_full's
 * callback), per frame in flight. Mark 0 is the frame's start. */
enum { PASS_MARKS = 6, PASS_SLOTS = 4 };
static volatile uint64_t pass_t[PASS_SLOTS][PASS_MARKS];
static volatile uint32_t pass_seen[PASS_SLOTS];
static uint64_t pass_sum[PASS_MARKS - 1];
static unsigned pass_frames;

/* Per frame in flight (by pass slot): what render_end's callback needs. */
static struct frame_info { surface_t *surface; uint32_t slot, timed; } frame_info[PASS_SLOTS];

static void pass_reached(void *arg) {
    const uint32_t v = (uint32_t)(uintptr_t)arg, slot = v >> 8, mark = v & 255;
    pass_t[slot][mark] = get_ticks();
    pass_seen[slot] |= 1u << mark;
}

/* Work the CPU may do while it waits for the RDP or a framebuffer (render_set_wait); never inside a recorded block. */
static void (*wait_fn)(void);
void render_set_wait(void (*fn)(void)) { wait_fn = fn; }
static int prefetch_step(void);   /* scenery read ahead in the waits (below, with the cells) */

/* A wait for the RDP put to use. Then 10 us off the memory's bus: a loop that only polls, its data and the interrupts'
 * evicting each other from the cache, fetched 3,000 lines a frame that the RDP then waited for (plan row 136). */
static void wait_step(void) {
    if (prefetch_step()) return;
    if (wait_fn) wait_fn();
    wait_ticks(TICKS_FROM_US(10));
}

static void wait_rdp_frame(uint32_t frame) {
    if ((int32_t)(rdp_frames_done - (frame + 1)) >= 0) return;
    rspq_flush();   /* the frame's last commands may still be in the CPU's queue buffer */
    while ((int32_t)(rdp_frames_done - (frame + 1)) < 0) wait_step();
}
static int rdp_done_with(uint32_t frame) { return (int32_t)(rdp_frames_done - (frame + 1)) >= 0; }

enum { ACT_VERT_RING = 2, ACT_RING = 3 };
static struct {
    uint8_t *file;
    const uint8_t *data, *mats, *meshes, *batches;
    uint32_t nmat, nmesh, nbatch, nface;
    pi_addr_t vertex_rom;       /* the vertices in the ROM: an instance's vertices are a DMA (fseek and fread: 450 us) */
    aface_t *faces;
    struct instance **buffers;  /* per mesh, per draw in a frame (instance_get) */
    uint16_t *instances, *drawn;
    uint32_t *last_drawn;       /* per mesh: the frame it was last drawn in */
    uint8_t *opaque;            /* per mesh: no glass in it */
    uint8_t *split;             /* per mesh: 0 not yet known, 1 drawn whole, 2 in parts (record_parts) */
    uint8_t *lit;               /* per mesh: the RSP can light it (lit_find) */
    uint16_t **strips;          /* per mesh with instances: its batches as triangle strips (mesh_strips), or NULL */
    uint32_t max_objects, max_batches;
    uint16_t *pals;             /* ACT_RING x max_batches palettes */
    T3DMat4FP *matrices;        /* ACT_RING x max_objects */
    uint8_t *lumas;             /* scratch: a mesh's face lights */
    /* The animated meshes (convert_actors.py's OUT.anm: the frame-counter animations): their records, their
     * vertices' points and texture coordinate sets, their faces' sides; a frame is read from the ROM when drawn. */
    FILE *anim_file;
    pi_addr_t anim_rom;         /* the file's body in the ROM: a frame is a DMA (fseek and fread cost 2 ms) */
    uint32_t nanim;
    struct anim { uint16_t mesh, frames, points, uvs, batches, flags; uint32_t data; uint16_t *map; } *anim;
    uint16_t *anim_of;          /* per mesh: its animation, 0xffff none */
    uint8_t *anim_frame;        /* scratch: one frame's data */
} act;

static amesh_t amesh_at(uint32_t i) {
    const uint8_t *p = act.meshes + i * 16;
    return (amesh_t){ be16(p), be16(p + 2), be16(p + 4), be16(p + 6), be32(p + 8), be16(p + 12), be16(p + 14) };
}
static abatch_t abatch_at(uint32_t i) {
    const uint8_t *p = act.batches + i * 16;
    return (abatch_t){ be16(p), be16(p + 2), be16(p + 4), be16(p + 6), be32(p + 8), be16(p + 12), be16(p + 14) };
}

static uint32_t anim_head_size(const struct anim *a) {   /* a frame's points, sets and materials, padded to 4 */
    return (6u * a->points + 4u * a->uvs + ((a->flags & 1) ? 2u * a->batches : 0u) + 3u) & ~3u;
}
static uint32_t anim_frame_size(const struct anim *a) {   /* on 8 bytes: the DMA's ROM and RAM ends then agree */
    return (anim_head_size(a) + 8u * amesh_at(a->mesh).nface + 7u) & ~7u;
}
static uint32_t anim_maps_size(const struct anim *a) {
    return ((uint32_t)amesh_at(a->mesh).nverts * 2u * (a->uvs ? 2u : 1u) + 7u) & ~7u;
}

static void load_anims(const char *mesh_name) {
    char name[64];
    const size_t len = strlen(mesh_name);
    if (len < 4 || len >= sizeof name) return;
    memcpy(name, mesh_name, len - 4); strcpy(name + len - 4, ".anm");
    if (!(act.anim_file = fopen(name, "rb"))) return;
    act.anim_rom = dfs_rom_addr(strncmp(name, "rom:/", 5) ? name : name + 5);
    assertf(act.anim_rom, "%s: no ROM address", name);
    uint8_t h[8];
    fread(h, 1, 8, act.anim_file);
    assertf(!memcmp(h, "ANM1", 4), "%s: not an animation file", name);
    act.nanim = be32(h + 4);
    act.anim = calloc(act.nanim, sizeof *act.anim);
    act.anim_of = malloc(act.nmesh * 2);
    memset(act.anim_of, 0xff, act.nmesh * 2);
    uint32_t most = 0;
    for (uint32_t i = 0; i < act.nanim; ++i) {
        uint8_t r[16];
        fseek(act.anim_file, 8 + 16 * i, SEEK_SET);
        fread(r, 1, 16, act.anim_file);
        struct anim *a = &act.anim[i];
        *a = (struct anim){ be16(r), be16(r + 2), be16(r + 4), be16(r + 6), be16(r + 8), be16(r + 10), be32(r + 12), NULL };
        if (a->mesh >= act.nmesh) continue;
        a->map = malloc(anim_maps_size(a));
        fseek(act.anim_file, a->data, SEEK_SET);
        fread(a->map, 1, anim_maps_size(a), act.anim_file);
        act.anim_of[a->mesh] = (uint16_t)i;
        if (anim_frame_size(a) > most) most = anim_frame_size(a);
    }
    /* Whole cache lines: the DMA invalidates the lines it lands in, which must hold nothing else. */
    act.anim_frame = memalign(16, (most + 31) & ~15u);
}

/* Frame f of an animated mesh into a vertex buffer and the mesh's faces: positions, texture coordinates, and each
 * face's normal, normal . centre and light on its lit side (in `pad`: the build's, for anim_luma); the batches'
 * materials of that frame (NULL: the batches' own). */
static const uint16_t *anim_apply(const struct anim *a, const amesh_t *mesh, uint8_t *verts, unsigned f) {
    /* dma_read leaves the cache alone: no dirty line may be written over the frame, no stale one read for it. */
    const uint32_t lines = (anim_frame_size(a) + 15u) & ~15u;
    data_cache_hit_writeback_invalidate(act.anim_frame, lines);
    dma_read(act.anim_frame, act.anim_rom + a->data + anim_maps_size(a) + f * anim_frame_size(a), anim_frame_size(a));
    data_cache_hit_invalidate(act.anim_frame, lines);
    const uint8_t *points = act.anim_frame, *uvs = points + 6u * a->points;
    /* A pair of vertices at a time, by halves: a memcpy of 6 bytes goes byte by byte (nothing says they lie on even ones). */
    const uint16_t *at = a->map, *uv_at = a->uvs ? a->map + mesh->nverts : NULL;
    uint16_t *to = (uint16_t *)verts;
    for (unsigned v = 0; v < mesh->nverts; v += 2, to += 16) {
        const uint16_t *p = (const uint16_t *)points + 3u * *at++, *q = (const uint16_t *)points + 3u * *at++;
        to[0] = p[0]; to[1] = p[1]; to[2] = p[2];
        to[4] = q[0]; to[5] = q[1]; to[6] = q[2];
        if (!uv_at) continue;
        const uint16_t *s = (const uint16_t *)uvs + 2u * *uv_at++, *r = (const uint16_t *)uvs + 2u * *uv_at++;
        to[12] = s[0]; to[13] = s[1]; to[14] = r[0]; to[15] = r[1];
    }
    const uint8_t *rec = act.anim_frame + anim_head_size(a);
    for (unsigned fi = 0; fi < mesh->nface; ++fi, rec += 8) {
        aface_t *fc = &act.faces[mesh->first_face + fi];
        fc->n[0] = (int8_t)rec[0]; fc->n[1] = (int8_t)rec[1]; fc->n[2] = (int8_t)rec[2];
        fc->pad = rec[3];
        memcpy(&fc->nc, rec + 4, 4);
    }
    return (a->flags & 1) ? (const uint16_t *)(uvs + 4u * a->uvs) : NULL;
}

/* The faces' bytes as floats, by table: a load where the VR4300's int-to-float conversion takes several cycles
 * (six of them a face). s8f: a normal component (int8, indexed by its byte), u8f: the light's bytes. */
static float s8f[256], u8f[256];

/* An animated face's light (face_luma without specular): its lit side's, from the build, or its ambient when the
 * light and the eye are on opposite sides of it. */
static inline unsigned anim_luma(const aface_t *f, const float Lo[3], const float To[3], int turns) {
    const float n0 = s8f[(uint8_t)f->n[0]], n1 = s8f[(uint8_t)f->n[1]], n2 = s8f[(uint8_t)f->n[2]];
    const float dotl = n0 * Lo[0] + n1 * Lo[1] + n2 * Lo[2];
    const float dotp = f->nc + n0 * To[0] + n1 * To[1] + n2 * To[2];
    if (dotl * dotp < 0) return f->ambient;
    if (!turns) return f->pad;   /* else it moves about: the light is not the build's */
    const float l = fabsf(dotl) * u8f[f->diffuse] + u8f[f->ambient];
    return l > 255.0f ? 255 : (unsigned)l;
}

/* ---- Cars lit by the RSP (plan row 133) ------------------------------------- */
/* face_luma's light on tiny3d's RSP program (t3d_face_light_*, patches/tiny3d/0003). The CPU coloured every face of every
 * car near anew each time it turned, some 700 faces and 3,000 vertices a frame in the pack, each car from a copy of its
 * mesh for each of two frames. Now a mesh has one copy, its corners holding their face's normal and its material's
 * colour, and a frame costs the CPU its matrix alone. What it takes, and what the cars' models give:
 *   - faces seen from their front only (one-sided): a face's light is then never that of its back;
 *   - one set of light values a batch (all have);
 *   - ramps, a material's colours at the light's 64 levels, in a straight line up to white (they are, within 8 of 255).
 * The arcade cuts a colour off at white after texture and light, the RDP the light before the texture. So the vertices
 * hold a material's colour with its brightest part full, and the light is scaled to it: at half that part is white
 * (LIT_WHITE). Up to there shade does it; past it the RSP picks the texture's tile, whose palette is that much brighter
 * and cut off at white as the arcade's. The colour's other parts go on to white there, by shade: wholly on a surface
 * without a texture, which is then the arcade's exactly, and half as fast on one with (LIT_SPARE), between what is right
 * for its brightest texels and its darkest. Three tables of brightness serve all the cars' textures but one (LIT_TABLES):
 * one bank of palettes for every car, in place of one a batch.
 * The rest (flags, cones, birds, smoke, and the windows, whose texture moves) is coloured by the CPU as before. */
#define LIT_WHITE (255.0f / 31.5f)      /* the slope of a ramp white at half the light */
/* The arcade's light is a little longer than one (1.094), the RSP's at most one: this much shorter, its surfaces' light
 * that much more (the highlight's eight times over: LIT_GLINT, half of it as the RSP takes it twice). */
#define LIT_LENGTH 1.1f
#define LIT_GLINT 1.0718f
enum { LIT_TABLES = 3, LIT_LEVELS = 8, LIT_PALS = 16, LIT_SPARE = 128 };
/* The palette of each table (4n; 63 - 4n with the last entry clear; 4n with it clear) at each of the RSP's levels, and
 * each palette's light, of 255, over the half: the middle of the levels it serves (the first serves all below too). */
static const uint8_t lit_pal[LIT_TABLES][LIT_LEVELS] = {
    { 0, 1, 2, 3, 4, 5, 6, 7 }, { 8, 9, 10, 10, 11, 11, 11, 11 }, { 12, 13, 14, 14, 15, 15, 15, 15 } };
static const uint8_t lit_pal_light[LIT_PALS] = { 131, 152, 168, 184, 200, 216, 232, 248, 131, 152, 174, 210, 131, 152, 174, 240 };
/* At night a car in the light of a lamp (car_lamps) has its colours brighter: LAMP_LEVELS steps from the night's to
 * LAMPLIGHT, a set of palettes and a colour for the untextured faces each. */
enum { LAMP_LEVELS = 8 };
static const uint8_t LAMPLIGHT[3] = { 255, 244, 214 };
static uint16_t lit_pals[LAMP_LEVELS][LIT_PALS * 16] __attribute__((aligned(16)));
static uint32_t lit_tints[LAMP_LEVELS];

static void lit_palettes(void) {    /* in the weather's colour (as tint) */
    const uint8_t *const tint_ = night ? NIGHT : weather == RENDER_AUTUMN ? AUTUMN : NULL;
    lit_tinted = tint_ != NULL;
    for (unsigned at = 0; at < (night ? LAMP_LEVELS : 1) * LIT_PALS * 16u; ++at) {
            const unsigned level = at / (LIT_PALS * 16), i = at / 16 % LIT_PALS, n = at % 16;
            uint8_t lamp[3];
            const uint8_t *const k = tint_ ? lamp : NULL;
            for (int a = 0; k && a < 3; ++a)
                lamp[a] = (uint8_t)(tint_[a] + ((int)LAMPLIGHT[a] - tint_[a]) * (int)level / (LAMP_LEVELS - 1));
            if (k) lit_tints[level] = (uint32_t)k[0] << 24 | (uint32_t)k[1] << 16 | (uint32_t)k[2] << 8 | 0xff;
            unsigned l = (i >= 8 && i < 12 ? 63 - 4 * n : 4 * n) * lit_pal_light[i] * 255 / (63 * 128);
            if (l > 255) l = 255;
            lit_pals[level][i * 16 + n] = rgba5551((uint8_t)(k ? l * k[0] >> 8 : l), (uint8_t)(k ? l * k[1] >> 8 : l),
                                            (uint8_t)(k ? l * k[2] >> 8 : l), i < 8 || n < 15);
        }
    data_cache_hit_writeback(lit_pals, sizeof lit_pals);
}

/* A textured material's table, LIT_TABLES if it has none. */
static unsigned lit_table(const mat_rec_t *m) {
    const uint8_t *l = m->ramps + 192;
    const unsigned t = !(m->flags & MAT_CUTOUT) ? 0 : l[0] ? 1 : 2;
    for (unsigned n = 0; n < 16; ++n) if (l[n] != (t == 1 ? 63 - 4 * n : 4 * n)) return LIT_TABLES;
    return t;
}

/* A material's colour, its brightest part full, and that part's slope over LIT_WHITE. */
static float lit_ramp(const mat_rec_t *m, uint8_t rgb[3]) {
    unsigned i = 32, top = 0;
    for (; i > 1; --i) {   /* where the ramps are not white yet */
        top = m->ramps[i] > m->ramps[64 + i] ? m->ramps[i] : m->ramps[64 + i];
        if (m->ramps[128 + i] > top) top = m->ramps[128 + i];
        if (top <= 250) break;
    }
    for (int a = 0; a < 3; ++a) rgb[a] = top ? (uint8_t)(m->ramps[64 * a + i] * 255u / top) : 0;
    const float f = (float)top / ((float)i * LIT_WHITE);
    return f < 1.0f ? f : 1.0f;
}

/* Which meshes the RSP can light. */
static void lit_find(void) {
    act.lit = malloc(act.nmesh);
    for (uint32_t m = 0; m < act.nmesh; ++m) {
        const amesh_t mesh = amesh_at(m);
        act.lit[m] = mesh.nbatch && !(act.anim_of && act.anim_of[m] != 0xffff);
        for (unsigned bi = 0; bi < mesh.nbatch && act.lit[m]; ++bi) {
            const abatch_t b = abatch_at(mesh.first_batch + bi);
            const mat_rec_t mt = mat_read(act.mats, act.data, b.material & 0x3fff);
            if (!(b.material & ACT_ONE_SIDED) || (mt.flags & MAT_TEXTURED && lit_table(&mt) == LIT_TABLES)) act.lit[m] = 0;
            const aface_t *f = &act.faces[b.first_face];
            for (unsigned i = 1; i < b.nface && act.lit[m]; ++i)
                if (f[i].diffuse != f->diffuse || f[i].ambient != f->ambient || !f[i].control != !f->control || f[i].scale != f->scale) act.lit[m] = 0;
        }
    }
    lit_palettes();
}

static void load_actors(const char *mesh_name) {
    act.vertex_rom = vertices_rom(mesh_name);   /* the vertices stay in the ROM (instance_get) */
    int bytes = 0;
    FILE *const f = asset_fopen(mesh_name, &bytes);
    setvbuf(f, NULL, _IONBF, 0);
    uint8_t h[24];
    fread(h, 1, 24, f);
    assertf(!memcmp(h, "ACT3", 4), "%s: not an actor file (ACT3: rebuild it)", mesh_name);
    act.nmat = be32(h + 4); act.nmesh = be32(h + 8); act.nbatch = be32(h + 12); act.nface = be32(h + 16);
    /* The tables (materials, meshes, batches) and the blob stay in memory; the
     * faces only until they are converted to floats below. */
    const uint32_t tables = 24 + (act.nmat + act.nmesh + act.nbatch) * 16;
    const uint32_t faces_end = tables + act.nface * 16;
    const uint32_t blob_at = faces_end + (16 - faces_end % 16) % 16, blob_size = (uint32_t)bytes - blob_at;
    act.file = memalign(16, tables);
    memcpy(act.file, h, 24);
    read_fed(act.file + 24, tables - 24, f);
    /* The faces, the largest block (537 KB), where they stay, converted below: read apart, the two together found no
     * room after an Expert race in spectator mode (ares, 23 December). */
    _Static_assert(sizeof *act.faces == 16, "a face converts in place");
    act.faces = malloc(act.nface * 16);
    assertf(act.faces, "no memory for the cars' faces");
    read_fed(act.faces, act.nface * 16, f);
    fread(h, 1, blob_at - faces_end, f);
    uint8_t *blob_data = memalign(16, blob_size);
    assertf(blob_data, "no memory for the cars' textures");
    read_fed(blob_data, blob_size, f);
    fclose(f);
    act.mats = act.file + 24;
    act.meshes = act.mats + act.nmat * 16;
    act.batches = act.meshes + act.nmesh * 16;
    act.data = blob_data;
    data_cache_hit_writeback(blob_data, blob_size);

    /* Faces with n . centre, each in place (a mesh's faces are its own); their bytes as floats by table (face_luma). */
    for (int i = 0; i < 256; ++i) { s8f[i] = (float)(int8_t)i; u8f[i] = (float)i; }
    uint32_t most_faces = 0;
    for (uint32_t m = 0; m < act.nmesh; ++m) {
        const amesh_t mesh = amesh_at(m);
        if (mesh.nface > most_faces) most_faces = mesh.nface;
        if (m % 64 == 0) render_idle();
        const float inv = 1.0f / (float)(1 << mesh.shift);
        for (uint32_t i = mesh.first_face; i < mesh.first_face + mesh.nface; ++i) {
            aface_t *a = &act.faces[i];
            uint8_t f[16];
            memcpy(f, a, 16);
            for (int k = 0; k < 3; ++k) a->n[k] = (int8_t)f[k];
            a->nc = 0;
            for (int k = 0; k < 3; ++k) a->nc += (int8_t)f[k] / 127.0f * (int16_t)be16(f + 3 + 2 * k) * inv;
            a->diffuse = f[9]; a->ambient = f[10]; a->control = f[11]; a->scale = f[12];
            a->first_vert = be16(f + 13); a->nverts = f[15];
        }
    }
    act.buffers = calloc(act.nmesh, sizeof *act.buffers);
    act.instances = calloc(act.nmesh, 2);
    act.drawn = calloc(act.nmesh, 2);
    act.last_drawn = calloc(act.nmesh, 4);
    act.split = calloc(act.nmesh, 1);
    act.opaque = malloc(act.nmesh);
    for (uint32_t m = 0; m < act.nmesh; ++m) {
        const amesh_t mesh = amesh_at(m);
        act.opaque[m] = 1;
        for (unsigned bi = 0; bi < mesh.nbatch; ++bi)
            if (mat_read(act.mats, act.data, abatch_at(mesh.first_batch + bi).material & 0x3fff).flags & MAT_GLASS) act.opaque[m] = 0;
    }
    act.strips = calloc(act.nmesh, sizeof *act.strips);
    act.max_objects = RENDER_MAX_OBJECTS;
    act.max_batches = 0;
    for (uint32_t m = 0; m < act.nmesh; ++m) if (amesh_at(m).nbatch > act.max_batches) act.max_batches = amesh_at(m).nbatch;
    act.max_batches *= RENDER_MAX_OBJECTS;
    act.pals = NULL;   /* palettes live with each instance (instance_get) */
    act.matrices = malloc_uncached_aligned(16, ACT_RING * act.max_objects * sizeof(T3DMat4FP) + 16);
    act.lumas = malloc(most_faces + 1);
    load_anims(mesh_name);
    lit_find();
}

/* The `draw`th draw of a mesh in a frame (NULL: no memory for it): its own vertex copies and palettes,
 * one set per ring half, and for each half a command block recorded once that
 * draws the mesh from them. A frame then only writes the colours and runs the
 * block (recording the commands every frame cost the CPU about 40 us a batch). */
struct instance {
    uint8_t *verts[ACT_VERT_RING];
    uint16_t *pals[ACT_VERT_RING];
    uint8_t *tops[ACT_VERT_RING];   /* the light each palette was made at (0: none yet), after the palettes */
    rspq_block_t *block[ACT_VERT_RING];
    uint32_t bytes;             /* about what it holds: its vertex and palette copies, its blocks */
    float lit[ACT_VERT_RING][6];    /* the light and depth axis (object space) each buffer was coloured with */
    uint16_t uv[ACT_VERT_RING][2];  /* the reflection offset each buffer's texture coordinates hold (scroll) */
    uint8_t coloured[ACT_VERT_RING];
    uint32_t coloured_at[ACT_VERT_RING];    /* the frame each buffer was last coloured */
    uint8_t frame[ACT_VERT_RING];   /* an animated mesh's frame each buffer holds */
    uint8_t shown;              /* an animated mesh's buffer last drawn: drawn again while it will do (RENDER_POSE_STEP) */
    uint16_t *mats[ACT_VERT_RING];  /* an animated mesh whose materials change: those each block was recorded with */
    /* A mesh drawn in parts (act.split 2): a block a batch in place of block[], and each batch's bounding sphere
     * (centre, radius: the mesh's units) for the frame its vertices hold. */
    rspq_block_t **parts[ACT_VERT_RING];
    float (*spheres[ACT_VERT_RING])[4];
    uint8_t shared;             /* lit by the RSP: one copy, [0] of each, for every draw and frame (lit_instance) */
};
/* The instances' memory: past ACT_BUDGET with the heap not roomy (heap_roomy), those of the meshes drawn longest ago
 * go, two frames idle at least (the attract draws hundreds of meshes, some of hundreds of vertices, in seconds). */
enum { ACT_BUDGET = 1280 * 1024 };
static uint32_t act_bytes;
static void instances_evict_idle(uint32_t frame, uint32_t idle);
static int instances_evict_oldest(uint32_t frame);
static int heap_room(uint32_t frame, uint32_t total, uint32_t largest);

/* The objects' triangles as tiny3d's triangle strips (plan row 57): one RSP command a batch in place of one a
 * triangle, and 2 bytes an index in place of 8 a triangle in every instance's blocks. A strip's triangle k is
 * (s[k], s[k+1], s[k+2]), every other one wound the other way (as tiny3d draws it); an index flagged 0x8000 starts a
 * new strip. The faces are mostly quads with their own vertices: about 2.1 indices a triangle. */

/* Extends a strip whose last edge is a, b and that holds an odd number of triangles: the triangles not yet used that
 * continue it, wound as they are, appended to out. out NULL: counted only, `used` left as it was. */
static unsigned strip_grow(const uint8_t *tri, unsigned ntris, uint8_t *used, unsigned a, unsigned b, int16_t *out) {
    uint8_t took[256];
    unsigned n = 0;
    for (;;) {
        const unsigned u = n & 1 ? a : b, v = n & 1 ? b : a;   /* the next triangle's shared edge, as it is wound */
        unsigned j = 0, x = 0;
        for (; j < ntris; ++j) {
            const uint8_t *p = tri + 3 * j;
            if (used[j]) continue;
            if (p[0] == u && p[1] == v) { x = p[2]; break; }
            if (p[1] == u && p[2] == v) { x = p[0]; break; }
            if (p[2] == u && p[0] == v) { x = p[1]; break; }
        }
        if (j == ntris) break;
        used[j] = 1;
        took[n] = (uint8_t)j;
        if (out) out[n] = (int16_t)x;
        ++n;
        a = b; b = x;
    }
    if (!out) for (unsigned i = 0; i < n; ++i) used[took[i]] = 0;
    return n;
}

/* A batch's triangles (three vertex numbers each, at most 256) as strips, each started on the edge that makes it
 * longest. out: room for 3 x ntris. Returns the indices written. */
static unsigned strip_batch(const uint8_t *tri, unsigned ntris, int16_t *out) {
    uint8_t used[256] = { 0 };
    unsigned n = 0;
    for (unsigned t = 0; t < ntris; ++t) {
        if (used[t]) continue;
        used[t] = 1;
        unsigned r = 0, most = 0;
        for (unsigned k = 0; k < 3; ++k) {
            const unsigned len = strip_grow(tri, ntris, used, tri[3 * t + (k + 1) % 3], tri[3 * t + (k + 2) % 3], NULL);
            if (len > most) { most = len; r = k; }
        }
        for (unsigned k = 0; k < 3; ++k) out[n + k] = tri[3 * t + (r + k) % 3];
        if (n) out[n] = (int16_t)(out[n] | 0x8000);
        n += 3;
        n += strip_grow(tri, ntris, used, (uint16_t)out[n - 2], (uint16_t)out[n - 1], out + n);
    }
    return n;
}

/* tiny3d's vertex buffer (rsp_tiny3d.rspl): a strip's indices are read into its end, past the batch's vertices. */
enum { T3D_VERT_SLOTS = 70, T3D_VERT_BYTES = 36 };

/* A mesh's batches as strips: per batch its first index (counted from the start) and its count (0: drawn a triangle
 * at a time, its indices not fitting beside its vertices), then the indices, converted for tiny3d
 * (t3d_indexbuffer_convert), each batch's on 8 bytes (the RSP reads them by DMA as it draws). NULL: no memory. */
static uint16_t *mesh_strips(const amesh_t *mesh, uint32_t *bytes) {
    int16_t tmp[3 * 256];
    uint16_t *s = NULL;
    for (int pass = 0; pass < 2; ++pass) {
        uint32_t at = (2u * mesh->nbatch + 3) & ~3u;   /* indices, from the start: the table first */
        for (unsigned bi = 0; bi < mesh->nbatch; ++bi) {
            const abatch_t b = abatch_at(mesh->first_batch + bi);
            unsigned n = b.ntris <= 256 && b.nverts <= T3D_VERT_SLOTS ? strip_batch(act.data + b.tri_off, b.ntris, tmp) : 0;
            if ((int)(2 * n + 8) > (T3D_VERT_SLOTS - (int)b.nverts) * T3D_VERT_BYTES) n = 0;   /* 8: the DMA's alignment */
            if (pass) {
                s[2 * bi] = (uint16_t)at;
                s[2 * bi + 1] = (uint16_t)n;
                memcpy(s + at, tmp, 2 * n);
                t3d_indexbuffer_convert((int16_t *)(s + at), (int)n);
            }
            at += (n + 3) & ~3u;
        }
        if (!pass) {
            *bytes = 2 * at;
            if (!heap_fits(*bytes, *bytes) || !(s = memalign(16, *bytes))) return NULL;
        }
    }
    data_cache_hit_writeback(s, *bytes);
    return s;
}

/* A batch's triangles, recorded: as strips when the mesh has them, else one command a triangle. */
static void draw_batch_tris(const uint16_t *strips, unsigned bi, const abatch_t *b) {
    const unsigned n = strips ? strips[2 * bi + 1] : 0;
    if (n) t3d_tri_draw_strip((int16_t *)(strips + strips[2 * bi]), (int)n);
    else {
        const uint8_t *tri = act.data + b->tri_off;
        for (unsigned t = 0; t < b->ntris; ++t, tri += 3) t3d_tri_draw(tri[0], tri[1], tri[2]);
    }
}

static rspq_block_t *record_instance(unsigned mi, const uint8_t *verts, const uint16_t *pals, unsigned npal,
                                     const uint16_t *mats, const uint16_t *strips) {
    const amesh_t mesh = amesh_at(mi);
    rspq_block_begin();
    draw_state_t st = DRAW_STATE_INIT;
    /* Every face of the actors winds the same way about its normal (checked over the catalogue's 29637), so
     * the side facing away can be culled: tiny3d's "front" under this projection (in ares, CULL_BACK leaves
     * the cars' insides and CULL_FRONT the picture as it was). One-sided batches (bit 14) always, as the arcade
     * does; every batch with opt.cull. */
    extra_drawflags = opt.cull ? CULL_INSIDES : 0;
    const uint16_t *pal = pals;
    for (unsigned bi = 0; bi < mesh.nbatch; ++bi) {
        const abatch_t b = abatch_at(mesh.first_batch + bi);
        const mat_rec_t mt = mat_read(act.mats, act.data, mats ? mats[bi] : b.material & 0x3fff);
        const int cull = opt.cull || (b.material & ACT_ONE_SIDED) ? CULL_INSIDES : 0;
        if (cull != extra_drawflags) {   /* the draw flags again with the next material */
            extra_drawflags = cull;
            if (st.mode == 3) t3d_state_set_alpha_to_tile(false);
            st.mode = -1;
        }
        /* Decals (faces on other faces: liveries) after the rest of the mesh,
         * where the depth equals what is there. */
        /* Glass (the arcade draws it on every other pixel) last in the mesh: half blended over what is drawn,
         * depth compared but not written, as the scenery's. Its vertices carry alpha 0x80. */
        const unsigned surface = (b.material & 0x8000 ? SURFACE_DECAL : 0) | (mt.flags & MAT_GLASS ? SURFACE_GLASS : 0);
        use_material(&st, &mt, 1, pal, pals + npal * 16, surface);
        if (mt.flags & MAT_TEXTURED) pal += 16;
        t3d_vert_load((const T3DVertPacked *)(verts + b.first_vert * 16), 0, b.nverts);
        draw_batch_tris(strips, bi, &b);
        block_cap();
        t3d_tri_sync();
    }
    block_end_fog(&st);
    extra_drawflags = 0;
    return rspq_block_end();
}

/* Meshes larger than this (world units, their box's longest side) are drawn in parts: the moving scenery's world-wide
 * meshes (Advanced's, Expert's: strips and areas hundreds of units long) were drawn whole wherever a sliver showed,
 * every batch's palette and texture loaded and every face transformed: Advanced's grid, 4.5 ms of RDP for 2.4% of
 * the screen (§0, 17 December; the screen in ares). */
#ifndef RENDER_SPLIT_SIZE
#define RENDER_SPLIT_SIZE 60.0f
#endif
enum { PARTS_MAX = 64 };   /* a mask's bits */
/* The moving scenery's parts farther than this (view depth, world units: a car about 2 of the arcade's 384 rows
 * tall) are not drawn (plan row 51): flags, banners and boards a few pixels across, most of its cost. */
#ifndef RENDER_PLACED_FAR
#define RENDER_PLACED_FAR 100.0f   /* times its radius: about 3 of the N64's rows tall */
#endif
#ifndef RENDER_ANIM_FAR
#define RENDER_ANIM_FAR 120.0f
#endif

/* A batch on its own: every mode it needs set at its start and put back at its end, as it may follow any other. */
static void record_parts(unsigned mi, const uint8_t *verts, const uint16_t *pals, unsigned npal, const uint16_t *mats,
                         const uint16_t *strips, rspq_block_t **out) {
    const amesh_t mesh = amesh_at(mi);
    const uint16_t *pal = pals;
    for (unsigned bi = 0; bi < mesh.nbatch; ++bi) {
        const abatch_t b = abatch_at(mesh.first_batch + bi);
        const mat_rec_t mt = mat_read(act.mats, act.data, mats ? mats[bi] : b.material & 0x3fff);
        const unsigned surface = (b.material & 0x8000 ? SURFACE_DECAL : 0) | (mt.flags & MAT_GLASS ? SURFACE_GLASS : 0);
        rspq_block_begin();
            extra_drawflags = opt.cull || (b.material & ACT_ONE_SIDED) ? CULL_INSIDES : 0;
        draw_state_t st = DRAW_STATE_INIT;
        use_material(&st, &mt, 1, pal, pals + npal * 16, surface);
        if (mt.flags & MAT_TEXTURED) pal += 16;
        t3d_vert_load((const T3DVertPacked *)(verts + b.first_vert * 16), 0, b.nverts);
        draw_batch_tris(strips, bi, &b);
        block_cap();
        t3d_tri_sync();
        block_end_fog(&st);
        out[bi] = rspq_block_end();
    }
    extra_drawflags = 0;
}

/* A face's normal as its corners hold it, five, six and five bits, signed; its length squared, up to 1.1. */
static float lit_normal(const aface_t *f, int n[3]) {
    float length = 0;
    for (int a = 0; a < 3; ++a) {
        const int most = a == 1 ? 32 : 16;
        n[a] = (int)lrintf((float)f->n[a] * (-1.0f / 127.0f) * (float)most);
        if (n[a] >= most) n[a] = most - 1;
        length += (float)(n[a] * n[a]) / (float)(most * most);
    }
    return length;
}

/* A mesh for the RSP to light: its vertices' normals and colours, once. The normals point into the cars: turned round,
 * they are those of the light's side. The player's shadow, the see-through black, is darker under autumn's sun. */
static void lit_colour(const amesh_t *mesh, uint8_t *verts) {
    for (unsigned bi = 0; bi < mesh->nbatch; ++bi) {
        const abatch_t b = abatch_at(mesh->first_batch + bi);
        const mat_rec_t mt = mat_read(act.mats, act.data, b.material & 0x3fff);
        uint8_t c[3];
        lit_ramp(&mt, c);
        const uint32_t alpha = (!(mt.flags & MAT_GLASS) ? 0x100 : weather == RENDER_AUTUMN && !(mt.flags & MAT_TEXTURED) &&
                                solid_rgba(&mt, 255) == 0xff ? 0xc8 : 0x80) / 2;   /* the RSP doubles it */
        const uint32_t rgba = (uint32_t)c[0] << 24 | (uint32_t)c[1] << 16 | (uint32_t)c[2] << 8 | alpha;
        for (unsigned i = b.first_face; i < (unsigned)b.first_face + b.nface; ++i) {
            const aface_t *f = &act.faces[i];
            int n[3];
            lit_normal(f, n);
            const uint16_t normal = (uint16_t)((n[0] & 31) << 11 | (n[1] & 63) << 5 | (n[2] & 31));
            for (unsigned v = f->first_vert; v < (unsigned)f->first_vert + f->nverts; ++v) {
                *(uint16_t *)(verts + (v >> 1) * 32 + 8 * (v & 1) + 6) = normal;
                *(uint32_t *)(verts + (v >> 1) * 32 + 16 + 4 * (v & 1)) = rgba;
            }
        }
    }
}

/* One of its batches, into a block: its surface's light, its material, its triangles. */
static void lit_batch(draw_state_t *st, unsigned mi, const amesh_t *mesh, unsigned bi, const uint8_t *verts) {
    const abatch_t b = abatch_at(mesh->first_batch + bi);
    const mat_rec_t mt = mat_read(act.mats, act.data, b.material & 0x3fff);
    const aface_t *f = &act.faces[b.first_face];
    int d = f->diffuse, a = f->ambient, sp = f->control ? f->scale : 0;
    if (weather == RENDER_AUTUMN) {   /* harsh: a straight line too, over its floor */
        const int low = harsh[a], high = harsh[a + d > 255 ? 255 : a + d];
        d = high - low; a = low; sp = sp * 7 / 4 > 255 ? 255 : sp * 7 / 4;
    }
    uint8_t c[3];
    const float scale = lit_ramp(&mt, c);
    d = (int)lrintf((float)d * scale * LIT_LENGTH); a = (int)lrintf((float)a * scale); sp = (int)lrintf((float)sp * scale * LIT_GLINT);
    if (d > 255) d = 255;
    if (sp > 255) sp = 255;
    const int textured = mt.flags & MAT_TEXTURED && !opt.no_textures;
    t3d_face_light_set_surface((uint8_t)d, (uint8_t)a, (uint8_t)sp, textured ? LIT_SPARE : 0);
    setup_t setup;
    setup_new(&setup);
    use_mode(st, &setup, textured ? 2 : 0, (b.material & 0x8000 ? SURFACE_DECAL : 0) | (mt.flags & MAT_GLASS ? SURFACE_GLASS : 0));
    if (textured) {
        /* a tile for each level its light can reach, the same texels */
        const unsigned table = lit_table(&mt);
        float longest = 0;
        for (unsigned i = 0; i < b.nface; ++i) {
            int n[3];
            const float length = lit_normal(&f[i], n);
            if (length > longest) longest = length;
        }
        /* The most its faces can get, from what the RSP was given: a normal is not quite of length one, a glint up to
         * two. One tile too few, and the face turned right at the light has another texture's. */
        const unsigned light = (unsigned)((float)d * sqrtf(longest)) + (unsigned)(a + 2 * sp) + 2;
        const unsigned tiles = light < 144 ? 1 : light > 255 ? LIT_LEVELS : (light - 128) / 16 + 1;
        const int load = st->material != mt.texels && !(ONE_TEX_OBJECTS && one_loaded), palette = (int)(table * 16 + tiles);
        if (load || st->palette != palette)
            for (unsigned t = 0; t < tiles; ++t) setup_texture(&setup, TILE0 + t, &mt, 0, lit_pal[table][t], load && !t);
        if (load) { one_loaded = ONE_TEX_OBJECTS; st->material = mt.texels; }
        st->palette = palette;
    }
    setup_send(&setup);
    t3d_vert_load((const T3DVertPacked *)(verts + b.first_vert * 16), 0, b.nverts);
    draw_batch_tris(act.strips[mi], bi, &b);
    block_cap();
    t3d_tri_sync();
}

/* Its block, or one a batch into `parts`. The palettes are in TMEM and the light's direction set by submit_objects. */
static rspq_block_t *record_lit(unsigned mi, const uint8_t *verts, rspq_block_t **parts) {
    const amesh_t mesh = amesh_at(mi);
    draw_state_t st = DRAW_STATE_INIT;
    rspq_block_t *whole = NULL;
    extra_drawflags = CULL_INSIDES;
    lit_mode = 1;
    for (unsigned bi = 0; bi < mesh.nbatch; ++bi) {
        if (!bi || parts) {
            st = (draw_state_t)DRAW_STATE_INIT;
            rspq_block_begin();
            t3d_face_light_set_enabled(true);
        }
        lit_batch(&st, mi, &mesh, bi, verts);
        if (parts || bi + 1u == mesh.nbatch) {
            block_end_fog(&st);
            t3d_face_light_set_enabled(false);
            whole = rspq_block_end();
            if (parts) parts[bi] = whole;
        }
    }
    lit_mode = 0;
    extra_drawflags = 0;
    return parts ? NULL : whole;
}

/* Each batch's bounding sphere from the vertices a buffer holds (a box's centre, the farthest corner from it). */
static void part_spheres(const amesh_t *mesh, const uint8_t *verts, float (*out)[4]) {
    for (unsigned bi = 0; bi < mesh->nbatch; ++bi) {
        const abatch_t b = abatch_at(mesh->first_batch + bi);
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        for (unsigned v = b.first_vert; v < (unsigned)b.first_vert + b.nverts; ++v) {
            const int16_t *p = (const int16_t *)(verts + (v >> 1) * 32 + 8 * (v & 1));
            for (int a = 0; a < 3; ++a) { lo[a] = fminf(lo[a], p[a]); hi[a] = fmaxf(hi[a], p[a]); }
        }
        float r2 = 0;
        for (int a = 0; a < 3; ++a) {
            out[bi][a] = 0.5f * (lo[a] + hi[a]);
            r2 += (hi[a] - out[bi][a]) * (hi[a] - out[bi][a]);
        }
        out[bi][3] = sqrtf(r2);
    }
}

/* Whether a mesh is drawn in parts: its box's longest side (world units) past RENDER_SPLIT_SIZE. */
static int mesh_splits(const amesh_t *mesh, const uint8_t *verts) {
    if (mesh->nbatch < 2 || mesh->nbatch > PARTS_MAX) return 0;
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    for (unsigned v = 0; v < mesh->nverts; ++v) {
        const int16_t *p = (const int16_t *)(verts + (v >> 1) * 32 + 8 * (v & 1));
        for (int a = 0; a < 3; ++a) { lo[a] = fminf(lo[a], p[a]); hi[a] = fmaxf(hi[a], p[a]); }
    }
    const float side = fmaxf(hi[0] - lo[0], fmaxf(hi[1] - lo[1], hi[2] - lo[2])) / (float)(1 << mesh->shift);
    return side > RENDER_SPLIT_SIZE;
}

/* A mesh's vertices from the ROM, 20 bytes a pair (convert_actors.py), into tiny3d's 32: read into the end of their
 * room and spread from its start. Less to read than the 32 took, by more than the spreading costs. */
static void vertices_read(uint8_t *verts, const amesh_t *mesh) {
    const uint32_t pairs = mesh->nverts / 2u, one = pairs * 32u, packed = (pairs * 20u + 7u) & ~7u;
    /* dma_read leaves the cache alone: the lines out before, nothing of them read until it is done (16-aligned, x16) */
    data_cache_hit_writeback_invalidate(verts, one);
    dma_read(verts + one - packed, act.vertex_rom + mesh->vert_off, packed);
    const uint32_t *from = (const uint32_t *)(verts + one - packed);
    uint32_t *to = (uint32_t *)verts;
    for (uint32_t i = 0; i < pairs; ++i, from += 5, to += 8) {
        const uint32_t a = from[0], b = from[1], c = from[2], s = from[3], t = from[4];
        to[0] = a; to[1] = b & 0xffff0000u; to[2] = b << 16 | c >> 16; to[3] = c << 16;
        to[4] = to[5] = 0xffffffffu; to[6] = s; to[7] = t;
    }
}

static int cell_evict_oldest(uint32_t frame, int spare);
static struct instance *instance_get(unsigned mi, unsigned draw, uint32_t frame) {
    if (draw >= act.instances[mi]) {
        const amesh_t mesh = amesh_at(mi);
        const size_t one = (size_t)mesh.nverts * 16;
        unsigned npal = 0;
        for (unsigned bi = 0; bi < mesh.nbatch; ++bi)
            npal += (mat_read(act.mats, act.data, abatch_at(mesh.first_batch + bi).material & 0x3fff).flags & MAT_TEXTURED) != 0;
        /* A mesh drawn in parts (or not yet known) records a block a batch: each at least rspq's and rdpq's smallest
         * chunks, about 1 KiB (ares, scripted Beginner: out of memory at tick 4062 without this). */
        const uint32_t parts = act.split[mi] != 1 ? mesh.nbatch * 1024u : 0;
        const uint32_t need = ACT_VERT_RING * ((uint32_t)one + npal * 32 + 16 + mesh.nbatch * 160u + parts + 512);
        while (act_bytes + need > ACT_BUDGET && !heap_roomy() && instances_evict_oldest(frame)) {}
        if (!heap_room(frame, need, one)) return NULL;
#ifdef RENDER_DEBUG_HEAP
        { const struct mallinfo h = mallinfo();
          debugf("HEAP inst mesh %u batches %u split %u need %lu free %d arena %d\n", mi, (unsigned)mesh.nbatch,
                 (unsigned)act.split[mi], (unsigned long)need, h.fordblks, h.arena); }
#endif
        struct instance *grown = realloc(act.buffers[mi], (draw + 1) * sizeof *act.buffers[mi]);
        if (!grown) return NULL;
        act.buffers[mi] = grown;
        struct instance *in = &act.buffers[mi][draw];
        in->shown = 0;
        in->shared = 0;   /* realloc's bytes are what was there: taken for one copy, the other was never freed */
        /* heap_fits tests the largest piece alone: another allocation can still fail when the heap is broken up. */
        void *vb[ACT_VERT_RING], *pb[ACT_VERT_RING];
        for (;;) {
            int ok = 1;
            for (unsigned k = 0; k < ACT_VERT_RING; ++k) {
                vb[k] = memalign(16, one); pb[k] = memalign(16, npal * 33 + 16);
                ok &= vb[k] && pb[k];
            }
            if (ok) break;
#ifdef RENDER_DEBUG_HEAP
            { const struct mallinfo h = mallinfo(); debugf("HEAP fail mesh %u free %d\n", mi, h.fordblks); }
#endif
            for (unsigned k = 0; k < ACT_VERT_RING; ++k) { free(vb[k]); free(pb[k]); }
            if (!cell_evict_oldest(frame, 0)) return NULL;   /* a whole piece, where a cell was */
        }
        uint32_t strip_bytes = 0;   /* the mesh's strips, shared by its instances; kept when they go (strips_free_unused) */
        if (!act.strips[mi] && !opt.tri_list) act.strips[mi] = mesh_strips(&mesh, &strip_bytes);
        for (unsigned k = 0; k < ACT_VERT_RING; ++k) {
            in->verts[k] = vb[k];
            if (k) memcpy(in->verts[k], in->verts[0], one);
            else vertices_read(in->verts[0], &mesh);
            data_cache_hit_writeback(in->verts[k], one);
            in->pals[k] = pb[k];
            in->tops[k] = memset(in->pals[k] + npal * 16, 0, npal);
            if (!act.split[mi]) act.split[mi] = mesh_splits(&mesh, in->verts[0]) ? 2 : 1;
            in->parts[k] = NULL; in->spheres[k] = NULL; in->block[k] = NULL;
            if (act.split[mi] == 2) {
                in->parts[k] = malloc(mesh.nbatch * sizeof *in->parts[k]);
                in->spheres[k] = malloc(mesh.nbatch * sizeof *in->spheres[k]);
                record_parts(mi, in->verts[k], in->pals[k], npal, NULL, act.strips[mi], in->parts[k]);
                part_spheres(&mesh, in->verts[k], in->spheres[k]);
            } else in->block[k] = record_instance(mi, in->verts[k], in->pals[k], npal, NULL, act.strips[mi]);
            in->coloured[k] = 0;
            in->frame[k] = 0;
            in->mats[k] = NULL;
            if (act.anim_of && act.anim_of[mi] != 0xffff && (act.anim[act.anim_of[mi]].flags & 1)) {
                in->mats[k] = malloc(mesh.nbatch * 2);
                for (unsigned bi = 0; bi < mesh.nbatch; ++bi) in->mats[k][bi] = abatch_at(mesh.first_batch + bi).material & 0x3fff;
            }
            in->uv[k][0] = in->uv[k][1] = 0;   /* the file's texture coordinates: no reflection offset */
        }
#ifdef RENDER_DEBUG_HEAP
        { const struct mallinfo h = mallinfo(); debugf("HEAP inst done free %d\n", h.fordblks); }
#endif
        /* Not drawn in parts after all: the room asked for a block a batch goes back. Kept, a mesh's first instance counted
         * as 17 KB on average for the 5 it takes (Beginner, 1,124 of them). */
        const uint32_t spare = act.split[mi] == 1 ? ACT_VERT_RING * parts : 0;
        heap_known += (int)spare;
        in->bytes = need - spare + strip_bytes;
        act_bytes += in->bytes;
        act.instances[mi] = draw + 1;
        if (idle_fn) idle_fn();
    }
    return &act.buffers[mi][draw];
}

/* The one copy of a mesh the RSP lights, as instance_get. */
static struct instance *lit_instance(unsigned mi, uint32_t frame) {
    if (act.instances[mi]) return act.buffers[mi];
    const amesh_t mesh = amesh_at(mi);
    const size_t one = (size_t)mesh.nverts * 16;
    const uint32_t parts = act.split[mi] != 1 ? mesh.nbatch * 1024u : 0;
    uint32_t need = (uint32_t)one + mesh.nbatch * 200u + parts + 512, strip_bytes = 0;
    while (act_bytes + need > ACT_BUDGET && !heap_roomy() && instances_evict_oldest(frame)) {}
    if (!heap_room(frame, need, one)) return NULL;
    struct instance *in = calloc(1, sizeof *in);
    uint8_t *verts;
    while (!(verts = memalign(16, one))) if (!cell_evict_oldest(frame, 0)) { free(in); return NULL; }
    if (!act.strips[mi] && !opt.tri_list) act.strips[mi] = mesh_strips(&mesh, &strip_bytes);
    vertices_read(verts, &mesh);
    if (!act.split[mi]) act.split[mi] = mesh_splits(&mesh, verts) ? 2 : 1;
    lit_colour(&mesh, verts);
    data_cache_hit_writeback(verts, one);
    in->shared = 1;
    in->verts[0] = verts;
    if (act.split[mi] == 2) {
        in->parts[0] = malloc(mesh.nbatch * sizeof *in->parts[0]);
        in->spheres[0] = malloc(mesh.nbatch * sizeof *in->spheres[0]);
        record_lit(mi, verts, in->parts[0]);
        part_spheres(&mesh, verts, in->spheres[0]);
    } else {
        in->block[0] = record_lit(mi, verts, NULL);
        heap_known += (int)parts;
        need -= parts;
    }
    in->bytes = need + strip_bytes;
    act_bytes += in->bytes;
    act.buffers[mi] = in;
    act.instances[mi] = 1;
    if (idle_fn) idle_fn();
    return in;
}

/* The instances of meshes not drawn for a while out of memory (a race goes
 * through many: each car's levels of detail, the wrecks), long after the RSP
 * last read them. */
enum { ACT_IDLE_FRAMES = 60 };
static int mesh_idle(uint32_t mi, uint32_t frame, uint32_t idle) {
    if (SPLIT) idle *= 2;   /* a half counts as a frame */
    return act.instances[mi] && (!idle || (frame - act.last_drawn[mi] >= idle && rdp_done_with(act.last_drawn[mi])));
}
static void mesh_evict(uint32_t mi) {
    for (unsigned d = 0; d < act.instances[mi]; ++d) {
        struct instance *in = &act.buffers[mi][d];
        for (unsigned k = 0; k < (in->shared ? 1u : ACT_VERT_RING); ++k) {
            if (in->parts[k]) {
                for (unsigned bi = 0; bi < amesh_at(mi).nbatch; ++bi) rspq_block_free(in->parts[k][bi]);
                free(in->parts[k]); free(in->spheres[k]);
            } else rspq_block_free(in->block[k]);
            free(in->verts[k]);
            free(in->pals[k]);
            free(in->mats[k]);
        }
        act_bytes -= in->bytes;
    }
    free(act.buffers[mi]);
    act.buffers[mi] = NULL;
    /* The strips stay unless all go: making them again cost every rebuild of a level of detail (the free
     * camera rebuilt 3 to 10 times as often as the race's view, ares, 18 December). */
    act.instances[mi] = 0;
}
static void instances_evict_idle(uint32_t frame, uint32_t idle) {
    for (uint32_t mi = 0; mi < act.nmesh; ++mi) if (mesh_idle(mi, frame, idle)) mesh_evict(mi);
    /* All of them: the strips of every mesh, those whose instances went earlier too (kept above, they leaked
     * 15 KiB a scene in the middle of the heap: ares, 19 December, the attract's third course found no room). */
    if (!idle)
        for (uint32_t mi = 0; mi < act.nmesh; ++mi) { free(act.strips[mi]); act.strips[mi] = NULL; }
}
/* The strips of meshes with no instance left out, for room (heap_room). */
static void strips_free_unused(void) {
    for (uint32_t mi = 0; mi < act.nmesh; ++mi)
        if (!act.instances[mi] && act.strips[mi]) { free(act.strips[mi]); act.strips[mi] = NULL; }
}
static void instances_evict(uint32_t frame, int all) { instances_evict_idle(frame, all ? 0 : ACT_IDLE_FRAMES); }
/* The mesh drawn longest ago out, two frames idle at least: 0 if there is none. */
static int instances_evict_oldest(uint32_t frame) {
    uint32_t oldest = act.nmesh;
    for (uint32_t mi = 0; mi < act.nmesh; ++mi)
        if (mesh_idle(mi, frame, 2) && (oldest == act.nmesh || (int32_t)(act.last_drawn[mi] - act.last_drawn[oldest]) < 0)) oldest = mi;
    if (oldest == act.nmesh) return 0;
    mesh_evict(oldest);
    return 1;
}

/* The light of a face (lighting.h upstream). Lo: the race light, To: the
 * object-to-view translation, Z: the view's depth axis, all in the object's
 * space (the matrix is a rotation) and divided by 127 (the normals' scale),
 * so n . p = n . c + n . To. spec 0: without the specular highlight (an object
 * drawn too small to show it). */
static inline unsigned face_luma(const aface_t *f, const float Lo[3], const float To[3], const float Z[3], float Lz,
                                 int spec) {
    const float n0 = s8f[(uint8_t)f->n[0]], n1 = s8f[(uint8_t)f->n[1]], n2 = s8f[(uint8_t)f->n[2]];
    const float dotl = n0 * Lo[0] + n1 * Lo[1] + n2 * Lo[2];
    const float dotp = f->nc + n0 * To[0] + n1 * To[1] + n2 * To[2];
    float luminance = (dotl * dotp < 0 ? 0.0f : (dotl < 0 ? -dotl : dotl)) * u8f[f->diffuse] + u8f[f->ambient];
    if (spec && f->control) {
        float s = 2.0f * dotl * (n0 * Z[0] + n1 * Z[1] + n2 * Z[2]) - Lz;
        if (s < 0) s = 0;
        if (f->control >> 1) s *= s;
        if (f->control >> 2) s *= s;
        if ((f->control + 1) >> 3) s *= s;
        luminance += s * u8f[f->scale];
    }
    if (luminance > 255) luminance = 255;
    return luminance > 0 ? (unsigned)luminance : 0;
}

static inline void colour_face(uint8_t *verts, const aface_t *f, uint32_t rgba) {
    for (unsigned v = f->first_vert; v < f->first_vert + f->nverts; ++v)
        *(uint32_t *)(verts + (v >> 1) * 32 + 16 + 4 * (v & 1)) = rgba;
}

/* An arcade texture offset (its units: 1/8 texel, wrapping at 16 bits) in a material's tiny3d texture coordinates
 * (1/32 texel of the reduced texture), within one repeat of the texture. */
static int reflection_st(uint16_t offset, unsigned shift, unsigned size) {
    return size ? (int)((((uint32_t)offset << 2) >> shift) % (size * 32u)) : 0;
}
/* The windows' reflection (upstream reflection.h nm_reflection_apply: base + offset): an instance buffer holds the
 * offset `had`; its textured batches' coordinates move by the difference to `want` (integers: no drift). */
static void reflection_shift(uint8_t *verts, const amesh_t *mesh, const uint16_t had[2], const uint16_t want[2]) {
    for (unsigned bi = 0; bi < mesh->nbatch; ++bi) {
        const abatch_t b = abatch_at(mesh->first_batch + bi);
        const mat_rec_t mt = mat_read(act.mats, act.data, b.material & 0x3fff);
        if (!(mt.flags & MAT_TEXTURED)) continue;
        const int ds = reflection_st(want[0], mt.sx_shift, mt.w) - reflection_st(had[0], mt.sx_shift, mt.w);
        const int dt = reflection_st(want[1], mt.sy_shift, mt.h) - reflection_st(had[1], mt.sy_shift, mt.h);
        for (unsigned v = b.first_vert; v < b.first_vert + b.nverts; ++v) {
            int16_t *st = (int16_t *)(verts + (v >> 1) * 32 + 24 + 4 * (v & 1));
            st[0] = (int16_t)(st[0] + ds); st[1] = (int16_t)(st[1] + dt);
        }
    }
}

/* Draw the objects of a frame, seen with the view m (the frame's camera,
 * column-major 3x4). `frame` counts the frames drawn. */
/* Objects are drawn this much nearer the eye than they are (scaled about the
 * eye: the same pixels, a smaller depth). The Model 2 sorts polygons by depth
 * instead of testing a depth buffer, so a car's wheels and sills dipping into
 * the road on a bank or a kerb still show there; here they would go under it. */
#ifndef RENDER_OBJECT_DEPTH
#define RENDER_OBJECT_DEPTH 0.97f
#endif
/* And this many depth steps nearer on top: 3% of the distance is under one step of tiny3d's 15-bit depth beyond
 * about 330 units, where wheels and shadows sank into the road; a constant offset is the same at every distance. */
#ifndef RENDER_OBJECT_DEPTH_OFFSET
#define RENDER_OBJECT_DEPTH_OFFSET (-6)
#endif

/* The objects in two halves (#27): prepare_objects lights and colours them before the frame waits for a
 * framebuffer, so the CPU works while the RDP finishes the last frame; submit_objects queues them after the
 * scenery. */
static rspq_block_t *obj_block[RENDER_MAX_OBJECTS];   /* per object: its block (NULL: not drawn) */
/* An object drawn in parts: its batches' blocks, how many, and those in view (bit per batch). */
static rspq_block_t **obj_parts[RENDER_MAX_OBJECTS];
static uint8_t obj_nparts[RENDER_MAX_OBJECTS];
static uint64_t obj_mask[RENDER_MAX_OBJECTS];
static float obj_depth[RENDER_MAX_OBJECTS];
static uint8_t obj_opaque[RENDER_MAX_OBJECTS];      /* nothing see-through in it (act.opaque) */
static uint8_t obj_lit[RENDER_MAX_OBJECTS];         /* lit by the RSP: 1 + its light in lit_lights, 0: by the CPU */
static uint8_t obj_lamp[RENDER_MAX_OBJECTS];        /* its lamplight: a step of lit_pals */
static float obj_light[RENDER_MAX_OBJECTS][3];      /* and with one, its light, as lit_lights */
static float lit_lights[3][3];                      /* the race's and the frame's two, in the view: away from the light */
static int parts_test;   /* the parts tested against the view: not on the screens fitted otherwise, whose objects are small */

/* The batches of an object in parts whose sphere reaches into the view (the arcade's 496 x 384 screen about its
 * centre, a margin round it), by M (object to view, rigid) and inv (the mesh's units). */
static uint64_t parts_in_view(const float M[12], float inv, const float (*sph)[4], unsigned n, float far) {
    if (!parts_test) return n >= 64 ? ~0ull : (1ull << n) - 1;
    const float tx = 270.0f / window.fx, up = (window.up + 24.0f) / window.fy;
    const float down = (window.down + 24.0f) / window.fy;
    const float kx = sqrtf(1.0f + tx * tx), ku = sqrtf(1.0f + up * up), kd = sqrtf(1.0f + down * down);
    uint64_t mask = 0;
    for (unsigned bi = 0; bi < n; ++bi) {
        const float c0 = sph[bi][0] * inv, c1 = sph[bi][1] * inv, c2 = sph[bi][2] * inv, r = sph[bi][3] * inv;
        const float x = M[0] * c0 + M[3] * c1 + M[6] * c2 + M[9];
        const float y = M[1] * c0 + M[4] * c1 + M[7] * c2 + M[10];
        const float z = M[2] * c0 + M[5] * c1 + M[8] * c2 + M[11];
        if (z < opt_near - r || z - r > far || fabsf(x) - r * kx > z * tx || y - r * ku > z * up || -y - r * kd > z * down) continue;
        mask |= 1ull << bi;
    }
    return mask;
}
static unsigned obj_count;

/* Farther than this (a car about 9 of the arcade's 384 rows tall, under 6 of the N64's 240) its faces are lit
 * without the specular highlight: a glint of a pixel or two, at a third of the lighting's work a face. */
#ifndef RENDER_SPECULAR_DEPTH
#define RENDER_SPECULAR_DEPTH 30.0f
#endif
/* And it is relit at most once in this many frames (plan row 38): its colours lag its turning by up to that, at a
 * few pixels tall unseen, and the far cars' relighting on a curve is a quarter of the work. */
#ifndef RENDER_FAR_RECOLOUR
#define RENDER_FAR_RECOLOUR 4
#endif
#ifndef RENDER_RECOLOUR_DEPTH
#define RENDER_RECOLOUR_DEPTH 8.0f
#endif
/* An animated thing with a place of its own (Expert's horses and birds) keeps its pose, one frame of its animation, for
 * as many frames of it as it is times this many of its own radii away, and its light with it: its legs are then at most about
 * one of the N64's rows from where they belong. Where it stands is right in every picture. Seven horses 3 to 15 rows tall,
 * each posed and lit anew for every one, were the CPU's longest stretch of Expert (§0, 26 December: 30.7 ms a frame, 55 s
 * into the lap; plan row 180). */
#ifndef RENDER_POSE_STEP
#define RENDER_POSE_STEP 8.0f
#endif
/* Object to world: the view's inverse (rigid) times M, then the mesh's units (inv). world = R^T (M p - t),
 * scaled by RENDER_OBJECT_DEPTH and eye-relative, as the view is. */
static void object_matrix(T3DMat4FP *out, const float M[12], const float m[12], const float eye[3], float inv) {
    fm_mat4_t w;
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 3; ++r) {
            float sum = 0;
            for (int a = 0; a < 3; ++a) sum += m[r * 3 + a] * (c < 3 ? M[c * 3 + a] : M[9 + a] - m[9 + a]);
            w.m[c][r] = c < 3 ? sum * inv : sum;
        }
        w.m[c][3] = c < 3 ? 0.0f : 1.0f;
    }
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) w.m[c][r] *= RENDER_OBJECT_DEPTH;
        w.m[3][r] = RENDER_OBJECT_DEPTH * (w.m[3][r] - eye[r]);
    }
    t3d_mat4_to_fixed(out, (T3DMat4 *)&w);
}

/* The lamps' light on a car whose first part is at `at` in the view: the headlights behind or before it, the floodlight
 * it is under. The step of lit_pals; L, the light of the night, turned towards theirs (away from the light). */
static unsigned car_lamps(const render_pool_t *pools, unsigned count, const float at[3], float L[3]) {
    float sum[3] = { 0, 0, 0 }, all = 0;
    for (unsigned k = 0; k < count; ++k) {
        const float *P = pools[k].matrix;
        const float d[3] = { at[0] - P[9], at[1] - P[10], at[2] - P[11] };
        if (pools[k].kind == RENDER_POOL_GLOW || d[2] > 32.0f || d[2] < -32.0f) continue;
        const float x = d[0] * P[0] + d[1] * P[1] + d[2] * P[2], y = d[0] * P[3] + d[1] * P[4] + d[2] * P[5];
        const float z = d[0] * P[6] + d[1] * P[7] + d[2] * P[8];
        float w;
        if (pools[k].kind == RENDER_POOL_LAMP) {   /* 7 corners' radius, its matrix scaled: from straight above */
            const float s2 = P[0] * P[0] + P[1] * P[1] + P[2] * P[2], r2 = (x * x + z * z) / (s2 * s2 * 49.0f);
            if (r2 >= 1.0f) continue;
            w = 0.9f * (1.0f - r2);
            for (int a = 0; a < 3; ++a) sum[a] -= w * P[3 + a] / sqrtf(s2);
        } else {                                   /* past the car's own nose */
            const float side = 2.0f + 0.2f * z, off = fabsf(x) / side;
            if (z < 3.5f || z > 26.0f || off >= 1.0f || fabsf(y) > 5.0f) continue;
            w = (1.0f - z / 26.0f) * fminf(1.0f, 2.0f - 2.0f * off) * 1.2f;
            const float l = 1.0f / sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            for (int a = 0; a < 3; ++a) sum[a] += w * d[a] * l;
        }
        all += w;
    }
    if (all <= 0.0f) return 0;
    const float most = all < 1.0f ? all : 1.0f;
    for (int a = 0; a < 3; ++a) L[a] = L[a] * (1.0f - most) + sum[a] / all * most;
    return (unsigned)(most * (LAMP_LEVELS - 1) + 0.5f);
}

/* Whether a buffer's colours still hold: the light and the depth axis have turned less than about half a degree in the
 * object since it was coloured (a parked car, a prop, a car running straight): its faces' light changes by under 2 of
 * 256 levels. Farther than RENDER_RECOLOUR_DEPTH (a car about 34 of the arcade's 384 rows tall) the angle allowed grows
 * with the distance: a car a few pixels tall shows no step of a few degrees, and its faces are most of the cars' colouring. */
static int light_stands(const struct instance *in, unsigned buf, const float Lo[3], const float Z[3], float depth, unsigned light,
                        uint32_t frame) {
    const float *lit = in->lit[buf];
    float d = 0;
    for (int c = 0; c < 3; ++c) d = fmaxf(d, fmaxf(fabsf(Lo[c] - lit[c]), fabsf(Z[c] - lit[3 + c])));
    return d < 6e-5f * fmaxf(1.0f, depth * (1.0f / RENDER_RECOLOUR_DEPTH)) || light == 3 ||
           (depth >= RENDER_SPECULAR_DEPTH && frame - in->coloured_at[buf] < RENDER_FAR_RECOLOUR);
}

static void prepare_objects(const render_frame_t *f, const render_object_t *objects, unsigned count, const float m[12], const float eye[3],
                            uint32_t frame, const float light[3], const float lights[2][3], const uint16_t reflection[2]) {
    obj_count = 0;
    if (!count) return;
#ifdef RENDER_STATS
    uint64_t stat_t = get_ticks();
#endif
    if (count > act.max_objects) count = act.max_objects;
    memset(obj_block, 0, count * sizeof *obj_block);
    memset(obj_parts, 0, count * sizeof *obj_parts);
    obj_count = count;
    /* The vertex buffers of two frames ago must be free. */
    const unsigned ring = frame % ACT_VERT_RING, slot = frame % ACT_RING;
    if (frame >= ACT_VERT_RING) {
        const uint64_t w = get_ticks();
        wait_rdp_frame(frame - ACT_VERT_RING);
        counts.wait_ticks += get_ticks() - w;
    }
    memset(act.drawn, 0, act.nmesh * 2);
    /* Meshes idle for ACT_IDLE_FRAMES go only once the instances hold half the budget: freed at 60 idle frames
     * with room to spare, the field's levels of detail were rebuilt over and over (ares, the scripted Beginner
     * race: 10 to 140 a 2 s window, 0.5 to 4.5 ms a frame; instances 300 to 770 KiB). */
    if (frame % 16 == 0 && act_bytes > ACT_BUDGET / 2 && !heap_roomy()) instances_evict(frame, 0);

    float Lv[3];
    for (int a = 0; a < 3; ++a) Lv[a] = m[a] * light[0] + m[3 + a] * light[1] + m[6 + a] * light[2];

    for (int a = 0; a < 3; ++a) { lit_lights[0][a] = Lv[a]; lit_lights[1][a] = lights[0][a]; lit_lights[2][a] = lights[1][a]; }
    /* A mesh whose texture moves is the CPU's from the first time it does. */
    for (unsigned k = 0; k < count; ++k)
        if (objects[k].scroll && objects[k].mesh < act.nmesh && act.lit[objects[k].mesh]) {
            act.lit[objects[k].mesh] = 0;
            if (act.instances[objects[k].mesh]) { rspq_wait(); mesh_evict(objects[k].mesh); }
        }

    T3DMat4FP *mats = act.matrices + slot * act.max_objects;
    float lamp_at[3] = { 0, 0, -1e9f }, lamp_light[3] = { 0, 0, 0 };   /* a car's parts follow one another: worked out once */
    unsigned lamp = 0;
    for (unsigned k = 0; k < count; ++k) {
        const unsigned mi = objects[k].mesh;
        obj_lit[k] = obj_lamp[k] = 0;
        if (mi >= act.nmesh) continue;
        const amesh_t mesh = amesh_at(mi);
        const float *M = objects[k].matrix;
        const float inv = 1.0f / (float)(1 << mesh.shift);
        if (objects[k].anim && objects[k].radius > 0) {   /* Expert's birds and horses */
            const float whole[1][4] = { { 0, 0, 0, objects[k].radius } };
            if (!parts_in_view(M, 1.0f, whole, 1, RENDER_PLACED_FAR * objects[k].radius)) continue;
        }

        object_matrix(&mats[k], M, m, eye, inv);
        obj_depth[k] = M[11]; obj_opaque[k] = act.opaque[mi];

        if (act.lit[mi] && !opt.cpu_light) {
            struct instance *in = lit_instance(mi, frame);
            if (!in) { ++counts.skipped; continue; }
            act.last_drawn[mi] = frame;
            if (in->parts[0]) {
                const uint64_t mask = parts_in_view(M, inv, (const float (*)[4])in->spheres[0], mesh.nbatch, INFINITY);
                if (!mask) continue;
                obj_parts[k] = in->parts[0]; obj_nparts[k] = (uint8_t)mesh.nbatch; obj_mask[k] = mask;
            }
            obj_block[k] = in->block[0];
            obj_lit[k] = objects[k].light == 1 || objects[k].light == 2 ? objects[k].light + 1 : 1;
            if (f->pool_count && obj_lit[k] == 1) {
                if (fabsf(M[9] - lamp_at[0]) + fabsf(M[10] - lamp_at[1]) + fabsf(M[11] - lamp_at[2]) > 3.0f) {
                    memcpy(lamp_at, M + 9, sizeof lamp_at);
                    memcpy(lamp_light, Lv, sizeof lamp_light);
                    lamp = car_lamps(f->pools, f->pool_count, lamp_at, lamp_light);
                }
                if ((obj_lamp[k] = (uint8_t)lamp)) memcpy(obj_light[k], lamp_light, sizeof lamp_light);
            }
            continue;
        }

        /* The light, the view position and the depth axis in object space. */
        const float *L = objects[k].light >= 1 && objects[k].light <= 2 ? lights[objects[k].light - 1] : Lv;
        float Lo[3], To[3], Z[3];
        for (int c = 0; c < 3; ++c) {
            Lo[c] = (M[c * 3] * L[0] + M[c * 3 + 1] * L[1] + M[c * 3 + 2] * L[2]) * (1.0f / 127.0f);
            To[c] = (M[c * 3] * M[9] + M[c * 3 + 1] * M[10] + M[c * 3 + 2] * M[11]) * (1.0f / 127.0f);
            Z[c] = M[c * 3 + 2] * (1.0f / 127.0f);
        }
        const aface_t *faces = act.faces + mesh.first_face;
        struct instance *in = instance_get(mi, act.drawn[mi], frame);
        if (!in) { ++counts.skipped; continue; }
        ++act.drawn[mi];
        act.last_drawn[mi] = frame;
        const struct anim *an = act.anim_of && objects[k].anim && act.anim_of[mi] != 0xffff ? &act.anim[act.anim_of[mi]] : NULL;
        /* The buffer drawn: by turns, a frame each. An animated mesh's: the one last shown while its pose still will do
         * and its light does, else the other, which the RDP finished with before (it has waited for two frames ago). */
        unsigned buf = ring;
        int hold = 0;   /* drawn as it was: the RDP may still be reading this buffer, nothing below writes to it */
        if (an) {
            const unsigned want = objects[k].frame % an->frames, was = in->frame[in->shown];
            const unsigned off = want > was ? want - was : was - want;
            const unsigned step = objects[k].radius > 0 && M[11] > 0 ? (unsigned)(M[11] / (RENDER_POSE_STEP * objects[k].radius)) : 0;
            buf = in->shown;
            hold = in->coloured[buf] && (off < an->frames - off ? off : an->frames - off) <= step &&
                   (frame - in->coloured_at[buf] <= step || light_stands(in, buf, Lo, Z, M[11], objects[k].light, frame));
            if (!hold) buf ^= 1;
        }
        float *lit = in->lit[buf];
        const int scroll = objects[k].scroll && (in->uv[buf][0] != reflection[0] || in->uv[buf][1] != reflection[1]);
        /* An animated mesh (the frame-counter animations) at another frame than its buffer holds: that frame's
         * corners and normals, its batches' materials (the block again when a texture changes), coloured again. */
        const uint16_t *amats = NULL;
        /* (a placed one's again with any new light: its faces' normals are the mesh's, another copy's pose by now) */
        const int reframe = an && !hold && (in->frame[buf] != objects[k].frame % an->frames || objects[k].radius > 0);
        if (reframe) {
            const unsigned f = objects[k].frame % an->frames;
            amats = anim_apply(an, &mesh, in->verts[buf], f);
            in->frame[buf] = (uint8_t)f;
            if (amats) {
                int retex = 0;
                for (unsigned bi = 0; bi < mesh.nbatch && !retex; ++bi)
                    retex = mat_read(act.mats, act.data, amats[bi]).texels != mat_read(act.mats, act.data, in->mats[buf][bi]).texels;
                memcpy(in->mats[buf], amats, mesh.nbatch * 2);
                if (retex) {
                    unsigned npal = 0;
                    for (unsigned bi = 0; bi < mesh.nbatch; ++bi)
                        npal += (mat_read(act.mats, act.data, amats[bi]).flags & MAT_TEXTURED) != 0;
                    if (in->parts[buf]) {
                        for (unsigned bi = 0; bi < mesh.nbatch; ++bi) rspq_block_free(in->parts[buf][bi]);
                        record_parts(mi, in->verts[buf], in->pals[buf], npal, amats, act.strips[mi], in->parts[buf]);
                    } else {
                        rspq_block_free(in->block[buf]);
                        in->block[buf] = record_instance(mi, in->verts[buf], in->pals[buf], npal, amats, act.strips[mi]);
                    }
                }
            }
            if (in->spheres[buf]) part_spheres(&mesh, in->verts[buf], in->spheres[buf]);   /* its points moved */
        }
        /* In parts: only the batches in view are drawn, and an object with none is not coloured either (coloured
         * again when next in view: its frame may have changed meanwhile). */
        if (in->parts[buf]) {
            const uint64_t mask = parts_in_view(M, inv, (const float (*)[4])in->spheres[buf], mesh.nbatch,
                                                objects[k].anim && !opt.all_anim ? RENDER_ANIM_FAR : INFINITY);
            if (!mask) { if (reframe) in->coloured[buf] = 0; continue; }
            obj_parts[k] = in->parts[buf]; obj_nparts[k] = (uint8_t)mesh.nbatch; obj_mask[k] = mask;
        }
        in->shown = (uint8_t)buf;
        const int spec = M[11] < RENDER_SPECULAR_DEPTH;
        if (hold || (in->coloured[buf] && !scroll && !reframe && light_stands(in, buf, Lo, Z, M[11], objects[k].light, frame))) {
            obj_block[k] = in->block[buf];
            continue;
        }
        for (int c = 0; c < 3; ++c) { lit[c] = Lo[c]; lit[3 + c] = Z[c]; }
        in->coloured[buf] = 1;
        in->coloured_at[buf] = frame;
        if (an) for (unsigned fi = 0; fi < mesh.nface; ++fi) act.lumas[fi] = anim_luma(&faces[fi], Lo, To, objects[k].radius > 0);
        else for (unsigned fi = 0; fi < mesh.nface; ++fi) act.lumas[fi] = face_luma(&faces[fi], Lo, To, Z, L[2], spec);
        if (weather == RENDER_AUTUMN) for (unsigned fi = 0; fi < mesh.nface; ++fi) act.lumas[fi] = harsh[act.lumas[fi]];
        STAT_MARK(0);

        /* Colours: solid faces exactly; textured batches get the palette of
         * their brightest face and each face a shade relative to it. */
        uint8_t *verts = in->verts[buf];
        uint16_t *pals = in->pals[buf];
        uint8_t *tops = in->tops[buf];
        for (unsigned bi = 0; bi < mesh.nbatch; ++bi) {
            const abatch_t b = abatch_at(mesh.first_batch + bi);
            const mat_rec_t mt = mat_read(act.mats, act.data, an && in->mats[buf] ? in->mats[buf][bi] : b.material & 0x3fff);
            const unsigned f0 = b.first_face - mesh.first_face;
            const uint32_t alpha = mt.flags & MAT_GLASS ? 0x80 : 0xff;
            if (mt.flags & MAT_TEXTURED) {
                unsigned top = 1;
                for (unsigned fi = f0; fi < f0 + b.nface; ++fi) if (act.lumas[fi] > top) top = act.lumas[fi];
                /* the weather's sky in the windows: its colour whole (the faces' shade untinted) */
                const int sky = weather && objects[k].scroll == 2;
                /* In steps of 8 (3%, which the faces' shade takes off again): a car turning on its way changes a few of
                 * its palettes a frame, the others stand. */
                top = top > 247 ? 255 : (top + 7) & ~7u;
                if (sky || amats || *tops != top) {
                    if (sky) sky_window_palette(&mt, pals);
                    else palette(&mt, top, pals);
                    data_cache_hit_writeback(pals, 32);
                    *tops = sky ? 0 : (uint8_t)top;
                }
                pals += 16; ++tops;
                const unsigned scale = (255u << 16) / top;
                for (unsigned fi = f0; fi < f0 + b.nface; ++fi) {
                    const uint32_t g = (act.lumas[fi] * scale) >> 16;
                    colour_face(verts, &faces[fi], !sky ? tint[g] | alpha : g << 24 | g << 16 | g << 8 | alpha);
                }
            } else {
                /* the see-through black is the player's shadow: darker under autumn's sun */
                const uint32_t a = weather == RENDER_AUTUMN && alpha == 0x80 && solid_rgba(&mt, 255) == 0xff ? 0xc8 : alpha;
                for (unsigned fi = f0; fi < f0 + b.nface; ++fi)
                    colour_face(verts, &faces[fi], (solid_rgba(&mt, act.lumas[fi]) & ~0xffu) | a);
            }
        }
        if (scroll) {
            reflection_shift(verts, &mesh, in->uv[buf], reflection);
            in->uv[buf][0] = reflection[0]; in->uv[buf][1] = reflection[1];
        }
        data_cache_hit_writeback(verts, (size_t)mesh.nverts * 16);
        STAT_MARK(1);

        obj_block[k] = in->block[buf];
#ifdef RENDER_STATS
        render_stat_batches += mesh.nbatch;
#endif
    }
}

/* front: the objects with nothing see-through, nearest first, drawn before the scenery (plan row 76): what they hide is
 * then rejected by its depth, neither textured nor written. Then, after the scenery, the rest: windows and shadows are
 * blended over what is behind them. */
static void submit_objects(uint32_t frame, int front) {
    const T3DMat4FP *mats = act.matrices + frame % ACT_RING * act.max_objects;
    uint16_t order[RENDER_MAX_OBJECTS];
    unsigned n = 0;
    for (unsigned k = 0; k < obj_count; ++k) {
        if (!(obj_parts[k] || obj_block[k]) || (front && !obj_opaque[k])) continue;
        unsigned at = n++;
        /* those the RSP lights first: the others load palettes over theirs */
        if (front) for (; at && (!obj_lit[k] == !obj_lit[order[at - 1]] ? obj_depth[order[at - 1]] > obj_depth[k] : obj_lit[k]); --at) order[at] = order[at - 1];
        order[at] = (uint16_t)k;
    }
    t3d_state_set_depth_offset(RENDER_OBJECT_DEPTH_OFFSET);
    unsigned light = 0, palettes = 0, lamp = 0;   /* as the RSP and TMEM hold them: the others' blocks load palettes of their own */
    for (unsigned i = 0; i < n; ++i) {
        const unsigned k = order[i];
        if (obj_lit[k]) {
            if (light != obj_lit[k] || obj_lamp[k]) {
                light = obj_lamp[k] ? 0 : obj_lit[k];
                const float *L = obj_lamp[k] ? obj_light[k] : lit_lights[light - 1];
                const float length = sqrtf(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);   /* the select screen's: 1.3 */
                const float s = -1.0f / (length > LIT_LENGTH ? length : LIT_LENGTH);
                t3d_face_light_set_direction((const float[3]){ s * L[0], s * L[1], s * L[2] }, -s * L[2]);
            }
            if (!palettes || lamp != obj_lamp[k]) {
                setup_t setup;
                setup_new(&setup);
                lamp = obj_lamp[k];
                setup_palettes(&setup, lit_pals[lamp], LIT_PALS);
                if (lit_tinted) setup_cmd(&setup, 0xfa000000, lit_tints[lamp]);
                setup_send(&setup);
            }
        }
        palettes = obj_lit[k];
        t3d_matrix_push(&mats[k]);
        if (obj_parts[k]) { for (unsigned bi = 0; bi < obj_nparts[k]; ++bi) if (obj_mask[k] >> bi & 1) rspq_block_run(obj_parts[k][bi]); }
        else rspq_block_run(obj_block[k]);
        t3d_matrix_pop(1);
        obj_parts[k] = NULL; obj_block[k] = NULL;   /* drawn: not again after the scenery */
    }
    t3d_state_set_depth_offset(0);
}

/* ---- Light pools (night) --------------------------------------------------- */
/* Fans on the ground, drawn after the scenery (the cars, drawn next, cover theirs), the lamps' without the depth test,
 * blended towards the light's colour by their shade alpha (the RDP's blender wraps past
 * full instead of clamping, so no adding: overlapping pools only come closer to the light's colour). Corners
 * in 1/POOL_UNIT of the world's units. Headlights: a wedge from the bumper along +z, brightest near; a lamp: a
 * disc of 8 corners about its foot. */
enum { POOL_UNIT = 64, POOL_MAX = 40, POOL_VERTS = 10, POOL_RING = 3, POOL_KINDS = 3 };   /* POOL_RING: the frame ring */
/* What only some weathers draw with is made when they first do and given back when the weather changes: a clear race holds none. */
typedef void *__attribute__((may_alias)) any_t;
static any_t *extras[12];
static unsigned extra_count;
static void extra(void *at, size_t bytes) {   /* zeroed, uncached; at: the pointer to it */
    assert(extra_count < sizeof extras / sizeof *extras);
    any_t *const p = at;
    *p = malloc_uncached_aligned(16, bytes);
    memset(*p, 0, bytes);
    extras[extra_count++] = p;
}
static T3DVertPacked *pool_verts[POOL_KINDS];   /* per kind: POOL_VERTS corners, uncached */
static T3DMat4FP *pool_mats;            /* POOL_RING x POOL_MAX, uncached */
static T3DVertPacked *pool_bent;        /* POOL_RING x POOL_MAX headlights, each bent to its road, uncached */
static rspq_block_t *pool_block[POOL_KINDS];

/* Corner i at (x, 0, z) on the ground, or (x, z, 0) upright for a glow. */
static void pool_corner(T3DVertPacked *v, unsigned i, float x, float z, uint32_t rgba) {
    int16_t *p = i & 1 ? v[i / 2].posB : v[i / 2].posA;
    const int upright = v == pool_verts[RENDER_POOL_GLOW];
    p[0] = (int16_t)(x * POOL_UNIT); p[1] = upright ? (int16_t)(z * POOL_UNIT) : 0; p[2] = upright ? 0 : (int16_t)(z * POOL_UNIT);
    *(i & 1 ? &v[i / 2].rgbaB : &v[i / 2].rgbaA) = rgba;
}

/* No shape here has edges along the picture's rows: seen from behind or upright, the thin triangles beside such an edge
 * overshoot their corner, a bright horizontal line (the author, 23 December). So the headlights' sides lie nearer than
 * their middle, and the discs start POOL_TURN round. */
#define POOL_TURN (float)(M_PI / 16)

static void pools_init(void) {
    if (pool_mats) return;
    extra(&pool_mats, POOL_RING * POOL_MAX * sizeof *pool_mats);
    for (unsigned k = 0; k < POOL_KINDS; ++k) extra(&pool_verts[k], POOL_VERTS / 2 * sizeof **pool_verts);
    extra(&pool_bent, POOL_RING * POOL_MAX * (POOL_VERTS / 2) * sizeof *pool_bent);
    /* Headlights: warm white. Rows across at the lamps, the bend and the end, bright along the middle and
     * fading to the sides (the chase camera is low: the road ahead is a thin strip on screen, so the pool runs long).
     * Each car's copy gets its road's heights (submit_pools). */
    const uint32_t hl = 0xfff0c800;
    T3DVertPacked *h = pool_verts[0];
    static const struct { float x, z; uint8_t a; } corner[POOL_VERTS] = {
        { 0, 0, 0 }, { 0, 0, 0xb0 }, { 0, 0, 0xb0 }, { 0, 0, 0 },   /* at the lamps (submit_pools) */
        { -3.6f, 0.7f * RENDER_POOL_BEND, 0 }, { 0, RENDER_POOL_BEND, 0xa8 }, { 3.6f, 0.7f * RENDER_POOL_BEND, 0 },
        { -5.5f, 0.8f * RENDER_POOL_END, 0 }, { 0, RENDER_POOL_END, 0x30 }, { 5.5f, 0.8f * RENDER_POOL_END, 0 } };
    for (unsigned i = 0; i < POOL_VERTS; ++i) pool_corner(h, i, corner[i].x, corner[i].z, hl | corner[i].a);
    /* A lamp (Beginner's floodlights): warm white, a centre and 8 corners at radius 7. */
    const uint32_t lp = 0xfff0d000;
    T3DVertPacked *l = pool_verts[1];
    pool_corner(l, 0, 0.0f, 0.0f, lp | 0x90);
    for (unsigned i = 0; i < 8; ++i)
        pool_corner(l, 1 + i, 7.0f * cosf(i * (float)M_PI / 4 + POOL_TURN), 7.0f * sinf(i * (float)M_PI / 4 + POOL_TURN), lp);
    pool_corner(l, 9, 0.0f, 0.0f, lp | 0x90);
    /* A glow: warm white, full at the centre, nothing at radius 1 (its matrix scales it). */
    const uint32_t gl = 0xfff2d400;
    T3DVertPacked *g = pool_verts[RENDER_POOL_GLOW];
    pool_corner(g, 0, 0.0f, 0.0f, gl | 0xff);
    for (unsigned i = 0; i < 8; ++i) pool_corner(g, 1 + i, cosf(i * (float)M_PI / 4 + POOL_TURN), sinf(i * (float)M_PI / 4 + POOL_TURN), gl);
    pool_corner(g, 9, 0.0f, 0.0f, gl | 0xff);
    for (unsigned k = 0; k < POOL_KINDS; ++k) {
        rspq_block_begin();
        if (k) t3d_vert_load(pool_verts[k], 0, POOL_VERTS);   /* the headlights': each its own */
        if (k == 0) {
            t3d_tri_draw(0, 1, 4); t3d_tri_draw(1, 5, 4); t3d_tri_draw(1, 2, 5); t3d_tri_draw(2, 6, 5); t3d_tri_draw(2, 3, 6);
            t3d_tri_draw(4, 5, 7); t3d_tri_draw(5, 8, 7); t3d_tri_draw(5, 6, 8); t3d_tri_draw(6, 9, 8);
        } else for (unsigned i = 0; i < 8; ++i) t3d_tri_draw(0, 1 + i, 1 + (i + 1) % 8);
        t3d_tri_sync();
        pool_block[k] = rspq_block_end();
    }
}

#define POOL_NEARER 0.85f
#define LAMP_X 0.57f            /* a car's lamps, on its body: on the bumper's face, the body's nose at 2.47 */
#define LAMP_Y 0.4f
#define LAMP_Z 2.42f
static void submit_pools(const render_frame_t *f, const float m[12], const float eye[3], uint32_t slot) {
    const unsigned n = f->pool_count < POOL_MAX ? f->pool_count : POOL_MAX;
    rdpq_mode_push();
    rdpq_mode_begin();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_zbuf(false, false);   /* the ground's own depth hid most of a flat pool (banking, the road's rise) */
    rdpq_mode_dithering(DITHER_NOISE_NONE);   /* the ground's own pattern a second time made rows of it (worst interlaced) */
    rdpq_mode_alphacompare(0);
    rdpq_mode_end();
    t3d_state_set_drawflags(T3D_FLAG_SHADED);
    T3DMat4FP *mats = pool_mats + slot * POOL_MAX;
    for (int tested = 0; tested < 2; ++tested) {   /* the lamps' pools, then the headlights and glows, depth-tested (not written) */
        if (tested && !opt.no_zbuf) {
            rdpq_mode_begin(); rdpq_mode_zbuf(true, false); rdpq_mode_zmode(ZMODE_STANDARD); rdpq_mode_end();
            /* The triangles must carry their depths too: without, the console's RDP tests what the last triangle left (rows
             * of light on and off along the road), the emulators 0, always in front (plan row 156). */
            t3d_state_set_drawflags(T3D_FLAG_SHADED | T3D_FLAG_DEPTH);
        }
        for (unsigned k = 0; k < n; ++k) {
            const unsigned kind = f->pools[k].kind;
            if ((kind != RENDER_POOL_LAMP) != tested) continue;
            /* Headlights: drawn nearer the eye, the same on screen, so that the road under them passes the test and what
             * stands well in front of them (a wall, the brow of a hill) hides them. */
            const float near = kind == RENDER_POOL_HEADLIGHTS ? POOL_NEARER : 1.0f;
            float M[12];
            for (int i = 0; i < 12; ++i) M[i] = f->pools[k].matrix[i] * near;
            /* Far off, headlights are a strip a row or two high, on and off as it moves (between an interlaced picture's
             * fields too): faded out from 6 rows of a field to 2, then not drawn. */
            float fade = 1.0f;
            if (kind == RENDER_POOL_HEADLIGHTS) {
                const float *P = f->pools[k].matrix;
                const float za = P[11] + 1.8f * P[8], zb = P[11] + RENDER_POOL_END * P[8] + f->pools[k].end * P[5];
                if (za > 1.0f && zb > 1.0f) {
                    const float rows = fabsf((P[10] + 1.8f * P[7]) / za - (P[10] + RENDER_POOL_END * P[7] + f->pools[k].end * P[4]) / zb) *
                                       f->focus * (320.0f / 496.0f) * (ky > 1 ? ky / 2 : ky);
                    fade = fminf((rows - 2.0f) / 4.0f, 1.0f);
                    if (fade <= 0.0f) continue;
                }
            }
            object_matrix(&mats[k], M, m, eye, 1.0f / POOL_UNIT);
            t3d_matrix_push(&mats[k]);
            if (kind == RENDER_POOL_HEADLIGHTS) {
                const render_pool_t *p = &f->pools[k];
                T3DVertPacked bent[POOL_VERTS / 2];
                memcpy(bent, pool_verts[0], sizeof bent);
                for (unsigned i = 0; i < 4; ++i) {   /* from the car's own lamps, wherever it leans */
                    static const float x[4] = { -0.85f, -LAMP_X, LAMP_X, 0.85f };
                    int16_t *c = i & 1 ? bent[i / 2].posB : bent[i / 2].posA;
                    float d[3];
                    for (int a = 0; a < 3; ++a)
                        d[a] = p->car[9 + a] + x[i] * p->car[a] + LAMP_Y * p->car[3 + a] + LAMP_Z * p->car[6 + a] - p->matrix[9 + a];
                    for (int a = 0; a < 3; ++a)
                        c[a] = (int16_t)((d[0] * p->matrix[3 * a] + d[1] * p->matrix[3 * a + 1] + d[2] * p->matrix[3 * a + 2]) * POOL_UNIT);
                }
                for (unsigned i = 0; i < POOL_VERTS; ++i) {
                    int16_t *c = i & 1 ? bent[i / 2].posB : bent[i / 2].posA;
                    const float z = c[2] * (1.0f / POOL_UNIT);
                    const float row = z <= RENDER_POOL_BEND ? p->bend * (z / RENDER_POOL_BEND) : p->bend + (p->end - p->bend) *
                                      ((z - RENDER_POOL_BEND) / (RENDER_POOL_END - RENDER_POOL_BEND));
                    if (i > 3) c[1] = (int16_t)(row * POOL_UNIT + p->bank * c[0]);
                    if (fade < 1.0f) {
                        uint32_t *rgba = i & 1 ? &bent[i / 2].rgbaB : &bent[i / 2].rgbaA;
                        *rgba = (*rgba & ~0xffu) | (uint32_t)((*rgba & 0xff) * fade);
                    }
                }
                T3DVertPacked *to = pool_bent + (slot * POOL_MAX + k) * (POOL_VERTS / 2);
                memcpy(to, bent, sizeof bent);
                t3d_vert_load(to, 0, POOL_VERTS);
            }
            rspq_block_run(pool_block[kind]);
            t3d_matrix_pop(1);
        }
    }
    rdpq_mode_pop();
}

/* The cars' lamps, on after all the objects: at the bumper's two round holes, of the cars facing the camera (by their
 * headlight pools). Discs lying on the bumper, in view space, all in one matrix and mode, blended, depth-tested. */
enum { LAMP_CARS = 10, LAMP_LOAD = 5, LAMP_CORNERS = 14 };   /* two lamps a car, each a middle and six; five cars' a vertex load */
static void submit_lamps(const render_frame_t *f, const float m[12], const float eye[3], uint32_t slot) {
    static T3DVertPacked *verts;
    static T3DMat4FP *mats;
    if (!verts) {
        extra(&verts, POOL_RING * LAMP_CARS * (LAMP_CORNERS / 2) * sizeof *verts);
        extra(&mats, POOL_RING * sizeof *mats);
    }
    T3DVertPacked *v = verts + slot * LAMP_CARS * (LAMP_CORNERS / 2);
    unsigned n = 0;
    for (unsigned k = 0; k < f->pool_count && n < LAMP_CARS; ++k) {
        const float *M = f->pools[k].car;
        if (f->pools[k].kind != RENDER_POOL_HEADLIGHTS) continue;
        float at[3];   /* between the lamps */
        for (int a = 0; a < 3; ++a) at[a] = M[9 + a] + LAMP_Y * M[3 + a] + LAMP_Z * M[6 + a];
        if (at[2] < 1.0f || at[0] * M[6] + at[1] * M[7] + at[2] * M[8] >= 0.0f) continue;
        const float r = fmaxf(0.2f, at[2] * (ky > 1 ? 0.0095f : 0.006f));   /* two rows (of a field) at least, however far */
        for (int side = 0; side < 2; ++side) {
            float c[3];
            for (int a = 0; a < 3; ++a) c[a] = at[a] + (side ? LAMP_X : -LAMP_X) * M[a];
            for (unsigned i = 0; i < 7; ++i) {
                static const float y[7] = { 0, 1, 0.5f, -0.5f, -1, -0.5f, 0.5f }, x[7] = { 0, 0, 0.87f, 0.87f, 0, -0.87f, -0.87f };   /* POOL_TURN's reason */
                const unsigned at_ = LAMP_CORNERS * n + 7 * side + i;
                int16_t *p = at_ & 1 ? v[at_ / 2].posB : v[at_ / 2].posA;
                for (int a = 0; a < 3; ++a) p[a] = (int16_t)((c[a] + r * (x[i] * M[a] + y[i] * M[3 + a])) * POOL_UNIT);   /* flat on it */
                *(at_ & 1 ? &v[at_ / 2].rgbaB : &v[at_ / 2].rgbaA) = i ? 0xfff6d860 : 0xffffffff;
            }
        }
        ++n;
    }
    if (!n) return;
    static const float view_frame[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };   /* local = view space */
    object_matrix(&mats[slot], view_frame, m, eye, 1.0f / POOL_UNIT);
    rdpq_mode_push();
    rdpq_mode_begin();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_zbuf(!opt.no_zbuf, false);
    rdpq_mode_zmode(ZMODE_STANDARD);
    rdpq_mode_alphacompare(0);
    rdpq_mode_end();
    t3d_state_set_drawflags((opt.no_zbuf ? 0 : T3D_FLAG_DEPTH) | T3D_FLAG_SHADED);
    t3d_matrix_push(&mats[slot]);
    t3d_state_set_depth_offset(2 * RENDER_OBJECT_DEPTH_OFFSET);   /* before the body, which has one */
    for (unsigned from = 0; from < n; from += LAMP_LOAD) {
        const unsigned cars = n - from < LAMP_LOAD ? n - from : LAMP_LOAD;
        t3d_vert_load(v + LAMP_CORNERS / 2 * from, 0, LAMP_CORNERS * cars);
        for (unsigned l = 0; l < 2 * cars; ++l)
            for (unsigned i = 0; i < 6; ++i) t3d_tri_draw(7 * l, 7 * l + 1 + i, 7 * l + 1 + (i + 1) % 6);
        t3d_tri_sync();
    }
    t3d_state_set_depth_offset(0);
    t3d_matrix_pop(1);
    rdpq_mode_pop();
}

/* ---- Rain's fog as it was (opt.rain_fog 1; plan row 87) --------------------------- */
/* Sheets across the view at FOG_DEPTH ahead, in the rain sky's horizon colour, blended by FOG_ALPHA and depth-tested
 * without writing: each fogs only what lies behind it, so the scene fades into the sky by distance (beyond the second,
 * about three quarters fog), the cars too. In view space (their matrix the view's own frame), from a little below the
 * horizon up: what is nearer the camera is never behind them. */
/* Each sheet a band about the horizon (plan row 59): whole, they were about 1.5 screens of blended, depth-read pixels a
 * frame, most of it open sky (which they only tinted: SKY_TOP holds the tint now) and near road in front of them. What
 * lies beyond a sheet shows within FOG_BELOW under the horizon (the ground, its slopes) and FOG_ABOVE[k] over it (hills,
 * stands, trees). */
enum { FOG_PLANES = 2 };
static const float FOG_DEPTH[FOG_PLANES] = { 90.0f, 200.0f };
static const uint8_t FOG_ALPHA[FOG_PLANES] = { 72, 150 };
static const float FOG_ABOVE[FOG_PLANES] = { 0.6f, 0.4f }, FOG_BELOW = 0.12f;   /* sheet heights over the depth */
static T3DVertPacked *fog_verts;   /* POOL_RING frames' corners: the RSP reads a frame's while the next is made */
static T3DMat4FP *fog_mats;

static void fog_corner(T3DVertPacked *vs, unsigned i, float x, float y, float z, uint32_t rgba) {
    T3DVertPacked *v = &vs[i / 2];
    int16_t *p = i & 1 ? v->posB : v->posA;
    p[0] = (int16_t)(x * POOL_UNIT); p[1] = (int16_t)(y * POOL_UNIT); p[2] = (int16_t)(z * POOL_UNIT);
    *(i & 1 ? &v->rgbaB : &v->rgbaA) = rgba;
}

static void submit_fog(const float m[12], const float eye[3], uint32_t frame) {
    if (!fog_mats) {
        extra(&fog_mats, POOL_RING * sizeof *fog_mats);
        extra(&fog_verts, POOL_RING * FOG_PLANES * 2 * sizeof *fog_verts);
    }
    T3DVertPacked *vs = fog_verts + frame % POOL_RING * FOG_PLANES * 2;
    /* The world's up in view space (either sign): on a sheet at depth d the horizon is where up . (x, y, d) = 0. */
    const float u0 = m[3], u1 = m[4], u2 = m[5];
    const int band = fabsf(u1) > 0.5f;   /* else (the camera far off level) whole */
    const uint8_t *c = SKY_HORIZON[RENDER_RAIN];
    for (unsigned k = 0; k < FOG_PLANES; ++k) {
        const float d = FOG_DEPTH[k];
        const uint32_t rgba = (uint32_t)c[0] << 24 | (uint32_t)c[1] << 16 | (uint32_t)c[2] << 8 | FOG_ALPHA[k];
        for (unsigned i = 0; i < 4; ++i) {
            const float x = (i == 0 || i == 3 ? -1.4f : 1.4f) * d;
            const float y = band ? -(u2 * d + u0 * x) / u1 + (i < 2 ? -FOG_BELOW : FOG_ABOVE[k]) * d
                                 : (i < 2 ? -0.25f : 1.2f) * d;
            fog_corner(vs, 4 * k + i, x, y, d, rgba);
        }
    }
    static const float view_frame[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };   /* local = view space */
    T3DMat4FP *mat = &fog_mats[frame % POOL_RING];
    object_matrix(mat, view_frame, m, eye, 1.0f / POOL_UNIT);
    rdpq_mode_push();
    rdpq_mode_begin();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_zbuf(!opt.no_zbuf, false);
    rdpq_mode_zmode(ZMODE_STANDARD);
    rdpq_mode_alphacompare(0);
    rdpq_mode_end();
    t3d_state_set_drawflags((opt.no_zbuf ? 0 : T3D_FLAG_DEPTH) | T3D_FLAG_SHADED);
    t3d_matrix_push(mat);
    t3d_vert_load(vs, 0, FOG_PLANES * 4);
    for (unsigned k = 0; k < FOG_PLANES; ++k) { t3d_tri_draw(4 * k, 4 * k + 1, 4 * k + 2); t3d_tri_draw(4 * k, 4 * k + 2, 4 * k + 3); }
    t3d_tri_sync();
    t3d_matrix_pop(1);
    rdpq_mode_pop();
}

/* ---- The rain's tornado ----------------------------------------------------- */
/* A funnel of noise that turns: a strip across the view, FUNNEL_COLS corners in FUNNEL_ROWS rings, its texture wound round
 * it (as much as half a turn shows) and moved on with its age, see-through towards its edges. Under a dark patch of cloud,
 * over a skirt of dust; bits of wreckage circle its foot. In the world's axes about its foot, depth-tested, not written; the
 * distance's fog mixed into its colours here, less than the scenery's: it shows from afar. */
enum { FUNNEL_ROWS = 11, FUNNEL_COLS = 6, FUNNEL = FUNNEL_ROWS * FUNNEL_COLS, FUNNEL_BITS = 9, FUNNEL_FAN = 10,
       FUNNEL_REST = 2 * FUNNEL_FAN + 4 * FUNNEL_BITS, FUNNEL_TEX = 64 };
static surface_t funnel_tex;   /* 64 x 64 I4, 2 KB: the same however it repeats; its first texel white */
static uint8_t *funnel_texels;
static T3DVertPacked *funnel_verts;
static T3DMat4FP *funnel_mats;

static void funnel_init(void) {
    if (funnel_mats) return;
    extra(&funnel_mats, POOL_RING * sizeof *funnel_mats);
    extra(&funnel_verts, POOL_RING * (FUNNEL + FUNNEL_REST) / 2 * sizeof *funnel_verts);
    extra(&funnel_texels, FUNNEL_TEX * FUNNEL_TEX / 2);
    funnel_tex = surface_make(funnel_texels, FMT_I4, FUNNEL_TEX, FUNNEL_TEX, FUNNEL_TEX / 2);
    uint8_t *t = funnel_tex.buffer;
    /* Noise drawn out along s: lattices of 8 x 16 and 16 x 32 cells, smoothed. */
    static uint8_t cell[2][32][16];
    uint32_t seed = 77;
    for (int o = 0; o < 2; ++o) for (int y = 0; y < 32; ++y) for (int x = 0; x < 16; ++x) {
        seed = seed * 1664525u + 1013904223u;
        cell[o][y][x] = (uint8_t)(seed >> 24);
    }
    for (int y = 0; y < FUNNEL_TEX; ++y) for (int x = 0; x < FUNNEL_TEX; ++x) {
        float v = 0;
        for (int o = 0; o < 2; ++o) {
            const int w = 8 << o, h = 16 << o, sx = FUNNEL_TEX / w, sy = FUNNEL_TEX / h;
            const int cx = x / sx, cy = y / sy;
            float fx = (float)(x % sx) / (float)sx, fy = (float)(y % sy) / (float)sy;
            fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
            const float a = cell[o][cy][cx] * (1 - fx) + cell[o][cy][(cx + 1) % w] * fx;
            const float b = cell[o][(cy + 1) % h][cx] * (1 - fx) + cell[o][(cy + 1) % h][(cx + 1) % w] * fx;
            v += (a * (1 - fy) + b * fy) * (o ? 0.35f : 0.65f);
        }
        const int k = x + y == 0 ? 15 : (int)fminf(15, 5.5f + v * (10.5f / 255.0f));
        uint8_t *p = &t[y * funnel_tex.stride + x / 2];
        *p = x & 1 ? (uint8_t)((*p & 0xf0) | k) : (uint8_t)((*p & 0x0f) | k << 4);
    }
}

static void funnel_corner(T3DVertPacked *v, unsigned i, const float p[3], float s, float t, uint32_t rgba) {
    int16_t *to = i & 1 ? v[i / 2].posB : v[i / 2].posA, *st = i & 1 ? v[i / 2].stB : v[i / 2].stA;
    for (int a = 0; a < 3; ++a) to[a] = (int16_t)(p[a] * POOL_UNIT);
    st[0] = (int16_t)(s * 32); st[1] = (int16_t)(t * 32);
    *(i & 1 ? &v[i / 2].rgbaB : &v[i / 2].rgbaA) = rgba;
}
/* k mixed with the rain's horizon by `fog`, with alpha a. */
static uint32_t funnel_colour(const uint8_t k[3], float fog, float a) {
    uint32_t c = 0;
    for (int i = 0; i < 3; ++i) c = c << 8 | (uint32_t)(k[i] + (SKY_HORIZON[RENDER_RAIN][i] - k[i]) * fog);
    return c << 8 | (uint32_t)(a < 0 ? 0 : a > 255 ? 255 : a);
}
/* The funnel's axis at height h, off the foot. */
static void funnel_axis(const render_tornado_t *f, float h, float to[3]) {
    to[0] = 0.075f * h * sinf(0.9f * f->age + 0.055f * h); to[1] = h; to[2] = 0.075f * h * cosf(0.7f * f->age + 0.045f * h);
}

static void submit_tornado(const render_tornado_t *f, const float m[12], const float eye[3], uint32_t slot) {
    static const uint8_t TOP[3] = { 62, 64, 74 }, FOOT[3] = { 104, 98, 90 }, DUST[3] = { 150, 140, 124 }, CLOUD[3] = { 58, 60, 70 },
                         BIT[3] = { 52, 44, 36 };
    float d[3], x[3];   /* from the eye, level; the view's right there */
    for (int a = 0; a < 3; ++a) d[a] = f->at[a] - eye[a];
    const float far = sqrtf(d[0] * d[0] + d[2] * d[2]);
    if (far > 700.0f || d[0] * m[2] + d[1] * m[5] + d[2] * m[8] < -30.0f) return;
    if (far > 0.5f) { x[0] = d[2] / far; x[1] = 0; x[2] = -d[0] / far; } else { x[0] = m[0]; x[1] = 0; x[2] = m[6]; }
    const float fog = fminf(0.62f, far * (1.0f / 520.0f)), all = 255.0f * f->strength;
    funnel_init();
    T3DVertPacked *v = funnel_verts + slot * (FUNNEL + FUNNEL_REST) / 2;
    /* Forming and dying it draws up into the cloud. */
    const float up = (1 - f->strength) * 40.0f;
    static const float ACROSS[FUNNEL_COLS] = { -1, -0.72f, -0.26f, 0.26f, 0.72f, 1 }, SOLID[FUNNEL_COLS] = { 0, 0.72f, 0.95f, 0.95f, 0.72f, 0 };
    const float turn = fmodf(f->age * 1.3f, 1.0f) * 2 * FUNNEL_TEX;   /* two repeats a turn */
    for (unsigned r = 0; r < FUNNEL_ROWS; ++r) {
        const float k = (float)r / (FUNNEL_ROWS - 1), h = up + (72.0f - up) * k * (0.35f + 0.65f * k);
        const float wide = 1.5f + 0.0036f * h * h + 0.35f * sinf(3.0f * f->age + 0.4f * h);
        float axis[3];
        funnel_axis(f, h, axis);
        uint8_t c[3];
        for (int i = 0; i < 3; ++i) c[i] = (uint8_t)(FOOT[i] + (TOP[i] - FOOT[i]) * fminf(1, 1.6f * k));
        const float solid = all * (r == FUNNEL_ROWS - 1 ? 0.0f : r == FUNNEL_ROWS - 2 ? 0.6f : r == 0 && up > 1 ? 0.0f : 1.0f);
        for (unsigned i = 0; i < FUNNEL_COLS; ++i) {
            float p[3];
            for (int a = 0; a < 3; ++a) p[a] = axis[a] + ACROSS[i] * wide * x[a];
            const float round = asinf(ACROSS[i]) * (FUNNEL_TEX / (float)M_PI);   /* half a turn, one repeat, across it */
            funnel_corner(v, r * FUNNEL_COLS + i, p, round + turn - 1.1f * h - 64, 0.9f * h, funnel_colour(c, fog, solid * SOLID[i]));
        }
    }
    T3DVertPacked *w = v + FUNNEL / 2;
    float top[3];
    funnel_axis(f, 70.0f, top);
    for (unsigned i = 0; i < FUNNEL_FAN; ++i) {   /* the cloud it hangs from, flat; the dust about its foot, upright */
        const float a = (float)i * (float)(M_PI / 4) + POOL_TURN, c = i ? cosf(a) : 0, s = i ? sinf(a) : 0;
        const float over[3] = { top[0] + 46.0f * c, 70.0f + 3.0f * c, top[2] + 46.0f * s };
        funnel_corner(w, i, over, 40.0f * c + 8.0f * f->age, 40.0f * s, funnel_colour(CLOUD, fog, i ? 0 : 0.9f * all));
        const float dust[3] = { 7.5f * c * x[0], fmaxf(-0.3f, 0.9f + (3.2f + 0.5f * sinf(4 * f->age)) * s), 7.5f * c * x[2] };
        funnel_corner(w, FUNNEL_FAN + i, dust, 24.0f * c + 0.5f * turn, 20.0f * s, funnel_colour(DUST, fog, i ? 0 : 0.95f * all * f->strength));
    }
    for (unsigned b = 0; b < FUNNEL_BITS; ++b) {   /* the first texel, white: their own colour */
        const float a = f->age * (3.4f + 0.37f * (float)(b % 5)) + 2.4f * (float)b, h = 1.0f + fmodf(1.9f * (float)b + 1.6f * f->age, 15.0f);
        const float out = 2.6f + 0.14f * h + 0.5f * (float)(b % 3), size = 0.16f + 0.07f * (float)(b % 4), lean = 5 * a;
        const float at[3] = { out * cosf(a), h, out * sinf(a) }, c = size * cosf(lean), s = size * sinf(lean);
        static const float QX[4] = { 1, 0, -1, 0 }, QY[4] = { 0, 1, 0, -1 };
        for (unsigned i = 0; i < 4; ++i) {
            const float qx = QX[i] * c - 0.6f * QY[i] * s, qy = QX[i] * s + 0.6f * QY[i] * c;
            const float p[3] = { at[0] + qx * x[0], at[1] + qy, at[2] + qx * x[2] };
            funnel_corner(w, 2 * FUNNEL_FAN + 4 * b + i, p, 0, 0, funnel_colour(BIT, fog, f->strength > 0.5f ? 255 : 0));
        }
    }
    const float frame[12] = { m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8],
                              m[0] * d[0] + m[3] * d[1] + m[6] * d[2], m[1] * d[0] + m[4] * d[1] + m[7] * d[2], m[2] * d[0] + m[5] * d[1] + m[8] * d[2] };
    object_matrix(&funnel_mats[slot], frame, m, eye, 1.0f / POOL_UNIT);
    rdpq_mode_push();
    rdpq_mode_begin();
    rdpq_mode_combiner(RDPQ_COMBINER1((TEX0, 0, SHADE, 0), (TEX0, 0, SHADE, 0)));
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_zbuf(!opt.no_zbuf, false);
    rdpq_mode_zmode(ZMODE_STANDARD);
    rdpq_mode_alphacompare(0);
    rdpq_mode_tlut(TLUT_NONE);
    rdpq_mode_end();
    rdpq_tex_upload(TILE0, &funnel_tex, &(rdpq_texparms_t){ .s.repeats = REPEAT_INFINITE, .t.repeats = REPEAT_INFINITE });
    t3d_state_set_drawflags((opt.no_zbuf ? 0 : T3D_FLAG_DEPTH) | T3D_FLAG_SHADED | T3D_FLAG_TEXTURED);
    t3d_matrix_push(&funnel_mats[slot]);
    t3d_vert_load(w, 0, FUNNEL_REST);
    for (unsigned i = 1; i <= 8; ++i) t3d_tri_draw(0, i, i % 8 + 1);
    t3d_tri_sync();
    t3d_vert_load(v, 0, FUNNEL);
    for (unsigned r = 0; r + 1 < FUNNEL_ROWS; ++r)
        for (unsigned i = 0; i + 1 < FUNNEL_COLS; ++i) {
            const unsigned a = r * FUNNEL_COLS + i;
            t3d_tri_draw(a, a + 1, a + FUNNEL_COLS); t3d_tri_draw(a + 1, a + FUNNEL_COLS + 1, a + FUNNEL_COLS);
        }
    t3d_tri_sync();
    t3d_vert_load(w, 0, FUNNEL_REST);
    for (unsigned i = 1; i <= 8; ++i) t3d_tri_draw(FUNNEL_FAN, FUNNEL_FAN + i, FUNNEL_FAN + i % 8 + 1);
    for (unsigned b = 0; b < FUNNEL_BITS; ++b) {
        const unsigned a = 2 * FUNNEL_FAN + 4 * b;
        t3d_tri_draw(a, a + 1, a + 2); t3d_tri_draw(a, a + 2, a + 3);
    }
    t3d_tri_sync();
    t3d_matrix_pop(1);
    rdpq_mode_pop();
}

static uint8_t sheltered[2];   /* the camera under a roof, a half's each (draw_precipitation) */
int render_sheltered(void) { return sheltered[0] && sheltered[1]; }
static int fall_state = RENDER_FALL;
void render_set_fall(int how) { fall_state = how; }
int render_fall(void) { return fall_state; }

/* ---- The cars' spray in the rain -------------------------------------------- */
/* Three soft clouds behind each fast car, larger and thinner the farther back, never two frames the same size: fans facing the
 * eye, in view space, all in one matrix and mode, blended, depth-tested, not written. */
enum { SPRAY_CARS = 8, SPRAY_PUFFS = 3, SPRAY_FAN = 10, SPRAY_MAX = SPRAY_CARS * SPRAY_PUFFS, SPRAY_LOAD = 6 };   /* fans a vertex load */
static void submit_spray(const render_frame_t *f, const float m[12], const float eye[3], uint32_t slot) {
    static T3DVertPacked *verts;
    static T3DMat4FP *mats;
    static uint32_t seed = 1;
    if (!verts) {
        extra(&verts, POOL_RING * SPRAY_MAX * (SPRAY_FAN / 2) * sizeof *verts);
        extra(&mats, POOL_RING * sizeof *mats);
    }
    static const struct { float back, up, wide, high, alpha; } PUFF[SPRAY_PUFFS] = {
        { 3.0f, 0.45f, 1.6f, 0.75f, 200 }, { 5.4f, 0.85f, 2.3f, 1.25f, 150 }, { 9.0f, 1.2f, 3.2f, 1.7f, 96 } };
    T3DVertPacked *v = verts + slot * SPRAY_MAX * (SPRAY_FAN / 2);
    /* The world's up in the view, and across it on the screen. */
    const float ul = sqrtf(m[3] * m[3] + m[4] * m[4]);
    if (ul < 0.2f) return;
    const float ux = m[3] / ul, uy = m[4] / ul;
    unsigned n = 0;
    if (fall_state == RENDER_FALL_HELD) seed = 1;   /* the same picture every frame */
    for (unsigned k = 0; k < f->spray_count && k < SPRAY_CARS; ++k)
        for (unsigned j = 0; j < SPRAY_PUFFS; ++j) {
            const render_spray_t *s = &f->sprays[k];
            float d[3], c[3];
            for (int a = 0; a < 3; ++a) d[a] = s->at[a] - PUFF[j].back * s->dir[a] + (a == 1 ? PUFF[j].up : 0.0f) - eye[a];
            for (int r = 0; r < 3; ++r) c[r] = m[r] * d[0] + m[3 + r] * d[1] + m[6 + r] * d[2];
            /* Not in the eye: thinner from 7 units to 2. */
            const float near = fminf(1.0f, (c[2] - 2.0f) * 0.2f);
            if (near <= 0.0f || fabsf(c[0]) > 1.2f * c[2] + 4.0f) continue;
            seed = seed * 1664525u + 1013904223u;
            const float size = 0.85f + (float)(seed >> 24) * (0.3f / 255.0f), w = PUFF[j].wide * size, h = PUFF[j].high * (1.85f - size);
            const uint32_t rgb = 0xdce2ec00, alpha = (uint32_t)(PUFF[j].alpha * s->strength * near);
            for (unsigned i = 0; i < SPRAY_FAN; ++i) {
                const unsigned at = SPRAY_FAN * n + i;
                const float turn = (float)i * (float)(M_PI / 4) + POOL_TURN, x = i ? w * cosf(turn) : 0, y = i ? h * sinf(turn) : 0;
                int16_t *p = at & 1 ? v[at / 2].posB : v[at / 2].posA;
                p[0] = (int16_t)((c[0] + x * uy + y * ux) * POOL_UNIT);
                p[1] = (int16_t)((c[1] - x * ux + y * uy) * POOL_UNIT);
                p[2] = (int16_t)(c[2] * POOL_UNIT);
                *(at & 1 ? &v[at / 2].rgbaB : &v[at / 2].rgbaA) = i ? rgb : rgb | alpha;
            }
            ++n;
        }
    if (!n) return;
    static const float view_frame[12] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };   /* local = view space */
    object_matrix(&mats[slot], view_frame, m, eye, 1.0f / POOL_UNIT);
    rdpq_mode_push();
    rdpq_mode_begin();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_zbuf(!opt.no_zbuf, false);
    rdpq_mode_zmode(ZMODE_STANDARD);
    rdpq_mode_alphacompare(0);
    rdpq_mode_end();
    t3d_state_set_drawflags((opt.no_zbuf ? 0 : T3D_FLAG_DEPTH) | T3D_FLAG_SHADED);
    t3d_matrix_push(&mats[slot]);
    for (unsigned from = 0; from < n; from += SPRAY_LOAD) {
        const unsigned fans = n - from < SPRAY_LOAD ? n - from : SPRAY_LOAD;
        t3d_vert_load(v + SPRAY_FAN / 2 * from, 0, SPRAY_FAN * fans);
        for (unsigned k = 0; k < fans; ++k)
            for (unsigned i = 0; i < 8; ++i) t3d_tri_draw(SPRAY_FAN * k, SPRAY_FAN * k + 1 + i, SPRAY_FAN * k + 1 + (i + 1) % 8);
        t3d_tri_sync();
    }
    t3d_matrix_pop(1);
    rdpq_mode_pop();
}
int render_raining(void) { return weather == RENDER_RAIN && !opt.no_fall && fall_state != RENDER_FALL_OFF && !render_sheltered(); }

/* ---- Snow, rain and leaves falling ------------------------------------------ */
/* What stands over the course (tools/scene/convert_overhead.py): tiles of OVER_TILE units, sorted by x then z, with the
 * height of the roof there (a tunnel, a bridge) and of the trees; those round the camera laid out in a grid a frame. */
enum { ROOFS, TREES, OVER_GRID = 16, OVER_NONE = -32768 };
#define OVER_TILE 4.0f
static struct { uint8_t *file; const uint32_t *keys[2]; const int16_t *heights[2]; uint32_t n[2]; } over;
static int16_t over_grid[2][OVER_GRID][OVER_GRID];

static void overhead_load(const char *scene) {
    if (weather != RENDER_SNOW && weather != RENDER_RAIN && weather != RENDER_AUTUMN) return;
    char name[40];
    snprintf(name, sizeof name, "%.*s.ovr", (int)strlen(scene) - 4, scene);
    over.file = asset_load(name, NULL);
    assertf(!memcmp(over.file, "OVR1", 4), "%s: not an overhead file (OVR1)", name);
    memcpy(over.n, over.file + 4, 8);
    if (weather != RENDER_AUTUMN) {   /* the trees are the leaves' only */
        over.n[TREES] = 0;
        over.file = realloc(over.file, 12 + 6 * over.n[ROOFS] + 2);
    }
    const uint8_t *p = over.file + 12;
    for (int t = 0; t < 2; ++t) {
        over.keys[t] = (const uint32_t *)p; p += 4 * over.n[t];
        over.heights[t] = (const int16_t *)p; p += 2 * (over.n[t] + (over.n[t] & 1));
    }
}
static void overhead_free(void) { free(over.file); memset(&over, 0, sizeof over); sheltered[0] = sheltered[1] = 0; }

static int over_tile(float v) { return (int)floorf(v * (1.0f / OVER_TILE)); }
/* Table t's tiles from x0, z0 on into its grid. */
static void overhead_near(int t, int x0, int z0) {
    const uint32_t *keys = over.keys[t];
    for (int x = x0; x < x0 + OVER_GRID; ++x) {
        int16_t *column = over_grid[t][x & (OVER_GRID - 1)];
        for (int z = 0; z < OVER_GRID; ++z) column[z] = OVER_NONE;
        const uint32_t from = (uint32_t)(x + 32768) << 16 | (uint32_t)(z0 + 32768);
        uint32_t lo = 0, hi = over.n[t];
        while (lo < hi) { const uint32_t mid = (lo + hi) / 2; if (keys[mid] < from) lo = mid + 1; else hi = mid; }
        for (; lo < over.n[t] && keys[lo] < from + OVER_GRID; ++lo) column[keys[lo] & (OVER_GRID - 1)] = over.heights[t][lo];
    }
}
static int under(int t, const float p[3]) {
    return over_grid[t][over_tile(p[0]) & (OVER_GRID - 1)][over_tile(p[2]) & (OVER_GRID - 1)] > p[1] * 4.0f;
}

/* FLAKES points in the world in a box about the camera, a little ahead of it, falling along the world's down (the
 * view's, as the camera hardly rolls) and wrapped round the box: the car's motion streams them past as it does the
 * scenery. Projected as the scenery is (arcade_projection, the race's fit) and drawn over the 3D, under the HUD,
 * without depth: snow as white points (1 to 3 pixels square), rain as see-through streaks along each drop's way past the
 * camera (draw_streak), with its splashes on the road, leaves in a wider, lower box
 * as they turn, by the trees and below their tops only. None under a roof, and none at all while the camera is under
 * one: they would show through its walls. */
enum { FLAKES = 320, LEAF_COLOURS = 4 };
static float flakes[FLAKES][3];
static uint32_t flake_seed = 0x9e3779b9u;
static float flake_rand(void) {   /* -1..1 */
    flake_seed = flake_seed * 1664525u + 1013904223u;
    return (float)(flake_seed >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

/* A streak from its thin tail (x0, y0) to its head (x1, y1), `wide` pixels there, as one raw triangle of the RDP's (8 words, as
 * rdpq_triangle_cpu makes them): widened across the way it runs less, so that no row or column of it is left out. */
static unsigned streak_words(uint32_t *w, float x0, float y0, float x1, float y1, float wide) {
    const int flat = fabsf(x1 - x0) > fabsf(y1 - y0);
    float v[3][2] = { { x0, y0 }, { x1 - (flat ? 0 : wide * 0.5f), y1 - (flat ? wide * 0.5f : 0) },
                      { x1 + (flat ? 0 : wide * 0.5f), y1 + (flat ? wide * 0.5f : 0) } };
    for (int i = 0; i < 3; ++i) v[i][1] = floorf(v[i][1] * 4.0f) * 0.25f;
    const float *a = v[0], *b = v[1], *c = v[2], *swap;
    if (a[1] > b[1]) { swap = a; a = b; b = swap; }
    if (b[1] > c[1]) { swap = b; b = c; c = swap; }
    if (a[1] > b[1]) { swap = a; a = b; b = swap; }
    const float hx = c[0] - a[0], hy = c[1] - a[1], mx = b[0] - a[0], my = b[1] - a[1], ly = c[1] - b[1];
    if (hy < 0.25f) return 0;
    const float ish = hx / hy, ism = my > 0 ? mx / my : 0, isl = ly > 0 ? (c[0] - b[0]) / ly : 0, fy = floorf(a[1]) - a[1];
    w[0] = 0x08000000u | (hx * my - hy * mx < 0 ? 1u << 23 : 0) | ((uint32_t)(int32_t)(c[1] * 4) & 0x3fff);
    w[1] = ((uint32_t)(int32_t)(b[1] * 4) & 0x3fff) << 16 | ((uint32_t)(int32_t)(a[1] * 4) & 0x3fff);
#define FIXED(f) ((uint32_t)(int32_t)((f) * 65536.0f))
    w[2] = FIXED(b[0]); w[3] = FIXED(isl); w[4] = FIXED(a[0] + fy * ish); w[5] = FIXED(ish); w[6] = FIXED(a[0] + fy * ism); w[7] = FIXED(ism);
#undef FIXED
    return 8;
}

static void draw_precipitation(const render_frame_t *f, const float m[12], const float eye[3]) {
    /* A half's own, of half the flakes: they fall about its camera. */
    static struct { uint64_t last; float age, cover, eye[3], speed[3]; int set; } halves[2];
    const unsigned second = window.y != 0, first = second ? FLAKES / 2 : 0, end = SPLIT && !second ? FLAKES / 2 : FLAKES;
    const uint64_t now = get_ticks();
    const int held = fall_state == RENDER_FALL_HELD;
    float dt = halves[second].last && !held ? TIMER_MICROS_LL(now - halves[second].last) * 1e-6f : 0.0f;
    halves[second].last = now;
    /* The camera's speed, for the rain's streaks; a cut to another camera is none. */
    for (int a = 0; a < 3; ++a) {
        const float moved = eye[a] - halves[second].eye[a], speed = dt > 0.001f ? moved / dt : 0.0f;
        halves[second].eye[a] = eye[a];
        if (!held && fabsf(speed) < 400.0f) halves[second].speed[a] += (speed - halves[second].speed[a]) * 0.35f;
    }
    if (dt > 0.1f) dt = 0.1f;
    const int snow = weather == RENDER_SNOW, leaves = weather == RENDER_AUTUMN, fill = snow || leaves;
    static const float BOX[3] = { 10, 10, 10 }, LEAF_BOX[3] = { 22, 8, 22 };
    const float *box = leaves ? LEAF_BOX : BOX;
    float up[3], c[3];   /* the view's up and the box's centre, in the world */
    for (int a = 0; a < 3; ++a) { up[a] = m[a * 3 + 1]; c[a] = eye[a] + m[a * 3 + 2] * (box[0] - 2.0f); }
    if (leaves) c[1] = eye[1] + 5.0f;
    const int x0 = over_tile(c[0]) - OVER_GRID / 2, z0 = over_tile(c[2]) - OVER_GRID / 2;
    overhead_near(ROOFS, x0, z0);
    if (leaves) overhead_near(TREES, x0, z0);
    /* A roof with gaps (Expert's girders) covers them too. */
    halves[second].cover = under(ROOFS, eye) ? 0.35f : halves[second].cover - dt;
    sheltered[second] = halves[second].cover > 0;
    if (!SPLIT) sheltered[1] = sheltered[0];
    if (sheltered[second]) return;
    if (!halves[second].set) {
        for (unsigned i = first; i < end; ++i) for (int a = 0; a < 3; ++a) flakes[i][a] = c[a] + box[a] * flake_rand();
        halves[second].set = 1;
    }
    const float fall = (snow ? 1.8f : leaves ? 1.5f : 16.0f) * dt;   /* world units (about a metre) a second */
    const float s = ARCADE_K, row = SPLIT ? s * window.up : s * window.up - (384.0f * s - 240.0f) * 0.5f;
    const float fx = (mirror ? -1 : 1) * window.fx * s, fo = window.fy * s;
    const int W = to_x(320), H = to_y(window.h), Y = to_y(window.y);
    float sway[8] = { 0 };   /* the leaves', by their number */
    if (leaves) {
        float age = halves[second].age + dt;
        if (age > 6.2831853f) age -= 6.2831853f;
        halves[second].age = age;
        for (int i = 0; i < 8; ++i) sway[i] = sinf(age * (1 + (i & 1)) + i * 0.8f);
    }
    rdpq_mode_push();
    if (fill) rdpq_set_mode_fill(RGBA32(255, 255, 255, 255));
    else {
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_set_prim_color(RGBA32(196, 204, 218, 96));
    }
    /* The rectangles as raw commands, some 30 in one of tiny3d's: rdpq_fill_rectangle for each cost a call and a command
     * of its own. Edges in quarters; fill mode's far ones are part of the rectangle, one-cycle mode's are not. */
    uint32_t w[T3D_RDP_SEND_MAX & ~1];
    unsigned n = 0;
    /* Rain: a drop's way past the camera while a picture's shutter is open, in the view's axes, at most 2.5 units. */
    float way[3] = { 0 };
    if (!fill) {
        float past[3], length = 0;
        for (int a = 0; a < 3; ++a) { past[a] = (-16.0f * up[a] - halves[second].speed[a]) * 0.02f; length += past[a] * past[a]; }
        length = sqrtf(length);
        for (int r = 0; r < 3; ++r) way[r] = (m[r] * past[0] + m[3 + r] * past[1] + m[6 + r] * past[2]) * (length > 2.5f ? 2.5f / length : 1.0f);
    }
#define FLAKE_CMD(a, b) do { \
        if (n == sizeof w / sizeof *w) { t3d_rdp_send(w, n); n = 0; } \
        w[n++] = (a); w[n++] = (b); } while (0)
#define FLAKE_RECT(x0, y0, x1, y1) FLAKE_CMD(0xf6000000 | (uint32_t)((x1) - fill) << 14 | (uint32_t)(Y + (y1) - fill) << 2, \
                                             (uint32_t)(x0) << 14 | (uint32_t)(Y + (y0)) << 2)
    for (unsigned i = first; i < end; ++i) {
        if (leaves && i % (FLAKES / LEAF_COLOURS) == 0) {
            static const uint8_t LEAF[LEAF_COLOURS][3] = { { 224, 84, 20 }, { 248, 168, 40 }, { 176, 48, 20 }, { 150, 88, 32 } };
            const uint32_t k = rgb_5551(LEAF[i / (FLAKES / LEAF_COLOURS)], 1);
            FLAKE_CMD(0xe7000000, 0);           /* SYNC_PIPE, SET_FILL_COLOR */
            FLAKE_CMD(0xf7000000, k << 16 | k);
        }
        float *p = flakes[i], v[3];
        for (int a = 0; a < 3; ++a) {
            p[a] -= up[a] * fall;
            const float d = p[a] - c[a];
            if (d > box[a]) p[a] -= 2.0f * box[a];
            else if (d < -box[a]) p[a] += 2.0f * box[a];
        }
        const float q[3] = { p[0] + sway[i & 7], p[1], p[2] + sway[(i + 3) & 7] };
        for (int r = 0; r < 3; ++r)
            v[r] = m[r] * (q[0] - eye[0]) + m[3 + r] * (q[1] - eye[1]) + m[6 + r] * (q[2] - eye[2]);
        if (v[2] < 0.6f) continue;
        const float iz = 1.0f / v[2];
        const int x = (int)(kx * (160.0f + fx * v[0] * iz)), y = (int)(ky * (row - fo * v[1] * iz));
        if (x < 0 || x >= W - 4 || y < 0 || y >= H - 4) continue;
        if (under(ROOFS, p) || (leaves && !under(TREES, p))) continue;
        if (snow) {
            const int d = v[2] < 3.0f ? 3 : v[2] < 10.0f ? 2 : 1;
            FLAKE_RECT(x, y, x + d, y + d);
        } else if (leaves) {   /* flat, then on its edge, as it sways */
            const int d = v[2] < 8.0f ? 4 : v[2] < 16.0f ? 3 : 2, thin = sway[i & 7] > 0.3f;
            FLAKE_RECT(x, y, x + d, y + d - thin);
        } else {   /* its tail where the drop came from; brighter the nearer */
            const float tz = v[2] - way[2];
            if (tz < 0.5f) continue;
            const float hx = kx * (160.0f + fx * v[0] * iz), hy = ky * (row - fo * v[1] * iz);
            float dx = kx * (160.0f + fx * (v[0] - way[0]) / tz) - hx, dy = ky * (row - fo * (v[1] - way[1]) / tz) - hy;
            const float long_ = fabsf(dx) + fabsf(dy), most = 44.0f * ky;
            float k = long_ > most ? most / long_ : 1.0f;
            if (hy + dy * k < 0.0f) k = -hy / dy;   /* the lower half's picture ends there */
            if (long_ * k < 2.0f) { dx = 0; dy = -2; k = 1; }   /* the camera with it: a dot */
            if (n + 10 > sizeof w / sizeof *w) { t3d_rdp_send(w, n); n = 0; }
            const unsigned words = streak_words(w + n + 2, hx + dx * k, Y + hy + dy * k, hx, Y + hy, fmaxf(1.3f, 3.4f * iz) * kx);
            if (!words) continue;
            w[n] = 0xfa000000;   /* SET_PRIM_COLOR: needs no sync */
            w[n + 1] = 0xc8d0dc00 | (uint32_t)(v[2] < 3.0f ? 132 : v[2] < 8.0f ? 108 : 78);
            n += 2 + words;
        }
    }
    /* The splashes: a drop's crown on the road, then its ring, seen from low a dash that widens and fades. */
    if (!fill && f->ground[4] > 0.5f) {
        enum { SPLASHES = 56 };
        static struct { float x, z, age; } splash[SPLASHES];
        for (unsigned i = second ? SPLASHES / 2 : 0; i < (SPLIT && !second ? SPLASHES / 2 : SPLASHES); ++i) {
            splash[i].age += dt * 7.0f;   /* a seventh of a second each */
            if (splash[i].age >= 1.0f) {
                /* Ahead of the camera, wider the farther; none seen twice at one place. */
                const float far = 3.0f + 8.5f * (flake_rand() + 1.0f), side = flake_rand() * (1.5f + 0.8f * far);
                const float ax = m[2], az = m[8], al = sqrtf(ax * ax + az * az);
                if (al < 0.1f) continue;
                splash[i].x = eye[0] + (ax * far + az * side) / al;
                splash[i].z = eye[2] + (az * far - ax * side) / al;
                splash[i].age = 0.3f * (flake_rand() + 1.0f) * 0.5f;   /* not all in step */
            }
            const float *g = f->ground, x = splash[i].x, z = splash[i].z;
            float at_[3];
            const float p[3] = { x, g[1] - ((x - g[0]) * g[3] + (z - g[2]) * g[5]) / g[4], z };
            for (int r = 0; r < 3; ++r) at_[r] = m[r] * (p[0] - eye[0]) + m[3 + r] * (p[1] - eye[1]) + m[6 + r] * (p[2] - eye[2]);
            if (at_[2] < 1.5f || under(ROOFS, p)) continue;
            const float iz = 1.0f / at_[2], age = splash[i].age;
            const int sx = (int)(kx * (160.0f + fx * at_[0] * iz)), sy = (int)(ky * (row - fo * at_[1] * iz));
            const int half = (int)(kx * fo * iz * (0.03f + 0.14f * age)), tall = age < 0.35f ? (int)(ky * fo * iz * 0.1f) + 1 : 1;
            if (sx - half < 0 || sx + half + 1 >= W || sy - tall < 0 || sy >= H - 1) continue;
            FLAKE_CMD(0xfa000000, 0xd6dce800 | (uint32_t)(170.0f * (1.0f - age)));
            FLAKE_RECT(sx - half, sy, sx + half + 1, sy + 1);
            if (tall > 1) FLAKE_RECT(sx, sy - tall, sx + 1, sy);
        }
    }
#undef FLAKE_RECT
#undef FLAKE_CMD
    if (n) t3d_rdp_send(w, n);
    rdpq_mode_pop();
}

/* ---- The frame ------------------------------------------------------------- */
enum { RING = 3 };
static T3DViewport viewport;
/* Per frame slot and chunk: the chunk's matrix, its origin relative to the eye (convert_cells.py stores
 * a chunk's vertices relative to its origin; the view holds only the rotation): the RSP's 16.16 matrices
 * then see small numbers near the camera, where their rounding would show as polygons wobbling. */
static T3DMat4FP *chunk_mats;
static chunk_draws_t *chunks;
static struct chunk_order { float nearest, key; uint32_t chunk; int inside; } *chunk_order;   /* the frame's chunks, nearest first */
static rspq_block_t *frame_blocks[RING];

/* A frame's commands go to memory of their own first (one queue per frame in flight), then to the RSP as one call.
 * libdragon's own queue holds 2 x 512 words: written there, the frame's commands ran no further ahead of the RSP than
 * that, and the CPU stood in rspq_next_buffer for 12 to 17 ms of every race frame while the RSP drew (plan row 70).
 * While a queue is open no block may be recorded, no sound mixed and nothing waited for (libdragon asserts). */
static rspq_queue_t *frame_queue[RING];
static void queue_open(uint32_t slot) {
    if (opt.direct) return;
    if (frame_queue[slot]) rspq_queue_clear(frame_queue[slot]);   /* its frame, RING ago, is drawn: a framebuffer is free */
    else frame_queue[slot] = rspq_queue_create();
    rspq_queue_switch(frame_queue[slot]);
}
/* What the open queue holds so far to the RSP; more: it stays open. (Closed around rspq_queue_run: run while open,
 * libdragon 39d0d60 leaves the wrong rdpq state behind.) */
static void queue_submit(uint32_t slot, int more) {
    if (!opt.direct) {
        rspq_queue_switch(NULL);
        rspq_queue_run(frame_queue[slot]);
    }
    rspq_flush();
    if (more && !opt.direct) rspq_queue_switch(frame_queue[slot]);
}
static uint32_t frame_count;
static unsigned cells_drawn;


/* The actor meshes out of memory, once the RSP and RDP are done with them. */
static void unload_actors(void) {
    window_pal.ramps = NULL;
    if (!act.file) return;
    rspq_wait();
    instances_evict(0, 1);
    free(act.file); free((void *)act.data); free(act.faces);
    free(act.buffers); free(act.instances); free(act.drawn); free(act.last_drawn); free(act.split); act.split = NULL; free(act.opaque); act.opaque = NULL;
    free(act.strips); free(act.lit);
    free_uncached(act.matrices); free(act.lumas);
    if (act.anim_file) fclose(act.anim_file);
    for (uint32_t i = 0; i < act.nanim; ++i) free(act.anim[i].map);
    free(act.anim); free(act.anim_of); free(act.anim_frame);
    memset(&act, 0, sizeof act);
}

void render_actors(const char *actors) {
    unload_actors();
    if (actors) load_actors(actors);
}

static unsigned room_width, room_height, room_buffers;   /* the frame buffers' and the z-buffer's allocated size */
/* render_sharp: the picture stretched without the video hardware's smoothing. Under 320 wide libdragon does not offer it: a
 * 16-bit picture then shows garbage when a line starts before clock 128, as NTSC's does (108). There output_vi sets it, each
 * time libdragon has set a size's mode, the line starting at 128 (in the overscan). */
static int sharp;
static filter_options_t vi_filter(unsigned w) { return sharp && w >= 320 ? FILTERS_DISABLED : FILTERS_RESAMPLE; }
/* render_fit: where on the screen the video hardware puts the picture, and how large; libdragon puts it back with each
 * size's mode. */
static render_fit_t fit;
static void output_vi(void) {
    const int block = sharp && display_get_width() < 320;
    const vi_borders_t was = vi_get_borders();
    vi_borders_t b = { .left = (int16_t)(fit.x - fit.w), .right = (int16_t)(-fit.x - fit.w),
                       .up = (int16_t)(fit.y - fit.h), .down = (int16_t)(-fit.y - fit.h) };
    if (block && b.left < 20) b.left = 20;
    if (!memcmp(&was, &b, sizeof b) && (!block || vi_get_aa_mode() == VI_AA_MODE_NONE)) return;
    vi_write_begin();
    if (block) vi_set_aa_mode(VI_AA_MODE_NONE);
    vi_set_borders(b);
    vi_write_end();
}
void render_fit(const render_fit_t *f) { fit = *f; }

/* The picture's size from the next frame on, stretched over the whole screen by the video hardware (plan row 81).
 * Away from 320x240 only render_begin's frame and what scales itself to display_get_width() draw right. */
static void picture(unsigned w, unsigned h) {
    resolution_t r = RESOLUTION_320x240;
    r.width = (int)w; r.height = (int)h;
    if (h > 240) r.interlaced = INTERLACE_HALF;   /* a field shows 240 lines at most */
    display_change(r, DEPTH_16_BPP, room_buffers, GAMMA_NONE, vi_filter(w));
    /* Here, for render_room too: a viewport left at the arcade's size drew past the end of smaller buffers. */
    t3d_viewport_set_area(&viewport, 0, 0, (int)w, (int)h);
    kx = w / 320.0f; ky = h / 240.0f;
}
void render_sharp(int on) {
    if (sharp == on) return;
    sharp = on;
    if (room_width) picture(display_get_width(), display_get_height());
}
void render_resolution(unsigned w, unsigned h) {
    if (display_get_width() == w && display_get_height() == h) return;
    picture(w, h);
}

void render_begin_2d(void) {
    counts = (render_counts_t){ 0 };
    output_vi();
    const uint64_t w0 = get_ticks();
    surface_t *fb = display_get();
    counts.wait_ticks += get_ticks() - w0;
    rdpq_attach(fb, NULL);
    const uint32_t pslot = frame_count % PASS_SLOTS;
    pass_seen[pslot] = 0;
    struct frame_info *fi = &frame_info[pslot];
    fi->surface = fb; fi->slot = pslot; fi->timed = 0;
}

void render_room(unsigned width, unsigned height) {
    if (width == room_width && height == room_height) return;
    if (room_width) { rspq_wait(); display_close(); }
    room_width = width; room_height = height;
    room_buffers = height > 240 ? 2 : 3;   /* a third of the arcade's 372 KB would starve the courses */
    /* The three frame buffers in a 1 MB bank of RDRAM after the program's own (plan row 75): each bank keeps one row
     * open, and beside .bss, the command queues and the RDP's lists the CPU and the RSP closed the row the RDP was
     * drawing on. (libdragon puts the z-buffer in the last bank.) The room skipped is the heap's again after. */
    enum { BANK = 1 << 20 };
    void *volatile at = malloc(64);   /* volatile: GCC removes a malloc that is only freed */
    const uint32_t gap = BANK - (PhysicalAddr(at) & (BANK - 1));
    free(at);
    void *volatile pad = malloc(gap);
    resolution_t largest = RESOLUTION_320x240;
    largest.width = (int)width; largest.height = (int)height;
    display_init(largest, DEPTH_16_BPP, room_buffers, GAMMA_NONE, FILTERS_RESAMPLE);
    picture(320, 240);
    free(pad);
}

void render_init(const char *actors) {
    tint_set();
    /* The arcade's scenery, cars and sky together need more than 4 MiB. */
    assertf(is_memory_expanded(), "This ROM needs the Expansion Pak (8 MiB of RAM).");
    if (!room_width) render_room(320, 240);
    rdpq_init();
    t3d_init((T3DInitParams){});
#ifdef RENDER_MEMORY
    { heap_stats_t h; sys_get_heap_stats(&h); debugf("RENDER display, rdpq, t3d: heap %d KiB\n", h.used / 1024); }
#endif
    block_cap_check();
    if (actors) load_actors(actors);
#ifdef RENDER_MEMORY
    { heap_stats_t h; sys_get_heap_stats(&h); debugf("RENDER actors: heap %d KiB (faces %lu)\n", h.used / 1024, (unsigned long)act.nface); }
#endif
    viewport = t3d_viewport_create_buffered(RING);   /* the RSP reads a frame's matrices after the next is begun */
    /* tiny3d derives the frustum from projection x view whenever either is
     * set, so neither may be all zeros: seed both. */
    t3d_viewport_set_perspective(&viewport, T3D_DEG_TO_RAD(80.0f), 4.0f / 3.0f, RENDER_NEAR, 800.0f);
    T3DMat4 identity;
    t3d_mat4_identity(&identity);
    t3d_viewport_set_view_matrix(&viewport, &identity);
}

/* ---- Cells: the scenery streamed from the ROM ----------------------------- */
/* A cell's vertices are read and its chunks' blocks recorded when it is first
 * drawn; cells not drawn lately go when the loaded ones pass CELL_BUDGET
 * (their vertices and blocks, as measured on the heap). A cell enters the
 * view a few at a time, so loading one costs a frame a few milliseconds. */
enum { CELL_BUDGET = 1024 * 1024 };
/* last_frame: the frame last drawn in (the RSP and RDP may still read it); wanted: the frame last drawn in or among the
 * cells ahead. */
static struct cell_cache { uint8_t *verts; draw_t *draws; uint32_t *textures, lo, bytes, last_frame, wanted; } cell_cache[256];
static uint32_t cell_bytes, cell_loads;

/* The glazing's corners (MAT_GLAZING; one actor, in one cell) while its cell is loaded: their t coordinates, moved in
 * place. The RSP may be drawing the last frame from them: a pane then shows its new texel a frame early. */
static struct { int16_t *t[256]; unsigned n, at, cell, shift; } glaze;
static void glaze_find(unsigned c, uint32_t i, uint32_t end, uint8_t *verts, uint32_t lo) {
    for (; i < end; ++i) {
        const batch_rec_t b = batch_at(i);
        if (!KIND_IS_SET(b.kind)) continue;
        const uint8_t *set = set_table + 32 * b.material;
        for (unsigned tile = 0; tile < set[0]; ++tile) {
            const mat_rec_t m = mat_at(be16(set + 4 + 4 * tile));
            if (!(m.flags & MAT_GLAZING)) continue;
            if (!glaze.n) { glaze.at = 0; glaze.cell = c; glaze.shift = 5 - m.sy_shift; }   /* s10.5 */
            for (unsigned v = 0; v < b.verts && glaze.n < 256; ++v) {
                uint8_t *pair = verts + (b.vert_off - lo) + (v >> 1) * 32;
                if (pair[16 + 4 * (v & 1) + 3] >> 5 == tile) glaze.t[glaze.n++] = (int16_t *)(pair + 26 + 4 * (v & 1));
            }
        }
    }
}
static void glaze_move(unsigned texels) {
    if (!glaze.n || texels == glaze.at) return;
    const int d = ((int)texels << glaze.shift) - ((int)glaze.at << glaze.shift);
    for (unsigned i = 0; i < glaze.n; ++i) { *glaze.t[i] = (int16_t)(*glaze.t[i] + d); data_cache_hit_writeback(glaze.t[i], 2); }
    glaze.at = texels;
}

static void cell_free(unsigned c) {
    struct cell_cache *cc = &cell_cache[c];
    if (glaze.n && glaze.cell == c) glaze.n = 0;
    const unsigned first = be16(cell_table + 4 * c), count = be16(cell_table + 4 * c + 2);
    for (unsigned k = first; k < first + count; ++k) {
        chunks[k] = (chunk_draws_t){ 0 };
    }
    free(cc->draws); cc->draws = NULL;
    free(cc->textures); cc->textures = NULL;
    free(cc->verts);
    cc->verts = NULL;
    cell_bytes -= cc->bytes;
}

/* Every cell, to be read and recorded again as it is next drawn. */
static void cells_free(void) {
    rspq_wait();
    for (unsigned c = 0; c < 256; ++c) if (cell_cache[c].verts) cell_free(c);
}

/* The cell wanted longest ago that the RDP has finished with (rdp_frames_done) out of memory: 0 if none can go.
 * spare: only one this frame neither draws nor expects ahead. */
static int cell_evict_oldest(uint32_t frame, int spare) {
    int oldest = -1;
    for (unsigned c = 0; c < 256; ++c)
        if (cell_cache[c].verts && frame - cell_cache[c].last_frame > SPLIT && rdp_done_with(cell_cache[c].last_frame) &&
            !(spare && cell_cache[c].wanted == frame) &&
            (oldest < 0 || cell_cache[c].wanted < cell_cache[oldest].wanted))
            oldest = (int)c;
    if (oldest < 0) return 0;
    cell_free((unsigned)oldest);
    return 1;
}

/* The least recently wanted cells out until `need` more bytes fit in CELL_BUDGET. */
static void cells_evict(uint32_t frame, uint32_t need, int spare) {
    while (cell_bytes + need > CELL_BUDGET && cell_evict_oldest(frame, spare)) {}
}

/* Room for `total` bytes in pieces of up to `largest` (heap_fits): the instances idle two frames out first, then the
 * cells drawn longest ago, whichever made the room short (on Expert the cells' share grew until a car found none). */
static int heap_room(uint32_t frame, uint32_t total, uint32_t largest) {
    if (heap_fits(total, largest)) return 1;
    instances_evict_idle(frame, 2);
    if (heap_fits(total, largest)) return 1;
    strips_free_unused();
    while (!heap_fits(total, largest))
        if (!cell_evict_oldest(frame, 0)) return 0;
    return 1;
}

/* A cell's quads as the ROM has them (convert_cells.py, split: four points, four texels, one colour), read into the end
 * of their room, into tiny3d's vertices from its start. */
static void quads_spread(uint8_t *verts, const uint8_t *packed, unsigned quads) {
    const uint32_t *from = (const uint32_t *)packed;
    uint32_t *to = (uint32_t *)verts;
    for (; quads; --quads, from += QUAD_ROM / 4, to += 16) {
        const uint32_t a = from[0], b = from[1], c = from[2], d = from[3], e = from[4], f = from[5];
        const uint32_t s = from[6], t = from[7], u = from[8], v = from[9];
        uint32_t colour = from[10];
        if (weather) scenery_rgb((uint8_t *)&colour);
        to[0] = a; to[1] = b & 0xffff0000u; to[2] = b << 16 | c >> 16; to[3] = c << 16;
        to[4] = to[5] = colour; to[6] = s; to[7] = t;
        to[8] = d; to[9] = e & 0xffff0000u; to[10] = e << 16 | f >> 16; to[11] = f << 16;
        to[12] = to[13] = colour; to[14] = u; to[15] = v;
    }
}

/* Cell c ready to draw in frame `frame`: 0 if it has no chunks or no memory. ahead: a load ahead of its need
 * (prefetch_step), only into spare room: no car's instance and no cell wanted now goes for it. */
static int cell_load_mode(unsigned c, uint32_t frame, int ahead) {
    struct cell_cache *cc = &cell_cache[c];
    const unsigned first = be16(cell_table + 4 * c), count = be16(cell_table + 4 * c + 2);
    if (!count) return 0;
    if (cc->verts) { cc->last_frame = cc->wanted = frame; return 1; }
    const uint8_t *last_chunk = chunk_table + CHUNK_BYTES * (first + count - 1);
    const batch_rec_t b0 = batch_at(be16(chunk_table + CHUNK_BYTES * first));
    const batch_rec_t b1 = batch_at(be16(last_chunk) + be16(last_chunk + 2) - 1);
    const uint32_t lo = b0.vert_off, bytes = b1.vert_off + b1.verts * 16u - lo;
    cells_evict(frame, bytes + bytes / 2, ahead);
    if (ahead) {
        if (cell_bytes + bytes + bytes / 2 > CELL_BUDGET) return 0;
        while (!heap_fits(bytes + bytes / 2, bytes)) if (!cell_evict_oldest(frame, 1)) return 0;
    } else if (!heap_room(frame, bytes + bytes / 2, bytes)) { ++counts.skipped; return 0; }
    heap_stats_t h0, h1;
    sys_get_heap_stats(&h0);
    const uint32_t i0 = be16(chunk_table + CHUNK_BYTES * first), i1 = (uint32_t)be16(last_chunk) + be16(last_chunk + 2);
    const unsigned groups = groups_of(i0, i1), groups_first = zone_out ? groups_of(0, i0) : 0;
    uint8_t *verts = memalign(16, bytes);
    draw_t *draws = memalign(16, (i1 - i0) * sizeof *draws + groups * sizeof(group_t));   /* the batches', then their groups */
    if (!verts || !draws) { free(verts); free(draws); if (!ahead) ++counts.skipped; return 0; }
    cc->last_frame = ahead ? frame - RING : frame;   /* ahead: not drawn yet, so free to go */
    cc->wanted = frame;
    /* The ROM is read while the draws are made: they hold the vertices' addresses, not their values. dma_read
     * leaves the cache alone: the lines out before (16-aligned, x16), nothing reads them until it is done. */
    data_cache_hit_writeback_invalidate(verts, bytes);
    const uint32_t packed = (bytes / 64 * QUAD_ROM + 7) & ~7u;
    dma_read_async(verts + bytes - packed, scene_rom + (lo - scene_first) / 64 * QUAD_ROM, packed);
    group_t *g = (group_t *)(draws + (i1 - i0));
    for (unsigned k = first; k < first + count; ++k) {
        const uint8_t *ch = chunk_table + CHUNK_BYTES * k;
        chunks[k] = (chunk_draws_t){ .draws = draws + (be16(ch) - i0), .count = be16(ch + 2) };
        for (unsigned b = 0; b < chunks[k].count; ++b) {
            draw_make(&chunks[k].draws[b], be16(ch) + b, verts + (batch_at(be16(ch) + b).vert_off - lo), g);
            chunks[k].draws[b].first = (uint16_t)(groups_first + (unsigned)(g - (group_t *)(draws + (i1 - i0))));
            chunks[k].free += chunks[k].draws[b].surface & SURFACE_NO_DEPTH ? 1 : 0;   /* they come first (convert_cells.py) */
            g += chunks[k].draws[b].count;
        }
    }
    const unsigned words = cell_textures(draws, i0, i1, NULL);
    uint32_t *textures = memalign(16, words * 4 + 16);
    if (textures) { cell_textures(draws, i0, i1, textures); data_cache_hit_writeback(textures, words * 4); }
    dma_wait();
    if (!textures) {
        for (unsigned k = first; k < first + count; ++k) chunks[k] = (chunk_draws_t){ 0 };
        free(verts); free(draws);
        if (!ahead) ++counts.skipped;
        return 0;
    }
    quads_spread(verts, verts + bytes - packed, bytes / 64);
    data_cache_hit_writeback(verts, bytes);
    g = (group_t *)(draws + (i1 - i0));
    for (uint32_t i = i0; i < i1; ++i) { draw_boxes(&draws[i - i0], g, batch_at(i).tris); g += draws[i - i0].count; }
    glaze_find(c, i0, i1, verts, lo);
    sys_get_heap_stats(&h1);
    cc->verts = verts; cc->draws = draws; cc->textures = textures; cc->lo = lo;
    cc->bytes = h1.used > h0.used ? (uint32_t)(h1.used - h0.used) : bytes;
    cell_bytes += cc->bytes;
    ++cell_loads;
    if (idle_fn) idle_fn();   /* a ROM read: the sound topped up (render_set_idle) */
    return 1;
}
static int cell_load(unsigned c, uint32_t frame) { return cell_load_mode(c, frame, 0); }

/* Scenery read while render_begin waits: this frame's cells not yet loaded (the first 8 words), then those of the view
 * about a second on (render_frame_t.ahead_cells), one a call. */
static uint32_t waiting_cells[16];
static unsigned ahead_loads;
static uint32_t ahead_again;   /* no room found: not looked for again before this frame (each look counts the heap) */
static void prefetch_plan(const uint32_t *now, const uint32_t *ahead) {
    memset(waiting_cells, 0, sizeof waiting_cells);
    if (now) memcpy(waiting_cells, now, 32);
    if (ahead) memcpy(waiting_cells + 8, ahead, 32);
    for (unsigned w = 0; w < 16; ++w)
        for (uint32_t bits = waiting_cells[w]; bits; bits &= bits - 1)
            cell_cache[(w & 7) * 32 + (unsigned)__builtin_ctz(bits)].wanted = frame_count;
}
static int prefetch_step(void) {
    if ((int32_t)(frame_count - ahead_again) < 0) return 0;
    for (unsigned w = 0; w < 16; ++w)
        while (waiting_cells[w]) {
            const unsigned c = (w & 7) * 32 + (unsigned)__builtin_ctz(waiting_cells[w]);
            waiting_cells[w] &= waiting_cells[w] - 1;
            if (cell_cache[c].verts || !be16(cell_table + 4 * c + 2)) continue;
            if (cell_load_mode(c, frame_count, 1)) { ahead_loads += w >= 8; return 1; }
            ahead_again = frame_count + 15;
        }
    return 0;
}
unsigned render_ahead_loads(void) { return ahead_loads; }

/* The course's scenery and sky out of memory, once the RSP is done with them. */
static void unload_course(void) {
    if (!file) return;
    rspq_wait();
    for (unsigned s = 0; s < RING; ++s) if (frame_blocks[s]) { rspq_block_free(frame_blocks[s]); frame_blocks[s] = NULL; }
    for (unsigned s = 0; s < RING; ++s) if (frame_queue[s]) { rspq_queue_destroy(frame_queue[s]); frame_queue[s] = NULL; }
    for (unsigned c = 0; c < 256; ++c) if (cell_cache[c].verts) cell_free(c);
    free(chunks); chunks = NULL;
    free(chunk_order); chunk_order = NULL;
    free_uncached(chunk_mats); chunk_mats = NULL;
    free(place); free(set_place); free(set_batch); set_place = NULL; free_uncached(static_palettes);
    free(zone_out); zone_out = NULL; zone_now = NULL; zones = zones_end = NULL;
    free(file); file = NULL;
    free(sky.file); sky.file = NULL;
    overhead_free();
}

void render_set_small_textures(int on) { small_tex = on; }

void render_set_weather(int w) {
    if (w == weather) return;
    rspq_wait();
    for (unsigned k = 0; k < POOL_KINDS; ++k) if (pool_block[k]) { rspq_block_free(pool_block[k]); pool_block[k] = NULL; }
    while (extra_count) { any_t *const p = extras[--extra_count]; free_uncached(*p); *p = NULL; }
    weather = w;
    night = w == RENDER_NIGHT;
    tint_set();
    if (act.file) { instances_evict(0, 1); lit_palettes(); }   /* the objects coloured again, at the new light */
}

void render_set_mirror(int on) {
    if (on == mirror) return;
    rspq_wait();
    mirror = on;
    if (act.file) instances_evict(0, 1);   /* their blocks hold what is culled */
}

void render_course(const char *scene, const char *sky_name) {
    unload_course();
    if (!scene) return;   /* only unloaded: its memory for the screens without 3D */
#ifdef RENDER_MEMORY
    { heap_stats_t h; sys_get_heap_stats(&h); debugf("RENDER before course: heap %d KiB\n", h.used / 1024); }
#endif
    load_scene(scene);
    load_sky(sky_name);
    overhead_load(scene);
#ifdef RENDER_MEMORY
    { heap_stats_t h; sys_get_heap_stats(&h); debugf("RENDER scene and sky files: heap %d KiB\n", h.used / 1024); }
#endif

    /* Colours. Each textured batch gets a palette in one compact buffer; solid
     * batches carry their colours in their vertices. */
    place = malloc(nbatch * sizeof *place);
    uint32_t npal = 0;
    for (uint32_t i = 0; i < nbatch; ++i) {
        const batch_rec_t b = batch_at(i);
        if (KIND_IS_SET(b.kind)) { place[i] = 0; continue; }
        const int textured = (mat_at(b.material).flags & MAT_TEXTURED) != 0;
        /* A batch split from the one before (same material, same light: convert_cells.py splits by vertex
         * count) shares its palette: no new palette for the RDP to select. */
        if (textured && i > 0 && batch_at(i - 1).material == b.material &&
            batch_at(i - 1).luma == b.luma && batch_at(i - 1).kind == b.kind)
            place[i] = place[i - 1];
        else place[i] = textured ? npal++ : 0;
    }
    set_place = malloc(nset * sizeof *set_place + 1);
    set_batch = malloc((nset + 1) * sizeof *set_batch);
    memset(set_batch, 0xff, (nset + 1) * sizeof *set_batch);   /* none */
    for (uint32_t s2 = 0; s2 < nset; ++s2) { set_place[s2] = (uint16_t)npal; npal += set_table[32 * s2]; }
    static_palettes = malloc_uncached_aligned(16, npal * 32 + 1);
    for (uint32_t i = 0; i < nbatch; ++i) {
        const batch_rec_t b = batch_at(i);
        if (i % 64 == 0) render_idle();
        if (KIND_IS_SET(b.kind)) continue;
        const mat_rec_t m = mat_at(b.material);
        if (m.flags & MAT_TEXTURED) scenery_palette(&m, b.luma, static_palettes + place[i] * 16);
#ifdef RENDER_DEBUG_MAT   /* a material's batches magenta (finding a course's surfaces in screenshots) */
        if ((m.flags & MAT_TEXTURED) && (b.material & 0x3fff) == RENDER_DEBUG_MAT)
            for (unsigned k = 0; k < 16; ++k) static_palettes[place[i] * 16 + k] = 0xf83f;
#endif
    }
    /* The texture sets' palettes: each material's at its top light (its faces' vertices carry theirs
     * relative to it, convert_cells.py). */
    for (uint32_t s2 = 0; s2 < nset; ++s2) {
        const uint8_t *p = set_table + 32 * s2;
        if (s2 % 32 == 0) render_idle();
        for (unsigned i = 0; i < p[0]; ++i) {
            const mat_rec_t m = mat_at(be16(p + 4 + 4 * i));
            scenery_palette(&m, p[4 + 4 * i + 2], static_palettes + (set_place[s2] + i) * 16);
        }
    }
    if (weather == RENDER_SNOW)   /* white needs whiter texels: the vertex colours can only darken them */
        for (uint32_t i = 0; i < npal * 16; ++i) {
            uint8_t c[3];
            rgb_of_5551(static_palettes[i], c);
            snow_rgb(c);
            static_palettes[i] = rgb_5551(c, static_palettes[i]);
        }
    if (small_tex) halve_textures(nmat);
    chunks = calloc(nchunk, sizeof *chunks);
    chunk_order = malloc((nchunk ? nchunk : 1) * sizeof *chunk_order);
    chunk_mats = malloc_uncached(RING * (nchunk ? nchunk : 1) * sizeof(T3DMat4FP));
#ifdef RENDER_MEMORY
    { heap_stats_t h; sys_get_heap_stats(&h); debugf("RENDER before blocks: heap %d KiB (scene file, buffers)\n", h.used / 1024);
      count_mode = count_tlut = count_tex = count_tile = 0; }
#endif
    /* The cells' blocks: when each is first drawn (cell_load). */
#ifdef RENDER_MEMORY
    debugf("RENDER blocks: %u mode changes, %u palette loads, %u texture loads, %u tile changes\n", count_mode,
           count_tlut, count_tex, count_tile);
#endif
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("RENDER course %s: materials=%lu batches=%lu chunks=%lu; heap %d KiB used of %d KiB\n", scene,
           (unsigned long)nmat, (unsigned long)nbatch, (unsigned long)nchunk, heap.used / 1024, heap.total / 1024);
}

#ifdef RENDER_RDPLOG
/* Analysis builds: the next frame's RDP commands disassembled to the log
 * (tools/scene/rdp_cost.py reads it). */
static int log_state;   /* 1: log the next frame, 2: logging */
void render_log_next_frame(void) { if (!log_state) log_state = 1; }
#endif

/* Chunk k's matrix for this frame: its vertices' units, moved to its origin relative to the eye. */
static void chunk_matrix(T3DMat4FP *out, unsigned k, const float eye[3]) {
    const uint8_t *o = origin_table + 12 * k;
    T3DMat4 m;
    memset(&m, 0, sizeof m);
    m.m[0][0] = m.m[1][1] = m.m[2][2] = inv_scale;
    for (int a = 0; a < 3; ++a) m.m[3][a] = (float)(int32_t)be32(o + 4 * a) * inv_scale - eye[a];
    m.m[3][3] = 1.0f;
    t3d_mat4_to_fixed(out, &m);
}

/* The RDP's commands go to its next buffer from here on. What is written after a SYNC_FULL reaches the RDP only when
 * the buffer changes (libdragon's workaround for a hardware bug), and the scenery and the objects change none until
 * 64 KiB are full: the RDP would stand still until then. (libdragon's RSPQ_CMD_RDP_SET_BUFFER without a buffer, as
 * __rdpq_block_reserve writes it.) */
static void next_rdp_buffer(void) { rspq_write(0, 0x9, 0, 0, 0); }

/* RDP interrupt: a frame or a frame's first half is drawn. Count it, time its end. */
static void half_drawn(void *arg) {
    const struct frame_info *fi = arg;
    if (fi->timed) pass_reached((void *)(uintptr_t)((fi->slot << 8) | (PASS_MARKS - 1)));
    ++rdp_frames_done;
}
/* The whole frame: show it too. */
static void frame_drawn(void *arg) {
    display_show(((struct frame_info *)arg)->surface);
    half_drawn(arg);
}

/* Whether a box (a group's) lies beside the picture: its corner farthest in, for the view's left and right edges (planes:
 * beside; the corner's places in the box, by the plane's signs), is still outside. */
typedef struct { float n[3], d; uint8_t at[3]; } edge_t;
static void edges_set(edge_t e[2], const float m[12], const float eye[3], unsigned chunk) {
    const uint8_t *o = origin_table + 12 * chunk;
    const float beside = 264.0f / window.fx;   /* chunk_visible's */
    for (int k = 0; k < 2; ++k) {
        e[k].d = 0;
        for (int a = 0; a < 3; ++a) {
            const float n = beside * m[3 * a + 2] + (k ? -m[3 * a] : m[3 * a]);
            e[k].d += n * ((float)(int32_t)be32(o + 4 * a) * inv_scale - eye[a]);
            e[k].n[a] = n * inv_scale;
            e[k].at[a] = (uint8_t)(n > 0 ? a + 3 : a);
        }
    }
}
static inline int beside_picture(const edge_t e[2], const int16_t box[6]) {
    for (int k = 0; k < 2; ++k)
        if (e[k].n[0] * box[e[k].at[0]] + e[k].n[1] * box[e[k].at[1]] + e[k].n[2] * box[e[k].at[2]] + e[k].d < 0) return 1;
    return 0;
}

/* The frame's chunks: their batches without the depth buffer (farthest chunk first), or the others (nearest first).
 * in_zone: zone_out holds what this view leaves out; early: and zone_early what it draws without depth. */
static void draw_chunks(uint32_t slot, unsigned ordered, int free_part, int in_zone, int early, unsigned small_scenery, unsigned small_objects,
                        const float m[12], const float eye[3]) {
    t3d_state_set_small_triangles(small_scenery);
    draw_state_t st = DRAW_STATE_INIT;
    const uint32_t *loaded = NULL;   /* the textures in TMEM */
    unsigned drawn = 0;
    for (unsigned i = 0; i < ordered; ++i) {
        const struct chunk_order *c = &chunk_order[free_part ? ordered - 1 - i : i];
        const chunk_draws_t *ch = &chunks[c->chunk];
        const unsigned step = step_at(c->nearest), size = texture_step(step);
        const int all = c->inside || SPLIT || opt.whole_chunks;   /* two drivers wait for the CPU, not for the RSP */
        edge_t edges[2];
        if (!all) edges_set(edges, m, eye, c->chunk);
        int pushed = 0;
        for (const draw_t *d = ch->draws + (free_part ? 0 : ch->free), *end = ch->draws + (free_part && !early ? ch->free : ch->count); d < end; ++d) {
            if (!(d->steps >> step & 1)) continue;
            const int now_free = free_part && d >= ch->draws + ch->free;   /* only its quads that need no depth from here */
            const unsigned surface = d->surface | (now_free ? SURFACE_NO_DEPTH : 0u);
            int open = 0;
            unsigned from = 0, n = 0;   /* the quads of the next vertex load */
#define LOAD() do { if (n) { t3d_vert_load((const T3DVertPacked *)(d->verts + from * 64), 0, n * 4); \
                             t3d_quad_draw_unindexed(0, n); drawn += n; n = 0; } } while (0)
            for (unsigned k = 0; k < d->count; ++k) {
                const group_t *g = &d->groups[k];
                unsigned at = g->at[step];
                if (in_zone) at &= ~(unsigned)zone_out[d->first + k];
                if (now_free) at &= zone_early[d->first + k];
                else if (early && !free_part) at &= ~(unsigned)zone_early[d->first + k];
                if (!at || (!all && beside_picture(edges, g->box))) continue;
                if (!open) {
                    open = 1;
                    if (!pushed) { pushed = 1; t3d_matrix_push(&chunk_mats[slot * nchunk + c->chunk]); }
                    const int cull = d->one_sided ? SCENERY_CULL : 0;
                    if (cull != extra_drawflags) {   /* the draw flags again with the mode */
                        extra_drawflags = cull;
                        if (st.mode == 3) t3d_state_set_alpha_to_tile(false);
                        st.mode = -1;
                    }
                    if (st.mode != d->mode || st.surface != surface) {
                        setup_t setup;
                        setup_new(&setup);
                        use_mode(&st, &setup, d->mode, surface);
                        setup_send(&setup);
                    }
                    if (d->mode && loaded != d->textures[size]) {
                        loaded = d->textures[size];
                        t3d_rdp_send_list(loaded, d->words[size]);
                    }
                }
                for (unsigned q = k * GROUP; at; ) {   /* its runs of quads, joined to the last load's if they go on from it */
                    const unsigned skip = (unsigned)__builtin_ctz(at), run = (unsigned)__builtin_ctz(~(at >> skip));
                    q += skip;
                    if (n && (from + n != q || n + run > LOAD_QUADS)) LOAD();
                    if (!n) from = q;
                    n += run; q += run;
                    at >>= skip + run;
                }
            }
            LOAD();
#undef LOAD
            if (open) t3d_tri_sync();
        }
        if (pushed) t3d_matrix_pop(1);
    }
    counts.static_tris += 2 * drawn;
    block_end_fog(&st);
    if (st.mode == 3) t3d_state_set_alpha_to_tile(false);   /* the cars' vertices' alpha is not a tile */
    extra_drawflags = 0;
    t3d_state_set_drawflags((opt.no_zbuf ? 0 : T3D_FLAG_DEPTH) | T3D_FLAG_SHADED);   /* what is drawn next counts on them */
    t3d_state_set_small_triangles(small_objects);
}

/* The race's light, in autumn the low sun's in place of the day's (a race names its own light always, for its tunnels). */
static const float *race_light(const float *light) {
    if (!light) light = RACE_LIGHT;
    if (weather != RENDER_AUTUMN) return light;
    for (int a = 0; a < 3; ++a) if (fabsf(light[a] - RACE_LIGHT[a]) > 0.02f) return light;
    return AUTUMN_LIGHT;
}

void render_begin(const render_frame_t *f) {
#ifdef RENDER_RDPLOG
    if (log_state == 1) { rspq_wait(); rdpq_debug_start(); debugf("RDPLOG BEGIN\n"); rdpq_debug_log(true); log_state = 2; }
#endif
    const float *m = f->view;
    T3DMat4 proj, view;
    center[1] = f->centre_y;
    window_set(f);
    t3d_viewport_set_area(&viewport, 0, to_y(window.y), to_x(320), to_y(window.y + window.h) - to_y(window.y));
    arcade_view(&view, m);
    view.m[3][0] = view.m[3][1] = view.m[3][2] = 0.0f;   /* the eye at the origin: positions go eye-relative */
    arcade_projection(&proj, f->focus, opt_near, opt_far, f->fit);
    t3d_viewport_set_view_matrix(&viewport, &view);
    t3d_viewport_set_projection_matrix(&viewport, &proj);
    /* Eye position: -R^T t (column-major 3x4). */
    float eye[3];
    for (int c = 0; c < 3; ++c) eye[c] = -(m[c * 3 + 0] * m[9] + m[c * 3 + 1] * m[10] + m[c * 3 + 2] * m[11]);

    if (f->cells && all_depth != (f->all_depth || opt.all_depth)) { all_depth = !all_depth; cells_free(); }
    if (f->half != 2) counts = (render_counts_t){ 0 };
    const uint64_t p0 = get_ticks(), p0_wait = counts.wait_ticks;   /* the second half's counts add to the first's */
    const uint16_t reflection[2] = { f->reflection_s, f->reflection_t };
    if (f->cells && !f->frustum_cells && !opt.no_scenery) prefetch_plan(SPLIT ? NULL : f->cells, f->ahead_cells);   /* a half reads what shows alone (below) */
    else prefetch_plan(NULL, NULL);
    parts_test = f->fit == 0;
    if (!opt.no_objects) prepare_objects(f, f->objects, f->object_count, m, eye, frame_count, race_light(f->light), f->lights, reflection);
    const uint64_t s0 = get_ticks(), prepared = s0 - p0 - (counts.wait_ticks - p0_wait);
    /* The scenery to draw, read from the ROM and recorded where it is not in memory. */
    const uint32_t slot = frame_count % RING;
    cells_drawn = 0;
    unsigned ordered = 0;
    for (int w = 0; w < 8 && f->cells && !opt.no_scenery; ++w) {
        const uint32_t bits = f->cells[w];
        for (int bit = 0; bit < 32; ++bit) {
            const int c = w * 32 + bit;
            if (!(bits >> bit & 1)) continue;
            const unsigned first_chunk = be16(cell_table + 4 * c), chunk_count = be16(cell_table + 4 * c + 2);
            const float cell_far = f->far_cells && !(f->far_cells[w] >> bit & 1) ? RENDER_FREE_FAR : INFINITY;
            if (f->frustum_cells || SPLIT) {   /* read from the ROM only what this view shows */
                unsigned k = first_chunk;
                float near;
                int in;
                while (k < first_chunk + chunk_count &&
                       (!chunk_visible(chunk_table + CHUNK_BYTES * k, m, &near, &in) || near > cell_far)) ++k;
                if (k == first_chunk + chunk_count) continue;
            }
            if (!cell_load((unsigned)c, frame_count)) continue;
            ++cells_drawn;
            for (unsigned k = first_chunk; k < first_chunk + chunk_count; ++k) {
                const uint8_t *ch = chunk_table + CHUNK_BYTES * k;
                float nearest;
                int inside;
                if (!chunk_visible(ch, m, &nearest, &inside) || nearest > cell_far) continue;
                chunk_matrix(&chunk_mats[slot * nchunk + k], k, eye);
                float d[3];   /* the eye to its middle, less what draw_order.c found: by its nearest corner the order is wrong more often */
                for (int a = 0; a < 3; ++a) d[a] = (bef(ch + 4 + 4 * a) + bef(ch + 16 + 4 * a)) * 0.5f - eye[a];
                const float key = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - bef(ch + 28);
                unsigned at = ordered++;
                for (; at && chunk_order[at - 1].key > key; --at) chunk_order[at] = chunk_order[at - 1];
                chunk_order[at] = (struct chunk_order){ nearest, key, k, inside };
                ++counts.chunks;
#ifdef RENDER_STATS
                for (unsigned i = be16(ch); i < be16(ch) + be16(ch + 2); ++i) {
                    const batch_rec_t b = batch_at(i);
                    if (b.kind == KIND_STATIC) { ++render_stat_batches; render_stat_tris += b.tris; }
                }
#endif
            }
        }
    }
    if (f->half != 2) glaze_move(f->glazing & 63);
    if (f->pool_count) pools_init();
    prefetch_step();   /* one in every frame, waits or none: spread out, not two or three in the frame that needs them */
    output_vi();
    const uint64_t w0 = get_ticks(), picked = w0 - s0, w0_wait = counts.wait_ticks;
    static surface_t *fb;   /* the second half goes on in the first's */
    if (f->half == 2) wait_rdp_frame(frame_count - RING);
    else if (wait_fn) while (!(fb = display_try_get())) wait_step();
    else fb = display_get();
    counts.wait_ticks += get_ticks() - w0;
    queue_open(slot);
    if (f->half != 2) rdpq_attach(fb, display_get_zbuf());
    t3d_frame_start();
    /* tiny3d starts frames with the RDP's antialiasing, which reads the frame
     * buffer back at every pixel for coverage the VI here never uses
     * (FILTERS_RESAMPLE): off. Alpha compare is on throughout: palettes are
     * opaque but for cutouts' index 15, shade alpha is opaque, so it only
     * cuts cutouts (with alpha dithering off: it would compare against a
     * dither pattern), and no texture change has to change the mode. */
    rdpq_mode_begin();
    rdpq_mode_antialias(AA_NONE);
    rdpq_mode_filter(opt.point_filter ? FILTER_POINT : FILTER_BILINEAR);   /* setup_mode's, like the rest */
    rdpq_mode_zbuf(!opt.no_zbuf, !opt.no_zbuf);
    rdpq_mode_alphacompare(1);
    rdpq_mode_dithering(DITHER_SQUARE_NONE);   /* dithered alpha would stipple alpha compare */
    rdpq_mode_end();
    t3d_viewport_set_w_normalize(&viewport, opt_near, opt_far);   /* as the projection: the toggles change both */
    viewport.guardBandScale = opt.guard_band ? opt.guard_band : 2;
    t3d_viewport_attach(&viewport);
    if (opt.half_screen == 2) rdpq_set_scissor(0, 0, 1, 1);
    else if (opt.half_screen) rdpq_set_scissor(0, 0, to_x(160), to_y(240));
    if (foggy()) {   /* none outside the courses: the range 0, every vertex its own colour */
        const int on = f->cells && f->fit == 0 && !opt.rain_fog;
        rdpq_set_fog_color(opt.fog_to > 0 ? flat_sky() : RGBA32(SKY_HORIZON[RENDER_RAIN][0], SKY_HORIZON[RENDER_RAIN][1], SKY_HORIZON[RENDER_RAIN][2], 255));
        t3d_fog_set_range(!on ? 0 : opt.fog_to > 0 ? -opt.fog_from : -RENDER_FOG_NEAR,
                          !on ? 0 : opt.fog_to > 0 ? -opt.fog_to : -RENDER_FOG_FAR);   /* tiny3d looks along -z, this view along z */
        t3d_fog_set_enabled(true);
    }
    /* Pass timing: the slot's last frame is finished (render_begin waited for it below, a frame ago). */
    const uint32_t pslot = frame_count % PASS_SLOTS;
    if (pass_seen[pslot] == (1u << PASS_MARKS) - 1) {
        for (int i = 0; i < PASS_MARKS - 1; ++i) pass_sum[i] += pass_t[pslot][i + 1] - pass_t[pslot][i];
        ++pass_frames;
    }
    pass_seen[pslot] = 0;
    struct frame_info *fi = &frame_info[pslot];
    fi->surface = fb; fi->slot = pslot; fi->timed = opt.pass_timing;
#ifdef RENDER_RDPLOG
#define PASS_LOG(i) do { if (log_state == 2) rdpq_debug_log_msg("PASS " #i); } while (0)
#else
#define PASS_LOG(i) do { } while (0)
#endif
#define PASS_MARK(i) do { PASS_LOG(i); if (fi->timed) { \
        rdpq_sync_full(pass_reached, (void *)(uintptr_t)((pslot << 8) | (i))); next_rdp_buffer(); } } while (0)
    PASS_MARK(0);
    if (!opt.no_zbuf && f->half != 2) {   /* both halves' at once */
        if (SPLIT) rdpq_set_scissor(0, 0, to_x(320), to_y(240));
        t3d_screen_clear_depth();
        if (SPLIT) rdpq_set_scissor(0, 0, to_x(320), to_y(window.h));
    }
    /* The background's copy mode and the fill: t3d_frame_start's mode (perspective, depth) restored after them,
     * not rdpq_set_mode_standard, which drops it (the select's cars were drawn affine). */
    if (f->background) {
        rdpq_mode_push();
        f->background(f->background_arg);
        rdpq_mode_pop();
    } else if (opt.no_sky) {
        rdpq_mode_push();
        rdpq_set_mode_fill(opt.fog_to > 0 ? flat_sky() : RGBA32(0, 0, 0, 255));
        fill_rect(0, 0, 320, window.h);
        rdpq_mode_pop();
    } else {
        int shift = 0;
        if (SPLIT) {   /* the horizon straight ahead, whole and in the half */
            const float up = m[4], slope = fabsf(up) > 0.3f ? m[5] / up : 0.0f;   /* the world's up in the view: y, z */
            const float row = centre_row(f->centre_y) + ARCADE_K * f->focus * slope;
            shift = (int)lrintf(row * (1.0f - SPLIT_Y) + SPLIT_CROP);
        }
        draw_sky(f->sky_heading5, f->sky_scroll, shift, f->all_depth || opt.whole_ground);
    }
    PASS_MARK(1);
    next_rdp_buffer();   /* the last frame's SYNC_FULL: the RDP starts on this one here */
    uint64_t seg = get_ticks(), seg_wait = counts.wait_ticks;
    counts.cpu_ticks[0] += seg - w0 - (counts.wait_ticks - w0_wait);
    /* The CPU's time in a part of the frame, without its waits. */
#define SEGMENT(i) do { const uint64_t n_ = get_ticks(); counts.cpu_ticks[i] += n_ - seg - (counts.wait_ticks - seg_wait); \
                        seg = n_; seg_wait = counts.wait_ticks; } while (0)
    static uint8_t ambient[4] = { 0xff, 0xff, 0xff, 0xff };
    t3d_light_set_ambient(ambient);
    t3d_light_set_count(0);
    /* Half the scenery's triangles cover four pixels or fewer, a third at most one: 0.1% of the picture, but each takes the
     * RSP's whole setup and the RDP's. tiny3d (our patch) drops those under a pixel by the area it works out first. A
     * car far away is all such triangles: the objects lose only those of less than a quarter of a pixel. */
    const unsigned small_scenery = opt.small_tri ? opt.small_tri - 1u : 5, small_objects = small_scenery < 3 ? small_scenery : 3;
    /* Plan row 117: first the scenery that hides nothing drawn after it (draw_order.c), farthest first and without the
     * depth buffer, which took 11.5 ms of the race's 28.6 on the RDP. */
    const int in_zone = !all_depth && !SPLIT && !opt.no_zones && f->fit == 0 && zone_find(m, eye);
    const int early = in_zone && !f->pool_count;   /* the pools again: laid over what is there, tested where it has depth */
    draw_chunks(slot, ordered, 1, in_zone, early, small_scenery, small_objects, m, eye);
    const int objects = !opt.no_objects && !opt.no_submit;
    if (objects && !f->pool_count && !opt.objects_last) submit_objects(frame_count, 1);   /* not at night: its light pools are
                                                                * laid over the ground without a depth test */
    /* The rest of the scenery, nearest first: the z-buffer then rejects the hidden pixels of what is behind before they
     * are textured and written. */
    draw_chunks(slot, ordered, 0, in_zone, early, small_scenery, small_objects, m, eye);
    PASS_MARK(2);
    queue_submit(slot, 1);   /* the RSP starts on it while the rest is written */
    SEGMENT(1);
    counts.cpu_ticks[1] += picked;
    /* The objects: per object a matrix and its recorded block, run directly
     * (blocks called from a block being recorded cost rdpq a new buffer each). */
    if (f->pool_count && !opt.no_scenery) submit_pools(f, m, eye, frame_count % POOL_RING);
    if (objects) {
        submit_objects(frame_count, 0);
        counts.objects += f->object_count;
        if (f->pool_count) submit_lamps(f, m, eye, frame_count % POOL_RING);
    }
    if (foggy()) t3d_fog_set_enabled(false);
    if (weather == RENDER_RAIN && opt.rain_fog == 1 && f->cells && f->fit == 0 && !opt.no_scenery) submit_fog(m, eye, frame_count);
    if (f->spray_count && f->fit == 0) submit_spray(f, m, eye, frame_count % POOL_RING);
    if (f->tornado && f->fit == 0) submit_tornado(f->tornado, m, eye, frame_count % POOL_RING);
    if (over.file && f->cells && f->fit == 0 && !opt.no_fall && fall_state != RENDER_FALL_OFF) draw_precipitation(f, m, eye);
    PASS_MARK(3);
    SEGMENT(2);
    counts.cpu_ticks[2] += prepared;
    queue_submit(slot, 0);
    /* The 2D overlay goes into a block of its own, run once and freed when the slot comes round again: recording
     * never waits for the RSP. */
    if (frame_blocks[slot]) {
        const uint64_t w1 = get_ticks();
        wait_rdp_frame(frame_count - RING);
        counts.wait_ticks += get_ticks() - w1;
        rspq_block_free(frame_blocks[slot]);
        frame_blocks[slot] = NULL;
    }
    rspq_block_begin();
#ifdef RENDER_STATS
    const uint64_t s1 = get_ticks();
#endif
    if (f->overlay) f->overlay(f->overlay_arg);
#ifdef RENDER_STATS
    render_stat_overlay += get_ticks() - s1;
#endif
    frame_blocks[slot] = rspq_block_end();
    rspq_block_run(frame_blocks[slot]);
    PASS_MARK(4);
    SEGMENT(3);
#undef SEGMENT
#undef PASS_MARK
    if (f->half == 1) {   /* a half is a frame to all that is kept a frame long (the rings, rdp_frames_done) */
        rdpq_sync_full(half_drawn, fi);
        rspq_flush();
        ++frame_count;
    } else if (f->half) rdpq_set_scissor(0, 0, to_x(320), to_y(240));   /* what the caller draws over both */
}

unsigned render_pass_times(float ms[RENDER_PASSES]) {
    const unsigned n = pass_frames;
    for (int i = 0; i < RENDER_PASSES; ++i) {
        ms[i] = n ? TIMER_MICROS(pass_sum[i]) / 1000.0f / n : 0.0f;
        pass_sum[i] = 0;
    }
    pass_frames = 0;
    return n;
}

void render_end(void) {
    rdpq_detach_cb(frame_drawn, &frame_info[frame_count % PASS_SLOTS]);
    ++frame_count;
#ifdef RENDER_RDPLOG
    if (log_state == 2) { rspq_wait(); rdpq_debug_log(false); rdpq_debug_stop(); debugf("RDPLOG END\n"); log_state = 3; }
#endif
}

void render_trim(int all) {
    if (!file) return;
    rspq_wait();
    for (unsigned c = 0; c < 256; ++c)
        if (cell_cache[c].verts && (all || frame_count - cell_cache[c].last_frame > 1u + SPLIT)) cell_free(c);
    if (act.file) instances_evict_idle(frame_count, all ? 0 : 2);
}

unsigned render_cells_drawn(void) { return cells_drawn; }
unsigned render_cell_loads(void) { return cell_loads; }
void render_counts(render_counts_t *c) { *c = counts; }

void render_set_options(const render_options_t *o) {
    /* The z-buffer and the filter are in the recorded blocks: those go, to be
     * recorded again as they are next drawn. */
    const int rerecord = o->no_zbuf != opt.no_zbuf || o->point_filter != opt.point_filter ||
                         o->no_textures != opt.no_textures || o->one_texture != opt.one_texture || o->cull != opt.cull ||
                         o->cull_scenery != opt.cull_scenery || o->tri_list != opt.tri_list ||
                         o->cpu_light != opt.cpu_light || (o->fog_to > 0) != (opt.fog_to > 0);
    if (o->one_texture != opt.one_texture) one_loaded = 0;
    opt = *o;
    opt_near = o->near > 0 ? o->near : RENDER_NEAR;
    opt_far = o->far > 0 ? o->far : 800.0f;
    if (!rerecord) return;
    cells_free();
    instances_evict(0, 1);
}
unsigned render_cells_resident(uint32_t *bytes) {
    unsigned n = 0;
    for (unsigned c = 0; c < 256; ++c) n += cell_cache[c].verts != NULL;
    if (bytes) *bytes = cell_bytes;
    return n;
}
