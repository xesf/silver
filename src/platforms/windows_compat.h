/*
 * windows_compat.h - the C library's calls that take a path or an
 * environment variable, in UTF-8 on Windows. Not in the original.
 *
 * The engine keeps every path in UTF-8 and calls fopen, remove, mkdir,
 * getenv and setenv as on the other hosts. The C library on Windows reads
 * those in the system's code page, which cannot hold every name. The
 * Makefile includes this header before every file of the Windows build,
 * so that they reach windows_files.c, which calls the wide versions.
 * Files are opened as binary, as on the other hosts.
 */

#ifndef SLV_WINDOWS_COMPAT_H
#define SLV_WINDOWS_COMPAT_H

#include <direct.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

FILE *windows_fopen(const char *path, const char *mode);
int windows_remove(const char *path);
int windows_mkdir(const char *path);
char *windows_getenv(const char *name);
int windows_setenv(const char *name, const char *value, int overwrite);
int windows_setvbuf(FILE *f, char *buffer, int mode, size_t size);

#define fopen(path, mode) windows_fopen(path, mode)
#define remove(path) windows_remove(path)
#define mkdir(path, mode) windows_mkdir(path)
#define getenv(name) windows_getenv(name)
#define setenv(name, value, overwrite) windows_setenv(name, value, overwrite)
#define setvbuf(f, buffer, mode, size) windows_setvbuf(f, buffer, mode, size)

/* UTF-8 and UTF-16. Both write a string of at most `max` units with its
 * 0, empty when it does not fit; return 1 when it does. */
int windows_wide(const char *text, wchar_t *out, int max);
int windows_utf8(const wchar_t *text, char *out, int max);

#endif /* SLV_WINDOWS_COMPAT_H */
