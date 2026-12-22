/*
 * scenemap.h - a scene's map: chunk 4 of its .PAK (silver.exe 0x004BCA64
 * scene_map_load, which the original names after the scene's ".MAP").
 *
 * The map is a header of 0x468 bytes, then lists the header's counts
 * size, in this order (each list 4-byte aligned):
 *
 *   +0x468  u32 n, then n u16      the floor polygons' vertex numbers
 *           [+0x18] x 8 bytes      s16 count, 2 bytes, then a pointer the
 *                                  loader sets into the u16 list
 *           [+0x450] x u16
 *           u32 n, then n u16      the polygons' edges
 *           u32 n, then n u32      their triangles, 3 a triangle
 *           [+0x20] x 0x30 bytes   the polygons: +0x2C u16 the vertex
 *                                  count, +0x24 the type, +0x2B the door
 *           u32 n, then n x 12           (not known)
 *           [+0x430] x 12                the vertices: x y z floats
 *           [+0x438] x 12                the normals
 *           [+0x440] x 0x3C              (not known)
 *           the findpath graph, to the chunk's end (below)
 *
 * A polygon: +0x08 its box (min x, max x, min y, max y, min z, max z),
 * +0x20 its plane's distance, +0x24 its type (1 a walk zone, 3 a door),
 * +0x28 a walk zone's number, +0x2C u16 its vertex count, +0x2E u16 its
 * normal. Its vertex numbers are the next ones of the edges' list, the
 * polygons in order. A walk zone's vertices lie 1 unit off its plane.
 *
 * The findpath graph (silver.exe 0x0047A428 load_findpath_graph): a
 * header of 0x28 bytes (+0x00 zones, +0x04 walls, +0x08 links, +0x0C
 * portals, +0x10 a fourth kind, 0 in every scene), then
 *   portals x 0x24  +0x04 +0x08 vertex numbers, +0x18 +0x1C the zones
 *                   on its two sides
 *   walls x 0x28    +0x04 +0x08 vertex numbers
 *   links x 0x30    +0x04 +0x08 two zones, +0x0C +0x10 a wall of each,
 *                   which a character crosses (a step)
 *   fourth x 0x28
 *   per zone: 0x3C bytes (+0x04 portals, +0x08 walls, +0x0C links,
 *             +0x10 fourth: counts; +0x20 its polygon), then u32 lists:
 *             its polygon's edges (portals + walls of them, each the
 *             kind << 24, 0 portal 1 wall 2 link, and its place in the
 *             zone's list of that kind), then the zone's portals, walls,
 *             links and fourth (the scene's numbers)
 *
 * The other zones, [+0x28] polygons from polygon [+0x2C], hold the
 * doors. A zone of type 3 is a door: the low nibble of +0x2B is its letter (A = 0), the high
 * nibble one of the header's slots of 0x80 bytes at +0x30, whose +0x10
 * (the header's +0x40 + slot * 0x80) is where a character put at the
 * door stands (x, y, z floats), past the door; +0x1C and +0x28 a plane
 * on the scene's side (normal, point), +0x34 and +0x40 the door's plane
 * (0x0053AD70). The door polygon's +0x28, +0x29 and +0x2A (signed bytes)
 * are the level, scene and door it leads to (0x00445470, 0x004BBF5A).
 * The polygon stands up in the doorway; it need not lie in the plane.
 */

#ifndef SLV_SCENEMAP_H
#define SLV_SCENEMAP_H

#include "silver.h"

#define SCENEMAP_DOORS_MAX 16
#define SCENEMAP_SPOTS_MAX 32
#define SPOT_ID_FIRST 2             /* a hotspot's numbers (0x004B3549's cases) */
#define SPOT_ID_LAST 34

struct scenemap_door {
    int letter;                 /* 0 = A */
    float x, y, z;              /* where a character put there stands */
    int to_level, to_scene;     /* where it leads: polygon +0x28, +0x29 (signed bytes) */
    int to_door;                /* the letter it comes in by there: +0x2A */
    float normal[3], point[3];  /* the door's plane (slot +0x34, +0x40): out is along the normal */
    float near_normal[3], near_point[3]; /* a plane before it, on the scene's side (+0x1C, +0x28) */
    int vertex_count;           /* its outline on the floor */
    const u8 *vertices;         /* u16 vertex numbers, in the chunk */
};

/* A hotspot, a polygon of type 4: the player uses it (0x004B33B8) and
 * script variable 39 takes its number, +0x25. */
struct scenemap_spot {
    int id;                     /* 2 .. 34 */
    float centre[3];            /* its vertices' mean (ours) */
    int vertex_count;
    const u8 *vertices;         /* u16 vertex numbers, in the chunk */
};

/* The hotspots a shot strikes rather than the player uses (0x004C12F2):
 * script variable 67 takes the number (a bell in Lower Rain's sewers). */
#define SPOT_STRUCK_FIRST 18
#define SPOT_STRUCK_LAST 25

/* A walk zone: a convex polygon of the floor. */
struct scenemap_zone {
    int vertex_count;
    const u8 *vertices;         /* u16 vertex numbers, in the chunk */
    float normal[3];
};

/* An edge between two zones, or a step from one to another. */
struct scenemap_portal {
    int vertex[2];
    int zone[2];
};

struct scenemap_link {
    int zone[2];
    int wall[2];                /* a wall's number in each zone */
};

struct scenemap {
    int polygon_count;
    int door_count;
    struct scenemap_door door[SCENEMAP_DOORS_MAX];
    int spot_count;
    struct scenemap_spot spot[SCENEMAP_SPOTS_MAX];
    int vertex_count;
    const u8 *vertices;         /* x y z floats, in the chunk */
    int zone_count, portal_count, wall_count, link_count;
    struct scenemap_zone *zones;
    struct scenemap_portal *portals;
    int (*walls)[2];            /* a wall's vertex numbers */
    struct scenemap_link *links;
    float header_0[3];          /* the header's floats +0x00, +0x08, +0x10:
                                 * not known; engine function 220 halves them */
};

/* Reads a map chunk; 0 when its lists do not add up. The chunk must
 * stay loaded while the map is used. */
int scenemap_read(struct scenemap *map, const u8 *data, u32 size);
void scenemap_free(struct scenemap *map);

/* A vertex. */
void scenemap_vertex(const struct scenemap *map, int vertex, float out[3]);

/* The walk zone under x z, or -1. */
int scenemap_zone_at(const struct scenemap *map, float x, float z);

/* Of the walk zones under x z, the first floor a ray cast down from
 * FACE_BELOW_FROM over height y meets (floors over one another: a
 * ledge, a stair, a gallery), or -1. The original keeps each
 * character's own zone too (movement +0x44). */
int scenemap_zone_near(const struct scenemap *map, float x, float y, float z);

/* Of the walk zones under x z, the highest whose floor is below height
 * y by more than `gap`, or -1. */
int scenemap_zone_below(const struct scenemap *map, float x, float y, float z, float gap);

/* The struck hotspot (SPOT_STRUCK_FIRST .. LAST) the segment a b goes
 * through: its place in map->spot, or -1 (silver.exe 0x004C082C, the
 * part that tests a polygon). */
int scenemap_spot_crossed(const struct scenemap *map, const float a[3], const float b[3]);

/* A zone's floor height at x z. */
float scenemap_floor(const struct scenemap *map, int zone, float x, float z);

/* The nearest point of a walk zone along the ray from `from` in
 * direction `dir`: its zone, the point in out; -1 when it meets none. */
int scenemap_hit(const struct scenemap *map, const float from[3], const float dir[3], float out[3]);

/* The nearest door whose outline the ray from `from` along `dir` meets,
 * or NULL (the outlines stand up in the doorways). */
const struct scenemap_door *scenemap_door_hit(const struct scenemap *map, const float from[3], const float dir[3]);

/* The door a step from `from` to `to` goes out by, or NULL: ours. The
 * step crosses the door's plane from its near point's side to its stand
 * point's, within half the outline's width of the plane's point. */
const struct scenemap_door *scenemap_door_crossed(const struct scenemap *map, const float from[3], const float to[3]);

/* The hotspot (its place in the map) a ray goes through, or -1. */
int scenemap_spot_hit(const struct scenemap *map, const float from[3], const float dir[3]);

/* The door with a letter (0 = A), or NULL. */
const struct scenemap_door *scenemap_door(const struct scenemap *map, int letter);

#endif /* SLV_SCENEMAP_H */
