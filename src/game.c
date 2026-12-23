/*
 * game.c - the game's states and its loop (game.h).
 *
 * Only the main menu is reimplemented so far. START comes back to the
 * menu (the game is not there yet), QUIT ends the program.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "background.h"
#include "banks.h"
#include "clock.h"
#include "font.h"
#include "game.h"
#include "gameover.h"
#include "generate.h"
#include "glow.h"
#include "lift.h"
#include "lightray.h"
#include "summon.h"
#include "teleport.h"
#include "history.h"
#include "particle.h"
#include "party.h"
#include "floatnum.h"
#include "fxscript.h"
#include "fxwave.h"
#include "orbital.h"
#include "psys.h"
#include "potion.h"
#include "input.h"
#include "level.h"
#include "invpage.h"
#include "mapscreen.h"
#include "menu.h"
#include "options.h"
#include "mixer.h"
#include "object.h"
#include "platform.h"
#include "sceneanim.h"
#include "scenemap.h"
#include "screen.h"
#include "script.h"
#include "sfx.h"
#include "stream.h"
#include "actors.h"
#include "camera.h"
#include "charanim.h"
#include "charfx.h"
#include "combat.h"
#include "scroll.h"
#include "silvorb.h"
#include "control.h"
#include "credits.h"
#include "dialog.h"
#include "movement.h"
#include "ground.h"
#include "debugmenu.h"
#include "piemenu.h"
#include "show.h"
#include "player.h"
#include "projectile.h"
#include "route.h"
#include "treasure.h"
#include "use.h"
#include "door.h"
#include "textbox.h"
#include "smacker.h"
#include "sprite.h"
#include "text.h"
#include "util.h"
#include "movie.h"
#include "pie.h"
#include "save.h"

#define MENU_VIDEO "intro/silver2.smk"     /* 0x00574B00 */
/* The fixed colours: the original reads "%sfixed.pal" from its install
 * folder (0x004467F4), where the CD's installer copies SETUP/FIXED.PAL; the
 * Steam release has it next to silver/. */
static const char *const FIXED_PALETTE[] = { "fixed.pal", "../fixed.pal", "../setup/fixed.pal" };
#define FIXED_COLOURS 32                    /* 0x60 bytes over the video's palette */
#define MENU_PARCHMENT "levels/MENU.RAW"    /* 0x00531654: SILVER\\LEVELS\\menu.raw */
#define MENU_FONT "FONT"
#define MENU_SMALL_FONT "SMALFONT"
#define CURSOR_BANK "MOUSE"
#define SLIDER_BANK "SLIDER"     /* the options' sliders (0x005D6FA8 + 0xA0) */
#define CURSOR_FRAME 0                      /* 0x00413A98 */
#define SPOT_ITEM_BLINK 0x18        /* pointer_choose 0x004B5F5A: shown while the tick has these bits */
#define SPOT_ITEM_DX 13             /* 0x004B5FA6: right of the pointer */
#define SPOT_ITEM_DY 20             /* 0x004B5FB7: below it */
#define FOCUS_MARK_GAP 4                    /* ours: the focus mark this far above the thing */
#define FADE_TICKS 64                       /* 0x00413E14: 0x40 */
#define SKIP_MOST 6                         /* ours: ticks in a row without a picture */
#define TICK_MS 16                          /* see main_menu below */
#define SHOT_TICKS (FADE_TICKS + 10)        /* --shot: past the fade in */

static struct {
    enum game_state state;
    int running;
    int window;                 /* 0 when making a --shot */

    /* The main menu's resources (state_main_menu 0x004132D0). */
    int menu_open;
    struct smacker video;
    struct background parchment;
    struct font font, small_font;
    struct sprite_bank cursor;
    struct sprite_bank marks;   /* ours: MOUSE.SPR again, the focus mark in play */
    int marks_loaded;
    struct sprite_bank slider;
    struct text_file text;
    u32 video_clock;            /* ms of video still to show */
    u8 fixed[768];              /* fixed.pal */
    u8 palette[768];            /* the video's, with the fixed colours */
    enum menu_result leaving;   /* fading out towards it */
    int fade;                   /* ticks of the fade still to run */
    int fading_out;
    int idle;                   /* 0x0055CA64: ticks left with no input before the intro */
    int in_game_menu;           /* state 6's or 8's assets are loaded */
    int load_slot;              /* the game a LOAD page chose (state 7) */
    int last_pointer_x, last_pointer_y;

    /* A full screen movie (game states 4 and 16). */
    struct movie *movie;
    u32 movie_ms;
    u8 *rgbx;                   /* its frame, true colour */
    int present_rgbx;           /* this tick shows rgbx, not the screen */
    int skip_draw;              /* ours: this tick draws nothing (a slow host) */
} g;

#define MENU_IDLE_TICKS 2000    /* 0x00413A52 */
#define INTRO_MOVIE "INTRO.AVI" /* 0x00575160, 0x00574B6C */

/* ---- the palette fade ------------------------------------------------- */

/* silver.exe 0x00413E14 palette_fade_start, 0x004140B8 palette_fade_step
 * The palette at `level` (0 black .. FADE_TICKS full). The original
 * steps each component in 16.16 fixed point; this scales it, which
 * differs by at most one step. */
static void set_faded_palette(const u8 *rgb, int level)
{
    u8 out[768];
    int i;

    for (i = 0; i < 768; i++) {
        out[i] = (u8)((rgb[i] * level) / FADE_TICKS);
    }
    screen_set_palette(out);
}

/* ---- the main menu ---------------------------------------------------- */

/* silver.exe 0x004467F4 fixed_pal_load
 * fixed.pal, 256 colours of 8-bit components. Its first
 * FIXED_COLOURS are the text and cursor colours of every screen. */
static void load_fixed_palette(void)
{
    size_t size = 0;
    u8 *data = NULL;
    size_t i;

    for (i = 0; i < sizeof(FIXED_PALETTE) / sizeof(FIXED_PALETTE[0]) && data == NULL; i++) {
        data = slv_load_file(FIXED_PALETTE[i], &size);
    }
    if (data == NULL || size != sizeof(g.fixed)) {
        slv_fatal("Cannot read fixed.pal. It is SETUP/FIXED.PAL on CD 1, and next to the Steam "
                  "release's silver/ folder: copy it into the data folder (README.md).");
    }
    memcpy(g.fixed, data, sizeof(g.fixed));
    free(data);
}

/* silver.exe 0x00413449 state_main_menu (its palette), 0x0053111C
 * menu_parchment_enter: the video's palette, its first colours
 * from fixed.pal. The parchment's pages (0x0053111C) use its own whole
 * palette. Either way the first colour is black. */
static void menu_palette(void)
{
    if (menu_on_parchment()) {
        memcpy(g.palette, g.parchment.palette, sizeof(g.palette));
    } else {
        memcpy(g.palette, g.video.palette, sizeof(g.palette));
        memcpy(g.palette, g.fixed, FIXED_COLOURS * 3);
    }
    g.palette[0] = g.palette[1] = g.palette[2] = 0;
}

static void menu_assets_load(void);

static void menu_assets_free(void)
{
    background_free(&g.parchment);
    font_free(&g.font);
    font_free(&g.small_font);
    sprite_bank_free(&g.cursor);
    sprite_bank_free(&g.slider);
    text_free(&g.text);
}

static void main_menu_close(void)
{
    smacker_close(&g.video);
    menu_assets_free();
    g.menu_open = 0;
}

/* silver.exe 0x004132D0 state_main_menu (its first call): the video, the banks, the
 * text, the cursor at the centre. */
static void main_menu_enter(void)
{
    load_fixed_palette();
    if (!smacker_open(&g.video, MENU_VIDEO)) {
        slv_fatal("Cannot read %s. Copy the game's files into data/ (README.md).", MENU_VIDEO);
    }
    menu_assets_load();
    if (!smacker_next(&g.video)) {
        slv_fatal("%s is damaged", MENU_VIDEO);
    }
    g.video_clock = 0;
    menu_open(g_menu_main, &g.font, &g.small_font, &g.slider, &g.text);
    g.leaving = MENU_RESULT_NONE;
    g.fade = FADE_TICKS;
    g.fading_out = 0;
    g.menu_open = 1;
}

/* The parchment, the fonts, the cursor and the global text: the main
 * menu's and the in-game menu's. */
static void menu_assets_load(void)
{
    if (!background_load_raw(&g.parchment, MENU_PARCHMENT)) {
        slv_fatal("Cannot read %s", MENU_PARCHMENT);
    }
    if (!font_load(&g.font, MENU_FONT) || !font_load(&g.small_font, MENU_SMALL_FONT)
        || !sprite_bank_load(&g.cursor, CURSOR_BANK) || !sprite_bank_load(&g.slider, SLIDER_BANK)) {
        slv_fatal("Cannot read the menu's sprites (sprites/FONT.SPR, SMALFONT.SPR, MOUSE.SPR, SLIDER.SPR)");
    }
    if (!text_load(&g.text, TEXT_GLOBAL)) {
        slv_fatal("Cannot read %s", TEXT_GLOBAL);
    }
}

static void draw_cursor(void)
{
    if (!input_pointer_shown()) {
        return;                 /* a pad and the keyboard have none */
    }
    sprite_draw(&g.cursor, CURSOR_FRAME, g_input.pointer_x, g_input.pointer_y, g_screen.pixels,
                g_screen.width, 0, 0, g_screen.width, g_screen.height);
}

/* The game's screens' pointer (0x004B56C8): in play its frame is by what
 * is under it, with the item a hotspot wants blinking beside it. */
static void draw_pointer(int in_play)
{
    u32 icon = 0;
    int frame;

    if (!input_pointer_shown() || gameover_active()
        || (!g.marks_loaded && (g.marks_loaded = sprite_bank_load(&g.marks, CURSOR_BANK) ? 1 : -1) < 0)
        || g.marks_loaded < 0) {
        return;
    }
    frame = in_play ? player_pointer(CURSOR_FRAME, &icon) : CURSOR_FRAME;
    if (frame >= g.marks.frame_count) {
        frame = CURSOR_FRAME;
    }
    sprite_draw(&g.marks, frame, g_input.pointer_x, g_input.pointer_y, g_screen.pixels, g_screen.width, 0, 0,
                g_screen.width, g_screen.height);
    if (icon != 0 && (g_tick_count & SPOT_ITEM_BLINK)) {
        piemenu_draw_icon(icon, g_input.pointer_x + SPOT_ITEM_DX, g_input.pointer_y + SPOT_ITEM_DY);
    }
}

/* silver.exe 0x0041360C main_menu_tick: the video, the menu, the cursor, and the
 * fade before the next state. The original runs a tick a screen refresh
 * and the video a frame a tick; here the loop runs at about 60 ticks a
 * second and the video at its own rate (40 ms a frame). */
static enum game_state main_menu_tick(void)
{
    enum menu_result result;
    int level;

    if (!g.menu_open) {
        main_menu_enter();
    }

    if (g.leaving == MENU_RESULT_NONE) {
        result = menu_step();
        if (options_language_changed()) {
            /* Ours: the new language's texts and fonts (and, for some,
             * its parchment). */
            menu_assets_free();
            menu_assets_load();
            menu_refresh();
        }
        /* 0x00413999: any input starts the count again; at its end the
         * intro plays, when there is one. */
        if (g_input.down != 0 || g_input.pressed != 0 || g_input.pointer_x != g.last_pointer_x
            || g_input.pointer_y != g.last_pointer_y) {
            g.idle = MENU_IDLE_TICKS;
        } else if (--g.idle <= 0 && g.window && movie_available(INTRO_MOVIE)) {
            result = MENU_RESULT_IDLE_MOVIE;
        }
        g.last_pointer_x = g_input.pointer_x;
        g.last_pointer_y = g_input.pointer_y;
        if (result == MENU_RESULT_LOAD) {
            g.load_slot = menu_slot();
        }
        if (result != MENU_RESULT_NONE) {
            g.leaving = result;
            g.fading_out = 1;
            g.fade = FADE_TICKS;
        }
    }

    /* Over the parchment the video stands still (0x00530EAC draws the
     * parchment once). */
    screen_clear(0);
    if (menu_on_parchment()) {
        screen_draw_image(g.parchment.pixels, g.parchment.width, g.parchment.height, 0, 0);
    } else {
        g.video_clock += TICK_MS;
        while (g.video_clock >= (u32)g.video.frame_ms) {
            g.video_clock -= (u32)g.video.frame_ms;
            if (!smacker_next(&g.video)) {
                slv_fatal("%s is damaged", MENU_VIDEO);
            }
        }
        screen_draw_image(g.video.pixels, g.video.width, g.video.height, 0, 0);
    }
    menu_draw();
    draw_cursor();
    screen_draw_bars();

    if (g.fade > 0) {
        g.fade--;
    }
    level = g.fading_out ? g.fade : FADE_TICKS - g.fade;
    menu_palette();
    set_faded_palette(g.palette, level);

    if (g.fading_out && g.fade == 0) {
        enum menu_result leaving = g.leaving;

        main_menu_close();
        if (leaving == MENU_RESULT_QUIT) {
            return GAME_STATE_QUIT;
        }
        if (leaving == MENU_RESULT_IDLE_MOVIE) {
            return GAME_STATE_PLAY_AVI;
        }
        if (leaving == MENU_RESULT_LOAD) {
            return GAME_STATE_START_LOADED;
        }
        return GAME_STATE_NEW_GAME;
    }
    return GAME_STATE_MAIN_MENU;
}

/* ---- a new game, the game --------------------------------------------- */

#define CAMERA_SPEED 8.0f   /* pixels a tick at full stick */

/* A scene script's entries the engine runs (silver.exe 0x004BBBD8). */
enum {
    SCENE_ENTRY_START = 0,      /* the scene is set up */
    SCENE_ENTRY_OBJECT = 1,     /* each tick, by its object (0x004BC8B4) */
    SCENE_ENTRY_LEAVE = 2       /* the scene is left (0x004BB4AC) */
};

static struct {
    int level, scene;
    int scene_loaded;
    struct background background;
    struct script script;       /* the scene's script (0x00565D00) */
    struct scenemap map;        /* its walk map and doors (0x00691674) */
    struct camera camera;       /* its camera (0x005D3A18) */
    int camera_ok;
    struct scenedepth depth;    /* what of the picture is in front (0x0068CEA8) */
    int depth_ok;
    int script_loaded;
    int script_stopped;         /* its start stopped on an error */
    float camera_x, camera_y;
    u32 tick_time;              /* toward the next logic tick, in ms * CLOCK_TICKS_PER_SECOND */
    struct {                    /* a scene change the script asked for (0x00693618) */
        int pending;
        int by_door;            /* kind 1: through a door, to the indexes below */
        int door_level, door_scene, door_letter;
        char level[32], scene[32];
        int placed;
        float position[3];      /* 0x00693644 */
        int fade;               /* ticks of the fade out still to run (0x00692248) */
    } exit;
    int enter_act;              /* 0x00565D0C: the act the next scene starts in, 0 its own */
    int arriving;               /* ours: the scene is entered by an exit (play_take_exit) */
    int arrival_door;           /* 0x0056B7C4: the door the party came in by */
    int arrival_kind;           /* ARRIVED_: how (0x00693618 as the scene was entered) */
    int had_scene;              /* 0x005956A0 is not -1: a scene before this one */
    float brightness;           /* 0x0055CF6C: the palette's colours times this */
    int brightness_changed;     /* 0x0055CF70: the palette is made again */
    enum game_state next_state; /* asked by engine function 302, 203 or 204: the state to go to; 0 none */
    s32 save_act;               /* 0x00693010: engine function 302's value, the act a save keeps */
    int save_from_script;       /* the save page came from engine function 302 */
    char cut_scene_name[64];    /* 0x00591228 (203) or 0x00591210 (204) */
    struct smacker cut_smk;     /* state 9's (0x0055CA54) */
    int cut_smk_open;
    u32 cut_clock;
} play;

static void play_leave_scene(void);
static void play_leave_scene_for_save(void);
static s32 native_exit_scene(s32 level, s32 scene, s32 position, s32 state);
static s32 native_set_home(s32 object, s32 level, s32 scene, s32 act);
static s32 native_through_door(s32 object, s32 letter, s32 c, s32 d);
static void play_walkers(void);
static s32 native_brightness(s32 value, s32 b, s32 c, s32 d);
static s32 native_play_smacker(s32 name, s32 b, s32 c, s32 d);
static s32 native_play_avi(s32 name, s32 b, s32 c, s32 d);
static s32 native_save_menu(s32 act, s32 b, s32 c, s32 d);
#define NATIVE_SAVE_MENU 302    /* 0x005343F4 native_save_menu */
#define NATIVE_PLAY_SMACKER 203 /* 0x0041DA5C */
#define NATIVE_PLAY_AVI 204     /* 0x0041DA90 */
#define NATIVE_GAME_END 38      /* 0x00540C30 */
static s32 native_game_end(s32 a, s32 b, s32 c, s32 d);
static void set_bright_palette(void);

#define NATIVE_EXIT_SCENE 230   /* 0x004BAC00 */
#define NATIVE_SET_HOME 193             /* 0x00433D8C */
#define OBJECT_PART_98 0x98             /* field kind 7, 400 bytes */
#define HOME_LEVEL 0x28                 /* part +0x98's: the level it lives in (a byte) */
#define HOME_SCENE 0x29                 /* the scene (a byte) */
#define HOME_HIGH 0x2A                  /* the door it comes in by there (a byte) */
#define NATIVE_GO_THROUGH_DOOR 44       /* 0x0042EAF0 */
#define HOMES_MAX 8                     /* ours: the characters with exit data at once */
/* Ours: the exit data f193 gave, as ours makes no part +0x98. */
static struct home {
    u32 object;
    int level, scene, door;
} s_homes[HOMES_MAX];
static u32 s_walkers[HOMES_MAX];        /* ours: who went through a door by engine function 44 */
#define NATIVE_ARRIVAL_DOOR 111 /* 0x00434914 */
#define NATIVE_USE_EXTRA_DEPTH 78 /* 0x00478080 */
#define NATIVE_BRIGHTNESS 243   /* 0x0043A428 */
#define BRIGHTNESS_ONE 65536.0f /* 0x00579E84: f243's 1.0 */
#define COLOUR_MOST 255.0f      /* 0x00575450 */
#define NO_DOOR (-1)
#define EXIT_FADE_STEPS 0x41    /* 0x0050A6D7: f230's fade to black; ours, a step a tick */
enum { ARRIVED_START, ARRIVED_BY_DOOR, ARRIVED_BY_SCRIPT };  /* 0x00693618's 0, 1, others */

/* Engine function 78 (silver.exe 0x00478080 scene_depth_use_extra):
 * f78(n), the scene's extra depth block n goes in. The original stops
 * the game on an error; ours logs it. */
static s32 native_use_extra_depth(s32 n, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    if (play.depth_ok) {
        scenedepth_use_extra(&play.depth, (int)n);
    }
    return 0;
}

/* Engine function 111 (silver.exe 0x00434914): f111(), the door the
 * party came in by (0 = A): with no scene before, the arrival door;
 * after a door, its letter; after a scene change by a script, -1. */
static s32 native_arrival_door(s32 a, s32 b, s32 c, s32 d)
{
    (void)a, (void)b, (void)c, (void)d;
    if (!play.had_scene || play.arrival_kind != ARRIVED_BY_SCRIPT) {
        return play.arrival_door;
    }
    return NO_DOOR;
}

static void play_close(void)
{
    if (play.cut_smk_open) {
        smacker_close(&play.cut_smk);
        play.cut_smk_open = 0;
    }
    play_leave_scene();
    actors_free();
    textbox_free();
    stream_shutdown();
    sfx_shutdown();
    object_shutdown();
    history_free();
    particle_free();
    fxscript_free();
    level_free_tables();
    banks_free_all();
    memset(&play, 0, sizeof(play));
}

/* silver.exe 0x00445D50 game_new_init, the parts done: the scripts that
 * load the sprite banks and the level table, and the start
 * (0x004466F4) into the level and scene variables. */
/* The scene where a new game makes DAVID, the first hero. */
#define START_HERO_LEVEL "VERDANTE"
#define START_HERO_SCENE "Davhouse"

static const char *g_start_scene;   /* The engine functions this file gives the scripts. */
static void play_set_natives(void)
{
    script_set_native(NATIVE_EXIT_SCENE, native_exit_scene);
    script_set_native(NATIVE_SET_HOME, native_set_home);
    script_set_native(NATIVE_GO_THROUGH_DOOR, native_through_door);
    script_set_native(NATIVE_ARRIVAL_DOOR, native_arrival_door);
    script_set_native(NATIVE_USE_EXTRA_DEPTH, native_use_extra_depth);
    script_set_native(NATIVE_BRIGHTNESS, native_brightness);
    script_set_native(NATIVE_PLAY_SMACKER, native_play_smacker);
    script_set_native(NATIVE_PLAY_AVI, native_play_avi);
    script_set_native(NATIVE_SAVE_MENU, native_save_menu);
    script_set_native(NATIVE_GAME_END, native_game_end);
}

/* game_options.scene */

/* The game's start, for a new game and for a load: the tables, the
 * global scripts, the engine functions. 0 when it cannot. */
static int play_start_game(void)
{
    play_close();
    clock_reset();
    control_reset();
    if (!sfx_load_defs()) {
        slv_log("no sound effects: sound/sfxdefs.SCT does not load\n");
    }
    stream_init();
    if (!level_load_tables() || !object_load_globals()
        || !level_find_start(&play.level, &play.scene)) {
        play_close();
        return 0;
    }
    play_set_natives();
    memset(s_homes, 0, sizeof(s_homes));
    memset(s_walkers, 0, sizeof(s_walkers));
    history_new_game();
    door_lock_all();                    /* 0x004464E0 */
    script_set_variable(SCRIPT_VAR_83, -1);     /* 0x00445E58's 0x0042AA7C */
    particle_init_natives();
    fxscript_init_natives();
    mapscreen_init_natives();
    party_init_natives();
    piemenu_init_natives();
    show_init_natives();
    return 1;
}

static enum game_state game_new(void)
{
    if (!play_start_game()) {
        slv_log("a new game could not start\n");
        return GAME_STATE_MAIN_MENU;
    }
    play.arrival_door = 0;              /* 0x004BA3D6 */
    play.arrival_kind = ARRIVED_START;
    play.had_scene = 0;                 /* 0x00445E08 */
    if (g_start_scene != NULL) {
        /* Ours, for testing: the hero is made in Davhouse, as in a new
         * game, then the game goes on to the scene asked for. */
        const char *slash = strchr(g_start_scene, '/');

        if (slash == NULL || !level_find(START_HERO_LEVEL, START_HERO_SCENE, &play.level, &play.scene)) {
            slv_log("--scene: give LEVEL/SCENE\n");
        } else {
            snprintf(play.exit.level, sizeof(play.exit.level), "%.*s", (int)(slash - g_start_scene),
                     g_start_scene);
            snprintf(play.exit.scene, sizeof(play.exit.scene), "%s", slash + 1);
            play.exit.pending = 1;
        }
    }
    script_set_variable(SCRIPT_VAR_LEVEL, play.level);
    script_set_variable(SCRIPT_VAR_SCENE, play.scene);
    return GAME_STATE_IN_GAME;
}

/* silver.exe 0x0053C198 door_party_walk_in: the party, put at the door's stand point,
 * runs in (state 2) to its near point (slot +0x28). With two heroes the
 * second stops ARRIVAL_SPACING back along the door's normal; three or
 * more fan out behind the first, by a direction that turns with each
 * and a distance (0x0056B7DC, 0x0056B7EC), turned on 8 degrees at a time
 * until there is floor (0x0053C790: ours, a walk there). Ours: a hero
 * with no way there is put there. */
#define ARRIVAL_SPACING 200.0f          /* 0x00588FFC */
#define ARRIVAL_HALF_TURN 180.0f
#define ARRIVAL_STEP 8.0f
#define ARRIVAL_TRIES 45
static const struct { float turn, away; } ARRIVAL[] = { { 0, 0 }, { 315, 200 }, { 135, 283 }, { 225, 200 } };
#define ARRIVAL_COUNT ((int)(sizeof(ARRIVAL) / sizeof(ARRIVAL[0])))

static void turn_on_floor(float way[3], float degrees)
{
    float s = sinf(degrees / 57.29577951308232f), c = cosf(degrees / 57.29577951308232f), x = way[0];

    way[0] = way[2] * s + x * c;
    way[2] = way[2] * c - x * s;
}

static void walk_in(const struct scenemap_door *door)
{
    float to[3], way[3];
    int i, k, hero, heroes = 0;

    while (object_hero(heroes) >= 0) {
        heroes++;
    }
    for (k = 0; k < 3; k++) {
        to[k] = door->near_point[k];
        way[k] = -door->normal[k];
    }
    for (i = 0; (hero = object_hero(i)) >= 0; i++) {
        float away = ARRIVAL_SPACING, at[3], angle;
        int tries = 1, walks = 0;

        if (i > 0 && heroes > 2 && i < ARRIVAL_COUNT) {
            turn_on_floor(way, ARRIVAL[i].turn);
            away = ARRIVAL[i].away;
            tries = ARRIVAL_TRIES;
        }
        movement_set_run(hero, 1);      /* 0x0053C669: movement +0xA0 */
        for (; tries > 0 && !walks; tries--) {
            for (k = 0; k < 3; k++) {
                at[k] = to[k] + (i > 0 ? way[k] * away : 0);
            }
            walks = movement_walk_to(hero, at);
            if (!walks && tries > 1) {
                turn_on_floor(way, ARRIVAL[i].turn >= ARRIVAL_HALF_TURN ? ARRIVAL_STEP : -ARRIVAL_STEP);
            }
        }
        if (walks) {
            memcpy(to, at, sizeof(to));
        } else if (object_get_place(hero, at, &angle)) {
            object_place(hero, to, angle);
        }
    }
}

/* silver.exe 0x004BBFEF .. 0x004BC073, as the scene is entered by an
 * exit, before its script starts (which may move them again): by a
 * door, 0x0053BC98 and 0x0053C94C put the party at it and walk it in;
 * by engine function 230 with a position, start_heros_at_position
 * (0x004BA9A0) puts the heroes there. Not done: that routine also takes
 * the list 0x005D3C84 and spaces them by their sizes (0x00486318). */
static void place_arrivals(void)
{
    if (play.exit.by_door) {
        const struct scenemap_door *door = scenemap_door(&play.map, play.exit.door_letter);

        door_enter_scene(level_scene_entry(play.level, play.scene), play.exit.door_letter);
        if (door == NULL) {
            slv_log("Door %c Does Not Exist in Destination Room.\n", 'A' + play.exit.door_letter);
        } else {
            float at[3];

            at[0] = door->x;
            at[1] = door->y;
            at[2] = door->z;
            object_place_heroes(at);
            walk_in(door);
        }
    } else if (play.exit.placed) {
        object_place_heroes(play.exit.position);
    }
}

/* silver.exe 0x00444C90 game_level_enter and 0x004BBBD8 scene_enter, the
 * parts done: the scene's background (0x004B7CC8), its script
 * levels/<level>/<scene>/<scene>.SCT and the script's entry 0 once the
 * scene is set up (0x004BC13F). */
static int play_enter_scene(void)
{
    char name[256];
    int max_x, max_y, i;
    const char *level, *scene;

    play.level = script_variable(SCRIPT_VAR_LEVEL);
    play.scene = script_variable(SCRIPT_VAR_SCENE);
    level_scene_file(play.level, play.scene, name, sizeof(name));
    if (!background_load_pak(&play.background, name)) {
        slv_log("cannot read the scene %s\n", name);
        return 0;
    }
    slv_log("scene %s (%d x %d)\n", name, play.background.width, play.background.height);
    script_set_object(SCRIPT_OBJECT_SCENE, level_scene_entry(play.level, play.scene));
    {                                   /* 0x004BBC4A: the map shows it from now on */
        u8 *flags = script_memory(level_scene_entry(play.level, play.scene) + SCENE_ENTRY_FLAGS, 4);

        if (flags != NULL) {
            wr_u32(flags, rd_u32(flags) | SCENE_FLAG_VISITED);
        }
    }
    if (!scenemap_read(&play.map, play.background.chunk[BACKGROUND_CHUNK_MAP],
                       play.background.chunk_size[BACKGROUND_CHUNK_MAP])) {
        slv_log("the scene %s has no readable map\n", name);
    }
    object_set_scene_map(&play.map);
    movement_set_scene_map(&play.map);
    generate_set_scene(&play.map, native_arrival_door(0, 0, 0, 0));
    ground_set_scene_map(&play.map);
    projectile_set_scene_map(&play.map);
    psys_set_scene_map(&play.map);
    play.camera_ok = camera_read(&play.camera, play.background.chunk[BACKGROUND_CHUNK_5],
                                 play.background.chunk_size[BACKGROUND_CHUNK_5], play.background.width,
                                 play.background.height);
    play.depth_ok = scenedepth_read(&play.depth, play.background.chunk[BACKGROUND_CHUNK_3],
                                    play.background.chunk_size[BACKGROUND_CHUNK_3]);
    level = level_name(play.level);
    scene = level_scene_name(play.level, play.scene);
    sceneanim_begin(level, scene, &play.background);
    scroll_reset();
    dialog_enter_scene(level, scene);   /* 0x004BBEB8, before the script starts */
    door_enter_scene(level_scene_entry(play.level, play.scene), -1);
    for (i = 0; i < play.map.door_count; i++) {
        const struct scenemap_door *d = &play.map.door[i];

        slv_log("door %c at %.0f %.0f %.0f: to %s/%s door %c\n", 'A' + d->letter, d->x, d->y, d->z,
                level_name(d->to_level), level_scene_name(d->to_level, d->to_scene), 'A' + d->to_door);
    }
    snprintf(name, sizeof(name), "levels/%s/%s/%s.SCT", level, scene, scene);
    play.script_loaded = script_load(&play.script, name);
    if (play.arriving) {
        place_arrivals();
    }
    history_enter_scene(script_variable(SCRIPT_VAR_LEVEL), script_variable(SCRIPT_VAR_SCENE)); /* 0x004BC083 */
    script_set_variable(SCRIPT_VAR_TICKS, 0);   /* 0x004BC111 */
    control_set(CONTROL_USER);          /* 0x004BC120 (0x0044DF18), before the script's start */
    if (play.script_loaded && play.enter_act != 0) {
        /* silver.exe 0x004BBDC4: to start in act n, the scene's act
         * goes 1, 2, ... n, its script's leave entry run at each but the
         * last; its +0x2C is kept as it was. */
        u32 entry = level_scene_entry(play.level, play.scene);
        u8 *e = entry != 0 ? script_memory(entry, SCENE_ENTRY_SIZE) : NULL;
        u32 kept = e != NULL ? rd_u32(e + SCENE_ENTRY_OVERRIDE_ACT) : 0;

        for (i = 1; e != NULL; i++) {
            wr_u32(e + SCENE_ENTRY_ACT, (u32)i);
            if (i == play.enter_act) {
                break;
            }
            script_run(&play.script, SCENE_ENTRY_LEAVE);
            e = script_memory(entry, SCENE_ENTRY_SIZE);
        }
        if (e != NULL) {
            wr_u32(e + SCENE_ENTRY_OVERRIDE_ACT, kept);
        }
    }
    play.enter_act = 0;
    if (play.script_loaded) {
        play.script_stopped = !script_run(&play.script, SCENE_ENTRY_START);
    } else {
        slv_log("the scene %s has no script\n", name);
    }
    play.brightness = 1.0f;             /* 0x00444DB9 */
    play.brightness_changed = 0;
    screen_set_palette(play.background.palette);
    screen_camera_range(play.background.width, play.background.height, &max_x, &max_y);
    play.camera_x = (float)(max_x / 2);
    play.camera_y = (float)(max_y / 2);
    scroll_take_corner(g_screen.view_width, g_screen.height, &play.camera_x, &play.camera_y);
    play.camera_x = SLV_CLAMP(play.camera_x, 0.0f, (float)max_x);
    play.camera_y = SLV_CLAMP(play.camera_y, 0.0f, (float)max_y);
    play.scene_loaded = 1;
    return 1;
}

/* silver.exe 0x00433D8C modify_chars_exit_data (dialog.c): f193(
 * character, level, scene, door << 16 | act), where the character goes
 * by a door, by the names, kept in its part +0x98; the act is the one
 * the next scene starts in (0x00565D0C, as engine function 230's). */
static s32 native_set_home(s32 object, s32 level, s32 scene, s32 act)
{
    const char *l = script_string((u32)level), *s = script_string((u32)scene);
    u32 part = object != 0 ? rd_u32(script_memory((u32)object + OBJECT_PART_98, 4)) : 0;
    u8 *data = part != 0 ? script_memory(part, HOME_HIGH + 1) : NULL;
    int li, si, i;

    if (l == NULL || s == NULL || !level_find(l, s, &li, &si)) {
        slv_log("f193: no scene %s %s\n", l != NULL ? l : "?", s != NULL ? s : "?");
        return 0;
    }
    play.enter_act = (int)((u32)act & 0xFFFFu);
    if (data != NULL) {
        data[HOME_LEVEL] = (u8)li;
        data[HOME_SCENE] = (u8)si;
        data[HOME_HIGH] = (u8)((u32)act >> 16);
    }
    for (i = 0; i < HOMES_MAX && s_homes[i].object != 0 && s_homes[i].object != (u32)object; i++) {
    }
    if (i < HOMES_MAX && object != 0) {
        s_homes[i].object = (u32)object;
        s_homes[i].level = li;
        s_homes[i].scene = si;
        s_homes[i].door = (int)((u32)act >> 16);
    }
    return 0;
}

/* Engine function 44: the character goes through the door
 * (movement.c); ours remembers it, for its exit data. */
static s32 native_through_door(s32 object, s32 letter, s32 c, s32 d)
{
    int i;

    for (i = 0; i < HOMES_MAX && s_walkers[i] != 0 && s_walkers[i] != (u32)object; i++) {
    }
    if (i < HOMES_MAX && object != 0) {
        s_walkers[i] = (u32)object;
    }
    return movement_go_through_door(object, letter, c, d);
}

/* A character that went through a door with exit data (engine function
 * 193) takes the party to that scene, in by its door, when its walk
 * ends. Ours, as the reader of part +0x98's exit data is not found. */
static void play_walkers(void)
{
    int i, j;

    for (i = 0; i < HOMES_MAX; i++) {
        u32 object = s_walkers[i];
        struct home *h;
        int index = object != 0 ? object_index(object) : -1;

        if (object == 0) {
            continue;
        }
        if (index < 0) {
            s_walkers[i] = 0;
            continue;
        }
        if (movement_walking(index) || play.exit.pending) {
            continue;
        }
        for (j = 0; j < HOMES_MAX && s_homes[j].object != object; j++) {
        }
        if (j == HOMES_MAX) {
            continue;                   /* it may get its data later */
        }
        h = &s_homes[j];
        s_walkers[i] = 0;
        play.exit.pending = 1;
        play.exit.by_door = 1;
        play.exit.door_level = h->level;
        play.exit.door_scene = h->scene;
        play.exit.door_letter = h->door;
        control_set(0);
        slv_log("f44: %s leaves for %s/%s door %c\n", (const char *)script_memory(object + OBJECT_NAME, 1),
                level_name(h->level), level_scene_name(h->level, h->scene), 'A' + h->door);
        h->object = 0;
    }
}

/* Engine function 230 (silver.exe 0x004BAC00 script_exit_scene):
 * f230(level, scene, position, act) leaves for the scene by its names,
 * the heroes at the position (three words), the control mode 0; the new
 * scene starts in the act (0x00565D0C, play_enter_scene). */
static s32 native_exit_scene(s32 level, s32 scene, s32 position, s32 state)
{
    const char *level_name_p = script_string((u32)level);
    const char *scene_name_p = script_string((u32)scene);
    const u8 *at = position != 0 ? script_memory((u32)position, 12) : NULL;
    int i;

    play.enter_act = (int)state;
    if (level_name_p == NULL || scene_name_p == NULL) {
        slv_log("f230: no scene name\n");
        return 0;
    }
    snprintf(play.exit.level, sizeof(play.exit.level), "%s", level_name_p);
    snprintf(play.exit.scene, sizeof(play.exit.scene), "%s", scene_name_p);
    play.exit.placed = at != NULL;
    if (at == NULL) {
        slv_log("script_exit_scene: No position in new scene given in script\n");
    }
    for (i = 0; at != NULL && i < 3; i++) {
        play.exit.position[i] = (float)(s32)rd_u32(at + 4 * i);
    }
    play.exit.pending = 1;
    play.exit.by_door = 0;
    play.exit.fade = EXIT_FADE_STEPS;   /* 0x0050A6C4 */
    control_set(0);
    return 0;
}

/* silver.exe 0x004453FC (state 2 of 0x00693618): the scene by its names
 * (0x004BAAB0, 0x004BAB4C), then scene_enter. */
static int play_take_exit(void)
{
    int level, scene, ok;

    play.exit.pending = 0;
    if (play.exit.by_door) {
        level = play.exit.door_level;
        scene = play.exit.door_scene;
        if (level < 0 || level >= level_count() || scene < 0 || scene >= level_scene_count(level)) {
            slv_log("door: no level %d scene %d\n", level, scene);
            return 1;
        }
    } else if (!level_find(play.exit.level, play.exit.scene, &level, &scene)) {
        slv_log("f230: no scene %s/%s\n", play.exit.level, play.exit.scene);
        return 1;
    }
    play_leave_scene();
    script_set_variable(SCRIPT_VAR_LEVEL, level);
    script_set_variable(SCRIPT_VAR_SCENE, scene);
    play.had_scene = 1;                 /* 0x004BBC09 */
    play.arrival_kind = play.exit.by_door ? ARRIVED_BY_DOOR : ARRIVED_BY_SCRIPT;
    if (play.exit.by_door) {
        play.arrival_door = play.exit.door_letter;  /* 0x004BBF6C */
    }
    play.arriving = 1;
    ok = play_enter_scene();
    play.arriving = 0;
    if (ok && !play.exit.by_door && play.exit.placed) {
        /* 0x004466AC, 0x004B8A74: the view's middle at engine function
         * 230's position (0x004B8750, 320 x 240 up and left). */
        float x, y, depth;

        if (play.camera_ok && camera_project(&play.camera, play.exit.position, &x, &y, &depth)) {
            play.camera_x = x - (float)(g_screen.view_width / 2);
            play.camera_y = y - (float)(g_screen.height / 2);
        }
    }
    return ok;
}

/* ---- saved games ------------------------------------------------------ */

#define SAVE_GAME "GAME"
#define SAVE_HEROES_MAX 16              /* ours: the heroes whose places are kept */

/* Where the heroes stood: a scene's start may move them, and a load
 * puts them back. */
struct hero_places {
    int count;
    int index[SAVE_HEROES_MAX];
    float at[SAVE_HEROES_MAX][3];
    float angle[SAVE_HEROES_MAX];
};

static void take_hero_places(struct hero_places *h)
{
    int i, index;

    h->count = 0;
    for (i = 0; h->count < SAVE_HEROES_MAX && (index = object_hero(i)) >= 0; i++) {
        if (object_get_place(index, h->at[h->count], &h->angle[h->count])) {
            h->index[h->count++] = index;
        }
    }
}

/* silver.exe 0x005292BC (its end): the scene entered again, as a load
 * enters it, and the heroes where they stood. */
static int enter_saved_scene(const struct hero_places *h)
{
    int i, ok;

    play.exit.pending = 0;
    play.enter_act = 0;
    object_enter_saved(1);
    ok = play_enter_scene();
    object_enter_saved(0);
    if (!ok) {
        return 0;
    }
    for (i = 0; i < h->count; i++) {
        /* One the script made again is where it put it. */
        if (object_kind(h->index[i]) == 'H' && !object_made_again(h->index[i])) {
            object_place(h->index[i], h->at[i], h->angle[i]);
        }
    }
    return 1;
}

static void save_game_chunk(struct save_out *out, const struct hero_places *h)
{
    int i, j;

    save_chunk_begin(out, SAVE_GAME);
    save_s32(out, play.arrival_door);
    save_s32(out, play.arrival_kind);
    save_s32(out, play.had_scene);
    save_u32(out, HOMES_MAX);
    for (i = 0; i < HOMES_MAX; i++) {
        save_u32(out, s_homes[i].object);
        save_s32(out, s_homes[i].level);
        save_s32(out, s_homes[i].scene);
        save_s32(out, s_homes[i].door);
        save_u32(out, s_walkers[i]);
    }
    save_u32(out, (u32)h->count);
    for (i = 0; i < h->count; i++) {
        save_s32(out, h->index[i]);
        for (j = 0; j < 3; j++) {
            save_f32(out, h->at[i][j]);
        }
        save_f32(out, h->angle[i]);
    }
    save_chunk_end(out);
}

static int load_game_chunk(struct save_in *in, struct hero_places *h)
{
    int i, j;

    if (!save_chunk(in, SAVE_GAME)) {
        return 0;
    }
    play.arrival_door = load_s32(in);
    play.arrival_kind = load_s32(in);
    play.had_scene = load_s32(in);
    if (load_u32(in) != HOMES_MAX) {
        return 0;
    }
    for (i = 0; i < HOMES_MAX; i++) {
        s_homes[i].object = load_u32(in);
        s_homes[i].level = load_s32(in);
        s_homes[i].scene = load_s32(in);
        s_homes[i].door = load_s32(in);
        s_walkers[i] = load_u32(in);
    }
    h->count = (int)load_count(in, SAVE_HEROES_MAX);
    for (i = 0; i < h->count; i++) {
        h->index[i] = load_s32(in);
        for (j = 0; j < 3; j++) {
            h->at[i][j] = load_f32(in);
        }
        h->angle[i] = load_f32(in);
    }
    return !in->failed;
}

/* silver.exe 0x00528948 savegame_save: the game into a slot, with its
 * description. The scene is left and entered again (ours: see
 * play_leave_scene_for_save). 0 when it cannot be written. */
int game_save(int slot, const char *description)
{
    struct save_out out;
    struct hero_places h;
    u8 *entry;
    u32 act = 0;
    int ok;

    if (!play.scene_loaded) {
        return 0;
    }
    take_hero_places(&h);
    play_leave_scene_for_save();
    entry = script_memory(level_scene_entry(play.level, play.scene), SCENE_ENTRY_SIZE);
    if (play.save_from_script && entry != NULL) {
        /* 0x00528959: the scene's act is engine function 302's while it is saved. */
        act = rd_u32(entry + SCENE_ENTRY_ACT);
        wr_u32(entry + SCENE_ENTRY_ACT, (u32)play.save_act);
    }
    save_out_begin(&out);
    save_chunk_begin(&out, SAVE_HEAD);
    save_u32(&out, SAVE_VERSION);
    save_string(&out, description);
    save_s32(&out, script_variable(SCRIPT_VAR_LEVEL));
    save_s32(&out, script_variable(SCRIPT_VAR_SCENE));
    save_chunk_end(&out);
    save_game_chunk(&out, &h);
    script_save(&out);
    object_save(&out);
    pie_save(&out);
    history_save(&out);
    ai_save(&out);
    dialog_save(&out);
    clock_save(&out);
    ok = save_write_slot(slot, &out);
    save_out_free(&out);
    if (play.save_from_script && entry != NULL) {
        wr_u32(entry + SCENE_ENTRY_ACT, act);
    }
    slv_log("save: slot %d %s\n", slot, ok ? "written" : "not written");
    if (!enter_saved_scene(&h)) {
        slv_log("save: the scene does not load again\n");
    }
    return ok;
}

/* silver.exe 0x005292BC savegame_load: a slot's game, its scene entered.
 * 0 when there is none or it does not load; the game is then closed. */
int game_load(int slot)
{
    struct save_in in;
    struct hero_places h;
    u32 size = 0;
    u8 *data = save_read_slot(slot, &size);
    int ok;

    if (data == NULL) {
        slv_log("load: no save in slot %d\n", slot);
        return 0;
    }
    memset(&in, 0, sizeof(in));
    in.data = data;
    in.size = size;
    ok = save_chunk(&in, SAVE_HEAD) && load_u32(&in) == SAVE_VERSION && play_start_game();
    ok = ok && load_game_chunk(&in, &h) && script_restore_memory(&in) && object_load_saved(&in)
         && pie_load_saved(&in) && history_load_saved(&in) && ai_load_saved(&in)
         && dialog_load_saved(&in) && clock_load_saved(&in) && script_restore_images(&in);
    free(data);
    if (ok) {
        play.level = script_variable(SCRIPT_VAR_LEVEL);
        play.scene = script_variable(SCRIPT_VAR_SCENE);
        object_drop_doubles();
        ok = enter_saved_scene(&h);
    }
    if (!ok) {
        slv_log("load: slot %d does not load\n", slot);
        play_close();
    }
    return ok;
}

/* The player went through a door (0x0053AA32: exit kind 1). */
static void play_door_exit(void)
{
    const struct scenemap_door *door = player_take_door();

    if (door == NULL || play.exit.pending) {
        return;
    }
    play.exit.pending = 1;
    play.exit.by_door = 1;
    play.exit.door_level = door->to_level;
    play.exit.door_scene = door->to_scene;
    play.exit.door_letter = door->to_door;
    control_set(0);                     /* 0x0053AA1B */
    slv_log("door %c: to %s/%s door %c\n", 'A' + door->letter, level_name(door->to_level),
            level_scene_name(door->to_level, door->to_scene), 'A' + door->to_door);
}

/* silver.exe 0x00444D3C state_in_game, one logic tick: the objects'
 * updates (0x004479DC: the scene's object runs its script's entry 1,
 * 0x004BC8B4 object_run_script; the characters move), then the clock
 * and the tick counters. Before them the objects' timed events
 * (0x00447D94): here the characters' AI (ai_tick). Not done: the other
 * timed events, and the counter at 0x00562CA0. */
static void play_tick(void)
{
    ai_tick();
    generate_tick();
    particle_tick();                    /* their timed events (0x00447D94) */
    if (play.script_loaded && !play.script_stopped && !gameover_active()) {   /* 0x00534F85 frees its object */
        play.script_stopped = !script_run(&play.script, SCENE_ENTRY_OBJECT);
    }
    dialog_update();
    player_tick();
    play_door_exit();
    play_walkers();
    movement_tick();
    lift_tick();
    teleport_tick();
    use_tick();
    combat_tick();
    charfx_tick();
    summon_tick();
    silvorb_tick();
    projectile_tick();
    fxscript_tick();
    fxwave_tick();
    orbital_tick();
    psys_tick();
    potion_tick();
    glow_tick();
    lightray_tick();
    floatnum_tick();
    pie_tick();
    {
        int max_x, max_y;

        screen_camera_range(play.background.width, play.background.height, &max_x, &max_y);
        scroll_tick(play.camera_ok ? &play.camera : NULL, g_screen.view_width, g_screen.height,
                    &play.camera_x, &play.camera_y, (float)max_x, (float)max_y);
    }
    treasure_tick();
    ground_tick();
    charanim_tick();
    clock_tick();
    scroll_shake_tick(g_tick_count);
    movement_root_tick();
    script_set_variable(SCRIPT_VAR_TICKS, script_variable(SCRIPT_VAR_TICKS) + 1);
    dialog_tick();
    door_tick();
    party_tick();
    show_tick();
}

/* Leaves the scene, keeping the level table. silver.exe 0x004BB4AC
 * scene_leave runs the script's entry 2 first, unless a save is being
 * loaded (0x00692490). */
static void leave_scene(int run_leave_entry)
{
    piemenu_unlock();                   /* 0x004BB594 */
    show_close(1);                      /* 0x004BB4C2 */
    script_set_variable(SCRIPT_VAR_SPOT_USED, 0);       /* 0x004BB503 */
    script_set_variable(SCRIPT_VAR_SPOT_STRUCK, 0);     /* 0x004BB50D */
    script_set_variable(SCRIPT_VAR_SPOTS_OFF, 0);       /* 0x004BB521 */
    script_set_variable(SCRIPT_VAR_SPOT_ITEM, SPOT_ITEM_NONE); /* 0x004BB599 */
    if (run_leave_entry && play.script_loaded && !play.script_stopped) {
        play.script_stopped = !script_run(&play.script, SCENE_ENTRY_LEAVE);
    }
    sfx_leave_scene();
    dialog_leave_scene();
    sceneanim_end();
    piemenu_close();
    use_leave_scene();
    lift_leave_scene();
    teleport_leave_scene();
    history_leave_scene(script_variable(SCRIPT_VAR_LEVEL), script_variable(SCRIPT_VAR_SCENE)); /* 0x004BB607 */
    combat_leave_scene();
    projectile_leave_scene();
    fxscript_leave_scene();
    floatnum_leave_scene();
    fxwave_leave_scene();
    orbital_leave_scene();
    psys_leave_scene();
    charfx_leave_scene();
    summon_leave_scene();
    silvorb_leave_scene();
    glow_leave_scene();
    lightray_leave_scene();
    psys_set_scene_map(NULL);
    generate_leave_scene();
    particle_leave_scene();
    treasure_leave_scene();
    ground_leave_scene();
    object_leave_scene();
    charanim_leave_scene();
    object_set_scene_map(NULL);
    movement_set_scene_map(NULL);
    projectile_set_scene_map(NULL);
    generate_set_scene(NULL, NO_DOOR);
    player_set_scene(NULL, NULL, 0, 0);
    scenemap_free(&play.map);
    if (play.script_loaded) {
        script_free(&play.script);
    }
    if (play.scene_loaded) {
        background_free(&play.background);
    }
    script_set_object(SCRIPT_OBJECT_SCENE, 0);
    play.script_loaded = play.scene_loaded = play.script_stopped = 0;
}

static void play_leave_scene(void)
{
    leave_scene(1);
}

/* Ours: a save leaves the scene as a load enters it, without its leave
 * entry (0x00692490), so that the game after a save is the game after
 * its load. */
static void play_leave_scene_for_save(void)
{
    leave_scene(0);
}

/* The engine functions most waited for, first. */
static void print_missing_natives(void)
{
    int order[SCRIPT_NATIVE_COUNT], n = 0, i, j;

    for (i = 0; i < SCRIPT_NATIVE_COUNT; i++) {
        if (script_native_missing(i) == 0) {
            continue;
        }
        for (j = n; j > 0 && script_native_missing(order[j - 1]) < script_native_missing(i); j--) {
            order[j] = order[j - 1];
        }
        order[j] = i;
        n++;
    }
    printf("%d engine functions not done:", n);
    for (i = 0; i < n; i++) {
        printf("%s%d x%u", i % 8 == 0 ? "\n   " : "  ", order[i], (unsigned)script_native_missing(order[i]));
    }
    printf("\n");
}

/* How long the check plays each scene: two seconds. */
#define CHECK_TICKS 140

#define CHECK_PARTY_LEVEL START_HERO_LEVEL
#define CHECK_PARTY_SCENE START_HERO_SCENE

/* Enters a scene and leaves it; 0 when it does not load. Counts it. */
/* The doors the check saw: each scene's letters, and where each leads. */
#define CHECK_LEVELS_MAX 32
#define CHECK_SCENES_MAX 128
#define CHECK_DOORS_MAX 4096
static u32 s_check_letters[CHECK_LEVELS_MAX][CHECK_SCENES_MAX];
static u8 s_check_seen[CHECK_LEVELS_MAX][CHECK_SCENES_MAX];
static struct {
    int level, scene, letter, to_level, to_scene, to_door;
} s_check_door[CHECK_DOORS_MAX];
static int s_check_doors;
static int s_check_one_side;

static float check_side(const float n[3], const float p[3], const float v[3])
{
    return n[0] * (v[0] - p[0]) + n[1] * (v[1] - p[1]) + n[2] * (v[2] - p[2]);
}

static void check_note_doors(int level, int scene)
{
    int i;

    if (level >= CHECK_LEVELS_MAX || scene >= CHECK_SCENES_MAX || s_check_seen[level][scene]) {
        return;
    }
    s_check_seen[level][scene] = 1;
    for (i = 0; i < play.map.door_count; i++) {
        const struct scenemap_door *d = &play.map.door[i];
        float stand[3];

        s_check_letters[level][scene] |= 1u << d->letter;
        stand[0] = d->x;
        stand[1] = d->y;
        stand[2] = d->z;
        s_check_one_side += check_side(d->normal, d->point, d->near_point) * check_side(d->normal, d->point, stand) >= 0;
        if (s_check_doors < CHECK_DOORS_MAX) {
            s_check_door[s_check_doors].level = level;
            s_check_door[s_check_doors].scene = scene;
            s_check_door[s_check_doors].letter = d->letter;
            s_check_door[s_check_doors].to_level = d->to_level;
            s_check_door[s_check_doors].to_scene = d->to_scene;
            s_check_door[s_check_doors].to_door = d->to_door;
            s_check_doors++;
        }
    }
}

/* Each door's way: to a scene of the table that has the door it comes
 * in by. Prints the counts; the number that do not. */
static int check_doors(void)
{
    int i, nowhere = 0, no_scene = 0, no_door = 0;

    for (i = 0; i < s_check_doors; i++) {
        int l = s_check_door[i].to_level, sc = s_check_door[i].to_scene, d = s_check_door[i].to_door;

        if (l < 0 || sc < 0) {
            nowhere++;
        } else if (l >= level_count() || sc >= level_scene_count(l)) {
            no_scene++;
            printf("%s/%s door %c: to level %d scene %d, not in the table\n",
                   level_name(s_check_door[i].level),
                   level_scene_name(s_check_door[i].level, s_check_door[i].scene),
                   'A' + s_check_door[i].letter, l, sc);
        } else if (l < CHECK_LEVELS_MAX && sc < CHECK_SCENES_MAX && s_check_letters[l][sc] != 0
                   && (d < 0 || !(s_check_letters[l][sc] >> d & 1))) {
            no_door++;
            printf("%s/%s door %c: to %s/%s door %c, which it has not\n",
                   level_name(s_check_door[i].level),
                   level_scene_name(s_check_door[i].level, s_check_door[i].scene),
                   'A' + s_check_door[i].letter, level_name(l), level_scene_name(l, sc), d < 0 ? '-' : 'A' + d);
        }
    }
    printf("%d doors: %d lead nowhere (-1), %d to a scene not in the table, %d to a door it has not\n",
           s_check_doors, nowhere, no_scene, no_door);
    printf("%d doors with their near and arrival points on one side of the door\n", s_check_one_side);
    return no_scene + no_door;
}

static int check_scene(int level, int scene, int *no_script, int *stopped)
{
    int t;

    script_set_variable(SCRIPT_VAR_LEVEL, level);
    script_set_variable(SCRIPT_VAR_SCENE, scene);
    history_new_game();                 /* each scene as on a first visit */
    if (!play_enter_scene()) {
        return 0;
    }
    for (t = 0; t < CHECK_TICKS && !play.exit.pending; t++) {
        play_tick();
    }
    check_note_doors(level, scene);
    *no_script += !play.script_loaded;
    *stopped += play.script_stopped;
    if (play.script_stopped) {
        slv_log("check: %s/%s: its script stopped\n", level_name(level), level_scene_name(level, scene));
    }
    play_leave_scene();
    return 1;
}

int game_check_scenes(void)
{
    int level, scene, scenes = 0, failed = 0, absent = 0, no_script = 0, stopped = 0;
    int party_level, party_scene, party_stopped = 0, unused = 0;
    char name[256], path[512];

    memset(&play, 0, sizeof(play));
    clock_reset();
    stream_init();
    if (!sfx_load_defs() || !level_load_tables() || !object_load_globals()) {
        fprintf(stderr, "silver: no sound events, level table or character scripts\n");
        return 1;
    }
    history_new_game();
    particle_init_natives();
    fxscript_init_natives();
    mapscreen_init_natives();
    party_init_natives();
    piemenu_init_natives();
    show_init_natives();
    play_set_natives();
    for (level = 0; level < level_count(); level++) {
        for (scene = 0; scene < level_scene_count(level); scene++) {
            scenes++;
            level_scene_file(level, scene, name, sizeof(name));
            if (!platform_find_data_file(name, path, sizeof(path))) {
                absent++;   /* in levels.sct, but not in the data: cut */
                continue;
            }
            if (!check_scene(level, scene, &no_script, &stopped)) {
                printf("%s/%s: does not load\n", level_name(level), level_scene_name(level, scene));
                failed++;
            }
            object_free_all();  /* each scene on its own, without the heroes */
            /* Again with the heroes Davhouse makes, kept when it is left. */
            if (level_find(CHECK_PARTY_LEVEL, CHECK_PARTY_SCENE, &party_level, &party_scene)) {
                check_scene(party_level, party_scene, &unused, &unused);
                check_scene(level, scene, &unused, &party_stopped);
                object_free_all();
            }
        }
    }
    printf("%d scenes: %d not in the data, %d do not load, %d without a script, %d scripts stopped"
           " in their start or first %d ticks (%d after %s, which makes the hero)\n",
           scenes, absent, failed, no_script, stopped, CHECK_TICKS, party_stopped, CHECK_PARTY_SCENE);
    print_missing_natives();
    ai_print_missing();
    check_doors();
    play_close();
    return failed != 0;
}

/* The view: on the selected hero when there is one, also while the
 * scripts lead (ours), else it stays; the debug menu's free camera then
 * moves it by the stick and a drag. Then the player's pointer, on that
 * view. */
static void play_camera(void)
{
    int max_x, max_y, origin_x, origin_y;
    float x, y;

    screen_camera_range(play.background.width, play.background.height, &max_x, &max_y);
    screen_image_origin(play.background.width, play.background.height, (int)play.camera_x,
                        (int)play.camera_y, &origin_x, &origin_y);
    player_set_scene(play.camera_ok ? &play.camera : NULL, &play.map, origin_x, origin_y);
    if (scroll_take_corner(g_screen.view_width, g_screen.height, &play.camera_x, &play.camera_y)) {
        /* engine function 275 */
    } else if (scroll_held()) {
        /* the scripts hold the view (scroll.c) */
    } else if (player_focus(&x, &y)) {
        play.camera_x = x - (float)(g_screen.view_width / 2);
        play.camera_y = y - (float)(g_screen.height / 2);
    } else if (debugmenu_free_camera()) {
        play.camera_x += (g_input.move_x + g_input.camera_x) * CAMERA_SPEED - (float)g_input.pointer_dx;
        play.camera_y += (g_input.move_y + g_input.camera_y) * CAMERA_SPEED - (float)g_input.pointer_dy;
    }
    play.camera_x = SLV_CLAMP(play.camera_x, 0.0f, (float)max_x);
    play.camera_y = SLV_CLAMP(play.camera_y, 0.0f, (float)max_y);
    screen_image_origin(play.background.width, play.background.height, (int)play.camera_x,
                        (int)play.camera_y, &origin_x, &origin_y);
    player_set_scene(play.camera_ok ? &play.camera : NULL, &play.map, origin_x, origin_y);
    player_frame();
}

/* The scene as it is now, over which in_game_tick draws no more. */
static void play_draw(void)
{
    int max_x, view_y;

    screen_clear(0);
    screen_camera_range(play.background.width, play.background.height, &max_x, &view_y);
    view_y = (int)SLV_CLAMP(play.camera_y + scroll_shaken(), 0.0f, (float)view_y);     /* 0x0044B7D6 */
    screen_draw_image(play.background.pixels, play.background.width, play.background.height,
                      (int)play.camera_x, view_y);
    if (play.camera_ok) {
        struct render3d_target t = { 0 };
        struct actors_scene scene;

        scene.camera = &play.camera;
        scene.depth = play.depth_ok ? &play.depth : NULL;
        scene.picture = play.background.pixels;
        scene.picture_width = play.background.width;
        scene.picture_height = play.background.height;
        screen_image_origin(play.background.width, play.background.height, (int)play.camera_x,
                            view_y, &t.origin_x, &t.origin_y);
        t.pixels = g_screen.pixels;
        t.pitch = g_screen.width;
        t.clip_x0 = g_screen.origin_x;
        t.clip_x1 = g_screen.origin_x + g_screen.view_width;
        t.clip_y0 = 0;
        t.clip_y1 = g_screen.height;
        fxwave_draw(scene.camera, &t, play.background.palette);
        psys_draw_begin(&scene, &t, play.background.palette);
        actors_draw(&scene, &t);
        fxwave_draw_lightnings(scene.camera, &t, play.background.palette);
    }
    {
        int origin_x, origin_y;

        screen_image_origin(play.background.width, play.background.height, (int)play.camera_x,
                            view_y, &origin_x, &origin_y);
        textbox_draw(play.camera_ok ? &play.camera : NULL, origin_x, origin_y, play.background.width);
    }
    floatnum_draw();
    show_draw();
    {
        /* Ours: on a pad or the keys, the original's pointer for the thing
         * A uses, above it (the mouse shows it under the pointer). */
        int x, y, frame;
        u32 icon;

        if (!input_pointing() && !gameover_active() && player_focus_marker(&x, &y, &frame, &icon)
            && (g.marks_loaded || (g.marks_loaded = sprite_bank_load(&g.marks, CURSOR_BANK) ? 1 : -1) > 0)
            && frame < g.marks.frame_count) {
            sprite_draw(&g.marks, frame, x - g.marks.frames[frame].width / 2 - g.marks.frames[frame].x_offset,
                        y - g.marks.frames[frame].height - FOCUS_MARK_GAP - g.marks.frames[frame].y_offset,
                        g_screen.pixels, g_screen.width, g_screen.origin_x, 0, g_screen.view_width, g_screen.height);
            /* pointer_choose 0x004B5F5A: the item wanted blinks beside it */
            if (icon != 0 && (g_tick_count & SPOT_ITEM_BLINK)) {
                piemenu_draw_icon(icon, x - g.marks.frames[frame].width / 2 + SPOT_ITEM_DX,
                                  y - g.marks.frames[frame].height - FOCUS_MARK_GAP + SPOT_ITEM_DY);
            }
        }
    }
    piemenu_draw();
    debugmenu_draw();
    draw_pointer(1);
}

/* silver.exe 0x00444D3C state_in_game, the part done: the scene, and a
 * camera to look around it. Cancel leaves the game (the original leaves
 * through its in-game menu, not done yet). */
static enum game_state in_game_tick(void)
{
    int ticks, paused;

    if (!play.scene_loaded && !play_enter_scene()) {
        return GAME_STATE_LEAVE_GAME;
    }
    paused = debugmenu_frame();         /* ours: the game waits under it */
    /* 0x004B72BD: the map's key opens the map (state 11) once engine
     * function 11 allowed it, the player in control. Not done: the
     * original's other two conditions (0x0042FE34, 0x0053AD08); 0x004B7291
     * the lock of engine function 73. */
    if (!paused && input_pressed(INPUT_MAP) && !gameover_active() && !piemenu_is_open() && !piemenu_locked()
        && control_mode() == CONTROL_USER
        && !play.exit.pending && mapscreen_allowed()
        && mapscreen_open(play.background.palette, play.level, play.scene)) {
        stream_pause_all(1);
        return GAME_STATE_MAP;
    }
    /* 0x00445229: Escape opens the in-game menu (state 6); on a pad,
     * Start (ours: its B stays a cancel and a dodge). */
    if (!paused && !gameover_active() && !piemenu_is_open() && !input_down(INPUT_STANCE)
        && (input_pressed(INPUT_MENU) || (input_pressed(INPUT_CANCEL) && g_input.last_device != INPUT_DEVICE_PAD))) {
        return GAME_STATE_IN_GAME_MENU;
    }
    /* 0x004B72BD: the heroes' keys, the player in control. Not done:
     * 0x004B7278's other conditions (0x00562C94, +0xA9 of 0x00595684). */
    if (!paused && !gameover_active() && !piemenu_is_open() && !piemenu_locked() && control_mode() == CONTROL_USER) {
        if (input_pressed(INPUT_HERO_NEXT)) {
            object_select_next(1);
        } else if (input_pressed(INPUT_HERO_PREV)) {
            object_select_next(-1);
        } else if (input_pressed(INPUT_HERO_ALL)) {
            object_select_all();
        } else if (input_pressed(INPUT_HERO_1) || input_pressed(INPUT_HERO_2) || input_pressed(INPUT_HERO_3)) {
            object_select_hero(input_pressed(INPUT_HERO_1) ? 0 : input_pressed(INPUT_HERO_2) ? 1 : 2);
        }
    }
    if (!paused) {
        play_camera();
        /* The logic runs CLOCK_TICKS_PER_SECOND times a second, the
         * original's way: as many ticks as the frame's time holds. */
        play.tick_time += TICK_MS * CLOCK_TICKS_PER_SECOND;
    }
    ticks = 0;
    while (play.tick_time >= 1000) {
        play.tick_time -= 1000;
        play_tick();
        sfx_events_tick();
        ticks++;
        if (gameover_tick()) {
            return GAME_STATE_LEAVE_GAME;
        }
        if (play.exit.fade > 0 && --play.exit.fade > 0) {
            continue;                   /* 0x00445261: the change waits for the fade */
        }
        if (play.exit.pending && !play_take_exit()) {
            return GAME_STATE_LEAVE_GAME;
        }
        if (play.next_state != 0) {
            break;                      /* the cut scene runs from the next frame */
        }
    }
    sfx_update(ticks);
    stream_update(TICK_MS);
    sceneanim_tick(TICK_MS);
    if (!g.skip_draw) {
        play_draw();
    }
    if ((play.brightness_changed || play.exit.fade > 0) && !gameover_active()) {
        set_bright_palette();           /* 0x00444E4F */
    }
    if (gameover_active()) {
        u8 palette[768];

        gameover_draw();
        gameover_palette(play.background.palette, palette);
        screen_set_palette(palette);
    }
    screen_draw_bars();
    if (invpage_asked() && !gameover_active()) {
        invpage_open();
        stream_pause_all(1);
        return GAME_STATE_INVENTORY;
    }
    if (play.next_state != 0) {
        enum game_state next = play.next_state;

        play.next_state = (enum game_state)0;
        if (!g.window && next != GAME_STATE_CREDITS) {
            /* Ours: a --shot run (the test routes) skips cut scenes, so
             * that a route's ticks stay the game's; the credits end it. */
            slv_log("state %d (%s) skipped (--shot)\n", (int)next, play.cut_scene_name);
            return GAME_STATE_IN_GAME;
        }
        return next;
    }
    return GAME_STATE_IN_GAME;
}

/* ---- the inventory page -------------------------------------------------- */

/* silver.exe 0x00451200 (state 10): the page over the scene as it was;
 * its map button opens the map (0x005357B0, state 11). */
static enum game_state inventory_tick(void)
{
    enum invpage_result r = invpage_tick();

    draw_pointer(0);
    screen_draw_bars();
    if (r == INVPAGE_OPEN) {
        return GAME_STATE_INVENTORY;
    }
    invpage_close();
    if (r == INVPAGE_MAP && mapscreen_open(play.background.palette, play.level, play.scene)) {
        return GAME_STATE_MAP;
    }
    stream_pause_all(0);
    return GAME_STATE_IN_GAME;
}

/* ---- the map ----------------------------------------------------------- */

/* silver.exe 0x00535814 (state 11): the map, then the game; a place
 * chosen is a scene change of kind 5 (0x00536372): ours takes it as a
 * door's, to the place's door. Not done: kind 5 places the party from
 * another table (0x0053C225). */
static enum game_state map_tick(void)
{
    enum mapscreen_result r = mapscreen_tick();
    int level, scene, door;

    if (r == MAPSCREEN_OPEN) {
        draw_pointer(0);
        return GAME_STATE_MAP;
    }
    stream_pause_all(0);
    if (r == MAPSCREEN_TRAVEL) {
        mapscreen_destination(&level, &scene, &door);
        slv_log("map: to %s/%s door %c\n", level_name(level), level_scene_name(level, scene), 'A' + door);
        play.exit.pending = 1;
        play.exit.by_door = 1;
        play.exit.door_level = level;
        play.exit.door_scene = scene;
        play.exit.door_letter = door;
        play.brightness_changed = 1;
    }
    mapscreen_close();
    set_bright_palette();
    return GAME_STATE_IN_GAME;
}

/* ---- the in-game menu --------------------------------------------------- */

#define SFX_MENU_OPEN 0x60      /* 0x00534510 */

/* silver.exe 0x00534454 and 0x0053447C (state 6): the page 0x0056ACD0
 * on the parchment, the speech paused; menu_run's 4 goes back to the
 * game, 2 (QUIT, then YES) leaves it (state 5). Not done: LOAD's save
 * slots. */
/* The name a save gets: the level and the scene (ours). */
static void default_save_name(void)
{
    char name[MENU_SAVE_NAME_MAX];

    snprintf(name, sizeof(name), "%s %s", level_name(play.level), level_scene_name(play.level, play.scene));
    menu_set_default_save_name(name);
}

/* silver.exe 0x0053447C menu_state_run, for state 6 (0x00534454, the
 * in-game page) and state 8 (0x0053442C, the save page). */
static enum game_state game_menu_tick(const struct menu_item *page, enum game_state state)
{
    enum menu_result result;

    if (!g.in_game_menu) {
        load_fixed_palette();
        menu_assets_load();
        menu_open(page, &g.font, &g.small_font, &g.slider, &g.text);
        menu_keep_parchment();
        default_save_name();
        stream_pause_all(1);            /* 0x0046AF0C speech_pause */
        sfx_play(SFX_MENU_OPEN);
        g.in_game_menu = 1;
    }
    result = menu_step();
    screen_clear(0);
    screen_draw_image(g.parchment.pixels, g.parchment.width, g.parchment.height, 0, 0);
    menu_draw();
    draw_cursor();
    screen_draw_bars();
    memcpy(g.palette, g.parchment.palette, sizeof(g.palette));
    g.palette[0] = g.palette[1] = g.palette[2] = 0;     /* as menu_palette: the bars black */
    screen_set_palette(g.palette);
    if (result == MENU_RESULT_NONE) {
        return state;
    }
    menu_assets_free();
    g.in_game_menu = 0;
    switch (result) {
    case MENU_RESULT_QUIT:
        stream_stop_all();
        return GAME_STATE_LEAVE_GAME;
    case MENU_RESULT_LOAD:
        stream_stop_all();
        g.load_slot = menu_slot();
        return GAME_STATE_START_LOADED;
    case MENU_RESULT_SAVE:
        stream_pause_all(0);
        if (!game_save(menu_slot(), menu_save_name())) {
            slv_log("the game was not saved in slot %d\n", menu_slot());
        }
        break;
    default:
        stream_pause_all(0);            /* 0x0046AF5C speech_go_on */
        break;
    }
    play.save_from_script = 0;
    set_bright_palette();
    return GAME_STATE_IN_GAME;
}

static enum game_state in_game_menu_tick(void)
{
    return game_menu_tick(g_menu_in_game, GAME_STATE_IN_GAME_MENU);
}

/* silver.exe 0x0053442C state_save_menu */
static enum game_state save_menu_tick(void)
{
    return game_menu_tick(g_menu_save, GAME_STATE_SAVE_MENU);
}

/* silver.exe 0x005343F4: f0(act), the save page; a save made from it
 * keeps `act` as the scene's act (0x00528964). */
static s32 native_save_menu(s32 act, s32 b, s32 c, s32 d)
{
    (void)b, (void)c, (void)d;
    play.save_act = act;
    play.save_from_script = 1;
    play.next_state = GAME_STATE_SAVE_MENU;
    snprintf(play.cut_scene_name, sizeof(play.cut_scene_name), "save page");
    return 0;
}

/* State 7: the game chosen on a LOAD page. */
static enum game_state start_loaded_tick(void)
{
    if (!game_load(g.load_slot)) {
        return GAME_STATE_MAIN_MENU;
    }
    set_bright_palette();
    return GAME_STATE_IN_GAME;
}

/* silver.exe 0x00540C30: f38(), the game's end: the palettes black, no
 * control, and 0x00693618 = 4, which the scene change (0x004453F8)
 * turns into game state 14, the credits. */
static s32 native_game_end(s32 a, s32 b, s32 c, s32 d)
{
    (void)a, (void)b, (void)c, (void)d;
    control_set(CONTROL_0);
    snprintf(play.cut_scene_name, sizeof(play.cut_scene_name), "credits");
    play.next_state = GAME_STATE_CREDITS;
    return 0;
}

/* Game state 14 (silver.exe 0x00540CD4): the credits, then the game is
 * left. Any confirm, cancel or tap skips them (ours). */
static enum game_state credits_state_tick(void)
{
    static int started;

    if (!started) {
        load_fixed_palette();
        credits_start(g.fixed);
        started = 1;
    }
    if (credits_tick(input_pressed(INPUT_CONFIRM) || input_pressed(INPUT_CANCEL)
                     || input_pressed(INPUT_POINTER_PRIMARY))) {
        screen_draw_bars();
        return GAME_STATE_CREDITS;
    }
    started = 0;
    return GAME_STATE_LEAVE_GAME;
}

/* ---- cut scenes --------------------------------------------------------- */

/* silver.exe 0x0041DA5C: f203(name), a Smacker cut scene from intro/
 * (game state 9). */
static s32 native_play_smacker(s32 name, s32 b, s32 c, s32 d)
{
    const char *text = script_string((u32)name);

    (void)b;
    (void)c;
    (void)d;
    if (text != NULL) {
        snprintf(play.cut_scene_name, sizeof(play.cut_scene_name), "%s", text);
        play.next_state = GAME_STATE_PLAY_SMACKER;
    }
    return 0;
}

/* silver.exe 0x0041DA90: f204(name), an AVI (game state 12). */
static s32 native_play_avi(s32 name, s32 b, s32 c, s32 d)
{
    const char *text = script_string((u32)name);

    (void)b;
    (void)c;
    (void)d;
    if (text != NULL) {
        snprintf(play.cut_scene_name, sizeof(play.cut_scene_name), "%s", text);
        play.next_state = GAME_STATE_PLAY_GAME_AVI;
    }
    return 0;
}

#define CUT_FADE_FRAMES 0x22    /* 0x004449BA: the fade starts this many frames before the end */
#define CUT_FADE_STEPS 0x20     /* 0x004449CB */

/* silver.exe 0x00444520 (state 9): 0x0044455C opens intro/<name>.smk
 * and centres it, 0x00444844 shows a frame a call; after the last the
 * game goes on (state 1). The original pans a video wider than 640
 * (0x00444AA4); ours shows it whole in a wide frame, centred. */
static enum game_state cut_smacker_tick(void)
{
    char path[96];
    int level = FADE_TICKS;

    if (!play.cut_smk_open) {
        snprintf(path, sizeof(path), "intro/%s.smk", play.cut_scene_name);
        if (!smacker_open(&play.cut_smk, path)) {
            slv_log("cut scene %s: no such video\n", path);
            return GAME_STATE_IN_GAME;
        }
        play.cut_smk_open = 1;
        play.cut_clock = 0;
        if (!smacker_next(&play.cut_smk)) {
            play.cut_smk.frame = play.cut_smk.frame_count;
        }
    }
    play.cut_clock += TICK_MS;
    while (play.cut_clock >= (u32)play.cut_smk.frame_ms && play.cut_smk.frame != 0
           && play.cut_smk.frame < play.cut_smk.frame_count) {
        play.cut_clock -= (u32)play.cut_smk.frame_ms;
        if (!smacker_next(&play.cut_smk)) {
            break;
        }
    }
    if (play.cut_smk.frame == 0 || play.cut_smk.frame >= play.cut_smk.frame_count) {
        smacker_close(&play.cut_smk);
        play.cut_smk_open = 0;
        set_bright_palette();
        return GAME_STATE_IN_GAME;
    }
    screen_clear(0);
    screen_draw_image(play.cut_smk.pixels, play.cut_smk.width, play.cut_smk.height,
                      (play.cut_smk.width - g_screen.view_width) / 2, 0);
    if (play.cut_smk.frame > play.cut_smk.frame_count - CUT_FADE_FRAMES) {
        int into = play.cut_smk.frame - (play.cut_smk.frame_count - CUT_FADE_FRAMES);

        level = FADE_TICKS - SLV_MIN(CUT_FADE_STEPS, into) * FADE_TICKS / CUT_FADE_STEPS;
    }
    set_faded_palette(play.cut_smk.palette, level);
    screen_draw_bars();
    return GAME_STATE_PLAY_SMACKER;
}

/* silver.exe avi_play_file (state 12): the AVI, then the game. */
static enum game_state cut_avi_tick(void)
{
    if (g.movie == NULL) {
        g.movie = movie_open(play.cut_scene_name);
        g.movie_ms = 0;
        if (g.movie == NULL) {
            slv_log("no movie we can play for %s: skipped\n", play.cut_scene_name);
            return GAME_STATE_IN_GAME;
        }
        if (g.rgbx == NULL) {
            g.rgbx = malloc((size_t)SCREEN_MAX_WIDTH * SCREEN_HEIGHT * 4);
        }
    }
    g.movie_ms += TICK_MS;
    if (!movie_update(g.movie, g.movie_ms) || g.rgbx == NULL) {
        movie_close(g.movie);
        g.movie = NULL;
        set_bright_palette();
        return GAME_STATE_IN_GAME;
    }
    movie_draw(g.movie, g.rgbx, g_screen.width, g_screen.height);
    g.present_rgbx = 1;
    return GAME_STATE_PLAY_GAME_AVI;
}

/* silver.exe 0x0041D4D0: the scene's palette, each colour times the
 * brightness, at most 255. */
static void set_bright_palette(void)
{
    u8 out[768];
    int i;

    for (i = 0; i < 768; i++) {
        float v = (float)play.background.palette[i] * play.brightness;

        if (play.exit.fade > 0) {
            v = v * (float)play.exit.fade / (float)EXIT_FADE_STEPS;
        }

        out[i] = (u8)(v > COLOUR_MOST ? COLOUR_MOST : v);
    }
    screen_set_palette(out);
    play.brightness_changed = 0;
}

/* silver.exe 0x0043A428: f243(brightness), 65536 the palette as it
 * is (0x0043A458; when 0x00692248 is set, not known, it stays 1.0). */
static s32 native_brightness(s32 value, s32 b, s32 c, s32 d)
{
    (void)b;
    (void)c;
    (void)d;
    play.brightness = (float)value / BRIGHTNESS_ONE;
    play.brightness_changed = 1;
    return 0;
}

/* silver.exe 0x00445F68: leaves the game for the main menu. */
static enum game_state game_leave(void)
{
    if (gameover_active()) {
        gameover_reset();
        screen_set_palette(play.background.palette);
    }
    play_close();
    return GAME_STATE_MAIN_MENU;
}

/* ---- full screen movies ----------------------------------------------- */

/* silver.exe 0x00414EF0 avi_play_default (state 16) and avi_play_file
 * (state 4): the movie, then `next`. Any confirm, cancel or tap skips
 * it (ours). */
static enum game_state movie_tick(enum game_state now, enum game_state next)
{
    if (g.movie == NULL) {
        g.movie = movie_open(INTRO_MOVIE);
        g.movie_ms = 0;
        if (g.movie == NULL) {
            slv_log("no movie we can play for %s: skipped\n", INTRO_MOVIE);
            return next;
        }
        if (g.rgbx == NULL) {
            g.rgbx = malloc((size_t)SCREEN_MAX_WIDTH * SCREEN_HEIGHT * 4);
        }
    }
    g.movie_ms += TICK_MS;
    if (!movie_update(g.movie, g.movie_ms) || input_pressed(INPUT_CONFIRM) || input_pressed(INPUT_CANCEL)
        || input_pressed(INPUT_POINTER_PRIMARY) || g.rgbx == NULL) {
        movie_close(g.movie);
        g.movie = NULL;
        g.idle = MENU_IDLE_TICKS;
        return next;
    }
    movie_draw(g.movie, g.rgbx, g_screen.width, g_screen.height);
    g.present_rgbx = 1;
    return now;
}

/* ---- the state machine ------------------------------------------------ */

/* silver.exe 0x0041A16C game_state_step */
static void game_state_step(void)
{
    switch (g.state) {
    case GAME_STATE_MAIN_MENU:
        g.state = main_menu_tick();
        break;
    case GAME_STATE_NEW_GAME:
        g.state = game_new();
        break;
    case GAME_STATE_PLAY_SMACKER:
        g.state = cut_smacker_tick();
        break;
    case GAME_STATE_IN_GAME_MENU:
        g.state = in_game_menu_tick();
        break;
    case GAME_STATE_SAVE_MENU:
        g.state = save_menu_tick();
        break;
    case GAME_STATE_INVENTORY:
        g.state = inventory_tick();
        break;
    case GAME_STATE_MAP:
        g.state = map_tick();
        break;
    case GAME_STATE_START_LOADED:
        g.state = start_loaded_tick();
        break;
    case GAME_STATE_PLAY_GAME_AVI:
        g.state = cut_avi_tick();
        break;
    case GAME_STATE_PLAY_AVI:
    case GAME_STATE_PLAY_DEFAULT_AVI:
        g.state = movie_tick(g.state, GAME_STATE_MAIN_MENU);
        break;
    case GAME_STATE_IN_GAME:
        g.state = in_game_tick();
        break;
    case GAME_STATE_LEAVE_GAME:
        g.state = game_leave();
        break;
    case GAME_STATE_CREDITS:
        g.state = credits_state_tick();
        break;
    case GAME_STATE_QUIT:
        g.running = 0;
        break;
    default:
        slv_log("game state %d is not reimplemented yet\n", (int)g.state);
        g.state = GAME_STATE_MAIN_MENU;
        break;
    }
}

int game_run(const struct game_options *opt)
{
    u32 late = 0;               /* ms behind the clock */
    int skipped = 0;

    memset(&g, 0, sizeof(g));
    g_start_scene = opt->scene;
    /* 0x0041A57B: window_create starts with the intro (state 16). A
     * --shot starts at the menu (ours). */
    g.state = opt->new_game ? GAME_STATE_NEW_GAME
              : opt->shot != NULL ? GAME_STATE_MAIN_MENU : GAME_STATE_PLAY_DEFAULT_AVI;
    g.idle = MENU_IDLE_TICKS;
    g.running = 1;
    if (opt->load_slot >= 0) {
        g.state = game_load(opt->load_slot) ? GAME_STATE_IN_GAME : GAME_STATE_MAIN_MENU;
    }

    if (opt->shot != NULL) {
        int t;

        g_input.last_device = INPUT_DEVICE_KEYBOARD;
        if (opt->route != NULL && !route_load(opt->route)) {
            return 1;
        }
        for (t = 0; t < SHOT_TICKS + opt->shot_ticks; t++) {
            if (opt->route != NULL) {
                route_tick(t);
            }
            game_state_step();
        }
        if (opt->route != NULL) {
            route_left();
        }
        if (opt->save_slot >= 0) {
            if (!game_save(opt->save_slot, "--save")) {
                slv_log("--save: slot %d not written\n", opt->save_slot);
            }
            game_state_step();
        }
        if (!screen_write_ppm(opt->shot)) {
            slv_fatal("Cannot write %s", opt->shot);
        }
        if (g.menu_open) {
            main_menu_close();
        }
        play_close();
        return 0;
    }

    g.window = 1;
    if (!platform_video_init("Silver", g_screen.width, g_screen.height)) {
        slv_fatal("Cannot open a window");
    }
    platform_show_system_cursor(0);
    if (!mixer_open()) {
        slv_log("no sound output: the game runs silent\n");
    }
    g_input.pointer_x = g_screen.fixed_x + SCREEN_WIDTH / 2;
    g_input.pointer_y = SCREEN_HEIGHT / 2;
    while (g.running) {
        u32 start = platform_ticks(), spent;

        input_update();
        if (input_pressed(INPUT_QUIT)) {
            break;
        }
        if (input_pressed(INPUT_TOGGLE_FULLSCREEN)) {
            platform_video_toggle_fullscreen();
        }
        if (input_pressed(INPUT_TOGGLE_VIEW)) {
            screen_toggle_view();
        }
        g.present_rgbx = 0;
        game_state_step();
        if (input_pressed(INPUT_SCREENSHOT)) {
            char path[1200];

            snprintf(path, sizeof(path), "%s/shot-%u.ppm", platform_save_dir(), (unsigned)platform_ticks());
            if (screen_write_ppm(path)) {
                printf("saved %s\n", path);
            }
        }
        if (g.present_rgbx) {
            platform_video_present_rgb(g.rgbx, g_screen.width * 4);
        } else if (!g.skip_draw) {
            screen_present();
        }
        /* Ours: a host too slow to draw every tick draws only some, so the
         * game keeps its speed. */
        spent = platform_ticks() - start;
        if (spent + late < TICK_MS) {
            platform_delay(TICK_MS - spent - late);
            late = 0;
        } else {
            late = SLV_MIN(late + spent - TICK_MS, SKIP_MOST * TICK_MS);
        }
        skipped = g.state == GAME_STATE_IN_GAME && late >= TICK_MS && skipped < SKIP_MOST ? skipped + 1 : 0;
        g.skip_draw = skipped > 0;
    }
    if (g.menu_open) {
        main_menu_close();
    }
    if (g.in_game_menu) {
        menu_assets_free();
        g.in_game_menu = 0;
    }
    play_close();
    if (g.marks_loaded > 0) {
        sprite_bank_free(&g.marks);
    }
    movie_close(g.movie);
    g.movie = NULL;
    free(g.rgbx);
    g.rgbx = NULL;
    mixer_close();
    platform_video_shutdown();
    return 0;
}
