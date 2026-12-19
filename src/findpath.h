/*
 * findpath.h - a way across a scene's floor, through its walk zones
 * (silver.exe's findpath.c: an A* search over the zones, "Propagate"
 * to straighten it).
 *
 * Ours, until findpath.c is reversed in full (0x00483458 and on): A*
 * over the zones, through the portals and links (steps) of the scene's
 * graph (scenemap.h), the cost the distance between crossing points;
 * then the funnel through the portals for the shortest line, each point
 * on its zone's floor. The original's answer when the target is on no
 * zone, "Target point does not lie on target zone polygon.", is ours
 * too: no path.
 */

#ifndef SLV_FINDPATH_H
#define SLV_FINDPATH_H

#include "scenemap.h"

#define FINDPATH_POINTS_MAX 128

struct findpath {
    int count;                          /* points, the start first */
    float point[FINDPATH_POINTS_MAX][3];
};

/* A path from `from` to `to`: 0 when there is none. */
int findpath_find(const struct scenemap *map, const float from[3], const float to[3], struct findpath *out);

#endif
