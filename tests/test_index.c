/*
 * test_index.c - Simple API rendering from an in-memory repository.
 */
#include <string.h>

#include "test.h"
#include "../src/ps_index.h"
#include "../src/ps_str.h"

static void test_build_repo(PsRepo *repo)
{
	PsProject *project;
	PsRepoFile *file;

	ps_repo_init(repo);
	project = ps_repo_add_project(repo, "friendly-bard");
	TEST_CHECK(project != NULL);
	if(project == NULL)
		return;

	file = ps_project_add_file(project, "friendly_bard-1.0-py3-none-any.whl", "1.0");
	TEST_CHECK(file != NULL);
	if(file == NULL)
		return;
	ps_str_copy(file->sha256, PS_SHA256_HEX_SIZE, "aaaa");
	file->size = 123;
	file->upload_time = 1700000000; /* 2023-11-14T22:13:20Z */
	file->requires_python = ps_str_dup(">=3.8");
	file->has_core_metadata = TRUE;
	ps_str_copy(file->core_metadata_sha256, PS_SHA256_HEX_SIZE, "bbbb");

	file = ps_project_add_file(project, "friendly_bard-1.0.tar.gz", "1.0");
	TEST_CHECK(file != NULL);
	if(file == NULL)
		return;
	ps_str_copy(file->sha256, PS_SHA256_HEX_SIZE, "cccc");
	file->size = 45;
	file->yanked = TRUE;
	file->yanked_reason = ps_str_dup("broken <build>");

	file = ps_project_add_file(project, "friendly_bard-1.1+local.tar.gz", "1.1+local");
	TEST_CHECK(file != NULL);
	if(file == NULL)
		return;
	ps_str_copy(file->sha256, PS_SHA256_HEX_SIZE, "dddd");

	project = ps_repo_add_project(repo, "zz-gone");
	TEST_CHECK(project != NULL);
	if(project == NULL)
		return;
	project->status = PS_PROJECT_QUARANTINED;
	project->status_reason = ps_str_dup("malware");
	file = ps_project_add_file(project, "zz_gone-6.6.6.tar.gz", "6.6.6");
	TEST_CHECK(file != NULL);
}

static void test_root(const PsRepo *repo)
{
	PsBuf out;

	ps_buf_init(&out);
	ps_index_render_root_html(repo, &out);
	TEST_STR(ps_buf_str(&out),
		"<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n"
		"<meta name=\"pypi:repository-version\" content=\"1.4\">\n"
		"<title>Simple index</title>\n</head>\n<body>\n"
		"<a href=\"friendly-bard/\">friendly-bard</a><br>\n"
		"<a href=\"zz-gone/\">zz-gone</a><br>\n"
		"</body>\n</html>\n");
	ps_buf_clear(&out);
	ps_index_render_root_json(repo, &out);
	TEST_STR(ps_buf_str(&out),
		"{\"meta\":{\"api-version\":\"1.4\"},\"projects\":[{\"name\":\"friendly-bard\"},{\"name\":\"zz-gone\"}]}\n");
	TEST_CHECK(ps_buf_status(&out) == PS_OK);
	ps_buf_free(&out);
}

/* Expected pages are assembled from pieces: C89 only guarantees string
 * literals of up to 509 characters. */
static void test_project(const PsRepo *repo)
{
	PsIndexOptions options;
	PsBuf out, expected;

	ps_index_options_init(&options);
	ps_buf_init(&out);
	ps_buf_init(&expected);
	ps_index_render_project_html(&repo->projects[0], &options, &out);
	ps_buf_append_str(&expected,
		"<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n"
		"<meta name=\"pypi:repository-version\" content=\"1.4\">\n"
		"<title>Links for friendly-bard</title>\n</head>\n<body>\n"
		"<h1>Links for friendly-bard</h1>\n");
	ps_buf_append_str(&expected,
		"<a href=\"../../packages/friendly-bard/friendly_bard-1.0-py3-none-any.whl#sha256=aaaa\""
		" data-requires-python=\"&gt;=3.8\" data-core-metadata=\"sha256=bbbb\">"
		"friendly_bard-1.0-py3-none-any.whl</a><br>\n");
	ps_buf_append_str(&expected,
		"<a href=\"../../packages/friendly-bard/friendly_bard-1.0.tar.gz#sha256=cccc\""
		" data-yanked=\"broken &lt;build&gt;\">friendly_bard-1.0.tar.gz</a><br>\n"
		"<a href=\"../../packages/friendly-bard/friendly_bard-1.1%2Blocal.tar.gz#sha256=dddd\">"
		"friendly_bard-1.1+local.tar.gz</a><br>\n"
		"</body>\n</html>\n");
	TEST_STR(ps_buf_str(&out), ps_buf_str(&expected));

	ps_buf_clear(&out);
	ps_buf_clear(&expected);
	ps_index_render_project_json(&repo->projects[0], &options, &out);
	ps_buf_append_str(&expected,
		"{\"meta\":{\"api-version\":\"1.4\"},\"name\":\"friendly-bard\","
		"\"versions\":[\"1.0\",\"1.1+local\"],\"files\":[");
	ps_buf_append_str(&expected,
		"{\"filename\":\"friendly_bard-1.0-py3-none-any.whl\","
		"\"url\":\"../../packages/friendly-bard/friendly_bard-1.0-py3-none-any.whl\","
		"\"hashes\":{\"sha256\":\"aaaa\"},\"requires-python\":\">=3.8\","
		"\"core-metadata\":{\"sha256\":\"bbbb\"},\"size\":123,"
		"\"upload-time\":\"2023-11-14T22:13:20Z\"},");
	ps_buf_append_str(&expected,
		"{\"filename\":\"friendly_bard-1.0.tar.gz\","
		"\"url\":\"../../packages/friendly-bard/friendly_bard-1.0.tar.gz\","
		"\"hashes\":{\"sha256\":\"cccc\"},\"yanked\":\"broken <build>\",\"size\":45},");
	ps_buf_append_str(&expected,
		"{\"filename\":\"friendly_bard-1.1+local.tar.gz\","
		"\"url\":\"../../packages/friendly-bard/friendly_bard-1.1%2Blocal.tar.gz\","
		"\"hashes\":{\"sha256\":\"dddd\"},\"size\":0}]}\n");
	TEST_STR(ps_buf_str(&out), ps_buf_str(&expected));
	TEST_CHECK(ps_buf_status(&out) == PS_OK);
	ps_buf_free(&out);
	ps_buf_free(&expected);
}

static void test_quarantined(const PsRepo *repo)
{
	PsIndexOptions options;
	PsBuf out;

	ps_index_options_init(&options);
	ps_buf_init(&out);
	ps_index_render_project_html(&repo->projects[1], &options, &out);
	TEST_STR(ps_buf_str(&out),
		"<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n"
		"<meta name=\"pypi:repository-version\" content=\"1.4\">\n"
		"<meta name=\"pypi:project-status\" content=\"quarantined\">\n"
		"<meta name=\"pypi:project-status-reason\" content=\"malware\">\n"
		"<title>Links for zz-gone</title>\n</head>\n<body>\n"
		"<h1>Links for zz-gone</h1>\n"
		"</body>\n</html>\n");
	ps_buf_clear(&out);
	ps_index_render_project_json(&repo->projects[1], &options, &out);
	TEST_STR(ps_buf_str(&out),
		"{\"meta\":{\"api-version\":\"1.4\"},\"name\":\"zz-gone\","
		"\"project-status\":{\"status\":\"quarantined\",\"reason\":\"malware\"},"
		"\"versions\":[],\"files\":[]}\n");
	ps_buf_free(&out);
}

static void test_files_url(const PsRepo *repo)
{
	PsIndexOptions options;
	PsBuf out;

	ps_index_options_init(&options);
	options.files_url = "/p&q";
	ps_buf_init(&out);
	ps_index_render_project_html(&repo->projects[0], &options, &out);
	TEST_CHECK(strstr(ps_buf_str(&out), "href=\"/p&amp;q/friendly-bard/friendly_bard-1.0.tar.gz#sha256=cccc\"") != NULL);
	ps_buf_free(&out);
}

void test_suite_index(void)
{
	PsRepo repo;

	test_build_repo(&repo);
	if(repo.project_count == 2)
	{
		test_root(&repo);
		test_project(&repo);
		test_quarantined(&repo);
		test_files_url(&repo);
		TEST_CHECK(ps_repo_find_project(&repo, "Friendly_Bard") == &repo.projects[0]);
		TEST_CHECK(ps_repo_find_project(&repo, "nobody") == NULL);
	}
	ps_repo_free(&repo);
}
