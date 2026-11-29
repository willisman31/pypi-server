/*
 * test_toml.c - unit tests for the TOML library (toml-parser/).
 *
 * Full compliance is checked with the toml-test suite (`make toml-test`,
 * see toml-parser/README); these tests pin down the API, the rules that are
 * easy to get subtly wrong, and behaviour toml-test does not cover: error
 * positions, limits, lookup paths and formatting.
 */
#include <stdio.h>
#include <string.h>

#include "test.h"
#include "../toml-parser/toml.h"

static TomlValue *test_parse(const char *text, TomlError *error)
{
	return toml_parse(text, strlen(text), error);
}

/* The status of parsing `text`: TOML_OK if it is valid. */
static TomlStatus test_status(const char *text)
{
	TomlError error;
	TomlValue *root;

	root = test_parse(text, &error);
	toml_free(root);
	if(root != NULL && error.status != TOML_OK)
		return TOML_ERROR_IO;  /* inconsistent: a tree and an error */
	return error.status;
}

static void test_error_at(const char *text, TomlStatus status, unsigned long line, unsigned long column)
{
	TomlError error;
	TomlValue *root;

	root = test_parse(text, &error);
	TEST_CHECK(root == NULL);
	toml_free(root);
	TEST_CHECK(error.status == status);
	TEST_CHECK(error.line == line);
	TEST_CHECK(error.column == column);
	TEST_CHECK(error.message[0] != '\0');
}

static int test_integer(const TomlValue *root, const char *path, toml_int64 expected)
{
	toml_int64 value;

	return toml_get_integer(toml_lookup(root, path), &value) && value == expected;
}

static int test_string(const TomlValue *root, const char *path, const char *expected, size_t expected_length)
{
	const char *text;
	size_t length;

	if(!toml_get_string(toml_lookup(root, path), &text, &length))
		return 0;
	return length == expected_length && memcmp(text, expected, length) == 0 && text[length] == '\0';
}

#define TEST_HAS_STRING(root, path, expected) TEST_CHECK(test_string((root), (path), (expected), strlen(expected)))

static int test_float_text(const TomlValue *root, const char *path, const char *expected)
{
	char text[TOML_FORMAT_SIZE];
	double value;

	if(!toml_get_float(toml_lookup(root, path), &value))
		return 0;
	toml_format_float(value, text);
	return strcmp(text, expected) == 0;
}

static void test_toml_api_contract(void)
{
	TomlDateTime datetime;
	const char *text;
	toml_int64 integer;
	TomlError error;
	TomlValue *root;
	double number;
	int boolean;

	/* NULL and wrong types are tolerated everywhere */
	TEST_CHECK(toml_type(NULL) == TOML_TYPE_NONE);
	TEST_CHECK(toml_table_get(NULL, "a") == NULL);
	TEST_CHECK(toml_table_count(NULL) == 0);
	TEST_CHECK(toml_table_key(NULL, 0, NULL) == NULL);
	TEST_CHECK(toml_table_value(NULL, 0) == NULL);
	TEST_CHECK(toml_array_get(NULL, 0) == NULL);
	TEST_CHECK(toml_array_count(NULL) == 0);
	TEST_CHECK(toml_lookup(NULL, "a") == NULL);
	TEST_CHECK(!toml_get_string(NULL, &text, NULL));
	TEST_CHECK(!toml_get_integer(NULL, &integer));
	TEST_CHECK(!toml_get_float(NULL, &number));
	TEST_CHECK(!toml_get_boolean(NULL, &boolean));
	TEST_CHECK(!toml_get_datetime(NULL, &datetime));
	toml_free(NULL);

	root = test_parse("a = 1\n", &error);
	TEST_CHECK(root != NULL && error.status == TOML_OK);
	TEST_CHECK(toml_type(root) == TOML_TYPE_TABLE);
	TEST_CHECK(toml_table_count(root) == 1);
	TEST_CHECK(toml_get_integer(toml_table_get(root, "a"), &integer) && integer == 1);
	/* wrong-type getters leave the output alone */
	number = 7.5;
	TEST_CHECK(!toml_get_float(toml_table_get(root, "a"), &number) && number == 7.5);
	TEST_CHECK(toml_array_count(root) == 0);
	TEST_CHECK(toml_table_get(root, "b") == NULL);
	toml_free(root);

	/* the error argument may be NULL; the text need not end in '\0' */
	TEST_CHECK(toml_parse("x = ", 4, NULL) == NULL);
	root = toml_parse("a = 12 junk", 6, &error);
	TEST_CHECK(test_integer(root, "a", 12));
	toml_free(root);
	root = toml_parse(NULL, 0, &error);
	TEST_CHECK(root != NULL && toml_table_count(root) == 0);
	toml_free(root);

	TEST_STR(toml_type_name(TOML_TYPE_LOCAL_DATETIME), "datetime-local");
	TEST_STR(toml_type_name(TOML_TYPE_OFFSET_DATETIME), "datetime");
	TEST_STR(toml_type_name(TOML_TYPE_BOOLEAN), "bool");
	TEST_STR(toml_status_string(TOML_ERROR_DUPLICATE), "duplicate definition");
}

static void test_toml_strings(void)
{
	TomlValue *root;
	TomlError error;
	const char *key;
	size_t length;

	root = test_parse(
		"basic = \"tab\\there \\\"q\\\" \\\\ \\u00e9 \\U0001F600\"\n"
		"esc = \"\\e[0m\"\n"
		"hex = \"\\x41\\xe9\"\n"
		"nul = \"a\\u0000b\"\n"
		"literal = 'C:\\path\\no escapes'\n"
		"ml = \"\"\"\nfirst\n  second\"\"\"\n"
		"folded = \"\"\"one \\\n    two \\  \n\n   three\"\"\"\n"
		"quotes = \"\"\"\"\"x\"\"\"\"\"\n"
		"ml_lit = '''\n'quoted' \\n'''\n"
		"crlf = \"\"\"a\r\nb\"\"\"\n", &error);
	TEST_CHECK(root != NULL);
	TEST_HAS_STRING(root, "basic", "tab\there \"q\" \\ \xc3\xa9 \xf0\x9f\x98\x80");
	TEST_HAS_STRING(root, "esc", "\033[0m");
	TEST_HAS_STRING(root, "hex", "A\xc3\xa9");
	TEST_CHECK(test_string(root, "nul", "a\0b", 3));
	TEST_HAS_STRING(root, "literal", "C:\\path\\no escapes");
	TEST_HAS_STRING(root, "ml", "first\n  second");
	TEST_HAS_STRING(root, "folded", "one two three");
	TEST_HAS_STRING(root, "quotes", "\"\"x\"\"");
	TEST_HAS_STRING(root, "ml_lit", "'quoted' \\n");
	TEST_HAS_STRING(root, "crlf", "a\r\nb");
	toml_free(root);

	/* quoted keys, including one with '\0' in it */
	root = test_parse("\"a.b\" = 1\n'c d' = 2\n\"\" = 3\n\"x\\u0000y\" = 4\n", &error);
	TEST_CHECK(test_integer(root, "\"a.b\"", 1));
	TEST_CHECK(test_integer(root, "'c d'", 2));
	TEST_CHECK(test_integer(root, "\"\"", 3));
	key = toml_table_key(root, 3, &length);
	TEST_CHECK(key != NULL && length == 3 && memcmp(key, "x\0y", 3) == 0);
	toml_free(root);

	TEST_CHECK(test_status("a = \"\\q\"") == TOML_ERROR_SYNTAX);         /* unknown escape */
	TEST_CHECK(test_status("a = \"\\uD800\"") == TOML_ERROR_SYNTAX);     /* surrogate */
	TEST_CHECK(test_status("a = \"\\U00110000\"") == TOML_ERROR_SYNTAX); /* too large */
	TEST_CHECK(test_status("a = \"\\x4\"") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = \"line\nbreak\"") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = \"ctrl\001\"") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 'del\177'") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = \"\"\"x\"\"\"\"\"\"") == TOML_ERROR_SYNTAX); /* six quotes */
	TEST_CHECK(test_status("a = \"\"\"cr\rx\"\"\"") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = \"unterminated") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("\"\"\"key\"\"\" = 1") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = \"tab\tok\"") == TOML_OK);
}

static void test_toml_numbers(void)
{
	TomlValue *root;
	TomlError error;
	double number;

	root = test_parse(
		"max = 9223372036854775807\n"
		"min = -9223372036854775808\n"
		"plus = +42\n"
		"zero = -0\n"
		"sep = 1_000_000\n"
		"hex = 0xDEAD_beef\n"
		"oct = 0o755\n"
		"bin = 0b0000_1010\n"
		"hexmax = 0x7FFFFFFFFFFFFFFF\n", &error);
	TEST_CHECK(root != NULL);
	TEST_CHECK(test_integer(root, "max", TOML_INT64_MAX));
	TEST_CHECK(test_integer(root, "min", TOML_INT64_MIN));
	TEST_CHECK(test_integer(root, "plus", 42));
	TEST_CHECK(test_integer(root, "zero", 0));
	TEST_CHECK(test_integer(root, "sep", 1000000));
	TEST_CHECK(test_integer(root, "hex", (toml_int64)3735928559UL));
	TEST_CHECK(test_integer(root, "oct", 493));
	TEST_CHECK(test_integer(root, "bin", 10));
	TEST_CHECK(test_integer(root, "hexmax", TOML_INT64_MAX));
	toml_free(root);

	TEST_CHECK(test_status("a = 9223372036854775808") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = -9223372036854775809") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 0x8000000000000000") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 012") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 1__0") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = _1") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 1_") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = +0x1") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 0X1") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 0b2") == TOML_ERROR_SYNTAX);

	root = test_parse(
		"a = 0.1\n"
		"b = -2.5e-3\n"
		"c = 1e+16\n"
		"d = 6.626e-34\n"
		"e = -0.0\n"
		"f = 1_000.000_1\n"
		"g = 5e-324\n"
		"h = 1.7976931348623157e308\n"
		"i = 1e-400\n"
		"j = 3E2\n"
		"k = 0e0\n", &error);
	TEST_CHECK(root != NULL);
	TEST_CHECK(toml_get_float(toml_table_get(root, "a"), &number) && number == 0.1);
	TEST_CHECK(toml_get_float(toml_table_get(root, "b"), &number) && number == -2.5e-3);
	TEST_CHECK(toml_get_float(toml_table_get(root, "d"), &number) && number == 6.626e-34);
	TEST_CHECK(toml_get_float(toml_table_get(root, "f"), &number) && number == 1000.0001);
	TEST_CHECK(toml_get_float(toml_table_get(root, "j"), &number) && number == 300.0);
	TEST_CHECK(test_float_text(root, "a", "0.1"));
	TEST_CHECK(test_float_text(root, "c", "1e+16"));
	TEST_CHECK(test_float_text(root, "e", "-0.0"));
	TEST_CHECK(test_float_text(root, "g", "5e-324"));
	TEST_CHECK(test_float_text(root, "h", "1.7976931348623157e+308"));
	TEST_CHECK(test_float_text(root, "i", "0.0"));
	TEST_CHECK(test_float_text(root, "k", "0.0"));
	toml_free(root);

	root = test_parse("pinf = inf\nninf = -inf\nnan = nan\nnnan = -nan\n", &error);
	TEST_CHECK(test_float_text(root, "pinf", "inf"));
	TEST_CHECK(test_float_text(root, "ninf", "-inf"));
	TEST_CHECK(toml_get_float(toml_table_get(root, "nan"), &number) && number != number);
	TEST_CHECK(toml_get_float(toml_table_get(root, "nnan"), &number) && number != number);
	toml_free(root);

	/* like Python's float(): too large is +/-inf, too small is +/-0.0 */
	root = test_parse(
		"big = 1e400\n"
		"neg = -1e400\n"
		"long = 1_000_000e999_999\n"
		"huge = 1e999999999999\n"
		"over = 1.7976931348623159e308\n"
		"max = 1.7976931348623158e308\n"
		"tiny = -1e-400\n", &error);
	TEST_CHECK(root != NULL);
	TEST_CHECK(test_float_text(root, "big", "inf"));
	TEST_CHECK(test_float_text(root, "neg", "-inf"));
	TEST_CHECK(test_float_text(root, "long", "inf"));
	TEST_CHECK(test_float_text(root, "huge", "inf"));
	TEST_CHECK(test_float_text(root, "over", "inf"));
	TEST_CHECK(test_float_text(root, "max", "1.7976931348623157e+308"));  /* rounds down to DBL_MAX */
	TEST_CHECK(test_float_text(root, "tiny", "-0.0"));
	toml_free(root);

	TEST_CHECK(test_status("a = .5") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 5.") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 3.e+20") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 1e") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 01.5") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = Inf") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 1.5.2") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 1e05") == TOML_OK);      /* exponents may have leading zeros */
	TEST_CHECK(test_status("a = true1") == TOML_ERROR_SYNTAX);
}

static void test_toml_datetimes(void)
{
	TomlDateTime dt;
	TomlValue *root;
	TomlError error;
	char text[TOML_FORMAT_SIZE];

	root = test_parse(
		"odt = 1979-05-27T07:32:00.999999-07:30\n"
		"utc = 1979-05-27 07:32Z\n"
		"ldt = 1979-05-27t07:32:05\n"
		"ld = 2024-02-29\n"
		"lt = 00:32:00.1234567899\n"
		"short = 07:32\n", &error);
	TEST_CHECK(root != NULL);
	TEST_CHECK(toml_type(toml_table_get(root, "odt")) == TOML_TYPE_OFFSET_DATETIME);
	TEST_CHECK(toml_get_datetime(toml_table_get(root, "odt"), &dt));
	TEST_CHECK(dt.year == 1979 && dt.month == 5 && dt.day == 27 && dt.hour == 7 && dt.minute == 32);
	TEST_CHECK(dt.second == 0 && dt.nanosecond == 999999000L && dt.offset_minutes == -450);
	TEST_CHECK(toml_format_datetime(toml_table_get(root, "odt"), text));
	TEST_STR(text, "1979-05-27T07:32:00.999999-07:30");
	TEST_CHECK(toml_format_datetime(toml_table_get(root, "utc"), text));
	TEST_STR(text, "1979-05-27T07:32:00Z");
	TEST_CHECK(toml_type(toml_table_get(root, "ldt")) == TOML_TYPE_LOCAL_DATETIME);
	TEST_CHECK(toml_format_datetime(toml_table_get(root, "ldt"), text));
	TEST_STR(text, "1979-05-27T07:32:05");
	TEST_CHECK(toml_type(toml_table_get(root, "ld")) == TOML_TYPE_LOCAL_DATE);
	TEST_CHECK(toml_format_datetime(toml_table_get(root, "ld"), text));
	TEST_STR(text, "2024-02-29");
	TEST_CHECK(toml_type(toml_table_get(root, "lt")) == TOML_TYPE_LOCAL_TIME);
	TEST_CHECK(toml_get_datetime(toml_table_get(root, "lt"), &dt) && dt.nanosecond == 123456789L);
	TEST_CHECK(toml_format_datetime(toml_table_get(root, "short"), text));
	TEST_STR(text, "07:32:00");
	TEST_CHECK(!toml_format_datetime(root, text) && text[0] == '\0');
	toml_free(root);

	TEST_CHECK(test_status("a = 2023-02-29") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 1900-02-29") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 2000-02-29") == TOML_OK);
	TEST_CHECK(test_status("a = 2000-04-31") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 2000-13-01") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 24:00:00") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 23:59:60") == TOML_OK);  /* leap second */
	TEST_CHECK(test_status("a = 23:59:61") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 1979-05-27T07:32:00+24:00") == TOML_ERROR_RANGE);
	TEST_CHECK(test_status("a = 1979-05-27T") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 1979-5-27") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 07:32.5") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 07:32:00.") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 07:32:00Z") == TOML_ERROR_SYNTAX);  /* times have no offset */
	TEST_CHECK(test_status("a = 1979-05-27 # date, then a comment") == TOML_OK);
}

static void test_toml_structure(void)
{
	TomlValue *root;
	TomlError error;
	int boolean;

	root = test_parse(
		"# comment\n"
		"title = \"x\"   # trailing comment\n"
		"site.\"google.com\" = true\n"
		"a . b . c = 1\n"
		"3.14 = 'pi'\n"
		"mixed = [1, 'two', [3.0], { four = 4 }, ]\n"
		"point = {\n  x = 1, # 1.1: newlines, comments\n  y.z = 2,\n}\n"
		"[server]\n"
		"port = 8080\n"
		"[[users]]\nname = \"a\"\n"
		"[users.extra]\nk = 1\n"
		"[[users]]\nname = \"b\"\n"
		"[ dotted . 'header' ]\nv = 1\n", &error);
	TEST_CHECK(root != NULL);
	TEST_CHECK(toml_get_boolean(toml_lookup(root, "site.\"google.com\""), &boolean) && boolean);
	TEST_CHECK(test_integer(root, "a.b.c", 1));
	TEST_HAS_STRING(root, "\"3\".\"14\"", "pi");
	TEST_CHECK(toml_array_count(toml_table_get(root, "mixed")) == 4);
	TEST_HAS_STRING(root, "mixed[1]", "two");
	TEST_CHECK(test_float_text(root, "mixed[2][0]", "3.0"));
	TEST_CHECK(test_integer(root, "mixed[3].four", 4));
	TEST_CHECK(test_integer(root, "point.y.z", 2));
	TEST_CHECK(test_integer(root, "server.port", 8080));
	TEST_CHECK(toml_array_count(toml_table_get(root, "users")) == 2);
	TEST_HAS_STRING(root, "users[1].name", "b");
	TEST_CHECK(test_integer(root, "users[0].extra.k", 1));
	TEST_CHECK(toml_lookup(root, "users[1].extra") == NULL);
	TEST_CHECK(test_integer(root, "dotted.header.v", 1));
	/* tables keep document order */
	TEST_STR(toml_table_key(root, 0, NULL), "title");
	TEST_STR(toml_table_key(root, 7, NULL), "users");
	toml_free(root);

	/* allowed: defining a parent table after its child, sub-tables of
	 * dotted-key tables, arrays of tables under dotted-key tables, dotted
	 * keys through implicitly created tables */
	TEST_CHECK(test_status("[a.b]\n[a]\n") == TOML_OK);
	TEST_CHECK(test_status("[a]\nb.c = 1\n[a.b.d]\n") == TOML_OK);
	TEST_CHECK(test_status("[fruit]\napple.color = 1\n[[fruit.apple.seeds]]\n") == TOML_OK);
	TEST_CHECK(test_status("[[a.b]]\n[a]\nc = 1\n") == TOML_OK);
	TEST_CHECK(test_status("[a.b.c]\n[a]\nb.d = 1\n") == TOML_OK);
	TEST_CHECK(test_status("[[a]]\n[a.b]\n[[a]]\n[a.b]\n") == TOML_OK);

	/* not allowed */
	TEST_CHECK(test_status("a = 1\na = 2\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("a = 1\n'a' = 2\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("[a]\n[a]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("[a.b]\n[a]\n[a]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("a.b = 1\n[a]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("[a]\nb.c = 1\n[a.b]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("[a.b]\n[a]\nb.c = 1\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("[a.b.c]\n[a]\nb.d = 1\n[a.b]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("a = {b = 1}\na.c = 2\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("a = {b = 1}\n[a.c]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("a = {b = {}, b.c = 1}\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("a = []\n[[a]]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("[a]\n[[a]]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("[[a]]\n[a]\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("a = 1\na.b = 2\n") == TOML_ERROR_DUPLICATE);
	TEST_CHECK(test_status("[[a.b]]\n[a]\nb.c = 1\n") == TOML_ERROR_DUPLICATE);

	/* syntax */
	TEST_CHECK(test_status("a = 1 b = 2\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("= 1\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a =\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a b = 1\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a. = 1\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("[]\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("[a] b = 1\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("[[a]\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("[ [a]]\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = [1,,2]\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = [,]\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = [1 2]\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = {,}\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = {b = 1,,}\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = {b\n= 1}\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = 1\r\n") == TOML_OK);
	TEST_CHECK(test_status("a = 1\r") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("# comment\r") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("# comment with \001\n") == TOML_ERROR_SYNTAX);
	TEST_CHECK(test_status("a = \"x\" # caf\xc3\xa9 is fine\n") == TOML_OK);
}

static void test_toml_errors(void)
{
	/* positions are 1-based; columns count characters, not bytes */
	test_error_at("a = 1\nb = \n", TOML_ERROR_SYNTAX, 2, 5);
	test_error_at("a = 1\n\n  a = 2", TOML_ERROR_DUPLICATE, 3, 3);
	test_error_at("k = \"\xc3\xa9\" x\n", TOML_ERROR_SYNTAX, 1, 9);
	test_error_at("\xef\xbb\xbf=1", TOML_ERROR_SYNTAX, 1, 1);
	test_error_at("a = 1\nb = 99999999999999999999\n", TOML_ERROR_RANGE, 2, 5);
	test_error_at("[a]\n[a]\n", TOML_ERROR_DUPLICATE, 2, 1);
	test_error_at("a = [\n1,\n2\n", TOML_ERROR_SYNTAX, 1, 5);

	/* UTF-8 is checked everywhere, even in comments */
	TEST_CHECK(test_status("\xef\xbb\xbf" "a = 1") == TOML_OK);
	TEST_CHECK(test_status("a = 1 \xef\xbb\xbf") == TOML_ERROR_SYNTAX);
	test_error_at("# \xc0\x80\n", TOML_ERROR_ENCODING, 1, 3);            /* overlong */
	TEST_CHECK(test_status("a = \"\xed\xa0\x80\"") == TOML_ERROR_ENCODING);  /* surrogate */
	TEST_CHECK(test_status("a = \"\xf4\x90\x80\x80\"") == TOML_ERROR_ENCODING);
	TEST_CHECK(test_status("a = \"\xe2\x82\"") == TOML_ERROR_ENCODING);
	TEST_CHECK(test_status("a = \"\xff\"") == TOML_ERROR_ENCODING);
	TEST_CHECK(test_status("a = \"\xf0\x9f\x98\x80\"") == TOML_OK);
}

#define TEST_DEEP 140
#define TEST_KEYS 2000

static void test_toml_limits(void)
{
	char text[4 * TEST_DEEP + 16], key[32];
	TomlValue *root;
	TomlError error;
	size_t used;
	int i, depth;

	/* TOML_MAX_DEPTH nested arrays parse; one more does not. The root is
	 * depth 0 and `a` is depth 1, so the innermost array is 1 + nesting - 1. */
	for(depth = TOML_MAX_DEPTH; depth <= TOML_MAX_DEPTH + 1; depth++)
	{
		used = 0;
		memcpy(text, "a = ", 4);
		used = 4;
		for(i = 0; i < depth; i++)
			text[used++] = '[';
		for(i = 0; i < depth; i++)
			text[used++] = ']';
		root = toml_parse(text, used, &error);
		TEST_CHECK((root != NULL) == (depth == TOML_MAX_DEPTH));
		TEST_CHECK(depth == TOML_MAX_DEPTH || error.status == TOML_ERROR_DEPTH);
		toml_free(root);
	}
	/* the same limit applies to dotted keys and headers */
	used = 0;
	for(i = 0; i < TEST_DEEP; i++)
	{
		text[used++] = 'k';
		text[used++] = '.';
	}
	text[used++] = 'v';
	memcpy(text + used, " = 1", 4);
	used += 4;
	root = toml_parse(text, used, &error);
	TEST_CHECK(root == NULL && error.status == TOML_ERROR_DEPTH);
	text[0] = '[';
	used = 1;
	for(i = 0; i < TEST_DEEP; i++)
	{
		text[used++] = 'k';
		text[used++] = '.';
	}
	memcpy(text + used, "v]\n", 3);
	used += 3;
	root = toml_parse(text, used, &error);
	TEST_CHECK(root == NULL && error.status == TOML_ERROR_DEPTH);

	/* large tables: every key is found, and duplicates are still caught
	 * once the table has a hash index */
	{
		static char big[TEST_KEYS * 16 + 32];

		used = 0;
		for(i = 0; i < TEST_KEYS; i++)
		{
			sprintf(big + used, "key%d = %d\n", i, i);
			used += strlen(big + used);
		}
		root = toml_parse(big, used, &error);
		TEST_CHECK(root != NULL && toml_table_count(root) == TEST_KEYS);
		for(i = 0; i < TEST_KEYS; i += 37)
		{
			sprintf(key, "key%d", i);
			TEST_CHECK(test_integer(root, key, i));
		}
		TEST_CHECK(toml_table_get(root, "key") == NULL);
		toml_free(root);
		sprintf(big + used, "key1234 = 0\n");
		TEST_CHECK(test_status(big) == TOML_ERROR_DUPLICATE);
	}
}

static void test_toml_lookup(void)
{
	TomlValue *root;
	TomlError error;

	root = test_parse(
		"a.b = 1\n"
		"\"x.y\".z = 2\n"
		"arr = [[10, 11], [20]]\n"
		"[[t]]\nn = 'first'\n", &error);
	TEST_CHECK(toml_lookup(root, "") == root);
	TEST_CHECK(test_integer(root, "a.b", 1));
	TEST_CHECK(test_integer(root, " a . b ", 1));
	TEST_CHECK(test_integer(root, "\"x.y\".z", 2));
	TEST_CHECK(test_integer(root, "'x.y'.z", 2));
	TEST_CHECK(test_integer(root, "arr[0][1]", 11));
	TEST_CHECK(test_integer(root, "arr [1] [0]", 20));
	TEST_HAS_STRING(root, "t[0].n", "first");
	TEST_CHECK(toml_lookup(root, "arr[2]") == NULL);
	TEST_CHECK(toml_lookup(root, "a.b.c") == NULL);
	TEST_CHECK(toml_lookup(root, "missing") == NULL);
	/* malformed paths */
	TEST_CHECK(toml_lookup(root, "a..b") == NULL);
	TEST_CHECK(toml_lookup(root, "a.") == NULL);
	TEST_CHECK(toml_lookup(root, "a b") == NULL);
	TEST_CHECK(toml_lookup(root, "arr[") == NULL);
	TEST_CHECK(toml_lookup(root, "arr[0") == NULL);
	TEST_CHECK(toml_lookup(root, "arr[x]") == NULL);
	TEST_CHECK(toml_lookup(root, "arr.[0]") == NULL);
	TEST_CHECK(toml_lookup(root, "arr[99999999999999999999999]") == NULL);
	TEST_CHECK(toml_lookup(root, "\"open") == NULL);
	toml_free(root);
}

static void test_toml_format(void)
{
	char text[TOML_FORMAT_SIZE];

	toml_format_integer(0, text);
	TEST_STR(text, "0");
	toml_format_integer(-42, text);
	TEST_STR(text, "-42");
	toml_format_integer(TOML_INT64_MIN, text);
	TEST_STR(text, "-9223372036854775808");
	toml_format_integer(TOML_INT64_MAX, text);
	TEST_STR(text, "9223372036854775807");
	toml_format_float(1.0, text);
	TEST_STR(text, "1.0");
	toml_format_float(100.0, text);
	TEST_STR(text, "100.0");
	toml_format_float(123.456, text);
	TEST_STR(text, "123.456");
	toml_format_float(0.0001, text);
	TEST_STR(text, "0.0001");
	toml_format_float(0.00001, text);
	TEST_STR(text, "1e-05");
	toml_format_float(1e15, text);
	TEST_STR(text, "1000000000000000.0");
	toml_format_float(-1.5e300, text);
	TEST_STR(text, "-1.5e+300");
	toml_format_float(1.0 / 3.0, text);
	TEST_STR(text, "0.3333333333333333");
	toml_format_float(2.0 / 3.0, text);
	TEST_STR(text, "0.6666666666666666");
	toml_format_float(0.1 + 0.2, text);
	TEST_STR(text, "0.30000000000000004");
}

static void test_toml_stream(void)
{
	TomlValue *root;
	TomlError error;
	FILE *file;

	file = tmpfile();
	TEST_CHECK(file != NULL);
	if(file != NULL)
	{
		fputs("[server]\nport = 9000\n", file);
		rewind(file);
		root = toml_parse_stream(file, &error);
		TEST_CHECK(test_integer(root, "server.port", 9000));
		toml_free(root);
		fclose(file);
	}
	root = toml_parse_file("/nonexistent/dir/file.toml", &error);
	TEST_CHECK(root == NULL && error.status == TOML_ERROR_IO && error.line == 0);
}

void test_suite_toml(void)
{
	test_toml_api_contract();
	test_toml_strings();
	test_toml_numbers();
	test_toml_datetimes();
	test_toml_structure();
	test_toml_errors();
	test_toml_limits();
	test_toml_lookup();
	test_toml_format();
	test_toml_stream();
}
