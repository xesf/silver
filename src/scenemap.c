/*
 * scenemap.c - a scene's map (scenemap.h).
 */

#include <stdlib.h>
#include <string.h>

#include <math.h>

#include "scenemap.h"

#define MAP_HEADER 0x468
#define MAP_HEADER_0 0x00
#define MAP_HEADER_0_STRIDE 8
#define MAP_SPANS 0x18              /* count of 8-byte spans */
#define MAP_POLYGONS 0x20
#define MAP_ZONE_COUNT 0x28
#define MAP_ZONE_FIRST 0x2C
#define MAP_SLOTS 0x30              /* door slots, 0x80 bytes each */
#define MAP_SLOT_SIZE 0x80
#define MAP_SLOT_STAND 0x10         /* x, y, z where a character stands */
#define STANDS_ON 8.0f              /* ours: a point this near a floor stands on it */
#define FACE_BELOW_FROM 250.0f      /* 0x00583E64: find_face_below_point casts from this high */
#define MAP_SLOT_NEAR_NORMAL 0x1C   /* a plane on the scene's side: its normal, */
#define MAP_SLOT_NEAR_POINT 0x28    /* and a point of it (0x0053AE22) */
#define MAP_SLOT_DOOR_NORMAL 0x34   /* the door's plane: its normal, */
#define MAP_SLOT_DOOR_POINT 0x40    /* and a point of it (0x0053ADBB) */
#define MAP_WORDS 0x450             /* count of u16 */
#define SPAN_SIZE 8
#define POLYGON_SIZE 0x30
#define POLYGON_TYPE 0x24
#define POLYGON_DOOR 0x2B
#define POLYGON_TO_LEVEL 0x28       /* a door's: signed bytes */
#define POLYGON_TO_SCENE 0x29
#define POLYGON_TO_DOOR 0x2A
#define POLYGON_VERTICES 0x2C
#define POLYGON_TYPE_DOOR 3
#define POLYGON_TYPE_SPOT 4
#define POLYGON_SPOT 0x25           /* a hotspot's number (0x004B3533) */
#define TRIANGLE_WORDS 3
#define POLYGON_ZONE 0x28
#define POLYGON_NORMAL 0x2E
#define POLYGON_TYPE_ZONE 1
#define MAP_VERTICES 0x430
#define MAP_NORMALS 0x438
#define MAP_440 0x440               /* entries of 0x3C, not known */
#define ITEM_440_SIZE 0x3C
#define POINT_SIZE 12               /* the list after the polygons, not known */
#define VECTOR_SIZE 12

/* The findpath graph (0x0047A428 load_findpath_graph). */
#define GRAPH_HEADER 0x28
#define GRAPH_ZONES 0x00
#define GRAPH_WALLS 0x04
#define GRAPH_LINKS 0x08
#define GRAPH_PORTALS 0x0C
#define GRAPH_FOURTH 0x10
#define PORTAL_SIZE 0x24
#define PORTAL_VERTEX 0x04
#define PORTAL_ZONE 0x18
#define WALL_SIZE 0x28
#define WALL_VERTEX 0x04
#define LINK_SIZE 0x30
#define LINK_ZONE 0x04
#define LINK_WALL 0x0C
#define FOURTH_SIZE 0x28
#define NODE_SIZE 0x3C
#define NODE_COUNTS 0x04            /* portals, walls, links, fourth */
#define NODE_POLYGON 0x20
#define NODE_POLYGON_MASK 0xFFFFFFu
#define NODE_KIND_SHIFT 24          /* the first list: kind << 24 | its place in the zone's list of that kind */
#define NODE_KIND_LINK 2            /* kinds: 0 a portal, 1 a wall, 2 a link */
#define GRAPH_ZONES_MAX 4096

static u32 align4(u32 p)
{
    return (p + 3) & ~3u;
}

static float rd_float(const u8 *p)
{
    u32 bits = rd_u32(p);
    float f;

    memcpy(&f, &bits, sizeof(f));
    return f;
}

/* Skips a counted list: a u32 count, then count items of `item` bytes.
 * 0 when it runs past the end. */
static int skip_list(const u8 *data, u32 size, u32 *p, u32 item, u32 *count)
{
    if (*p + 4 > size) {
        return 0;
    }
    *count = rd_u32(data + *p);
    if (*count > (size - *p - 4) / item) {
        return 0;
    }
    *p += 4 + *count * item;
    return 1;
}

/* Reads a u32 index and checks it is below `count`. */
static int index_below(const u8 *p, u32 count, int *out)
{
    u32 v = rd_u32(p);

    *out = (int)v;
    return v < count;
}

/* The vertices, the walk zones and the findpath graph after the
 * polygons at `polygons_at`; every index checked. */
static int read_graph(struct scenemap *map, const u8 *data, u32 size, u32 polygons_at, u32 edge_list)
{
    u32 polygons = (u32)map->polygon_count, p = polygons_at + polygons * POLYGON_SIZE, n, i, k, edge = 0;
    u32 vertices = rd_u32(data + MAP_VERTICES), normals = rd_u32(data + MAP_NORMALS), zone_count, fourth;
    u32 normals_at;
    const u8 *g;

    if (!skip_list(data, size, &p, POINT_SIZE, &n) || vertices > (size - p) / VECTOR_SIZE) {
        return 0;
    }
    map->vertices = data + p;
    map->vertex_count = (int)vertices;
    p += vertices * VECTOR_SIZE;
    normals_at = p;
    if (normals > (size - p) / VECTOR_SIZE) {
        return 0;
    }
    p += normals * VECTOR_SIZE;
    n = rd_u32(data + MAP_440);
    if (n > (size - p) / ITEM_440_SIZE || size - p - n * ITEM_440_SIZE < GRAPH_HEADER) {
        return 0;
    }
    p += n * ITEM_440_SIZE;
    g = data + p;
    zone_count = rd_u32(g + GRAPH_ZONES);
    map->wall_count = (int)rd_u32(g + GRAPH_WALLS);
    map->link_count = (int)rd_u32(g + GRAPH_LINKS);
    map->portal_count = (int)rd_u32(g + GRAPH_PORTALS);
    fourth = rd_u32(g + GRAPH_FOURTH);
    if (zone_count == 0 || zone_count > GRAPH_ZONES_MAX || (u32)map->wall_count > size || (u32)map->link_count > size
        || (u32)map->portal_count > size || fourth > size) {
        return 0;
    }
    p += GRAPH_HEADER;
    if ((u64)map->portal_count * PORTAL_SIZE + (u64)map->wall_count * WALL_SIZE
            + (u64)map->link_count * LINK_SIZE + (u64)fourth * FOURTH_SIZE > size - p) {
        return 0;
    }
    map->zone_count = (int)zone_count;
    map->zones = calloc(zone_count, sizeof(*map->zones));
    map->portals = calloc((size_t)map->portal_count + 1, sizeof(*map->portals));
    map->walls = calloc((size_t)map->wall_count + 1, sizeof(*map->walls));
    map->links = calloc((size_t)map->link_count + 1, sizeof(*map->links));
    if (map->zones == NULL || map->portals == NULL || map->walls == NULL || map->links == NULL) {
        return 0;
    }
    for (i = 0; i < (u32)map->portal_count; i++, p += PORTAL_SIZE) {
        struct scenemap_portal *o = &map->portals[i];

        for (k = 0; k < 2; k++) {
            if (!index_below(data + p + PORTAL_VERTEX + 4 * k, vertices, &o->vertex[k])
                || !index_below(data + p + PORTAL_ZONE + 4 * k, zone_count, &o->zone[k])) {
                return 0;
            }
        }
    }
    for (i = 0; i < (u32)map->wall_count; i++, p += WALL_SIZE) {
        for (k = 0; k < 2; k++) {
            if (!index_below(data + p + WALL_VERTEX + 4 * k, vertices, &map->walls[i][k])) {
                return 0;
            }
        }
    }
    for (i = 0; i < (u32)map->link_count; i++, p += LINK_SIZE) {
        struct scenemap_link *o = &map->links[i];

        for (k = 0; k < 2; k++) {
            if (!index_below(data + p + LINK_ZONE + 4 * k, zone_count, &o->zone[k])
                || !index_below(data + p + LINK_WALL + 4 * k, (u32)map->wall_count, &o->wall[k])) {
                return 0;
            }
        }
    }
    p += fourth * FOURTH_SIZE;

    /* The zones: each node, its polygon, and its lists. */
    for (i = 0; i < zone_count; i++) {
        u32 counts[4], lists, polygon;
        const u8 *poly;
        struct scenemap_zone *z = &map->zones[i];
        int normal;

        if (size - p < NODE_SIZE) {
            return 0;
        }
        for (k = 0; k < 4; k++) {
            counts[k] = rd_u32(data + p + NODE_COUNTS + 4 * k);
            if (counts[k] > size) {
                return 0;
            }
        }
        polygon = rd_u32(data + p + NODE_POLYGON) & NODE_POLYGON_MASK;
        if (polygon >= polygons) {
            return 0;
        }
        poly = data + polygons_at + polygon * POLYGON_SIZE;
        if (poly[POLYGON_TYPE] != POLYGON_TYPE_ZONE || rd_u32(poly + POLYGON_ZONE) != i) {
            return 0;
        }
        p += NODE_SIZE;
        lists = 2 * (counts[0] + counts[1]) + counts[2] + counts[3];
        if (lists > (size - p) / 4) {
            return 0;
        }
        /* The polygon's edges, each a portal, wall or link (its place in
         * the zone's list of that kind), then the zone's portals, walls,
         * links and fourth (the scene's numbers). */
        for (k = 0; k < counts[0] + counts[1]; k++) {
            u32 v = rd_u32(data + p + 4 * k), what = v >> NODE_KIND_SHIFT, index = v & NODE_POLYGON_MASK;

            if (what > NODE_KIND_LINK || index >= counts[what]) {
                return 0;
            }
        }
        {
            const u32 limit[4] = { (u32)map->portal_count, (u32)map->wall_count, (u32)map->link_count, fourth };
            u32 at = p + 4 * (counts[0] + counts[1]), j;

            for (j = 0; j < 4; j++) {
                for (k = 0; k < counts[j]; k++, at += 4) {
                    if (rd_u32(data + at) >= limit[j]) {
                        return 0;
                    }
                }
            }
        }
        p += 4 * lists;
        z->vertex_count = rd_u16(poly + POLYGON_VERTICES);
        normal = rd_u16(poly + POLYGON_NORMAL);
        if ((u32)normal >= normals) {
            return 0;
        }
        for (k = 0; k < 3; k++) {
            z->normal[k] = rd_float(data + normals_at + VECTOR_SIZE * (u32)normal + 4 * k);
        }
        /* Its vertex numbers: those of the polygons before it skipped. */
        edge = 0;
        for (k = 0; k < polygon; k++) {
            edge += rd_u16(data + polygons_at + k * POLYGON_SIZE + POLYGON_VERTICES);
        }
        z->vertices = data + edge_list + 2 * edge;
        for (k = 0; k < (u32)z->vertex_count; k++) {
            if (rd_u16(z->vertices + 2 * k) >= vertices) {
                return 0;
            }
        }
    }
    return p == size;
}

void scenemap_free(struct scenemap *map)
{
    free(map->zones);
    free(map->portals);
    free(map->walls);
    free(map->links);
    map->zones = NULL;
    map->portals = NULL;
    map->walls = NULL;
    map->links = NULL;
    map->zone_count = map->portal_count = map->wall_count = map->link_count = 0;
}

void scenemap_vertex(const struct scenemap *map, int vertex, float out[3])
{
    int k;

    for (k = 0; k < 3; k++) {
        out[k] = rd_float(map->vertices + VECTOR_SIZE * (u32)vertex + 4 * (u32)k);
    }
}

/* Whether x z is inside a zone (a convex polygon, either winding). */
static int inside(const struct scenemap *map, const struct scenemap_zone *z, float x, float z_)
{
    int k, in = 0;

    /* Even-odd: a zone's outline need not be convex (CELLS' lower
     * floor has one of 9 corners); the original casts at its triangles. */
    for (k = 0; k < z->vertex_count; k++) {
        float a[3], b[3];

        scenemap_vertex(map, rd_u16(z->vertices + 2 * (u32)k), a);
        scenemap_vertex(map, rd_u16(z->vertices + 2 * (u32)((k + 1) % z->vertex_count)), b);
        if ((a[2] > z_) != (b[2] > z_)
            && x < a[0] + (z_ - a[2]) * (b[0] - a[0]) / (b[2] - a[2])) {
            in = !in;
        }
    }
    return in;
}

int scenemap_zone_at(const struct scenemap *map, float x, float z)
{
    int i;

    for (i = 0; i < map->zone_count; i++) {
        if (inside(map, &map->zones[i], x, z)) {
            return i;
        }
    }
    return -1;
}

/* silver.exe 0x004DDB08 find_face_below_point: a ray cast down
 * (0x004C082C) from FACE_BELOW_FROM above the point, so the first floor
 * it meets. */
int scenemap_zone_near(const struct scenemap *map, float x, float y, float z)
{
    int i, best = -1;
    float top = 0, gap = 0;

    /* Ours: the floor the point stands on, when there is one, for the
     * original's own zone of each character (movement +0x44), which we
     * do not keep: a floor less than FACE_BELOW_FROM above it is not
     * the one it walks on. */
    for (i = 0; i < map->zone_count; i++) {
        if (inside(map, &map->zones[i], x, z)) {
            float d = fabsf(scenemap_floor(map, i, x, z) - y);

            if (d <= STANDS_ON && (best < 0 || d < gap)) {
                best = i;
                gap = d;
            }
        }
    }
    if (best >= 0) {
        return best;
    }
    for (i = 0; i < map->zone_count; i++) {
        if (inside(map, &map->zones[i], x, z)) {
            float f = scenemap_floor(map, i, x, z);

            if (f <= y + FACE_BELOW_FROM && (best < 0 || f > top)) {
                best = i;
                top = f;
            }
        }
    }
    return best;
}

int scenemap_zone_below(const struct scenemap *map, float x, float y, float z, float gap)
{
    int i, best = -1;
    float top = 0;

    for (i = 0; i < map->zone_count; i++) {
        if (inside(map, &map->zones[i], x, z)) {
            float f = scenemap_floor(map, i, x, z);

            if (f < y - gap && (best < 0 || f > top)) {
                best = i;
                top = f;
            }
        }
    }
    return best;
}

float scenemap_floor(const struct scenemap *map, int zone, float x, float z)
{
    const struct scenemap_zone *o = &map->zones[zone];
    float v[3];

    scenemap_vertex(map, rd_u16(o->vertices), v);
    if (o->normal[1] > -1e-4f && o->normal[1] < 1e-4f) {
        return v[1];
    }
    return v[1] - (o->normal[0] * (x - v[0]) + o->normal[2] * (z - v[2])) / o->normal[1];
}

int scenemap_hit(const struct scenemap *map, const float from[3], const float dir[3], float out[3])
{
    float best = 0;
    int i, k, found = -1;

    for (i = 0; i < map->zone_count; i++) {
        const struct scenemap_zone *z = &map->zones[i];
        float v[3], p[3], t, along = 0, to = 0;

        scenemap_vertex(map, rd_u16(z->vertices), v);
        for (k = 0; k < 3; k++) {
            along += z->normal[k] * dir[k];
            to += z->normal[k] * (v[k] - from[k]);
        }
        if (along > -1e-6f && along < 1e-6f) {
            continue;
        }
        t = to / along;
        if (t <= 0 || (found >= 0 && t >= best)) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            p[k] = from[k] + dir[k] * t;
        }
        if (inside(map, z, p[0], p[2])) {
            best = t;
            found = i;
            out[0] = p[0];
            out[1] = scenemap_floor(map, i, p[0], p[2]);
            out[2] = p[2];
        }
    }
    return found;
}

/* silver.exe 0x004BCA64 scene_map_load, the walk to the polygons, and
 * its loop over the zones' doors. */
int scenemap_read(struct scenemap *map, const u8 *data, u32 size)
{
    u32 p = MAP_HEADER, vertex_words, edge_words, triangle_words, spans, words, polygons;
    u32 used_vertices = 0, used_edges = 0, used_triangles = 0, first, zones, i, k, edge, edge_list;

    memset(map, 0, sizeof(*map));
    if (size < MAP_HEADER || !skip_list(data, size, &p, 2, &vertex_words)) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        map->header_0[i] = rd_f32(data + MAP_HEADER_0 + MAP_HEADER_0_STRIDE * i);
    }
    p = align4(p);
    spans = rd_u32(data + MAP_SPANS);
    if (spans > (size - p) / SPAN_SIZE) {
        return 0;
    }
    for (i = 0; i < spans; i++) {
        s16 n = (s16)rd_u16(data + p + SPAN_SIZE * i);

        used_vertices += (u32)(n > 0 ? n : 0);
    }
    p += spans * SPAN_SIZE;
    words = rd_u32(data + MAP_WORDS);
    if (words > (size - p) / 2) {
        return 0;
    }
    p = align4(p + 2 * words);
    edge_list = p + 4;
    if (!skip_list(data, size, &p, 2, &edge_words)) {
        return 0;
    }
    p = align4(p);
    if (!skip_list(data, size, &p, 4, &triangle_words)) {
        return 0;
    }
    polygons = rd_u32(data + MAP_POLYGONS);
    if (polygons > (size - p) / POLYGON_SIZE) {
        return 0;
    }
    for (i = 0; i < polygons; i++) {
        u32 n = rd_u16(data + p + POLYGON_SIZE * i + POLYGON_VERTICES);

        if (n < 2) {
            return 0;
        }
        used_edges += n;
        used_triangles += (n - 2) * TRIANGLE_WORDS;
    }
    first = rd_u32(data + MAP_ZONE_FIRST);
    zones = rd_u32(data + MAP_ZONE_COUNT);
    if (used_vertices != vertex_words || used_edges != edge_words
        || used_triangles != triangle_words || first > polygons || zones > polygons - first) {
        return 0;
    }
    map->polygon_count = (int)polygons;
    if (!read_graph(map, data, size, p, edge_list)) {
        scenemap_free(map);
        return 0;
    }
    for (i = first; i < first + zones; i++) {
        const u8 *zone = data + p + POLYGON_SIZE * i;
        struct scenemap_door *door;
        const u8 *stand;
        int slot;

        if (zone[POLYGON_TYPE] == POLYGON_TYPE_SPOT) {
            struct scenemap_spot *spot;
            const u8 *v;
            int n = rd_u16(zone + POLYGON_VERTICES);

            if (map->spot_count == SCENEMAP_SPOTS_MAX || n == 0) {
                scenemap_free(map);
                return 0;
            }
            spot = &map->spot[map->spot_count++];
            spot->id = zone[POLYGON_SPOT];
            edge = 0;
            for (k = 0; k < i; k++) {
                edge += rd_u16(data + p + k * POLYGON_SIZE + POLYGON_VERTICES);
            }
            v = data + edge_list + 2 * edge;
            spot->vertex_count = n;
            spot->vertices = v;
            memset(spot->centre, 0, sizeof(spot->centre));
            for (k = 0; k < (u32)n; k++) {
                float at[3];

                if (rd_u16(v + 2 * k) >= (u32)map->vertex_count) {
                    scenemap_free(map);
                    return 0;
                }
                scenemap_vertex(map, rd_u16(v + 2 * k), at);
                spot->centre[0] += at[0] / (float)n;
                spot->centre[1] += at[1] / (float)n;
                spot->centre[2] += at[2] / (float)n;
            }
            continue;
        }
        if (zone[POLYGON_TYPE] != POLYGON_TYPE_DOOR) {
            continue;
        }
        if (map->door_count == SCENEMAP_DOORS_MAX) {
            scenemap_free(map);
            return 0;
        }
        slot = zone[POLYGON_DOOR] >> 4;
        if (MAP_SLOTS + (u32)slot * MAP_SLOT_SIZE + MAP_SLOT_DOOR_POINT + 12 > MAP_HEADER) {
            scenemap_free(map);
            return 0;
        }
        stand = data + MAP_SLOTS + (u32)slot * MAP_SLOT_SIZE + MAP_SLOT_STAND;
        door = &map->door[map->door_count++];
        door->letter = zone[POLYGON_DOOR] & 0x0F;
        door->to_level = (s8)zone[POLYGON_TO_LEVEL];
        door->to_scene = (s8)zone[POLYGON_TO_SCENE];
        door->to_door = (s8)zone[POLYGON_TO_DOOR];
        door->vertex_count = rd_u16(zone + POLYGON_VERTICES);
        edge = 0;
        for (k = 0; k < i; k++) {
            edge += rd_u16(data + p + k * POLYGON_SIZE + POLYGON_VERTICES);
        }
        door->vertices = data + edge_list + 2 * edge;
        for (k = 0; k < (u32)door->vertex_count; k++) {
            if (rd_u16(door->vertices + 2 * k) >= (u32)map->vertex_count) {
                scenemap_free(map);
                return 0;
            }
        }
        door->x = rd_float(stand);
        door->y = rd_float(stand + 4);
        door->z = rd_float(stand + 8);
        for (k = 0; k < 3; k++) {
            door->near_normal[k] = rd_float(stand - MAP_SLOT_STAND + MAP_SLOT_NEAR_NORMAL + 4 * k);
            door->near_point[k] = rd_float(stand - MAP_SLOT_STAND + MAP_SLOT_NEAR_POINT + 4 * k);
            door->normal[k] = rd_float(stand - MAP_SLOT_STAND + MAP_SLOT_DOOR_NORMAL + 4 * k);
            door->point[k] = rd_float(stand - MAP_SLOT_STAND + MAP_SLOT_DOOR_POINT + 4 * k);
        }
    }
    return 1;
}

/* Whether p, on the plane of polygon v[0..n), is inside it: the signs
 * of the edges' crossings with the normal agree. */
static int inside_3d(const struct scenemap *map, const struct scenemap_door *door, const float normal[3], const float p[3])
{
    int i, k, sign = 0;

    for (i = 0; i < door->vertex_count; i++) {
        float a[3], b[3], e[3], q[3], c[3], dot;

        scenemap_vertex(map, rd_u16(door->vertices + 2 * i), a);
        scenemap_vertex(map, rd_u16(door->vertices + 2 * ((i + 1) % door->vertex_count)), b);
        for (k = 0; k < 3; k++) {
            e[k] = b[k] - a[k];
            q[k] = p[k] - a[k];
        }
        c[0] = e[1] * q[2] - e[2] * q[1];
        c[1] = e[2] * q[0] - e[0] * q[2];
        c[2] = e[0] * q[1] - e[1] * q[0];
        dot = c[0] * normal[0] + c[1] * normal[1] + c[2] * normal[2];
        if (dot != 0) {
            if (sign != 0 && (dot > 0) != (sign > 0)) {
                return 0;
            }
            sign = dot > 0 ? 1 : -1;
        }
    }
    return 1;
}

const struct scenemap_door *scenemap_door_hit(const struct scenemap *map, const float from[3], const float dir[3])
{
    const struct scenemap_door *found = NULL;
    float best = 0;
    int i, k;

    for (i = 0; i < map->door_count; i++) {
        const struct scenemap_door *d = &map->door[i];
        float a[3], b[3], c[3], n[3], p[3], t, along = 0, to = 0;

        if (d->vertex_count < 3) {
            continue;
        }
        scenemap_vertex(map, rd_u16(d->vertices), a);
        scenemap_vertex(map, rd_u16(d->vertices + 2), b);
        scenemap_vertex(map, rd_u16(d->vertices + 4), c);
        n[0] = (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]);
        n[1] = (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]);
        n[2] = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        for (k = 0; k < 3; k++) {
            along += n[k] * dir[k];
            to += n[k] * (a[k] - from[k]);
        }
        if (along == 0) {
            continue;
        }
        t = to / along;
        if (t <= 0 || (found != NULL && t >= best)) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            p[k] = from[k] + dir[k] * t;
        }
        if (inside_3d(map, d, n, p)) {
            found = d;
            best = t;
        }
    }
    return found;
}

static float side(const float n[3], const float p[3], const float v[3])
{
    return n[0] * (v[0] - p[0]) + n[1] * (v[1] - p[1]) + n[2] * (v[2] - p[2]);
}

/* Half the outline's widest span on the floor. */
static float half_width(const struct scenemap *map, const struct scenemap_door *door)
{
    float best = 0;
    int i, j;

    for (i = 0; i < door->vertex_count; i++) {
        float a[3];

        scenemap_vertex(map, rd_u16(door->vertices + 2 * i), a);
        for (j = i + 1; j < door->vertex_count; j++) {
            float b[3], d;

            scenemap_vertex(map, rd_u16(door->vertices + 2 * j), b);
            d = sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[2] - b[2]) * (a[2] - b[2]));
            if (d > best) {
                best = d;
            }
        }
    }
    return best / 2;
}

const struct scenemap_door *scenemap_door_crossed(const struct scenemap *map, const float from[3], const float to[3])
{
    int i;

    for (i = 0; i < map->door_count; i++) {
        const struct scenemap_door *d = &map->door[i];
        float stand[3], near_side, a, b, t, x, z;

        stand[0] = d->x;
        stand[1] = d->y;
        stand[2] = d->z;
        near_side = side(d->normal, d->point, d->near_point);
        if (near_side * side(d->normal, d->point, stand) >= 0) {
            continue;                   /* not a way out we can tell */
        }
        a = side(d->normal, d->point, from);
        b = side(d->normal, d->point, to);
        if (a * near_side < 0 || b * near_side > 0 || a == b) {
            continue;
        }
        t = a / (a - b);
        x = from[0] + (to[0] - from[0]) * t - d->point[0];
        z = from[2] + (to[2] - from[2]) * t - d->point[2];
        if (sqrtf(x * x + z * z) <= half_width(map, d)) {
            return d;
        }
    }
    return NULL;
}

/* silver.exe 0x004B7C28 scene_door_find */
const struct scenemap_door *scenemap_door(const struct scenemap *map, int letter)
{
    int i;

    for (i = 0; i < map->door_count; i++) {
        if (map->door[i].letter == letter) {
            return &map->door[i];
        }
    }
    return NULL;
}

static int spot_between(const struct scenemap *map, const float a[3], const float b[3], int struck)
{
    int i, k;

    for (i = 0; map != NULL && i < map->spot_count; i++) {
        const struct scenemap_spot *spot = &map->spot[i];
        float n[3] = { 0, 0, 0 }, p[3], first[3], da, db, t;
        int u, w, inside = 0;

        if ((struck && (spot->id < SPOT_STRUCK_FIRST || spot->id > SPOT_STRUCK_LAST)) || spot->vertex_count < 3) {
            continue;
        }
        /* Its plane (Newell's normal). */
        for (k = 0; k < spot->vertex_count; k++) {
            float c[3], d[3];

            scenemap_vertex(map, rd_u16(spot->vertices + 2 * k), c);
            scenemap_vertex(map, rd_u16(spot->vertices + 2 * ((k + 1) % spot->vertex_count)), d);
            n[0] += (c[1] - d[1]) * (c[2] + d[2]);
            n[1] += (c[2] - d[2]) * (c[0] + d[0]);
            n[2] += (c[0] - d[0]) * (c[1] + d[1]);
        }
        scenemap_vertex(map, rd_u16(spot->vertices), first);
        da = n[0] * (a[0] - first[0]) + n[1] * (a[1] - first[1]) + n[2] * (a[2] - first[2]);
        db = n[0] * (b[0] - first[0]) + n[1] * (b[1] - first[1]) + n[2] * (b[2] - first[2]);
        if ((da > 0 && db > 0) || (da < 0 && db < 0) || da == db) {
            continue;
        }
        t = da / (da - db);
        for (k = 0; k < 3; k++) {
            p[k] = a[k] + t * (b[k] - a[k]);
        }
        /* Inside it, seen along the normal's largest axis. */
        if (fabsf(n[0]) >= fabsf(n[1]) && fabsf(n[0]) >= fabsf(n[2])) {
            u = 1, w = 2;
        } else if (fabsf(n[1]) >= fabsf(n[2])) {
            u = 0, w = 2;
        } else {
            u = 0, w = 1;
        }
        for (k = 0; k < spot->vertex_count; k++) {
            float c[3], d[3];

            scenemap_vertex(map, rd_u16(spot->vertices + 2 * k), c);
            scenemap_vertex(map, rd_u16(spot->vertices + 2 * ((k + 1) % spot->vertex_count)), d);
            if ((c[w] > p[w]) != (d[w] > p[w]) && p[u] < c[u] + (d[u] - c[u]) * (p[w] - c[w]) / (d[w] - c[w])) {
                inside = !inside;
            }
        }
        if (inside) {
            return i;
        }
    }
    return -1;
}

int scenemap_spot_crossed(const struct scenemap *map, const float a[3], const float b[3])
{
    return spot_between(map, a, b, 1);
}

#define RAY_FAR 100000.0f
int scenemap_spot_hit(const struct scenemap *map, const float from[3], const float dir[3])
{
    float length = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]), to[3];
    int k;

    if (length <= 0) {
        return -1;
    }
    for (k = 0; k < 3; k++) {
        to[k] = from[k] + dir[k] / length * RAY_FAR;
    }
    return spot_between(map, from, to, 0);
}

