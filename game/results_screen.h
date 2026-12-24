#ifndef SLOPTONA64_RESULTS_SCREEN_H
#define SLOPTONA64_RESULTS_SCREEN_H
/* After the finish (game/results_screen.c): the podium's 2D screen and the results, upstream's logic
 * (include/podium.h, include/result_actor.h, code/gameplay/results.c) on the arcade's art
 * (tools/scene/convert_results.py). */
#include <stdint.h>
#include "result_actor.h"

int results_art_load(void);
void results_art_free(void);

/* The podium (a top-three finish): its timer from the photo on (the victory lap before it: main.c run_victory). */
typedef struct {
    int32_t timer;   /* upstream's podium timer: 1600 at the entry, results once below 0 */
} podium_screen_t;
void podium_screen_start(podium_screen_t *p);
/* The banner over the victory lap at its tick `k`, sliding in from below; its art (podium.t2d) loaded before. */
int podium_banner_load(void);
void podium_banner_draw(int32_t k);
void podium_banner_free(void);
/* One tick: 1 while the podium runs, 0 once the results follow. */
int podium_screen_tick(podium_screen_t *p);
/* The frame, into the attached (2D) frame. */
void podium_screen_draw(const podium_screen_t *p);

typedef struct {
    unsigned rank, mode, show_labels, after_podium, phase;
    unsigned quiet;     /* set after results_start: 1 no announcer, 2 no GAME OVER tune either (two drivers' results) */
    uint32_t clock, timer, penalty, announcement;
    int16_t best, scroll;
    nm_result_playback_t playback;
} results_t;
/* The results' entry (phase 25). after_podium: drawn on the podium's background, else over the race. */
void results_start(results_t *r, unsigned rank, uint32_t clock, int16_t best, int after_podium);
void results_game_over(results_t *r);   /* a time trial without a place: GAME OVER at once, alone */
/* One tick (phase 26): 1 while they run, 0 once over (phase 29: the name entry, the attract for now).
 * start_held: START held skips the GAME OVER letters' flight, as on the arcade. */
int results_tick(results_t *r, int start_held);
/* Nonzero: the results stop with GAME OVER at rest (screenshots, GAME_RESULTS_HOLD). */
extern int results_hold;
/* The frame's results, over what is drawn already (the race, or nothing: the podium's background is drawn
 * here then). half: 0, or a driver's half of the picture (render_frame_t.half). */
void results_draw(const results_t *r, unsigned half);
#endif
