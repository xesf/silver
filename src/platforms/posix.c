/*
 * posix.c - the folders of the POSIX hosts (macOS, Linux, iOS, Android,
 * the Vita, the PSP, the web), under files.c.
 */

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "platform.h"
#include "platforms/backend.h"

#if defined(__psp__) || defined(__vita__)

/* A console reads a folder slowly, and the engine asks for many files
 * that are not there (a .wav before its .ogg): the names in the folders
 * last used are kept. Nothing changes them while the game runs. */
#define FOLDERS_KEPT 24

static struct folder {
    char path[512];
    char *names;                /* one after the other, each ends with 0 */
    size_t size;
    u32 used;
} s_folders[FOLDERS_KEPT];

static const struct folder *read_folder(const char *dir)
{
    static u32 clock;
    struct folder *f = &s_folders[0];
    struct dirent *entry;
    size_t room = 0;
    DIR *d;
    int i;

    if (strlen(dir) >= sizeof(f->path)) {
        return NULL;
    }
    for (i = 0; i < FOLDERS_KEPT; i++) {
        if (s_folders[i].names != NULL && strcmp(s_folders[i].path, dir) == 0) {
            s_folders[i].used = ++clock;
            return &s_folders[i];
        }
        if (s_folders[i].used < f->used) {
            f = &s_folders[i];
        }
    }
    d = opendir(dir);
    if (d == NULL) {
        return NULL;
    }
    free(f->names);
    memset(f, 0, sizeof(*f));
    while ((entry = readdir(d)) != NULL) {
        size_t n = strlen(entry->d_name) + 1;

        if (f->size + n > room) {
            char *more = realloc(f->names, room = room * 2 + n + 1024);

            if (more == NULL) {
                break;
            }
            f->names = more;
        }
        memcpy(f->names + f->size, entry->d_name, n);
        f->size += n;
    }
    closedir(d);
    if (f->names == NULL) {
        return NULL;
    }
    strcpy(f->path, dir);
    f->used = ++clock;
    return f;
}

int backend_find_in_dir(const char *dir, const char *name, char *out, size_t size)
{
    const struct folder *f = read_folder(dir);
    size_t at;

    if (f == NULL) {
        /* A device's root ("ms0:") may not list. */
        snprintf(out, size, "%s/%s", dir, name);
        return access(out, F_OK) == 0;
    }
    for (at = 0; at < f->size; at += strlen(f->names + at) + 1) {
        if (strcasecmp(f->names + at, name) == 0) {
            snprintf(out, size, "%s/%s", dir, f->names + at);
            return 1;
        }
    }
    return 0;
}

#else

int backend_find_in_dir(const char *dir, const char *name, char *out, size_t size)
{
    DIR *d;
    struct dirent *entry;
    int found = 0;

    snprintf(out, size, "%s/%s", dir, name);
    if (access(out, F_OK) == 0) {
        return 1;
    }
    d = opendir(dir);
    if (d == NULL) {
        return 0;
    }
    while ((entry = readdir(d)) != NULL) {
        if (strcasecmp(entry->d_name, name) == 0) {
            snprintf(out, size, "%s/%s", dir, entry->d_name);
            found = 1;
            break;
        }
    }
    closedir(d);
    return found;
}

#endif

int backend_make_dir(const char *path)
{
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

int backend_list_dir(const char *dir, platform_dir_fn fn, void *user)
{
    DIR *d = opendir(dir);
    struct dirent *entry;

    if (d == NULL) {
        return 0;
    }
    while ((entry = readdir(d)) != NULL) {
        char path[2048];
        struct stat st;

        if (entry->d_name[0] == '.') {
            continue;                   /* ".", "..", and the Finder's .DS_Store */
        }
        snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);
        fn(entry->d_name, stat(path, &st) == 0 && S_ISDIR(st.st_mode), user);
    }
    closedir(d);
    return 1;
}
