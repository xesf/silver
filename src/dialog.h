/*
 * dialog.h - the conversations of a scene and the cutscene commands of
 * the scripts (silver.exe's dialog.c).
 *
 * A scene's conversations are in its text file (text.h), read when the
 * scene starts (0x0042C4D0 dialog_load). A conversation is a list of
 * sequences: each time the scripts start it (engine function 75,
 * f75(name, second name)) it plays the sequence at its place and moves
 * on, so that talking to someone again says the next thing. The last
 * sequence, when it is one of the earlier ones, sends it back there;
 * an IGNORE in the list sends it back to the first. When the list is
 * used up, the conversation does not start again.
 *
 * A sequence is a list of items played in order, one at a time
 * (0x0042CD90 dialog_update, each tick):
 *
 *   a text's key   a line: its speaker says it (the speech file
 *                  levels/<level>/<scene>/<key>.WAV) and, as the game's
 *                  options say, it shows as text. A key starting with
 *                  $, + or ? is a choice for the player.
 *   BREAK1..20     the sequence waits: engine function 109 answers the
 *                  number, and the script goes on with 223 when it has
 *                  done what the break was for.
 *   INTERUPT,      skipped; set after a line, the line can be cut short.
 *   INTERUP2..9
 *   TIMED          the next line is played as it is.
 *   the end        the conversation ends.
 *
 * A line ends when its speech has played, when its text has been shown,
 * or both, as it was started (0x0055FB94: 1 text, 2 speech, 3 both).
 * The game's option (0x00569DDC) is speech alone (2) unless the player
 * changes it; a choice is always both, and a line without its speech
 * file is text.
 *
 * The timer counts the time the scripts see (variables 54 and 91,
 * 0x00691658): the performance counter over 100000 (0x0041D8C2). On
 * the Windows 95 and 98 the game was made for, that counter runs at
 * 1193182 Hz, so the unit is 1/11.93 s. Engine function 213
 * (0x00434C58) marks the time (0x00592A8C), 297 (0x00434C88) answers
 * whether n units have gone since, 298 (0x00434CCC) whether between lo
 * and hi have.
 *
 * Ours:
 *  - the timer follows the logic ticks (70 a second), not the machine's
 *    counter, so that a shot is the same each time;
 *  - text shows for 2 seconds and 1/20 s a character, a page at a time,
 *    or until the action skips it; the original's text box (0x00429700)
 *    is not read yet;
 *  - a question ('?' key) waits on its last page for the answer: left
 *    and right take the other answer, the action gives it (the
 *    original's two buttons, 0x0042A063, under the pointer); the
 *    answers show as GLOBAL.eng's NO and YES; the other choices ('$',
 *    '+') play as lines, without asking the player;
 *  - not done: the speaker's talking animation (0x0053D570), turning to
 *    the speaker, halting walking characters when a conversation starts
 *    (0x0042DE20), and a conversation with flag 1 (TEXT_CONVERSATION_
 *    GOES_ON), which plays as any other.
 *
 * While a conversation plays, the control mode is IC_DIALOG
 * (control.h); at a break and at its end it is the mode found when it
 * started.
 */

#ifndef SLV_DIALOG_H
#define SLV_DIALOG_H

#include "silver.h"

/* The timer now, in its units. */
s32 dialog_time(void);

/* One logic tick: the timer's variables. */
void dialog_tick(void);

/* The scene's conversations: levels/<level>/<scene>/<scene>.ENG. 0 when
 * the file does not read (the scene then has none). */
int dialog_enter_scene(const char *level, const char *scene);

/* Ends the conversation and frees the scene's. */
void dialog_leave_scene(void);

/* One logic tick of the conversation playing (0x0042CD90). */
void dialog_update(void);

/* The text on screen, or NULL: the page of a line shown as text, up to
 * its form feed or end. Its speaker and colour name in *speaker and
 * *colour. */
const char *dialog_subtitle(const char **speaker, const char **colour);

/* Ours: a number that changes as each line starts (the text box is
 * placed then, 0x0042BDD0). */
unsigned dialog_line_serial(void);

/* Gives the scripts the conversation and timer functions. */
void dialog_init_natives(void);

/* silver.exe 0x0042D620: whether the hero can talk with the NPC (object
 * addresses) now. */
int dialog_can_talk(u32 npc, u32 hero);

/* Starts their talk, as the player's (engine function 295 answers 1
 * for the NPC). 0 when it cannot. */
int dialog_talk(u32 npc, u32 hero);

/* Whether a question's box waits for its answer now; *yes: the answer
 * the action gives. */
int dialog_question(int *yes);

/* A '+' line's choice of heroes while its box waits (party.h), and the
 * portrait in focus (its count: OK); NULL when none waits. */
struct party_choice;
const struct party_choice *dialog_heroes(int *focus);

/* The portrait i taken or dropped, or -1 OK: the choice made. 0 when
 * none waits or the rules refuse. */
int dialog_pick(int i);

/* Answers the question shown (1 yes, 0 no), as its button does; 0
 * when none is asked. */
int dialog_answer(int yes);

/* Saved games (save.h): who talked last, the mark. */
struct save_out;
struct save_in;
void dialog_save(struct save_out *out);
int dialog_load_saved(struct save_in *in);

#endif
