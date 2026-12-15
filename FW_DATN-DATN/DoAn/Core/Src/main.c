/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "cmsis_os.h"
#include "fatfs.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "FreeRTOS.h"
#include "task.h"
#include "event_groups.h"
#include "app_config.h"
#include "../Libraries/app_data/app_data.h"
#include "../Libraries/app_power/app_power.h"
#include "../Libraries/ThingsBoard/ThingsBoard.h"
#include "../Libraries/RTC_Lib/RTC_Lib.h"
#include "../Libraries/SEM225/SEM225.h"
#include "../Libraries/WaterLevel/WaterLevel.h"
#include "../Libraries/Battery/Battery.h"
#include "../Libraries/GPS/GPS.h"
#include "../Libraries/SimA7670C/SimA7670C.h"
#include "../Libraries/ota_manager/ota_manager.h"
#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
typedef StaticTask_t osStaticThreadDef_t;
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* Co dong bo giua 3 Task FreeRTOS (Chong nhieu RF: GPS va SIM tach pha doc lap) */
#define APP_EVT_START_SENSOR      (1UL << 0)
#define APP_EVT_SENSOR_DONE       (1UL << 1)
#define APP_EVT_START_TELEMETRY   (1UL << 2)
#define APP_EVT_TELEMETRY_DONE    (1UL << 3)
#define APP_EVT_SYNC_CONFIG       (1UL << 4)
#define APP_CONFIG_POLL_MS        30000UL
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;
ADC_HandleTypeDef hadc2;

SPI_HandleTypeDef hspi1;

UART_HandleTypeDef huart4;
UART_HandleTypeDef huart1;
UART_HandleTypeDef huart3;
DMA_HandleTypeDef hdma_usart1_rx;

/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for SensorTask */
osThreadId_t SensorTaskHandle;
uint32_t SensorTaskBuffer[ 512 ];
osStaticThreadDef_t SensorTaskControlBlock;
const osThreadAttr_t SensorTask_attributes = {
  .name = "SensorTask",
  .cb_mem = &SensorTaskControlBlock,
  .cb_size = sizeof(SensorTaskControlBlock),
  .stack_mem = &SensorTaskBuffer[0],
  .stack_size = sizeof(SensorTaskBuffer),
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for TelemetryTask */
osThreadId_t TelemetryTaskHandle;
uint32_t TelemetryTaskBuffer[ 1024 ];
osStaticThreadDef_t TelemetryTaskControlBlock;
const osThreadAttr_t TelemetryTask_attributes = {
  .name = "TelemetryTask",
  .cb_mem = &TelemetryTaskControlBlock,
  .cb_size = sizeof(TelemetryTaskControlBlock),
  .stack_mem = &TelemetryTaskBuffer[0],
  .stack_size = sizeof(TelemetryTaskBuffer),
  .priority = (osPriority_t) osPriorityNormal,
};
/* USER CODE BEGIN PV */
/* Applied mode, mirrored for Live Expressions. */
volatile uint8_t g_system_mode = APP_DEFAULT_SYSTEM_MODE;

Battery_HandleTypeDef    hbat;
WaterLevel_HandleTypeDef hwl;
SEM225_Handle_t          sem225;
GPS_Handle_t             gps;
A7670C_Handle_t          sim7670;
volatile SD_Debug_t    g_sd_debug = {0};   /**< Bien theo doi & debug the nho SD (Live Expressions) */
volatile uint32_t      g_tb_upload_count    = 0U;   /**< So lan da gui ThingsBoard thanh cong */
volatile uint32_t      g_tb_next_upload_sec = 0U;   /**< Dem nguoc giay toi lan gui ThingsBoard tiep theo */
volatile uint32_t      g_wake_count         = 0U;   /**< So lan he thong da ngu va thuc day cho chu ky moi */
volatile uint8_t       g_rtc_clk_src        = 0U;   /**< Nguon xung RTC (0=None, 1=LSE 32k, 2=LSI 40k) */

App_RuntimeConfig_t g_app_cfg = {
  .system_mode          = APP_DEFAULT_SYSTEM_MODE,
  .wake_time_sec        = APP_DEFAULT_WAKE_TIME_SEC,
  .sleep_time_sec       = APP_DEFAULT_SLEEP_TIME_SEC,
  .stop_time_sec        = APP_DEFAULT_STOP_TIME_SEC,
  .samples_per_wake     = APP_DEFAULT_SAMPLES_PER_WAKE,
  .continuous_delay_sec = APP_CONTINUOUS_DELAY_SEC,
  .gps_wait_ms          = APP_GPS_TIMEOUT_MS,
  .moisture_min         = APP_DEFAULT_MOISTURE_MIN,
  .ph_min               = APP_DEFAULT_PH_MIN,
  .ph_max               = APP_DEFAULT_PH_MAX,
  .battery_min          = APP_DEFAULT_BATTERY_MIN
};

volatile UBaseType_t g_stack_hwm_default   = 0U;
volatile UBaseType_t g_stack_hwm_sensor    = 0U;
volatile UBaseType_t g_stack_hwm_telemetry = 0U;
volatile size_t      g_free_heap_min       = 0U;

static osEventFlagsId_t  g_app_events = NULL;
static StaticEventGroup_t g_app_events_cb;

static volatile uint32_t g_cycle_start_tick        = 0U;
static volatile uint32_t g_wake_window_start_tick  = 0U;
static uint32_t          g_window_samples;
static const char       *g_wake_reason = "boot";
static volatile bool     g_fresh_wake_cycle        = true;
static volatile bool     g_wake_net_failed         = false;
static volatile uint32_t g_tb_wait_start_tick      = 0U;
static volatile uint32_t g_tb_wait_interval_ms     = 0U;
static volatile bool     g_tb_upload_pending       = true;
static volatile uint8_t  g_tb_retry_count          = 0U;
static volatile bool     g_gps_last_cycle_fixed    = false;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_ADC1_Init(void);
static void MX_ADC2_Init(void);
static void MX_SPI1_Init(void);
static void MX_UART4_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART3_UART_Init(void);
void StartDefaultTask(void *argument);
void StartSensorTask(void *argument);
void StartTelemetryTask(void *argument);

/* USER CODE BEGIN PFP */
static void App_UpdateTbCountdown(uint32_t now_tick);
static void App_RunPhase(uint32_t start_flag, uint32_t done_flag);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  /* Doi bang vector ngat ve dia chi Application (0x08008000) truoc HAL_Init() */
  SCB->VTOR = APP_FLASH_APP_ORIGIN;
  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
  __enable_irq();
  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_ADC1_Init();
  MX_ADC2_Init();
  MX_SPI1_Init();
  MX_UART4_Init();
  MX_USART1_UART_Init();
  MX_USART3_UART_Init();
  MX_FATFS_Init();
  /* USER CODE BEGIN 2 */

  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* creation of SensorTask */
  SensorTaskHandle = osThreadNew(StartSensorTask, NULL, &SensorTask_attributes);

  /* creation of TelemetryTask */
  TelemetryTaskHandle = osThreadNew(StartTelemetryTask, NULL, &TelemetryTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* Tao Event Flags dong bo giua 3 Task (cap phat tinh) truoc khi osKernelStart() */
  const osEventFlagsAttr_t evt_attr = {
      .name    = "AppEvents",
      .cb_mem  = &g_app_events_cb,
      .cb_size = sizeof(g_app_events_cb)
  };
  g_app_events = osEventFlagsNew(&evt_attr);
  if (g_app_events == NULL || defaultTaskHandle == NULL ||
      SensorTaskHandle == NULL || TelemetryTaskHandle == NULL)
  {
    Error_Handler();
  }
  /* USER CODE END RTOS_EVENTS */

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  uint32_t previous_hclk = SystemCoreClock;
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  bool pll_ready = HAL_RCC_OscConfig(&RCC_OscInitStruct) == HAL_OK;

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (!pll_ready || HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    /* HSI is already running at reset and on exit from STOP. */
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
    {
      Error_Handler();
    }
  }
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  PeriphClkInit.AdcClockSelection = RCC_ADCPCLK2_DIV6;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }
  /* UARTs are configured and the RTOS tick is paused when called after STOP. */
  if (huart1.Instance != NULL && previous_hclk != SystemCoreClock)
  {
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
    uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();
    huart1.Instance->BRR = UART_BRR_SAMPLING16(pclk2, huart1.Init.BaudRate);
    huart3.Instance->BRR = UART_BRR_SAMPLING16(pclk1, huart3.Init.BaudRate);
    huart4.Instance->BRR = UART_BRR_SAMPLING16(pclk1, huart4.Init.BaudRate);
    SysTick->LOAD = SystemCoreClock / configTICK_RATE_HZ - 1U;
    SysTick->VAL = 0U;
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Common config
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 1;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Regular Channel
  */
  sConfig.Channel = ADC_CHANNEL_1;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief ADC2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC2_Init(void)
{

  /* USER CODE BEGIN ADC2_Init 0 */

  /* USER CODE END ADC2_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC2_Init 1 */

  /* USER CODE END ADC2_Init 1 */

  /** Common config
  */
  hadc2.Instance = ADC2;
  hadc2.Init.ScanConvMode = ADC_SCAN_DISABLE;
  hadc2.Init.ContinuousConvMode = DISABLE;
  hadc2.Init.DiscontinuousConvMode = DISABLE;
  hadc2.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  hadc2.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc2.Init.NbrOfConversion = 1;
  if (HAL_ADC_Init(&hadc2) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Regular Channel
  */
  sConfig.Channel = ADC_CHANNEL_5;
  sConfig.Rank = ADC_REGULAR_RANK_1;
  sConfig.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
  if (HAL_ADC_ConfigChannel(&hadc2, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN ADC2_Init 2 */

  /* USER CODE END ADC2_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief UART4 Initialization Function
  * @param None
  * @retval None
  */
static void MX_UART4_Init(void)
{

  /* USER CODE BEGIN UART4_Init 0 */

  /* USER CODE END UART4_Init 0 */

  /* USER CODE BEGIN UART4_Init 1 */

  /* USER CODE END UART4_Init 1 */
  huart4.Instance = UART4;
  huart4.Init.BaudRate = 9600;
  huart4.Init.WordLength = UART_WORDLENGTH_8B;
  huart4.Init.StopBits = UART_STOPBITS_1;
  huart4.Init.Parity = UART_PARITY_NONE;
  huart4.Init.Mode = UART_MODE_TX_RX;
  huart4.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart4.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart4) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN UART4_Init 2 */

  /* USER CODE END UART4_Init 2 */

}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART3_UART_Init(void)
{

  /* USER CODE BEGIN USART3_Init 0 */

  /* USER CODE END USART3_Init 0 */

  /* USER CODE BEGIN USART3_Init 1 */

  /* USER CODE END USART3_Init 1 */
  huart3.Instance = USART3;
  huart3.Init.BaudRate = 4800;
  huart3.Init.WordLength = UART_WORDLENGTH_8B;
  huart3.Init.StopBits = UART_STOPBITS_1;
  huart3.Init.Parity = UART_PARITY_NONE;
  huart3.Init.Mode = UART_MODE_TX_RX;
  huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart3.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart3) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART3_Init 2 */

  /* USER CODE END USART3_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Channel5_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel5_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel5_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(ON_OFF_12V_GPIO_Port, ON_OFF_12V_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOB, DE_RE_RS485_Pin|SIM_RESET_Pin|SIM_PWR_Pin|CS_SD_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(SIM_DTR_GPIO_Port, SIM_DTR_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : ON_OFF_12V_Pin */
  GPIO_InitStruct.Pin = ON_OFF_12V_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(ON_OFF_12V_GPIO_Port, &GPIO_InitStruct);

  /*Configure GPIO pins : DE_RE_RS485_Pin SIM_RESET_Pin SIM_PWR_Pin CS_SD_Pin */
  GPIO_InitStruct.Pin = DE_RE_RS485_Pin|SIM_RESET_Pin|SIM_PWR_Pin|CS_SD_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

  /*Configure GPIO pin : SIM_DTR_Pin */
  GPIO_InitStruct.Pin = SIM_DTR_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(SIM_DTR_GPIO_Port, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* Dua chan CS the nho SD len muc HIGH (ngat chon chip) ngay khi khoi tao GPIO */
  HAL_GPIO_WritePin(CS_SD_GPIO_Port, CS_SD_Pin, GPIO_PIN_SET);
  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
/* CMSIS-RTOS v1 to v2 compatibility wrappers for FatFs syscall.c */
osSemaphoreId osSemaphoreCreate (const osSemaphoreDef_t *semaphore_def, int32_t count)
{
  (void)semaphore_def;
  (void)count;
  return osSemaphoreNew(1U, 1U, NULL);
}

int32_t osSemaphoreWait (osSemaphoreId semaphore_id, uint32_t millisec)
{
  return (int32_t)osSemaphoreAcquire(semaphore_id, millisec);
}

void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
  if (huart->Instance == USART1)
  {
    A7670C_UartRxEventCallback(&sim7670, Size);
  }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == UART4)
  {
    GPS_UART_RxCpltCallback(&gps, huart);
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    A7670C_UartErrorCallback(&sim7670);
  }
  else if (huart->Instance == UART4)
  {
    GPS_UART_ErrorCallback(&gps, huart);
  }
}

static void App_UpdateTbCountdown(uint32_t now_tick)
{
  if (g_tb_upload_pending)
  {
    g_tb_next_upload_sec = 0U;
    return;
  }

  uint32_t elapsed_ms  = (uint32_t)(now_tick - g_tb_wait_start_tick);
  uint32_t interval_ms = g_tb_wait_interval_ms;
  g_tb_next_upload_sec = (elapsed_ms < interval_ms) ? ((interval_ms - elapsed_ms) / 1000U) : 0U;
}

static uint32_t App_WaitFlag(uint32_t flag)
{
  uint32_t result = osEventFlagsWait(g_app_events, flag, osFlagsWaitAny, osWaitForever);
  if ((result & osFlagsError) != 0U || (result & flag) == 0U)
  {
    Error_Handler();
  }
  return result;
}

static void App_RunPhase(uint32_t start_flag, uint32_t done_flag)
{
  /* Only the active worker services the watchdog until it returns ownership.
   * DONE is latched even if the worker finishes before we enter the wait. */
  App_Iwdg_Refresh();
  if ((osEventFlagsSet(g_app_events, start_flag) & osFlagsError) != 0U)
  {
    Error_Handler();
  }
  App_WaitFlag(done_flag);
  App_Iwdg_Refresh();
}

static void App_SyncConfig(bool request_shared)
{
  uint8_t previous_mode = g_system_mode;
  ThingsBoard_SyncRemoteConfig(&g_app_cfg, request_shared);
  if (previous_mode != g_system_mode)
  {
    g_wake_net_failed = false;
  }
  if (previous_mode != g_system_mode && g_system_mode != APP_MODE_CONTINUOUS)
  {
    g_wake_window_start_tick = HAL_GetTick();
    g_window_samples = 0U;
    g_fresh_wake_cycle = false;
  }
  else if (previous_mode != 0U && g_system_mode == 0U)
  {
    g_tb_upload_pending = true;
    g_tb_retry_count = 0U;
  }
}

/* The telemetry worker owns the modem even during long sampling intervals. */
static void App_WaitBetweenSamples(void)
{
  /* Chu kỳ tính từ đầu lượt đo, gồm cả thời gian cảm biến, SD và MQTT. */
  uint32_t last_poll = HAL_GetTick();
  uint8_t mode = g_system_mode;
  while (mode == g_system_mode)
  {
    uint32_t now = HAL_GetTick();
    bool quota_met = mode != APP_MODE_CONTINUOUS && g_window_samples >= g_app_cfg.samples_per_wake;
    if (quota_met && !OtaManager_IsSleepDeferred())
    {
      if ((uint32_t)(now - g_wake_window_start_tick) >= g_app_cfg.wake_time_sec * 1000UL) break;
    }
    else if ((mode != APP_MODE_CONTINUOUS && g_window_samples == 0U) ||
             (uint32_t)(now - g_cycle_start_tick) >= g_app_cfg.continuous_delay_sec * 1000UL)
    {
      break;
    }
    App_Iwdg_Refresh();
    GPS_Process(&gps);
    App_UpdateTbCountdown(now);
    if ((uint32_t)(now - last_poll) >= APP_CONFIG_POLL_MS && sim7670.power_mode == A7670C_MODE_ACTIVE)
    {
      App_RunPhase(APP_EVT_SYNC_CONFIG, APP_EVT_TELEMETRY_DONE);
      last_poll = HAL_GetTick();
    }
    osDelay(100);
  }
}
/* USER CODE END 4 */

/* USER CODE BEGIN Header_StartDefaultTask */
/**
  * @brief  Function implementing the defaultTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN 5 */
  /* ============================================================================
   * TASK 1: Điều phối các pha đo, truyền và chuyển nguồn theo cấu hình đã nhận.
   * ============================================================================ */

  /* 0. Khoi tao toan bo module phan cung & thu vien */
  if (CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk)
  {
    __HAL_DBGMCU_FREEZE_IWDG();
    HAL_DBGMCU_EnableDBGSleepMode();
  }
  App_Iwdg_Init();

  App_Data_Init();
  App_Power_Init();
  g_rtc_clk_src = (uint8_t)((RCC->BDCR & RCC_BDCR_RTCSEL) >> RCC_BDCR_RTCSEL_Pos);

  if (!APP_GPS_SIM_BENCH)
  {
    Battery_Init(&hbat, APP_BAT_ADC_HANDLE);
    WaterLevel_Init(&hwl, APP_WATER_ADC_HANDLE, NULL, 0);
    SEM225_Init(&sem225, &huart3, DE_RE_RS485_GPIO_Port, DE_RE_RS485_Pin, APP_SEM225_SLAVE_ADDR);
  }
  GPS_Init(&gps, &huart4);

  A7670C_GpioConfig_t sim_gpio = A7670C_GetDefaultGpioConfig();
  /* Start the first awake cycle with the modem active. Reuse it if AT already responds. */
  A7670C_SetWatchdogCallback(&sim7670, App_Iwdg_Refresh);
  (void)A7670C_Init(&sim7670, &huart1, &hdma_usart1_rx, &sim_gpio, false);
  ThingsBoard_Init(&sim7670);
  ThingsBoard_BindConfig(&g_app_cfg);
  ThingsBoard_LoadSavedConfig(&g_app_cfg);
  g_system_mode = g_app_cfg.system_mode;
  OtaManager_Init(&sim7670);

  g_wake_window_start_tick = HAL_GetTick();
  g_fresh_wake_cycle       = true;

  /* Vong lap dieu phoi tuan tu:
   * Đo và truyền tuần tự. Khi đủ số lượt và hết cửa sổ thức, áp dụng Sleep hoặc Stop. */
  for (;;)
  {
    g_cycle_start_tick    = HAL_GetTick();
    g_app_cfg.system_mode = g_system_mode;
    g_stack_hwm_default   = uxTaskGetStackHighWaterMark(NULL);
    g_free_heap_min       = xPortGetMinimumEverFreeHeapSize();

    App_RunPhase(APP_EVT_START_SENSOR, APP_EVT_SENSOR_DONE);
    if (g_system_mode != APP_MODE_CONTINUOUS) ++g_window_samples;
    App_RunPhase(APP_EVT_START_TELEMETRY, APP_EVT_TELEMETRY_DONE);
    g_fresh_wake_cycle = false;
    App_WaitBetweenSamples();

    if (g_system_mode == APP_MODE_CONTINUOUS || OtaManager_IsSleepDeferred() ||
        g_window_samples < g_app_cfg.samples_per_wake ||
        (uint32_t)(HAL_GetTick() - g_wake_window_start_tick) < g_app_cfg.wake_time_sec * 1000UL)
    {
      continue;
    }

    /* Both workers have acknowledged DONE. Only this task changes power state. */
    App_Mode_t mode = (App_Mode_t)g_system_mode;
    App_Power_Boost12V_Off();
    (void)ThingsBoard_ReportEnteringRest(mode);
    bool modem_ready = mode == APP_MODE_STOP ? ThingsBoard_PowerOffSim() : ThingsBoard_PutSimToSleep();
    if (!modem_ready || !GPS_EnterSleep(&gps))
    {
      /* Keep servicing the watchdog and retry with a fresh network/sensor cycle. */
      g_wake_reason = "rest_setup_failed";
      App_Iwdg_Refresh();
      osDelay(1000U);
      continue;
    }
    uint32_t seconds = mode == APP_MODE_STOP ? g_app_cfg.stop_time_sec : g_app_cfg.sleep_time_sec;
    bool early = App_Power_EnterTimedRest(mode, seconds);
    g_wake_reason = early ? "pa3" : "timer";
    ++g_wake_count;
    g_window_samples = 0U;
    g_wake_window_start_tick = HAL_GetTick();
    g_fresh_wake_cycle = true;
    g_wake_net_failed = false;
    GPS_WakeUp(&gps);
    osDelay(200U);
  }
  /* USER CODE END 5 */
}

/* USER CODE BEGIN Header_StartSensorTask */
/**
 * @brief TASK 2: Lay du lieu lien tuc cua tat ca ngoai vi (Pin, GPS non-blocking, Nuoc, Dat).
 *        Liên tục đọc GPS sẵn có; Sleep/Stop cho phép chờ fix có giới hạn.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartSensorTask */
void StartSensorTask(void *argument)
{
  /* USER CODE BEGIN StartSensorTask */
  (void)argument;

  for (;;)
  {
    /* Ngu cho tin hieu bat dau Pha 1 tu PowerSleepTask (0% CPU khi cho) */
    App_WaitFlag(APP_EVT_START_SENSOR);
    App_Iwdg_Refresh();

    SensorData_t *data = App_Data_Get();

    /* 1. Reset du lieu GPS cu khi moi thuc day tu Sleep/Stop (tranh dong bo RTC bang gio cu truoc khi ngu) */
    bool need_fresh_gps = g_fresh_wake_cycle;
    if (need_fresh_gps)
    {
      uint32_t gps_pmask = __get_PRIMASK();
      __disable_irq();
      gps.data.fix         = 0U;
      gps.data.gga_valid   = 0U;
      gps.data.fix_quality = 0U;
      gps.data.sats        = 0U;
      gps.data.altitude    = 0.0f;
      gps.data.speed_kmh   = 0.0f;
      gps.data.year        = 0U;
      gps.data.month       = 0U;
      gps.data.day         = 0U;
      gps.data.hour        = 0U;
      gps.data.minute      = 0U;
      gps.data.second      = 0U;
      if (gps_pmask == 0U) { __enable_irq(); }
    }

    /* Đo pin trước khi bật 12 V; chế độ Liên tục giữ nguồn cảm biến sau lượt đọc. */
    if (g_fresh_wake_cycle && !APP_GPS_SIM_BENCH) {
      Battery_ResetFilter(&hbat);
      WaterLevel_ResetFilter(&hwl);
    }
    float bat_pct = APP_GPS_SIM_BENCH ? 0.0f : Battery_ReadPercent(&hbat);
    /* Gửi điện áp vừa đo và phần trăm tính từ điện áp đã làm mượt. */
    float bat_v   = hbat.voltage_raw;

    App_Data_Lock();
    data->bat_percent = bat_pct;
    data->bat_voltage = bat_v;
    data->bat_valid   = hbat.sample_valid;
    data->system_mode = g_system_mode;
    App_Data_Unlock();

    float water_cm = 0.0f;
    SEM225_Status_t sem_st = SEM225_ERROR;
    if (APP_GPS_SIM_BENCH && g_system_mode == APP_MODE_CONTINUOUS)
    {
      /* Keep the sensor rail enabled for continuous operation, even on an unloaded bench. */
      App_Power_Boost12V_On();
    }
    if (!APP_GPS_SIM_BENCH)
    {
      bool was_boost_on = data->boost_12v_active;
      App_Power_Boost12V_On();
      if (!was_boost_on) osDelay(APP_BOOST_WARMUP_MS);
      water_cm = WaterLevel_ReadCM(&hwl);
      for (uint8_t retry = 0; retry < APP_SEM225_MAX_RETRY; retry++)
      {
        App_Iwdg_Refresh();
        sem_st = SEM225_ReadAll(&sem225);
        if (sem_st == SEM225_OK) break;
        osDelay(50);
      }
      if (g_system_mode != 0U) App_Power_Boost12V_Off();
    }

    /* 3. Cho GPS Fix va dong bo thoi gian RTC:
     *    - Lần đầu bật hoặc thức lại khi chưa có fix: cho toi da APP_GPS_COLD_TIMEOUT_MS (3 phut = 180s)
     *    - Sleep/Stop moi tinh sau Standby da co ephemeris: cho toi da g_app_cfg.gps_wait_ms (mac dinh 45s)
     *    - Liên tục sau lần đầu: GPS vẫn bắt vệ tinh, lấy fix còn mới ở mỗi lượt.
     *    - Lượt đo tiếp theo trong cùng cửa sổ thức: chờ tối đa 5 giây. */
    uint32_t gps_wait_ms = g_system_mode == APP_MODE_CONTINUOUS ? 0U : APP_GPS_AWAKE_TIMEOUT_MS;
    if (need_fresh_gps)
    {
      gps_wait_ms = g_gps_last_cycle_fixed
                    ? g_app_cfg.gps_wait_ms
                    : APP_GPS_COLD_TIMEOUT_MS;
    }

    uint32_t gps_wait_start = HAL_GetTick();
    uint32_t fix_seen_tick = 0U;
    while ((HAL_GetTick() - gps_wait_start) < gps_wait_ms)
    {
      App_Iwdg_Refresh();
      GPS_Process(&gps);
      if (gps.data.fix != 0U)
      {
        if (gps.data.gga_valid != 0U)
        {
          break;
        }
        if (fix_seen_tick == 0U)
        {
          fix_seen_tick = HAL_GetTick();
        }
        else if ((uint32_t)(HAL_GetTick() - fix_seen_tick) >= 250U)
        {
          break;
        }
      }
      osDelay(50);
    }
    GPS_Process(&gps);

    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uint8_t  local_fix  = gps.data.fix;
    float    local_lat  = gps.data.lat;
    float    local_lon  = gps.data.lon;
    float    local_alt  = gps.data.altitude;
    uint16_t local_yr   = gps.data.year;
    uint8_t  local_mo   = gps.data.month;
    uint8_t  local_dy   = gps.data.day;
    uint8_t  local_hr   = gps.data.hour;
    uint8_t  local_mn   = gps.data.minute;
    uint8_t  local_sc   = gps.data.second;
    if (primask == 0U) { __enable_irq(); }

    g_gps_last_cycle_fixed = (local_fix != 0U);

    /* Dùng ngày giờ của RMC có fix còn mới, kể cả khi đã giải mã giữa hai lượt đo.
     * GPS đã cộng múi giờ địa phương. Đổi lại sang UTC để lưu thời điểm mẫu gửi bù. */
    if ((local_fix != 0U) &&
        local_yr >= 2025U && local_yr <= 2040U &&
        local_mo >= 1U    && local_mo <= 12U   &&
        local_dy >= 1U    && local_dy <= 31U)
    {
      (void)RTC_Lib_SyncFromGPS(local_yr, local_mo, local_dy,
                                local_hr, local_mn, local_sc,
                                -(int8_t)GPS_TIMEZONE_OFFSET_HOURS);
    }

    /* 4. Doc thoi gian RTC chuan UTC & cap nhat toan bo du lieu cam bien + GPS vao SensorData_t */
    uint32_t current_unix = RTC_Lib_GetUnixTime();
    App_Data_Lock();
    if (local_fix != 0U)
    {
      data->latitude  = local_lat;
      data->longitude = local_lon;
      data->altitude  = local_alt;
      data->gps_valid = true;
    }
    else
    {
      data->latitude  = 0.0f;
      data->longitude = 0.0f;
      data->altitude  = 0.0f;
      data->gps_valid = false;
    }

    data->timestamp_unix = current_unix;
    RTC_Lib_FormatDateTime(current_unix + ((uint32_t)APP_TIMEZONE_OFFSET_HOURS * 3600UL),
                           data->datetime_str, sizeof(data->datetime_str));

    data->water_level_cm     = water_cm;
    data->water_current_mA   = hwl.current_mA;
    data->water_wire_broken  = (hwl.status == WATER_LEVEL_ERR_BROKEN_WIRE);
    data->water_sensor_fault = (hwl.status == WATER_LEVEL_ERR_OVERCURRENT) || (hwl.status == WATER_LEVEL_ERR_ADC);
    data->water_valid        = !APP_GPS_SIM_BENCH && hwl.status == WATER_LEVEL_OK;

    if (sem_st == SEM225_OK)
    {
      data->soil_moisture = sem225.data.moisture;
      data->soil_temp     = sem225.data.temperature;
      data->soil_ec       = sem225.data.ec;
      data->soil_ph       = sem225.data.ph;
      data->soil_n        = sem225.data.nitrogen;
      data->soil_p        = sem225.data.phosphorus;
      data->soil_k        = sem225.data.potassium;
      data->soil_salinity = sem225.data.salinity;
      data->soil_tds      = sem225.data.tds;
      data->soil_valid    = true;
    }
    else
    {
      data->soil_moisture = 0.0f;
      data->soil_temp     = 0.0f;
      data->soil_ec       = 0.0f;
      data->soil_ph       = 0.0f;
      data->soil_n        = 0U;
      data->soil_p        = 0U;
      data->soil_k        = 0U;
      data->soil_salinity = 0U;
      data->soil_tds      = 0U;
      data->soil_valid    = false;
    }
    App_Data_Unlock();

    g_stack_hwm_sensor = uxTaskGetStackHighWaterMark(NULL);

    /* Bao hoan thanh Pha 1 cho PowerSleepTask */
    (void)osEventFlagsSet(g_app_events, APP_EVT_SENSOR_DONE);
  }
  /* USER CODE END StartSensorTask */
}

/* USER CODE BEGIN Header_StartTelemetryTask */
/**
 * @brief Ghi SD và gửi ThingsBoard theo lịch đo, đồng bộ cấu hình và kiểm tra OTA.
 * @param argument: Not used
 * @retval None
 */
/* USER CODE END Header_StartTelemetryTask */
void StartTelemetryTask(void *argument)
{
  /* USER CODE BEGIN StartTelemetryTask */
  (void)argument;
  bool ota_poll_pending = true;   /* Kiểm tra từ lần gửi đầu tiên lên ThingsBoard. */

  for (;;)
  {
    /* Ngu cho tin hieu bat dau Pha 2 tu PowerSleepTask (0% CPU khi cho) */
    uint32_t events = App_WaitFlag(APP_EVT_START_TELEMETRY | APP_EVT_SYNC_CONFIG);
    App_Iwdg_Refresh();
    if ((events & APP_EVT_SYNC_CONFIG) != 0U)
    {
      App_SyncConfig(true);
      (void)osEventFlagsSet(g_app_events, APP_EVT_TELEMETRY_DONE);
      continue;
    }

    SensorData_t *data = App_Data_Get();
    SensorData_t  local_snapshot;

    App_Data_Lock();
    local_snapshot = *data;
    local_snapshot.alert_flags = ThingsBoard_GetAlertFlags(&local_snapshot);
    local_snapshot.wake_reason = g_wake_reason;
    local_snapshot.wake_count = g_wake_count;
    local_snapshot.sample_in_wake = g_system_mode == APP_MODE_CONTINUOUS ? 0U : g_window_samples;
    App_Data_Unlock();

    /* 1. Luon ghi du lieu vao the nho SD moi chu ky lay mau */
    uint32_t sent_flag_offset = 0U;
    bool sd_ok = App_Data_SD_LogCSV_WithOffset(&local_snapshot, false, &sent_flag_offset);
    local_snapshot.sd_card_ok = sd_ok;

    App_Data_Lock();
    data->sd_card_ok = sd_ok;
    App_Data_Unlock();

    /* 2. Kiem tra da den han gui ThingsBoard chua (lan dau hoac het thoi gian cho, hoac Sleep Mode) */
    uint32_t now_tick = HAL_GetTick();
    bool timer_elapsed = ((uint32_t)(now_tick - g_tb_wait_start_tick) >= g_tb_wait_interval_ms);
    bool upload_due    = (g_system_mode != 0U) || g_tb_upload_pending || timer_elapsed;

    bool send_ok      = false;
    bool cycle_ok_sim = ((uint32_t)(now_tick - g_cycle_start_tick) < APP_CYCLE_TIMEOUT_MS);
    bool skip_wake_net = (g_system_mode != APP_MODE_CONTINUOUS) && g_wake_net_failed;

    if (upload_due && cycle_ok_sim && !skip_wake_net)
    {
      /* Đánh thức SIM theo trạng thái hiện tại, kiểm tra mạng rồi gửi bản tin mới nhất. */
      if (ThingsBoard_WakeSim() && ThingsBoard_CheckNetwork())
      {
        App_Data_Lock();
        local_snapshot.sim_registered = data->sim_registered;
        local_snapshot.sim_csq        = data->sim_csq;
        App_Data_Unlock();
        send_ok = ThingsBoard_SendTelemetry(&local_snapshot);
      }
      else if (g_system_mode != APP_MODE_CONTINUOUS)
      {
        /* Do not burn 45s per remaining sample in the same dead-zone wake window. */
        g_wake_net_failed = true;
      }

      if (send_ok)
      {
        if (sd_ok)
        {
          (void)App_Data_SD_MarkSent(sent_flag_offset);
        }
        g_tb_upload_count++;
        g_tb_retry_count = 0U;

        /* Xac nhan phien ban moi ("fw_state":"UPDATED") ngay khi ket noi ThingsBoard sau reset OTA */
        OtaManager_ReportBootStatus();

        bool periodic = local_snapshot.system_mode != APP_MODE_CONTINUOUS ||
                        g_system_mode != APP_MODE_CONTINUOUS;
        if (periodic || (g_tb_upload_count % APP_OTA_POLL_EVERY_N_UPLOADS) == 0U)
        {
          ota_poll_pending = true;
        }
        if ((uint32_t)(HAL_GetTick() - g_cycle_start_tick) < APP_CYCLE_TIMEOUT_MS)
        {
          App_SyncConfig(periodic || (g_tb_upload_count % 6U) == 0U);
        }

        /* Ưu tiên lệnh và OTA trước khi gửi bù SD. Nếu hết ngân sách thời gian,
         * giữ yêu cầu OTA sang lần gửi thành công tiếp theo. */
        if ((ota_poll_pending || g_system_mode != APP_MODE_CONTINUOUS) &&
            (uint32_t)(HAL_GetTick() - g_cycle_start_tick) < APP_CYCLE_TIMEOUT_MS)
        {
          (void)OtaManager_ProcessWakeCycle();
          ota_poll_pending = false;
        }
        if ((uint32_t)(HAL_GetTick() - g_cycle_start_tick) < APP_CYCLE_TIMEOUT_MS)
        {
          ThingsBoard_ProcessStoreAndForward(g_cycle_start_tick, g_app_cfg.continuous_delay_sec * 1000UL);
        }
      }

      ThingsBoard_HandleFailureCount(send_ok);

      if (g_system_mode != 0U)
      {
        uint32_t sleep_sec = g_system_mode == APP_MODE_STOP ? g_app_cfg.stop_time_sec : g_app_cfg.sleep_time_sec;
        g_tb_wait_start_tick  = HAL_GetTick();
        g_tb_wait_interval_ms = sleep_sec * 1000UL;
        g_tb_upload_pending   = false;
        g_tb_retry_count      = 0U;
      }
      else if (send_ok)
      {
        /* Che do gui du lieu lien tuc khong sleep: san sang gui ngay o chu ky 5s tiep theo */
        g_tb_wait_start_tick  = HAL_GetTick();
        g_tb_wait_interval_ms = 0UL;
        g_tb_upload_pending   = true;
        g_tb_retry_count      = 0U;
      }
      else
      {
        /* Gian cach thu lai (60s -> 120s -> 240s -> max 300s) de khong lam treo vong lap 5s khi mat song */
        uint32_t retry_sec = (uint32_t)APP_TB_RETRY_INTERVAL_SEC << g_tb_retry_count;
        if (retry_sec > APP_TB_RETRY_BACKOFF_MAX_SEC)
        {
          retry_sec = APP_TB_RETRY_BACKOFF_MAX_SEC;
        }
        if (g_tb_retry_count < 3U)
        {
          g_tb_retry_count++;
        }
        g_tb_wait_start_tick  = HAL_GetTick();
        g_tb_wait_interval_ms = retry_sec * 1000UL;
        g_tb_upload_pending   = false;
      }
      App_UpdateTbCountdown(HAL_GetTick());
    }
    else
    {
      if (!upload_due)
      {
        App_UpdateTbCountdown(now_tick);
      }
      else
      {
        App_Data_Lock();
        data->sim_registered = false;
        App_Data_Unlock();
      }
    }

    App_Data_Lock();
    data->send_success = send_ok;
    App_Data_Unlock();

    g_stack_hwm_telemetry = uxTaskGetStackHighWaterMark(NULL);

    /* Bao hoan thanh Pha 2 cho PowerSleepTask */
    (void)osEventFlagsSet(g_app_events, APP_EVT_TELEMETRY_DONE);
  }
  /* USER CODE END StartTelemetryTask */
}

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM4 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM4)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  if (CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk)
  {
    while (1)
    {
    }
  }
  NVIC_SystemReset();
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
