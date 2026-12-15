/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f1xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */
extern volatile uint8_t g_system_mode;
/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define ON_OFF_12V_Pin GPIO_PIN_2
#define ON_OFF_12V_GPIO_Port GPIOC
#define ADC1_WaterLevel_Pin GPIO_PIN_1
#define ADC1_WaterLevel_GPIO_Port GPIOA
#define UART2_TX_EXT_Pin GPIO_PIN_2
#define UART2_TX_EXT_GPIO_Port GPIOA
#define UART_RX_EXT_Pin GPIO_PIN_3
#define UART_RX_EXT_GPIO_Port GPIOA
#define ADC2_Battery_Pin GPIO_PIN_5
#define ADC2_Battery_GPIO_Port GPIOA
#define DE_RE_RS485_Pin GPIO_PIN_1
#define DE_RE_RS485_GPIO_Port GPIOB
#define UART3_TX_RS485_Pin GPIO_PIN_10
#define UART3_TX_RS485_GPIO_Port GPIOB
#define UART3_RX_RS485_Pin GPIO_PIN_11
#define UART3_RX_RS485_GPIO_Port GPIOB
#define SIM_RESET_Pin GPIO_PIN_12
#define SIM_RESET_GPIO_Port GPIOB
#define SIM_PWR_Pin GPIO_PIN_13
#define SIM_PWR_GPIO_Port GPIOB
#define UART1_TX_SIM_A7670C_Pin GPIO_PIN_9
#define UART1_TX_SIM_A7670C_GPIO_Port GPIOA
#define UART1_RX_SIM_A7670C_Pin GPIO_PIN_10
#define UART1_RX_SIM_A7670C_GPIO_Port GPIOA
#define SIM_DTR_Pin GPIO_PIN_11
#define SIM_DTR_GPIO_Port GPIOA
#define UART4_TX_GPS_Pin GPIO_PIN_10
#define UART4_TX_GPS_GPIO_Port GPIOC
#define UART4_RX_GPS_Pin GPIO_PIN_11
#define UART4_RX_GPS_GPIO_Port GPIOC
#define SPI1_SCK_SD_Pin GPIO_PIN_3
#define SPI1_SCK_SD_GPIO_Port GPIOB
#define SPI1_MISO_SD_Pin GPIO_PIN_4
#define SPI1_MISO_SD_GPIO_Port GPIOB
#define SPI1_MOSI_SD_Pin GPIO_PIN_5
#define SPI1_MOSI_SD_GPIO_Port GPIOB
#define CS_SD_Pin GPIO_PIN_9
#define CS_SD_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
