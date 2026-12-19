/*
 * posix.c - files and folders for the POSIX hosts (macOS, Linux, iOS,
 * Android): the data folder, case insensitive names, the save folder.
 */

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "platform.h"
#include "platforms/backend.h"

static char s_data_dir[1024];
static char s_save_dir[1024];

/* `name` (one path component) in `dir`, ignoring case. Writes the full
 * path and returns 1. */
static int find_in_dir(const char *dir, const char *name, char *out, size_t size)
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

/* `path` (components separated by '/' or '\\', as the original's own paths
 * are) under `dir`, one component at a time, ignoring case. */
static int find_path(const char *dir, const char *path, char *out, size_t size)
{
    char here[1024];
    char part[256];

    snprintf(here, sizeof(here), "%s", dir);
    while (*path != 0) {
        size_t length = strcspn(path, "/\\");

        if (length == 0) {
            path++;
            continue;
        }
        if (length >= sizeof(part)) {
            return 0;
        }
        memcpy(part, path, length);
        part[length] = 0;
        if (!find_in_dir(here, part, out, size)) {
            return 0;
        }
        snprintf(here, sizeof(here), "%s", out);
        path += length;
    }
    snprintf(out, size, "%s", here);
    return 1;
}

/* A folder holds the game when it has the level list and the sprites: the
 * CD's SILVER folder, or the Steam release's silver/ resources. */
static int is_data_dir(const char *dir)
{
    char path[1024];

    return find_path(dir, "levels/levels.sct", path, sizeof(path))
           && find_path(dir, "sprites/sprites.sct", path, sizeof(path));
}

/* `dir` itself, or its silver/ folder (a copy of the CD's SILVER folder, or
 * the Steam app's resources), when it holds the game. */
static int try_data_dir(const char *dir)
{
    char sub[1024];

    if (is_data_dir(dir)) {
        snprintf(s_data_dir, sizeof(s_data_dir), "%s", dir);
        return 1;
    }
    if (find_path(dir, "silver", sub, sizeof(sub)) && is_data_dir(sub)) {
        snprintf(s_data_dir, sizeof(s_data_dir), "%s", sub);
        return 1;
    }
    return 0;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp(a, b);
}

/* The folders inside `dir`, by name, so that data/Classic and
 * data/Steam (several releases side by side) are tried in a set order. */
static int try_data_subfolders(const char *dir)
{
    char names[32][256];
    int count = 0, i;
    DIR *d = opendir(dir);
    struct dirent *entry;

    if (d == NULL) {
        return 0;
    }
    while ((entry = readdir(d)) != NULL && count < 32) {
        if (entry->d_name[0] != '.') {
            snprintf(names[count++], sizeof(names[0]), "%s", entry->d_name);
        }
    }
    closedir(d);
    qsort(names, (size_t)count, sizeof(names[0]), compare_names);
    for (i = 0; i < count; i++) {
        char path[1300];
        struct stat st;

        snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode) && try_data_dir(path)) {
            return 1;
        }
    }
    return 0;
}

const char *platform_data_dir(void)
{
    char candidates[8][1024];
    const char *env;
    int count, i;

    if (s_data_dir[0] != 0) {
        return s_data_dir;
    }
    env = getenv("SILVER_DATA_DIR");
    if (env != NULL && env[0] != 0) {
        snprintf(s_data_dir, sizeof(s_data_dir), "%s", env);
        return s_data_dir;
    }
    count = backend_data_dir_candidates(candidates, 6);
    snprintf(candidates[count++], sizeof(candidates[0]), "data");
    snprintf(candidates[count++], sizeof(candidates[0]), ".");
    for (i = 0; i < count; i++) {
        if (try_data_dir(candidates[i])) {
            return s_data_dir;
        }
    }
    /* Last, one folder down in data/: data/Classic, data/Steam/silver. */
    if (try_data_subfolders("data")) {
        return s_data_dir;
    }
    /* Then a store's install. */
    count = backend_store_data_dirs(candidates, 8);
    for (i = 0; i < count; i++) {
        if (try_data_dir(candidates[i])) {
            return s_data_dir;
        }
    }
    snprintf(s_data_dir, sizeof(s_data_dir), "data");
    return s_data_dir;
}

void platform_set_data_dir(const char *dir)
{
    snprintf(s_data_dir, sizeof(s_data_dir), "%s", dir);
}

int platform_find_data_file(const char *name, char *out, size_t out_size)
{
    return find_path(platform_data_dir(), name, out, out_size);
}

int platform_list_data_dir(const char *name, platform_dir_fn fn, void *user)
{
    char dir[1024];
    DIR *d;
    struct dirent *entry;

    if (!find_path(platform_data_dir(), name, dir, sizeof(dir)) || (d = opendir(dir)) == NULL) {
        return 0;
    }
    while ((entry = readdir(d)) != NULL) {
        char path[2048];
        struct stat st;

        if (entry->d_name[0] == '.') {
            continue; /* ".", "..", and the Finder's .DS_Store */
        }
        snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);
        fn(entry->d_name, stat(path, &st) == 0 && S_ISDIR(st.st_mode), user);
    }
    closedir(d);
    return 1;
}

const char *platform_save_dir(void)
{
    char base[1024];

    if (s_save_dir[0] != 0) {
        return s_save_dir;
    }
    if (getenv("SILVER_SAVE_DIR") != NULL && getenv("SILVER_SAVE_DIR")[0] != 0) {
        snprintf(s_save_dir, sizeof(s_save_dir), "%s", getenv("SILVER_SAVE_DIR"));
    } else {
        backend_user_data_dir(base, sizeof(base));
        snprintf(s_save_dir, sizeof(s_save_dir), "%s/Silver", base);
    }
    if (mkdir(s_save_dir, 0755) != 0 && errno != EEXIST) {
        slv_log("cannot create %s\n", s_save_dir);
    }
    return s_save_dir;
}
