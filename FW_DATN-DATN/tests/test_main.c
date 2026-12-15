#include "test_common.h"

int g_tests_run = 0;
int g_tests_failed = 0;

int main(void) {
    run_shared_tests();
    run_gps_tests();
    run_sem225_tests();
    run_rtc_tests();
    run_thingsboard_tests();

    printf("Host unit tests: %d assertions run, %d failed\n", g_tests_run, g_tests_failed);
    return (g_tests_failed == 0) ? 0 : 1;
}
