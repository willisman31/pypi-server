/*
 * test_name.c - project name validation and normalization.
 */
#include "test.h"
#include "../src/ps_name.h"

static void test_valid(void)
{
	TEST_CHECK(ps_name_is_valid("a"));
	TEST_CHECK(ps_name_is_valid("Friendly-Bard"));
	TEST_CHECK(ps_name_is_valid("zope.interface"));
	TEST_CHECK(ps_name_is_valid("a_b-c.d9"));
	TEST_CHECK(!ps_name_is_valid(""));
	TEST_CHECK(!ps_name_is_valid("-leading"));
	TEST_CHECK(!ps_name_is_valid("trailing."));
	TEST_CHECK(!ps_name_is_valid("has space"));
	TEST_CHECK(!ps_name_is_valid("slash/name"));
	TEST_CHECK(!ps_name_is_valid("caf\xc3\xa9"));
	/* the spec moved from $ to \Z so a trailing newline is invalid */
	TEST_CHECK(!ps_name_is_valid("name\n"));
}

static void test_normalize(void)
{
	char out[64];
	const char *forms[6];
	int i;

	/* every form from the PyPA name normalization spec */
	forms[0] = "friendly-bard";
	forms[1] = "Friendly-Bard";
	forms[2] = "FRIENDLY-BARD";
	forms[3] = "friendly.bard";
	forms[4] = "friendly_bard";
	forms[5] = "FrIeNdLy-._.-bArD";
	for(i = 0; i < 6; i++)
	{
		TEST_CHECK(ps_name_normalize(forms[i], out, 64) == PS_OK);
		TEST_STR(out, "friendly-bard");
		TEST_CHECK(ps_name_equal(forms[i], "friendly--bard"));
	}
	TEST_CHECK(ps_name_escape_filename("Friendly.Bard", out, 64) == PS_OK);
	TEST_STR(out, "friendly_bard");
	TEST_CHECK(ps_name_normalize("abcdef", out, 6) == PS_ERR_TOO_LONG);
	TEST_CHECK(ps_name_normalize("abcde", out, 6) == PS_OK);
	TEST_CHECK(!ps_name_equal("friendly-bard", "friendly-bards"));
	TEST_CHECK(!ps_name_equal("friendlybard", "friendly-bard"));
}

static void test_is_normalized(void)
{
	TEST_CHECK(ps_name_is_normalized("friendly-bard"));
	TEST_CHECK(ps_name_is_normalized("x"));
	TEST_CHECK(!ps_name_is_normalized("Friendly-Bard"));
	TEST_CHECK(!ps_name_is_normalized("friendly_bard"));
	TEST_CHECK(!ps_name_is_normalized("friendly--bard"));
	TEST_CHECK(!ps_name_is_normalized("friendly.bard"));
}

void test_suite_name(void)
{
	test_valid();
	test_normalize();
	test_is_normalized();
}
