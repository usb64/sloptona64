/* A course cinematic (game/cinematic.h), as the scene viewer (scene/main.c)
 * plays it: the camera path in memory, the objects streamed from the ROM. */
#include <libdragon.h>
#include <string.h>
#include "cinematic.h"

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static float bef(const uint8_t *p) { uint32_t v = be32(p); float f; memcpy(&f, &v, 4); return f; }

/* The camera path: per frame 12 floats, 8 bitmap words, sky scroll, focus. */
static uint8_t *path;
static uint32_t path_frames;
/* The object stream (AFR2): an offset per frame, then per frame its objects. */
static FILE *objects_file;
static uint32_t objects_frames, *objects_offsets;
static uint8_t objects_raw[4 + RENDER_MAX_OBJECTS * 52];
static uint32_t cells[8];

int cinematic_open(const char *camera_path, const char *objects) {
    cinematic_close();
    int size;
    path = asset_load(camera_path, &size);
    if (!path || memcmp(path, "CAM3", 4)) { debugf("CINEMATIC %s: not a camera path\n", camera_path); return 0; }
    path_frames = be32(path + 4);
    objects_file = fopen(objects, "rb");
    if (!objects_file) { debugf("CINEMATIC %s missing\n", objects); return 0; }
    uint8_t h[24];
    fread(h, 1, 24, objects_file);
    if (memcmp(h, "AFR2", 4)) { debugf("CINEMATIC %s: not an object stream\n", objects); return 0; }
    objects_frames = be32(h + 4);
    objects_offsets = malloc(objects_frames * 4);
    fread(objects_offsets, 4, objects_frames, objects_file);   /* big-endian, as the CPU */
    return 1;
}

void cinematic_close(void) {
    free(path); path = NULL;
    if (objects_file) fclose(objects_file);
    objects_file = NULL;
    free(objects_offsets); objects_offsets = NULL;
    path_frames = objects_frames = 0;
}

uint32_t cinematic_frames(void) { return path_frames; }

static unsigned read_objects(uint32_t index, render_object_t *objects) {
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

void cinematic_frame(uint32_t index, render_frame_t *f, render_object_t *objects) {
    if (index >= path_frames) index = path_frames - 1;
    const uint8_t *pf = path + 12 + index * 88;
    memset(f, 0, sizeof *f);
    for (int i = 0; i < 12; ++i) f->view[i] = bef(pf + 4 * i);
    for (int w = 0; w < 8; ++w) cells[w] = be32(pf + 48 + 4 * w);
    f->cells = cells;
    f->sky_heading5 = be16(pf + 80); f->sky_scroll = be16(pf + 82);
    f->focus = bef(pf + 84); f->centre_y = 270.0f;
    f->objects = objects;
    f->object_count = read_objects(index, objects);
}
