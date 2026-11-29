/*
 * test_str.c - buffers, string lists and path helpers.
 */
#include "test.h"
#include "../src/ps_str.h"

static void test_buf_append(void)
{
	PsBuf buf;
	int i;

	ps_buf_init(&buf);
	TEST_STR(ps_buf_str(&buf), "");
	ps_buf_append_str(&buf, "abc");
	ps_buf_append_char(&buf, '-');
	ps_buf_append(&buf, "xyz", 2);
	TEST_STR(ps_buf_str(&buf), "abc-xy");
	TEST_CHECK(buf.length == 6);
	ps_buf_clear(&buf);
	TEST_STR(ps_buf_str(&buf), "");
	for(i = 0; i < 1000; i++)
		ps_buf_append_str(&buf, "0123456789");
	TEST_CHECK(buf.length == 10000);
	TEST_CHECK(ps_buf_status(&buf) == PS_OK);
	ps_buf_free(&buf);
}

static void test_buf_numbers(void)
{
	PsBuf buf;

	ps_buf_init(&buf);
	ps_buf_append_u64(&buf, 0);
	ps_buf_append_char(&buf, ' ');
	ps_buf_append_u64(&buf, ~(ps_u64)0);
	ps_buf_append_char(&buf, ' ');
	ps_buf_append_i64(&buf, (ps_i64)-1 - (ps_i64)(~(ps_u64)0 >> 1));
	ps_buf_append_char(&buf, ' ');
	ps_buf_append_i64(&buf, 42);
	ps_buf_append_char(&buf, ' ');
	ps_buf_append_u64_padded(&buf, 7, 3);
	TEST_STR(ps_buf_str(&buf), "0 18446744073709551615 -9223372036854775808 42 007");
	ps_buf_free(&buf);
}

static void test_strlist(void)
{
	PsStrList list;

	ps_strlist_init(&list);
	TEST_CHECK(ps_strlist_push(&list, "pear") == PS_OK);
	TEST_CHECK(ps_strlist_push(&list, "Apple") == PS_OK);
	TEST_CHECK(ps_strlist_push(&list, "apple") == PS_OK);
	ps_strlist_sort(&list);
	TEST_CHECK(list.count == 3);
	TEST_STR(list.items[0], "Apple");
	TEST_STR(list.items[1], "apple");
	TEST_STR(list.items[2], "pear");
	ps_strlist_free(&list);
	TEST_CHECK(list.count == 0);
}

static void test_paths(void)
{
	char out[16];

	TEST_CHECK(ps_path_join(out, 16, "a/b", "c") == PS_OK);
	TEST_STR(out, "a/b/c");
	TEST_CHECK(ps_path_join(out, 16, "a/b/", "c") == PS_OK);
	TEST_STR(out, "a/b/c");
	TEST_CHECK(ps_path_join(out, 16, "", "c") == PS_OK);
	TEST_STR(out, "c");
	TEST_CHECK(ps_path_join(out, 6, "abc", "de") == PS_ERR_TOO_LONG);
	TEST_STR(out, "");
	TEST_CHECK(ps_path_join(out, 7, "abc", "de") == PS_OK);
	TEST_STR(ps_path_basename("/x/y/file.whl"), "file.whl");
	TEST_STR(ps_path_basename("file.whl"), "file.whl");
	TEST_CHECK(ps_str_copy(out, 4, "abcd") == PS_ERR_TOO_LONG);
	TEST_CHECK(ps_str_copy(out, 5, "abcd") == PS_OK);
	TEST_CHECK(ps_str_has_suffix("x.tar.gz", ".tar.gz"));
	TEST_CHECK(!ps_str_has_suffix("gz", ".tar.gz"));
	TEST_CHECK(ps_str_equal_nocase("Accept", "aCCEPT"));
	TEST_CHECK(!ps_str_equal_nocase("Accept", "Accep"));
}

void test_suite_str(void)
{
	test_buf_append();
	test_buf_numbers();
	test_strlist();
	test_paths();
}
