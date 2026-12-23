#ifndef SLOPTONA64_ADVERT_H
#define SLOPTONA64_ADVERT_H
/* The Sega Saturn adverts of the arcade's attract (game/advert.c), over the V.R. demo race that runs on under them. */

/* How much longer the demo lasts with an advert (2098, 212c: its timer from 704 to -1). */
enum { ADVERT_TICKS = 705 };

/* which: 1 COMING SOON, 2 AVAILABLE NOW (the arcade's setting PROMOTE SATURN). Ready to start; 0 when it would not load. */
int advert_load(unsigned which);
/* One tick, with its sounds. */
void advert_tick(void);
/* Over the attached frame, under the attract's 2D layer. */
void advert_draw(void);
void advert_free(void);
#endif
