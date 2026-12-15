/**
 * @file    RTC_Lib.h
 * @brief   Thư viện quản lý thời gian thực RTC (STM32F1), Unix timestamp và đồng bộ GPS.
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#ifndef LIBRARIES_RTC_LIB_RTC_LIB_H_
#define LIBRARIES_RTC_LIB_RTC_LIB_H_

#include "stm32f1xx_hal.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
} RTC_DateTime_t;

/**
 * @brief  Khởi tạo ngoại vi RTC phần cứng trên STM32F1 (LSE 32.768kHz hoặc LSI 40kHz fallback).
 * @return true nếu RTC hoạt động bình thường, false nếu lỗi clock/thạch anh.
 */
bool RTC_Lib_Init(void);

/**
 * @brief  Lấy thời gian Unix timestamp hiện tại (giây tính từ 01/01/1970).
 */
uint32_t RTC_Lib_GetUnixTime(void);

/**
 * @brief  Cài đặt thời gian Unix timestamp vào thanh ghi RTC counter.
 */
bool RTC_Lib_SetUnixTime(uint32_t unix_time);

/**
 * @brief  Đổi ngày giờ thành Unix timestamp.
 */
uint32_t RTC_Lib_DateTimeToUnix(const RTC_DateTime_t *dt);

/**
 * @brief  Đổi Unix timestamp sang cấu trúc ngày giờ.
 */
void RTC_Lib_UnixToDateTime(uint32_t unix_time, RTC_DateTime_t *dt);

/**
 * @brief  Định dạng thời gian ra chuỗi "dd/mm/yyyy hh:mm:ss".
 */
void RTC_Lib_FormatDateTime(uint32_t unix_time, char *buf, size_t max_len);

/**
 * @brief  Đặt báo thức RTC Alarm tại mốc Unix timestamp tuyệt đối.
 */
bool RTC_Lib_SetAlarmAtUnix(uint32_t alarm_time);

/**
 * @brief  Đồng bộ lại thanh ghi bóng (RSF) của RTC ngay sau khi MCU thoát STOP Mode.
 */
bool RTC_Lib_SyncAfterStopWake(void);

/**
 * @brief  Đồng bộ thời gian chuẩn UTC vào RTC từ GPS.
 * @param  timezone_offset Độ lệch giờ cần cộng thêm để quy về UTC
 *         (0 nếu đầu vào đã là UTC; -7 nếu đầu vào là giờ Việt Nam UTC+7).
 */
bool RTC_Lib_SyncFromGPS(uint16_t year, uint8_t month, uint8_t day,
                         uint8_t hour, uint8_t minute, uint8_t second,
                         int8_t timezone_offset);

#ifdef __cplusplus
}
#endif

#endif /* LIBRARIES_RTC_LIB_RTC_LIB_H_ */
