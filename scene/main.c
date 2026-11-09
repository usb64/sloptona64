/* sloptona64 scene viewer: the Beginner course's scenery, converted from your
 * ROM set (tools/scene/convert_cells.py), drawn with tiny3d along the arcade's
 * intro camera path (tools/scene/camera_path.py). The renderer's first step.
 *
 * Colours are the arcade's: each material carries its colour ramps (64 light
 * levels per channel, from the colour translation tables) and, if textured,
 * the luminance of each of its 16 texel values; a palette for any light level
 * is computed here, as the arcade's rasterizer computes each texel's colour.
 * Faces with a specular term get their light from the current view every
 * frame (include/lighting.h upstream). Only the cells in the arcade's draw
 * bitmap for the frame are drawn. Behind them, the sky panorama
 * (tools/scene/convert_sky.py) at the arcade's scroll for the frame. */
#include <libdragon.h>
#include <t3d/t3d.h>
#include <string.h>

typedef struct { uint16_t w, h, flags; uint32_t ramps, texels; } mat_rec_t;
typedef struct {
    uint8_t kind, luma; uint16_t material, verts, tris; uint32_t vert_off, tri_off;
    float n[3]; uint8_t diffuse, ambient, control, scale; float centre[3];
} batch_rec_t;

enum { MAT_TEXTURED = 1, MAT_CUTOUT = 2, MAT_WRAP_S = 4, MAT_WRAP_T = 8, MAT_MIRROR_S = 16, MAT_MIRROR_T = 32 };
enum { KIND_STATIC = 0, KIND_SPECULAR = 1 };

static const float RACE_LIGHT[3] = { -0.45f, -0.89f, -0.45f };

static uint8_t *file;
static const uint8_t *blob;
static uint32_t nmat, nbatch;
static float inv_scale, focus[2], center[2];
static const uint8_t *mat_table, *batch_table, *cell_table;

static uint8_t *path;
static uint32_t path_frames, path_first;
static const uint8_t *path_frame(uint32_t i) { return path + 12 + i * 88; }

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static float bef(const uint8_t *p) { uint32_t v = be32(p); float f; memcpy(&f, &v, 4); return f; }

static mat_rec_t mat_at(uint32_t i) {
    const uint8_t *p = mat_table + i * 16;
    return (mat_rec_t){ be16(p), be16(p + 2), be16(p + 4), be32(p + 8), be32(p + 12) };
}
static batch_rec_t batch_at(uint32_t i) {
    const uint8_t *p = batch_table + i * 44;
    return (batch_rec_t){ p[0], p[1], be16(p + 2), be16(p + 4), be16(p + 6), be32(p + 8), be32(p + 12),
                          { bef(p + 16), bef(p + 20), bef(p + 24) }, p[28], p[29], p[30], p[31],
                          { bef(p + 32), bef(p + 36), bef(p + 40) } };
}

static void load_scene(const char *name) {
    int size;
    file = asset_load(name, &size);
    assertf(file && !memcmp(file, "SCN4", 4), "%s: not a scene file", name);
    nmat = be32(file + 4); nbatch = be32(file + 8); inv_scale = bef(file + 16);
    const uint8_t *cam = file + 20;
    focus[0] = bef(cam + 48); focus[1] = bef(cam + 52); center[0] = bef(cam + 56); center[1] = bef(cam + 60);
    mat_table = file + 84;
    batch_table = mat_table + nmat * 16;
    cell_table = batch_table + nbatch * 44;
    uint32_t table = 84 + nmat * 16 + nbatch * 44 + 256 * 4;
    table += (16 - table % 16) % 16;
    blob = file + table;
    assertf(((uintptr_t)blob & 7) == 0, "scene data misaligned");
    data_cache_hit_writeback(file, size);
}

/* ---- Colours: the arcade's rasterizer arithmetic ------------------------- */
static uint16_t rgba5551(uint8_t r, uint8_t g, uint8_t b, int opaque) {
    return (uint16_t)((r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | (opaque ? 1 : 0));
}

/* The 16 colours of a textured material at light level `luma`. */
static void palette(const mat_rec_t *m, unsigned luma, uint16_t out[16]) {
    const uint8_t *ramps = blob + m->ramps, *lumas = ramps + 192;
    for (unsigned n = 0; n < 16; ++n) {
        unsigned l = (unsigned)lumas[n] * luma / 256;
        if (l > 63) l = 63;
        out[n] = rgba5551(ramps[l], ramps[64 + l], ramps[128 + l], !((m->flags & MAT_CUTOUT) && n == 15));
    }
}

/* An untextured material's colour at light level `luma` (luma / 4). */
static uint32_t solid_rgba(const mat_rec_t *m, unsigned luma) {
    const uint8_t *ramps = blob + m->ramps;
    const unsigned l = luma >> 2;
    return (uint32_t)ramps[l] << 24 | (uint32_t)ramps[64 + l] << 16 | (uint32_t)ramps[128 + l] << 8 | 0xff;
}

/* Face light with the specular term, for this view: lighting.h. The face is
 * lit when n.L and n.p agree in sign, p from the camera to the face (here
 * the group's centre: view-space z of the normal times the centre's depth
 * is not enough, the side is n . (centre - eye)). */
static unsigned specular_luma(const batch_rec_t *b, const float view[12], const float eye[3]) {
    const float *n = b->n, *L = RACE_LIGHT;
    const float dotl = n[0] * L[0] + n[1] * L[1] + n[2] * L[2];
    const float dotp = n[0] * (b->centre[0] - eye[0]) + n[1] * (b->centre[1] - eye[1]) + n[2] * (b->centre[2] - eye[2]);
    const float nz = view[2] * n[0] + view[5] * n[1] + view[8] * n[2];
    const float lz = view[2] * L[0] + view[5] * L[1] + view[8] * L[2];
    float luminance = (dotl * dotp < 0 ? 0.0f : (dotl < 0 ? -dotl : dotl)) * b->diffuse + b->ambient;
    float s = 2.0f * dotl * nz - lz;
    if (s < 0 || b->control == 0) s = 0;
    if (b->control >> 1) s *= s;
    if (b->control >> 2) s *= s;
    if ((b->control + 1) >> 3) s *= s;
    luminance += s * b->scale;
    if (luminance < 0) luminance = 0;
    if (luminance > 255) luminance = 255;
    return (unsigned)luminance;
}

/* ---- Projection ------------------------------------------------------------ */
/* The arcade's projection, scaled to 320x240: on its 496x384 screen
 * x = 248 + f x / z and y = (384 - centre_y) + 128 - f y / z (raster.cpp
 * upstream); here uniformly scaled by 320/496 and cropped vertically. */
static void arcade_projection(T3DMat4 *p, float f, float near, float far) {
    const float k = 320.0f / 496.0f;
    const float cy = (384.0f - center[1]) + 128.0f;
    const float crop = (384.0f * k - 240.0f) * 0.5f;
    const float c0 = (120.0f - (k * cy - crop)) / 120.0f;
    memset(p, 0, sizeof *p);
    p->m[0][0] = f / 248.0f;
    p->m[1][1] = k * f / 120.0f;
    p->m[2][1] = c0;
    p->m[2][2] = (far + near) / (far - near);
    p->m[3][2] = -2.0f * far * near / (far - near);
    p->m[2][3] = 1.0f;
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
    uint16_t w, sky_rows, ground_w, ground_rows;
    color_t fill_sky, fill_ground;
    surface_t pages[4], ground;
    uint16_t *tlut;
} sky;

static color_t from5551(uint16_t c) {
    return RGBA32((c >> 11 & 31) * 255 / 31, (c >> 6 & 31) * 255 / 31, (c >> 1 & 31) * 255 / 31, 255);
}

static void load_sky(const char *name) {
    int size;
    sky.file = asset_load(name, &size);
    assertf(sky.file && !memcmp(sky.file, "SKY1", 4), "%s: not a sky file", name);
    const uint8_t *p = sky.file;
    sky.w = be16(p + 4); sky.sky_rows = be16(p + 6); sky.ground_w = be16(p + 8); sky.ground_rows = be16(p + 10);
    sky.fill_sky = from5551(be16(p + 12)); sky.fill_ground = from5551(be16(p + 14));
    sky.tlut = (uint16_t *)(sky.file + 32);
    uint8_t *texels = sky.file + 32 + 512;
    assertf(sky.w == 2048, "%s: unexpected panorama width", name);
    for (int i = 0; i < 4; ++i)
        sky.pages[i] = surface_make_linear(texels + (size_t)i * 512 * sky.sky_rows, FMT_CI8, 512, sky.sky_rows);
    sky.ground = surface_make_linear(texels + (size_t)sky.w * sky.sky_rows, FMT_CI8, sky.ground_w, sky.ground_rows);
    data_cache_hit_writeback(sky.file, size);
}

/* One run of panorama rows (source rows `row`.. of the pages, `rows` of them,
 * each page `period` wide) at screen row y (in arcade pixels), from
 * horizontal source position u. */
static void sky_run(const surface_t *pages, int npages, int period, int u, int row, int rows, float y, float k, float crop) {
    int x = 0;
    while (x < 496) {
        const int at = u % (npages * period), uu = at % period;
        const surface_t *surf = &pages[at / period];
        int w = 496 - x;
        if (w > period - uu) w = period - uu;
        rdpq_tex_blit(surf, x * k, y * k - crop, &(rdpq_blitparms_t){
            .s0 = uu, .t0 = row, .width = w, .height = rows, .scale_x = k, .scale_y = k });
        x += w; u += w;
    }
}

static void draw_sky(uint16_t heading5, uint16_t scroll) {
    const float k = 320.0f / 496.0f, crop = (384.0f * k - 240.0f) * 0.5f;
    rdpq_mode_push();
    rdpq_set_mode_standard();
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_tex_upload_tlut(sky.tlut, 0, 256);
    const int u0 = (int)((2048u - (heading5 & 2047u)) & 2047u);
    int y = 0, v = scroll & 1023;
    while (y < 384) {
        int end, kind;   /* 0 sky fill, 1 sky rows, 2 ground rows, 3 ground fill */
        const int sky_end = 48 + sky.sky_rows, ground_end = sky_end + sky.ground_rows;
        if (v < 48) { end = 48; kind = 0; }
        else if (v < sky_end) { end = sky_end; kind = 1; }
        else if (v < ground_end) { end = ground_end; kind = 2; }
        else if (v < 672) { end = 672; kind = 3; }
        else { end = 1024; kind = 0; }
        const int h = end - v < 384 - y ? end - v : 384 - y;
        if (kind == 1) sky_run(sky.pages, 4, 512, u0, v - 48, h, y, k, crop);
        else if (kind == 2) sky_run(&sky.ground, 1, sky.ground_w, u0, v - sky_end, h, y, k, crop);
        else {
            /* Fills: a rectangle in the fill colour, edges rounded outward
             * so neighbouring runs leave no gap. */
            rdpq_set_mode_fill(kind == 0 ? sky.fill_sky : sky.fill_ground);
            const float y0 = y * k - crop, y1 = (y + h) * k - crop;
            rdpq_fill_rectangle(0, (int)y0, 320, (int)(y1 + 0.999f));
            rdpq_set_mode_standard();
            rdpq_mode_tlut(TLUT_RGBA16);
            rdpq_mode_filter(FILTER_BILINEAR);
        }
        y += h; v = (v + h) & 1023;
    }
    rdpq_mode_pop();
}

/* ---- Drawing --------------------------------------------------------------- */
typedef struct { int material, textured; } draw_state_t;

static void use_material(draw_state_t *st, uint32_t mi) {
    const mat_rec_t m = mat_at(mi);
    const int textured = (m.flags & MAT_TEXTURED) != 0;
    if (st->textured != textured) {
        rdpq_mode_begin();
        rdpq_mode_combiner(textured ? RDPQ_COMBINER_TEX : RDPQ_COMBINER_SHADE);
        rdpq_mode_tlut(textured ? TLUT_RGBA16 : TLUT_NONE);
        if (!textured) rdpq_mode_alphacompare(0);
        rdpq_mode_end();
        t3d_state_set_drawflags(T3D_FLAG_DEPTH | (textured ? T3D_FLAG_TEXTURED : T3D_FLAG_SHADED));
        st->textured = textured;
        st->material = -1;
    }
    if (textured && st->material != (int)mi) {
        surface_t s = surface_make_linear((void *)(blob + m.texels), FMT_CI4, m.w, m.h);
        /* The arcade always repeats texture addresses (raster.cpp upstream
         * masks u and v by the size); its wrap bits only stop the bilinear
         * filter blending across the seam, which the RDP cannot do: here
         * every texture repeats. */
        rdpq_texparms_t parms = {
            .s = { .repeats = REPEAT_INFINITE, .mirror = (m.flags & MAT_MIRROR_S) != 0 },
            .t = { .repeats = REPEAT_INFINITE, .mirror = (m.flags & MAT_MIRROR_T) != 0 },
        };
        rdpq_tex_upload(TILE0, &s, &parms);
        rdpq_mode_alphacompare((m.flags & MAT_CUTOUT) ? 1 : 0);
    }
    st->material = (int)mi;
}

/* Static palettes and solid-colour vertices, computed once at load. */
static uint16_t *static_palettes;       /* 16 entries a batch, uncached */
static uint8_t *solid_vertices;         /* recoloured copies of solid batches' vertices, uncached */
static uint16_t *spec_palettes;         /* the same for specular batches, per frame in flight */
static uint8_t *spec_vertices;
static uint32_t spec_pal_count, spec_solid_bytes;
static uint32_t *place;                 /* each batch's place in its buffer */

static void draw_batch(draw_state_t *st, uint32_t i, const uint16_t *pal, const void *verts) {
    const batch_rec_t b = batch_at(i);
    use_material(st, b.material);
    if (pal) rdpq_tex_upload_tlut((uint16_t *)pal, 0, 16);
    t3d_vert_load((const T3DVertPacked *)verts, 0, b.verts);
    const uint8_t *tri = blob + b.tri_off;
    for (uint32_t k = 0; k < b.tris; ++k, tri += 3) t3d_tri_draw(tri[0], tri[1], tri[2]);
    t3d_tri_sync();
}

/* Copy of a batch's vertices with every vertex in colour `rgba`. */
static void *recolour(const batch_rec_t *b, uint32_t rgba, uint8_t *dst) {
    const uint8_t *src = blob + b->vert_off;
    memcpy(dst, src, (size_t)b->verts * 16);
    for (uint32_t pair = 0; pair < b->verts / 2u; ++pair) {
        uint8_t *v = dst + pair * 32;
        memcpy(v + 16, &rgba, 4);
        memcpy(v + 20, &rgba, 4);
    }
    return dst;
}

static rspq_block_t *record_cell(T3DMat4FP *model, uint32_t first, uint32_t count) {
    rspq_block_begin();
    t3d_matrix_push(model);
    rdpq_mode_begin();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_zbuf(true, true);
    rdpq_mode_end();
    draw_state_t st = { -1, -1 };
    for (uint32_t i = first; i < first + count; ++i) {
        const batch_rec_t b = batch_at(i);
        if (b.kind != KIND_STATIC) continue;
        const mat_rec_t m = mat_at(b.material);
        if (m.flags & MAT_TEXTURED) draw_batch(&st, i, static_palettes + place[i] * 16, blob + b.vert_off);
        else draw_batch(&st, i, NULL, solid_vertices + place[i]);
    }
    t3d_matrix_pop(1);
    return rspq_block_end();
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    dfs_init(DFS_DEFAULT_LOCATION);
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
    rdpq_init();
    t3d_init((T3DInitParams){});
    load_scene("rom:/course0.scn");
    load_sky("rom:/sky0.sky");
    int path_size;
    path = asset_load("rom:/intro0.cam", &path_size);
    assertf(path && !memcmp(path, "CAM3", 4), "intro0.cam: not a camera path");
    path_frames = be32(path + 4); path_first = be32(path + 8);

    /* Colours. Each batch gets a place in a compact buffer of its kind:
     * static textured, a palette; static solid, recoloured vertices; the
     * specular ones the same per frame, three frames in flight. */
    enum { RING = 3 };
    place = malloc(nbatch * sizeof *place);
    uint32_t npal = 0, nsolid = 0, nspec_pal = 0, nspec_solid = 0, nspec = 0;
    for (uint32_t i = 0; i < nbatch; ++i) {
        const batch_rec_t b = batch_at(i);
        const int textured = (mat_at(b.material).flags & MAT_TEXTURED) != 0;
        nspec += b.kind == KIND_SPECULAR;
        if (b.kind == KIND_STATIC) place[i] = textured ? npal++ : (nsolid += b.verts * 16u) - b.verts * 16u;
        else place[i] = textured ? nspec_pal++ : (nspec_solid += b.verts * 16u) - b.verts * 16u;
    }
    static_palettes = malloc_uncached_aligned(16, npal * 32 + 1);
    solid_vertices = malloc_uncached_aligned(16, nsolid + 1);
    spec_palettes = malloc_uncached_aligned(16, RING * nspec_pal * 32 + 1);
    spec_vertices = malloc_uncached_aligned(16, RING * nspec_solid + 1);
    spec_pal_count = nspec_pal; spec_solid_bytes = nspec_solid;
    for (uint32_t i = 0; i < nbatch; ++i) {
        const batch_rec_t b = batch_at(i);
        if (b.kind != KIND_STATIC) continue;
        const mat_rec_t m = mat_at(b.material);
        if (m.flags & MAT_TEXTURED) palette(&m, b.luma, static_palettes + place[i] * 16);
        else recolour(&b, solid_rgba(&m, b.luma), solid_vertices + place[i]);
    }
    debugf("SCENE colour buffers: %lu+%lu palettes, %lu+%lu vertex bytes\n", (unsigned long)npal,
           (unsigned long)nspec_pal * RING, (unsigned long)nsolid, (unsigned long)nspec_solid * RING);
    debugf("SCENE materials=%lu batches=%lu (%lu specular) path=%lu frames from %lu\n", (unsigned long)nmat,
           (unsigned long)nbatch, (unsigned long)nspec, (unsigned long)path_frames, (unsigned long)path_first);

    T3DViewport viewport = t3d_viewport_create();
    T3DMat4 proj, view;
#ifndef SCENE_NEAR
#define SCENE_NEAR 1.0f
#endif
    arcade_projection(&proj, focus[1], SCENE_NEAR, 800.0f);
    /* tiny3d derives the frustum from projection x view whenever either is
     * set, so neither may still be all zeros: seed the projection first. */
    t3d_viewport_set_perspective(&viewport, T3D_DEG_TO_RAD(80.0f), 4.0f / 3.0f, 1.0f, 800.0f);
    float m[12];
    for (int i = 0; i < 12; ++i) m[i] = bef(path_frame(0) + 4 * i);
    arcade_view(&view, m);
    t3d_viewport_set_view_matrix(&viewport, &view);
    t3d_viewport_set_projection_matrix(&viewport, &proj);

    fm_mat4_t model;
    fm_mat4_identity(&model);
    fm_mat4_scale(&model, &(fm_vec3_t){{ inv_scale, inv_scale, inv_scale }});
    T3DMat4FP *model_fp = malloc_uncached(sizeof(T3DMat4FP));
    t3d_mat4_to_fixed(model_fp, &model);

    static rspq_block_t *cells[256];
    for (int c = 0; c < 256; ++c) {
        const uint16_t first = be16(cell_table + 4 * c), count = be16(cell_table + 4 * c + 2);
        if (count) cells[c] = record_cell(model_fp, first, count);
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    debugf("SCENE heap: %d KiB used of %d KiB\n", heap.used / 1024, heap.total / 1024);

    uint8_t ambient[4] = { 0xff, 0xff, 0xff, 0xff };
    const uint64_t start = get_ticks();
    uint32_t frame = 0, window_frames = 0;
    uint64_t window_start = start;
    for (;; ++frame) {
#ifdef SCENE_HOLD
        const uint32_t index = SCENE_HOLD - path_first;
#else
        /* The arcade's 57.5 Hz frames, in real time: a slow frame skips ahead. */
        const uint32_t index = (uint32_t)(TIMER_MICROS(get_ticks() - start) * 57.5242 / 1e6) % path_frames;
#endif
        const uint8_t *pf = path_frame(index);
        for (int i = 0; i < 12; ++i) m[i] = bef(pf + 4 * i);
        arcade_view(&view, m);
        /* The shot's focus: the cinematic zooms. */
        arcade_projection(&proj, bef(pf + 84), SCENE_NEAR, 800.0f);
        t3d_viewport_set_projection_matrix(&viewport, &proj);
        /* Eye position: -R^T t (column-major 3x4). */
        float eye[3];
        for (int c = 0; c < 3; ++c) eye[c] = -(m[c * 3 + 0] * m[9] + m[c * 3 + 1] * m[10] + m[c * 3 + 2] * m[11]);
        t3d_viewport_set_view_matrix(&viewport, &view);

        rdpq_attach(display_get(), display_get_zbuf());
        t3d_frame_start();
        t3d_viewport_attach(&viewport);
        t3d_screen_clear_depth();
        draw_sky(be16(pf + 80), be16(pf + 82));
        t3d_light_set_ambient(ambient);
        t3d_light_set_count(0);
        const uint32_t slot = frame % RING;
        unsigned visible = 0;
        for (int w = 0; w < 8; ++w) {
            const uint32_t bits = be32(pf + 48 + 4 * w);
            for (int bit = 0; bit < 32; ++bit) {
                const int c = w * 32 + bit;
                if (!(bits >> bit & 1) || !cells[c]) continue;
#ifdef SCENE_ONLY_CELL
                if (c != SCENE_ONLY_CELL) continue;
#endif
                ++visible;
                rspq_block_run(cells[c]);
                /* The cell's specular batches, lit for this view. */
                const uint16_t first = be16(cell_table + 4 * c), count = be16(cell_table + 4 * c + 2);
                t3d_matrix_push(model_fp);
                rdpq_mode_begin();
                rdpq_mode_filter(FILTER_BILINEAR);
                rdpq_mode_zbuf(true, true);
                rdpq_mode_end();
                draw_state_t st = { -1, -1 };
                for (uint32_t i = first; i < first + count; ++i) {
                    const batch_rec_t b = batch_at(i);
                    if (b.kind != KIND_SPECULAR) continue;
#ifdef SCENE_NO_SPEC
                    continue;
#endif
                    const mat_rec_t mt = mat_at(b.material);
                    const unsigned luma = specular_luma(&b, m, eye);
                    if (mt.flags & MAT_TEXTURED) {
                        uint16_t *pal = spec_palettes + (slot * spec_pal_count + place[i]) * 16;
                        palette(&mt, luma, pal);
                        draw_batch(&st, i, pal, blob + b.vert_off);
                    } else {
                        uint8_t *dst = spec_vertices + slot * spec_solid_bytes + place[i];
                        draw_batch(&st, i, NULL, recolour(&b, solid_rgba(&mt, luma), dst));
                    }
                }
                t3d_matrix_pop(1);
            }
        }
        rdpq_detach_show();
        ++window_frames;
        if (TIMER_MICROS(get_ticks() - window_start) >= 2000000) {
            const double s = TIMER_MICROS(get_ticks() - window_start) / 1e6;
            debugf("SCENE frame %lu: %.1f fps, %u cells visible\n", (unsigned long)(path_first + index),
                   window_frames / s, visible);
            window_frames = 0; window_start = get_ticks();
        }
#ifdef SCENE_HOLD
        if (frame == 20) { rspq_wait(); debugf("SCENE HOLD %d drawn\n", SCENE_HOLD); }
#endif
    }
}
