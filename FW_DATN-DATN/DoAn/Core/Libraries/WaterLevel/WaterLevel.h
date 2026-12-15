/*
 * WaterLevel.h
 *
 *  Created on: Nov 27, 2026
 *      Author: LeTienDuc
 */

#ifndef LIBRARIES_WATERLEVEL_WATERLEVEL_H_
#define LIBRARIES_WATERLEVEL_WATERLEVEL_H_


#include "app_config.h"
#include <stdint.h>

/* Sensitivity at PA1, V/mA, including the parallel load of the input divider. */
#define WATER_ADC_VREF         APP_ADC_VDDA_V
#define WATER_CIRCUIT_COEFF    (APP_WATER_FRONTEND_GAIN * APP_WATER_SHUNT_OHM / \
                               (1000.0f * (1.0f + APP_WATER_SHUNT_OHM / APP_WATER_INPUT_LOAD_OHM)))
#define WATER_SENSOR_MAX_CM    APP_WATER_MAX_CM
#define WATER_ZERO_CURRENT_MA  APP_WATER_ZERO_CURRENT_MA
#define WATER_CURR_MIN_VALID_MA APP_WATER_CURRENT_MIN_MA
#define WATER_CURR_MAX_VALID_MA APP_WATER_CURRENT_MAX_MA
#define WATER_EMA_ALPHA        0.15f

typedef enum
{
  WATER_LEVEL_OK              = 0,
  WATER_LEVEL_ERR_BROKEN_WIRE = 1, // I < 3.8mA (dut day)
  WATER_LEVEL_ERR_OVERCURRENT = 2, // I > 20.5mA (loi cam bien)
  WATER_LEVEL_ERR_ADC         = 3  // Loi doc ADC
} WaterLevel_Status_t;

typedef struct
{
  /* Phan cung */
  ADC_HandleTypeDef *hadc;
  GPIO_TypeDef      *pwr_port;
  uint16_t           pwr_pin;

  /* Tham so hieu chuan */
  float max_range_cm;
  float zero_current_mA;
  float full_current_mA;
  float ema_alpha;

  /* Trang thai loc & chan doan */
  bool                adc_calibrated;
  uint32_t            last_sample_tick;
  uint8_t             is_first_read;
  WaterLevel_Status_t status;

  /* Gia tri do (xem truc tiep tren Live Expressions) */
  uint32_t adc_raw;
  float    voltage_adc;
  float    current_mA;
  float    level_raw_cm;
  float    level_cm;
} WaterLevel_HandleTypeDef;

/* Khai bao ham */
void  WaterLevel_Init(WaterLevel_HandleTypeDef *hwl,
                      ADC_HandleTypeDef *hadc,
                      GPIO_TypeDef *pwr_port,
                      uint16_t pwr_pin);

void  WaterLevel_ResetFilter(WaterLevel_HandleTypeDef *hwl);
float WaterLevel_ReadCM(WaterLevel_HandleTypeDef *hwl);


#endif /* LIBRARIES_WATERLEVEL_WATERLEVEL_H_ */
