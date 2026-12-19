/*
 * datafiles.h - finding files in the data folder by extension
 * (development checks).
 */

#ifndef SLV_DATAFILES_H
#define SLV_DATAFILES_H

#define DATAFILES_NAME_SIZE 128

struct datafiles {
    int count;
    int max;
    char (*name)[DATAFILES_NAME_SIZE];
};

/* Every file under `top` (e.g. "levels"), up to `depth` folders down,
 * whose name ends with `ext` (any case), sorted. Free with
 * datafiles_free. */
void datafiles_find(struct datafiles *list, const char *top, const char *ext, int depth);

void datafiles_free(struct datafiles *list);

#endif /* SLV_DATAFILES_H */
