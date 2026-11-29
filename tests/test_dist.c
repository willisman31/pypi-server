/*
 * test_dist.c - wheel and sdist file name parsing.
 */
#include "test.h"
#include "../src/ps_dist.h"

static void test_wheel(void)
{
	PsDistFile dist;

	TEST_CHECK(ps_dist_parse_filename("friendly_bard-1.0.2-py3-none-any.whl", &dist) == PS_OK);
	TEST_CHECK(dist.kind == PS_DIST_WHEEL);
	TEST_STR(dist.name, "friendly_bard");
	TEST_STR(dist.project, "friendly-bard");
	TEST_STR(dist.version, "1.0.2");
	TEST_STR(dist.build_tag, "");
	TEST_STR(dist.python_tag, "py3");
	TEST_STR(dist.abi_tag, "none");
	TEST_STR(dist.platform_tag, "any");
	TEST_CHECK(dist.canonical);
	TEST_STR(ps_dist_kind_name(dist.kind), "bdist_wheel");

	TEST_CHECK(ps_dist_parse_filename("numpy-2.1.0-1local-cp312-cp312-manylinux_2_17_x86_64.manylinux2014_x86_64.whl", &dist) == PS_OK);
	TEST_STR(dist.build_tag, "1local");
	TEST_STR(dist.python_tag, "cp312");
	TEST_STR(dist.platform_tag, "manylinux_2_17_x86_64.manylinux2014_x86_64");

	/* consumers must accept '.' and uppercase in the name part */
	TEST_CHECK(ps_dist_parse_filename("Zope.Interface-6.0-cp311-cp311-win_amd64.whl", &dist) == PS_OK);
	TEST_STR(dist.project, "zope-interface");
	TEST_CHECK(!dist.canonical);
}

static void test_wheel_invalid(void)
{
	PsDistFile dist;

	/* too few and too many parts */
	TEST_CHECK(ps_dist_parse_filename("pkg-1.0-py3-none.whl", &dist) == PS_ERR_INVALID);
	TEST_CHECK(ps_dist_parse_filename("pkg-1.0-1-2-py3-none-any.whl", &dist) == PS_ERR_INVALID);
	/* build tag must start with a digit */
	TEST_CHECK(ps_dist_parse_filename("pkg-1.0-b1-py3-none-any.whl", &dist) == PS_ERR_INVALID);
	/* empty parts */
	TEST_CHECK(ps_dist_parse_filename("pkg-1.0--none-any.whl", &dist) == PS_ERR_INVALID);
	TEST_CHECK(ps_dist_parse_filename("-1.0-py3-none-any.whl", &dist) == PS_ERR_INVALID);
	/* version must look like a version */
	TEST_CHECK(ps_dist_parse_filename("pkg-latest-py3-none-any.whl", &dist) == PS_ERR_INVALID);
	TEST_CHECK(dist.kind == PS_DIST_UNKNOWN);
	TEST_STR(dist.project, "");
}

static void test_sdist(void)
{
	PsDistFile dist;

	TEST_CHECK(ps_dist_parse_filename("friendly_bard-1.0.2.tar.gz", &dist) == PS_OK);
	TEST_CHECK(dist.kind == PS_DIST_SDIST);
	TEST_STR(dist.project, "friendly-bard");
	TEST_STR(dist.version, "1.0.2");
	TEST_CHECK(dist.canonical);
	TEST_STR(ps_dist_kind_name(dist.kind), "sdist");

	/* legacy names split at the last '-' */
	TEST_CHECK(ps_dist_parse_filename("Friendly-Bard-1.0.2.tar.gz", &dist) == PS_OK);
	TEST_STR(dist.name, "Friendly-Bard");
	TEST_STR(dist.project, "friendly-bard");
	TEST_STR(dist.version, "1.0.2");
	TEST_CHECK(!dist.canonical);

	TEST_CHECK(ps_dist_parse_filename("pkg-1!2.0rc1.tar.gz", &dist) == PS_OK);
	TEST_STR(dist.version, "1!2.0rc1");

	TEST_CHECK(ps_dist_parse_filename("pkg-1.0.zip", &dist) == PS_OK);
	TEST_CHECK(dist.kind == PS_DIST_SDIST_ZIP);
	TEST_CHECK(!dist.canonical);

	TEST_CHECK(ps_dist_parse_filename("pkg.tar.gz", &dist) == PS_ERR_INVALID);
	TEST_CHECK(ps_dist_parse_filename("pkg-.tar.gz", &dist) == PS_ERR_INVALID);
	TEST_CHECK(ps_dist_parse_filename("pkg-1.0.tar.bz2", &dist) == PS_ERR_UNSUPPORTED);
	TEST_CHECK(ps_dist_parse_filename("pkg-1.0.egg", &dist) == PS_ERR_UNSUPPORTED);
}

static void test_safe_filename(void)
{
	TEST_CHECK(ps_dist_is_safe_filename("pkg-1.0+local.tar.gz"));
	TEST_CHECK(!ps_dist_is_safe_filename(""));
	TEST_CHECK(!ps_dist_is_safe_filename("."));
	TEST_CHECK(!ps_dist_is_safe_filename(".."));
	TEST_CHECK(!ps_dist_is_safe_filename(".hidden-1.0.tar.gz"));
	TEST_CHECK(!ps_dist_is_safe_filename("-rf.tar.gz"));
	TEST_CHECK(!ps_dist_is_safe_filename("../pkg-1.0.tar.gz"));
	TEST_CHECK(!ps_dist_is_safe_filename("dir/pkg-1.0.tar.gz"));
	TEST_CHECK(!ps_dist_is_safe_filename("pkg-1.0.tar.gz\n"));
	TEST_CHECK(!ps_dist_is_safe_filename("pkg 1.0.tar.gz"));
	TEST_CHECK(!ps_dist_is_safe_filename("pkg-1.0%2f.tar.gz"));
}

void test_suite_dist(void)
{
	test_wheel();
	test_wheel_invalid();
	test_sdist();
	test_safe_filename();
}
