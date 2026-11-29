/*
 * ps_dist.h - distribution file names (wheels and source distributions).
 *
 * Wheel:  {name}-{version}(-{build tag})?-{python tag}-{abi tag}-{platform tag}.whl
 *         (PyPA "Binary distribution format", PEP 427)
 * Sdist:  {name}-{version}.tar.gz
 *         (PyPA "Source distribution format", PEP 625)
 *
 * Legacy .zip sdists are recognised so that old repositories can be indexed,
 * but they are flagged as non-canonical.
 */
#ifndef PS_DIST_H
#define PS_DIST_H

#include "ps_base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum{
	PS_DIST_UNKNOWN = 0,
	PS_DIST_WHEEL,      /* .whl */
	PS_DIST_SDIST,      /* .tar.gz */
	PS_DIST_SDIST_ZIP   /* .zip, legacy sdist */
}PsDistKind;

#define PS_DIST_FIELD_MAX PS_FILENAME_MAX

/* The parsed parts of a distribution file name. Fixed-size fields: every
 * part is shorter than the file name, which is shorter than PS_FILENAME_MAX. */
typedef struct{
	PsDistKind kind;
	/* TRUE if the name part is written the way current specs require of
	 * producers (escaped and lowercased). Consumers must still accept
	 * non-canonical names. Version canonicality is not checked yet. */
	int canonical;
	char name[PS_DIST_FIELD_MAX];         /* name part as written */
	char project[PS_DIST_FIELD_MAX];      /* normalized project name */
	char version[PS_DIST_FIELD_MAX];      /* version part as written */
	char build_tag[PS_DIST_FIELD_MAX];    /* wheels only; "" if absent */
	char python_tag[PS_DIST_FIELD_MAX];   /* wheels only */
	char abi_tag[PS_DIST_FIELD_MAX];      /* wheels only */
	char platform_tag[PS_DIST_FIELD_MAX]; /* wheels only */
}PsDistFile;

/* TRUE if `filename` is safe to use as a single path component on disk and
 * in URLs: 1-255 bytes of [A-Za-z0-9._+!-], not starting with '.' or '-'.
 * Every distribution file name allowed by the specs passes. */
extern int ps_dist_is_safe_filename(const char *filename);

/* Parses a distribution file name (no directory part).
 *   PS_ERR_UNSUPPORTED  not a .whl, .tar.gz or .zip file
 *   PS_ERR_INVALID      the extension is known but the name is malformed
 * On failure `dist` is cleared. */
extern PsStatus ps_dist_parse_filename(const char *filename, PsDistFile *dist);

/* The upload API "filetype" value: "bdist_wheel" or "sdist". */
extern const char *ps_dist_kind_name(PsDistKind kind);

#ifdef __cplusplus
}
#endif

#endif
