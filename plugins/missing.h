#pragma once
// What Windows does not have, or does in its own way. Paths are UTF-8 here, and files have no \r.
#include <dirent.h>
#include <io.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#pragma GCC visibility push(hidden)
void *rustcord_memmem(const void *at, size_t len, const void *bytes, size_t count);
// Memory that is written like a file. The functions that write to files take it too.
FILE *rustcord_memory(char **at, size_t *len);
int rustcord_puts(const char *text, FILE *file);
int rustcord_putc(int byte, FILE *file);
size_t rustcord_put(const void *at, size_t size, size_t count, FILE *file);
__attribute__((format(gnu_printf, 2, 3))) int rustcord_printf(FILE *file, const char *format, ...);
long rustcord_tell(FILE *file);
int rustcord_close(FILE *file);
FILE *rustcord_open_file(const char *path, const char *mode);
int rustcord_stat(const char *path, struct stat *info);
int rustcord_remove(const char *path);
int rustcord_rename(const char *from, const char *to); // Over the other file, as on Linux.
int rustcord_make_folder(const char *path);
int rustcord_exists(const char *path);
#pragma GCC visibility pop

#define memmem rustcord_memmem
#define open_memstream rustcord_memory
#define fputs rustcord_puts
#define fputc rustcord_putc
#define fwrite rustcord_put
#define fprintf rustcord_printf
#define ftell rustcord_tell
#define fclose rustcord_close
#define fopen rustcord_open_file
#define stat(path, info) rustcord_stat(path, info)
#define unlink rustcord_remove
#define rename rustcord_rename
#define mkdir(path, mode) rustcord_make_folder(path)
#define access(path, mode) rustcord_exists(path)
#define CLOCK_MONOTONIC_COARSE CLOCK_MONOTONIC
static inline struct tm *localtime_r(const time_t *time, struct tm *out) { return localtime_s(out, time) ? NULL : out; }
