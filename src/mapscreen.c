/* mapscreen.c - the map of Jarrah (mapscreen.h) */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "background.h"
#include "font.h"
#include "input.h"
#include "level.h"
#include "invpage.h"
#include "mapscreen.h"
#include "screen.h"
#include "script.h"
#include "sfx.h"
#include "text.h"
#include "util.h"

#define MAP_SCRIPT "levels/map.sct"         /* 0x00588A54 */
#define MAP_PICTURE "levels/jarrah.raw"     /* 0x00588A7C */
#define MAP_FONT "MAPFONT"                  /* bank 28, 0x0053587C */
#define LATER_FONT "FONT"                   /* bank 22, 0x00536053 */
#define TEXT_SECTION "MENU"                 /* 0x00588AAC */
#define TEXT_LATER "LATER"                  /* 0x00588AB4 */

#define PLACE_SIZE 0x24
#define PLACE_LEVEL 0x00
#define PLACE_SCENE 0x04
#define PLACE_DOOR 0x08
#define PLACE_NAME 0x0C
#define PLACE_X 0x14
#define PLACE_Y 0x18
#define PLACE_END 0xFFFFFFFFu               /* a level of -1 ends the table */
#define PLACES_MAX 64                       /* ours: map.sct has 29 */

#define MARKER_GLYPH 0                      /* the font's frame 0, a dot */
/* The shades (0x00536695): a place, the one under the pointer one more,
 * the scene the party is in four more. */
#define SHADE_PLACE 0x10
#define SHADE_HERE 0x14
#define SHADE_HOVERED 1

#define LATER_Y 240                         /* 0x00536120: (640 - width) / 2, 240 */
#define FADE_TICKS 0x32                     /* 0x0050A6F0's third argument */
#define LATER_TICKS 0xB4                    /* 0x0053614F */
#define VIEW_START_X 0.5f                   /* 0x00588A1C: half the picture's spare width */

#define SFX_OPEN 0x60                       /* 0x00535868 */
#define SFX_CLOSE 0x61                      /* 0x00535D7F */
#define SFX_FOCUS 0x62                      /* 0x0053437C */
#define SFX_TRAVEL 0x60                     /* 0x00535CB1 */
#define SFX_REFUSED 0x66                    /* 0x00535C73 */

/* Ours: how the view follows. */
#define EDGE 16                             /* the pointer this near an edge scrolls */
#define EDGE_SPEED 8
#define STICK_SPEED 10.0f
#define FOLLOW_MARGIN 64                    /* a chosen place stays this far in */
#define NEAR_POINTER 12                     /* a tap this near a dot takes it */

#define NATIVE_MAP_ALLOW 11                 /* 0x00536A28 */
#define NATIVE_MAP_FORBID 144               /* 0x00536A70 */

enum phase {                                /* 0x0056B7B4 */
    PHASE_CHOOSE,
    PHASE_FADE_OUT,                         /* 1: the map fades */
    PHASE_LATER_IN,                         /* 2: LATER fades in */
    PHASE_LATER,                            /* 3: and stays */
    PHASE_LATER_OUT                         /* 4: and fades; then the scene change */
};

struct place {
    int level, scene, door;
    const char *name;                       /* its text */
    int x, y;
};

static struct {
    int loaded;
    struct script script;
    struct background picture;
    struct font font, later_font;
    struct text_file text;
    struct place places[PLACES_MAX];
    int count;
    int here_level, here_scene;
    u8 scene_palette[768];
    float view_x, view_y;
    int hovered;                            /* 0x006934B0, -1 none */
    int chosen;                             /* 0x006934B8 */
    enum phase phase;
    int ticks;
    const char *later;                      /* 0x00693478 */
} s;

static u32 word(u32 address)
{
    const u8 *p = script_memory(address, 4);

    return p != NULL ? rd_u32(p) : 0;
}

static u32 flag_address(void)
{
    return (u32)script_variable(SCRIPT_VAR_MAP_ALLOWED);
}

/* silver.exe 0x00536A28 map_allow: f11(), the map may open; the first
 * time, the inventory page shows its button (invpage.h), for the hero
 * 0x00435684 gives (ours: the first selected). */
static s32 native_map_allow(s32 a, s32 b, s32 c, s32 d)
{
    u8 *p = script_memory(flag_address(), 4);

    (void)a, (void)b, (void)c, (void)d;
    if (p != NULL && rd_u32(p) == 0) {
        wr_u32(p, 1);
        invpage_ask(0, 1);
    }
    return 0;
}

/* silver.exe 0x00536A70: f144(), it may not. */
static s32 native_map_forbid(s32 a, s32 b, s32 c, s32 d)
{
    u8 *p = script_memory(flag_address(), 4);

    (void)a, (void)b, (void)c, (void)d;
    if (p != NULL) {
        wr_u32(p, 0);
    }
    return 0;
}

void mapscreen_init_natives(void)
{
    script_set_native(NATIVE_MAP_ALLOW, native_map_allow);
    script_set_native(NATIVE_MAP_FORBID, native_map_forbid);
}

int mapscreen_allowed(void)
{
    return flag_address() != 0 && word(flag_address()) != 0;
}

static int scene_flags(int level, int scene)
{
    u32 entry = level_scene_entry(level, scene);

    return entry != 0 ? (int)word(entry + SCENE_ENTRY_FLAGS) : 0;
}

/* silver.exe 0x00536958: map.sct's places with their scenes' indexes.
 * 0 when one names no scene. */
static int read_places(void)
{
    u32 at = (u32)script_variable(SCRIPT_VAR_MAP_PLACES);
    int ok = 1;

    s.count = 0;
    while (at != 0 && word(at + PLACE_LEVEL) != PLACE_END && s.count < PLACES_MAX) {
        struct place *p = &s.places[s.count];
        const char *level = script_string(word(at + PLACE_LEVEL));
        const char *scene = script_string(word(at + PLACE_SCENE));

        if (level == NULL || scene == NULL || !level_find(level, scene, &p->level, &p->scene)) {
            slv_log("map: no scene %s/%s\n", level != NULL ? level : "?", scene != NULL ? scene : "?");
            ok = 0;
            at += PLACE_SIZE;
            continue;
        }
        p->door = (int)word(at + PLACE_DOOR);
        p->name = script_string(word(at + PLACE_NAME));
        p->x = (int)word(at + PLACE_X);
        p->y = (int)word(at + PLACE_Y);
        s.count++;
        at += PLACE_SIZE;
    }
    return ok && s.count > 0;
}

static int load_places(void)
{
    if (!script_load(&s.script, MAP_SCRIPT) || !script_run(&s.script, 0)) {
        return 0;
    }
    return read_places();
}

/* silver.exe 0x005369C4: the names from the global text. */
static void name_places(void)
{
    const struct text_record *r;
    int i;

    for (i = 0; i < s.count; i++) {
        r = s.places[i].name != NULL ? text_token(&s.text, TEXT_SECTION, s.places[i].name) : NULL;
        if (r != NULL) {
            s.places[i].name = r->text;
        }
    }
    r = text_token(&s.text, TEXT_SECTION, TEXT_LATER);
    s.later = r != NULL ? r->text : TEXT_LATER;
}

static int shown(int i)
{
    return (scene_flags(s.places[i].level, s.places[i].scene) & SCENE_FLAG_VISITED) != 0;
}

static int is_here(int i)
{
    return s.places[i].level == s.here_level && s.places[i].scene == s.here_scene;
}

void mapscreen_close(void)
{
    if (!s.loaded) {
        return;
    }
    script_free(&s.script);
    background_free(&s.picture);
    font_free(&s.font);
    font_free(&s.later_font);
    text_free(&s.text);
    s.loaded = 0;
}

int mapscreen_open(const u8 palette[768], int level, int scene)
{
    int max_x, max_y, i;

    mapscreen_close();
    memset(&s, 0, sizeof(s));
    if (!background_load_raw(&s.picture, MAP_PICTURE) || !font_load(&s.font, MAP_FONT)
        || !font_load(&s.later_font, LATER_FONT) || !text_load(&s.text, TEXT_GLOBAL) || !load_places()) {
        slv_log("map: its files cannot be read\n");
        s.loaded = 1;
        mapscreen_close();
        return 0;
    }
    s.loaded = 1;
    name_places();
    memcpy(s.scene_palette, palette, sizeof(s.scene_palette));
    s.here_level = level;
    s.here_scene = scene;
    s.hovered = -1;
    s.chosen = -1;
    for (i = 0; i < s.count; i++) {     /* ours: a pad starts at the party's place */
        if (shown(i) && (s.chosen < 0 || is_here(i))) {
            s.chosen = i;
        }
    }
    screen_camera_range(s.picture.width, s.picture.height, &max_x, &max_y);
    s.view_x = (float)max_x * VIEW_START_X;     /* 0x0053594F */
    s.view_y = 0.0f;
    sfx_play(SFX_OPEN);
    return 1;
}

/* ---- choosing ---------------------------------------------------------- */

static void place_on_screen(int i, int *x, int *y)
{
    int ox, oy;

    screen_image_origin(s.picture.width, s.picture.height, (int)s.view_x, (int)s.view_y, &ox, &oy);
    *x = ox + s.places[i].x;
    *y = oy + s.places[i].y;
}

static int marker_offset(void)
{
    return s.font.bank.frame_count > MARKER_GLYPH ? s.font.bank.frames[MARKER_GLYPH].x_offset : 0;
}

/* silver.exe 0x0053268C and 0x005326E4: the pointer on a place's dot or
 * its name. */
static int under_pointer(int i)
{
    int x, y, off = marker_offset(), w, px = g_input.pointer_x, py = g_input.pointer_y;

    place_on_screen(i, &x, &y);
    if (abs(px - (x + off)) <= NEAR_POINTER && abs(py - y) <= NEAR_POINTER) {
        return 1;
    }
    w = s.places[i].name != NULL ? font_width(&s.font, s.places[i].name) : 0;
    return px >= x - off && px < x - off + w && py >= y - off - s.font.line_height && py < y - off;
}

/* Ours, for a pad or the keys: the shown place nearest in a direction. */
static int place_toward(int from, float dx, float dy)
{
    int i, best = -1;
    float best_d = 0.0f;

    for (i = 0; i < s.count; i++) {
        float vx, vy, along, d;

        if (i == from || !shown(i)) {
            continue;
        }
        vx = (float)(s.places[i].x - s.places[from].x);
        vy = (float)(s.places[i].y - s.places[from].y);
        along = vx * dx + vy * dy;
        d = sqrtf(vx * vx + vy * vy);
        if (along <= 0.0f || along < d * 0.5f) {    /* within 60 degrees */
            continue;
        }
        d = d * d / along;                          /* nearer the line first */
        if (best < 0 || d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return best;
}

static void clamp_view(void)
{
    int max_x, max_y;

    screen_camera_range(s.picture.width, s.picture.height, &max_x, &max_y);
    s.view_x = s.view_x < 0.0f ? 0.0f : s.view_x > (float)max_x ? (float)max_x : s.view_x;
    s.view_y = s.view_y < 0.0f ? 0.0f : s.view_y > (float)max_y ? (float)max_y : s.view_y;
}

static void follow(int i)
{
    int x, y, left = g_screen.origin_x, right = g_screen.origin_x + g_screen.view_width;

    place_on_screen(i, &x, &y);
    if (x < left + FOLLOW_MARGIN) {
        s.view_x -= (float)(left + FOLLOW_MARGIN - x);
    } else if (x > right - FOLLOW_MARGIN) {
        s.view_x += (float)(x - (right - FOLLOW_MARGIN));
    }
    if (y < FOLLOW_MARGIN) {
        s.view_y -= (float)(FOLLOW_MARGIN - y);
    } else if (y > g_screen.height - FOLLOW_MARGIN) {
        s.view_y += (float)(y - (g_screen.height - FOLLOW_MARGIN));
    }
}

static int pointing(void)
{
    return g_input.last_device == INPUT_DEVICE_MOUSE || g_input.last_device == INPUT_DEVICE_TOUCH;
}

/* silver.exe 0x00535C3B: a place chosen; refused where the party is.
 * Not done: the refusal when 0x005D3C74's +0x14 is set (not known). */
static int choose(int i)
{
    if (i < 0 || is_here(i)) {
        sfx_play(SFX_REFUSED);
        return 0;
    }
    s.chosen = i;
    s.phase = PHASE_FADE_OUT;
    s.ticks = FADE_TICKS;
    sfx_play(SFX_TRAVEL);
    return 1;
}

int mapscreen_choose_named(const char *name)
{
    int i;

    for (i = 0; s.loaded && i < s.count; i++) {
        char where[64];

        snprintf(where, sizeof(where), "%s/%s", level_name(s.places[i].level),
                 level_scene_name(s.places[i].level, s.places[i].scene));
        if ((s.places[i].name != NULL && slv_same_name(s.places[i].name, name)) || slv_same_name(where, name)) {
            if (!shown(i)) {
                slv_log("map: %s not visited yet\n", name);
                return 0;
            }
            return choose(i);
        }
    }
    for (i = 0; s.loaded && i < s.count; i++) {
        slv_log("map: place %s/%s \"%s\"%s\n", level_name(s.places[i].level),
                level_scene_name(s.places[i].level, s.places[i].scene),
                s.places[i].name != NULL ? s.places[i].name : "", shown(i) ? "" : " (not visited)");
    }
    return 0;
}

static enum mapscreen_result choose_tick(void)
{
    int i, was = s.hovered;
    static const struct { int action; float dx, dy; } MOVES[] = {
        { INPUT_UP, 0.0f, -1.0f }, { INPUT_DOWN, 0.0f, 1.0f },
        { INPUT_LEFT, -1.0f, 0.0f }, { INPUT_RIGHT, 1.0f, 0.0f }
    };

    /* 0x00535D3B: Escape, the right button or the map's key again close it. */
    if (input_pressed(INPUT_CANCEL) || input_pressed(INPUT_POINTER_SECONDARY) || input_pressed(INPUT_MAP)) {
        sfx_play(SFX_CLOSE);
        return MAPSCREEN_CLOSED;
    }
    s.view_x += g_input.camera_x * STICK_SPEED;
    s.view_y += g_input.camera_y * STICK_SPEED;
    if (pointing()) {
        if (g_input.last_device == INPUT_DEVICE_MOUSE) {
            if (g_input.pointer_x < g_screen.origin_x + EDGE) {
                s.view_x -= EDGE_SPEED;
            } else if (g_input.pointer_x >= g_screen.origin_x + g_screen.view_width - EDGE) {
                s.view_x += EDGE_SPEED;
            }
            if (g_input.pointer_y < EDGE) {
                s.view_y -= EDGE_SPEED;
            } else if (g_input.pointer_y >= g_screen.height - EDGE) {
                s.view_y += EDGE_SPEED;
            }
        } else if (input_down(INPUT_POINTER_PRIMARY)) {
            s.view_x -= (float)g_input.pointer_dx;     /* a finger drags the map */
            s.view_y -= (float)g_input.pointer_dy;
        }
        clamp_view();
        s.hovered = -1;
        for (i = 0; i < s.count; i++) {
            if (shown(i) && under_pointer(i)) {
                s.hovered = i;
            }
        }
        if (s.hovered >= 0 && s.hovered != was) {
            sfx_play(SFX_FOCUS);
        }
        if (input_pressed(INPUT_POINTER_PRIMARY) && s.hovered >= 0) {
            choose(s.hovered);
        }
        return MAPSCREEN_OPEN;
    }
    for (i = 0; s.chosen >= 0 && i < (int)(sizeof(MOVES) / sizeof(MOVES[0])); i++) {
        int next;

        if (input_pressed((enum input_action)MOVES[i].action)
            && (next = place_toward(s.chosen, MOVES[i].dx, MOVES[i].dy)) >= 0) {
            s.chosen = next;
            sfx_play(SFX_FOCUS);
            follow(next);
        }
    }
    clamp_view();
    s.hovered = s.chosen;
    if (input_pressed(INPUT_CONFIRM)) {
        choose(s.chosen);
    }
    return MAPSCREEN_OPEN;
}

/* ---- drawing ----------------------------------------------------------- */

static void set_palette(const u8 *rgb, int level)
{
    u8 out[768];
    int i;

    for (i = 0; i < 768; i++) {
        out[i] = (u8)(rgb[i] * level / FADE_TICKS);
    }
    out[0] = out[1] = out[2] = 0;       /* the bars black, as the menus */
    screen_set_palette(out);
}

/* silver.exe 0x005364C0 display_location_names: each shown place, its
 * dot and its name. */
static void draw_map(void)
{
    int i, off = marker_offset();

    screen_clear(0);
    screen_draw_image(s.picture.pixels, s.picture.width, s.picture.height, (int)s.view_x, (int)s.view_y);
    for (i = 0; i < s.count; i++) {
        int x, y, shade;

        if (!shown(i)) {
            continue;
        }
        place_on_screen(i, &x, &y);
        shade = (is_here(i) ? SHADE_HERE : SHADE_PLACE) + (i == s.hovered ? SHADE_HOVERED : 0);
        sprite_draw_shaded(&s.font.bank, MARKER_GLYPH, x + off, y, shade, g_screen.pixels, g_screen.width,
                           g_screen.origin_x, 0, g_screen.view_width, g_screen.height);
        if (s.places[i].name != NULL) {
            font_draw(&s.font, s.places[i].name, x - off, y - off, shade, g_screen.pixels, g_screen.width,
                      g_screen.origin_x, 0, g_screen.view_width, g_screen.height);
        }
    }
    screen_draw_bars();
}

/* silver.exe 0x00536006 .. 0x005362A9: LATER in the middle of black. */
static void draw_later(void)
{
    int w = font_width(&s.later_font, s.later);

    screen_clear(0);
    font_draw(&s.later_font, s.later, g_screen.fixed_x + (SCREEN_WIDTH - w) / 2, LATER_Y, 0, g_screen.pixels,
              g_screen.width, 0, 0, g_screen.width, g_screen.height);
    screen_draw_bars();
}

/* silver.exe 0x00535814 state 11, a call a tick. */
enum mapscreen_result mapscreen_tick(void)
{
    enum mapscreen_result r = MAPSCREEN_OPEN;

    if (!s.loaded) {
        return MAPSCREEN_CLOSED;
    }
    switch (s.phase) {
    case PHASE_CHOOSE:
        r = choose_tick();
        draw_map();
        set_palette(s.picture.palette, FADE_TICKS);
        break;
    case PHASE_FADE_OUT:
        draw_map();
        set_palette(s.picture.palette, --s.ticks);
        if (s.ticks <= 0) {
            s.phase = PHASE_LATER_IN;
        }
        break;
    case PHASE_LATER_IN:
        draw_later();
        set_palette(s.scene_palette, FADE_TICKS - s.ticks);
        if (++s.ticks >= FADE_TICKS) {
            s.phase = PHASE_LATER;
            s.ticks = LATER_TICKS;
        }
        break;
    case PHASE_LATER:
        draw_later();
        set_palette(s.scene_palette, FADE_TICKS);
        if (--s.ticks <= 0) {
            s.phase = PHASE_LATER_OUT;
            s.ticks = FADE_TICKS;
        }
        break;
    case PHASE_LATER_OUT:
        draw_later();
        set_palette(s.scene_palette, --s.ticks);
        if (s.ticks <= 0) {
            r = MAPSCREEN_TRAVEL;
        }
        break;
    }
    return r;
}

void mapscreen_destination(int *level, int *scene, int *door)
{
    const struct place *p = s.chosen >= 0 ? &s.places[s.chosen] : NULL;

    *level = p != NULL ? p->level : s.here_level;
    *scene = p != NULL ? p->scene : s.here_scene;
    *door = p != NULL ? p->door : 0;
}

int mapscreen_check(void)
{
    int ok, i;

    memset(&s, 0, sizeof(s));
    if (!level_load_tables()) {
        printf("map: the level tables do not load\n");
        return 0;
    }
    ok = load_places();
    for (i = 0; i < s.count; i++) {
        printf("map place %2d: %-8s %-9s door %c at %3d %3d (%s)\n", i, level_name(s.places[i].level),
               level_scene_name(s.places[i].level, s.places[i].scene), 'A' + s.places[i].door, s.places[i].x,
               s.places[i].y, s.places[i].name != NULL ? s.places[i].name : "");
    }
    script_free(&s.script);
    level_free_tables();
    printf("the map has %d places%s\n", s.count, ok ? "" : ", some not found");
    return ok;
}
