/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for Bootloader main.c file.
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"
#include <stdint.h>
#include <stdbool.h>

/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

void Error_Handler(void);

/* Hardware pin mapping (matching DoAn main.h) */
#define ON_OFF_12V_Pin              GPIO_PIN_2
#define ON_OFF_12V_GPIO_Port        GPIOC
#define DE_RE_RS485_Pin             GPIO_PIN_1
#define DE_RE_RS485_GPIO_Port       GPIOB
#define SIM_RESET_Pin               GPIO_PIN_12
#define SIM_RESET_GPIO_Port         GPIOB
#define SIM_PWR_Pin                 GPIO_PIN_13
#define SIM_PWR_GPIO_Port           GPIOB
#define SIM_DTR_Pin                 GPIO_PIN_11
#define SIM_DTR_GPIO_Port           GPIOA
#define SPI1_SCK_SD_Pin             GPIO_PIN_3
#define SPI1_SCK_SD_GPIO_Port       GPIOB
#define SPI1_MISO_SD_Pin            GPIO_PIN_4
#define SPI1_MISO_SD_GPIO_Port      GPIOB
#define SPI1_MOSI_SD_Pin            GPIO_PIN_5
#define SPI1_MOSI_SD_GPIO_Port      GPIOB
#define CS_SD_Pin                   GPIO_PIN_9
#define CS_SD_GPIO_Port             GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
