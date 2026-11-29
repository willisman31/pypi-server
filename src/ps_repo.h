/*
 * ps_repo.h - the on-disk repository and its in-memory model.
 *
 * Layout under the data root:
 *
 *     incoming/                   uploads land here before they are arranged
 *     packages/<project>/<file>   stored distributions; <project> is the
 *                                 normalized project name
 *     packages/<project>/<file>.metadata   optional PEP 658 core metadata
 *     simple/                     generated index (see ps_index.h)
 *
 * The model is plain data so that the index renderer, the server and test
 * tools can build or inspect it without touching the file system.
 */
#ifndef PS_REPO_H
#define PS_REPO_H

#include "ps_base.h"
#include "ps_sha256.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PS_REPO_INCOMING_DIR "incoming"
#define PS_REPO_PACKAGES_DIR "packages"
#define PS_REPO_SIMPLE_DIR "simple"

/* PyPA "Project status markers" (PEP 792). */
typedef enum{
	PS_PROJECT_ACTIVE = 0,  /* default; uploads allowed, files offered */
	PS_PROJECT_ARCHIVED,    /* no new uploads, files still offered */
	PS_PROJECT_QUARANTINED, /* no new uploads, no files offered */
	PS_PROJECT_DEPRECATED   /* like active; installers may warn */
}PsProjectStatus;

typedef struct{
	char *filename;
	char *version;                  /* version part of the file name */
	ps_u64 size;
	ps_i64 upload_time;             /* seconds since the epoch; 0 if unknown */
	char sha256[PS_SHA256_HEX_SIZE];
	int has_core_metadata;          /* a "<filename>.metadata" file exists */
	char core_metadata_sha256[PS_SHA256_HEX_SIZE];
	char *requires_python;          /* NULL if unknown */
	int yanked;
	char *yanked_reason;            /* NULL if no reason was given */
}PsRepoFile;

typedef struct{
	char *name;                     /* normalized name, also the directory name */
	PsProjectStatus status;
	char *status_reason;            /* NULL if none */
	PsRepoFile *files;
	size_t file_count;
	size_t file_capacity;
}PsProject;

typedef struct{
	PsProject *projects;
	size_t project_count;
	size_t project_capacity;
}PsRepo;

extern void ps_repo_init(PsRepo *repo);
extern void ps_repo_free(PsRepo *repo);

/* Adds an empty project and returns it, or NULL if out of memory. The
 * pointer stays valid until the next ps_repo_add_project() call. */
extern PsProject *ps_repo_add_project(PsRepo *repo, const char *name);
/* Adds a file with every other field cleared; NULL if out of memory. The
 * pointer stays valid until the next ps_project_add_file() call. */
extern PsRepoFile *ps_project_add_file(PsProject *project, const char *filename, const char *version);
/* Finds a project by name, normalizing for the comparison. */
extern const PsProject *ps_repo_find_project(const PsRepo *repo, const char *name);

/* "active", "archived", "quarantined" or "deprecated". */
extern const char *ps_project_status_name(PsProjectStatus status);

/* Reads packages_dir into `repo`, hashing every distribution. Files and
 * directories that do not belong are skipped with a warning. */
extern PsStatus ps_repo_scan(PsRepo *repo, const char *packages_dir);

/* Moves one distribution file into packages_dir/<project>/, creating the
 * directory if needed. Never replaces an existing file (PS_ERR_EXISTS);
 * PyPI likewise refuses to accept the same file name twice. If `project` is
 * not NULL it receives the normalized project name. */
extern PsStatus ps_repo_arrange(const char *packages_dir, const char *source_path, char *project, size_t project_size);

#ifdef __cplusplus
}
#endif

#endif
