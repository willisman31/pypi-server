/*
 * test_toml.c - the TOML library's public API contract.
 *
 * Until the parser exists this only pins down the behaviour of the stub
 * and the NULL-tolerant accessors. Compliance testing is done with
 * toml-test and bin/toml-decode (see toml-parser/README).
 */
#include "test.h"
#include "../toml-parser/toml.h"

void test_suite_toml(void)
{
	TomlError error;
	TomlValue *root;
	toml_int64 integer;
	const char *text;

	root = toml_parse("a = 1\n", 6, &error);
	if(root == NULL)
	{
		TEST_CHECK(error.status == TOML_ERROR_UNIMPLEMENTED);
	}else
	{
		TEST_CHECK(toml_type(root) == TOML_TYPE_TABLE);
		TEST_CHECK(toml_get_integer(toml_table_get(root, "a"), &integer) && integer == 1);
		toml_free(root);
	}

	/* every accessor accepts NULL */
	text = "unchanged";
	integer = 7;
	TEST_CHECK(toml_type(NULL) == TOML_TYPE_NONE);
	TEST_CHECK(toml_table_get(NULL, "a") == NULL);
	TEST_CHECK(toml_table_count(NULL) == 0);
	TEST_CHECK(toml_array_get(NULL, 0) == NULL);
	TEST_CHECK(!toml_get_string(NULL, &text, NULL));
	TEST_CHECK(!toml_get_integer(NULL, &integer));
	TEST_STR(text, "unchanged");
	TEST_CHECK(integer == 7);
	toml_free(NULL);

	TEST_STR(toml_type_name(TOML_TYPE_LOCAL_DATETIME), "datetime-local");
	TEST_STR(toml_type_name(TOML_TYPE_BOOLEAN), "bool");
}
