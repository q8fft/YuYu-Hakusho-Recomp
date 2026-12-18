/* files.h - the files of the packs: names of any length (UTF-8), also beyond the 260 letters Windows stops at unless asked
 * otherwise, and what memory there is for what they hold. Holds no game data. */
#ifndef YYH_FILES_H
#define YYH_FILES_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

char *file_path(const char *dir, const char *name);               /* "dir/name"; the caller frees it. NULL: no memory */
FILE *file_open(const char *path, const char *mode);
int file_there(const char *path);                                 /* 1: a file of that name is there (it may still not be readable) */
char *file_read(const char *path, size_t *n);                     /* all of it, a 0 after it; the caller frees it. NULL: not there, or no memory */
/* the names in a folder in the order the system gives them, without those that begin with a dot; -1: no such folder */
int files_in(const char *dir, void (*one)(void *to, const char *name), void *to);
uint64_t memory_there(void);                                      /* bytes of real memory nobody uses now */
#endif
