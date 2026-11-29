/*
 * ps_repo.c - the on-disk repository and its in-memory model.
 */
#include <stdlib.h>
#include <string.h>

#include "ps_repo.h"
#include "ps_dist.h"
#include "ps_log.h"
#include "ps_name.h"
#include "ps_os.h"
#include "ps_str.h"

#define PS_REPO_MIN_CAPACITY 16
#define PS_REPO_METADATA_SUFFIX ".metadata"

void ps_repo_init(PsRepo *repo)
{
	repo->projects = NULL;
	repo->project_count = 0;
	repo->project_capacity = 0;
}

static void ps_repo_file_init(PsRepoFile *file)
{
	file->filename = NULL;
	file->version = NULL;
	file->size = 0;
	file->upload_time = 0;
	file->sha256[0] = '\0';
	file->has_core_metadata = FALSE;
	file->core_metadata_sha256[0] = '\0';
	file->requires_python = NULL;
	file->yanked = FALSE;
	file->yanked_reason = NULL;
}

static void ps_repo_file_free(PsRepoFile *file)
{
	free(file->filename);
	free(file->version);
	free(file->requires_python);
	free(file->yanked_reason);
	ps_repo_file_init(file);
}

static void ps_repo_project_free(PsProject *project)
{
	size_t i;

	for(i = 0; i < project->file_count; i++)
		ps_repo_file_free(&project->files[i]);
	free(project->files);
	free(project->name);
	free(project->status_reason);
}

void ps_repo_free(PsRepo *repo)
{
	size_t i;

	for(i = 0; i < repo->project_count; i++)
		ps_repo_project_free(&repo->projects[i]);
	free(repo->projects);
	ps_repo_init(repo);
}

/* Grows an array of `element_size` items so it can hold one more. */
static int ps_repo_grow(void **items, size_t *capacity, size_t count, size_t element_size)
{
	size_t new_capacity;
	void *grown;

	if(count < *capacity)
		return TRUE;
	new_capacity = *capacity == 0 ? PS_REPO_MIN_CAPACITY : *capacity * 2;
	if(new_capacity < *capacity || new_capacity > ((size_t)-1) / element_size)
		return FALSE;
	grown = realloc(*items, new_capacity * element_size);
	if(grown == NULL)
		return FALSE;
	*items = grown;
	*capacity = new_capacity;
	return TRUE;
}

PsProject *ps_repo_add_project(PsRepo *repo, const char *name)
{
	PsProject *project;
	void *items;
	char *copy;

	copy = ps_str_dup(name);
	if(copy == NULL)
		return NULL;
	items = repo->projects;
	if(!ps_repo_grow(&items, &repo->project_capacity, repo->project_count, sizeof(PsProject)))
	{
		free(copy);
		return NULL;
	}
	repo->projects = (PsProject *)items;
	project = &repo->projects[repo->project_count++];
	project->name = copy;
	project->status = PS_PROJECT_ACTIVE;
	project->status_reason = NULL;
	project->files = NULL;
	project->file_count = 0;
	project->file_capacity = 0;
	return project;
}

PsRepoFile *ps_project_add_file(PsProject *project, const char *filename, const char *version)
{
	char *filename_copy, *version_copy;
	PsRepoFile *file;
	void *items;

	filename_copy = ps_str_dup(filename);
	version_copy = ps_str_dup(version);
	items = project->files;
	if(filename_copy == NULL || version_copy == NULL ||
		!ps_repo_grow(&items, &project->file_capacity, project->file_count, sizeof(PsRepoFile)))
	{
		free(filename_copy);
		free(version_copy);
		return NULL;
	}
	project->files = (PsRepoFile *)items;
	file = &project->files[project->file_count++];
	ps_repo_file_init(file);
	file->filename = filename_copy;
	file->version = version_copy;
	return file;
}

const PsProject *ps_repo_find_project(const PsRepo *repo, const char *name)
{
	size_t i;

	for(i = 0; i < repo->project_count; i++)
		if(ps_name_equal(repo->projects[i].name, name))
			return &repo->projects[i];
	return NULL;
}

const char *ps_project_status_name(PsProjectStatus status)
{
	switch(status)
	{
		case PS_PROJECT_ACTIVE :
			return "active";
		case PS_PROJECT_ARCHIVED :
			return "archived";
		case PS_PROJECT_QUARANTINED :
			return "quarantined";
		case PS_PROJECT_DEPRECATED :
			return "deprecated";
	}
	return "active";
}

/* Files next to distributions that are not distributions themselves. */
static int ps_repo_is_sidecar(const char *name)
{
	return ps_str_has_suffix(name, PS_REPO_METADATA_SUFFIX) ||
		ps_str_has_suffix(name, ".asc") ||
		ps_str_has_suffix(name, ".provenance") ||
		strcmp(name, "project.toml") == 0; /* reserved for per-project settings */
}

static void ps_repo_scan_metadata(PsRepoFile *file, const char *path)
{
	char sidecar[PS_PATH_MAX];
	size_t length, suffix_length;
	PsFileInfo info;

	length = strlen(path);
	suffix_length = strlen(PS_REPO_METADATA_SUFFIX);
	if(length + suffix_length >= PS_PATH_MAX)
		return;
	memcpy(sidecar, path, length);
	memcpy(sidecar + length, PS_REPO_METADATA_SUFFIX, suffix_length + 1);
	if(ps_os_stat(sidecar, &info) != PS_OK || !info.is_file)
		return;
	if(ps_sha256_file(sidecar, file->core_metadata_sha256, NULL) == PS_OK)
		file->has_core_metadata = TRUE;
	else
		ps_log(PS_LOG_WARNING, "%s: cannot read, ignored", sidecar);
}

static PsStatus ps_repo_scan_project(PsProject *project, const char *project_dir)
{
	char path[PS_PATH_MAX];
	char sha256[PS_SHA256_HEX_SIZE];
	PsDistFile dist;
	PsFileInfo info;
	PsStrList names;
	PsRepoFile *file;
	PsStatus status;
	const char *name;
	ps_u64 size;
	size_t i;

	ps_strlist_init(&names);
	status = ps_os_list_dir(project_dir, &names);
	for(i = 0; i < names.count && status == PS_OK; i++)
	{
		name = names.items[i];
		if(name[0] == '.' || ps_repo_is_sidecar(name))
			continue;
		if(ps_dist_parse_filename(name, &dist) != PS_OK)
		{
			ps_log(PS_LOG_WARNING, "%s/%s: not a distribution file name, skipped", project_dir, name);
			continue;
		}
		if(strcmp(dist.project, project->name) != 0)
		{
			ps_log(PS_LOG_WARNING, "%s/%s: belongs to project '%s', skipped", project_dir, name, dist.project);
			continue;
		}
		if(ps_path_join(path, PS_PATH_MAX, project_dir, name) != PS_OK)
		{
			ps_log(PS_LOG_WARNING, "%s/%s: path too long, skipped", project_dir, name);
			continue;
		}
		if(ps_os_stat(path, &info) != PS_OK || !info.is_file)
		{
			ps_log(PS_LOG_WARNING, "%s: not a regular file, skipped", path);
			continue;
		}
		if(ps_sha256_file(path, sha256, &size) != PS_OK)
		{
			ps_log(PS_LOG_WARNING, "%s: cannot read, skipped", path);
			continue;
		}
		file = ps_project_add_file(project, name, dist.version);
		if(file == NULL)
		{
			status = PS_ERR_NOMEM;
			break;
		}
		memcpy(file->sha256, sha256, PS_SHA256_HEX_SIZE);
		file->size = size;
		file->upload_time = info.mtime;
		ps_repo_scan_metadata(file, path);
	}
	ps_strlist_free(&names);
	return status;
}

PsStatus ps_repo_scan(PsRepo *repo, const char *packages_dir)
{
	char path[PS_PATH_MAX];
	PsProject *project;
	PsFileInfo info;
	PsStrList names;
	PsStatus status;
	const char *name;
	size_t i;

	ps_strlist_init(&names);
	status = ps_os_list_dir(packages_dir, &names);
	for(i = 0; i < names.count && status == PS_OK; i++)
	{
		name = names.items[i];
		if(name[0] == '.')
			continue;
		if(ps_path_join(path, PS_PATH_MAX, packages_dir, name) != PS_OK)
		{
			ps_log(PS_LOG_WARNING, "%s/%s: path too long, skipped", packages_dir, name);
			continue;
		}
		if(ps_os_stat(path, &info) != PS_OK || !info.is_dir)
		{
			ps_log(PS_LOG_WARNING, "%s: not a project directory, skipped", path);
			continue;
		}
		if(!ps_name_is_normalized(name))
		{
			ps_log(PS_LOG_WARNING, "%s: directory name is not a normalized project name, skipped", path);
			continue;
		}
		project = ps_repo_add_project(repo, name);
		if(project == NULL)
		{
			status = PS_ERR_NOMEM;
			break;
		}
		status = ps_repo_scan_project(project, path);
	}
	ps_strlist_free(&names);
	return status;
}

PsStatus ps_repo_arrange(const char *packages_dir, const char *source_path, char *project, size_t project_size)
{
	char dir[PS_PATH_MAX];
	char destination[PS_PATH_MAX];
	const char *filename;
	PsDistFile dist;
	PsFileInfo info;
	PsStatus status;

	if(project != NULL && project_size > 0)
		project[0] = '\0';
	filename = ps_path_basename(source_path);
	status = ps_dist_parse_filename(filename, &dist);
	if(status != PS_OK)
		return status;
	status = ps_os_stat(source_path, &info);
	if(status != PS_OK)
		return status;
	if(!info.is_file)
		return PS_ERR_INVALID;
	if(project != NULL)
	{
		status = ps_str_copy(project, project_size, dist.project);
		if(status != PS_OK)
			return status;
	}
	status = ps_path_join(dir, PS_PATH_MAX, packages_dir, dist.project);
	if(status == PS_OK)
		status = ps_os_mkdir_p(dir);
	if(status == PS_OK)
		status = ps_path_join(destination, PS_PATH_MAX, dir, filename);
	if(status == PS_OK)
		status = ps_os_move_noreplace(source_path, destination);
	return status;
}
