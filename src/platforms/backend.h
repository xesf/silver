/*
 * backend.h - what the shared platform code (files.c) needs from each host
 * backend. The engine itself only sees platform.h.
 */

#ifndef SLV_BACKEND_H
#define SLV_BACKEND_H

#include <stddef.h>

#include "platform.h"

/* Folders to look for the game data in, after SILVER_DATA_DIR, in
 * order. Writes up to `max` paths of `size` bytes each; returns how many.
 * (The program's folder, the app bundle's resources, ...) */
int backend_data_dir_candidates(char paths[][1024], int max);

/* Where a store installs the game (Steam, GOG), tried after every other
 * folder: a copy in data/ wins. Same contract as above. */
int backend_store_data_dirs(char paths[][1024], int max);

/* The folder under which saves and settings go, without the game's own
 * folder name: ~/Library/Application Support on macOS. */
void backend_user_data_dir(char *out, size_t size);

/* The system's folders: posix.c, windows_files.c, dos.c. */

/* `name` (one part of a path) in `dir`, ignoring case: the full path to
 * `out`, 1 when it is there. */
int backend_find_in_dir(const char *dir, const char *name, char *out, size_t size);

/* Makes a folder; 1 when it is there afterwards. */
int backend_make_dir(const char *path);

/* As platform_list_data_dir, of a folder by its full path. */
int backend_list_dir(const char *dir, platform_dir_fn fn, void *user);

#endif /* SLV_BACKEND_H */
