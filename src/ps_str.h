/*
 * ps_str.h - growable byte buffers, string lists and ASCII helpers.
 *
 * Nothing here depends on the C locale: the ASCII helpers replace <ctype.h>,
 * whose results change with setlocale().
 */
#ifndef PS_STR_H
#define PS_STR_H

#include "ps_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A growable byte buffer that always keeps a '\0' after its contents.
 *
 * Errors are sticky: once an allocation fails, `failed` is set and every
 * later append does nothing. Callers build a whole document and check
 * ps_buf_status() once at the end instead of after every append. */
typedef struct{
	char *data;       /* NULL until the first append */
	size_t length;    /* bytes used, not counting the '\0' */
	size_t capacity;  /* bytes allocated */
	int failed;       /* TRUE after an allocation failure */
}PsBuf;

extern void ps_buf_init(PsBuf *buf);
extern void ps_buf_free(PsBuf *buf);
/* Empties the buffer and clears the failure flag; keeps the allocation. */
extern void ps_buf_clear(PsBuf *buf);
/* Makes room for `extra` more bytes. Returns TRUE on success. */
extern int ps_buf_reserve(PsBuf *buf, size_t extra);
extern void ps_buf_append(PsBuf *buf, const void *data, size_t length);
extern void ps_buf_append_str(PsBuf *buf, const char *text);
extern void ps_buf_append_char(PsBuf *buf, char c);
extern void ps_buf_append_u64(PsBuf *buf, ps_u64 value);
extern void ps_buf_append_i64(PsBuf *buf, ps_i64 value);
/* Decimal, left-padded with zeros to at least `width` digits. */
extern void ps_buf_append_u64_padded(PsBuf *buf, ps_u64 value, unsigned int width);
/* The contents as a C string; "" for an empty buffer. Never NULL. */
extern const char *ps_buf_str(const PsBuf *buf);
/* PS_ERR_NOMEM if any append failed, PS_OK otherwise. */
extern PsStatus ps_buf_status(const PsBuf *buf);

/* A list of heap-allocated strings that the list owns. */
typedef struct{
	char **items;
	size_t count;
	size_t capacity;
}PsStrList;

extern void ps_strlist_init(PsStrList *list);
extern void ps_strlist_free(PsStrList *list);
/* Appends a copy of `text`. */
extern PsStatus ps_strlist_push(PsStrList *list, const char *text);
/* Sorts by byte value (strcmp order), which is locale independent. */
extern void ps_strlist_sort(PsStrList *list);

/* malloc'd copies; NULL if out of memory. */
extern char *ps_str_dup(const char *text);
extern char *ps_str_dup_n(const char *text, size_t length);

extern int ps_ascii_is_digit(char c);
extern int ps_ascii_is_alpha(char c);
extern int ps_ascii_is_alnum(char c);
extern int ps_ascii_is_hex(char c);
extern char ps_ascii_lower(char c);
/* ASCII case-insensitive comparison; TRUE if equal. */
extern int ps_str_equal_nocase(const char *a, const char *b);
extern int ps_str_has_prefix(const char *text, const char *prefix);
extern int ps_str_has_suffix(const char *text, const char *suffix);

/* Copies `text` into out[out_size]. Fails with PS_ERR_TOO_LONG instead of
 * truncating; `out` is then set to "". */
extern PsStatus ps_str_copy(char *out, size_t out_size, const char *text);

/* Writes "dir/name" into out[out_size], adding a '/' only when needed. */
extern PsStatus ps_path_join(char *out, size_t out_size, const char *dir, const char *name);
/* Pointer to the part of `path` after the last '/'. */
extern const char *ps_path_basename(const char *path);

#ifdef __cplusplus
}
#endif

#endif
