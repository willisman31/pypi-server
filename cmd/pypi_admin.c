/*
 * pypi_admin.c - pypi_admin, the repository maintenance tool.
 *
 * Arranges uploaded files into the repository layout, regenerates the
 * static Simple API index, and exposes the library's parsers for debugging
 * (normalize, inspect, hash). Every command is a thin wrapper around a
 * module in ../src, so it behaves exactly like the server.
 */
#include <stdio.h>
#include <string.h>

#include "../src/ps_base.h"
#include "../src/ps_config.h"
#include "../src/ps_dist.h"
#include "../src/ps_index.h"
#include "../src/ps_log.h"
#include "../src/ps_name.h"
#include "../src/ps_os.h"
#include "../src/ps_repo.h"
#include "../src/ps_sha256.h"
#include "../src/ps_str.h"

#define ADMIN_EXIT_OK 0
#define ADMIN_EXIT_FAILURE 1
#define ADMIN_EXIT_USAGE 2

/* Each fputs() literal stays under the 509 characters C89 guarantees. */
static void admin_usage(FILE *out)
{
	fputs("usage: pypi_admin [options] <command> [arguments]\n"
		"\n"
		"options:\n"
		"  -c, --config FILE     read settings from a TOML file\n"
		"  -r, --root DIR        data root (overrides the config file)\n"
		"  -u, --files-url URL   base URL for distribution links\n"
		"  -q, --quiet           print errors only\n"
		"  -v, --verbose         print debug messages\n"
		"\n", out);
	fputs("commands:\n"
		"  init                  create the data root layout and an empty index\n"
		"  arrange [FILE...]     move distributions into packages/<project>/\n"
		"                        (default: every file in <root>/incoming)\n"
		"  index                 regenerate <root>/simple from <root>/packages\n"
		"  list                  print the projects and files in the repository\n"
		"  config                print the effective configuration as TOML\n", out);
	fputs("  normalize NAME...     print normalized project names\n"
		"  inspect FILE...       show how distribution file names are parsed\n"
		"  hash FILE...          print SHA-256 digests (sha256sum format)\n"
		"  version               print the version\n"
		"  help                  print this help\n", out);
}

static int admin_is_option(const char *arg, const char *short_name, const char *long_name)
{
	return strcmp(arg, short_name) == 0 || strcmp(arg, long_name) == 0;
}

static int admin_dir(const PsConfig *config, const char *subdir, char *out)
{
	if(ps_config_path(config, subdir, out, PS_PATH_MAX) != PS_OK)
	{
		ps_log(PS_LOG_ERROR, "data root path too long");
		return FALSE;
	}
	return TRUE;
}

static void admin_index_options(const PsConfig *config, PsIndexOptions *options)
{
	ps_index_options_init(options);
	options->files_url = config->files_url;
}

/* ---- inspection commands ------------------------------------------------ */

static int admin_normalize(int argc, char **argv)
{
	char normalized[PS_FILENAME_MAX];
	int i, result;

	result = ADMIN_EXIT_OK;
	for(i = 0; i < argc; i++)
	{
		if(!ps_name_is_valid(argv[i]) || ps_name_normalize(argv[i], normalized, PS_FILENAME_MAX) != PS_OK)
		{
			ps_log(PS_LOG_ERROR, "'%s' is not a valid project name", argv[i]);
			result = ADMIN_EXIT_FAILURE;
			continue;
		}
		printf("%s\n", normalized);
	}
	return result;
}

static int admin_inspect(int argc, char **argv)
{
	const char *filename;
	PsDistFile dist;
	PsStatus status;
	int i, result;

	result = ADMIN_EXIT_OK;
	for(i = 0; i < argc; i++)
	{
		filename = ps_path_basename(argv[i]);
		status = ps_dist_parse_filename(filename, &dist);
		if(status != PS_OK)
		{
			ps_log(PS_LOG_ERROR, "%s: not a distribution file name (%s)", filename, ps_status_string(status));
			result = ADMIN_EXIT_FAILURE;
			continue;
		}
		printf("%s\n", filename);
		printf("  filetype:  %s\n", ps_dist_kind_name(dist.kind));
		printf("  project:   %s\n", dist.project);
		printf("  name:      %s\n", dist.name);
		printf("  version:   %s\n", dist.version);
		if(dist.kind == PS_DIST_WHEEL)
		{
			printf("  build:     %s\n", dist.build_tag[0] != '\0' ? dist.build_tag : "-");
			printf("  python:    %s\n", dist.python_tag);
			printf("  abi:       %s\n", dist.abi_tag);
			printf("  platform:  %s\n", dist.platform_tag);
		}
		printf("  canonical: %s\n", dist.canonical ? "yes" : "no");
	}
	return result;
}

static int admin_hash(int argc, char **argv)
{
	char hex[PS_SHA256_HEX_SIZE];
	int i, result;

	result = ADMIN_EXIT_OK;
	for(i = 0; i < argc; i++)
	{
		if(ps_sha256_file(argv[i], hex, NULL) != PS_OK)
		{
			ps_log(PS_LOG_ERROR, "%s: cannot read", argv[i]);
			result = ADMIN_EXIT_FAILURE;
			continue;
		}
		printf("%s  %s\n", hex, argv[i]);
	}
	return result;
}

/* ---- repository commands ------------------------------------------------ */

static int admin_write_index(const PsConfig *config)
{
	char packages[PS_PATH_MAX];
	char simple[PS_PATH_MAX];
	PsIndexOptions options;
	PsStatus status;
	size_t i, files;
	PsRepo repo;

	if(!admin_dir(config, PS_REPO_PACKAGES_DIR, packages) || !admin_dir(config, PS_REPO_SIMPLE_DIR, simple))
		return ADMIN_EXIT_FAILURE;
	ps_repo_init(&repo);
	status = ps_repo_scan(&repo, packages);
	if(status != PS_OK)
	{
		ps_log(PS_LOG_ERROR, "%s: %s", packages, ps_status_string(status));
		ps_repo_free(&repo);
		return ADMIN_EXIT_FAILURE;
	}
	admin_index_options(config, &options);
	status = ps_index_write(&repo, simple, &options);
	if(status != PS_OK)
	{
		ps_log(PS_LOG_ERROR, "%s: cannot write index: %s", simple, ps_status_string(status));
		ps_repo_free(&repo);
		return ADMIN_EXIT_FAILURE;
	}
	files = 0;
	for(i = 0; i < repo.project_count; i++)
		files += repo.projects[i].file_count;
	ps_log(PS_LOG_INFO, "indexed %lu projects, %lu files into %s",
		(unsigned long)repo.project_count, (unsigned long)files, simple);
	ps_repo_free(&repo);
	return ADMIN_EXIT_OK;
}

static int admin_init(const PsConfig *config)
{
	char path[PS_PATH_MAX];
	const char *subdirs[3];
	PsStatus status;
	int i;

	subdirs[0] = PS_REPO_INCOMING_DIR;
	subdirs[1] = PS_REPO_PACKAGES_DIR;
	subdirs[2] = PS_REPO_SIMPLE_DIR;
	for(i = 0; i < 3; i++)
	{
		if(!admin_dir(config, subdirs[i], path))
			return ADMIN_EXIT_FAILURE;
		status = ps_os_mkdir_p(path);
		if(status != PS_OK)
		{
			ps_log(PS_LOG_ERROR, "%s: cannot create: %s", path, ps_status_string(status));
			return ADMIN_EXIT_FAILURE;
		}
	}
	return admin_write_index(config);
}

static int admin_arrange_one(const char *packages, const char *path)
{
	char project[PS_FILENAME_MAX];
	const char *filename;
	PsDistFile dist;
	PsStatus status;

	filename = ps_path_basename(path);
	status = ps_repo_arrange(packages, path, project, PS_FILENAME_MAX);
	switch(status)
	{
		case PS_OK :
			ps_log(PS_LOG_INFO, "%s -> %s/%s/%s", path, packages, project, filename);
			if(ps_dist_parse_filename(filename, &dist) == PS_OK && !dist.canonical)
				ps_log(PS_LOG_WARNING, "%s: file name is not in canonical form", filename);
			return TRUE;
		case PS_ERR_EXISTS :
			ps_log(PS_LOG_ERROR, "%s: project '%s' already has this file; not replaced", path, project);
			return FALSE;
		case PS_ERR_UNSUPPORTED :
		case PS_ERR_INVALID :
			ps_log(PS_LOG_ERROR, "%s: not a distribution file", path);
			return FALSE;
		default :
			ps_log(PS_LOG_ERROR, "%s: %s", path, ps_status_string(status));
			return FALSE;
	}
}

static int admin_arrange(const PsConfig *config, int argc, char **argv)
{
	char packages[PS_PATH_MAX];
	char incoming[PS_PATH_MAX];
	char path[PS_PATH_MAX];
	PsStrList names;
	PsStatus status;
	int i, result;
	size_t n;

	if(!admin_dir(config, PS_REPO_PACKAGES_DIR, packages))
		return ADMIN_EXIT_FAILURE;
	result = ADMIN_EXIT_OK;
	if(argc > 0)
	{
		for(i = 0; i < argc; i++)
			if(!admin_arrange_one(packages, argv[i]))
				result = ADMIN_EXIT_FAILURE;
		return result;
	}
	if(!admin_dir(config, PS_REPO_INCOMING_DIR, incoming))
		return ADMIN_EXIT_FAILURE;
	ps_strlist_init(&names);
	status = ps_os_list_dir(incoming, &names);
	if(status != PS_OK)
	{
		ps_log(PS_LOG_ERROR, "%s: %s", incoming, ps_status_string(status));
		ps_strlist_free(&names);
		return ADMIN_EXIT_FAILURE;
	}
	for(n = 0; n < names.count; n++)
	{
		if(names.items[n][0] == '.')
			continue; /* hidden: partial uploads and temporary files */
		if(ps_path_join(path, PS_PATH_MAX, incoming, names.items[n]) != PS_OK)
		{
			ps_log(PS_LOG_ERROR, "%s/%s: path too long", incoming, names.items[n]);
			result = ADMIN_EXIT_FAILURE;
			continue;
		}
		if(!admin_arrange_one(packages, path))
			result = ADMIN_EXIT_FAILURE;
	}
	ps_strlist_free(&names);
	return result;
}

static int admin_list(const PsConfig *config)
{
	char packages[PS_PATH_MAX];
	const PsRepoFile *file;
	const PsProject *project;
	PsStatus status;
	PsBuf line;
	PsRepo repo;
	size_t i, j;

	if(!admin_dir(config, PS_REPO_PACKAGES_DIR, packages))
		return ADMIN_EXIT_FAILURE;
	ps_repo_init(&repo);
	status = ps_repo_scan(&repo, packages);
	if(status != PS_OK)
	{
		ps_log(PS_LOG_ERROR, "%s: %s", packages, ps_status_string(status));
		ps_repo_free(&repo);
		return ADMIN_EXIT_FAILURE;
	}
	ps_buf_init(&line);
	for(i = 0; i < repo.project_count; i++)
	{
		project = &repo.projects[i];
		printf("%s (%s, %lu files)\n", project->name, ps_project_status_name(project->status),
			(unsigned long)project->file_count);
		for(j = 0; j < project->file_count; j++)
		{
			file = &project->files[j];
			ps_buf_clear(&line);
			ps_buf_append_str(&line, "  ");
			ps_buf_append_str(&line, file->filename);
			ps_buf_append_str(&line, "  ");
			ps_buf_append_u64(&line, file->size);
			ps_buf_append_str(&line, " bytes  sha256:");
			ps_buf_append_str(&line, file->sha256);
			printf("%s\n", ps_buf_str(&line));
		}
	}
	ps_buf_free(&line);
	ps_repo_free(&repo);
	return ADMIN_EXIT_OK;
}

static int admin_config(const PsConfig *config)
{
	PsBuf text;

	ps_buf_init(&text);
	ps_config_describe(config, &text);
	fputs(ps_buf_str(&text), stdout);
	ps_buf_free(&text);
	return ADMIN_EXIT_OK;
}

/* ---- main --------------------------------------------------------------- */

static int admin_has_args(const char *command, int argc)
{
	if(argc > 0)
		return TRUE;
	ps_log(PS_LOG_ERROR, "%s: missing arguments", command);
	return FALSE;
}

static int admin_run(PsConfig *config, const char *command, int argc, char **argv)
{
	if(strcmp(command, "help") == 0)
	{
		admin_usage(stdout);
		return ADMIN_EXIT_OK;
	}
	if(strcmp(command, "version") == 0)
	{
		printf("pypi_admin %s\n", PS_VERSION_STRING);
		return ADMIN_EXIT_OK;
	}
	if(strcmp(command, "normalize") == 0)
		return admin_has_args(command, argc) ? admin_normalize(argc, argv) : ADMIN_EXIT_USAGE;
	if(strcmp(command, "inspect") == 0)
		return admin_has_args(command, argc) ? admin_inspect(argc, argv) : ADMIN_EXIT_USAGE;
	if(strcmp(command, "hash") == 0)
		return admin_has_args(command, argc) ? admin_hash(argc, argv) : ADMIN_EXIT_USAGE;
	if(strcmp(command, "arrange") == 0)
		return admin_arrange(config, argc, argv);
	if(argc > 0)
	{
		ps_log(PS_LOG_ERROR, "%s: unexpected argument '%s'", command, argv[0]);
		return ADMIN_EXIT_USAGE;
	}
	if(strcmp(command, "init") == 0)
		return admin_init(config);
	if(strcmp(command, "index") == 0)
		return admin_write_index(config);
	if(strcmp(command, "list") == 0)
		return admin_list(config);
	if(strcmp(command, "config") == 0)
		return admin_config(config);
	ps_log(PS_LOG_ERROR, "unknown command '%s' (try 'pypi_admin help')", command);
	return ADMIN_EXIT_USAGE;
}

int main(int argc, char **argv)
{
	const char *config_path, *root, *files_url;
	const char **value;
	PsConfig config;
	PsStatus status;
	PsBuf error;
	int i;

	ps_log_set_program("pypi_admin");
	config_path = NULL;
	root = NULL;
	files_url = NULL;
	for(i = 1; i < argc && argv[i][0] == '-'; i++)
	{
		if(strcmp(argv[i], "--") == 0)
		{
			i++;
			break;
		}
		value = NULL;
		if(admin_is_option(argv[i], "-q", "--quiet"))
			ps_log_set_level(PS_LOG_ERROR);
		else if(admin_is_option(argv[i], "-v", "--verbose"))
			ps_log_set_level(PS_LOG_DEBUG);
		else if(admin_is_option(argv[i], "-h", "--help"))
		{
			admin_usage(stdout);
			return ADMIN_EXIT_OK;
		}else if(admin_is_option(argv[i], "-c", "--config"))
			value = &config_path;
		else if(admin_is_option(argv[i], "-r", "--root"))
			value = &root;
		else if(admin_is_option(argv[i], "-u", "--files-url"))
			value = &files_url;
		else
		{
			ps_log(PS_LOG_ERROR, "unknown option '%s' (try 'pypi_admin help')", argv[i]);
			return ADMIN_EXIT_USAGE;
		}
		if(value != NULL)
		{
			if(i + 1 >= argc)
			{
				ps_log(PS_LOG_ERROR, "%s needs a value", argv[i]);
				return ADMIN_EXIT_USAGE;
			}
			*value = argv[++i];
		}
	}
	if(i >= argc)
	{
		admin_usage(stderr);
		return ADMIN_EXIT_USAGE;
	}

	ps_config_init(&config);
	if(config_path != NULL)
	{
		ps_buf_init(&error);
		status = ps_config_load(&config, config_path, &error);
		if(status != PS_OK)
		{
			ps_log(PS_LOG_ERROR, "%s", ps_buf_str(&error));
			ps_buf_free(&error);
			return ADMIN_EXIT_FAILURE;
		}
		ps_buf_free(&error);
	}
	if((root != NULL && ps_str_copy(config.data_root, PS_PATH_MAX, root) != PS_OK) ||
		(files_url != NULL && ps_str_copy(config.files_url, PS_PATH_MAX, files_url) != PS_OK))
	{
		ps_log(PS_LOG_ERROR, "option value too long");
		return ADMIN_EXIT_USAGE;
	}
	return admin_run(&config, argv[i], argc - i - 1, argv + i + 1);
}
