/* A recorded stretch of the arcade's attract: game/cinematic.h. */
#include <libdragon.h>
#include <string.h>
#include <math.h>
#include "cinematic.h"

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static float bef(const uint8_t *p) { uint32_t v = be32(p); float f; memcpy(&f, &v, 4); return f; }

enum { CAM_RECORD = 92, AFR_RECORD = 34 };

/* The camera path (CAM4), in memory. */
static uint8_t *path;
static uint32_t path_frames;
static uint32_t cells[8];

/* The object stream (AFR3), read in order: the decoded values of the frame last read, per slot. */
static const char *objects_name;
static FILE *objects_file;
static uint32_t objects_frames, next_frame;
static unsigned slots;
static struct { uint16_t mesh; uint8_t exp, glass; int32_t v[12]; } slot[RENDER_MAX_OBJECTS];
static uint8_t raw[AFR_RECORD];

static int objects_rewind(void) {
    if (objects_file) fclose(objects_file);
    objects_file = asset_fopen(objects_name, NULL);
    if (!objects_file) return 0;
    uint8_t h[16];
    if (fread(h, 1, 16, objects_file) != 16 || memcmp(h, "AFR3", 4)) { fclose(objects_file); objects_file = NULL; return 0; }
    objects_frames = be32(h + 4);
    next_frame = 0;
    slots = 0;
    return 1;
}

int cinematic_open(const char *camera_path, const char *objects) {
    cinematic_close();
    int size;
    path = asset_load(camera_path, &size);
    if (!path || memcmp(path, "CAM4", 4)) { debugf("CINEMATIC %s: not a camera path (CAM4)\n", camera_path); return 0; }
    path_frames = be32(path + 4);
    objects_name = objects;
    if (!objects_rewind()) { debugf("CINEMATIC %s: not an object stream (AFR3)\n", objects); return 0; }
    return 1;
}

void cinematic_close(void) {
    free(path); path = NULL;
    if (objects_file) fclose(objects_file);
    objects_file = NULL;
    path_frames = objects_frames = 0;
}

uint32_t cinematic_frames(void) { return path_frames; }

unsigned cinematic_phase(uint32_t index) {
    if (!path || !path_frames) return 0;
    if (index >= path_frames) index = path_frames - 1;
    return path[12 + index * CAM_RECORD + 88];
}

/* Decode one frame into the slots. */
static int decode_frame(void) {
    uint8_t c[2];
    if (fread(c, 1, 2, objects_file) != 2) return 0;
    unsigned count = be16(c), kept = 0;
    for (unsigned k = 0; k < count; ++k) {
        if (fread(raw, 1, AFR_RECORD, objects_file) != AFR_RECORD) return 0;
        if (k >= RENDER_MAX_OBJECTS) continue;
        const uint16_t word = be16(raw);
        const int delta = (word & 0x8000) && k < slots && slot[k].mesh == (word & 0x7fff) && slot[k].exp == raw[2];
        slot[k].mesh = word & 0x7fff;
        slot[k].exp = raw[2];
        slot[k].glass = raw[3];
        for (int i = 0; i < 9; ++i) {
            const int32_t d = (int16_t)be16(raw + 4 + 2 * i);
            slot[k].v[i] = delta ? slot[k].v[i] + d : d;
        }
        for (int i = 0; i < 3; ++i) {
            const int32_t d = (int32_t)be32(raw + 22 + 4 * i);
            slot[k].v[9 + i] = delta ? slot[k].v[9 + i] + d : d;
        }
        ++kept;
    }
    slots = kept;
    return 1;
}

void cinematic_frame(uint32_t index, render_frame_t *f, render_object_t *objects) {
    if (index >= path_frames) index = path_frames - 1;
    const uint8_t *pf = path + 12 + index * CAM_RECORD;
    memset(f, 0, sizeof *f);
    for (int i = 0; i < 12; ++i) f->view[i] = bef(pf + 4 * i);
    for (int w = 0; w < 8; ++w) cells[w] = be32(pf + 48 + 4 * w);
    f->cells = cells;
    f->sky_heading5 = be16(pf + 80); f->sky_scroll = be16(pf + 82);
    f->focus = bef(pf + 84); f->centre_y = 270.0f;
    /* The windows' reflection (reflection.h), which the trace lacks, from the camera: the heading its yaw, the
     * phase run by its speed (speed index about 225 x its travel a tick, as measured in a race). */
    static uint16_t phase;
    static uint32_t phase_at;
    if (index < phase_at) phase = 0, phase_at = index;
    float travel = 0;
    if (index) {
        const uint8_t *pp = pf - CAM_RECORD;
        for (int q = 0; q < 3; ++q) {   /* the eye's move: world = -R^T t, per frame */
            float d = 0;
            for (int i = 0; i < 3; ++i) d += bef(pp + 4 * (3 * q + i)) * bef(pp + 36 + 4 * i) - f->view[3 * q + i] * f->view[9 + i];
            travel += d * d;
        }
        travel = sqrtf(travel);
    }
    const uint32_t speed = travel < 2.0f ? (uint32_t)(travel * 225.0f) : 0;   /* a cut: no run */
    for (; phase_at < index; ++phase_at) phase = (uint16_t)(phase + ((phase_at + 1) % 8 == 0) - (speed >> 6));
    const int16_t heading = (int16_t)lrintf(atan2f(f->view[2], f->view[8]) * 10430.378f);
    f->reflection_t = (uint16_t)(((uint32_t)(int32_t)heading >> 4) & 32767);
    f->reflection_s = phase & 32767;   /* as the race's (race.c): the phase runs down the windows */
    f->objects = objects;
    /* The objects: frames are read in order (the stream is compressed); an earlier frame starts it again. */
    if (objects_file && index < objects_frames) {
        if (index + 1 < next_frame && !objects_rewind()) return;
        while (next_frame <= index && decode_frame()) ++next_frame;
    }
    for (unsigned k = 0; k < slots; ++k) {
        objects[k].mesh = slot[k].mesh;
        objects[k].light = 0;
        objects[k].anim = 0;
        objects[k].scroll = slot[k].glass ? 2 : 0;
        const float unit = 1.0f / (float)(1u << slot[k].exp);
        for (int i = 0; i < 9; ++i) objects[k].matrix[i] = slot[k].v[i] * unit;
        for (int i = 9; i < 12; ++i) objects[k].matrix[i] = slot[k].v[i] * (1.0f / 64.0f);
    }
    f->object_count = slots;
}
