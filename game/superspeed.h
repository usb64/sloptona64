#ifndef SLOPTONA64_SUPERSPEED_H
#define SLOPTONA64_SUPERSPEED_H
/* Superspeed: a crash never leaves the player's car facing back down the course (the author, 24 December). Its spins turn
 * two or four times as far as the arcade's, and the wheel turns it that much faster in the air: about one flip in six
 * landed it the wrong way round, under the wrong-way message. Plain C on upstream's types: checked on the PC. */
#include "race_scene.h"

static inline int superspeed_tossed(const nm_player_t *car) {
    return car->boundary.damage.spin_ticks || car->boundary.damage.remaining > 0;
}

/* `angle` brought to within `most` of 0, a part of what is over taken each tick. */
static inline int superspeed_over(int16_t angle, int most) { return angle > most ? angle - most : angle < -most ? angle + most : 0; }

/* After a tick of the player's car, while it spins off a wall or flips: its turning bent little by little so that it comes
 * out facing within 20 degrees of the road. Not the way it slides: that is the wall's (set to the road's, it was thrown
 * from wall to wall in a corner without end). */
static inline void superspeed_face_forward(nm_player_t *car, const nm_contact_pack_t *contact) {
    enum { MOST = 20 * 65536 / 360 };
    nm_damage_state_t *d = &car->boundary.damage;
    if (!superspeed_tossed(car) || car->boundary.ground.road >= contact->quad_count) return;
    const int road = (int16_t)contact->quads[car->boundary.ground.road].heading;
    int turn;
    if (d->spin_ticks) {
        /* What the ticks left turn it by (upstream motion.h, once a stretch: patch 0011). */
        const int stretches = nm_race_pace.player > 1.0f ? (int)(nm_race_pace.player + 0.99f) : 1;
        const int step = (d->flags & 0x00c00000u ? 1 : -1) * (d->spin_rotation / 48) * stretches;
        turn = -superspeed_over((int16_t)(car->boundary.ground.yaw + step * d->spin_ticks - road), MOST) / d->spin_ticks;
    } else {
        turn = -superspeed_over((int16_t)(car->boundary.ground.yaw - road), MOST) / (d->remaining < 12 ? d->remaining : 12);
        car->boundary.heading = nm_yaw_angle((uint32_t)(car->boundary.heading + turn));
    }
    car->boundary.ground.yaw = nm_yaw_angle((uint32_t)(car->boundary.ground.yaw + turn));
    car->body_yaw = nm_yaw_angle((uint32_t)(car->body_yaw + turn));
}
#endif
