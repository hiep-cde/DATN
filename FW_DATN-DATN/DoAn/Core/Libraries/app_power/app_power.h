/**
 * @file    app_power.h
 * @brief   Quản lý nguồn cảm biến 12V Boost, đưa MCU vào Sleep (PA3/RTC) hoặc Stop (RTC)
 *          và khôi phục xung nhịp HSE PLL 72MHz sau khi thức dậy bằng RTC Alarm.
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#ifndef LIBRARIES_APP_POWER_APP_POWER_H_
#define LIBRARIES_APP_POWER_APP_POWER_H_

#include "app_config.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  Khởi tạo các chân điều khiển nguồn và RTC
 */
void App_Power_Init(void);

/**
 * @brief  Khoi tao Independent Watchdog (IWDG: /256, RLR=4095 -> ~17.5s min @ 60kHz LSI)
 */
void App_Iwdg_Init(void);

/**
 * @brief  Nap lai bo dem IWDG (an toan ngay ca khi chua goi App_Iwdg_Init)
 */
void App_Iwdg_Refresh(void);

/**
 * @brief  Bật mạch Boost 12V cấp nguồn cho cảm biến đất và mực nước
 */
void App_Power_Boost12V_On(void);

/**
 * @brief  Tắt mạch Boost 12V ngay sau khi đọc xong cảm biến để tiết kiệm pin
 */
void App_Power_Boost12V_Off(void);

/* Wait for the RTC deadline in STOP, or for the deadline / PA3 falling edge in SLEEP.
 * Returns true if PA3 ended the interval. */
bool App_Power_EnterTimedRest(App_Mode_t mode, uint32_t seconds);

/**
 * @brief  Khôi phục lại xung nhịp HSE 8MHz + PLL 72MHz và ngoại vi ngay sau khi thức dậy
 */
void App_Power_RestoreAfterWake(void);

#ifdef __cplusplus
}
#endif

#endif /* LIBRARIES_APP_POWER_APP_POWER_H_ */
