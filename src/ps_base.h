/*
 * ps_base.h - project-wide types, limits and status codes.
 *
 * Every module in src/ includes this header first. It holds only types and
 * macros (no function bodies) and is safe to include from C++.
 * See docs/dependable-c.md for the coding rules this project follows.
 */
#ifndef PS_BASE_H
#define PS_BASE_H

#include <stddef.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PS_VERSION_STRING "0.1.0-dev"

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

/* Longest path built in a fixed buffer, including the terminating '\0'. */
#define PS_PATH_MAX 4096
/* Longest single file name, including the '\0' (NAME_MAX is 255 on Linux). */
#define PS_FILENAME_MAX 256

typedef unsigned char ps_u8;

/* Dependable C assumes int is at least 32 bits. Code that needs exactly 32
 * bits (hashing) masks with 0xFFFFFFFF, so a wider int is also fine. */
typedef unsigned int ps_u32;

/* C89 has no long long. On LP64 Unix systems long is 64 bits; elsewhere the
 * builder must name a 64-bit type explicitly. */
#if defined(PS_INT64) && defined(PS_UINT64)
typedef PS_INT64 ps_i64;
typedef PS_UINT64 ps_u64;
#elif (LONG_MAX >> 31) > 1
typedef long ps_i64;
typedef unsigned long ps_u64;
#else
#error "no 64-bit integer type: define PS_INT64 and PS_UINT64"
#endif

typedef enum{
	PS_OK = 0,
	PS_ERR_NOMEM,          /* an allocation failed */
	PS_ERR_INVALID,        /* malformed input */
	PS_ERR_TOO_LONG,       /* input does not fit a fixed limit */
	PS_ERR_NOT_FOUND,      /* file, directory or item does not exist */
	PS_ERR_EXISTS,         /* refusing to replace something that exists */
	PS_ERR_IO,             /* the operating system reported an error */
	PS_ERR_INCOMPLETE,     /* a streaming parser needs more input */
	PS_ERR_UNSUPPORTED,    /* well formed, but not something we handle */
	PS_ERR_UNIMPLEMENTED   /* scaffolding: this part is not written yet */
}PsStatus;

/* Short human-readable description of a status code. */
extern const char *ps_status_string(PsStatus status);

#ifdef __cplusplus
}
#endif

#endif
