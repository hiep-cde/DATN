#ifndef TEST_COMMON_H
#define TEST_COMMON_H

#include <math.h>
#include <stdio.h>

extern int g_tests_run;
extern int g_tests_failed;

#define TEST_ASSERT(cond) do { \
    g_tests_run++; \
    if (!(cond)) { \
        g_tests_failed++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define TEST_ASSERT_NEAR(actual, expected, eps) do { \
    double _a = (double)(actual); \
    double _e = (double)(expected); \
    TEST_ASSERT(fabs(_a - _e) <= (double)(eps)); \
} while (0)

void run_shared_tests(void);
void run_gps_tests(void);
void run_sem225_tests(void);
void run_rtc_tests(void);
void run_thingsboard_tests(void);

#endif /* TEST_COMMON_H */
