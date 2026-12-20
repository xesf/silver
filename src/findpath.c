/*
 * findpath.c - a way across a scene's floor (findpath.h).
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "findpath.h"

#define CROSSINGS_MAX FINDPATH_POINTS_MAX
#define NONE (-1)
#define LINK_FLAG 0x10000           /* a crossing through a link, not a portal */

/* Which side of a portal is left, walking from zone a: +1 or -1. Set by
 * the walk check over every scene's paths (findpath_check). */
#define PORTAL_SIDE 1.0f

struct gate {
    float left[3], right[3];
};

static float dist_xz(const float *a, const float *b)
{
    float dx = b[0] - a[0], dz = b[2] - a[2];

    return sqrtf(dx * dx + dz * dz);
}

static void centre(const struct scenemap *map, int zone, float out[3])
{
    const struct scenemap_zone *z = &map->zones[zone];
    int k;

    out[0] = out[1] = out[2] = 0;
    for (k = 0; k < z->vertex_count; k++) {
        float v[3];

        scenemap_vertex(map, rd_u16(z->vertices + 2 * (u32)k), v);
        out[0] += v[0];
        out[1] += v[1];
        out[2] += v[2];
    }
    out[0] /= (float)z->vertex_count;
    out[1] /= (float)z->vertex_count;
    out[2] /= (float)z->vertex_count;
}

static void wall_middle(const struct scenemap *map, int wall, float out[3])
{
    float a[3], b[3];
    int k;

    scenemap_vertex(map, map->walls[wall][0], a);
    scenemap_vertex(map, map->walls[wall][1], b);
    for (k = 0; k < 3; k++) {
        out[k] = (a[k] + b[k]) * 0.5f;
    }
}

/* Where a crossing out of `from` is, and the zone it leads to. */
static int crossing(const struct scenemap *map, int from, int via, float at[3])
{
    if (via & LINK_FLAG) {
        const struct scenemap_link *l = &map->links[via & ~LINK_FLAG];
        int side = l->zone[0] == from ? 0 : 1;

        wall_middle(map, l->wall[side], at);
        return l->zone[1 - side];
    } else {
        const struct scenemap_portal *p = &map->portals[via];
        float a[3], b[3];
        int k;

        scenemap_vertex(map, p->vertex[0], a);
        scenemap_vertex(map, p->vertex[1], b);
        for (k = 0; k < 3; k++) {
            at[k] = (a[k] + b[k]) * 0.5f;
        }
        return p->zone[0] == from ? p->zone[1] : p->zone[0];
    }
}

/* Twice the signed area of a b c on the floor (x z). */
static float area2(const float *a, const float *b, const float *c)
{
    float ax = b[0] - a[0], az = b[2] - a[2], bx = c[0] - a[0], bz = c[2] - a[2];

    return bx * az - ax * bz;
}

static int same_xz(const float *a, const float *b)
{
    float dx = a[0] - b[0], dz = a[2] - b[2];

    return dx * dx + dz * dz < 1e-6f;
}

static int add_point(struct findpath *out, const float p[3])
{
    if (out->count > 0 && same_xz(out->point[out->count - 1], p)) {
        return 1;
    }
    if (out->count == FINDPATH_POINTS_MAX) {
        return 0;
    }
    memcpy(out->point[out->count++], p, sizeof(float) * 3);
    return 1;
}

/* The funnel: the shortest line through the gates (the first and last
 * the start and the end). */
static int funnel(const struct gate *g, int n, struct findpath *out)
{
    float apex[3], left[3], right[3];
    int apex_i = 0, left_i = 0, right_i = 0, i;

    memcpy(apex, g[0].left, sizeof(apex));
    memcpy(left, g[0].left, sizeof(left));
    memcpy(right, g[0].right, sizeof(right));
    if (!add_point(out, apex)) {
        return 0;
    }
    for (i = 1; i < n; i++) {
        const float *l = g[i].left, *r = g[i].right;

        if (area2(apex, right, r) <= 0.0f) {
            if (same_xz(apex, right) || area2(apex, left, r) > 0.0f) {
                memcpy(right, r, sizeof(right));
                right_i = i;
            } else {
                if (!add_point(out, left)) {
                    return 0;
                }
                memcpy(apex, left, sizeof(apex));
                apex_i = left_i;
                memcpy(right, apex, sizeof(right));
                right_i = apex_i;
                i = apex_i;
                continue;
            }
        }
        if (area2(apex, left, l) >= 0.0f) {
            if (same_xz(apex, left) || area2(apex, right, l) < 0.0f) {
                memcpy(left, l, sizeof(left));
                left_i = i;
            } else {
                if (!add_point(out, right)) {
                    return 0;
                }
                memcpy(apex, right, sizeof(apex));
                apex_i = right_i;
                memcpy(left, apex, sizeof(left));
                left_i = apex_i;
                i = apex_i;
                continue;
            }
        }
    }
    return add_point(out, g[n - 1].left);
}

int findpath_find(const struct scenemap *map, const float from[3], const float to[3], struct findpath *out)
{
    int start, goal, n = map->zone_count, i, steps = 0, zone, gates = 0;
    float *cost, *est, (*at)[3];
    int *parent, *via, *closed, route[CROSSINGS_MAX];
    struct gate g[CROSSINGS_MAX * 2 + 2];
    int ok = 0;

    out->count = 0;
    if (map->zone_count == 0 || (goal = scenemap_zone_near(map, to[0], to[1], to[2])) < 0) {
        return 0;
    }
    start = scenemap_zone_near(map, from[0], from[1], from[2]);
    if (start < 0) {
        /* Off the floor: the nearest zone's centre (ours). */
        float best = 0, c[3];

        for (i = 0; i < n; i++) {
            centre(map, i, c);
            if (start < 0 || dist_xz(from, c) < best) {
                best = dist_xz(from, c);
                start = i;
            }
        }
    }
    cost = malloc(sizeof(float) * (size_t)n);
    est = malloc(sizeof(float) * (size_t)n);
    at = malloc(sizeof(*at) * (size_t)n);
    parent = malloc(sizeof(int) * (size_t)n);
    via = malloc(sizeof(int) * (size_t)n);
    closed = calloc((size_t)n, sizeof(int));
    if (cost == NULL || est == NULL || at == NULL || parent == NULL || via == NULL || closed == NULL) {
        goto done;
    }
    for (i = 0; i < n; i++) {
        cost[i] = -1.0f;
        parent[i] = NONE;
    }
    cost[start] = 0;
    est[start] = dist_xz(from, to);
    memcpy(at[start], from, sizeof(at[start]));

    /* A*: the open zone of the least cost plus distance left. */
    for (;;) {
        int best = NONE, k;

        for (i = 0; i < n; i++) {
            if (!closed[i] && cost[i] >= 0 && (best == NONE || est[i] < est[best])) {
                best = i;
            }
        }
        if (best == NONE) {
            goto done;
        }
        if (best == goal) {
            break;
        }
        closed[best] = 1;
        for (k = 0; k < map->portal_count + map->link_count; k++) {
            int through = k < map->portal_count ? k : LINK_FLAG | (k - map->portal_count), next;
            float p[3], c;

            if (k < map->portal_count ? (map->portals[k].zone[0] != best && map->portals[k].zone[1] != best)
                                      : (map->links[k - map->portal_count].zone[0] != best
                                         && map->links[k - map->portal_count].zone[1] != best)) {
                continue;
            }
            next = crossing(map, best, through, p);
            if (closed[next]) {
                continue;
            }
            c = cost[best] + dist_xz(at[best], p);
            if (cost[next] < 0 || c < cost[next]) {
                cost[next] = c;
                est[next] = c + dist_xz(p, to);
                parent[next] = best;
                via[next] = through;
                memcpy(at[next], p, sizeof(p));
            }
        }
    }

    /* The crossings, start to goal. */
    for (zone = goal; zone != start; zone = parent[zone]) {
        if (steps == CROSSINGS_MAX) {
            goto done;
        }
        route[steps++] = zone;
    }

    /* The gates: the start, each crossing, the end. */
    memcpy(g[gates].left, from, sizeof(g[0].left));
    memcpy(g[gates].right, from, sizeof(g[0].right));
    gates++;
    zone = start;
    for (i = steps - 1; i >= 0; i--) {
        int next = route[i], through = via[next];

        if (through & LINK_FLAG) {
            const struct scenemap_link *l = &map->links[through & ~LINK_FLAG];
            int side = l->zone[0] == zone ? 0 : 1;

            wall_middle(map, l->wall[side], g[gates].left);
            memcpy(g[gates].right, g[gates].left, sizeof(g[0].right));
            gates++;
            wall_middle(map, l->wall[1 - side], g[gates].left);
            memcpy(g[gates].right, g[gates].left, sizeof(g[0].right));
            gates++;
        } else {
            const struct scenemap_portal *p = &map->portals[through];
            float a[3], b[3], c[3];

            scenemap_vertex(map, p->vertex[0], a);
            scenemap_vertex(map, p->vertex[1], b);
            centre(map, zone, c);
            if (area2(c, a, b) * PORTAL_SIDE > 0) {
                memcpy(g[gates].left, a, sizeof(a));
                memcpy(g[gates].right, b, sizeof(b));
            } else {
                memcpy(g[gates].left, b, sizeof(b));
                memcpy(g[gates].right, a, sizeof(a));
            }
            gates++;
        }
        zone = next;
    }
    memcpy(g[gates].left, to, sizeof(g[0].left));
    memcpy(g[gates].right, to, sizeof(g[0].right));
    gates++;
    ok = funnel(g, gates, out);

    /* Each point on its floor. */
    for (i = 0; ok && i < out->count; i++) {
        int z = scenemap_zone_near(map, out->point[i][0], out->point[i][1], out->point[i][2]);

        if (z >= 0) {
            out->point[i][1] = scenemap_floor(map, z, out->point[i][0], out->point[i][2]);
        }
    }
done:
    free(cost);
    free(est);
    free(at);
    free(parent);
    free(via);
    free(closed);
    if (!ok) {
        out->count = 0;
    }
    return ok;
}
