/* Which of a course's scenery faces are drawn from how far away (plan row 154), which of them need the depth buffer, and
 * in what order the others are drawn (row 117).
 *
 *   gcc -O3 -fopenmp tools/scene/draw_order.c -o build/draw_order -lm
 *   build/draw_order COURSE.scn COURSE.view OTHERS ORDER.out    (make game does: convert_cells.py --order)
 *   build/draw_order COURSE.scn COURSE.view OTHERS              only what is wrong in the pictures of the file as it is
 *
 * The console spends 11.5 ms of a race's frame on the depth buffer (24 December). Without it, the scenery drawn chunk by
 * chunk from far to near, as the arcade draws, is right but for a few percent of the picture: faces that hide something
 * drawn after them. Those keep it (src/render/render.c draws them last, near to far, over the others). Found here by
 * drawing the courses at 320x240 from the cameras of whole races (COURSE.view: tools/native/autopilot_race.c), a cutout
 * by the texels of its texture: through its holes the faces behind it are seen, and it hides nothing there. For every
 * face in front and every one behind it, how many pixels are wrong if the one behind is drawn over it: a face without
 * depth is wrong where it hides one with depth, a car or a face drawn after it. Each chunk's faces are first put in the
 * order that leaves least of the last, a texture set's together (or in parts, where that is worth another load); then the split that
 * costs least is a minimum cut of the graph of those pairs: 1 for a pixel drawn with depth, WRONG_COST for a wrong one,
 * LOAD_COST a picture for a texture set loaded twice, with depth and without.
 * Before all that, choose_steps: a face that adds next to nothing to any picture from a chunk's distance (STEP_FROM) is not
 * drawn at that distance: most of a wood's trees, seen from down the road, are behind others.
 * OTHERS: what the race places itself (convert_cells.py race_objects): quads, a cell number (-1: whatever the cells) and
 * 12 floats each, hidden as cars are.
 * ORDER.out: a float a chunk of the .scn (this machine's order), how much nearer than its middle it is drawn; then two
 * bytes a quad, its place in its chunk's order, or 65535 with depth; then a byte a quad, a bit for each step it is drawn at. */
#include <math.h>
#include <omp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 240, PIXELS = WIDTH * HEIGHT, DEEP = 24, WITH_DEPTH = 65535, CHUNK_BYTES = 32,
       THREADS = 8 };      /* on any machine, their sums added in turn: the same order for the same course every time */
#define WRONG_COST 45.0f
#define LEAVES 0.5f        /* a cutout wrong over a cutout, a tree over a tree, counts for less: it hardly shows */
#define LOAD_COST 120.0f
#define BLOB 16.0f         /* n wrong pixels of a face in one picture count as n (1 + n / BLOB): a patch shows, a line hardly */
/* Pixels of what would be seen through a face without depth, counted apart from the scenery's own: a board (they stand
 * for cars everywhere at once) and another object. "strict": Beginner, whose fixed objects showed as white shapes
 * through the trees, in every picture from there. */
static float CAR = 0.1f, OBJECT = 0.3f;
#define NEAREST 1.0f       /* render.c RENDER_NEAR and its far plane */
#define FARTHEST 800.0f
#define K (320.0f / 496.0f)
enum { STEPS = 4, ALL_STEPS = (1 << STEPS) - 1 };
static const float STEP_FROM[STEPS] = { -1e30f, 30, 80, 150 };   /* render.c's: a chunk's nearest point */
#define LEAST 10.0f        /* a face is left out of a step where no picture would change by more pixels than this, */
enum { TILE = 16 };        /* nor any square of this many a side, by all those left out together */
#define SAME 0.05f         /* what a pixel counts whose colour stays about the same: a tree behind a tree */
#define SIDE 4.0f          /* the pictures of choose_steps are taken this far to either side too: not every line is the autopilot's */

typedef struct { float view[12], focus, centre_y; uint32_t cells[8]; float slack; } sample_t;
typedef struct { float v[4][3]; uint16_t chunk; int unit; uint8_t decal, set, glass, cutout, steps, one_sided, rgb[3];
                 float uv[4][2]; const uint8_t *texels; uint16_t w, h, flags; } face_t;   /* texels: a cutout's, 4 bits each, 15 clear */
typedef struct { float lo[3], hi[3], ahead; int first, count; float drawn; } chunk_t;   /* drawn: in how many of the pictures */
typedef struct { float z; int face; short order, clear; } hit_t;   /* face: a quad, or -1 where a car may be, -2 another object of the
                                                                    * race; clear: a hole of its texture: drawn, nothing seen */
typedef struct { hit_t at[PIXELS][DEEP]; uint8_t n[PIXELS]; } picture_t;

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static float bef(const uint8_t *p) { const uint32_t v = be32(p); float f; memcpy(&f, &v, 4); return f; }
static uint8_t *read_all(const char *name, long *size) {
    FILE *f = fopen(name, "rb");
    if (!f) { perror(name); exit(1); }
    fseek(f, 0, SEEK_END); *size = ftell(f); rewind(f);
    uint8_t *d = malloc((size_t)*size + 1);
    if (fread(d, 1, (size_t)*size, f) != (size_t)*size) { perror(name); exit(1); }
    fclose(f);
    return d;
}

/* Whether the texture of f is clear at (s, t), as the RDP repeats it. */
static int hole(const face_t *f, float s, float t) {
    const int x = (int)floorf(s) & (2 * f->w - 1), y = (int)floorf(t) & (2 * f->h - 1);
    const int u = x < f->w ? x : f->flags & 16 ? 2 * f->w - 1 - x : x - f->w, v = y < f->h ? y : f->flags & 32 ? 2 * f->h - 1 - y : y - f->h;
    return (f->texels[v * f->w / 2 + u / 2] >> (u & 1 ? 0 : 4) & 15) == 15;
}
/* a, b, c: x, y, 1 / z, and with a texture (f) s / z, t / z. */
static void triangle(picture_t *p, const float *a, const float *b, const float *c, int face, int order, const face_t *f) {
    const float area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
    if (fabsf(area) < 1e-6f) return;
    int y0 = (int)ceilf(fminf(a[1], fminf(b[1], c[1])) - 0.5f), y1 = (int)floorf(fmaxf(a[1], fmaxf(b[1], c[1])) - 0.5f);
    int x0 = (int)ceilf(fminf(a[0], fminf(b[0], c[0])) - 0.5f), x1 = (int)floorf(fmaxf(a[0], fmaxf(b[0], c[0])) - 0.5f);
    if (y0 < 0) y0 = 0;
    if (x0 < 0) x0 = 0;
    if (y1 >= HEIGHT) y1 = HEIGHT - 1;
    if (x1 >= WIDTH) x1 = WIDTH - 1;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float px = x + 0.5f, py = y + 0.5f;
            const float v = ((px - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (py - a[1])) / area;
            const float w = ((b[0] - a[0]) * (py - a[1]) - (px - a[0]) * (b[1] - a[1])) / area, u = 1 - v - w;
            if (u < 0 || v < 0 || w < 0) continue;
            const int i = y * WIDTH + x;
            const float z = 1 / (u * a[2] + v * b[2] + w * c[2]);
            if (face < 0 && p->n[i] && p->at[i][p->n[i] - 1].face == face) {   /* of these the farthest is enough */
                if (z > p->at[i][p->n[i] - 1].z) p->at[i][p->n[i] - 1].z = z;
                continue;
            }
            if (p->n[i] >= DEEP || (p->n[i] && p->at[i][p->n[i] - 1].face == face)) continue;   /* a quad's shared edge */
            const int clear = f && hole(f, (u * a[3] + v * b[3] + w * c[3]) * z, (u * a[4] + v * b[4] + w * c[4]) * z);
            p->at[i][p->n[i]++] = (hit_t){ z, face, (short)order, (short)clear };
        }
}
/* A quad stored as tiny3d's (v0 v1 v3 v2), clipped at the near plane. */
static void quad(picture_t *p, const float v[4][3], const float m[12], float focus, float row, int face, int order, const face_t *f) {
    static const uint8_t round[4] = { 0, 1, 3, 2 };
    float e[4][5], o[8][5];
    int n = 0, ahead = 0;
    for (int i = 0; i < 4; ++i) {
        for (int a = 0; a < 3; ++a) e[i][a] = m[a] * v[i][0] + m[3 + a] * v[i][1] + m[6 + a] * v[i][2] + m[9 + a];
        for (int a = 0; a < 2; ++a) e[i][3 + a] = f ? f->uv[i][a] : 0;
        ahead += e[i][2] >= NEAREST;
    }
    if (!ahead) return;
    for (int k = 0; k < 4; ++k) {
        const float *a = e[round[k]], *b = e[round[(k + 1) & 3]];
        if (a[2] >= NEAREST) memcpy(o[n++], a, sizeof o[0]);
        if ((a[2] >= NEAREST) != (b[2] >= NEAREST)) {
            const float t = (NEAREST - a[2]) / (b[2] - a[2]);
            for (int c = 0; c < 5; ++c) o[n][c] = a[c] + (b[c] - a[c]) * t;
            ++n;
        }
    }
    float area = 0;
    for (int i = 0; i < n; ++i) { o[i][2] = 1 / o[i][2]; o[i][0] = WIDTH / 2 + focus * o[i][0] * o[i][2]; o[i][1] = row - focus * o[i][1] * o[i][2]; o[i][3] *= o[i][2]; o[i][4] *= o[i][2]; }
    for (int i = 0; i < n; ++i) { const float *a = o[i], *b = o[(i + 1) % n]; area += a[0] * b[1] - b[0] * a[1]; }
    if (f && f->one_sided && area >= 0) return;
    for (int i = 1; i + 1 < n; ++i) triangle(p, o[0], o[i], o[i + 1], face, order, f && f->texels ? f : NULL);
}

/* render.c chunk_visible. */
static int chunk_visible(const chunk_t *c, const float m[12], float focus, float centre_y, float *nearest) {
    const float kx = 264 / focus, up = (512 - centre_y + 16) / focus, down = (centre_y - 128 + 16) / focus;
    int behind = 0, left = 0, right = 0, above = 0, below = 0;
    *nearest = 1e30f;
    for (int k = 0; k < 8; ++k) {
        const float p[3] = { k & 1 ? c->hi[0] : c->lo[0], k & 2 ? c->hi[1] : c->lo[1], k & 4 ? c->hi[2] : c->lo[2] };
        float v[3];
        for (int a = 0; a < 3; ++a) v[a] = m[a] * p[0] + m[3 + a] * p[1] + m[6 + a] * p[2] + m[9 + a];
        if (v[2] < *nearest) *nearest = v[2];
        behind += v[2] < NEAREST; left += v[0] < -kx * v[2]; right += v[0] > kx * v[2];
        above += v[1] > up * v[2]; below += v[1] < -down * v[2];
    }
    return behind < 8 && left < 8 && right < 8 && above < 8 && below < 8 && *nearest < FARTHEST;
}

/* Pixels wrong by pair of faces: open addressing, the key (front << 32 | behind) + 1. */
typedef struct { uint64_t key; float n; } pair_t;
typedef struct { pair_t *at; uint32_t used, mask; } pairs_t;
static float *pair_of(pairs_t *p, uint64_t key) {
    if (p->used * 2 >= p->mask) {
        const pairs_t old = *p;
        p->mask = old.mask ? old.mask * 2 + 1 : 4095; p->used = 0;
        p->at = calloc((size_t)p->mask + 1, sizeof *p->at);
        for (uint32_t i = 0; old.at && i <= old.mask; ++i) if (old.at[i].key) *pair_of(p, old.at[i].key) = old.at[i].n;
        free(old.at);
    }
    uint32_t i = (uint32_t)((key * UINT64_C(0x9e3779b97f4a7c15)) >> 32) & p->mask;
    while (p->at[i].key && p->at[i].key != key) i = (i + 1) & p->mask;
    if (!p->at[i].key) { p->at[i].key = key; ++p->used; }
    return &p->at[i].n;
}
/* Which of two faces belongs in front. At one depth: a cutout on a solid face (skid marks; the depth test shows either),
 * then as the RDP's depth test, of a chunk's the later one drawn. */
static int nearer(const face_t *faces, float z, int f, float than_z, int than) {
    if (z < than_z * 0.998f - 0.01f || z >= than_z * 1.002f + 0.01f) return z < than_z;
    if (faces[f].cutout != faces[than].cutout && faces[f].decal == faces[than].decal) return faces[f].cutout;
    return faces[f].chunk == faces[than].chunk ? f > than : z < than_z;
}
static float patch(float n) { return n * (1 + n / BLOB); }

/* The chunks are drawn by the distance of their middle, less each one's own `ahead` (render_begin): found here. A record:
 * in a picture chunk a hides `wrong` pixels of b, and its middle is `d` farther than b's. */
typedef struct { int a, b; float d, wrong; } above_t;
static above_t *aboves;
static int naboves, room_aboves;
static int by_record(const void *a, const void *b) { return memcmp(a, b, sizeof(above_t)); }
static int by_place(const void *a, const void *b) { const float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }
/* Each chunk in turn to the `ahead` that leaves least wrong, until nothing changes. */
static void order_chunks(chunk_t *chunk, int n) {
    qsort(aboves, (size_t)naboves, sizeof *aboves, by_record);   /* the threads left them in any order */
    float (*step)[2] = malloc((size_t)(2 * naboves + 1) * sizeof *step);   /* where the sum changes, by how much */
    for (int turn = 0, moved = 1; moved && turn < 30; ++turn) {
        moved = 0;
        for (int k = 0; k < n; ++k) {
            int steps = 0;
            float now = 0, sum = 0;   /* ahead of all: wrong only over what hides it */
            for (int i = 0; i < naboves; ++i) {
                const above_t *r = &aboves[i];
                if (r->a != k && r->b != k) continue;
                if (r->d - chunk[r->a].ahead + chunk[r->b].ahead >= 0) now += r->wrong;
                step[steps][0] = r->a == k ? r->d + chunk[r->b].ahead : chunk[r->a].ahead - r->d;
                step[steps++][1] = r->a == k ? -r->wrong : r->wrong;
                if (r->a == k) sum += r->wrong;
            }
            qsort(step, (size_t)steps, sizeof *step, by_place);
            float best = now * 0.999f - 1, at = chunk[k].ahead;
            for (int i = 0; i <= steps && steps; ++i) {   /* before step i: between it and the last */
                if (sum < best && (!i || i == steps || step[i][0] > step[i - 1][0] + 0.01f)) {
                    best = sum; at = !i ? step[0][0] - 1 : i == steps ? step[i - 1][0] + 1 : (step[i - 1][0] + step[i][0]) / 2; moved = 1;
                }
                if (i < steps) sum += step[i][1];
            }
            chunk[k].ahead = at;
        }
    }
    free(step);
}

/* `list`'s n items in the order that costs least, from the one they are in: each in turn to its best place, as long as
 * that helps. An item's links are links[start[item]] to links[start[item + 1]]: another, and what is wrong with it drawn
 * after this one less what is with it before. set_of (or NULL): the texture set of each, -1 none; `load` for each run of
 * one set in the order. */
typedef struct { int item; float n; } link_t;
static const link_t *links;
static const int *start;
static void arrange(int *list, int n, int *place, const int *set_of, float load) {
    float *after = calloc((size_t)n + 1, sizeof *after);
#define SET(i) ((i) < 0 || (i) >= n ? -2 : set_of[list[i]])
    for (int i = 0; i < n; ++i) place[list[i]] = i;
    for (int turn = 0, moved = 1; moved && turn < 30; ++turn) {
        moved = 0;
        for (int i = 0; i < n; ++i) {
            const int item = list[i], set = set_of ? set_of[item] : -1;
            for (int l = start[item]; l < start[item + 1]; ++l) after[place[links[l].item]] = links[l].n * WRONG_COST;
            /* Taken out: its run gone, or the two beside it joined. */
            const int a = set_of ? SET(i - 1) : -1, b = set_of ? SET(i + 1) : -1;
            const float out = -load * ((float)(set >= 0 && a != set && b != set) + (float)(a >= 0 && a == b && a != set));
            float best = -1e-3f * (load + 1), cost;
            int to = i;
            for (int way = -1; way <= 1; way += 2) {
                cost = out;
                for (int j = i + way; j >= 0 && j < n; j += way) {
                    cost += way < 0 ? after[j] : -after[j];
                    float in = 0;
                    if (set_of) {   /* between j and the next in that way */
                        const int p = SET(j), q = SET(j + way);
                        in = load * ((float)(set >= 0 && p != set && q != set) + (float)(p >= 0 && p == q && p != set));
                    }
                    if (cost + in < best) { best = cost + in; to = j; }
                }
            }
            for (int l = start[item]; l < start[item + 1]; ++l) after[place[links[l].item]] = 0;
            if (to == i) continue;
            if (to < i) memmove(list + to + 1, list + to, (size_t)(i - to) * sizeof *list);
            else memmove(list + i, list + i + 1, (size_t)(to - i) * sizeof *list);
            list[to] = item;
            for (int k = to < i ? to : i; k <= (to < i ? i : to); ++k) place[list[k]] = k;
            moved = 1;
        }
    }
    free(after);
}
/* The links of `count` items from the pairs of faces in one chunk: item_of a face, -1 none. */
static void link_up(const pairs_t *pairs, const face_t *faces, const int *item_of, int count) {
    pairs_t net = { 0 };
    for (uint32_t i = 0; i <= pairs->mask; ++i) {
        if (!pairs->at[i].key) continue;
        const int a = item_of[(pairs->at[i].key - 1) >> 32], b = item_of[(uint32_t)(pairs->at[i].key - 1)];
        if (a < 0 || b < 0 || a == b || faces[(pairs->at[i].key - 1) >> 32].chunk != faces[(uint32_t)(pairs->at[i].key - 1)].chunk) continue;
        *pair_of(&net, ((uint64_t)a << 32 | (uint32_t)b) + 1) += pairs->at[i].n;
        *pair_of(&net, ((uint64_t)b << 32 | (uint32_t)a) + 1) -= pairs->at[i].n;
    }
    int *at = calloc((size_t)count + 2, sizeof *at);
    for (uint32_t i = 0; net.at && i <= net.mask; ++i) if (net.at[i].key) ++at[((net.at[i].key - 1) >> 32) + 2];
    for (int i = 2; i < count + 2; ++i) at[i] += at[i - 1];
    link_t *all = malloc(((size_t)net.used + 1) * sizeof *all);
    for (uint32_t i = 0; net.at && i <= net.mask; ++i)
        if (net.at[i].key) all[at[((net.at[i].key - 1) >> 32) + 1]++] = (link_t){ (int)(uint32_t)(net.at[i].key - 1), net.at[i].n };
    free(net.at); free((void *)links); free((void *)start);
    links = all; start = at;
}

/* The minimum cut (Dinic): edges in pairs, one the other's reverse. */
typedef struct { int to, next; float room; } edge_t;
static edge_t *edges;
static int nedge, *first, *depth_of, *walk;
static void edge(int a, int b, float forth, float back) {
    edges[nedge] = (edge_t){ b, first[a], forth }; first[a] = nedge++;
    edges[nedge] = (edge_t){ a, first[b], back }; first[b] = nedge++;
}
static int layers(int n, int from, int to, int *queue) {
    memset(depth_of, -1, (size_t)n * sizeof *depth_of);
    int head = 0, tail = 0;
    depth_of[queue[tail++] = from] = 0;
    while (head < tail) {
        const int a = queue[head++];
        for (int e = first[a]; e >= 0; e = edges[e].next)
            if (edges[e].room > 1e-3f && depth_of[edges[e].to] < 0) { depth_of[edges[e].to] = depth_of[a] + 1; queue[tail++] = edges[e].to; }
    }
    return depth_of[to] >= 0;
}
static float push(int a, int to, float most) {
    if (a == to) return most;
    float sent = 0;
    for (; walk[a] >= 0; walk[a] = edges[walk[a]].next) {
        edge_t *e = &edges[walk[a]];
        if (e->room <= 1e-3f || depth_of[e->to] != depth_of[a] + 1) continue;
        const float left = most - sent, got = push(e->to, to, left < e->room ? left : e->room);
        e->room -= got; e[(walk[a] & 1) ? -1 : 1].room += got; sent += got;
        if (sent >= most - 1e-3f) return sent;
    }
    return sent;
}

static int step_of(float nearest) { int s = STEPS - 1; while (nearest <= STEP_FROM[s]) --s; return s; }

/* The chunks a camera shows, farthest first. */
typedef struct { float nearest, key; int k; } drawn_t;
static int chunks_of(const sample_t *c, const float m[12], const chunk_t *chunk, const uint8_t *cells, drawn_t drawn[256]) {
    int ndrawn = 0;
    for (int cell = 0; cell < 256; ++cell) {
        if (!(c->cells[cell >> 5] >> (cell & 31) & 1)) continue;
        for (int k = be16(cells + 4 * cell), end = k + be16(cells + 4 * cell + 2); k < end && ndrawn < 256; ++k) {
            float nearest;
            if (!chunk_visible(&chunk[k], m, c->focus, c->centre_y, &nearest)) continue;
            float middle = 0;
            for (int a = 0; a < 3; ++a) {
                const float d = m[a] * (chunk[k].lo[0] + chunk[k].hi[0]) / 2 + m[3 + a] * (chunk[k].lo[1] + chunk[k].hi[1]) / 2 +
                                m[6 + a] * (chunk[k].lo[2] + chunk[k].hi[2]) / 2 + m[9 + a];
                middle += d * d;
            }
            const float key = sqrtf(middle) - chunk[k].ahead;
            int i = ndrawn++;
            for (; i && drawn[i - 1].key < key; --i) drawn[i] = drawn[i - 1];
            drawn[i] = (drawn_t){ nearest, key, k };
        }
    }
    return ndrawn;
}

/* What holds a face up is drawn wherever that face is: a palm's thin trunk adds next to nothing to a picture, but its crown
 * floats without it; so do boards without their posts. A post: tall for its width, a cutout or thin, its top at the other's foot. */
static void keep_posts(face_t *faces, int nface, const chunk_t *chunk, int nchunk) {
    typedef struct { float lo[3], hi[3], wide, tall; } box_t;
    box_t *box = malloc((size_t)nface * sizeof *box);
    int back = 0;
    for (int f = 0; f < nface; ++f) {
        box_t *b = &box[f];
        for (int a = 0; a < 3; ++a) {
            b->lo[a] = b->hi[a] = faces[f].v[0][a];
            for (int v = 1; v < 4; ++v) { b->lo[a] = fminf(b->lo[a], faces[f].v[v][a]); b->hi[a] = fmaxf(b->hi[a], faces[f].v[v][a]); }
        }
        b->wide = hypotf(b->hi[0] - b->lo[0], b->hi[2] - b->lo[2]); b->tall = b->hi[1] - b->lo[1];
    }
    for (int more = 1; more;) {      /* from the crown down, a piece of trunk at a time */
        more = 0;
        for (int f = 0; f < nface; ++f) {
            const box_t *b = &box[f];
            if (faces[f].decal || faces[f].glass || faces[f].steps == ALL_STEPS || b->tall < 1.2f * b->wide || !(faces[f].cutout || b->wide < 1.5f)) continue;
            int steps = faces[f].steps;
            for (int k = 0; k < nchunk; ++k) {
                if (chunk[k].lo[0] > b->hi[0] + 1 || chunk[k].hi[0] < b->lo[0] - 1 || chunk[k].lo[2] > b->hi[2] + 1 || chunk[k].hi[2] < b->lo[2] - 1) continue;
                for (int i = chunk[k].first; i < chunk[k].first + chunk[k].count; ++i) {
                    const box_t *a = &box[i];
                    if (i == f || faces[i].decal || !faces[i].steps || a->tall < 0.5f || a->wide > 12 || fabsf(a->lo[1] - b->hi[1]) > 0.6f || a->lo[0] > b->hi[0] + 0.5f ||
                        a->hi[0] < b->lo[0] - 0.5f || a->lo[2] > b->hi[2] + 0.5f || a->hi[2] < b->lo[2] - 0.5f) continue;
                    /* (another chunk may be a step nearer or farther) */
                    steps |= k == faces[f].chunk ? faces[i].steps : (faces[i].steps | faces[i].steps << 1 | faces[i].steps >> 1) & ALL_STEPS;
                }
            }
            if (steps != faces[f].steps) { faces[f].steps = (uint8_t)steps; more = 1; ++back; }
        }
    }
    printf("posts put back under what they hold: %d\n", back);
    free(box);
}

/* Sets every face's `steps`. In turns, as leaving one out uncovers others: what each picture shows of every face still
 * drawn, and what is missing where one left out was, both counting for more where more is missing about them, and for
 * little where a cutout of about the same colour is next behind. The last two turns only put faces back. */
static void choose_steps(face_t *faces, int nface, const chunk_t *chunk, int nchunk, const uint8_t *cells, const sample_t *samples, int count) {
    enum { TURNS = 6, LAST = TURNS - 2 };
    float (*most)[STEPS] = malloc((size_t)nface * sizeof *most);   /* in one picture, at each step */
    for (int f = 0; f < nface; ++f) faces[f].steps = ALL_STEPS;
    for (int turn = 0; turn < TURNS; ++turn) {
        memset(most, 0, (size_t)nface * sizeof *most);
#pragma omp parallel num_threads(THREADS)
        {
            picture_t *p = malloc(sizeof *p);
            float *lost = calloc((size_t)nface, sizeof *lost);
            uint8_t *step = calloc((size_t)nchunk, 1);
            int *seen = malloc(PIXELS * sizeof *seen), *under = malloc(PIXELS * sizeof *under);
            float *weight = malloc(PIXELS * sizeof *weight), missing[HEIGHT / TILE][WIDTH / TILE];
#pragma omp for schedule(dynamic, 8)
            for (int s = turn < LAST ? turn & 1 : 0; s < count; s += turn < LAST ? 2 : 1) {
                const sample_t *c = &samples[s];
                const float focus = c->focus * K, row = K * (512 - c->centre_y) - (384 * K - 240) * 0.5f;
                float m[12];
                memcpy(m, c->view, sizeof m);
                m[9] += (float)(s / 2 % 3 - 1) * SIDE;
                drawn_t drawn[256];
                const int ndrawn = chunks_of(c, m, chunk, cells, drawn);
                memset(p->n, 0, sizeof p->n);
                for (int i = 0; i < ndrawn; ++i) {
                    const chunk_t *k = &chunk[drawn[i].k];
                    step[drawn[i].k] = (uint8_t)step_of(drawn[i].nearest);
                    for (int f = k->first; f < k->first + k->count; ++f) quad(p, faces[f].v, m, focus, row, f, i, &faces[f]);
                }
                memset(missing, 0, sizeof missing);
                for (int i = 0; i < PIXELS; ++i) {
                    const hit_t *h = p->at[i];
                    struct { float z; int face; } near[DEEP];
                    int n = 0;
                    for (int j = 0; j < p->n[i]; ++j) {
                        const int f = h[j].face;
                        if (h[j].clear || faces[f].glass) continue;
                        const float z = h[j].z * (faces[f].decal ? 0.997f : 1.0f);
                        int k = n++;
                        for (; k && nearer(faces, z, f, near[k - 1].z, near[k - 1].face); --k) near[k] = near[k - 1];
                        near[k].z = z; near[k].face = f;
                    }
                    seen[i] = under[i] = -1;
                    if (!n) continue;
#define KEPT(f) (faces[f].steps >> step[faces[f].chunk] & 1)
                    const face_t *a = &faces[near[0].face], *b = NULL;   /* seen, and what would be without it */
                    int behind = 1;
                    while (behind < n && !KEPT(near[behind].face)) ++behind;
                    if (behind < n) b = &faces[near[behind].face];
                    int apart = 0;
                    for (int x = 0; b && x < 3; ++x) apart += abs(a->rgb[x] - b->rgb[x]);
                    seen[i] = near[0].face; weight[i] = b && a->cutout && b->cutout && apart < 72 ? SAME : 1;
                    if (!KEPT(seen[i])) missing[i / WIDTH / TILE][i % WIDTH / TILE] += weight[i];
                    else if (a->decal)   /* drawn only where the surface under it is */
                        for (int j = 1; j < n && under[i] < 0; ++j) if (KEPT(near[j].face) && !faces[near[j].face].decal) under[i] = near[j].face;
#undef KEPT
                }
                for (int i = 0; i < PIXELS; ++i) {
                    if (seen[i] < 0) continue;
                    const float crowd = fmaxf(1, missing[i / WIDTH / TILE][i % WIDTH / TILE] / LEAST);
                    lost[seen[i]] += weight[i] * crowd;
                    if (under[i] >= 0) lost[under[i]] += crowd;
                }
                for (int i = 0; i < ndrawn; ++i) for (int f = chunk[drawn[i].k].first; f < chunk[drawn[i].k].first + chunk[drawn[i].k].count; ++f) {
                    if (!(lost[f] > 0)) continue;
                    float *const at = &most[f][step[drawn[i].k]];
#pragma omp critical(most)
                    if (lost[f] / c->slack > *at) *at = lost[f] / c->slack;
                    lost[f] = 0;
                }
            }
            free(p); free(lost); free(step); free(seen); free(under); free(weight);
        }
        for (int f = 0; f < nface; ++f) for (int s = 0; s < STEPS && !faces[f].glass; ++s) {
            if (!(faces[f].steps >> s & 1)) { if (most[f][s] > LEAST * 1.5f) faces[f].steps |= (uint8_t)(1 << s); }
            else if (turn < LAST && most[f][s] <= LEAST && (((unsigned)f * 2654435761u >> 20) + (unsigned)(s + turn)) % 2 == 0) faces[f].steps &= (uint8_t)~(1 << s);   /* half of them a turn */
        }
    }
    keep_posts(faces, nface, chunk, nchunk);
    int left[STEPS] = { 0 };
    for (int f = 0; f < nface; ++f) for (int s = 0; s < STEPS; ++s) left[s] += faces[f].steps >> s & 1;
    printf("quads drawn, of %d: %d up to %.0f units, %d to %.0f, %d to %.0f, %d beyond\n", nface, left[0], STEP_FROM[1], left[1],
           STEP_FROM[2], left[2], STEP_FROM[3], left[3]);
    free(most);
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s SCN VIEW OTHERS [ORDER [strict]]\n", argv[0]); return 2; }
    if (argc > 5) { CAR = 0.3f; OBJECT = 4.0f; }
    long size;
    const uint8_t *file = read_all(argv[1], &size);
    const uint32_t nmat = be32(file + 4), nbatch = be32(file + 8), nchunk = be32(file + 12), nset = be32(file + 84);
    const float unit = bef(file + 16);
    const uint8_t *mats = file + 88, *batches = mats + nmat * 16, *cells = batches + nbatch * 16, *chunks = cells + 1024;
    const uint8_t *sets = chunks + nchunk * CHUNK_BYTES, *origins = sets + nset * 32;
    int nface = 0;
    for (uint32_t b = 0; b < nbatch; ++b) nface += be16(batches + 16 * b + 6);
    const uint8_t *steps = origins + nchunk * 12;
    const uint8_t *blob = file + ((88 + nmat * 16 + nbatch * 16 + 1024 + nchunk * CHUNK_BYTES + nset * 32 + nchunk * 12 + (uint32_t)nface + 15) & ~15u);
    face_t *faces = calloc((size_t)nface, sizeof *faces);
    chunk_t *chunk = calloc(nchunk, sizeof *chunk);
    uint8_t *with_depth = calloc((size_t)nface, 1);
    int nunit = 0;
#define CUTOUT(m) (be16(mats + 16 * (m) + 4) & 2)
    int at = 0;
    for (uint32_t k = 0; k < nchunk; ++k) {
        const uint8_t *c = chunks + CHUNK_BYTES * k;
        for (int a = 0; a < 3; ++a) { chunk[k].lo[a] = bef(c + 4 + 4 * a); chunk[k].hi[a] = bef(c + 16 + 4 * a); }
        chunk[k].ahead = bef(c + 28);
        chunk[k].first = at;
        for (uint32_t b = be16(c); b < (uint32_t)be16(c) + be16(c + 2); ++b) {   /* the batches are in the chunks' order */
            const uint8_t *r = batches + 16 * b, *verts = blob + be32(r + 8);
            const int kind = r[0], material = be16(r + 2), flags = be16(r + 14);
            nunit += b == be16(c) || memcmp(r, r - 16, 4) || flags != be16(r - 2);   /* kind, material or set, sides */
            for (int q = 0; q < be16(r + 6); ++q, ++at) {
                face_t *f = &faces[at];
                f->chunk = (uint16_t)k; f->unit = nunit - 1; f->decal = kind == 2 || kind == 4; f->glass = kind == 5; f->set = kind == 3 || kind == 4;
                f->steps = steps[at] & ALL_STEPS; f->one_sided = flags & 1;
                with_depth[at] = kind == 5 || !(flags & 2);
                for (int v = 0; v < 4; ++v) {
                    const int i = q * 4 + v;
                    const uint8_t *pair = verts + (i / 2) * 32, *p = pair + 8 * (i & 1);
                    for (int a = 0; a < 3; ++a) f->v[v][a] = ((int16_t)be16(p + 2 * a) + (int32_t)be32(origins + 12 * k + 4 * a)) * unit;
                    for (int a = 0; a < 2; ++a) f->uv[v][a] = (int16_t)be16(pair + 24 + 4 * (i & 1) + 2 * a) / 32.0f;
                    const int mine = f->set ? be16(sets + 32 * material + 4 + 4 * (pair[16 + 4 * (i & 1) + 3] >> 5)) : material;
                    const uint8_t *t = mats + 16 * mine;
                    if (!f->glass && CUTOUT(mine)) { f->cutout = 1; f->w = be16(t); f->h = be16(t + 2); f->flags = be16(t + 4); f->texels = blob + be32(t + 12); }
                    if (f->cutout && !v) {   /* about its colour: a middle light's by the mean of its texels' */
                        const uint8_t *ramps = blob + be32(t + 8), *lumas = ramps + 192;
                        int sum = 0, n = 0;
                        for (int i = 0; i < f->w * f->h; ++i) { const int c = f->texels[i / 2] >> (i & 1 ? 0 : 4) & 15; if (c != 15) { sum += lumas[c]; ++n; } }
                        for (int c = 0; c < 3; ++c) f->rgb[c] = (uint8_t)fminf(255, ramps[64 * c + 40] * (n ? sum / (32.0f * (float)n) : 0));
                    }
                }
            }
        }
        chunk[k].count = at - chunk[k].first;
    }

    const uint8_t *views = read_all(argv[2], &size);
    uint32_t count[2];
    memcpy(count, views + 4, 8);
    if (memcmp(views, "VIEW", 4) || size != 12 + (long)(count[0] * sizeof(sample_t) + count[1] * 48)) { fprintf(stderr, "%s: not a view file\n", argv[2]); return 1; }
    const sample_t *samples = (const sample_t *)(views + 12);
    const float (*boards)[4][3] = (const void *)(samples + count[0]);
    const float *others = (const float *)read_all(argv[3], &size);   /* 13 floats each, the first the cell */
    const int nother = (int)(size / 52);

    const int only_check = argc < 5;
    if (!only_check) choose_steps(faces, nface, chunk, (int)nchunk, cells, samples, (int)count[0]);
    float *area = calloc((size_t)nface, sizeof *area), *alone = calloc((size_t)nface, sizeof *alone);   /* wrong whatever the others' */
    pairs_t all = { 0 };
    uint32_t pictures = 0;
    for (uint32_t s = 0; s < count[0]; ++s) pictures += samples[s].slack == 1;
    for (int pass = only_check ? 2 : 0; pass < 3; ++pass) {   /* the chunks' order; the faces'; the check */
        const int check = pass == 2;
        double free_pixels = 0, depth_pixels = 0, wrong = 0, wrong_cars = 0, most = 0;
#pragma omp parallel num_threads(THREADS)
        {
            picture_t *p = malloc(sizeof *p);
            pairs_t mine = { 0 }, here = { 0 };
            float (*over_chunk)[256] = calloc(256, sizeof *over_chunk);
            float *cars = calloc((size_t)nface, sizeof *cars), *seen_area = calloc((size_t)nface, sizeof *seen_area), *alone_here = calloc((size_t)nface, sizeof *alone_here);
#pragma omp for schedule(static, 8) reduction(+ : free_pixels, depth_pixels, wrong, wrong_cars) reduction(max : most)
            for (int s = 0; s < (int)count[0]; ++s) {
                const sample_t *c = &samples[s];
                if (check && c->slack != 1) continue;
                const float focus = c->focus * K, row = K * (512 - c->centre_y) - (384 * K - 240) * 0.5f, *m = c->view;
                drawn_t drawn[256];
                const int ndrawn = chunks_of(c, m, chunk, cells, drawn);
                memset(p->n, 0, sizeof p->n);
                if (pass == 1 && c->slack == 1) for (int i = 0; i < ndrawn; ++i) {
#pragma omp atomic
                    chunk[drawn[i].k].drawn += 1;
                }
                for (int i = 0; i < ndrawn; ++i) {
                    const chunk_t *k = &chunk[drawn[i].k];
                    const int step = step_of(drawn[i].nearest);
                    for (int f = k->first; f < k->first + k->count; ++f)
                        if (faces[f].steps >> step & 1) quad(p, faces[f].v, m, focus, row, f, i, &faces[f]);
                }
                for (int b = 0; b < (int)count[1]; ++b) {
                    const float z = m[2] * boards[b][0][0] + m[5] * boards[b][0][1] + m[8] * boards[b][0][2] + m[11];
                    if (z > 3 && z < 300) quad(p, boards[b], m, focus, row, -1, 0, NULL);
                }
                for (int o = 0; o < nother; ++o) {
                    const int cell = (int)others[13 * o];
                    if (cell < 0 || c->cells[cell >> 5] >> (cell & 31) & 1) quad(p, (const void *)(others + 13 * o + 1), m, focus, row, -2, 0, NULL);
                }
                double wrong_here = 0;
                for (int i = 0; i < PIXELS; ++i) {
                    const hit_t *h = p->at[i];
                    const int n = p->n[i];
                    float behind = -1, object = -1;   /* the farthest car (or glass), other object */
                    struct { float z; int face, order; } near[DEEP];   /* the faces, nearest first */
                    int nnear = 0;
                    for (int j = 0; j < n; ++j) {
                        const int f = h[j].face;
                        if (f >= 0) *(with_depth[f] ? &depth_pixels : &free_pixels) += 1;
                        if (f >= 0 && c->slack == 1) ++seen_area[f];
                        if (h[j].clear) continue;
                        if (f == -2) { object = h[j].z; continue; }
                        if (f < 0 || faces[f].glass) { if (h[j].z > behind) behind = h[j].z; continue; }
                        const float z = h[j].z * (faces[f].decal ? 0.997f : 1.0f);
                        int k = nnear++;
                        for (; k && nearer(faces, z, f, near[k - 1].z, near[k - 1].face); --k) near[k] = near[k - 1];
                        near[k].z = z; near[k].face = f; near[k].order = h[j].order;
                    }
                    if (!nnear) continue;
                    /* What should be seen: the nearest. */
                    const int front = near[0].face;
                    const float fz = near[0].z;
                    const int car = behind > fz * 1.004f + 0.05f, hides = object > fz * 1.004f + 0.05f;
                    if (check) {   /* the nearest with depth, or the last drawn without */
                        int seen = -1;
                        for (int j = 0; j < nnear; ++j) {
                            if (with_depth[near[j].face]) { seen = j; break; }
                            if (seen < 0 || near[j].order > near[seen].order || (near[j].order == near[seen].order && near[j].face > near[seen].face)) seen = j;
                        }
                        int base = 0;   /* a decal is drawn only at a depth that is in the buffer */
                        while (base < nnear && faces[near[base].face].decal) ++base;
                        if ((!seen && faces[front].decal && with_depth[front] && base < nnear && !with_depth[near[base].face]) ||
                            (seen && (near[seen].z > fz * 1.004f + 0.02f || faces[front].decal > faces[near[seen].face].decal)) ||
                            (hides && !with_depth[front])) ++wrong_here;
                        else if (car && !with_depth[front]) ++wrong_cars;
                    } else if (!pass) {
                        for (int j = 1; j < nnear; ++j) if (near[j].order != near[0].order) ++over_chunk[near[0].order][near[j].order];
                    } else {
                        cars[front] += hides ? OBJECT : car ? CAR : 0;
                        int later = hides;   /* or a chunk sorted nearer, though behind it here: wrong whatever that has */
                        for (int j = 1; j < nnear; ++j) {
                            const int g = near[j].face;
                            later |= near[j].order > near[0].order;
                            if (near[j].z > fz * 1.004f + 0.02f || faces[g].chunk == faces[front].chunk || faces[front].decal > faces[g].decal)
                                *pair_of(&here, ((uint64_t)front << 32 | (uint32_t)g) + 1) += faces[front].cutout && faces[g].cutout ? LEAVES : 1;
                        }
                        if (later) ++*pair_of(&here, ((uint64_t)front << 32 | (uint32_t)front) + 1);
                    }
                }
                wrong += wrong_here;
                if (wrong_here > most) most = wrong_here;
                if (!pass) for (int a = 0; a < ndrawn; ++a) for (int b = 0; b < ndrawn; ++b) if (over_chunk[a][b] > 0) {
                    const above_t r = { drawn[a].k, drawn[b].k, drawn[a].key - drawn[b].key, patch(over_chunk[a][b]) / c->slack };
                    over_chunk[a][b] = 0;
#pragma omp critical(above)
                    {
                        if (naboves == room_aboves) aboves = realloc(aboves, (size_t)(room_aboves = room_aboves * 2 + 4096) * sizeof *aboves);
                        aboves[naboves++] = r;
                    }
                }
                if (pass != 1) continue;
                for (uint32_t i = 0; here.at && i <= here.mask; ++i)
                    if (here.at[i].key) { *pair_of(&mine, here.at[i].key) += patch(here.at[i].n) / c->slack; here.at[i] = (pair_t){ 0 }; }
                here.used = 0;
                for (int f = 0; f < nface; ++f) if (cars[f] > 0) {
                    alone_here[f] += patch(cars[f]) / c->slack;
                    cars[f] = 0;
                }
            }
#pragma omp for ordered schedule(static, 1)
            for (int t = 0; t < THREADS; ++t)
#pragma omp ordered
            if (pass == 1 && t == omp_get_thread_num()) {
                for (uint32_t i = 0; mine.at && i <= mine.mask; ++i) if (mine.at[i].key) *pair_of(&all, mine.at[i].key) += mine.at[i].n;
                for (int f = 0; f < nface; ++f) { area[f] += seen_area[f]; alone[f] += alone_here[f]; }
            }
            free(p); free(cars); free(seen_area); free(alone_here); free(mine.at); free(here.at);
        }
        if (!pass) { order_chunks(chunk, (int)nchunk); continue; }
        if (check) {
            int with = 0;
            for (int f = 0; f < nface; ++f) with += with_depth[f];
            printf("%s: %d of %d quads with depth; %.0f scenery pixels in one of %u pictures, %.0f%% without; wrong in one: %.0f pixels, "
                   "at most %.0f, and %.0f where a car would show\n", argv[1], with, nface, (free_pixels + depth_pixels) / pictures, pictures, 100 * free_pixels / (free_pixels + depth_pixels),
                   wrong / pictures, most, wrong_cars / pictures);
            break;
        }
        /* The order, then the cut, then both again for the faces left without depth. */
        int *place = calloc((size_t)nface, sizeof *place), *unit_place = calloc((size_t)nunit, sizeof *unit_place);
        int *item = malloc((size_t)nface * sizeof *item), *set_of = malloc((size_t)nface * sizeof *set_of);
        int *list = malloc((size_t)(nface + nunit) * sizeof *list);
        const int from = nface, to = nface + 1, units = nface + 2, nodes = units + 2 * nunit;
        int *queue = malloc((size_t)nodes * sizeof *queue);
        first = malloc((size_t)nodes * sizeof *first); depth_of = malloc((size_t)nodes * sizeof *depth_of); walk = malloc((size_t)nodes * sizeof *walk);
        edges = malloc(((size_t)all.used + (size_t)nface * 4 + (size_t)nunit) * 2 * sizeof *edges);
        float *late = malloc((size_t)nface * sizeof *late);
        for (int f = 0; f < nface; ++f) { with_depth[f] = faces[f].glass; set_of[f] = faces[f].set ? faces[f].unit : -1; }
        for (int turn = 0; turn < 3; ++turn) {
            if (!turn) {   /* first whole units */
                for (int f = 0; f < nface; ++f) item[f] = with_depth[f] ? -1 : faces[f].unit;
                link_up(&all, faces, item, nunit);
                for (int u = 0; u < nunit; ++u) list[u] = u;
                for (uint32_t k = 0; k < nchunk; ++k) {
                    if (!chunk[k].count) continue;
                    const int u0 = faces[chunk[k].first].unit, n = faces[chunk[k].first + chunk[k].count - 1].unit + 1 - u0;
                    arrange(list + u0, n, unit_place, NULL, 0);
                }
            }
            for (int f = 0; f < nface; ++f) item[f] = with_depth[f] ? -1 : f;
            link_up(&all, faces, item, nface);
            for (uint32_t k = 0; k < nchunk; ++k) {
                int n = 0, *const mine = list + chunk[k].first;
                if (!turn) {
                    int *const at = queue;
                    memcpy(at, unit_place, (size_t)nunit * sizeof *at);
                    const int u0 = chunk[k].count ? faces[chunk[k].first].unit : 0, u1 = chunk[k].count ? faces[chunk[k].first + chunk[k].count - 1].unit : -1;
                    for (int p = 0; p <= u1 - u0; ++p)
                        for (int f = chunk[k].first; f < chunk[k].first + chunk[k].count; ++f) if (at[faces[f].unit] == p) mine[n++] = f;
                } else {   /* as it was, those with depth last */
                    for (int late_ones = 0; late_ones < 2; ++late_ones) {
                        static int sorted[65536];
                        for (int f = chunk[k].first; f < chunk[k].first + chunk[k].count; ++f) sorted[place[f]] = f;
                        for (int p = 0; p < chunk[k].count; ++p) if (with_depth[sorted[p]] == late_ones) mine[n++] = sorted[p];
                    }
                }
                arrange(mine, n, place, set_of, chunk[k].drawn * LOAD_COST);
                for (int i = 0; i < n; ++i) place[mine[i]] = i;
            }
            /* The cut: a face on the source's side is drawn without depth, on the sink's with. */
            nedge = 0;
            memset(first, -1, (size_t)nodes * sizeof *first);
            memcpy(late, alone, (size_t)nface * sizeof *late);
            for (uint32_t i = 0; i <= all.mask; ++i) {
                if (!all.at[i].key) continue;
                const int f = (int)((all.at[i].key - 1) >> 32), g = (int)(uint32_t)(all.at[i].key - 1);
                const face_t *a = &faces[f], *b = &faces[g];
                if (f == g || (a->chunk == b->chunk && place[g] > place[f])) late[f] += all.at[i].n;   /* wrong without depth, whatever g has */
                else edge(f, g, all.at[i].n * WRONG_COST, a->decal && !b->decal ? all.at[i].n * WRONG_COST : 0);   /* a decal's depth test needs its base's */
            }
            for (int f = 0; f < nface; ++f) {
                edge(from, f, area[f], 0);
                edge(f, to, faces[f].glass ? 1e30f : late[f] * WRONG_COST, 0);
                /* A texture set's nodes: the first on the source's side if any of its faces is, the second on the sink's. */
                if (faces[f].set) { edge(f, units + 2 * faces[f].unit, 1e30f, 0); edge(units + 2 * faces[f].unit + 1, f, 1e30f, 0); }
            }
            for (int f = 0; f < nface; ++f)
                if (faces[f].set && (!f || faces[f - 1].unit != faces[f].unit))
                    edge(units + 2 * faces[f].unit, units + 2 * faces[f].unit + 1, chunk[faces[f].chunk].drawn * LOAD_COST, 0);
            while (layers(nodes, from, to, queue)) { memcpy(walk, first, (size_t)nodes * sizeof *walk); push(from, to, 1e30f); }
            for (int f = 0; f < nface; ++f) with_depth[f] = depth_of[f] < 0 || !faces[f].steps;   /* never drawn: out of the order's way */
        }
        uint16_t *order = malloc((size_t)nface * sizeof *order);
        for (int f = 0; f < nface; ++f) order[f] = with_depth[f] ? WITH_DEPTH : (uint16_t)place[f];
        FILE *out = fopen(argv[4], "wb");
        for (uint32_t k = 0; out && k < nchunk; ++k) fwrite(&chunk[k].ahead, 4, 1, out);
        uint8_t *at_steps = malloc((size_t)nface);
        for (int f = 0; f < nface; ++f) at_steps[f] = faces[f].steps;
        if (!out || fwrite(order, sizeof *order, (size_t)nface, out) != (size_t)nface || fwrite(at_steps, 1, (size_t)nface, out) != (size_t)nface || fclose(out)) { perror(argv[4]); return 1; }
        break;   /* the check is of the file made with it: the order in a chunk is the file's */
    }
    return 0;
}
