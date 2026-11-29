/*
 * test.h - a minimal unit test harness.
 *
 * Each suite is a function that calls the TEST_* macros; test_main.c runs
 * them all and exits non-zero if any check failed.
 */
#ifndef TEST_H
#define TEST_H

#define TEST_CHECK(condition) test_check((condition) ? 1 : 0, #condition, __FILE__, __LINE__)
#define TEST_STR(actual, expected) test_check_str((actual), (expected), __FILE__, __LINE__)

extern void test_check(int ok, const char *expression, const char *file, int line);
extern void test_check_str(const char *actual, const char *expected, const char *file, int line);

extern void test_suite_str(void);
extern void test_suite_name(void);
extern void test_suite_dist(void);
extern void test_suite_sha256(void);
extern void test_suite_escape(void);
extern void test_suite_index(void);
extern void test_suite_toml(void);

#endif
