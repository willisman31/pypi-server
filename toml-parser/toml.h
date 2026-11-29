/*
 * toml.h - a TOML v1.1.0 parser in Dependable C (C89 subset).
 *
 * Standalone: this library depends only on the C standard library and on
 * nothing in ../src, so it can be copied into other projects.
 *
 * Usage:
 *
 *     TomlError error;
 *     TomlValue *root;
 *     toml_int64 port;
 *
 *     root = toml_parse(text, length, &error);
 *     if(root == NULL)
 *         ... report error.line, error.column, error.message ...
 *     if(toml_get_integer(toml_table_get(toml_table_get(root, "server"), "port"), &port))
 *         ...
 *     toml_free(root);
 *
 * Every accessor accepts NULL and values of the wrong type, returning
 * NULL / 0 / FALSE, so lookups can be chained without checks in between.
 *
 * Specification: https://toml.io/en/v1.1.0
 */
#ifndef TOML_H
#define TOML_H

#include <stddef.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TOML_SPEC_VERSION "1.1.0"

/* Hard limit on nested arrays and tables. The parser recurses, and Dependable
 * C only accepts recursion with a tested upper bound. */
#define TOML_MAX_DEPTH 64

/* TOML integers are 64-bit. C89 has no long long, so use long where it is 64
 * bits (LP64 Unix) or let the builder name a type. */
#if defined(TOML_INT64)
typedef TOML_INT64 toml_int64;
#elif (LONG_MAX >> 31) > 1
typedef long toml_int64;
#else
#error "no 64-bit integer type: define TOML_INT64"
#endif

typedef enum{
	TOML_TYPE_NONE = 0,          /* returned for NULL */
	TOML_TYPE_TABLE,
	TOML_TYPE_ARRAY,
	TOML_TYPE_STRING,
	TOML_TYPE_INTEGER,
	TOML_TYPE_FLOAT,
	TOML_TYPE_BOOLEAN,
	TOML_TYPE_OFFSET_DATETIME,   /* 1979-05-27T07:32:00-08:00 */
	TOML_TYPE_LOCAL_DATETIME,    /* 1979-05-27T07:32:00 */
	TOML_TYPE_LOCAL_DATE,        /* 1979-05-27 */
	TOML_TYPE_LOCAL_TIME         /* 07:32:00 */
}TomlType;

typedef enum{
	TOML_OK = 0,
	TOML_ERROR_NOMEM,
	TOML_ERROR_SYNTAX,         /* not valid TOML */
	TOML_ERROR_ENCODING,       /* invalid UTF-8 or a forbidden code point */
	TOML_ERROR_DUPLICATE,      /* a key or table is defined twice */
	TOML_ERROR_RANGE,          /* integer overflow, impossible date, ... */
	TOML_ERROR_DEPTH,          /* nesting deeper than TOML_MAX_DEPTH */
	TOML_ERROR_UNIMPLEMENTED   /* scaffolding: the parser is not written yet */
}TomlStatus;

#define TOML_ERROR_MESSAGE_SIZE 128

typedef struct{
	TomlStatus status;
	unsigned long line;        /* 1-based; 0 when not tied to a position */
	unsigned long column;      /* 1-based, counted in bytes */
	char message[TOML_ERROR_MESSAGE_SIZE];
}TomlError;

/* Fields not used by a value's type are 0. */
typedef struct{
	int year;
	int month;
	int day;
	int hour;
	int minute;
	int second;                /* 0 when the document omits seconds (1.1.0) */
	long nanosecond;           /* fraction, truncated to nanoseconds */
	int offset_minutes;        /* offset date-times only; "Z" is 0 */
}TomlDateTime;

/* Opaque: the layout belongs to toml.c. */
typedef struct TomlValue TomlValue;

/* Parses a whole document. Returns the root table, or NULL with `error`
 * filled in. `text` need not be '\0'-terminated. A leading UTF-8 byte order
 * mark is accepted and ignored. */
extern TomlValue *toml_parse(const char *text, size_t length, TomlError *error);
/* Frees a tree returned by toml_parse(). NULL is ignored. */
extern void toml_free(TomlValue *root);

extern const char *toml_status_string(TomlStatus status);
extern TomlType toml_type(const TomlValue *value);
/* "table", "array", "string", "integer", "float", "boolean", "datetime",
 * "datetime-local", "date-local", "time-local" (the toml-test names). */
extern const char *toml_type_name(TomlType type);

/* Tables keep keys in document order. Keys may contain '\0' (written as
 * "\u0000"), so the key length is available separately. */
extern size_t toml_table_count(const TomlValue *table);
extern const char *toml_table_key(const TomlValue *table, size_t index, size_t *length);
extern const TomlValue *toml_table_value(const TomlValue *table, size_t index);
/* Looks up a key that contains no '\0'. */
extern const TomlValue *toml_table_get(const TomlValue *table, const char *key);

extern size_t toml_array_count(const TomlValue *array);
extern const TomlValue *toml_array_get(const TomlValue *array, size_t index);

/* Each returns 1 and stores the value if `value` has the right type,
 * otherwise returns 0 and leaves the output alone. Strings are UTF-8,
 * '\0'-terminated, and may also contain '\0'; `length` may be NULL. */
extern int toml_get_string(const TomlValue *value, const char **text, size_t *length);
extern int toml_get_integer(const TomlValue *value, toml_int64 *out);
extern int toml_get_float(const TomlValue *value, double *out);
extern int toml_get_boolean(const TomlValue *value, int *out);
/* Accepts all four date/time types; check toml_type() to tell them apart. */
extern int toml_get_datetime(const TomlValue *value, TomlDateTime *out);

#ifdef __cplusplus
}
#endif

#endif
