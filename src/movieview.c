/*
 * movieview.c - checks and stills of the Smacker videos and the Steam
 * release's .smg (development).
 * `--movies` decodes every frame of every .smk in the data;
 * `--movie=NAME --frame=N --shot=x.ppm` writes one frame.
 */

#include <stdio.h>
#include <string.h>

#include "datafiles.h"
#include "movieview.h"
#include "smacker.h"
#include "util.h"

int movieview_list(void)
{
    struct datafiles list;
    int i, bad = 0, total;

    memset(&list, 0, sizeof(list));
    datafiles_find(&list, "intro", ".smk", 0);
    datafiles_find(&list, "levels", ".smk", 3);
    datafiles_find(&list, "intro", ".smg", 0);      /* the Steam release's */
    datafiles_find(&list, "levels", ".smg", 3);
    for (i = 0; i < list.count; i++) {
        struct smacker smk;
        int f, ok = 1;

        if (!smacker_open(&smk, list.name[i])) {
            printf("%-48s damaged\n", list.name[i]);
            bad++;
            continue;
        }
        for (f = 0; f < smk.frame_count && ok; f++) {
            ok = smacker_next(&smk);
        }
        if (ok) {
            printf("%-48s %4d x %-4d %4d frames %3d ms%s\n", list.name[i], smk.width, smk.height,
                   smk.frame_count, smk.frame_ms, smk.flags & 1 ? "  ring" : "");
        } else {
            printf("%-48s damaged at frame %d\n", list.name[i], f - 1);
            bad++;
        }
        smacker_close(&smk);
    }
    total = list.count;
    datafiles_free(&list);
    return total > 0 && bad == 0 ? 0 : 1;
}

int movieview_still(const char *name, int frame, const char *path)
{
    struct smacker smk;
    int f, ok;

    if (!smacker_open(&smk, name)) {
        slv_fatal("Cannot read %s", name);
    }
    for (f = 0; f <= frame; f++) {
        if (!smacker_next(&smk)) {
            slv_fatal("%s: frame %d is damaged", name, f);
        }
    }
    ok = slv_write_ppm(path, smk.pixels, smk.width, smk.height, smk.width, smk.palette);
    smacker_close(&smk);
    if (!ok) {
        slv_fatal("Cannot write %s", path);
    }
    return 0;
}
