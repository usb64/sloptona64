/* sloptona64 scene viewer: the Beginner course's intro cinematic as the
 * arcade drew it, through the renderer (src/render/render.h): its camera path
 * (tools/scene/camera_path.py) and every object it drew, frame by frame
 * (tools/scene/convert_actors.py), from your ROM set.
 *
 * SCENE_HOLD=N (make scenehold HOLD=N) holds the view of trace frame N, which
 * the arcade shows at frame N + 1, for comparisons; SCENE_PROFILE logs the
 * time of a frame's submission and of the RSP/RDP after it. */
#include <libdragon.h>
#include <string.h>
#include "render.h"

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static float bef(const uint8_t *p) { uint32_t v = be32(p); float f; memcpy(&f, &v, 4); return f; }

/* The camera path: per frame 12 floats, 8 bitmap words, sky scroll, focus. */
static uint8_t *path;
static uint32_t path_frames, path_first;
static const uint8_t *path_frame(uint32_t i) { return path + 12 + i * 88; }

/* The object stream (AFR2): an offset per frame, then per frame its objects. */
static FILE *objects_file;
static uint32_t objects_frames, *objects_offsets;
static uint8_t objects_raw[4 + RENDER_MAX_OBJECTS * 52];
static render_object_t objects[RENDER_MAX_OBJECTS];

static unsigned read_objects(uint32_t index) {
    if (index >= objects_frames) return 0;
    fseek(objects_file, objects_offsets[index], SEEK_SET);
    fread(objects_raw, 1, 4, objects_file);
    unsigned count = be16(objects_raw);
    if (count > RENDER_MAX_OBJECTS) count = RENDER_MAX_OBJECTS;
    fread(objects_raw + 4, 52, count, objects_file);
    for (unsigned k = 0; k < count; ++k) {
        const uint8_t *e = objects_raw + 4 + k * 52;
        objects[k].mesh = be16(e); objects[k].light = 0;
        for (int i = 0; i < 12; ++i) objects[k].matrix[i] = bef(e + 4 + 4 * i);
    }
    return count;
}

int main(void) {
    debug_init_isviewer();
    debug_init_usblog();
    dfs_init(DFS_DEFAULT_LOCATION);
    render_init("rom:/intro0.act");
    render_course("rom:/course0.scn", "rom:/sky0.sky");

    int size;
    path = asset_load("rom:/intro0.cam", &size);
    assertf(path && !memcmp(path, "CAM3", 4), "intro0.cam: not a camera path");
    path_frames = be32(path + 4); path_first = be32(path + 8);
    objects_file = fopen("rom:/intro0.afr", "rb");
    assertf(objects_file, "intro0.afr missing");
    uint8_t h[24];
    fread(h, 1, 24, objects_file);
    assertf(!memcmp(h, "AFR2", 4), "intro0.afr: not an object stream");
    objects_frames = be32(h + 4);
    objects_offsets = malloc(objects_frames * 4);
    fread(objects_offsets, 4, objects_frames, objects_file);   /* big-endian, as the CPU */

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
        render_frame_t f = { .focus = bef(pf + 84), .centre_y = 270.0f,
                             .sky_heading5 = be16(pf + 80), .sky_scroll = be16(pf + 82),
                             .objects = objects, .object_count = read_objects(index) };
#ifdef SCENE_NO_OBJECTS
        f.object_count = 0;
#endif
#ifdef SCENE_NO_CELLS
        static const uint32_t no_cells[8];
#endif
        uint32_t cells[8];
        for (int i = 0; i < 12; ++i) f.view[i] = bef(pf + 4 * i);
        for (int w = 0; w < 8; ++w) cells[w] = be32(pf + 48 + 4 * w);
        f.cells = cells;
#ifdef SCENE_NO_CELLS
        f.cells = no_cells;
#endif
#ifdef SCENE_PROFILE
        const uint64_t t0 = get_ticks();
#endif
        render_begin(&f);
#ifdef SCENE_PROFILE
        const uint64_t t1 = get_ticks();
        rspq_wait();
#ifdef RENDER_STATS
        extern unsigned render_stat_batches, render_stat_tris, render_stat_uploads;
        extern uint64_t render_stat_time[4];
        if (frame % 30 == 0) debugf("STATS actors: matrix+light %lu us, colours+palettes %lu us, submission %lu us\n",
            (unsigned long)TIMER_MICROS(render_stat_time[0]), (unsigned long)TIMER_MICROS(render_stat_time[1]),
            (unsigned long)TIMER_MICROS(render_stat_time[2]));
        render_stat_time[0] = render_stat_time[1] = render_stat_time[2] = 0;
        if (frame % 30 == 0) debugf("STATS batches %u, triangles %u, texture uploads %u\n", render_stat_batches,
                                    render_stat_tris, render_stat_uploads);
        render_stat_batches = render_stat_tris = render_stat_uploads = 0;
#endif
        if (frame % 30 == 0)
            debugf("PROFILE submit %lu us, then RSP/RDP %lu us\n", (unsigned long)TIMER_MICROS(t1 - t0),
                   (unsigned long)TIMER_MICROS(get_ticks() - t1));
#endif
        render_end();
        ++window_frames;
        if (TIMER_MICROS(get_ticks() - window_start) >= 2000000) {
            const double s = TIMER_MICROS(get_ticks() - window_start) / 1e6;
            debugf("SCENE frame %lu: %.1f fps, %u cells visible\n", (unsigned long)(path_first + index),
                   window_frames / s, render_cells_drawn());
            window_frames = 0; window_start = get_ticks();
        }
#ifdef SCENE_HOLD
        if (frame == 20) { rspq_wait(); debugf("SCENE HOLD %d drawn\n", SCENE_HOLD); }
#endif
    }
}
