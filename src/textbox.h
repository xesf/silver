/*
 * textbox.h - the conversation's text box: the page of a line shown as
 * text, in a box tinted by the line's colour, by its speaker.
 *
 * silver.exe draws it from the box at 0x00592918, set up for a plain line
 * by 0x0042AB74 dialog_box_plain:
 *  - the box 515 x 104 (+0x28, +0x2C), the text in it from (68, 26),
 *    432 wide and 66 high (+0x30 .. +0x3C), in the font of 0x005D7740,
 *    which is FONT (bank 22, 0x00455BB0);
 *  - its inside: the picture under it put through the line's colour
 *    table (+0x4C, from the text record's colour name, 0x0042A974);
 *    the tables are built for the palette by 0x0042CC84 (one a colour
 *    name: RED, GREY, BROWN, GREEN, BLUE1, BLUE2, PURPLE1, PURPLE2, as
 *    0x0055FD60 lists them), each by 0x0042B420 dialog_colour_table:
 *    colour i goes to lo + (r + g + b) / (max - min + 1) * (hi - lo + 1),
 *    chopped, max and min the palette's largest and smallest r + g + b;
 *  - its border in colour 0x0F (+0x48, drawn by 0x00403599);
 *  - its place (0x0042BEB4 dialog_box_place): centred over the speaker,
 *    8 pixels in from the view's sides; above the speaker's drawn box
 *    with 12 pixels between when there is room, else below it, else at
 *    the top or the bottom, whichever side has more room; between y 68
 *    and 472.
 *  - the lines: words broken at 432 pixels (0x0042A3DC dialog_box_layout),
 *    as many lines a page as fit in 66, the rest on the next page.
 * Not done: the tail toward the speaker (0x00403373, 0x00403825,
 * 0x00403930), the other boxes ('$', '?' lines: 0x0042AE10,
 * 0x0042ACA8; the '+' line's heroes, 0x0042AFD8, ours draws its own
 * way, party.h), the border's exact shape.
 */

#ifndef SLV_TEXTBOX_H
#define SLV_TEXTBOX_H

#include "camera.h"

/* Loads the font. 0 when it does not load. */
int textbox_init(void);

void textbox_free(void);

/* Draws the conversation's text, if any, into the frame: the scene's
 * camera (NULL: none), where its picture's (0, 0) is in the frame, and
 * its width. The box keeps to what of the picture the view shows (ours:
 * the original's view is always 640 of picture). */
void textbox_draw(const struct camera *camera, int origin_x, int origin_y, int picture_width);

/* Where the box's page that starts at `page` ends: at its form feed, at
 * its end, or at the first line the box has no room for (the
 * original's layout pages there too, 0x0042A600). */
const char *textbox_page_end(const char *page);

/* For the check: how many of `text`'s pages need more lines than the
 * box holds. */
int textbox_overflows(const char *text);

/* The pointer on what the box offers, as last drawn: an answer (0 no, 1
 * yes); a hero's portrait, or the choice's count for OK; -1 none. */
int textbox_answer_at(int x, int y);
int textbox_choice_at(int x, int y);

/* silver.exe 0x0042A908 dialog_portrait: the BIGPORTS frame of a
 * character's name (a last digit dropped), or -1. */
int textbox_portrait_frame(const char *name);

/* For the check: whether the box has a colour of that name. */
int textbox_colour_known(const char *name);

#endif
