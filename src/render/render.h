#ifndef SLOPTONA64_RENDER_H
#define SLOPTONA64_RENDER_H
/* The renderer: a course's scenery cells, the sky and the frame's objects,
 * as the arcade's camera sees them (src/render/render.c). */
#include <stdint.h>

/* The pit crew alone draws up to 108 (6 figures x 16 parts, 12 items) after the cars: at 64 a figure lost its
 * last parts (the legs), then all of it (#11). */
#define RENDER_MAX_OBJECTS 256

/* The arcade's 496x384 fitted whole into the title-safe area (16..304 x 12..228): screen = RENDER_FIT_X/Y +
 * RENDER_FIT * arcade (tools/scene/convert_title.py FG): the 2D screens' layout, and render_frame_t.fit. */
#define RENDER_FIT (216.0f / 384.0f)
enum { RENDER_FIT_X = 20, RENDER_FIT_Y = 12 };

/* An object to draw: an actor mesh (tools/scene/convert_actors.py) and its
 * object-to-view matrix, column-major 3x4 (view[a] = sum_c m[c*3+a] p[c] + m[9+a]). */
typedef struct {
    uint16_t mesh;
    uint8_t light;              /* 0: the race's light; 1..2: the frame's lights[light - 1]; 3: the race's light,
                                 * coloured once (an object standing in the world: its colours need not follow the view) */
    uint8_t scroll;             /* 1: its texture shifted by the frame's reflection (the cars' windows); 2: the same,
                                 * reflecting the open sky (in weather its texture shows the weather's sky) */
    uint8_t anim, frame;        /* anim 1: an animated mesh (convert_actors.py OUT.anm), drawn at `frame` */
    float radius;               /* an animated mesh's, about its model's origin, as drawn: left out off the screen and
                                 * where it is a few pixels tall (0: not tested) */
    float matrix[12];
} render_object_t;

/* GLOW: a soft disc of light in the object's x-y plane (a billboard when its matrix has the view's axes), depth-tested
 * against the scenery: a lamp's glow. The others lie flat on the ground, drawn over it. */
enum { RENDER_POOL_HEADLIGHTS, RENDER_POOL_LAMP, RENDER_POOL_GLOW };
#define RENDER_POOL_BEND 7.0f     /* a car's headlights bend with the road this far ahead, */
#define RENDER_POOL_END 20.0f     /* and end here */
typedef struct {
    uint8_t kind;
    float bend, end, bank;      /* headlights: the road's height at the bend and the end, over the frame's origin, and its
                                 * rise a unit along the frame's +x */
    float matrix[12];
    float car[12];              /* headlights: the car's body to view (its lamps are on it) */
} render_pool_t;

/* The rain's tornado: its foot in the world, 0..1 how much of it there is, its age in seconds (its turning and swaying). */
typedef struct { float at[3], strength, age; } render_tornado_t;
/* The mist behind a fast car in the rain: the car's place on the road and the way it goes (level, one unit), in the world; 0..1. */
typedef struct { float at[3], dir[3], strength; } render_spray_t;

typedef struct {
    float view[12];             /* world to view, column-major 3x4 */
    float focus;                /* the projection's focus, in the arcade's 496x384 pixels */
    float centre_y;             /* the window's centre row as the arcade has it (270 in the race) */
    uint8_t fit;                /* 0: the arcade's screen scaled by 320/496, cropped to 240 rows (the race);
                                 * 1: as RENDER_FIT (a 3D picture over a 2D screen fitted to the title-safe area);
                                 * 2: 320/496 across, 240/384 down (the arcade's monitor: the transmission screen) */
#define RENDER_SPLIT_X 0.85f    /* a half's picture over the whole one's, across and down */
#define RENDER_SPLIT_Y 0.75f
    uint8_t half;               /* 0: the whole picture; two drivers (fit 0): 1 the top half, then 2 the bottom half of the
                                 * same picture, a render_begin each before the one render_end */
    const uint32_t *cells;      /* the draw bitmap of the 256 scenery cells (8 words, cell = word*32+bit) */
    const uint32_t *ahead_cells; /* the cells of the view about a second on (8 words; NULL: none): read in the frame's
                                 * waits, after its own not yet loaded, into spare room */
    uint8_t all_depth;          /* a camera the scenery's draw order was not made for (tools/scene/draw_order.c): all of it with
                                 * the depth buffer; the cells are read again where this changes */
    uint8_t frustum_cells;      /* load only the cells with a chunk in view (the free camera names every cell) */
    const uint32_t *far_cells;  /* with frustum_cells: the cells drawn out to the full distance, the arcade's own for this
                                 * place; the others only to RENDER_FREE_FAR (NULL: every cell to the full distance) */
    uint16_t sky_heading5;      /* the sky's horizontal scroll: heading >> 5 (0..2047) */
    uint16_t sky_scroll;        /* the sky's vertical scroll (0..1023) */
    const render_object_t *objects;
    unsigned object_count;
    const float *light;         /* the race's light, a world direction (the arcade's in a tunnel); NULL: by day, outside */
    float lights[2][3];         /* view-space lights for objects that name one (the transmission screen's cars) */
    /* 2D drawn in place of the sky, under the 3D (the transmission screen's art), or NULL. */
    void (*background)(void *arg);
    void *background_arg;
    /* 2D drawn over the 3D inside the frame's command block (the HUD), or NULL. */
    void (*overlay)(void *arg);
    void *overlay_arg;
    /* The cars' window reflection (upstream reflection.h): offsets to the s and t texture coordinates of the objects
     * with scroll set, in the arcade's units (1/8 texel, wrapping at 16 bits). */
    uint16_t reflection_s, reflection_t;
    uint8_t glazing;            /* the glass of Beginner's stands (convert_cells.py "glaze"): its texture moved this many
                                 * texels along t, 0..63 */
    /* Light on the ground (night): per pool its kind and its frame to view (column-major 3x4, as an object's),
     * the ground at y = 0, the pool's axis along +z from the origin (a car's headlights) or round about it (a
     * lamp). Drawn over the scenery, under the objects. */
    const render_pool_t *pools;
    unsigned pool_count;
    const render_tornado_t *tornado;   /* NULL: none */
    const render_spray_t *sprays;      /* rain: what the cars throw up (render_raining) */
    unsigned spray_count;
    float ground[6];            /* rain: a point of the road at the player's car and the road's up there, in the world: the
                                 * drops splash on that plane (all 0: not known) */
} render_frame_t;

/* Set the display up (320x240, 16-bit, three buffers) and load the actor
 * meshes (.act). Needs the Expansion Pak. */
void render_init(const char *actors);
/* Memory for pictures up to width x height (at least 320x240): before render_init, or between frames with no course
 * loaded. Expert has little to spare for more than 320x240's: only while it is used. The buffers have an RDRAM bank to
 * themselves (plan row 75) surely only when it is set before render_init. */
void render_room(unsigned width, unsigned height);
/* Called between the long pieces of a frame's work (an object's instance made, a scenery cell read), outside any
 * block being recorded (NULL: nothing): the sound's top-up. */
void render_set_idle(void (*fn)(void));
/* The function above called, where a load outside the renderer has pieces of its own. */
void render_idle(void);
/* Called again and again while render_begin waits for the RDP to finish an older frame or for a free framebuffer
 * (NULL: it just waits), outside any recorded block: the game's ticks, so the CPU works while the RDP draws. Its
 * time counts in render_counts' wait_ticks: the caller takes it out. */
void render_set_wait(void (*fn)(void));
/* Load another set of actor meshes (.act) in place of the current one (NULL: none). */
void render_actors(const char *actors);
/* A frame of 2D only (title screens): attached, nothing drawn yet; the caller draws with rdpq, then render_end. */
void render_begin_2d(void);
/* Load a course's scenery (.scn) and sky (.sky), in place of the last one's (scene NULL: none). */
void render_course(const char *scene, const char *sky);
/* The weather for the courses and actors loaded after it (their colours are made as they load): RENDER_CLEAR the
 * arcade's, RENDER_NIGHT (and its light pools), RENDER_SNOW and RENDER_RAIN (and what falls by the camera),
 * RENDER_AUTUMN (a low sun, leaves falling by the trees). Saved: a new one goes at the end. */
enum { RENDER_CLEAR, RENDER_NIGHT, RENDER_SNOW, RENDER_RAIN, RENDER_AUTUMN, RENDER_WEATHERS };
void render_set_weather(int w);
extern int render_weather;   /* what it was set to; read only */
/* Whether the last frame's camera was in one of the arcade's tunnels (snow, rain and autumn): nothing falls there. */
int render_sheltered(void);
/* What falls (and the cars' spray): RENDER_FALL_HELD draws it standing still (the pause), RENDER_FALL_OFF not at all
 * (the results). */
enum { RENDER_FALL, RENDER_FALL_HELD, RENDER_FALL_OFF };
void render_set_fall(int how);
int render_fall(void);
/* 1 in the rain, where it falls: a frame's sprays and ground are drawn. */
int render_raining(void);
/* The scenery's 64-texel textures halved along one axis at the next course load (1) or full (0, the default). */
void render_set_small_textures(int on);
/* Draw a frame's 3D part; the caller may draw 2D after it, then render_end. */
void render_begin(const render_frame_t *frame);
void render_end(void);
/* Options for measuring on a console (the game's report, docs/hardware.md):
 * each leaves out or simplifies one cost. */
typedef struct {
    uint8_t no_scenery, no_objects, no_sky, no_zbuf, point_filter;
    uint8_t pass_timing;        /* time the RDP's passes (render_pass_times); costs a sync per pass */
    uint8_t no_textures;        /* scenery and cars flat-shaded: what texture loads cost */
    uint8_t one_texture;        /* textured as usual, but no 3D texture's texels loaded after the first: what those
                                 * loads cost (the most grouping them could save; the picture is wrong on purpose).
                                 * 1: everything, 2: the scenery only, 3: the objects only */
    uint8_t half_screen;        /* draw only the left 160 columns: what pixel fill costs; 2: one pixel, what the rest costs */
    uint8_t old_sky;            /* the panorama drawn with rdpq_tex_blit, as before plan row 50 (the benchmark's
                                 * comparison) */
    uint8_t all_anim;           /* the moving scenery's parts drawn at every distance, as before plan row 51 */
    uint8_t tri_list;           /* the objects' triangles sent one command each, as before plan row 57 (strips) */
    uint8_t rain_fog;           /* rain's fog: 0 the RDP's own (plan row 87), 1 the two sheets it was, 2 none */
    uint16_t far_from;          /* scenery chunks this far or farther drawn as those beyond 150, their farthest step
                                 * (render.c's STEP_FROM, plan row 154; 0: as built; Potato's 70, row 61) */
    uint8_t small_tri;          /* the scenery's triangles too small to see left out (plan row 102): 0 those under a
                                 * pixel, as built; 1 none; n those of less than 2^(n-1) / 32 of a pixel (6 the default's,
                                 * 7 two pixels, 8 four) */
    uint8_t no_fall;            /* snow, rain and autumn: their colours alone, nothing falling */
    float fog_from, fog_to;     /* fog_to > 0 (with no_sky): one sky colour and everything fading into it between these
                                 * distances, by the RDP at no cost (the potato picture, plan row 103) */
    uint8_t no_submit;          /* objects prepared (lit, coloured, their matrices) but not sent to the RSP: what
                                 * sending them costs (the RSP, the RDP, the CPU blocked on a full queue) apart from
                                 * the CPU's own work on them */
    uint8_t direct;             /* a frame's commands written straight to the RSP's queue, as before plan row 70: the
                                 * CPU held to the RSP's pace (the benchmark's comparison) */
    uint8_t objects_last;       /* every object after the scenery, as before plan row 76 (the benchmark's comparison) */
    uint8_t all_depth;          /* the scenery all with the depth buffer, as before plan row 117 (the benchmark's comparison) */
    uint8_t no_zones;           /* the scenery hidden from a square of the course drawn there too, and with depth, as before plan row 181 */
    uint8_t whole_chunks;       /* a chunk's faces beside the picture sent to the RSP as well, as before plan row 167 */
    uint8_t whole_ground;       /* the panorama's ground drawn all the way down, as before plan row 134 (the benchmark's comparison) */
    uint8_t cpu_light;          /* the cars' faces lit by the CPU, as before plan row 133 (the benchmark's comparison) */
    uint8_t cull;               /* objects: the faces turned away are not drawn */
    uint8_t cull_scenery;       /* every scenery face culled from behind, two-sided ones too (the benchmark: what
                                 * #24 could save at most; two-sided faces seen from behind go missing) */
    uint8_t guard_band;         /* tiny3d's guard band, 1..15 (0: its default, 2): larger clips fewer triangles */
    float far;                  /* projection far plane and scenery draw distance (0: the default, 800) */
    float near;                 /* near plane (0: the default) */
} render_options_t;
void render_set_options(const render_options_t *options);
/* The picture's size (at most render_room's; 320x240 at the start), stretched over the whole screen; interlaced over
 * 240 lines. */
void render_resolution(unsigned width, unsigned height);
/* 1: everything render_begin draws in 3D, and its sky, left and right changed over. Before the course and the cars load; it
 * costs a frame nothing. */
void render_set_mirror(int on);
/* 1: the video hardware stretches it without smoothing, each pixel a block (the options' point_filter is the textures'). */
void render_sharp(int on);
/* Where the picture lies on the screen, in its 640ths and 480ths: moved right by x and down by y, wider by w and taller by
 * h on each side. The video hardware stretches the finished picture, as other games' screen adjust: the pixels drawn stay as many, it costs a frame nothing. */
typedef struct { int8_t x, y, w, h; } render_fit_t;
void render_fit(const render_fit_t *f);

/* What the last render_begin drew, and the CPU time it spent waiting (for a
 * free frame buffer, for the RSP to finish a frame in flight). */
typedef struct {
    unsigned chunks, static_tris, objects;
    unsigned skipped;           /* cells and objects left out for lack of memory */
    uint64_t wait_ticks;
    uint64_t cpu_ticks[4];      /* the CPU's time without waits: frame start and sky, scenery, objects, overlay */
} render_counts_t;
void render_counts(render_counts_t *counts);

/* With pass_timing: the RDP's average time per frame, in ms, since the last
 * call, in each pass: sky (with the clears), scenery, cars, the frame block
 * (specular scenery, HUD), the rest (the report, the frame's end). Returns
 * the frames averaged (0: none yet). */
enum { RENDER_PASSES = 5 };
unsigned render_pass_times(float ms[RENDER_PASSES]);

/* Between frames: the cells and object instances the last frame did not draw out of memory (before a large load);
 * all: every one (drawn again from the ROM as the next frames need them). */
void render_trim(int all);

/* Cells drawn by the last render_begin. */
unsigned render_cells_drawn(void);
/* Scenery cells read from the ROM so far, and those in memory now with their bytes. */
unsigned render_cell_loads(void);
/* Of those, the ones read ahead of their need (render_frame_t.ahead_cells). */
unsigned render_ahead_loads(void);
unsigned render_cells_resident(uint32_t *bytes);
#endif
