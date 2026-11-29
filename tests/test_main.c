/*
 * test_main.c - runs every unit test suite.
 */
#include <stdio.h>
#include <string.h>

#include "test.h"

static unsigned long test_checks = 0;
static unsigned long test_failures = 0;

void test_check(int ok, const char *expression, const char *file, int line)
{
	test_checks++;
	if(ok)
		return;
	test_failures++;
	fprintf(stderr, "%s:%d: check failed: %s\n", file, line, expression);
}

void test_check_str(const char *actual, const char *expected, const char *file, int line)
{
	test_checks++;
	if(actual != NULL && strcmp(actual, expected) == 0)
		return;
	test_failures++;
	fprintf(stderr, "%s:%d: strings differ\n  expected: \"%s\"\n  actual:   \"%s\"\n",
		file, line, expected, actual != NULL ? actual : "(null)");
}

int main(void)
{
	test_suite_str();
	test_suite_name();
	test_suite_dist();
	test_suite_sha256();
	test_suite_escape();
	test_suite_index();
	test_suite_toml();
	printf("%lu checks, %lu failed\n", test_checks, test_failures);
	return test_failures == 0 ? 0 : 1;
}
