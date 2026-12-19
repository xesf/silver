/*
 * modelview.h - a character's model, posed, to a PPM (development).
 */

#ifndef SLV_MODELVIEW_H
#define SLV_MODELVIEW_H

struct modelview_options {
    const char *model;              /* a name (chars/<NAME>/<NAME>.CHR) or a path */
    const char *anim;               /* a name (chars/anims, then the model's folder), a path, or NULL */
    float frame;
    float yaw;                      /* degrees: 0 faces the camera */
    const char *shot;
};

/* Draws four views (front, side, back, a three quarter one) in a row. */
int modelview_shot(const struct modelview_options *opt);

#endif
