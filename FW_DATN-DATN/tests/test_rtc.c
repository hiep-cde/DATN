#include "test_common.h"
#include "../DoAn/Core/Libraries/RTC_Lib/RTC_Lib.c"

extern int stub_rtc_hw_ready;

void run_rtc_tests(void) {
    /* 1. Unix <-> DateTime roundtrips (epoch, leap day, current date) */
    RTC_DateTime_t dt = {.year = 2024U, .month = 2U, .day = 29U, .hour = 23U, .minute = 59U, .second = 59U};
    uint32_t ts = RTC_Lib_DateTimeToUnix(&dt);
    RTC_DateTime_t back = {0};
    RTC_Lib_UnixToDateTime(ts, &back);
    TEST_ASSERT(back.year == 2024U && back.month == 2U && back.day == 29U &&
                back.hour == 23U && back.minute == 59U && back.second == 59U);

    dt = (RTC_DateTime_t){.year = 2026U, .month = 12U, .day = 10U, .hour = 10U, .minute = 30U, .second = 45U};
    ts = RTC_Lib_DateTimeToUnix(&dt);
    RTC_Lib_UnixToDateTime(ts, &back);
    TEST_ASSERT(back.year == 2026U && back.month == 12U && back.day == 10U &&
                back.hour == 10U && back.minute == 30U && back.second == 45U);

    /* 2. 0xFFFFFFFF max 32-bit Unix time = 2106-02-07 06:28:15 UTC (bounds loop check) */
    RTC_Lib_UnixToDateTime(0xFFFFFFFFUL, &back);
    TEST_ASSERT(back.year == 2106U && back.month == 2U && back.day == 7U);

    /* 3. Safe CNTH/CNTL read & warm-boot LSE initialization */
    stub_rtc.CRL = RTC_CRL_RTOFF | RTC_CRL_RSF;
    stub_rtc.CNTH = 0x6938U;
    stub_rtc.CNTL = 0x1234U;
    TEST_ASSERT(RTC_Lib_GetUnixTime() == 0x69381234UL);

    stub_rtc_hw_ready = 1;
    stub_bkp.DR1 = RTC_BKP_MAGIC_KEY;
    stub_rcc.BDCR = RCC_BDCR_RTCEN | RCC_RTCCLKSOURCE_LSE;
    stub_lse_ready = 1;
    TEST_ASSERT(RTC_Lib_Init());

    /* 4. GPS -> UTC RTC sync stores UTC epoch from local UTC+7 clock */
    stub_rtc.CNTH = 0U;
    stub_rtc.CNTL = 0U;
    TEST_ASSERT(RTC_Lib_SyncFromGPS(2026U, 12U, 10U, 17U, 0U, 0U, -7));
    uint32_t expected_utc = RTC_Lib_DateTimeToUnix(&(RTC_DateTime_t){2026U, 12U, 10U, 10U, 0U, 0U});
    TEST_ASSERT(RTC_Lib_GetUnixTime() == expected_utc);
    stub_rtc_hw_ready = 0;
}
