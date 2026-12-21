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

/* The languages beside the data folder (platform.h): [0] the data
 * folder's own, then the Steam release's languages/<folder>/silver. */
static struct language {
    char folder[64];            /* "" for the data folder's own */
    char name[PLATFORM_LANGUAGE_NAME_MAX];
    char dir[1024];             /* the folder its files replace from; "" for [0] */
} s_languages[PLATFORM_LANGUAGES_MAX];
static int s_language_count;    /* 0: not looked for yet */
static int s_language;          /* the one in use */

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
 * data/Steam (several releases side by side) are tried in a set order:
 * first those with languages/ (the Steam release, which has them all,
 * ours), then the others. */
static int try_data_subfolders(const char *dir)
{
    int pass;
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
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < count; i++) {
            char path[1300], languages[1024];
            struct stat st;
            int has_languages;

            snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
            if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
                continue;
            }
            has_languages = find_path(path, "languages", languages, sizeof(languages));
            if (has_languages == (pass == 0) && try_data_dir(path)) {
                return 1;
            }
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
    s_language_count = 0;
    s_language = 0;
}

int platform_find_data_file(const char *name, char *out, size_t out_size)
{
    if (s_language > 0 && find_path(s_languages[s_language].dir, name, out, out_size)) {
        return 1;
    }
    return find_path(platform_data_dir(), name, out, out_size);
}

/* The first line of `dir`'s language file ("English", "French"), else
 * `fallback`. */
static void read_language_name(const char *dir, const char *fallback, char *out, size_t size)
{
    char path[1024];
    FILE *f;

    snprintf(out, size, "%s", fallback);
    if (!find_path(dir, "language", path, sizeof(path)) || (f = fopen(path, "rb")) == NULL) {
        return;
    }
    if (fgets(out, (int)size, f) == NULL) {
        snprintf(out, size, "%s", fallback);
    }
    fclose(f);
    out[strcspn(out, "\r\n")] = 0;
    if (out[0] == 0) {
        snprintf(out, size, "%s", fallback);
    }
}

static int compare_languages(const void *a, const void *b)
{
    return strcmp(((const struct language *)a)->folder, ((const struct language *)b)->folder);
}

/* The data folder's language, and each languages/<folder>/silver beside
 * the data folder (the Steam release keeps silver/ and languages/ side
 * by side). */
static void find_languages(void)
{
    char parent[1024], top[1100];
    char *slash;
    DIR *d;
    struct dirent *entry;

    if (s_language_count > 0) {
        return;
    }
    s_language_count = 1;
    s_languages[0].folder[0] = 0;
    s_languages[0].dir[0] = 0;
    read_language_name(platform_data_dir(), "English", s_languages[0].name, sizeof(s_languages[0].name));
    snprintf(parent, sizeof(parent), "%s", platform_data_dir());
    slash = strrchr(parent, '/');
    if (slash == NULL) {
        snprintf(parent, sizeof(parent), ".");
    } else {
        *slash = 0;
    }
    if (!find_path(parent, "languages", top, sizeof(top)) || (d = opendir(top)) == NULL) {
        return;
    }
    while ((entry = readdir(d)) != NULL && s_language_count < PLATFORM_LANGUAGES_MAX) {
        struct language *l = &s_languages[s_language_count];
        char path[1300];

        if (entry->d_name[0] == '.' || strlen(entry->d_name) >= sizeof(l->folder)) {
            continue;
        }
        snprintf(path, sizeof(path), "%s/%s", top, entry->d_name);
        if (!find_path(path, "silver", l->dir, sizeof(l->dir))) {
            continue;
        }
        snprintf(l->folder, sizeof(l->folder), "%s", entry->d_name);
        read_language_name(l->dir, entry->d_name, l->name, sizeof(l->name));
        s_language_count++;
    }
    closedir(d);
    qsort(s_languages + 1, (size_t)(s_language_count - 1), sizeof(s_languages[0]), compare_languages);
}

int platform_language_count(void)
{
    find_languages();
    return s_language_count;
}

const char *platform_language_name(int index)
{
    find_languages();
    return index >= 0 && index < s_language_count ? s_languages[index].name : "";
}

const char *platform_language_folder(int index)
{
    find_languages();
    return index >= 0 && index < s_language_count ? s_languages[index].folder : "";
}

int platform_language(void)
{
    return s_language;
}

int platform_set_language(const char *folder)
{
    int i;

    find_languages();
    for (i = 0; i < s_language_count; i++) {
        if (strcasecmp(s_languages[i].folder, folder) == 0) {
            s_language = i;
            return 1;
        }
    }
    return 0;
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
