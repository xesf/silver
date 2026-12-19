/*
 * scriptview.h - a readable listing of a script (development).
 */

#ifndef SLV_SCRIPTVIEW_H
#define SLV_SCRIPTVIEW_H

/* Prints `name` (e.g. "levels/verdante/DOCKSIDE/DOCKSIDE.SCT") as C-like
 * code. 0 when it loads. */
int scriptview_list(const char *name);

#endif /* SLV_SCRIPTVIEW_H */
