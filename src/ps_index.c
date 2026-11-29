/*
 * ps_index.c - Simple Repository API pages (HTML and JSON).
 *
 * String literals are kept under 509 characters, the longest C89 requires
 * every compiler to accept.
 */
#include <string.h>
#include <time.h>

#include "ps_index.h"
#include "ps_escape.h"
#include "ps_os.h"
#include "ps_str.h"

void ps_index_options_init(PsIndexOptions *options)
{
	options->files_url = PS_INDEX_DEFAULT_FILES_URL;
}

static int ps_index_lists_files(const PsProject *project)
{
	/* "quarantined: ... MUST NOT offer any distributions for download" */
	return project->status != PS_PROJECT_QUARANTINED;
}

/* Appends the unescaped URL of a distribution file. */
static void ps_index_file_url(PsBuf *out, const PsProject *project, const PsRepoFile *file, const PsIndexOptions *options)
{
	ps_buf_append_str(out, options->files_url);
	if(options->files_url[0] != '\0' && !ps_str_has_suffix(options->files_url, "/"))
		ps_buf_append_char(out, '/');
	ps_escape_url_component(out, project->name);
	ps_buf_append_char(out, '/');
	ps_escape_url_component(out, file->filename);
}

/* RFC 3339 / ISO 8601 UTC time, "yyyy-mm-ddThh:mm:ssZ". FALSE if the time
 * cannot be represented. gmtime() is not thread safe; this needs gmtime_r
 * via ps_os once rendering runs on several threads. */
static int ps_index_append_time(PsBuf *out, ps_i64 seconds)
{
	struct tm *utc;
	time_t value;

	value = (time_t)seconds;
	utc = gmtime(&value);
	if(utc == NULL || utc->tm_year + 1900 < 0)
		return FALSE;
	ps_buf_append_u64_padded(out, (ps_u64)(utc->tm_year + 1900), 4);
	ps_buf_append_char(out, '-');
	ps_buf_append_u64_padded(out, (ps_u64)(utc->tm_mon + 1), 2);
	ps_buf_append_char(out, '-');
	ps_buf_append_u64_padded(out, (ps_u64)utc->tm_mday, 2);
	ps_buf_append_char(out, 'T');
	ps_buf_append_u64_padded(out, (ps_u64)utc->tm_hour, 2);
	ps_buf_append_char(out, ':');
	ps_buf_append_u64_padded(out, (ps_u64)utc->tm_min, 2);
	ps_buf_append_char(out, ':');
	ps_buf_append_u64_padded(out, (ps_u64)utc->tm_sec, 2);
	ps_buf_append_char(out, 'Z');
	return TRUE;
}

/* ---- HTML -------------------------------------------------------------- */

static void ps_index_html_begin(PsBuf *out)
{
	ps_buf_append_str(out,
		"<!DOCTYPE html>\n"
		"<html>\n"
		"<head>\n"
		"<meta charset=\"utf-8\">\n"
		"<meta name=\"pypi:repository-version\" content=\"" PS_SIMPLE_API_VERSION_HTML "\">\n");
}

static void ps_index_html_end(PsBuf *out)
{
	ps_buf_append_str(out, "</body>\n</html>\n");
}

void ps_index_render_root_html(const PsRepo *repo, PsBuf *out)
{
	size_t i;

	ps_index_html_begin(out);
	ps_buf_append_str(out, "<title>Simple index</title>\n</head>\n<body>\n");
	for(i = 0; i < repo->project_count; i++)
	{
		/* URL-escaped text contains no HTML metacharacters */
		ps_buf_append_str(out, "<a href=\"");
		ps_escape_url_component(out, repo->projects[i].name);
		ps_buf_append_str(out, "/\">");
		ps_escape_html(out, repo->projects[i].name);
		ps_buf_append_str(out, "</a><br>\n");
	}
	ps_index_html_end(out);
}

static void ps_index_html_file(PsBuf *out, PsBuf *url, const PsProject *project, const PsRepoFile *file, const PsIndexOptions *options)
{
	ps_buf_clear(url);
	ps_index_file_url(url, project, file, options);
	ps_buf_append_str(out, "<a href=\"");
	ps_escape_html(out, ps_buf_str(url));
	if(file->sha256[0] != '\0')
	{
		ps_buf_append_str(out, "#sha256=");
		ps_buf_append_str(out, file->sha256);
	}
	ps_buf_append_char(out, '"');
	if(file->requires_python != NULL)
	{
		/* the spec requires < and > to be written as &lt; and &gt; */
		ps_buf_append_str(out, " data-requires-python=\"");
		ps_escape_html(out, file->requires_python);
		ps_buf_append_char(out, '"');
	}
	if(file->has_core_metadata)
	{
		/* PEP 714: only the new attribute name is emitted */
		ps_buf_append_str(out, " data-core-metadata=\"sha256=");
		ps_buf_append_str(out, file->core_metadata_sha256);
		ps_buf_append_char(out, '"');
	}
	if(file->yanked)
	{
		ps_buf_append_str(out, " data-yanked=\"");
		if(file->yanked_reason != NULL)
			ps_escape_html(out, file->yanked_reason);
		ps_buf_append_char(out, '"');
	}
	ps_buf_append_char(out, '>');
	ps_escape_html(out, file->filename);
	ps_buf_append_str(out, "</a><br>\n");
	if(url->failed)
		out->failed = TRUE;
}

void ps_index_render_project_html(const PsProject *project, const PsIndexOptions *options, PsBuf *out)
{
	PsBuf url;
	size_t i;

	ps_index_html_begin(out);
	if(project->status != PS_PROJECT_ACTIVE)
	{
		ps_buf_append_str(out, "<meta name=\"pypi:project-status\" content=\"");
		ps_buf_append_str(out, ps_project_status_name(project->status));
		ps_buf_append_str(out, "\">\n");
		if(project->status_reason != NULL)
		{
			ps_buf_append_str(out, "<meta name=\"pypi:project-status-reason\" content=\"");
			ps_escape_html(out, project->status_reason);
			ps_buf_append_str(out, "\">\n");
		}
	}
	ps_buf_append_str(out, "<title>Links for ");
	ps_escape_html(out, project->name);
	ps_buf_append_str(out, "</title>\n</head>\n<body>\n<h1>Links for ");
	ps_escape_html(out, project->name);
	ps_buf_append_str(out, "</h1>\n");
	ps_buf_init(&url);
	if(ps_index_lists_files(project))
		for(i = 0; i < project->file_count; i++)
			ps_index_html_file(out, &url, project, &project->files[i], options);
	ps_buf_free(&url);
	ps_index_html_end(out);
}

/* ---- JSON -------------------------------------------------------------- */

void ps_index_render_root_json(const PsRepo *repo, PsBuf *out)
{
	size_t i;

	ps_buf_append_str(out, "{\"meta\":{\"api-version\":\"" PS_SIMPLE_API_VERSION_JSON "\"},\"projects\":[");
	for(i = 0; i < repo->project_count; i++)
	{
		if(i > 0)
			ps_buf_append_char(out, ',');
		ps_buf_append_str(out, "{\"name\":");
		ps_escape_json(out, repo->projects[i].name);
		ps_buf_append_char(out, '}');
	}
	ps_buf_append_str(out, "]}\n");
}

/* "versions" is a set: each version once, in order of first appearance.
 * Quadratic, which is fine for the file counts real projects have. */
static void ps_index_json_versions(PsBuf *out, const PsProject *project)
{
	size_t i, j;
	int first;

	ps_buf_append_str(out, ",\"versions\":[");
	first = TRUE;
	if(ps_index_lists_files(project))
	{
		for(i = 0; i < project->file_count; i++)
		{
			for(j = 0; j < i; j++)
				if(strcmp(project->files[j].version, project->files[i].version) == 0)
					break;
			if(j < i)
				continue;
			if(!first)
				ps_buf_append_char(out, ',');
			ps_escape_json(out, project->files[i].version);
			first = FALSE;
		}
	}
	ps_buf_append_char(out, ']');
}

static void ps_index_json_file(PsBuf *out, PsBuf *url, const PsProject *project, const PsRepoFile *file, const PsIndexOptions *options)
{
	ps_buf_clear(url);
	ps_index_file_url(url, project, file, options);
	ps_buf_append_str(out, "{\"filename\":");
	ps_escape_json(out, file->filename);
	ps_buf_append_str(out, ",\"url\":");
	ps_escape_json(out, ps_buf_str(url));
	ps_buf_append_str(out, ",\"hashes\":{");
	if(file->sha256[0] != '\0')
	{
		ps_buf_append_str(out, "\"sha256\":\"");
		ps_buf_append_str(out, file->sha256);
		ps_buf_append_char(out, '"');
	}
	ps_buf_append_char(out, '}');
	if(file->requires_python != NULL)
	{
		ps_buf_append_str(out, ",\"requires-python\":");
		ps_escape_json(out, file->requires_python);
	}
	if(file->has_core_metadata)
	{
		ps_buf_append_str(out, ",\"core-metadata\":{\"sha256\":\"");
		ps_buf_append_str(out, file->core_metadata_sha256);
		ps_buf_append_str(out, "\"}");
	}
	if(file->yanked)
	{
		/* a non-empty reason string, or true */
		ps_buf_append_str(out, ",\"yanked\":");
		if(file->yanked_reason != NULL && file->yanked_reason[0] != '\0')
			ps_escape_json(out, file->yanked_reason);
		else
			ps_buf_append_str(out, "true");
	}
	ps_buf_append_str(out, ",\"size\":");
	ps_buf_append_u64(out, file->size);
	/* "upload-time" is optional: leave it out rather than emit a bad one.
	 * The URL buffer is reused as scratch space; the URL is written. */
	ps_buf_clear(url);
	if(file->upload_time != 0 && ps_index_append_time(url, file->upload_time))
	{
		ps_buf_append_str(out, ",\"upload-time\":\"");
		ps_buf_append_str(out, ps_buf_str(url));
		ps_buf_append_char(out, '"');
	}
	ps_buf_append_char(out, '}');
	if(url->failed)
		out->failed = TRUE;
}

void ps_index_render_project_json(const PsProject *project, const PsIndexOptions *options, PsBuf *out)
{
	PsBuf url;
	size_t i;

	ps_buf_append_str(out, "{\"meta\":{\"api-version\":\"" PS_SIMPLE_API_VERSION_JSON "\"},\"name\":");
	ps_escape_json(out, project->name);
	if(project->status != PS_PROJECT_ACTIVE)
	{
		ps_buf_append_str(out, ",\"project-status\":{\"status\":\"");
		ps_buf_append_str(out, ps_project_status_name(project->status));
		ps_buf_append_char(out, '"');
		if(project->status_reason != NULL)
		{
			ps_buf_append_str(out, ",\"reason\":");
			ps_escape_json(out, project->status_reason);
		}
		ps_buf_append_char(out, '}');
	}
	ps_index_json_versions(out, project);
	ps_buf_append_str(out, ",\"files\":[");
	ps_buf_init(&url);
	if(ps_index_lists_files(project))
	{
		for(i = 0; i < project->file_count; i++)
		{
			if(i > 0)
				ps_buf_append_char(out, ',');
			ps_index_json_file(out, &url, project, &project->files[i], options);
		}
	}
	ps_buf_free(&url);
	ps_buf_append_str(out, "]}\n");
}

/* ---- static tree ------------------------------------------------------- */

static PsStatus ps_index_write_page(const char *dir, const char *name, const PsBuf *page)
{
	char path[PS_PATH_MAX];
	PsStatus status;

	status = ps_buf_status(page);
	if(status == PS_OK)
		status = ps_path_join(path, PS_PATH_MAX, dir, name);
	if(status == PS_OK)
		status = ps_os_write_atomic(path, page->data, page->length);
	return status;
}

PsStatus ps_index_write(const PsRepo *repo, const char *simple_dir, const PsIndexOptions *options)
{
	char dir[PS_PATH_MAX];
	const PsProject *project;
	PsStatus status;
	PsBuf page;
	size_t i;

	status = ps_os_mkdir_p(simple_dir);
	ps_buf_init(&page);
	for(i = 0; i < repo->project_count && status == PS_OK; i++)
	{
		project = &repo->projects[i];
		status = ps_path_join(dir, PS_PATH_MAX, simple_dir, project->name);
		if(status == PS_OK)
			status = ps_os_mkdir(dir);
		if(status == PS_OK)
		{
			ps_buf_clear(&page);
			ps_index_render_project_html(project, options, &page);
			status = ps_index_write_page(dir, "index.html", &page);
		}
		if(status == PS_OK)
		{
			ps_buf_clear(&page);
			ps_index_render_project_json(project, options, &page);
			status = ps_index_write_page(dir, "index.json", &page);
		}
	}
	if(status == PS_OK)
	{
		ps_buf_clear(&page);
		ps_index_render_root_html(repo, &page);
		status = ps_index_write_page(simple_dir, "index.html", &page);
	}
	if(status == PS_OK)
	{
		ps_buf_clear(&page);
		ps_index_render_root_json(repo, &page);
		status = ps_index_write_page(simple_dir, "index.json", &page);
	}
	ps_buf_free(&page);
	return status;
}
