/* sloptona64 scene viewer: the Beginner course's scenery, converted from your
 * ROM set (tools/scene/convert_cells.py), drawn with tiny3d from a camera of
 * the arcade's intro. The first step of the game's renderer.
 *
 * Scene file (big-endian, convert_cells.py): header, camera (the arcade's
 * world-to-view matrix, column-major 3x4, focus, screen centre), textures
 * (CI4 texels, up to 16 palettes each: the arcade's colours at the light
 * levels its faces use), batches (texture + palette or a solid colour, up to
 * 64 vertices in tiny3d's packed layout, triangles in local indices). */
#include <libdragon.h>
#include <t3d/t3d.h>
#include <string.h>

typedef struct { uint16_t w, h, palettes, flags; uint32_t texels, pals; } tex_rec_t;
typedef struct { uint8_t kind, palette; uint16_t texture, verts, tris; uint32_t solid, vert_off, tri_off; } batch_rec_t;

enum { TEX_CUTOUT = 1, TEX_WRAP_S = 2, TEX_WRAP_T = 4, TEX_MIRROR_S = 8, TEX_MIRROR_T = 16 };

static uint8_t *file;
static const uint8_t *blob;
static uint32_t ntex, nbatch;
static float inv_scale, matrix[12], focus[2], center[2];
static const uint8_t *tex_table, *batch_table;

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static float bef(const uint8_t *p) { uint32_t v = be32(p); float f; memcpy(&f, &v, 4); return f; }

static tex_rec_t tex_at(uint32_t i) {
    const uint8_t *p = tex_table + i * 16;
    return (tex_rec_t){ be16(p), be16(p + 2), be16(p + 4), be16(p + 6), be32(p + 8), be32(p + 12) };
}
static batch_rec_t batch_at(uint32_t i) {
    const uint8_t *p = batch_table + i * 20;
    return (batch_rec_t){ p[0], p[1], be16(p + 2), be16(p + 4), be16(p + 6), be32(p + 8), be32(p + 12), be32(p + 16) };
}

static void load_scene(const char *path) {
    int size;
    file = asset_load(path, &size);
    assertf(file && !memcmp(file, "SCN1", 4), "%s: not a scene file", path);
    ntex = be32(file + 4); nbatch = be32(file + 8); inv_scale = bef(file + 16);
    const uint8_t *cam = file + 20;
    for (int i = 0; i < 12; ++i) matrix[i] = bef(cam + 4 * i);
    focus[0] = bef(cam + 48); focus[1] = bef(cam + 52); center[0] = bef(cam + 56); center[1] = bef(cam + 60);
    tex_table = file + 84;
    batch_table = tex_table + ntex * 16;
    uint32_t table = 84 + ntex * 16 + nbatch * 20;
    table += (16 - table % 16) % 16;
    /* The RSP reads vertices and the RDP texels by DMA: write the data back. */
    blob = file + table;
    assertf(((uintptr_t)blob & 7) == 0, "scene data misaligned");
    data_cache_hit_writeback(file, size);
}

/* The arcade's projection, scaled to 320x240: on its 496x384 screen
 * x = 248 + f x / z and y = (384 - centre_y) + 128 - f y / z (raster.cpp
 * upstream); here uniformly scaled by 320/496 and cropped vertically. */
static void arcade_projection(T3DMat4 *p, float near, float far) {
    const float k = 320.0f / 496.0f;
    const float cy = (384.0f - center[1]) + 128.0f;            /* arcade screen y of the centre */
    const float crop = (384.0f * k - 240.0f) * 0.5f;
    const float c0 = (120.0f - (k * cy - crop)) / 120.0f;      /* y_ndc offset (w = z) */
    memset(p, 0, sizeof *p);
    p->m[0][0] = focus[0] / 248.0f;
    p->m[1][1] = k * focus[1] / 120.0f;
    p->m[2][1] = c0;
    p->m[2][2] = (far + near) / (far - near);
    p->m[3][2] = -2.0f * far * near / (far - near);
    p->m[2][3] = 1.0f;
}

static void arcade_view(T3DMat4 *v) {
    memset(v, 0, sizeof *v);
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) v->m[c][r] = matrix[c * 3 + r];
    for (int r = 0; r < 3; ++r) v->m[3][r] = matrix[9 + r];
    v->m[3][3] = 1.0f;
}

static rspq_block_t *record_scene(T3DMat4FP *model) {
    rspq_block_begin();
    t3d_matrix_push(model);
    rdpq_mode_begin();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_zbuf(true, true);
    rdpq_mode_end();
    int current_tex = -1, current_kind = -1, current_pal = -1;
    for (uint32_t i = 0; i < nbatch; ++i) {
        const batch_rec_t b = batch_at(i);
        if (b.kind == 0) {
            const tex_rec_t t = tex_at(b.texture);
            if (current_kind != 0) {
                rdpq_mode_begin();
                rdpq_mode_combiner(RDPQ_COMBINER_TEX);
                rdpq_mode_tlut(TLUT_RGBA16);
                rdpq_mode_end();
                t3d_state_set_drawflags(T3D_FLAG_DEPTH | T3D_FLAG_TEXTURED);
                current_kind = 0;
            }
            if (b.texture != current_tex) {
                surface_t s = surface_make_linear((void *)(blob + t.texels), FMT_CI4, t.w, t.h);
                rdpq_texparms_t parms = {
                    .s = { .repeats = (t.flags & TEX_WRAP_S) ? REPEAT_INFINITE : 1, .mirror = (t.flags & TEX_MIRROR_S) != 0 },
                    .t = { .repeats = (t.flags & TEX_WRAP_T) ? REPEAT_INFINITE : 1, .mirror = (t.flags & TEX_MIRROR_T) != 0 },
                };
                rdpq_tex_upload(TILE0, &s, &parms);
                rdpq_mode_alphacompare((t.flags & TEX_CUTOUT) ? 1 : 0);
                current_tex = b.texture;
                current_pal = -1;
            }
            if (b.palette != current_pal) {
                rdpq_tex_upload_tlut((uint16_t *)(blob + t.pals + b.palette * 32), 0, 16);
                current_pal = b.palette;
            }
        } else if (current_kind != 1) {
            rdpq_mode_begin();
            rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_alphacompare(0);
            rdpq_mode_end();
            t3d_state_set_drawflags(T3D_FLAG_DEPTH | T3D_FLAG_SHADED);
            current_kind = 1; current_tex = -1;
        }
        t3d_vert_load((const T3DVertPacked *)(blob + b.vert_off), 0, b.verts);
        const uint8_t *tri = blob + b.tri_off;
        for (uint32_t k = 0; k < b.tris; ++k, tri += 3) t3d_tri_draw(tri[0], tri[1], tri[2]);
        t3d_tri_sync();
    }
    t3d_matrix_pop(1);
    return rspq_block_end();
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    asset_init_compression(2);
    dfs_init(DFS_DEFAULT_LOCATION);
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
    rdpq_init();
    t3d_init((T3DInitParams){});
    load_scene("rom:/course0.scn");
    debugf("SCENE textures=%lu batches=%lu scale=%f focus=%f centre=%f,%f\n", (unsigned long)ntex,
           (unsigned long)nbatch, (double)(1.0f / inv_scale), (double)focus[0], (double)center[0], (double)center[1]);

    T3DViewport viewport = t3d_viewport_create();
    T3DMat4 proj, view;
    arcade_projection(&proj, 1.0f, 800.0f);
    arcade_view(&view);
    /* tiny3d derives the frustum from projection x view whenever either is
     * set, so neither may still be all zeros: seed the projection first. */
    t3d_viewport_set_perspective(&viewport, T3D_DEG_TO_RAD(80.0f), 4.0f / 3.0f, 1.0f, 800.0f);
    t3d_viewport_set_view_matrix(&viewport, &view);
    t3d_viewport_set_projection_matrix(&viewport, &proj);

    fm_mat4_t model;
    fm_mat4_identity(&model);
    fm_mat4_scale(&model, &(fm_vec3_t){{ inv_scale, inv_scale, inv_scale }});
    T3DMat4FP *model_fp = malloc_uncached(sizeof(T3DMat4FP));
    t3d_mat4_to_fixed(model_fp, &model);

    uint8_t ambient[4] = { 0xff, 0xff, 0xff, 0xff };
    rspq_block_t *scene = NULL;
    for (uint32_t frame = 0;; ++frame) {
        rdpq_attach(display_get(), display_get_zbuf());
        t3d_frame_start();
        t3d_viewport_attach(&viewport);
        t3d_screen_clear_color(RGBA32(48, 80, 200, 0xff));
        t3d_screen_clear_depth();
        t3d_light_set_ambient(ambient);
        t3d_light_set_count(0);
        if (!scene) scene = record_scene(model_fp);
        const uint32_t t0 = get_ticks_us();
        rspq_block_run(scene);
        rdpq_detach_show();
        if (frame == 30) {
            rspq_wait();
            debugf("SCENE frame drawn in %lu us (CPU submit + RSP/RDP)\n", (unsigned long)(get_ticks_us() - t0));
        }
    }
}
