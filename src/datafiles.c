/*
 * datafiles.c - finding files in the data folder by extension.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "datafiles.h"
#include "platform.h"

struct walk {
    struct datafiles *list;
    const char *ext;
    char prefix[DATAFILES_NAME_SIZE];
    int depth;
};

static void add_entry(const char *entry, int is_dir, void *user)
{
    struct walk *w = user;
    char path[DATAFILES_NAME_SIZE];
    size_t n = strlen(entry), e = strlen(w->ext);

    if (snprintf(path, sizeof(path), "%s/%s", w->prefix, entry) >= (int)sizeof(path)) {
        return;
    }
    if (is_dir) {
        if (w->depth > 0) {
            struct walk inner = *w;

            inner.depth = w->depth - 1;
            snprintf(inner.prefix, sizeof(inner.prefix), "%s", path);
            platform_list_data_dir(path, add_entry, &inner);
        }
        return;
    }
    if (n > e && strcasecmp(entry + n - e, w->ext) == 0) {
        struct datafiles *list = w->list;

        if (list->count == list->max) {
            list->max = list->max ? list->max * 2 : 256;
            list->name = realloc(list->name, (size_t)list->max * DATAFILES_NAME_SIZE);
            if (list->name == NULL) {
                slv_fatal("Out of memory");
            }
        }
        memcpy(list->name[list->count++], path, sizeof(path));
    }
}

static int compare_names(const void *a, const void *b)
{
    return strcasecmp(a, b);
}

void datafiles_find(struct datafiles *list, const char *top, const char *ext, int depth)
{
    struct walk w;

    memset(&w, 0, sizeof(w));
    w.list = list;
    w.ext = ext;
    w.depth = depth;
    snprintf(w.prefix, sizeof(w.prefix), "%s", top);
    platform_list_data_dir(top, add_entry, &w);
    if (list->count > 0) {
        qsort(list->name, (size_t)list->count, DATAFILES_NAME_SIZE, compare_names);
    }
}

void datafiles_free(struct datafiles *list)
{
    free(list->name);
    memset(list, 0, sizeof(*list));
}
