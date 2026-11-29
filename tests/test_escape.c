/*
 * test_escape.c - HTML, JSON and URL escaping.
 */
#include "test.h"
#include "../src/ps_escape.h"

static void test_html(void)
{
	PsBuf buf;

	ps_buf_init(&buf);
	ps_escape_html(&buf, ">=3.8, <4 & 'x' \"y\"");
	TEST_STR(ps_buf_str(&buf), "&gt;=3.8, &lt;4 &amp; &#39;x&#39; &quot;y&quot;");
	ps_buf_clear(&buf);
	ps_escape_html(&buf, "plain");
	TEST_STR(ps_buf_str(&buf), "plain");
	ps_buf_free(&buf);
}

static void test_json(void)
{
	PsBuf buf;

	ps_buf_init(&buf);
	ps_escape_json(&buf, "a\"b\\c\nd\x01" "e\xc3\xa9");
	TEST_STR(ps_buf_str(&buf), "\"a\\\"b\\\\c\\nd\\u0001e\xc3\xa9\"");
	ps_buf_free(&buf);
}

static void test_url(void)
{
	PsBuf buf;

	ps_buf_init(&buf);
	ps_escape_url_component(&buf, "pkg-1.0+local_x~.tar.gz");
	TEST_STR(ps_buf_str(&buf), "pkg-1.0%2Blocal_x~.tar.gz");
	ps_buf_clear(&buf);
	ps_escape_url_component(&buf, "a b/\"<");
	TEST_STR(ps_buf_str(&buf), "a%20b%2F%22%3C");

	ps_buf_clear(&buf);
	TEST_CHECK(ps_unescape_url(&buf, "pkg-1.0%2blocal%2F", 18) == PS_OK);
	TEST_STR(ps_buf_str(&buf), "pkg-1.0+local/");
	ps_buf_clear(&buf);
	TEST_CHECK(ps_unescape_url(&buf, "a+b", 3) == PS_OK);
	TEST_STR(ps_buf_str(&buf), "a+b");
	ps_buf_clear(&buf);
	TEST_CHECK(ps_unescape_url(&buf, "bad%2", 5) == PS_ERR_INVALID);
	ps_buf_clear(&buf);
	TEST_CHECK(ps_unescape_url(&buf, "bad%zz", 6) == PS_ERR_INVALID);
	ps_buf_clear(&buf);
	TEST_CHECK(ps_unescape_url(&buf, "nul%00", 6) == PS_ERR_INVALID);
	ps_buf_free(&buf);
}

void test_suite_escape(void)
{
	test_html();
	test_json();
	test_url();
}
