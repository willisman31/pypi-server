/*
 * ps_index.h - Simple Repository API pages (HTML and JSON).
 *
 * Renders the PyPA "Simple repository API" from a PsRepo model:
 *
 *     simple/index.html, simple/index.json                  project list
 *     simple/<project>/index.html, simple/<project>/index.json   file list
 *
 * Distribution links are "<files_url><project>/<filename>#sha256=<hex>".
 * The default files_url, "../../packages/", is relative to
 * /simple/<project>/, so the generated tree works behind any static web
 * server that maps /simple/ and /packages/ to those directories.
 */
#ifndef PS_INDEX_H
#define PS_INDEX_H

#include "ps_base.h"
#include "ps_repo.h"
#include "ps_str.h"

#ifdef __cplusplus
extern "C" {
#endif

/* API version announced in pypi:repository-version (HTML) and
 * meta.api-version (JSON). PEP 833 freezes HTML at 1.4: later versions
 * change only the JSON one. */
#define PS_SIMPLE_API_VERSION_HTML "1.4"
#define PS_SIMPLE_API_VERSION_JSON "1.4"

#define PS_SIMPLE_CONTENT_TYPE_HTML "application/vnd.pypi.simple.v1+html"
#define PS_SIMPLE_CONTENT_TYPE_JSON "application/vnd.pypi.simple.v1+json"

#define PS_INDEX_DEFAULT_FILES_URL "../../packages/"

typedef struct{
	/* Prefix for distribution URLs. A '/' is added if it lacks one. */
	const char *files_url;
}PsIndexOptions;

extern void ps_index_options_init(PsIndexOptions *options);

/* These append to `out`; check ps_buf_status(out) afterwards. */
extern void ps_index_render_root_html(const PsRepo *repo, PsBuf *out);
extern void ps_index_render_root_json(const PsRepo *repo, PsBuf *out);
extern void ps_index_render_project_html(const PsProject *project, const PsIndexOptions *options, PsBuf *out);
extern void ps_index_render_project_json(const PsProject *project, const PsIndexOptions *options, PsBuf *out);

/* Writes the whole static index under simple_dir. Every page is replaced
 * atomically, so a server reading the tree never sees a partial page.
 * Project pages are written before the root page that links to them. */
extern PsStatus ps_index_write(const PsRepo *repo, const char *simple_dir, const PsIndexOptions *options);

#ifdef __cplusplus
}
#endif

#endif
