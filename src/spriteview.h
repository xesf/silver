/*
 * spriteview.h - checks and contact sheets of the sprite banks
 * (development).
 */

#ifndef SLV_SPRITEVIEW_H
#define SLV_SPRITEVIEW_H

/* Prints every bank of sprites/ with its counts. 0 when all load. */
int spriteview_list(void);

/* Writes all the frames of sprites/<name>.SPR to a PPM file. */
int spriteview_sheet(const char *name, const char *path);

#endif /* SLV_SPRITEVIEW_H */
