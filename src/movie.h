/*
 * movie.h - the full screen movies with their sound: the intro before
 * the main menu, and the AVIs the scripts play (game states 4, 12, 16).
 *
 * silver.exe plays `INTRO.AVI` and the others through AVIFile; the CD's
 * are Indeo 3 with ADPCM sound, the Steam release's the same movies as
 * Theora and Vorbis (`intro/<name>.ogv`). Ours plays the .ogv ones;
 * Indeo 3 is not done yet, so on the CD's data a movie is skipped.
 */

#ifndef SLV_MOVIE_H
#define SLV_MOVIE_H

#include "silver.h"

struct movie;

/* Opens `name` as the original names it ("INTRO.AVI"): the .ogv of the
 * same name is played. NULL when there is none that we can play. */
struct movie *movie_open(const char *name);

/* Advances to the time `ms` since the start (the sound's clock when
 * there is sound). 0 once the movie has ended. */
int movie_update(struct movie *m, u32 ms);

/* Draws the picture centred on a black frame of `width` x `height`, 4
 * bytes a pixel (red, green, blue, unused). */
void movie_draw(const struct movie *m, u8 *rgbx, int width, int height);

void movie_close(struct movie *m);

/* 1 when movie_open(name) would find a file. */
int movie_available(const char *name);

/* `--movie=NAME.ogv --frame=N --shot=x.ppm`: frame N as a PPM. */
int movie_still(const char *name, int frame, const char *path);

#endif /* SLV_MOVIE_H */
