/*
 * game.h - the game's states and its loop: silver.exe's WinMain
 * (0x00419E10) pumps the window's messages, then runs one step of the
 * state machine (0x0041A16C game_state_step) on g_game_state
 * (0x0055D030), over and over.
 */

#ifndef SLV_GAME_H
#define SLV_GAME_H

/* The original's state numbers (docs/reverse.md). */
enum game_state {
    GAME_STATE_IN_GAME = 1,
    GAME_STATE_MAIN_MENU = 2,
    GAME_STATE_QUIT = 3,
    GAME_STATE_PLAY_AVI = 4,        /* then the main menu */
    GAME_STATE_LEAVE_GAME = 5,
    GAME_STATE_IN_GAME_MENU = 6,    /* Escape in the game: load, options, quit */
    GAME_STATE_START_LOADED = 7,    /* a loaded game: no fade */
    GAME_STATE_SAVE_MENU = 8,       /* the save page (engine function 302) */
    GAME_STATE_PLAY_SMACKER = 9,    /* a Smacker cut scene, then the game */
    GAME_STATE_INVENTORY = 10,      /* the inventory page, then the game or the map */
    GAME_STATE_MAP = 11,            /* the map of Jarrah, then the game */
    GAME_STATE_PLAY_GAME_AVI = 12,  /* an AVI, then the game */
    GAME_STATE_CREDITS = 14,        /* the credits, then the game is left (credits.h) */
    GAME_STATE_NEW_GAME = 15,
    GAME_STATE_PLAY_DEFAULT_AVI = 16 /* the intro at the start, then the main menu */
};

struct game_options {
    const char *shot;   /* write a frame to this PPM, no window */
    int new_game;       /* start a new game, not at the main menu */
    int shot_ticks;     /* with shot: this many logic ticks more first */
    const char *scene;  /* with new_game: go on to this LEVEL/SCENE once the hero is made */
    const char *route;  /* with shot: route.h's orders for the hero */
    int load_slot;      /* start with this slot's saved game; -1 none */
    int save_slot;      /* with shot: save into this slot after the ticks; -1 none */
};

/* Runs the game from the main menu until the player quits. */
int game_run(const struct game_options *opt);

/* Enters every scene of levels.sct, runs its script's start and plays
 * it two seconds; prints
 * what stopped and the engine functions the scripts wait for. 0 when
 * every scene loads. */
int game_check_scenes(void);

/* Saved games (save.h): the game into a slot, a slot's game. 0 when
 * it cannot. silver.exe 0x00528948, 0x005292BC */
int game_save(int slot, const char *description);
int game_load(int slot);

#endif /* SLV_GAME_H */
