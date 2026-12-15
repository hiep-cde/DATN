
/**
 * @file    RTC_Lib.c
 * @brief   Hỗ trợ đọc/ghi RTC STM32F1, tính toán Unix time và quản lý RTC Alarm.
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#include "RTC_Lib.h"
#include <stdio.h>

#define RTC_BKP_MAGIC_KEY   0xA5A5U
#define SECONDS_PER_DAY     86400UL
#define SECONDS_PER_HOUR    3600UL
#define SECONDS_PER_MINUTE  60UL

/* Số ngày trong từng tháng (năm không nhuận) */
static const uint8_t days_in_month[] = {
    31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
};

static inline bool IsLeapYear(uint16_t year) {
    return ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0));
}

static bool RTC_WaitForLastTask(void) {
    uint32_t t0 = HAL_GetTick();
    uint32_t spin = 0U;
    while ((RTC->CRL & RTC_CRL_RTOFF) == 0U) {
        if (((HAL_GetTick() - t0) > 1000U) || (++spin > 1000000U)) return false;
    }
    return true;
}

static bool RTC_EnterConfigMode(void) {
    if (!RTC_WaitForLastTask()) return false;
    RTC->CRL |= RTC_CRL_CNF;
    return true;
}

static bool RTC_ExitConfigMode(void) {
    RTC->CRL &= ~RTC_CRL_CNF;
    return RTC_WaitForLastTask();
}

bool RTC_Lib_Init(void) {
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_RCC_BKP_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();

    /* Kích hoạt ngắt NVIC cho RTC Alarm (EXTI Line 17) trên mỗi lần khởi động/Reset MCU */
    HAL_NVIC_SetPriority(RTC_Alarm_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(RTC_Alarm_IRQn);

    uint32_t rtc_src = (RCC->BDCR & RCC_BDCR_RTCSEL);
    bool     rtc_en  = ((RCC->BDCR & RCC_BDCR_RTCEN) != 0U);

    /* Kiểm tra nếu RTC đã được khởi tạo trước đó và nguồn clock vẫn hoạt động hợp lệ */
    if ((BKP->DR1 == RTC_BKP_MAGIC_KEY) && rtc_en && (rtc_src != RCC_RTCCLKSOURCE_NO_CLK)) {
        bool clk_ok = false;

        if (rtc_src == RCC_RTCCLKSOURCE_LSI) {
            /* LSI nằm trong miền VDD nên TẮT mỗi lần MCU Reset -> BẮT BUỘC bật lại trên mọi lần boot */
            __HAL_RCC_LSI_ENABLE();
            uint32_t t0 = HAL_GetTick();
            while (__HAL_RCC_GET_FLAG(RCC_FLAG_LSIRDY) == RESET) {
                IWDG->KR = 0xAAAAU;
                if ((HAL_GetTick() - t0) > 100U) break;
            }
            clk_ok = (__HAL_RCC_GET_FLAG(RCC_FLAG_LSIRDY) != RESET);
        } else if (rtc_src == RCC_RTCCLKSOURCE_LSE) {
            uint32_t t0 = HAL_GetTick();
            while (__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY) == RESET) {
                IWDG->KR = 0xAAAAU;
                if ((HAL_GetTick() - t0) > 1500U) break;
            }
            clk_ok = (__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY) != RESET);
        }

        if (clk_ok) {
            RTC->CRL &= ~RTC_CRL_ALRF;
            EXTI->PR = EXTI_PR_PR17;
            HAL_NVIC_ClearPendingIRQ(RTC_Alarm_IRQn);
            return RTC_Lib_SyncAfterStopWake();
        }
    }

    /* Khởi tạo mới hoàn toàn (hoặc phục hồi khi nguồn clock cũ bị hỏng) */
    __HAL_RCC_LSI_ENABLE();
    uint32_t t_lsi = HAL_GetTick();
    while (__HAL_RCC_GET_FLAG(RCC_FLAG_LSIRDY) == RESET) {
        if ((HAL_GetTick() - t_lsi) > 100U) break;
    }

    /* Thử bật LSE tối đa 1500ms xem mạch có hàn thạch anh 32.768kHz ngoài hay không */
    __HAL_RCC_LSE_CONFIG(RCC_LSE_ON);
    uint32_t t_lse = HAL_GetTick();
    while (__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY) == RESET) {
        IWDG->KR = 0xAAAAU;
        if ((HAL_GetTick() - t_lse) > 1500U) break;
    }

    bool use_lse = (__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY) != RESET);
    if (!use_lse) {
        __HAL_RCC_LSE_CONFIG(RCC_LSE_OFF);
        if (__HAL_RCC_GET_FLAG(RCC_FLAG_LSIRDY) == RESET) return false;
    }

    RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};
    PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_RTC;
    PeriphClkInit.RTCClockSelection    = use_lse ? RCC_RTCCLKSOURCE_LSE : RCC_RTCCLKSOURCE_LSI;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK) return false;

    __HAL_RCC_RTC_ENABLE();
    if (!RTC_Lib_SyncAfterStopWake()) return false;

    /* Đặt bộ chia Prescaler cho tần số 1Hz (1 giây tăng 1 lần) */
    if (!RTC_EnterConfigMode()) return false;
    RTC->PRLH = 0U;
    RTC->PRLL = use_lse ? 32767U : 39999U;
    if (!RTC_ExitConfigMode()) return false;

    RTC->CRL &= ~RTC_CRL_ALRF;
    EXTI->PR = EXTI_PR_PR17;
    HAL_NVIC_ClearPendingIRQ(RTC_Alarm_IRQn);

    /* Ghi magic key để đánh dấu đã cấu hình Prescaler & Backup */
    BKP->DR1 = RTC_BKP_MAGIC_KEY;

    return true;
}

/**
 * @brief Trình phục vụ ngắt RTC Alarm (Wakeup từ Stop Mode)
 */
void RTC_Alarm_IRQHandler(void) {
    if (RTC->CRL & RTC_CRL_ALRF) {
        RTC->CRL &= ~RTC_CRL_ALRF;
    }
    if (EXTI->PR & EXTI_PR_PR17) {
        EXTI->PR = EXTI_PR_PR17;
    }
}

uint32_t RTC_Lib_GetUnixTime(void) {
    uint32_t high1, high2, low;
    /* Đọc an toàn chống tràn giữa thanh ghi cao và thấp */
    do {
        high1 = RTC->CNTH;
        low   = RTC->CNTL;
        high2 = RTC->CNTH;
    } while (high1 != high2);

    return ((high1 << 16) | low);
}

bool RTC_Lib_SetUnixTime(uint32_t unix_time) {
    HAL_PWR_EnableBkUpAccess();
    if (!RTC_EnterConfigMode()) return false;
    RTC->CNTH = (unix_time >> 16) & 0xFFFFU;
    RTC->CNTL = unix_time & 0xFFFFU;
    return RTC_ExitConfigMode();
}

uint32_t RTC_Lib_DateTimeToUnix(const RTC_DateTime_t *dt) {
    if (dt == NULL || dt->year < 1970) return 0;

    uint32_t days = 0;
    for (uint16_t y = 1970; y < dt->year; y++) {
        days += IsLeapYear(y) ? 366 : 365;
    }

    for (uint8_t m = 1; m < dt->month; m++) {
        days += days_in_month[m - 1];
        if (m == 2 && IsLeapYear(dt->year)) {
            days++;
        }
    }

    days += (dt->day - 1);

    uint32_t seconds = days * SECONDS_PER_DAY;
    seconds += dt->hour * SECONDS_PER_HOUR;
    seconds += dt->minute * SECONDS_PER_MINUTE;
    seconds += dt->second;

    return seconds;
}

void RTC_Lib_UnixToDateTime(uint32_t unix_time, RTC_DateTime_t *dt) {
    if (dt == NULL) return;

    uint32_t remaining = unix_time;
    dt->second = remaining % 60;
    remaining /= 60;
    dt->minute = remaining % 60;
    remaining /= 60;
    dt->hour = remaining % 24;
    uint32_t days = remaining / 24;

    uint16_t year = 1970;
    /* BUG #6 FIX: Gioi han vong lap de tranh loop vo han khi unix_time = 0xFFFFFFFF.
     * Gioi han nam <= 2200 la du lon cho ung dung thuc te, chu ky < 10us. */
    while (year < 2200U) {
        uint32_t days_in_this_year = IsLeapYear(year) ? 366UL : 365UL;
        if (days < days_in_this_year) break;
        days -= days_in_this_year;
        year++;
    }
    dt->year = year;

    uint8_t month = 1;
    /* BUG #6 FIX: Gioi han month <= 12 de tranh truy cap ngoai mang days_in_month[12]
     * va loop vo han khi du lieu unix_time bi hong. */
    while (month <= 12U) {
        uint8_t dim = days_in_month[month - 1];
        if (month == 2U && IsLeapYear(year)) dim++;
        if (days < (uint32_t)dim) break;
        days -= (uint32_t)dim;
        month++;
    }
    if (month > 12U) { month = 12U; } /* Fail-safe: khong bao gio xay ra khi du lieu hop le */
    dt->month = month;
    dt->day   = (uint8_t)(days + 1);
}

void RTC_Lib_FormatDateTime(uint32_t unix_time, char *buf, size_t max_len) {
    if (buf == NULL || max_len < 20) return;

    RTC_DateTime_t dt;
    RTC_Lib_UnixToDateTime(unix_time, &dt);
    snprintf(buf, max_len, "%02u/%02u/%04u %02u:%02u:%02u",
             dt.day, dt.month, dt.year, dt.hour, dt.minute, dt.second);
}

bool RTC_Lib_SetAlarmAtUnix(uint32_t alarm_time) {
    HAL_PWR_EnableBkUpAccess();

    if (!RTC_EnterConfigMode()) return false;
    RTC->ALRH = (alarm_time >> 16) & 0xFFFFU;
    RTC->ALRL = alarm_time & 0xFFFFU;
    RTC->CRH |= RTC_CRH_ALRIE;
    if (!RTC_ExitConfigMode()) return false;

    /* Xóa cờ Alarm SAU khi nạp xong ALR để đảm bảo có sườn lên 0 -> 1 trên EXTI17 khi hết giờ */
    RTC->CRL &= ~RTC_CRL_ALRF;

    /* Cấu hình EXTI Line 17 (kết nối nội bộ với RTC Alarm) để đánh thức vi điều khiển từ Stop Mode */
    EXTI->IMR |= EXTI_IMR_MR17;
    EXTI->EMR |= EXTI_EMR_MR17;
    EXTI->RTSR |= EXTI_RTSR_TR17; // Kích hoạt sườn lên
    EXTI->PR = EXTI_PR_PR17;      // Xóa cờ chờ nếu có
    HAL_NVIC_ClearPendingIRQ(RTC_Alarm_IRQn);
    return true;
}

bool RTC_Lib_SyncAfterStopWake(void) {
    HAL_PWR_EnableBkUpAccess();
    if (!RTC_WaitForLastTask()) return false;
    RTC->CRL &= ~RTC_CRL_RSF;

    uint32_t t0 = HAL_GetTick();
    uint32_t spin = 0U;
    while ((RTC->CRL & RTC_CRL_RSF) == 0U) {
        if (((HAL_GetTick() - t0) > 50U) || (++spin > 250000U)) {
            return false;
        }
    }
    return true;
}

bool RTC_Lib_SyncFromGPS(uint16_t year, uint8_t month, uint8_t day,
                         uint8_t hour, uint8_t minute, uint8_t second,
                         int8_t timezone_offset) {
    if (year < 2024 || month < 1 || month > 12 || day < 1 || day > 31) {
        return false;
    }

    RTC_DateTime_t dt = {
        .year   = year,
        .month  = month,
        .day    = day,
        .hour   = hour,
        .minute = minute,
        .second = second
    };

    uint32_t gps_unix = RTC_Lib_DateTimeToUnix(&dt);
    /* Cộng/trừ bù múi giờ để RTC luôn lưu chuẩn UTC Unix Epoch (ThingsBoard "ts" yêu cầu UTC) */
    if (timezone_offset > 0) {
        gps_unix += (uint32_t)timezone_offset * SECONDS_PER_HOUR;
    } else if (timezone_offset < 0) {
        uint32_t sub_sec = (uint32_t)(-timezone_offset) * SECONDS_PER_HOUR;
        if (gps_unix < sub_sec) {
            return false;
        }
        gps_unix -= sub_sec;
    }

    uint32_t current_unix = RTC_Lib_GetUnixTime();
    uint32_t abs_diff = (gps_unix >= current_unix) ? (gps_unix - current_unix) : (current_unix - gps_unix);

    /* Chỉ cập nhật nếu lệch quá 10 giây hoặc RTC chưa khởi tạo đúng mốc thời gian */
    if (abs_diff > 10UL || current_unix < 1704067200UL) { // 1704067200 = 01/01/2024
        return RTC_Lib_SetUnixTime(gps_unix);
    }
    return false;
}
