/*
 * viewer.h - the scene viewer (development).
 */

#ifndef SLV_VIEWER_H
#define SLV_VIEWER_H

struct viewer_options {
    const char *scene;  /* "<area>/<scene>" or a whole name; NULL: the first */
    const char *shot;   /* write one frame to this PPM file, no window */
    int floor;          /* draw a character at each door */
};

/* Prints every scene background with its size. 0 when there are some. */
int viewer_list(void);

int viewer_run(const struct viewer_options *opt);

#endif /* SLV_VIEWER_H */
