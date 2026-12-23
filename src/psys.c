/*
 * psys.c - the particle systems (psys.h).
 *
 * The original has a routine a system that fills an emitter (0x280
 * bytes, 0x00456694) with constants; EMITTERS are those constants, by
 * the routine's address. Its tick (0x00456DCC) launches (the routine at
 * +0x118: LAUNCH_), moves each (0x00457DD4) and ends it, a sprite with a
 * second animation after that (0x00457978). Not done: the makers with
 * other launches or drawings, the wind (0x00458A40, 0x00456574's
 * movers), the spin and stretch, and the emitters' sounds and lights.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "actors.h"
#include "banks.h"
#include "blend.h"
#include "clock.h"
#include "psys.h"
#include "sprite.h"

#define SYSTEMS_MAX 128                 /* ours: emitters at once */
#define PARTICLES_MAX 2048              /* ours */
#define FOR_EVER (-1)
#define TURN 6.2831853f
#define OPAQUE (-1)                     /* no blend table (0x0043BD30) */
#define SPRITE_FULL 128                 /* a sprite's scale is in 128ths (0x004065D0) */
#define FLOOR_LOOK_UP 1.0f              /* 0x0045CB3A */
#define SPRAYS 2
#define SPRAY_LOW 15
#define SPRAY_HIGH 75
#define FULL_CIRCLE 360.0f
#define BOUNCE 0.5f                     /* ours */

enum { DRAW_DOT, DRAW_SPRITE, DRAW_LINE, DRAW_NOTHING };        /* +0x128: 1, 2, 3 and 0 */
enum { POINT, BALL, DISC, RING, BURST, BOX, TRAIL, PLUME, SWIRL };                   /* +0x118 */

/* The emitters' constants. */
static const struct emitter {
    u32 maker;
    int draw, launch;
    int floor, bounces;                 /* +0x111 whether a floor stops it, +0xD8 at the n-th time */
    float speed[3], spread[3];          /* +0x74, +0x80: a tick, and as much each way at random */
    float ring_speed;                   /* +0x8C: out, all round */
    float gravity;                      /* +0x94 */
    float radius, radius_grows, height; /* +0x9C, +0xA0, +0xA8 */
    float drag;                         /* +0x22C: the speed kept a tick */
    int life, life_spread;              /* +0xAC, +0xB0 */
    int ticks;                          /* +0xB4: it launches for */
    int count, every, every_random;     /* +0xBC, +0xC4, +0xC8 */
    int most;                           /* +0xD4 */
    float size, size_spread, size_end;  /* +0xF0, +0xF4, +0xF8 */
    float size_2, size_2_end;           /* +0x100, +0x108: of the second animation */
    float shade, shade_end;             /* +0xE4, +0xE8: a dot's or line's colour */
    int bank, anim, bank_2, anim_2;     /* +0x204, +0x20C */
    int blend, moved;                   /* +0x124: the table, and what is added to its values */
    int upright;                        /* +0x6D bit 0x40: it goes up or down at random; SPRAYS: a burst goes up as it goes out */
} EMITTERS[] = {
    { 0x00463120u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 5.0f, 5.0f, 5.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 100.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00463120u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 16, 0, -1, 1, 1, 0, 100, 90.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 9, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00463528u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00463528u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 20.0f, 0.0f, 0.0f, 1.0f, 16, 0, -1, 3, 1, 0, 100, 25.0f, 0.0f, 5.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 9, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x004638D0u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.6f, 0.6f, 0.6f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 80.0f, 0.0f, 80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x004638D0u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 20.0f, 0.0f, 0.0f, 1.0f, 16, 0, -1, 3, 1, 0, 100, 50.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 9, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00463D6Cu, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 100.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00463D6Cu, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 20.0f, 0.0f, 0.0f, 1.0f, 16, 0, -1, 3, 1, 0, 100, 70.0f, 0.0f, 20.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 9, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00464218u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.6f, 0.6f, 0.6f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 80.0f, 0.0f, 80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00464218u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 3.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 25.0f, 0.0f, 0.0f, 1.0f, 48, 0, -1, 2, 1, 0, 100, 50.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 9, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00517F48u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, -1.0f, 10.0f, 0.0f, 0.0f, 1.0f, 100, 0, -1, 1, 1, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 4, 0, -1, OPAQUE, 0, 0 },
    { 0x00517F48u, DRAW_SPRITE, BALL, 1, 0, { 0.0f, 0.0f, 0.0f }, { 5.0f, 5.0f, 5.0f }, 0.0f, 0.0f, 20.0f, 0.0f, 0.0f, 1.0f, 10, 0, -1, 1, 2, 0, 100, 60.0f, 0.0f, 5.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 14, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00518C2Cu, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x00518C2Cu, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 10, 0, -1, 2, 1, 0, 100, 25.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x00519300u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x00519300u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 8, 0, -1, 2, 1, 0, 100, 25.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x00529D3Cu, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 100.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 20, 4, 0, -1, 0, 0, 0 },
    { 0x00529D3Cu, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 20.0f, 0.0f, 0.0f, 1.0f, 16, 0, -1, 3, 1, 0, 100, 40.0f, 0.0f, 5.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 9, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x0052BAF8u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x0052BAF8u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, -0.5f, 20.0f, 0.0f, 0.0f, 1.0f, 20, 0, -1, 3, 1, 0, 100, 50.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 9, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x00462F70u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 2.0f, 2.0f, 2.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 100, 0, -1, 1, 2, 0, 100, 25.0f, 0.0f, 25.0f, 0.0f, 0.0f, 0.0f, 0.0f, 44, 0, 0, -1, OPAQUE, 0, 0 },
    { 0x0051CE34u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 15.0f, 0.0f, 0.0f, 1.0f, 25, 10, -1, 1, 2, 0, 100, 30.0f, 0.0f, 20.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 6, 0, -1, 2, 0, 0 },
    { 0x0051D0ACu, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 15.0f, 0.0f, 0.0f, 1.0f, 20, 0, -1, 1, 1, 0, 100, 30.0f, 0.0f, 20.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x0051D50Cu, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.0f, 0.0f }, { 5.0f, 5.0f, 5.0f }, 0.0f, 0.0f, 15.0f, 0.0f, 0.0f, 1.0f, 100, 0, -1, 1, 1, 0, 100, 35.0f, 0.0f, 20.0f, 0.0f, 0.0f, 0.0f, 0.0f, 44, 0, 0, -1, OPAQUE, 0, 0 },
    { 0x00465168u, DRAW_SPRITE, POINT, 1, 0, { 0.0f, 0.0f, 0.0f }, { 5.0f, 5.0f, 5.0f }, 0.0f, -0.3f, 10.0f, 0.0f, 0.0f, 1.0f, 25, 5, 1, 5, 1, 0, 10, 30.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 20, 2, 0, -1, OPAQUE, 0, 0 },
    /* 0x0051C14C and 0x0051C5F0, "meteor dust" by the bolt that ends: 13, 14 and 47, 15 (projectile.c). */
    { 0x0051C14Du, DRAW_NOTHING, BURST, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 40.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.8f, 9, 0, 1, 6, 1, 0, 100, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0, -1, 0, -1, OPAQUE, 0, SPRAYS },
    { 0x0051C14Du, DRAW_SPRITE, TRAIL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.4f, 0.4f }, 0.0f, 0.03f, 10.0f, 0.0f, 0.0f, 1.0f, 38, 5, -1, 1, 1, 0, 100, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0051C14Eu, DRAW_NOTHING, BURST, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 50.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.8f, 9, 0, 1, 9, 1, 0, 100, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0, -1, 0, -1, OPAQUE, 0, SPRAYS },
    { 0x0051C14Eu, DRAW_SPRITE, TRAIL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.4f, 0.4f }, 0.0f, 0.03f, 10.0f, 0.0f, 0.0f, 1.0f, 38, 5, -1, 1, 1, 0, 100, 75.0f, 0.0f, 75.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0051C14Fu, DRAW_NOTHING, BURST, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 90.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.8f, 9, 0, 1, 12, 1, 0, 100, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0, -1, 0, -1, OPAQUE, 0, SPRAYS },
    { 0x0051C14Fu, DRAW_SPRITE, TRAIL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.4f, 0.4f }, 0.0f, 0.03f, 10.0f, 0.0f, 0.0f, 1.0f, 38, 5, -1, 1, 1, 0, 100, 100.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0051C14Eu, DRAW_SPRITE, BURST, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 50.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.8f, 20, 0, 1, 20, 1, 0, 100, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0051C14Fu, DRAW_SPRITE, BURST, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 50.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.9f, 20, 0, 1, 27, 1, 0, 100, 75.0f, 0.0f, 75.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0051D750u, DRAW_SPRITE, BURST, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 15.0f, -0.2f, 10.0f, 0.0f, 0.0f, 1.0f, 12, 5, 1, 25, 1, 0, 100, 50.0f, 0.0f, 5.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x0052A0ECu, DRAW_SPRITE, BURST, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 15.0f, -0.2f, 10.0f, 0.0f, 0.0f, 1.0f, 20, 5, 1, 25, 1, 0, 100, 130.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x0052CF6Cu, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 32, 0, 1, 1, 1, 0, 100, 80.0f, 0.0f, 80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x0052D64Cu, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 5.0f, 0.0f }, { 5.0f, 5.0f, 5.0f }, 0.0f, -0.3f, 10.0f, 0.0f, 0.0f, 1.0f, 20, 15, 4, 4, 1, 0, 100, 20.0f, 0.0f, 50.0f, 50.0f, 5.0f, 0.0f, 0.0f, 49, 8, 49, 8, 0, 0, 0 },
    { 0x0052DF34u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 32, 0, 1, 1, 1, 0, 100, 200.0f, 0.0f, 200.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0052F3FCu, DRAW_SPRITE, BURST, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 15.0f, -0.7f, 10.0f, 0.0f, 0.0f, 1.0f, 20, 5, 1, 9, 1, 0, 100, 60.0f, 0.0f, 40.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00464D34u, DRAW_SPRITE, POINT, 1, 0, { 0.0f, 10.0f, 0.0f }, { 10.0f, 10.0f, 10.0f }, 0.0f, -0.3f, 10.0f, 0.0f, 0.0f, 1.0f, 20, 15, 4, 4, 1, 0, 100, 30.0f, 0.0f, 100.0f, 100.0f, 20.0f, 0.0f, 0.0f, 49, 2, 49, 3, 0, 0, 0 },
    { 0x00518418u, DRAW_SPRITE, POINT, 1, 3, { 0.0f, 10.0f, 0.0f }, { 10.0f, 5.0f, 10.0f }, 0.0f, -0.5f, 10.0f, 0.0f, 0.0f, 1.0f, 100, 10, 5, 1, 1, 0, 20, 60.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 4, 0, -1, OPAQUE, 0, 0 },
    { 0x005185FCu, DRAW_SPRITE, RING, 0, 3, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f, 40, 0, 220, 1, 2, 0, 20, 120.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00518810u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 4.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f, 60, 0, 80, 1, 1, 0, 45, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 11, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x00518A18u, DRAW_SPRITE, RING, 0, 3, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f, 40, 0, 150, 1, 1, 0, 20, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x005190ECu, DRAW_SPRITE, RING, 0, 3, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f, 40, 0, 1, 8, 1, 0, 20, 120.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x005197D8u, DRAW_SPRITE, POINT, 1, 1, { 0.0f, 12.0f, 0.0f }, { 5.0f, 0.0f, 5.0f }, 0.0f, -0.5f, 10.0f, 0.0f, 0.0f, 1.0f, 40, 0, 3, 3, 1, 0, 10, 30.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x00519F84u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.0f, 0.0f }, { 1.5f, 1.5f, 1.5f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 100, 0, -1, 1, 3, 0, 200, 35.0f, 0.0f, 20.0f, 0.0f, 0.0f, 0.0f, 0.0f, 44, 0, 0, -1, OPAQUE, 0, 0 },
    { 0x0051A538u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 4.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f, 60, 0, 80, 1, 1, 0, 45, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 11, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x0051A740u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 50, 0, 1, 1, 1, 0, 1, 160.0f, 0.0f, 160.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 5, 0, -1, 0, 0, 0 },
    { 0x0051A934u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 150.0f, 0.0f, 0.0f, 1.0f, 10, 5, 130, 2, 4, 0, 100, 120.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 5, 0, -1, 0, 0, 0 },
    { 0x005199C4u, DRAW_SPRITE, BALL, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 75.0f, 0.0f, 0.0f, 1.0f, 15, 0, 1, 7, 1, 0, 10, 30.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x005199C4u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 10, 0, -1, 2, 1, 0, 100, 25.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1, 3, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x0051AD7Cu, DRAW_SPRITE, DISC, 0, 1, { 0.0f, 35.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 75.0f, 0.0f, 0.0f, 1.0f, 25, 5, 100, 2, 1, 0, 100, 50.0f, 0.0f, 150.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x00460510u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 7.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 50.0f, 2.0f, 30.0f, 1.0f, 15, 0, 200, 1, 1, 0, 20, 30.0f, 0.0f, 70.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x0051CC58u, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 2.5f, 0.0f }, { 0.0f, 1.5f, 0.0f }, 0.0f, 0.0f, 80.0f, 0.0f, 0.0f, 1.0f, 40, 0, 100000, 1, 2, 0, 40, 60.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 6, 0, -1, 2, 0, 0 },
    { 0x0046EC70u, DRAW_SPRITE, DISC, 0, 1, { 0.0f, 0.0f, 0.0f }, { 3.0f, 3.0f, 3.0f }, 0.0f, 0.0f, 10.0f, 5.0f, 200.0f, 1.0f, 25, 5, 20, 3, 1, 0, 100, 150.0f, 0.0f, 15.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 18, 9, BLEND_ALPHA, 64, 0 },
    { 0x0047092Cu, DRAW_SPRITE, DISC, 1, 1, { 0.0f, 20.0f, 0.0f }, { 0.0f, 10.0f, 0.0f }, 0.0f, 0.0f, 20.0f, 0.0f, 2400.0f, 1.0f, 16, 4, 60, 5, 1, 0, 150, 50.0f, 0.0f, 50.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 0, -1, BLEND_ALPHA, 0, 1 },
    { 0x00470B34u, DRAW_SPRITE, POINT, 1, 1, { 0.0f, 25.0f, 0.0f }, { 15.0f, 10.0f, 15.0f }, 0.0f, -0.3f, 10.0f, 0.0f, 1500.0f, 1.0f, 20, 15, 20, 2, 1, 0, 150, 30.0f, 0.0f, 100.0f, 100.0f, 20.0f, 0.0f, 0.0f, 49, 2, 49, 3, 0, 0, 0 },
    { 0x00415450u, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 65.0f, 0.0f, 0.0f, 1.0f, 160, 0, -1, 1, 20, 0, 7, 50.0f, 0.0f, 50.0f, 0.0f, 0.0f, 36.0f, 22.0f, 1, 0, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00415450u, DRAW_DOT, DISC, 0, 0, { 0.0f, 6.0f, 0.0f }, { 1.0f, 2.0f, 1.0f }, 0.0f, 0.0f, 80.0f, 0.0f, 0.0f, 1.0f, 40, 10, -1, 1, 5, 45, 10, 4.0f, 0.0f, 4.0f, 0.0f, 0.0f, 36.0f, 16.0f, 0, -1, 0, -1, 0, 0, 0 },      /* and FIRE sparks (particle_spark) */
    { 0x00416EC0u, DRAW_DOT, DISC, 0, 0, { 0.0f, 25.0f, 0.0f }, { 0.0f, 2.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 40, 10, -1, 4, 1, 0, 60, 8.0f, 0.0f, 8.0f, 0.0f, 0.0f, 36.0f, 16.0f, 0, -1, 0, -1, 0, 0, 0 },
    { 0x00416C7Cu, DRAW_DOT, DISC, 0, 0, { 0.0f, 6.0f, 0.0f }, { 1.0f, 2.0f, 1.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 40, 10, -1, 1, 4, 0, 40, 8.0f, 0.0f, 8.0f, 0.0f, 0.0f, 36.0f, 16.0f, 0, -1, 0, -1, 0, 0, 0 },
    { 0x00415670u, DRAW_DOT, DISC, 0, 0, { 0.0f, 6.0f, 0.0f }, { 1.0f, 2.0f, 1.0f }, 0.0f, 0.0f, 80.0f, 0.0f, 0.0f, 1.0f, 40, 10, -1, 1, 5, 45, 10, 4.0f, 0.0f, 4.0f, 0.0f, 0.0f, 36.0f, 16.0f, 0, -1, 0, -1, 0, 0, 0 },
    { 0x004158A8u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 3.0f, 0.0f }, { 0.6f, 0.0f, 0.6f }, 0.0f, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f, 120, 0, -1, 1, 10, 0, 20, 100.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 11, 0, -1, BLEND_ALPHA, 16, 0 },
    { 0x00415AE4u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.5f, 0.5f, 0.5f }, 0.0f, 0.1f, 50.0f, 0.0f, 0.0f, 1.0f, 25, 5, 30, 1, 2, 0, 20, 60.0f, 0.0f, 90.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 11, 0, -1, BLEND_ALPHA, 48, 0 },
    { 0x00415D38u, DRAW_LINE, POINT, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, -0.5f, 10.0f, 0.0f, 0.0f, 1.0f, 150, 0, -1, 1, 30, 120, 100, 200.0f, 0.0f, 200.0f, 0.0f, 0.0f, 6.0f, 0.0f, 0, -1, 0, -1, 1, 0, 0 },
    { 0x00415D38u, DRAW_LINE, POINT, 0, 0, { 0.0f, 15.0f, 0.0f }, { 7.0f, 3.0f, 7.0f }, 0.0f, -0.5f, 10.0f, 0.0f, 0.0f, 1.0f, 6, 0, 1, 6, 1, 0, 100, 200.0f, 0.0f, 200.0f, 0.0f, 0.0f, 5.0f, 0.0f, 0, -1, 0, -1, 3, 0, 0 },
    { 0x004160A0u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 5.0f, 0.0f, 1.0f, 48, 0, 25, 3, 1, 0, 100, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 0, 0, -1, 0, 0, 0 },
    { 0x00416298u, DRAW_SPRITE, DISC, 1, 3, { 0.0f, 0.0f, 0.0f }, { 2.0f, 0.0f, 2.0f }, 0.0f, -1.0f, 10.0f, 0.0f, 0.0f, 1.0f, 1000, 0, 200, 0, 5, 0, 100, 60.0f, 40.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 20, 2, 0, -1, OPAQUE, 0, 0 },
    { 0x00416440u, DRAW_DOT, DISC, 0, 0, { 0.0f, 6.0f, 0.0f }, { 1.0f, 2.0f, 1.0f }, 0.0f, 0.0f, 80.0f, 0.0f, 0.0f, 1.0f, 40, 10, -1, 1, 1, 0, 10, 4.0f, 0.0f, 4.0f, 0.0f, 0.0f, 97.0f, 87.0f, 0, -1, 0, -1, 1, 0, 0 },
    { 0x00416A64u, DRAW_SPRITE, DISC, 1, 0, { 0.0f, -2.2f, 0.0f }, { 1.0f, 0.4f, 1.0f }, 0.0f, 0.0f, 800.0f, 0.0f, 0.0f, 1.0f, 300, 0, -1, 1, 10, 0, 200, 30.0f, 0.0f, 30.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 18, 0, -1, 4, 0, 0 },
    { 0x00416678u, DRAW_SPRITE, RING, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 150.0f, 0.0f, 50.0f, 1.0f, 32, 0, -1, 1, 5, 35, 200, 80.0f, 0.0f, 40.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0041687Cu, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 120.0f, 0.0f, 0.0f, 1.0f, 32, 0, 600, 1, 2, 0, 200, 80.0f, 0.0f, 40.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x004170D4u, DRAW_LINE, BOX, 1, 1, { -8.0f, -50.0f, 0.0f }, { 1.0f, 10.0f, 1.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 1000, 0, -1, 2, 1, 0, 300, 200.0f, 0.0f, 200.0f, 0.0f, 0.0f, 9.0f, 1.0f, 0, -1, 0, -1, 4, 0, 0 },
    { 0x004175ACu, DRAW_LINE, BOX, 1, 1, { -8.0f, -50.0f, 0.0f }, { 1.0f, 10.0f, 1.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 1000, 0, -1, 2, 1, 0, 300, 200.0f, 0.0f, 200.0f, 0.0f, 0.0f, 9.0f, 1.0f, 0, -1, 0, -1, 4, 0, 0 },
    { 0x00417368u, DRAW_SPRITE, BOX, 1, 1, { 0.0f, -6.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 1000, 0, -1, 2, 1, 0, 300, 15.0f, 0.0f, 15.0f, 0.0f, 0.0f, 0.0f, 0.0f, 44, 4, 0, -1, OPAQUE, 0, 0 },
    { 0x00417840u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.6f, 0.0f }, { 0.2f, 0.2f, 0.2f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 80, 5, -1, 1, 4, 0, 150, 10.0f, 0.0f, 35.0f, 35.0f, 10.0f, 0.0f, 0.0f, 49, 11, 0, -1, BLEND_ALPHA, 16, 0 },
    { 0x00419744u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 3.0f, 3.0f, 3.0f }, 0.0f, 0.0f, 60.0f, 0.0f, 0.0f, 1.0f, 64, 0, -1, 1, 2, 0, 200, 70.0f, 0.0f, 70.0f, 70.0f, 10.0f, 0.0f, 0.0f, 18, 9, 18, 9, BLEND_ALPHA, 0, 0 },
    { 0x00418528u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.4f, 0.4f }, 0.0f, 0.03f, 10.0f, 0.0f, 0.0f, 1.0f, 9, 5, -1, 1, 1, 0, 100, 80.0f, 0.0f, 80.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00419028u, DRAW_SPRITE, DISC, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, -0.1f, 10.0f, 0.0f, 1200.0f, 0.98f, 110, 60, 20, 140, 1, 0, 150, 50.0f, 0.0f, 50.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x004194D8u, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 2.0f, 0.0f }, { 2.0f, 2.0f, 2.0f }, 0.0f, 0.0f, 140.0f, 0.0f, 0.0f, 1.0f, 70, 5, 120, 1, 1, 0, 150, 100.0f, 0.0f, 100.0f, 100.0f, 40.0f, 0.0f, 0.0f, 49, 11, 0, -1, BLEND_ALPHA, 16, 0 },
    { 0x0045E61Cu, DRAW_SPRITE, DISC, 1, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.3f, 180.0f, 0.0f, 0.0f, 1.0f, 180, 0, 2147483647, 1, 8, 0, 100, 40.0f, 0.0f, 40.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 10, 0, -1, 0, 0, 0 },
    { 0x0052A510u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 4, 0, -1, OPAQUE, 0, 0 },
    { 0x0052A510u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 20.0f, 0.0f, 0.0f, 1.0f, 20, 0, -1, 1, 1, 0, 100, 45.0f, 0.0f, 15.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0052A511u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 0, 0, -1, OPAQUE, 0, 0 },
    { 0x0052A511u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 15.0f, 0.0f, 0.0f, 1.0f, 24, 0, -1, 2, 2, 0, 100, 40.0f, 0.0f, 20.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0052A512u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 0, 0, -1, OPAQUE, 0, 0 },
    { 0x0052A512u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 25.0f, 0.0f, 0.0f, 1.0f, 24, 0, -1, 2, 1, 0, 100, 50.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0052A513u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2000, 0, -1, 1, 1, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 4, 0, -1, OPAQUE, 0, 0 },
    { 0x0052A513u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 20.0f, 0.0f, 0.0f, 1.0f, 16, 0, -1, 2, 1, 0, 100, 70.0f, 0.0f, 20.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0046FD14u, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, 1.0f, 32, 0, 40, 1, 2, 0, 200, 100.0f, 0.0f, 40.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 13, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0046FEF0u, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, 1.0f, 32, 0, 40, 1, 2, 0, 200, 100.0f, 0.0f, 40.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 13, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x004700D0u, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 30.0f, 0.0f, 0.0f, 1.0f, 16, 0, -1, 1, 3, 0, 200, 10.0f, 0.0f, 70.0f, 70.0f, 10.0f, 0.0f, 0.0f, 20, 8, 20, 8, 0, 0, 0 },
    { 0x00470340u, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 30.0f, 0.0f, 0.0f, 1.0f, 16, 0, -1, 1, 3, 0, 200, 10.0f, 0.0f, 70.0f, 70.0f, 10.0f, 0.0f, 0.0f, 20, 7, 20, 7, 0, 0, 0 },
    /* Lives as long as the ring (its shot's +0xEC); its size, the shot's
     * +0xF0 in the original, is ours. */
    { 0x00517A70u, DRAW_SPRITE, POINT, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 700, 0, -1, 1, 1, 0, 1, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 4, 0, -1, OPAQUE, 0, 0 },
    { 0x0051AF74u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.0f, 0.0f }, { 2.0f, 2.0f, 2.0f }, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 15, 5, -1, 1, 2, 0, 100, 80.0f, 0.0f, 30.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 0, -1, BLEND_ALPHA, 64, 0 },
    /* 0x0046EF08, in two shades. */
    { 0x0046EEA4u, DRAW_SPRITE, RING, 0, 3, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.2f, 50.0f, 0.0f, 0.0f, 1.0f, 40, 0, 25, 2, 1, 0, 20, 120.0f, 0.0f, 30.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x0046EED4u, DRAW_SPRITE, RING, 0, 3, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.2f, 50.0f, 0.0f, 0.0f, 1.0f, 40, 0, 25, 2, 1, 0, 20, 120.0f, 0.0f, 30.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 64, 0 },
    /* 0x0046F11C, "golemrock", with two sprites. */
    { 0x0046F34Cu, DRAW_SPRITE, POINT, 1, 3, { 0.0f, 20.0f, 0.0f }, { 10.0f, 5.0f, 10.0f }, 0.0f, -0.5f, 10.0f, 0.0f, 0.0f, 1.0f, 100, 10, 5, 3, 1, 0, 20, 70.0f, 0.0f, 70.0f, 70.0f, 30.0f, 0.0f, 0.0f, 18, 0, 18, 0, OPAQUE, 0, 0 },
    { 0x0046F380u, DRAW_SPRITE, POINT, 1, 3, { 0.0f, 20.0f, 0.0f }, { 10.0f, 5.0f, 10.0f }, 0.0f, -0.5f, 10.0f, 0.0f, 0.0f, 1.0f, 100, 10, 5, 3, 1, 0, 20, 70.0f, 0.0f, 70.0f, 70.0f, 30.0f, 0.0f, 0.0f, 44, 5, 44, 5, OPAQUE, 0, 0 },
    /* 0x0051B2F0, "telblob". Ours: a round spot, where the original's is a
     * shaded shape (0x00406F81). */
    { 0x0051B2F0u, DRAW_DOT, RING, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 100.0f, 0.0f, 0.0f, 1.0f, 20, 0, 40, 2, 1, 0, 30, 10.0f, 0.0f, 10.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0, -1, 0, -1, 2, 0, 0 },
    /* 0x0051BA00, "spoked explosion": eight that are not seen, and what they trail. */
    { 0x0051B8E4u, DRAW_SPRITE, BURST, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 40.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 12, 0, 1, 8, 1, 0, 100, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 0, 0, -1, 0, 0, 0 },
    { 0x0051B8E4u, DRAW_SPRITE, TRAIL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.4f, 0.4f }, 0.0f, 0.06f, 10.0f, 0.0f, 0.0f, 1.0f, 64, 5, -1, 1, 1, 0, 100, 100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 1, 0, -1, 0, 0, 0 },
    { 0x0051B968u, DRAW_SPRITE, BURST, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 25.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 8, 0, 1, 8, 1, 0, 100, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 0, 0, -1, 0, 0, 0 },
    { 0x0051B968u, DRAW_SPRITE, TRAIL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.4f, 0.4f }, 0.0f, 0.03f, 5.0f, 0.0f, 0.0f, 1.0f, 64, 5, -1, 1, 1, 0, 100, 50.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 1, 0, -1, 0, 0, 0 },
    { 0x0051B910u, DRAW_SPRITE, BURST, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 80.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 20, 0, 1, 8, 1, 0, 100, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 0, 0, -1, 0, 0, 0 },
    { 0x0051B910u, DRAW_SPRITE, TRAIL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.4f, 0.4f }, 0.0f, 0.06f, 10.0f, 0.0f, 0.0f, 1.0f, 64, 5, -1, 1, 1, 0, 100, 130.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 1, 0, -1, 0, 0, 0 },
    { 0x0051B93Cu, DRAW_SPRITE, BURST, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 100.0f, 0.0f, 10.0f, 0.0f, 0.0f, 1.0f, 42, 0, 1, 8, 1, 0, 100, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 0, 0, -1, 0, 0, 0 },
    { 0x0051B93Cu, DRAW_SPRITE, TRAIL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.4f, 0.4f, 0.4f }, 0.0f, 0.06f, 10.0f, 0.0f, 0.0f, 1.0f, 64, 5, -1, 1, 1, 0, 500, 200.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 1, 0, -1, 0, 0, 0 },
    { 0x0052C4C4u, DRAW_SPRITE, DISC, 0, 0, { 0.0f, 4.0f, 0.0f }, { 2.0f, 2.0f, 2.0f }, 0.0f, 0.0f, 140.0f, 0.0f, 0.0f, 1.0f, 70, 5, 120, 1, 1, 0, 150, 160.0f, 0.0f, 160.0f, 160.0f, 40.0f, 0.0f, 0.0f, 49, 11, 0, -1, BLEND_ALPHA, 16, 0 },
    /* The orbs' as they lie on the ground (0x00417A98), each the second of
     * its maker's two: fire, ice, life, lightning, earth, acid, time. */
    { 0x004180ECu, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.1f, 47.0f, 0.0f, 0.0f, 1.0f, 25, 0, -1, 2, 1, 0, 100, 50.0f, 0.0f, 29.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 6, 0, -1, 2, 0, 0 },
    { 0x00417C7Cu, DRAW_SPRITE, PLUME, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.3f, 0.3f, 0.3f }, -7.0f, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f, 30, 0, -1, 2, 2, 0, 100, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x00418D94u, DRAW_SPRITE, SWIRL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 5.0f, 0.0f, 30.0f, 0.0f, 60.0f, 1.0f, 16, 0, -1, 1, 1, 0, 100, 10.0f, 0.0f, 70.0f, 70.0f, 10.0f, 0.0f, 0.0f, 48, 3, 48, 3, 0, 0, 0 },
    { 0x00418B68u, DRAW_SPRITE, POINT, 0, 0, { 0.0f, 0.0f, 0.0f }, { 15.0f, 15.0f, 15.0f }, 0.0f, 0.0f, 82.0f, 0.0f, 0.0f, 1.0f, 15, 2, -1, 2, 1, 0, 100, 130.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 0, -1, BLEND_ALPHA, 64, 0 },
    { 0x00418334u, DRAW_SPRITE, BALL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0.0f, 0.2f, 50.0f, 0.0f, 0.0f, 1.0f, 25, 0, -1, 3, 1, 0, 100, 50.0f, 0.0f, 15.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 15, 0, -1, BLEND_ALPHA, 0, 0 },
    { 0x00419280u, DRAW_SPRITE, DISC, 0, 1, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 27.5f, -0.1f, 10.0f, 0.0f, 150.0f, 0.98f, 110, 60, 20, 50, 1, 0, 150, 50.0f, 0.0f, 50.0f, 0.0f, 0.0f, 0.0f, 0.0f, 18, 9, 0, -1, BLEND_ALPHA, 64, 0 },   /* its speed is 20 to 35 */
    { 0x00417EB4u, DRAW_SPRITE, PLUME, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.3f, 0.3f, 0.3f }, -7.0f, 0.0f, 50.0f, 0.0f, 0.0f, 1.0f, 30, 0, -1, 2, 2, 0, 100, 60.0f, 0.0f, 60.0f, 0.0f, 0.0f, 0.0f, 0.0f, 49, 12, 0, -1, BLEND_ALPHA, 80, 0 },
    { 0x00418874u, DRAW_SPRITE, SWIRL, 0, 0, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 5.0f, 0.0f, 30.0f, 0.0f, 60.0f, 1.0f, 16, 0, -1, 1, 1, 0, 100, 10.0f, 0.0f, 90.0f, 90.0f, 10.0f, 0.0f, 0.0f, 20, 7, 20, 7, 0, 0, 0 },
};
#define EMITTER_COUNT ((int)(sizeof(EMITTERS) / sizeof(EMITTERS[0])))

#define PLUME_TURN 84.0f                /* +0x178: degrees on at each launch (0x0045B998) */
#define SWIRL_TURN 16.0f                /* +0x234: degrees a tick (0x0045C0C0) */
#define SWIRL_DOWN 30.0f                /* +0x134: the orbs' swirls start under them */
#define FULL_TURN 360.0f

static struct system {
    const struct emitter *e;            /* NULL: free */
    u32 handle;
    float at[3], other[3];
    float size, radius;
    float phase;                        /* a plume's or swirl's angle, degrees */
    int amount;
    int left, wait;
    int out;                            /* +0x23C: its particles */
    int body;                           /* it is one lasting particle that follows */
} s_systems[SYSTEMS_MAX];

static struct particle {
    int system;                         /* its emitter + 1, 0 free */
    float at[3], was[3], speed[3];
    float size, size_less;
    float shade, shade_less;
    float floor;
    int life, age, stage, hits;
} s_particles[PARTICLES_MAX];

static u32 s_handles;
static const struct scenemap *s_map;

/* -1 .. 1 (the original's rand x 4 - 65536 over 65536). */
static float each_way(void)
{
    return (float)clock_random_range(-0x4000, 0x4000) / 16384.0f;
}

static float share(void)
{
    return (float)clock_random_range(0, 0x4000) / 16384.0f;
}

int psys_known(u32 maker)
{
    int i;

    for (i = 0; i < EMITTER_COUNT && EMITTERS[i].maker != maker; i++) {
    }
    return i < EMITTER_COUNT;
}

static const struct sprite_anim *anim_of(int bank, int anim, const struct sprite_bank **from)
{
    const struct sprite_bank *b = bank > 0 ? banks_get(bank) : NULL;

    *from = b;
    return b != NULL && anim >= 0 && anim < b->anim_count ? &b->anims[anim] : NULL;
}

/* An animation's length: its frames before a command. */
static int anim_frames(const struct sprite_anim *a)
{
    int n;

    for (n = 0; n < a->count && sprite_anim_entry(a, n) >= 0; n++) {
    }
    return n;
}

/* silver.exe 0x0045CA64: a new particle's life, size and shade. */
static void begin(int index, const struct system *s, struct particle *p)
{
    const struct emitter *e = s->e;
    float size = e->size > 0 ? e->size : s->size, end = e->size > 0 ? e->size_end : s->size;
    int zone;

    p->system = index + 1;
    p->life = SLV_MAX(1, e->life - e->life_spread + (e->life_spread > 0 ? clock_random_range(0, 4 * e->life_spread) : 0));
    if (size == end) {
        p->size = size + (e->size_spread > 0 ? (float)clock_random_range(0, (int)e->size_spread + 1) - e->size_spread / 2 : 0);
        p->size_less = 0;
    } else {
        p->size = size;
        p->size_less = (size - (end + 1.0f)) / (float)p->life;
    }
    p->shade = e->shade;
    p->shade_less = (e->shade - (e->shade_end + 1.0f)) / (float)p->life;
    memcpy(p->was, p->at, sizeof(p->was));
    p->floor = -1.0e9f;
    if (e->floor && s_map != NULL && (zone = scenemap_zone_at(s_map, p->at[0], p->at[2])) >= 0) {
        float y = scenemap_floor(s_map, zone, p->at[0], p->at[2]);

        if (y <= p->at[1] + FLOOR_LOOK_UP) {
            p->floor = y;
        }
    }
}

static void launch_from(int index, int count, const float at[3])
{
    struct system *s = &s_systems[index];
    const struct emitter *e = s->e;
    int i, k, n = 0;

    for (i = 0; i < PARTICLES_MAX && n < count; i++) {
        struct particle *p = &s_particles[i];
        float a = share() * TURN, b, r = s->radius;

        if (p->system != 0) {
            continue;
        }
        memset(p, 0, sizeof(*p));
        memcpy(p->at, at, sizeof(p->at));
        for (k = 0; k < 3; k++) {
            p->speed[k] = e->speed[k] + e->spread[k] * each_way();
        }
        switch (e->launch) {
        case BALL:
        case TRAIL:
            b = share() * TURN;
            p->at[0] += r * sinf(a) * sinf(b);
            p->at[1] += r * cosf(a);
            p->at[2] += r * sinf(a) * cosf(b);
            break;
        case DISC:
            r *= share();
            p->at[1] += e->height * share();
            /* fall through */
        case RING:
            p->at[0] += r * sinf(a);
            p->at[2] += r * cosf(a);
            break;
        case PLUME:
        case SWIRL:
            a = (s->phase + (e->launch == PLUME ? FULL_TURN * (float)n / (float)count : 0)) / FULL_TURN * TURN;
            p->at[0] += r * cosf(a);
            p->at[1] += e->launch == SWIRL ? e->height * share() - SWIRL_DOWN : 0;
            p->at[2] += r * sinf(a);
            if (e->launch == PLUME) {   /* 0x0045BB5B: the next one's way */
                a += TURN / (float)count;
            }
            p->speed[0] += e->ring_speed * cosf(a);
            p->speed[2] += e->ring_speed * sinf(a);
            break;
        case BOX:
            for (k = 0; k < 3; k++) {
                p->at[k] += (s->other[k] - s->at[k]) * share();
            }
            break;
        default:
            break;
        }
        if (e->ring_speed != 0 && e->launch != PLUME && e->launch != SWIRL) {
            a = e->launch == BURST ? TURN * (float)n / (float)count : a;
            p->speed[0] = e->ring_speed * sinf(a);
            p->speed[2] = e->ring_speed * cosf(a);
        }
        if (e->upright == SPRAYS) {         /* 0x0045C69E: at 15 to 75 degrees */
            float up = (float)clock_random_range(SPRAY_LOW, SPRAY_HIGH + 1) / FULL_CIRCLE * TURN;

            p->speed[1] = e->ring_speed * sinf(up);
            p->speed[0] *= cosf(up);
            p->speed[2] *= cosf(up);
        } else if (e->upright) {
            p->speed[0] = p->speed[2] = 0;
            p->speed[1] = (e->speed[1] + e->spread[1] * share()) * (clock_random_range(0, 2) ? -1.0f : 1.0f);
        }
        begin(index, s, p);
        s->out++;
        n++;
    }
}

/* A trail starts at each particle of the emitter before it (+0x18C, its
 * parent); 0 when there are none left. */
static int launch(int index, int count)
{
    const struct system *s = &s_systems[index];
    int i, parent, any = 0;

    if (s->e->launch == PLUME) {
        s_systems[index].phase = fmodf(s->phase + PLUME_TURN, FULL_TURN);
    }
    if (s->e->launch != TRAIL) {
        launch_from(index, count, s->at);
        return 1;
    }
    for (parent = 0; parent < SYSTEMS_MAX; parent++) {
        if (parent != index && s_systems[parent].e != NULL && s_systems[parent].handle == s->handle) {
            break;
        }
    }
    for (i = 0; parent < SYSTEMS_MAX && i < PARTICLES_MAX; i++) {
        if (s_particles[i].system == parent + 1) {
            any = 1;
            if (s->out + count <= s->e->most) {
                launch_from(index, count, s_particles[i].at);
            }
        }
    }
    return any;
}

u32 psys_start(u32 maker, const float at[3], const float other[3], float size, int amount)
{
    u32 handle = 0;
    int i, j = 0;

    for (i = 0; i < EMITTER_COUNT; i++) {
        struct system *s;

        if (EMITTERS[i].maker != maker) {
            continue;
        }
        for (; j < SYSTEMS_MAX && s_systems[j].e != NULL; j++) {
        }
        if (j == SYSTEMS_MAX) {
            break;
        }
        s = &s_systems[j];
        memset(s, 0, sizeof(*s));
        s->e = &EMITTERS[i];
        s->handle = handle != 0 ? handle : (handle = ++s_handles != 0 ? s_handles : ++s_handles);
        memcpy(s->at, at, sizeof(s->at));
        memcpy(s->other, other != NULL ? other : at, sizeof(s->other));
        s->size = size;
        s->radius = s->e->radius;
        s->amount = amount;
        s->left = s->e->ticks;
        s->body = s->e->most == 1 && s->e->ticks == FOR_EVER;
    }
    return handle;
}

void psys_move(u32 handle, const float at[3])
{
    int i;

    for (i = 0; handle != 0 && i < SYSTEMS_MAX; i++) {
        if (s_systems[i].e != NULL && s_systems[i].handle == handle) {
            memcpy(s_systems[i].at, at, sizeof(s_systems[i].at));
        }
    }
}

void psys_stop(u32 handle)
{
    int i, k;

    for (i = 0; handle != 0 && i < SYSTEMS_MAX; i++) {
        if (s_systems[i].e == NULL || s_systems[i].handle != handle) {
            continue;
        }
        s_systems[i].left = 0;
        for (k = 0; s_systems[i].body && k < PARTICLES_MAX; k++) {
            if (s_particles[k].system == i + 1) {
                s_particles[k].system = 0;
                s_systems[i].out--;
            }
        }
    }
}

/* silver.exe 0x00457DD4 and 0x00457978: a particle's tick; 0 at its end. */
static int particle_step(const struct system *s, struct particle *p)
{
    const struct emitter *e = s->e;
    const struct sprite_bank *b;
    const struct sprite_anim *second;
    int k;

    memcpy(p->was, p->at, sizeof(p->was));
    if (s->body) {
        memcpy(p->at, s->at, sizeof(p->at));
        p->age++;
        return 1;
    }
    p->speed[1] += e->gravity;
    for (k = 0; k < 3; k++) {
        p->at[k] += p->speed[k];
        p->speed[k] *= e->drag;
    }
    if (e->floor && p->at[1] < p->floor) {
        if (++p->hits >= SLV_MAX(e->bounces, 1)) {
            return 0;
        }
        p->at[1] = p->floor;
        p->speed[1] = -p->speed[1] * BOUNCE;
    }
    p->age++;
    p->size -= p->size_less;
    p->shade -= p->shade_less;
    if (--p->life > 0) {
        return 1;
    }
    if (p->stage != 0 || (second = anim_of(e->bank_2, e->anim_2, &b)) == NULL) {
        return 0;
    }
    p->stage = 1;
    p->age = 0;
    p->life = SLV_MAX(1, (int)second->field4 * (anim_frames(second) - 1));
    p->size = e->size_2;
    p->size_less = e->size_2 == e->size_2_end ? 0 : (e->size_2 - (e->size_2_end + 1.0f)) / (float)p->life;
    return 1;
}

/* silver.exe 0x00456DCC */
void psys_tick(void)
{
    int i;

    for (i = 0; i < PARTICLES_MAX; i++) {
        struct particle *p = &s_particles[i];

        if (p->system != 0 && !particle_step(&s_systems[p->system - 1], p)) {
            s_systems[p->system - 1].out--;
            p->system = 0;
        }
    }
    for (i = 0; i < SYSTEMS_MAX; i++) {
        struct system *s = &s_systems[i];
        const struct emitter *e = s->e;

        if (e == NULL) {
            continue;
        }
        if (s->left == 0) {
            if (s->out <= 0) {
                s->e = NULL;
            }
            continue;
        }
        if (s->left > 0) {
            s->left--;
        }
        s->radius += e->radius_grows;
        if (e->launch == SWIRL) {
            s->phase = fmodf(s->phase + SWIRL_TURN, FULL_TURN);
        }
        if (s->wait > 0) {
            s->wait--;
        } else {
            int count = s->amount > 0 ? s->amount : e->count;

            if (s->out + count <= e->most && !launch(i, count)) {
                s->left = 0;
            }
            /* The original counts a launch's own tick among the wait's. */
            s->wait = e->every_random > 0 ? clock_random_range(0, e->every_random + 1) : e->every;
        }
    }
}

void psys_set_scene_map(const struct scenemap *map)
{
    s_map = map;
}

void psys_leave_scene(void)
{
    memset(s_systems, 0, sizeof(s_systems));
    memset(s_particles, 0, sizeof(s_particles));
}

/* ---- drawing ------------------------------------------------------------ */

struct seen {
    float depth, x, y;
    int index;
};

static struct seen s_seen[PARTICLES_MAX];
static int s_seen_count, s_seen_next;
static const struct actors_scene *s_scene;
static struct render3d_target *s_target;

static int far_first(const void *a, const void *b)
{
    const struct seen *x = a, *y = b;

    return x->depth < y->depth ? 1 : x->depth > y->depth ? -1 : 0;
}

static void blend_pixel(int x, int y, int value, const u8 *table)
{
    struct render3d_target *t = s_target;
    u8 *p;

    if (x < t->clip_x0 || x >= t->clip_x1 || y < t->clip_y0 || y >= t->clip_y1) {
        return;
    }
    p = &t->pixels[(size_t)y * (size_t)t->pitch + (size_t)x];
    if (table == NULL) {
        *p = (u8)value;
    } else if (value >= 0 && value < BLEND_VALUES) {
        *p = table[value * 256 + *p];
    }
}

/* What of the picture is nearer goes back over it. */
static void cover(float depth, int x0, int y0, int x1, int y1)
{
    struct render3d_target *t = s_target;

    x0 = SLV_MAX(x0, t->clip_x0);
    y0 = SLV_MAX(y0, t->clip_y0);
    x1 = SLV_MIN(x1, t->clip_x1);
    y1 = SLV_MIN(y1, t->clip_y1);
    if (s_scene->depth != NULL && x0 < x1 && y0 < y1) {
        scenedepth_cover(s_scene->depth, depth, s_scene->picture, s_scene->picture_width, s_scene->picture_height,
                         t->pixels, t->pitch, t->origin_x, t->origin_y, x0, y0, x1, y1);
    }
}

/* The largest side of an animation's frames. */
float psys_anim_most(const struct sprite_bank *b, int anim)
{
    const struct sprite_anim *a = &b->anims[anim];
    int most = 1, i, frames = anim_frames(a);

    for (i = 0; i < frames; i++) {
        int k = (int)sprite_anim_entry(a, i);

        if (k < b->frame_count) {
            most = SLV_MAX(most, SLV_MAX(b->frames[k].width, b->frames[k].height));
        }
    }
    return (float)most;
}

/* silver.exe 0x004065D0: a sprite scaled, its frame's offset too. */
static void draw_frame(const struct sprite_bank *b, int frame, float x, float y, float scale, const u8 *table, int moved,
                       int box[4])
{
    const struct sprite_frame *f = &b->frames[frame];
    static u8 picture[256 * 256];
    int w, h, i, j;

    scale = SLV_MIN(scale, 255.0f / SPRITE_FULL);
    w = (int)((float)f->width * scale);
    h = (int)((float)f->height * scale);
    box[0] = box[2] = (int)(x + (float)f->x_offset * scale);
    box[1] = box[3] = (int)(y + (float)f->y_offset * scale);
    if (w <= 0 || h <= 0 || f->width > 256 || f->height > 256) {
        return;
    }
    box[2] += w;
    box[3] += h;
    memset(picture, 0, (size_t)f->width * (size_t)f->height);
    sprite_draw(b, frame, -f->x_offset, -f->y_offset, picture, f->width, 0, 0, f->width, f->height);
    for (j = 0; j < h; j++) {
        const u8 *row = picture + (size_t)(j * f->height / h) * (size_t)f->width;

        for (i = 0; i < w; i++) {
            int value = row[i * f->width / w];

            if (value != 0) {
                blend_pixel(box[0] + i, box[1] + j, value + moved, table);
            }
        }
    }
}

void psys_draw_scaled(struct render3d_target *target, const struct sprite_bank *b, int anim, int step, u32 age, float x,
                      float y, float wide, const u8 *table, int moved, int box[4])
{
    const struct sprite_anim *a = &b->anims[anim];
    int frames = anim_frames(a), frame;

    box[0] = box[1] = box[2] = box[3] = 0;
    step = step > 0 ? step : SLV_MAX((int)a->field4, 1);
    if (frames == 0 || (frame = (int)sprite_anim_entry(a, (int)(age / (u32)step % (u32)frames))) >= b->frame_count) {
        return;
    }
    s_target = target;
    draw_frame(b, frame, x, y, wide / psys_anim_most(b, anim), table, moved, box);
}

static void draw_sprite(const struct seen *q, const struct particle *p, const struct emitter *e, float wide)
{
    const struct sprite_bank *b;
    const struct sprite_anim *a = p->stage != 0 ? anim_of(e->bank_2, e->anim_2, &b) : anim_of(e->bank, e->anim, &b);
    int frames, at, frame, box[4];

    if (a == NULL || (frames = anim_frames(a)) == 0) {
        return;
    }
    at = p->age / SLV_MAX((int)a->field4, 1);
    frame = (int)sprite_anim_entry(a, p->stage != 0 ? SLV_MIN(at, frames - 1) : at % frames);
    if (frame >= b->frame_count) {
        return;
    }
    draw_frame(b, frame, q->x, q->y, wide / psys_anim_most(b, (int)(a - b->anims)),
               e->blend == OPAQUE ? NULL : blend_table(e->blend), e->moved, box);
    if (box[0] < box[2]) {
        cover(q->depth, box[0], box[1], box[2], box[3]);
    }
}

static void draw_dot(const struct seen *q, const struct particle *p, const struct emitter *e, float wide)
{
    int r = SLV_MAX(1, (int)(wide / 2)), x, y;
    const u8 *table = e->blend == OPAQUE ? NULL : blend_table(e->blend);

    r = SLV_MIN(r, 64);
    for (y = -r; y < r; y++) {
        for (x = -r; x < r; x++) {
            if (x * x + y * y < r * r || r == 1) {
                blend_pixel((int)q->x + x, (int)q->y + y, (int)p->shade + e->moved, table);
            }
        }
    }
    cover(q->depth, (int)q->x - r, (int)q->y - r, (int)q->x + r, (int)q->y + r);
}

static void draw_line(const struct seen *q, const struct particle *p, const struct emitter *e)
{
    const u8 *table = e->blend == OPAQUE ? NULL : blend_table(e->blend);
    float x, y, depth, dx, dy;
    int n, i;

    if (!camera_project(s_scene->camera, p->was, &x, &y, &depth)) {
        return;
    }
    x += (float)s_target->origin_x;
    y += (float)s_target->origin_y;
    dx = q->x - x;
    dy = q->y - y;
    n = (int)SLV_MIN(SLV_MAX(fabsf(dx), fabsf(dy)), 640.0f) + 1;
    for (i = 0; i < n; i++) {
        blend_pixel((int)(x + dx * (float)i / (float)n), (int)(y + dy * (float)i / (float)n), (int)p->shade + e->moved, table);
    }
    cover(q->depth, (int)SLV_MIN(x, q->x), (int)SLV_MIN(y, q->y), (int)SLV_MAX(x, q->x) + 1, (int)SLV_MAX(y, q->y) + 1);
}

void psys_draw_begin(const struct actors_scene *scene, struct render3d_target *target, const u8 *palette)
{
    int i;

    s_scene = scene;
    s_target = target;
    s_seen_count = s_seen_next = 0;
    for (i = 0; i < PARTICLES_MAX; i++) {
        struct seen *q = &s_seen[s_seen_count];

        if (s_particles[i].system != 0
            && camera_project(scene->camera, s_particles[i].at, &q->x, &q->y, &q->depth) && q->depth > 1.0f) {
            q->x += (float)target->origin_x;
            q->y += (float)target->origin_y;
            q->index = i;
            s_seen_count++;
        }
    }
    blend_set_palette(palette);         /* the characters' fades use it too */
    if (s_seen_count > 0) {
        qsort(s_seen, (size_t)s_seen_count, sizeof(s_seen[0]), far_first);
    }
}

void psys_draw_past(float depth)
{
    for (; s_seen_next < s_seen_count && s_seen[s_seen_next].depth > depth; s_seen_next++) {
        const struct seen *q = &s_seen[s_seen_next];
        const struct particle *p = &s_particles[q->index];
        const struct emitter *e = s_systems[p->system - 1].e;
        float wide = p->size * s_scene->camera->focal / q->depth;

        if (e->draw == DRAW_NOTHING) {
            continue;
        }
        if (e->draw == DRAW_LINE) {
            draw_line(q, p, e);
        } else if (e->draw == DRAW_DOT) {
            draw_dot(q, p, e, wide);
        } else {
            draw_sprite(q, p, e, wide);
        }
    }
}
