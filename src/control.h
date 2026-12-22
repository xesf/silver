/*
 * control.h - who commands the heroes: the original's
 * input_control_system (silver.exe 0x00565BD8), 1 when a new game
 * starts. The scripts set it (engine function 273, 0x004B6904
 * control_set) and read it (118, 0x004B69B0); a conversation sets
 * IC_DIALOG while it plays and gives back the mode it found at its
 * breaks and its end (dialog.h).
 *
 * The names are the original's, from its asserts; 2 and 3 have none
 * there (the scripts set 2 for their cutscenes).
 *
 * Not done: what setting a mode does to the heroes (0x004B6962: 2 and 4
 * clear the +0x58 of each hero's part +0x70) and to the interface
 * (0x0044DED4, 0x0044DF40).
 */

#ifndef SLV_CONTROL_H
#define SLV_CONTROL_H

enum control_mode {
    CONTROL_0 = 0,              /* no name in the original; the game's end (0x00540CC0) */
    CONTROL_USER = 1,           /* IC_USER: the player */
    CONTROL_2 = 2,              /* no name in the original; the scripts' cutscenes */
    CONTROL_3 = 3,              /* no name in the original */
    CONTROL_DIALOG = 4,         /* IC_DIALOG: a conversation */
    CONTROL_PIE_MENU = 5        /* IC_PIE_MENU */
};

/* A new game: CONTROL_USER. */
void control_reset(void);

int control_mode(void);

/* silver.exe 0x004B6904 control_set */
void control_set(int mode);

/* Gives the scripts engine functions 118 and 273. */
void control_init_natives(void);

#endif
