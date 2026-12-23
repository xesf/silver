/*
 * shadow.c - the shadows (shadow.h). The original lays the square's four
 * corners on the floor and fills it as any textured polygon; ours looks
 * each pixel up on the floor instead.
 */

#include <math.h>

#include "banks.h"
#include "blend.h"
#include "shadow.h"
#include "sprite.h"

#define BANK_SHADOW 38                  /* 0x00421F6E: g_sprite_banks +152 */
#define TEXTURE_SIDE 63                 /* 0x0055D170's first eight rows, two of four */
#define TEXTURE_NEXT 64
#define TEXTURES 8
#define NEAR_DEPTH 1.0f

int shadow_draw(const float at[3], float half, int faint, const struct camera *cam, struct render3d_target *target)
{
    const struct sprite_bank *b = banks_get(BANK_SHADOW);
    const struct sprite_frame *f;
    const u8 *table = blend_table(BLEND_ALPHA);     /* 0x00422008 with 0 */
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int i, x, y, left, top, right, bottom, u0, v0;

    if (b == NULL) {
        banks_load("SHADOW");
        b = banks_get(BANK_SHADOW);
    }
    faint = SLV_MAX(SLV_MIN(faint, TEXTURES - 1), 0);
    u0 = faint % 4 * TEXTURE_NEXT;
    v0 = faint / 4 * TEXTURE_NEXT;
    if (half <= 0 || b == NULL || b->frame_count == 0 || (f = &b->frames[0])->pixels == NULL
        || f->width <= u0 + TEXTURE_SIDE || f->height <= v0 + TEXTURE_SIDE) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        float corner[3], cx, cy, depth;

        corner[0] = at[0] + (i & 1 ? half : -half);
        corner[1] = at[1];
        corner[2] = at[2] + (i & 2 ? half : -half);
        if (!camera_project(cam, corner, &cx, &cy, &depth) || depth < NEAR_DEPTH) {
            return 0;
        }
        x0 = i == 0 ? cx : SLV_MIN(x0, cx);
        x1 = i == 0 ? cx : SLV_MAX(x1, cx);
        y0 = i == 0 ? cy : SLV_MIN(y0, cy);
        y1 = i == 0 ? cy : SLV_MAX(y1, cy);
    }
    left = SLV_MAX((int)x0 + target->origin_x, target->clip_x0);
    right = SLV_MIN((int)x1 + target->origin_x + 1, target->clip_x1);
    top = SLV_MAX((int)y0 + target->origin_y, target->clip_y0);
    bottom = SLV_MIN((int)y1 + target->origin_y + 1, target->clip_y1);
    for (y = top; y < bottom; y++) {
        u8 *row = target->pixels + (size_t)y * (size_t)target->pitch;

        for (x = left; x < right; x++) {
            float dir[3], t, u, v;
            int value;

            camera_ray(cam, (float)(x - target->origin_x), (float)(y - target->origin_y), dir);
            if (dir[1] == 0 || (t = (at[1] - cam->eye[1]) / dir[1]) <= 0) {
                continue;
            }
            u = (cam->eye[0] + dir[0] * t - at[0]) / half;
            v = (cam->eye[2] + dir[2] * t - at[2]) / half;
            if (u <= -1.0f || u >= 1.0f || v <= -1.0f || v >= 1.0f) {
                continue;
            }
            value = f->pixels[(size_t)(v0 + (int)((v + 1.0f) / 2 * TEXTURE_SIDE)) * (size_t)f->width
                              + (size_t)(u0 + (int)((u + 1.0f) / 2 * TEXTURE_SIDE))];
            if (value > 0 && value < BLEND_VALUES) {
                row[x] = table[value * 256 + row[x]];
            }
        }
    }
    target->drawn_x0 = left;
    target->drawn_x1 = right;
    target->drawn_y0 = top;
    target->drawn_y1 = bottom;
    return left < right && top < bottom;
}
