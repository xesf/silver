/*
 * main.c - the command line.
 *
 * The program starts the game (game.c: the main menu for now). The
 * development tools (the scene viewer, the checks of each kind of file)
 * take options.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "screen.h"
#include "silver.h"
#include "dialog.h"
#include "game.h"
#include "items.h"
#include "mapscreen.h"
#include "movie.h"
#include "options.h"
#include "movieview.h"
#include "script.h"
#include "scriptview.h"
#include "sfx.h"
#include "stream.h"
#include "model.h"
#include "anim.h"
#include "modelview.h"
#include "controltext.h"
#include "text.h"
#include "spriteview.h"
#include "viewer.h"

static const char *option(const char *arg, const char *name)
{
    size_t length = strlen(name);

    return strncmp(arg, name, length) == 0 && arg[length] == '=' ? arg + length + 1 : NULL;
}

static void usage(void)
{
    printf("silver %s - a reimplementation of Silver (1999)\n\n"
           "  --data=<folder>    the game's files (default: data/, or the Steam install)\n"
           "  --language=<name>  a language of the Steam release (french, german, ...)\n"
           "  --new-game         start a new game, not at the main menu\n"
           "  --no-subtitles     the conversations' speech without their text\n"
           "  --viewer           the scene viewer instead of the game\n"
           "  --scene=<name>     the scene viewer at a scene, e.g. haven/PATH; with\n"
           "                     --new-game the game there, once Davhouse made the hero\n"
           "  --aspect=<shape>   4:3 (default for now), 16:10 or 16:9\n"
           "  --letterbox        start in the original 4:3 view (the default for now)\n"
           "  --wide             start in the wide view\n"
           "  --shot=<file.ppm>  write one frame (the menu, or with --scene a scene) and quit\n"
           "  --ticks=N          with --shot: N logic ticks (1/70 s) later\n"
           "  --load=N           start with saved game N (the save folder's N.slv)\n"
           "  --save=N           with --shot: save the game into N after the ticks\n"
           "  --route=<file>     with --shot: the hero walks and uses doors as the\n"
           "                     file orders (src/route.h)\n"
           "  --version          print the version\n"
           "  --list             list every scene background with its size\n"
           "  --banks            list every sprite bank (sprites/*.SPR)\n"
           "  --map              list the map's places (levels/map.sct)\n"
           "  --bank=<name>      with --shot: every frame of a sprite bank, e.g. FONT\n"
           "  --movies           decode every Smacker video\n"
           "  --control-texts    the lessons' lines for each device, and whether they fit\n"
           "  --texts            read every text file (.eng)\n"
           "  --text=<file>      print a text file's lines, e.g. levels/verdante/outermil/outermil.eng\n"
           "  --scripts          load and decode every script (.SCT)\n"
           "  --scene-scripts    enter every scene and run its script's start\n"
           "  --items            list the item table (chars/items/weapons.SCT)\n"
           "  --sounds           decode every sound (.wav), check the sound events\n"
           "                     and the music table\n"
           "  --floor            in the viewer: a character at each door\n"
           "  --models           read every character model (.CHR)\n"
           "  --model=NAME --shot=FILE.ppm [--anim=NAME] [--frame=N] [--yaw=DEG]\n"
           "                     draw a character in four views\n"
           "  --anims            read every animation (.ANM) and TEMPLATE.GBL\n"
           "  --script=<name>    a script as C-like code, e.g. sprites/sprites.SCT\n"
           "  --movie=<name>     with --shot: a frame of a video, e.g. intro/silver2.smk\n"
           "                     or INTRO.AVI (the Steam release's intro/INTRO.ogv)\n"
           "  --frame=<n>        the frame for --movie (default 0)\n\n"
           "Menu: the mouse, or arrows / d-pad and Return / A, Escape / B to go back.\n"
           "Viewer: arrows or WASD move the camera, Page Up / Page Down change scene.\n"
           "F2 wide / 4:3 view, F11 full screen, F12 screenshot.\n",
           SLV_VERSION);
}

int main(int argc, char **argv)
{
    struct viewer_options opt;
    enum screen_aspect aspect = SCREEN_ASPECT_4_3;    /* the original's, for now */
    int no_subtitles = 0;
    int letterbox = 1;                  /* ours, for now: the original's 4:3 view first (--wide) */
    int list = 0, banks = 0, movies = 0, texts = 0, control_texts = 0, scripts = 0, frame = 0, viewer = 0;
    int new_game = 0;
    int ticks = 0;
    int load_slot = -1, save_slot = -1;
    const char *route = NULL;
    const char *language = NULL;
    const char *bank = NULL, *movie = NULL;
    struct modelview_options model;
    int i;

    memset(&opt, 0, sizeof(opt));
    memset(&model, 0, sizeof(model));
    for (i = 1; i < argc; i++) {
        const char *v;

        if ((v = option(argv[i], "--data")) != NULL) {
            platform_set_data_dir(v);
        } else if ((v = option(argv[i], "--language")) != NULL) {
            language = v;
        } else if ((v = option(argv[i], "--scene")) != NULL) {
            opt.scene = v;
        } else if ((v = option(argv[i], "--aspect")) != NULL) {
            if (!screen_parse_aspect(v, &aspect)) {
                fprintf(stderr, "silver: --aspect takes 4:3, 16:10 or 16:9\n");
                return 2;
            }
        } else if ((v = option(argv[i], "--movie")) != NULL) {
            movie = v;
        } else if ((v = option(argv[i], "--frame")) != NULL) {
            frame = atoi(v);
        } else if ((v = option(argv[i], "--ticks")) != NULL) {
            ticks = atoi(v);
        } else if ((v = option(argv[i], "--load")) != NULL) {
            load_slot = atoi(v);
        } else if ((v = option(argv[i], "--save")) != NULL) {
            save_slot = atoi(v);
        } else if ((v = option(argv[i], "--route")) != NULL) {
            route = v;
        } else if (strcmp(argv[i], "--no-subtitles") == 0) {
            no_subtitles = 1;
        } else if (strcmp(argv[i], "--new-game") == 0) {
            new_game = 1;
        } else if ((v = option(argv[i], "--script")) != NULL) {
            return scriptview_list(v);
        } else if (strcmp(argv[i], "--scene-scripts") == 0) {
            return game_check_scenes();
        } else if (strcmp(argv[i], "--sounds") == 0) {
        {
            int sounds = sfx_check();

            return stream_check() && sounds == 0 ? 0 : 1;
        }
        } else if ((v = option(argv[i], "--model")) != NULL) {
            model.model = v;
        } else if ((v = option(argv[i], "--anim")) != NULL) {
            model.anim = v;
        } else if ((v = option(argv[i], "--yaw")) != NULL) {
            model.yaw = (float)atof(v);
        } else if (strcmp(argv[i], "--models") == 0) {
            return model_check() ? 0 : 1;
        } else if (strcmp(argv[i], "--anims") == 0) {
            return anim_check() ? 0 : 1;
        } else if (strcmp(argv[i], "--items") == 0) {
            return items_check();
        } else if (strcmp(argv[i], "--map") == 0) {
            return mapscreen_check() ? 0 : 1;
        } else if (strcmp(argv[i], "--scripts") == 0) {
            scripts = 1;
        } else if (strcmp(argv[i], "--control-texts") == 0) {
            control_texts = 1;
        } else if (strcmp(argv[i], "--texts") == 0) {
            texts = 1;
        } else if ((v = option(argv[i], "--text")) != NULL) {
            return text_print(v);
        } else if (strcmp(argv[i], "--floor") == 0) {
            opt.floor = 1;
        } else if (strcmp(argv[i], "--viewer") == 0) {
            viewer = 1;
        } else if (strcmp(argv[i], "--movies") == 0) {
            movies = 1;
        } else if ((v = option(argv[i], "--bank")) != NULL) {
            bank = v;
        } else if ((v = option(argv[i], "--shot")) != NULL) {
            opt.shot = v;
        } else if (strcmp(argv[i], "--letterbox") == 0) {
            letterbox = 1;
        } else if (strcmp(argv[i], "--wide") == 0) {
            letterbox = 0;
        } else if (strcmp(argv[i], "--banks") == 0) {
            banks = 1;
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("silver %s\n", SLV_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--list") == 0) {
            list = 1;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage();
            return 0;
        } else if (strncmp(argv[i], "-psn_", 5) == 0) {
            /* macOS Finder's process serial number: ignore. */
        } else {
            fprintf(stderr, "silver: unknown option %s (--help lists them)\n", argv[i]);
            return 2;
        }
    }
    if (language != NULL) {
        if (!platform_set_language(language)) {
            fprintf(stderr, "silver: no language %s in %s\n", language, platform_data_dir());
            return 2;
        }
        g_options.language = platform_language();
    } else if (opt.shot == NULL && !list && !banks && !movies && !texts && !scripts) {
        options_load_settings();        /* a played game: the player's language */
    }
    if (no_subtitles) {
        g_options.subtitles = 0;
    }
    if (list) {
        return viewer_list();
    }
    if (banks) {
        return spriteview_list();
    }
    if (movies) {
        return movieview_list();
    }
    if (control_texts) {
        return controltext_check();
    }
    if (texts) {
        return text_check_all();
    }
    if (scripts) {
        return script_check_all();
    }
    if (movie != NULL) {
        if (opt.shot == NULL) {
            fprintf(stderr, "silver: --movie needs --shot=<file.ppm>\n");
            return 2;
        }
        if (strstr(movie, ".smk") == NULL && strstr(movie, ".SMK") == NULL) {
            return movie_still(movie, frame, opt.shot);     /* an AVI's name: its .ogv */
        }
        return movieview_still(movie, frame, opt.shot);
    }
    if (model.model != NULL) {
        if (opt.shot == NULL) {
            fprintf(stderr, "silver: --model needs --shot=<file.ppm>\n");
            return 2;
        }
        model.frame = (float)frame;
        model.shot = opt.shot;
        return modelview_shot(&model);
    }
    if (bank != NULL) {
        if (opt.shot == NULL) {
            fprintf(stderr, "silver: --bank needs --shot=<file.ppm>\n");
            return 2;
        }
        return spriteview_sheet(bank, opt.shot);
    }
    if (!platform_data_there()) {
        slv_fatal("The game's files were not found. This program needs your own copy of Silver (the CDs, or the "
                  "Steam or GOG release). Copy its folder, the one with levels, chars, sprites, sound and intro, "
                  "and fixed.pal, %s. README.md says more.", platform_data_place());
    }
    screen_init(aspect, letterbox);
    if (viewer || (opt.scene != NULL && !new_game)) {
        return viewer_run(&opt);
    }
    {
        struct game_options game;

        memset(&game, 0, sizeof(game));
        game.shot = opt.shot;
        game.new_game = new_game;
        game.shot_ticks = ticks;
        game.scene = opt.scene;
        game.route = route;
        game.load_slot = load_slot;
        game.save_slot = save_slot;
        return game_run(&game);
    }
}
