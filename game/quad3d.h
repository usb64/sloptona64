#ifndef SLOPTONA64_QUAD3D_H
#define SLOPTONA64_QUAD3D_H
/* The arcade's flying letters (GAME OVER, GOAL): one 32x32 textured quad in view space, projected as the arcade
 * projects them (focus 280 about a screen centre in its 496x384 pixels) and drawn by the RDP with perspective
 * (game/quad3d.c). The quad is the models' ±0.04 square; its texture is stored turned, as the models map it. */
#include <libdragon.h>
void quad3d_mode(void);
/* m: object-to-view, column-major 3x4. shade: the texture's colours times shade/255. half: 0, or with two drivers the half
 * of the picture (render_frame_t.half) the whole one is drawn into, smaller. */
void quad3d_draw(const surface_t *tex, const float m[12], float centre_x, float centre_y, uint8_t shade, unsigned half);
#endif
