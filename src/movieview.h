/*
 * movieview.h - checks and stills of the Smacker videos (development).
 */

#ifndef SLV_MOVIEVIEW_H
#define SLV_MOVIEVIEW_H

/* Decodes every frame of every video in intro/ and levels/. 0 when all
 * decode. */
int movieview_list(void);

/* Writes frame `frame` (from 0) of a video to a PPM file. */
int movieview_still(const char *name, int frame, const char *path);

#endif /* SLV_MOVIEVIEW_H */
