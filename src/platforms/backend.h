/*
 * backend.h - what the shared platform code (posix.c) needs from each host
 * backend. The engine itself only sees platform.h.
 */

#ifndef SLV_BACKEND_H
#define SLV_BACKEND_H

#include <stddef.h>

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

#endif /* SLV_BACKEND_H */
