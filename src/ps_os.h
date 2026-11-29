/*
 * ps_os.h - operating system layer (files and directories).
 *
 * This is the only module besides the future network layer that may include
 * POSIX headers. Everything above it is written against this interface, so a
 * port to another system means rewriting ps_os.c and nothing else.
 */
#ifndef PS_OS_H
#define PS_OS_H

#include "ps_base.h"
#include "ps_str.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct{
	int is_dir;
	int is_file;       /* a regular file */
	ps_u64 size;
	ps_i64 mtime;      /* seconds since the Unix epoch */
}PsFileInfo;

/* Follows symbolic links. PS_ERR_NOT_FOUND if nothing is there. */
extern PsStatus ps_os_stat(const char *path, PsFileInfo *info);

/* Appends the names in a directory (not "." or "..") to `names`, sorted
 * by byte value. */
extern PsStatus ps_os_list_dir(const char *path, PsStrList *names);

/* Succeeds if the directory exists afterwards. */
extern PsStatus ps_os_mkdir(const char *path);
/* Like `mkdir -p`. */
extern PsStatus ps_os_mkdir_p(const char *path);

/* Moves a file to `to`, failing with PS_ERR_EXISTS rather than replacing an
 * existing file. Uses link()+unlink() so the check cannot race; copies when
 * the two paths are on different file systems. */
extern PsStatus ps_os_move_noreplace(const char *from, const char *to);

/* Replaces `path` atomically: writes a hidden temporary file in the same
 * directory, flushes it to disk, then renames it over `path`. Readers see
 * either the old or the new contents, never a partial file. */
extern PsStatus ps_os_write_atomic(const char *path, const void *data, size_t length);

/* Reads a whole file into `out`. PS_ERR_TOO_LONG if it exceeds max_size. */
extern PsStatus ps_os_read_file(const char *path, PsBuf *out, size_t max_size);

extern PsStatus ps_os_remove(const char *path);

/* Seconds since the Unix epoch. */
extern ps_i64 ps_os_time(void);

#ifdef __cplusplus
}
#endif

#endif
