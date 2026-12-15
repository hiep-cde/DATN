/**
 * @file    app_power.c
 * @brief   Điều khiển boost 12 V, MCU Sleep với PA3/RTC và Stop với RTC.
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#include "app_power.h"
#include "../app_data/app_data.h"
#include "../RTC_Lib/RTC_Lib.h"
#include "cmsis_os.h"
#include "FreeRTOS.h"
#include "task.h"

extern void SystemClock_Config(void);
static volatile bool s_iwdg_enabled = false;
static bool s_rtc_ready;

void App_Iwdg_Init(void) {
    if (s_iwdg_enabled) return;
    IWDG->KR  = 0xCCCCU;
    IWDG->KR  = 0x5555U;
    IWDG->PR  = 0x06U;
    IWDG->RLR = 0x0FFFU;
    uint32_t spin = 0U;
    while ((IWDG->SR & (IWDG_SR_PVU | IWDG_SR_RVU)) != 0U) {
        if (++spin > 200000U) break;
    }
    IWDG->KR = 0xAAAAU;
    s_iwdg_enabled = true;
}

void App_Iwdg_Refresh(void) {
    if (s_iwdg_enabled) {
        IWDG->KR = 0xAAAAU;
    }
}

void App_Power_Init(void) {
    /* Đảm bảo mạch Boost 12V luôn ở mức LOW khi vừa cấp nguồn */
    App_Power_Boost12V_Off();

    /* Khởi tạo ngoại vi RTC */
    s_rtc_ready = RTC_Lib_Init();
}

void App_Power_Boost12V_On(void) {
    HAL_GPIO_WritePin(APP_BOOST_12V_PORT, APP_BOOST_12V_PIN, GPIO_PIN_SET);

    App_Data_Lock();
    App_Data_Get()->boost_12v_active = true;
    App_Data_Unlock();
}

void App_Power_Boost12V_Off(void) {
    HAL_GPIO_WritePin(APP_BOOST_12V_PORT, APP_BOOST_12V_PIN, GPIO_PIN_RESET);

    App_Data_Lock();
    App_Data_Get()->boost_12v_active = false;
    App_Data_Unlock();
}

static void App_Power_PrepareSleepPins(bool deep_stop) {
    /* 0. Dong & unmount the SD an toan truoc khi keo CS len HIGH va vao Stop Mode */
    App_Data_SD_Unmount();

    /* 1. Đảm bảo chắc chắn tắt nguồn 12V cảm biến */
    App_Power_Boost12V_Off();

    /* 2. Đưa chân DE/RE RS485 về mức LOW (chế độ thu, không nuôi áp trên bus A-B) */
    HAL_GPIO_WritePin(DE_RE_RS485_GPIO_Port, DE_RE_RS485_Pin, GPIO_PIN_RESET);

    /* 3. Đưa chân Chip Select của thẻ SD lên HIGH (ngắt chọn chip) */
    HAL_GPIO_WritePin(CS_SD_GPIO_Port, CS_SD_Pin, GPIO_PIN_SET);

    /* 4. Giữ các chân điều khiển SIM ở mức LOW (0V) khi SIM đã tắt nguồn hoàn toàn,
     *    tránh rò dòng ngược qua diode bảo vệ I/O của module SIM đang tắt */
    if (!deep_stop) return;  /* DTR must stay asserted throughout modem sleep. */
    HAL_GPIO_WritePin(SIM_PWR_GPIO_Port, SIM_PWR_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(SIM_RESET_GPIO_Port, SIM_RESET_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(SIM_DTR_GPIO_Port, SIM_DTR_Pin, GPIO_PIN_RESET);
}

static volatile bool s_pa3_edge;

void EXTI3_IRQHandler(void) {
    if (EXTI->PR & UART_RX_EXT_Pin) {
        EXTI->PR = UART_RX_EXT_Pin;
        s_pa3_edge = true;
    }
}

static void App_Power_ArmRxWake(void) {
    GPIO_InitTypeDef pin = {0};
    pin.Pin = UART_RX_EXT_Pin;
    pin.Mode = GPIO_MODE_IT_FALLING;
    pin.Pull = GPIO_PULLUP; /* UART idle high, including a disconnected header. */
    HAL_GPIO_Init(UART_RX_EXT_GPIO_Port, &pin);
    s_pa3_edge = false;
    EXTI->PR = UART_RX_EXT_Pin;
    HAL_NVIC_ClearPendingIRQ(EXTI3_IRQn);
    HAL_NVIC_SetPriority(EXTI3_IRQn, 6U, 0U);
    HAL_NVIC_EnableIRQ(EXTI3_IRQn);
}

static void App_Power_DisarmRxWake(void) {
    HAL_NVIC_DisableIRQ(EXTI3_IRQn);
    HAL_GPIO_DeInit(UART_RX_EXT_GPIO_Port, UART_RX_EXT_Pin);
    EXTI->PR = UART_RX_EXT_Pin;
    HAL_NVIC_ClearPendingIRQ(EXTI3_IRQn);
    GPIO_InitTypeDef pin = {0};
    pin.Pin = UART_RX_EXT_Pin;
    pin.Mode = GPIO_MODE_INPUT;
    pin.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(UART_RX_EXT_GPIO_Port, &pin);
}

static void App_Power_DelayWithIwdg(uint32_t total_sec, bool deep_stop) {
    for (uint32_t i = 0U; i < total_sec && (deep_stop || !s_pa3_edge); i++) {
        App_Iwdg_Refresh();
        osDelay(1000U);
    }
    App_Iwdg_Refresh();
}

static void App_Power_Wait(uint32_t sleep_seconds, bool deep_stop) {
    if (deep_stop && (APP_DEBUG_MODE || (CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk))) {
        App_Power_DelayWithIwdg(sleep_seconds, true);
        return;
    }

    if (!s_rtc_ready) s_rtc_ready = RTC_Lib_Init();
    if (!s_rtc_ready || !RTC_Lib_SyncAfterStopWake()) {
        s_rtc_ready = false;
        App_Power_DelayWithIwdg(sleep_seconds, deep_stop);
        return;
    }
    uint32_t sleep_start = RTC_Lib_GetUnixTime();
    uint32_t remaining = sleep_seconds;

    /* 2. Tạm dừng bộ đếm thời gian hệ thống, Scheduler và ngắt UART trước khi ngủ */
    HAL_SuspendTick();
    vTaskSuspendAll();

    /* Tạm tắt ngắt UART/DMA (nhất là UART4 GPS đang chạy 3.3V) để tránh đánh thức nhầm trước WFI */
    HAL_NVIC_DisableIRQ(UART4_IRQn);
    HAL_NVIC_ClearPendingIRQ(UART4_IRQn);
    HAL_NVIC_DisableIRQ(USART1_IRQn);
    HAL_NVIC_ClearPendingIRQ(USART1_IRQn);
    HAL_NVIC_DisableIRQ(USART3_IRQn);
    HAL_NVIC_ClearPendingIRQ(USART3_IRQn);
    HAL_NVIC_DisableIRQ(DMA1_Channel5_IRQn);
    HAL_NVIC_ClearPendingIRQ(DMA1_Channel5_IRQn);

    /* Tắt SysTick và xóa cờ pending SysTick để không tự đánh thức MCU ngay lập tức */
    SysTick->CTRL &= ~SysTick_CTRL_ENABLE_Msk;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;

    /* RTC đánh thức nội bộ tối đa mỗi 10 giây để nạp IWDG trong cả Sleep và Stop */
    uint32_t max_chunks = (sleep_seconds / 10U) + 10U;
    for (uint32_t c = 0U; c < max_chunks; c++) {
        uint32_t now_unix = RTC_Lib_GetUnixTime();
        uint32_t elapsed = now_unix - sleep_start;
        if (elapsed >= sleep_seconds || (!deep_stop && s_pa3_edge)) {
            remaining = 0U;
            break;
        }
        remaining = sleep_seconds - elapsed;
        uint32_t chunk = (remaining > 10U) ? 10U : remaining;

        App_Iwdg_Refresh();
        if (!RTC_Lib_SetAlarmAtUnix(now_unix + chunk)) {
            s_rtc_ready = false;
            break;
        }
        __HAL_PWR_CLEAR_FLAG(PWR_FLAG_WU);

        /* Sleep giữ clock ngoại vi, Stop dừng HSE/PLL. */
        /* Keep a due alarm pending across the last counter read and WFI. */
        uint32_t primask = __get_PRIMASK();
        __disable_irq();
        if ((deep_stop || !s_pa3_edge) && (uint32_t)(RTC_Lib_GetUnixTime() - now_unix) < chunk) {
            __DSB();
            if (deep_stop) {
                HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
            } else {
                HAL_PWR_EnterSLEEPMode(PWR_MAINREGULATOR_ON, PWR_SLEEPENTRY_WFI);
            }
        }
        __set_PRIMASK(primask);

        /* Sau WFI, phục vụ IWDG rồi đồng bộ RTC để kiểm tra thời hạn. */
        EXTI->PR = EXTI_PR_PR17;
        RTC->CRL &= ~RTC_CRL_ALRF;
        HAL_NVIC_ClearPendingIRQ(RTC_Alarm_IRQn);
        App_Iwdg_Refresh();
        if (!RTC_Lib_SyncAfterStopWake()) {
            s_rtc_ready = false;
            break;
        }
    }

    /* Stop cần khôi phục clock hệ thống. Sleep chỉ cần bật lại HAL tick. */
    if (deep_stop) App_Power_RestoreAfterWake();
    else HAL_ResumeTick();
    HAL_NVIC_ClearPendingIRQ(UART4_IRQn);
    HAL_NVIC_EnableIRQ(UART4_IRQn);
    HAL_NVIC_ClearPendingIRQ(USART1_IRQn);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
    HAL_NVIC_ClearPendingIRQ(USART3_IRQn);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
    HAL_NVIC_ClearPendingIRQ(DMA1_Channel5_IRQn);
    HAL_NVIC_EnableIRQ(DMA1_Channel5_IRQn);
    SysTick->CTRL |= SysTick_CTRL_ENABLE_Msk;
    xTaskResumeAll();
    App_Iwdg_Refresh();
    if (s_rtc_ready) {
        uint32_t elapsed = RTC_Lib_GetUnixTime() - sleep_start;
        remaining = elapsed < sleep_seconds ? sleep_seconds - elapsed : 0U;
    }
    if (remaining != 0U) App_Power_DelayWithIwdg(remaining, deep_stop);
}

bool App_Power_EnterTimedRest(App_Mode_t mode, uint32_t seconds) {
    bool deep_stop = mode == APP_MODE_STOP;
    App_Power_PrepareSleepPins(deep_stop);
    if (!deep_stop) App_Power_ArmRxWake();
    App_Power_Wait(seconds, deep_stop);
    if (deep_stop) return false;
    App_Power_DisarmRxWake();
    return s_pa3_edge;
}

void App_Power_RestoreAfterWake(void) {
    /* Bật lại HAL Tick (TIM4) trước để SystemClock_Config() không bị kẹt timeout HAL_GetTick() */
    HAL_ResumeTick();

    /* Khi thức dậy từ Stop Mode, STM32F103 tự động quay về HSI 8MHz */
    /* CẦN KHÔI PHỤC NGAY LẬP TỨC XUNG NHỊP HSE 8MHz + PLL x9 LÊN 72MHz */
    SystemClock_Config();

    /* Đảm bảo bộ đếm HAL Tick hoạt động đúng ở xung nhịp 72MHz */
    HAL_ResumeTick();

    /* Xóa cờ ngắt EXTI line 17 và RTC Alarm */
    EXTI->PR = EXTI_PR_PR17;
    RTC->CRL &= ~RTC_CRL_ALRF;

    /* Đồng bộ lại thanh ghi bóng RTC (RSF) sau khi APB1 vừa bật lại */
    RTC_Lib_SyncAfterStopWake();
}
