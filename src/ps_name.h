/*
 * ps_name.h - Python project names (PyPA "Name normalization" spec, PEP 503).
 *
 * A valid name matches, case-insensitively:
 *     ^([A-Z0-9]|[A-Z0-9][A-Z0-9._-]*[A-Z0-9])$
 * and normalizes as  re.sub(r"[-_.]+", "-", name).lower()
 */
#ifndef PS_NAME_H
#define PS_NAME_H

#include "ps_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/* TRUE if `name` is a valid project name. */
extern int ps_name_is_valid(const char *name);
/* TRUE if `name` is valid and already in normalized form. */
extern int ps_name_is_normalized(const char *name);
/* Writes the normalized name: runs of "-_." become "-", then lowercased. */
extern PsStatus ps_name_normalize(const char *name, char *out, size_t out_size);
/* Writes the form used in wheel and sdist file names: runs of "-_."
 * become "_", then lowercased. */
extern PsStatus ps_name_escape_filename(const char *name, char *out, size_t out_size);
/* TRUE if both names normalize to the same string (no allocation). */
extern int ps_name_equal(const char *a, const char *b);

#ifdef __cplusplus
}
#endif

#endif
