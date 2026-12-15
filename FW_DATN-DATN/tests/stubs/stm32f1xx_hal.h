#ifndef TEST_STUB_STM32F1XX_HAL_H
#define TEST_STUB_STM32F1XX_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    HAL_OK      = 0x00U,
    HAL_ERROR   = 0x01U,
    HAL_BUSY    = 0x02U,
    HAL_TIMEOUT = 0x03U
} HAL_StatusTypeDef;

typedef enum {
    GPIO_PIN_RESET = 0U,
    GPIO_PIN_SET   = 1U
} GPIO_PinState;

typedef enum {
    RESET = 0U,
    SET   = 1U
} FlagStatus, ITStatus;

#define GPIO_PIN_0  ((uint16_t)0x0001U)
#define GPIO_PIN_1  ((uint16_t)0x0002U)
#define GPIO_PIN_2  ((uint16_t)0x0004U)
#define GPIO_PIN_3  ((uint16_t)0x0008U)
#define GPIO_PIN_4  ((uint16_t)0x0010U)
#define GPIO_PIN_5  ((uint16_t)0x0020U)
#define GPIO_PIN_9  ((uint16_t)0x0200U)
#define GPIO_PIN_10 ((uint16_t)0x0400U)
#define GPIO_PIN_11 ((uint16_t)0x0800U)
#define GPIO_PIN_12 ((uint16_t)0x1000U)
#define GPIO_PIN_13 ((uint16_t)0x2000U)

typedef struct {
    volatile uint32_t ODR;
    volatile uint32_t IDR;
} GPIO_TypeDef;

typedef struct {
    volatile uint32_t SR;
    volatile uint32_t DR;
} USART_TypeDef;

typedef struct {
    USART_TypeDef *Instance;
    volatile uint32_t RxState;
    struct {
        uint32_t BaudRate;
    } Init;
} UART_HandleTypeDef;

typedef struct {
    int dummy;
} ADC_HandleTypeDef;

typedef struct {
    int dummy;
} DMA_HandleTypeDef;

typedef struct {
    volatile uint32_t KR;
} IWDG_TypeDef;

typedef struct {
    volatile uint32_t CRH;
    volatile uint32_t CRL;
    volatile uint32_t PRLH;
    volatile uint32_t PRLL;
    volatile uint32_t CNTH;
    volatile uint32_t CNTL;
    volatile uint32_t ALRH;
    volatile uint32_t ALRL;
} RTC_TypeDef;

typedef struct {
    volatile uint32_t DR1;
    volatile uint32_t DR4;
    volatile uint32_t DR5;
    volatile uint32_t DR6;
    volatile uint32_t DR7;
    volatile uint32_t DR8;
} BKP_TypeDef;

typedef struct {
    volatile uint32_t BDCR;
    volatile uint32_t CSR;
} RCC_TypeDef;

typedef struct {
    volatile uint32_t IMR;
    volatile uint32_t EMR;
    volatile uint32_t RTSR;
    volatile uint32_t PR;
} EXTI_TypeDef;

typedef struct {
    uint32_t TypeErase;
    uint32_t PageAddress;
    uint32_t NbPages;
} FLASH_EraseInitTypeDef;

typedef struct {
    uint32_t PeriphClockSelection;
    uint32_t RTCClockSelection;
} RCC_PeriphCLKInitTypeDef;

extern GPIO_TypeDef stub_gpioa, stub_gpiob, stub_gpioc, stub_gpiod;
extern IWDG_TypeDef stub_iwdg;
extern RTC_TypeDef  stub_rtc;
extern BKP_TypeDef  stub_bkp;
extern RCC_TypeDef  stub_rcc;
extern EXTI_TypeDef stub_exti;
extern uint32_t     stub_tick_ms;
extern uint32_t     stub_nvic_reset_count;
extern int          stub_lse_ready;
extern int          stub_lsi_ready;

#define GPIOA (&stub_gpioa)
#define GPIOB (&stub_gpiob)
#define GPIOC (&stub_gpioc)
#define GPIOD (&stub_gpiod)
#define IWDG  (&stub_iwdg)
#define RTC   (&stub_rtc)
#define BKP   (&stub_bkp)
#define RCC   (&stub_rcc)
#define EXTI  (&stub_exti)

#define HAL_UART_STATE_READY 0x20U
#define UART_FLAG_RXNE       0x20U
#define UART_FLAG_TC         0x40U

#define FLASH_PAGE_SIZE            2048U
#define FLASH_TYPEERASE_PAGES      0U
#define FLASH_TYPEPROGRAM_HALFWORD 1U
#define FLASH_FLAG_EOP             0x20U
#define FLASH_FLAG_PGERR           0x04U
#define FLASH_FLAG_WRPERR          0x10U

#define RTC_CRL_RTOFF (1U << 5)
#define RTC_CRL_CNF   (1U << 4)
#define RTC_CRL_RSF   (1U << 3)
#define RTC_CRL_ALRF  (1U << 1)
#define RTC_CRH_ALRIE (1U << 1)

#define EXTI_IMR_MR17  (1U << 17)
#define EXTI_EMR_MR17  (1U << 17)
#define EXTI_RTSR_TR17 (1U << 17)
#define EXTI_PR_PR17   (1U << 17)

#define RCC_BDCR_RTCSEL_Pos    8U
#define RCC_BDCR_RTCSEL        (3U << 8)
#define RCC_BDCR_RTCEN         (1U << 15)
#define RCC_RTCCLKSOURCE_NO_CLK 0U
#define RCC_RTCCLKSOURCE_LSE   (1U << 8)
#define RCC_RTCCLKSOURCE_LSI   (2U << 8)
#define RCC_PERIPHCLK_RTC      1U
#define RCC_FLAG_LSIRDY        1U
#define RCC_FLAG_LSERDY        2U
#define RCC_LSE_OFF            0U
#define RCC_LSE_ON             1U
#define RTC_Alarm_IRQn         41

#define __HAL_RCC_PWR_CLK_ENABLE()   do {} while (0)
#define __HAL_RCC_BKP_CLK_ENABLE()   do {} while (0)
#define __HAL_RCC_RTC_ENABLE()       do { stub_rcc.BDCR |= RCC_BDCR_RTCEN; } while (0)
#define __HAL_RCC_LSI_ENABLE()       do { stub_lsi_ready = 1; } while (0)
#define __HAL_RCC_LSE_CONFIG(state)  do { stub_lse_ready = ((state) == RCC_LSE_ON); } while (0)
#define __HAL_RCC_GET_FLAG(f)        (((f) == RCC_FLAG_LSIRDY) ? stub_lsi_ready : (((f) == RCC_FLAG_LSERDY) ? stub_lse_ready : 0))

#define __HAL_UART_GET_FLAG(huart, flag) ((((huart)->Instance != NULL) && (((huart)->Instance->SR & (flag)) != 0U)) ? SET : RESET)
#define __HAL_UART_CLEAR_FLAG(huart, flag) do { if ((huart)->Instance) (huart)->Instance->SR &= ~(flag); } while (0)
#define __HAL_UART_CLEAR_OREFLAG(huart)    ((void)(huart))
#define __HAL_UART_CLEAR_NEFLAG(huart)     ((void)(huart))
#define __HAL_UART_CLEAR_FEFLAG(huart)     ((void)(huart))

#define __HAL_FLASH_CLEAR_FLAG(f) ((void)(f))

static inline uint32_t __REV(uint32_t v) {
    return ((v & 0x000000FFUL) << 24) |
           ((v & 0x0000FF00UL) << 8)  |
           ((v & 0x00FF0000UL) >> 8)  |
           ((v & 0xFF000000UL) >> 24);
}

static inline uint32_t __get_PRIMASK(void) { return 0U; }
static inline void __set_PRIMASK(uint32_t v) { (void)v; }
static inline void __disable_irq(void) {}
static inline void __enable_irq(void) {}

uint32_t HAL_GetTick(void);
void HAL_Delay(uint32_t ms);
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state);
void HAL_PWR_EnableBkUpAccess(void);
void HAL_NVIC_SetPriority(int irqn, uint32_t prio, uint32_t sub);
void HAL_NVIC_EnableIRQ(int irqn);
void HAL_NVIC_ClearPendingIRQ(int irqn);
HAL_StatusTypeDef HAL_RCCEx_PeriphCLKConfig(RCC_PeriphCLKInitTypeDef *cfg);
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *huart, uint8_t *data, uint16_t size, uint32_t timeout);
HAL_StatusTypeDef HAL_UART_Receive(UART_HandleTypeDef *huart, uint8_t *data, uint16_t size, uint32_t timeout);
HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *data, uint16_t size);
HAL_StatusTypeDef HAL_UART_Abort(UART_HandleTypeDef *huart);
HAL_StatusTypeDef HAL_UART_AbortReceive(UART_HandleTypeDef *huart);
HAL_StatusTypeDef HAL_FLASH_Unlock(void);
HAL_StatusTypeDef HAL_FLASH_Lock(void);
HAL_StatusTypeDef HAL_FLASHEx_Erase(FLASH_EraseInitTypeDef *pEraseInit, uint32_t *PageError);
HAL_StatusTypeDef HAL_FLASH_Program(uint32_t TypeProgram, uint32_t Address, uint64_t Data);
void NVIC_SystemReset(void);

#endif /* TEST_STUB_STM32F1XX_HAL_H */
