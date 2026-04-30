#ifndef __TEST_UTIL_H__
#define __TEST_UTIL_H__

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int g_test_failures;
extern int g_test_count;

#define TEST_FAIL(fmt, ...) do { \
    fprintf(stderr, "\n  FAIL %s:%d: " fmt "\n", __FILE__, __LINE__, ##__VA_ARGS__); \
    g_test_failures++; \
} while (0)

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) TEST_FAIL("expected true: %s", #cond); \
} while (0)

#define ASSERT_EQ_INT(got, want) do { \
    long long _g = (long long)(got), _w = (long long)(want); \
    if (_g != _w) TEST_FAIL("%s: got %lld, want %lld", #got, _g, _w); \
} while (0)

#define ASSERT_EQ_STR(got, want) do { \
    const char *_g = (got), *_w = (want); \
    if (!_g || !_w || strcmp(_g, _w) != 0) \
        TEST_FAIL("%s: got \"%s\", want \"%s\"", #got, _g ? _g : "(null)", _w); \
} while (0)

#define ASSERT_NULL(got) do { \
    if ((got) != NULL) TEST_FAIL("%s: expected NULL", #got); \
} while (0)

#define ASSERT_NOT_NULL(got) do { \
    if ((got) == NULL) TEST_FAIL("%s: expected non-NULL", #got); \
} while (0)

#define RUN_TEST(fn) do { \
    g_test_count++; \
    int _before = g_test_failures; \
    printf("  %-48s ", #fn); fflush(stdout); \
    fn(); \
    printf("%s\n", g_test_failures == _before ? "ok" : "FAIL"); \
} while (0)

#endif /* __TEST_UTIL_H__ */
