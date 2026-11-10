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
#include <malloc.h>

typedef struct { uint16_t w, h, flags; const uint8_t *ramps, *texels; } mat_rec_t;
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

/* A material record of a table, its ramps and texels in `data`. */
static mat_rec_t mat_read(const uint8_t *table, const uint8_t *data, uint32_t i) {
    const uint8_t *p = table + i * 16;
    return (mat_rec_t){ be16(p), be16(p + 2), be16(p + 4), data + be32(p + 8), data + be32(p + 12) };
}
static mat_rec_t mat_at(uint32_t i) { return mat_read(mat_table, blob, i); }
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
    const uint8_t *ramps = m->ramps, *lumas = ramps + 192;
    for (unsigned n = 0; n < 16; ++n) {
        unsigned l = (unsigned)lumas[n] * luma / 256;
        if (l > 63) l = 63;
        out[n] = rgba5551(ramps[l], ramps[64 + l], ramps[128 + l], !((m->flags & MAT_CUTOUT) && n == 15));
    }
}

/* An untextured material's colour at light level `luma` (luma / 4). */
static uint32_t solid_rgba(const mat_rec_t *m, unsigned luma) {
    const uint8_t *ramps = m->ramps;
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
/* mode: 0 vertex colour, 1 texture, 2 texture times vertex colour. TMEM
 * holds 16 palettes: a bank of up to 16 consecutive palettes is loaded at
 * once and each batch selects its own, as loading a palette stalls the RDP. */
typedef struct {
    const void *material; int mode, palette;
    const uint16_t *bank; int bank_n;
} draw_state_t;
#define DRAW_STATE_INIT { NULL, -1, -1, NULL, 0 }

/* Material m, with palette `pal` (textured) from the palettes up to `pal_end`. */
static void use_material(draw_state_t *st, const mat_rec_t *mp, int modulate, const uint16_t *pal,
                         const uint16_t *pal_end) {
    mat_rec_t m = *mp;
#ifdef SCENE_NO_TEX
    m.flags &= ~MAT_TEXTURED;
#endif
    const int textured = (m.flags & MAT_TEXTURED) != 0;
    const int mode = textured ? (modulate ? 2 : 1) : 0;
    if (st->mode != mode) {
        rdpq_mode_begin();
        rdpq_mode_combiner(mode == 2 ? RDPQ_COMBINER_TEX_SHADE : mode == 1 ? RDPQ_COMBINER_TEX : RDPQ_COMBINER_SHADE);
        rdpq_mode_tlut(textured ? TLUT_RGBA16 : TLUT_NONE);
        if (!textured) rdpq_mode_alphacompare(0);
        rdpq_mode_end();
        t3d_state_set_drawflags(T3D_FLAG_DEPTH | (mode == 2 ? T3D_FLAG_TEXTURED | T3D_FLAG_SHADED
                                                  : mode == 1 ? T3D_FLAG_TEXTURED : T3D_FLAG_SHADED));
        st->mode = mode;
        st->material = NULL;
    }
    if (!textured) return;
    if (!(st->bank && pal >= st->bank && pal < st->bank + 16 * st->bank_n)) {
        int n = (int)(pal_end - pal) / 16;
        if (n > 16) n = 16;
        if (n < 1) n = 1;
        rdpq_tex_upload_tlut((uint16_t *)pal, 0, n * 16);
        st->bank = pal; st->bank_n = n;
    }
    /* The arcade always repeats texture addresses (raster.cpp upstream
     * masks u and v by the size); its wrap bits only stop the bilinear
     * filter blending across the seam, which the RDP cannot do: here
     * every texture repeats. */
    const rdpq_texparms_t parms = {
        .palette = (int)(pal - st->bank) / 16,
        .s = { .repeats = REPEAT_INFINITE, .mirror = (m.flags & MAT_MIRROR_S) != 0 },
        .t = { .repeats = REPEAT_INFINITE, .mirror = (m.flags & MAT_MIRROR_T) != 0 },
    };
    if (st->material != m.texels) {
        surface_t s = surface_make_linear((void *)m.texels, FMT_CI4, m.w, m.h);
        rdpq_tex_upload(TILE0, &s, &parms);
        rdpq_mode_alphacompare((m.flags & MAT_CUTOUT) ? 1 : 0);
        st->material = m.texels;
    } else if (st->palette != parms.palette) {
        /* The same texels, another palette: a new tile descriptor as
         * rdpq_tex_upload made it (CI4 at TMEM 0, repeating). */
        rdpq_set_tile(TILE0, FMT_CI4, 0, ((m.w / 2) + 7) & ~7, &(rdpq_tileparms_t){
            .palette = parms.palette,
            .s = { .mirror = parms.s.mirror, .mask = __builtin_ctz(m.w) },
            .t = { .mirror = parms.t.mirror, .mask = __builtin_ctz(m.h) } });
    }
    st->palette = parms.palette;
}

/* Static palettes and solid-colour vertices, computed once at load. */
static uint16_t *static_palettes;       /* 16 entries a batch, uncached */
static const uint16_t *static_palettes_end;
static uint8_t *solid_vertices;         /* recoloured copies of solid batches' vertices, uncached */
static uint16_t *spec_palettes;         /* the same for specular batches, per frame in flight */
static uint8_t *spec_vertices;
static uint32_t spec_pal_count, spec_solid_bytes;
static uint32_t *place;                 /* each batch's place in its buffer */

static void draw_batch(draw_state_t *st, uint32_t i, const uint16_t *pal, const uint16_t *pal_end, const void *verts) {
    const batch_rec_t b = batch_at(i);
    const mat_rec_t m = mat_at(b.material);
    use_material(st, &m, 0, pal, pal_end);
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
    draw_state_t st = DRAW_STATE_INIT;
    for (uint32_t i = first; i < first + count; ++i) {
        const batch_rec_t b = batch_at(i);
        if (b.kind != KIND_STATIC) continue;
        const mat_rec_t m = mat_at(b.material);
        if (m.flags & MAT_TEXTURED)
            draw_batch(&st, i, static_palettes + place[i] * 16, static_palettes_end, blob + b.vert_off);
        else draw_batch(&st, i, NULL, NULL, solid_vertices + place[i]);
    }
    t3d_matrix_pop(1);
    return rspq_block_end();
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
typedef struct { uint16_t material, first_vert, nverts, ntris; uint32_t tri_off; uint16_t first_face, nface; } abatch_t;
typedef struct {
    float n[3], nc;             /* normal; normal . centre (local units) */
    uint8_t diffuse, ambient, control, scale;
    uint16_t first_vert; uint8_t nverts, pad;
} aface_t;

enum { ACT_VERT_RING = 2, ACT_RING = 3 };
static struct {
    uint8_t *file;
    const uint8_t *data, *mats, *meshes, *batches;
    uint32_t nmat, nmesh, nbatch, nface;
    aface_t *faces;
    FILE *frames;
    uint32_t nframes, first, max_objects, max_verts, max_batches, *offsets;
    uint8_t *list;              /* the current frame's objects */
    uint8_t **buffers;          /* per mesh: ring x draws x vertices */
    uint16_t *instances, *drawn;
    rspq_syncpoint_t done[ACT_VERT_RING];
    uint16_t *pals;             /* ACT_RING x max_batches palettes */
    T3DMat4FP *matrices;        /* ACT_RING x max_objects */
    uint8_t *lumas;             /* scratch: a mesh's face lights */
} act;

static amesh_t amesh_at(uint32_t i) {
    const uint8_t *p = act.meshes + i * 16;
    return (amesh_t){ be16(p), be16(p + 2), be16(p + 4), be16(p + 6), be32(p + 8), be16(p + 12), be16(p + 14) };
}
static abatch_t abatch_at(uint32_t i) {
    const uint8_t *p = act.batches + i * 16;
    return (abatch_t){ be16(p), be16(p + 2), be16(p + 4), be16(p + 6), be32(p + 8), be16(p + 12), be16(p + 14) };
}

static void load_actors(const char *mesh_name, const char *frames_name) {
    int size;
    act.file = asset_load(mesh_name, &size);
    assertf(act.file && !memcmp(act.file, "ACT1", 4), "%s: not an actor file", mesh_name);
    act.nmat = be32(act.file + 4); act.nmesh = be32(act.file + 8);
    act.nbatch = be32(act.file + 12); act.nface = be32(act.file + 16);
    act.mats = act.file + 20;
    act.meshes = act.mats + act.nmat * 16;
    act.batches = act.meshes + act.nmesh * 16;
    const uint8_t *faces = act.batches + act.nbatch * 16;
    uint32_t table = 20 + (act.nmat + act.nmesh + act.nbatch + act.nface) * 16;
    act.data = act.file + table + (16 - table % 16) % 16;
    data_cache_hit_writeback(act.file, size);

    /* Faces as floats, with n . centre: the light needs no conversions. */
    act.faces = malloc(act.nface * sizeof *act.faces);
    for (uint32_t m = 0; m < act.nmesh; ++m) {
        const amesh_t mesh = amesh_at(m);
        const float inv = 1.0f / (float)(1 << mesh.shift);
        for (uint32_t i = mesh.first_face; i < mesh.first_face + mesh.nface; ++i) {
            const uint8_t *f = faces + i * 16;
            aface_t *a = &act.faces[i];
            for (int k = 0; k < 3; ++k) a->n[k] = (int8_t)f[k] / 127.0f;
            a->nc = 0;
            for (int k = 0; k < 3; ++k) a->nc += a->n[k] * (int16_t)be16(f + 3 + 2 * k) * inv;
            a->diffuse = f[9]; a->ambient = f[10]; a->control = f[11]; a->scale = f[12];
            a->first_vert = be16(f + 13); a->nverts = f[15];
        }
    }

    act.frames = fopen(frames_name, "rb");
    assertf(act.frames, "%s missing", frames_name);
    uint8_t h[24];
    fread(h, 1, 24, act.frames);
    assertf(!memcmp(h, "AFR2", 4), "%s: not an actor frame file", frames_name);
    act.nframes = be32(h + 4); act.first = be32(h + 8);
    act.max_objects = be32(h + 12); act.max_verts = be32(h + 16); act.max_batches = be32(h + 20);
    act.offsets = malloc(act.nframes * 4);
    fread(act.offsets, 4, act.nframes, act.frames);   /* big-endian, as the CPU */
    act.instances = malloc(act.nmesh * 2 + 8);
    fread(act.instances, 2, act.nmesh, act.frames);
    act.drawn = calloc(act.nmesh, 2);
    act.buffers = calloc(act.nmesh, sizeof *act.buffers);
    for (uint32_t m = 0; m < act.nmesh; ++m) {
        if (!act.instances[m]) continue;
        const amesh_t mesh = amesh_at(m);
        const size_t one = (size_t)mesh.nverts * 16, n = (size_t)ACT_VERT_RING * act.instances[m];
        act.buffers[m] = memalign(16, one * n);
        for (size_t k = 0; k < n; ++k) memcpy(act.buffers[m] + k * one, act.data + mesh.vert_off, one);
        data_cache_hit_writeback(act.buffers[m], one * n);
    }
    act.list = malloc(4 + act.max_objects * 52);
    act.pals = memalign(16, ACT_RING * act.max_batches * 32 + 16);
    act.matrices = malloc_uncached_aligned(16, ACT_RING * act.max_objects * sizeof(T3DMat4FP) + 16);
    uint32_t most_faces = 0;
    for (uint32_t i = 0; i < act.nmesh; ++i) if (amesh_at(i).nface > most_faces) most_faces = amesh_at(i).nface;
    act.lumas = malloc(most_faces + 1);
}

/* The light of a face (lighting.h upstream). Lo: the race light, To: the
 * object-to-view translation, Z: the view's depth axis, all in the object's
 * space (the matrix is a rotation), so n . p = n . c + n . To. */
static inline unsigned face_luma(const aface_t *f, const float Lo[3], const float To[3], const float Z[3], float Lz) {
    const float dotl = f->n[0] * Lo[0] + f->n[1] * Lo[1] + f->n[2] * Lo[2];
    const float dotp = f->nc + f->n[0] * To[0] + f->n[1] * To[1] + f->n[2] * To[2];
    float luminance = (dotl * dotp < 0 ? 0.0f : (dotl < 0 ? -dotl : dotl)) * f->diffuse + f->ambient;
    if (f->control) {
        float s = 2.0f * dotl * (f->n[0] * Z[0] + f->n[1] * Z[1] + f->n[2] * Z[2]) - Lz;
        if (s < 0) s = 0;
        if (f->control >> 1) s *= s;
        if (f->control >> 2) s *= s;
        if ((f->control + 1) >> 3) s *= s;
        luminance += s * f->scale;
    }
    if (luminance > 255) luminance = 255;
    return luminance > 0 ? (unsigned)luminance : 0;
}

static inline void colour_face(uint8_t *verts, const aface_t *f, uint32_t rgba) {
    for (unsigned v = f->first_vert; v < f->first_vert + f->nverts; ++v)
        *(uint32_t *)(verts + (v >> 1) * 32 + 16 + 4 * (v & 1)) = rgba;
}

/* Draw the actors of path frame `index`, seen with the view m (the frame's
 * camera, column-major 3x4). `frame` counts the frames drawn. */
static void draw_actors(uint32_t index, const float m[12], uint32_t frame) {
    if (index >= act.nframes) return;
    fseek(act.frames, act.offsets[index], SEEK_SET);
    fread(act.list, 1, 4, act.frames);
    const unsigned count = be16(act.list);
    if (!count) return;
    fread(act.list + 4, 52, count, act.frames);

    /* The vertex buffers of two frames ago must be free. */
    const unsigned ring = frame % ACT_VERT_RING, slot = frame % ACT_RING;
    if (act.done[ring]) rspq_syncpoint_wait(act.done[ring]);
    memset(act.drawn, 0, act.nmesh * 2);

    float Lv[3];
    for (int a = 0; a < 3; ++a) Lv[a] = m[a] * RACE_LIGHT[0] + m[3 + a] * RACE_LIGHT[1] + m[6 + a] * RACE_LIGHT[2];

    rdpq_mode_begin();
    rdpq_mode_filter(FILTER_BILINEAR);
    rdpq_mode_zbuf(true, true);
    rdpq_mode_end();
    draw_state_t st = DRAW_STATE_INIT;
    int in_decal = 0;
    uint16_t *pals = act.pals + (size_t)slot * act.max_batches * 16;
    T3DMat4FP *mats = act.matrices + slot * act.max_objects;
    for (unsigned k = 0; k < count; ++k) {
        const uint8_t *e = act.list + 4 + k * 52;
        const unsigned mi = be16(e);
        const amesh_t mesh = amesh_at(mi);
        float M[12];
        for (int i = 0; i < 12; ++i) M[i] = bef(e + 4 + 4 * i);
        const float inv = 1.0f / (float)(1 << mesh.shift);

        /* Object to world: the view's inverse (rigid) times M, then the
         * mesh's units. world = R^T (M p - t). */
        fm_mat4_t w;
        for (int c = 0; c < 4; ++c) {
            for (int r = 0; r < 3; ++r) {
                float sum = 0;
                for (int a = 0; a < 3; ++a) sum += m[r * 3 + a] * (c < 3 ? M[c * 3 + a] : M[9 + a] - m[9 + a]);
                w.m[c][r] = c < 3 ? sum * inv : sum;
            }
            w.m[c][3] = c < 3 ? 0.0f : 1.0f;
        }
        t3d_mat4_to_fixed(&mats[k], (T3DMat4 *)&w);

        /* The light, the view position and the depth axis in object space. */
        float Lo[3], To[3], Z[3];
        for (int c = 0; c < 3; ++c) {
            Lo[c] = M[c * 3] * Lv[0] + M[c * 3 + 1] * Lv[1] + M[c * 3 + 2] * Lv[2];
            To[c] = M[c * 3] * M[9] + M[c * 3 + 1] * M[10] + M[c * 3 + 2] * M[11];
            Z[c] = M[c * 3 + 2];
        }
        const aface_t *faces = act.faces + mesh.first_face;
        for (unsigned fi = 0; fi < mesh.nface; ++fi) act.lumas[fi] = face_luma(&faces[fi], Lo, To, Z, Lv[2]);

        /* Colours: solid faces exactly; textured batches get the palette of
         * their brightest face and each face a shade relative to it. */
        assertf(act.drawn[mi] < act.instances[mi], "mesh %u drawn more often than counted", mi);
        uint8_t *verts = act.buffers[mi] + ((size_t)ring * act.instances[mi] + act.drawn[mi]++) * mesh.nverts * 16;
        uint16_t *pal_first = pals;
        for (unsigned bi = 0; bi < mesh.nbatch; ++bi) {
            const abatch_t b = abatch_at(mesh.first_batch + bi);
            const mat_rec_t mt = mat_read(act.mats, act.data, b.material & 0x7fff);
            const unsigned f0 = b.first_face - mesh.first_face;
            if (mt.flags & MAT_TEXTURED) {
                unsigned top = 1;
                for (unsigned fi = f0; fi < f0 + b.nface; ++fi) if (act.lumas[fi] > top) top = act.lumas[fi];
                palette(&mt, top, pals);
                pals += 16;
                const unsigned scale = (255u << 16) / top;
                for (unsigned fi = f0; fi < f0 + b.nface; ++fi) {
                    const uint32_t g = (act.lumas[fi] * scale) >> 16;
                    colour_face(verts, &faces[fi], g << 24 | g << 16 | g << 8 | 0xff);
                }
            } else {
                for (unsigned fi = f0; fi < f0 + b.nface; ++fi)
                    colour_face(verts, &faces[fi], solid_rgba(&mt, act.lumas[fi]));
            }
        }
        data_cache_hit_writeback(verts, (size_t)mesh.nverts * 16);
        if (pals > pal_first) data_cache_hit_writeback(pal_first, (pals - pal_first) * 2);
#ifdef SCENE_NO_SUBMIT
        continue;
#endif

        t3d_matrix_push(&mats[k]);
        uint16_t *pal = pal_first;
        for (unsigned bi = 0; bi < mesh.nbatch; ++bi) {
            const abatch_t b = abatch_at(mesh.first_batch + bi);
            const mat_rec_t mt = mat_read(act.mats, act.data, b.material & 0x7fff);
            /* Decals (faces on other faces: liveries) after the rest of
             * the mesh, where the depth equals what is there. */
            const int decal = (b.material & 0x8000) != 0;
            if (decal != in_decal) {
                rdpq_mode_begin();
                rdpq_mode_zbuf(true, !decal);
                rdpq_mode_zmode(decal ? ZMODE_DECAL : ZMODE_STANDARD);
                rdpq_mode_end();
                in_decal = decal;
            }
            const int textured = (mt.flags & MAT_TEXTURED) != 0;
            use_material(&st, &mt, 1, pal, pals);
            if (textured) pal += 16;
            t3d_vert_load((const T3DVertPacked *)(verts + b.first_vert * 16), 0, b.nverts);
            const uint8_t *tri = act.data + b.tri_off;
            for (unsigned t = 0; t < b.ntris; ++t, tri += 3) t3d_tri_draw(tri[0], tri[1], tri[2]);
            t3d_tri_sync();
        }
        t3d_matrix_pop(1);
    }
    if (in_decal) {
        rdpq_mode_begin();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_zmode(ZMODE_STANDARD);
        rdpq_mode_end();
    }
    act.done[ring] = rspq_syncpoint_new();
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    dfs_init(DFS_DEFAULT_LOCATION);
    /* The arcade's scenery, cars and sky together need more than 4 MiB. */
    assertf(is_memory_expanded(), "This ROM needs the Expansion Pak (8 MiB of RAM).");
    display_init(RESOLUTION_320x240, DEPTH_16_BPP, 3, GAMMA_NONE, FILTERS_RESAMPLE);
    rdpq_init();
    t3d_init((T3DInitParams){});
    load_scene("rom:/course0.scn");
    load_sky("rom:/sky0.sky");
    load_actors("rom:/intro0.act", "rom:/intro0.afr");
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
    static_palettes_end = static_palettes + npal * 16;
    solid_vertices = malloc_uncached_aligned(16, nsolid + 1);
    spec_palettes = memalign(16, RING * nspec_pal * 32 + 16);     /* cached: written back when filled */
    spec_vertices = memalign(16, RING * nspec_solid + 16);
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

#ifdef SCENE_PROFILE
        const uint64_t t0 = get_ticks();
#endif
        rdpq_attach(display_get(), display_get_zbuf());
        t3d_frame_start();
        t3d_viewport_attach(&viewport);
        t3d_screen_clear_depth();
        draw_sky(be16(pf + 80), be16(pf + 82));
#ifdef SCENE_SCISSOR
        rdpq_set_scissor(0, 0, 16, 16);
#endif
        t3d_light_set_ambient(ambient);
        t3d_light_set_count(0);
        const uint32_t slot = frame % RING;
#ifdef SCENE_PROFILE
        const uint64_t t1 = get_ticks();
#endif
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
                draw_state_t st = DRAW_STATE_INIT;
                /* First every colour, then the draws: palettes go in banks. */
                uint16_t *pal_first = NULL, *pal_end = NULL;
                for (uint32_t i = first; i < first + count; ++i) {
                    const batch_rec_t b = batch_at(i);
                    if (b.kind != KIND_SPECULAR) continue;
                    const mat_rec_t mt = mat_at(b.material);
                    const unsigned luma = specular_luma(&b, m, eye);
                    if (mt.flags & MAT_TEXTURED) {
                        uint16_t *pal = spec_palettes + (slot * spec_pal_count + place[i]) * 16;
                        palette(&mt, luma, pal);
                        if (!pal_first) pal_first = pal;
                        pal_end = pal + 16;
                    } else {
                        uint8_t *dst = spec_vertices + slot * spec_solid_bytes + place[i];
                        recolour(&b, solid_rgba(&mt, luma), dst);
                        data_cache_hit_writeback(dst, b.verts * 16u);
                    }
                }
                if (pal_first) data_cache_hit_writeback(pal_first, (pal_end - pal_first) * 2);
#ifndef SCENE_NO_SPEC
                for (uint32_t i = first; i < first + count; ++i) {
                    const batch_rec_t b = batch_at(i);
                    if (b.kind != KIND_SPECULAR) continue;
                    if (mat_at(b.material).flags & MAT_TEXTURED)
                        draw_batch(&st, i, spec_palettes + (slot * spec_pal_count + place[i]) * 16, pal_end,
                                   blob + b.vert_off);
                    else draw_batch(&st, i, NULL, NULL, spec_vertices + slot * spec_solid_bytes + place[i]);
                }
#endif
                t3d_matrix_pop(1);
            }
        }
#ifdef SCENE_PROFILE
        const uint64_t t2 = get_ticks();
#endif
        draw_actors(index, m, frame);
#ifdef SCENE_PROFILE
        const uint64_t t3 = get_ticks();
        rspq_wait();
        const uint64_t t4 = get_ticks();
        if (frame % 30 == 0)
            debugf("PROFILE attach+sky %lu us, cells %lu us, actors %lu us, then RSP/RDP %lu us\n",
                   (unsigned long)TIMER_MICROS(t1 - t0), (unsigned long)TIMER_MICROS(t2 - t1),
                   (unsigned long)TIMER_MICROS(t3 - t2), (unsigned long)TIMER_MICROS(t4 - t3));
#endif
#ifdef SCENE_MARKERS
        /* Debug: each actor's origin where the arcade's formula puts it. */
        {
            const float f = bef(pf + 84), k = 320.0f / 496.0f, crop = (384.0f * k - 240.0f) * 0.5f;
            rdpq_set_mode_fill(RGBA32(255, 0, 255, 255));
            const unsigned n = be16(act.list);
            for (unsigned i = 0; i < n; ++i) {
                const uint8_t *e = act.list + 4 + i * 52;
                const float x = bef(e + 4 + 36), y = bef(e + 4 + 40), z = bef(e + 4 + 44);
                if (z < 1) continue;
                const float sx = k * (248 + f * x / z), sy = k * (384 - center[1] + 128 - f * y / z) - crop;
                if (sx >= 1 && sx < 318 && sy >= 1 && sy < 238) rdpq_fill_rectangle(sx - 1, sy - 1, sx + 2, sy + 2);
            }
        }
#endif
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
