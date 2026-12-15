/*
 * Battery.h
 *
 *  Created on: Nov 27, 2026
 *      Author: LeTienDuc
 */

#ifndef INC_BATTERY_H_
#define INC_BATTERY_H_

#include "app_config.h"
#include <stdint.h>
#include <stdbool.h>

/* ==================== CAU HINH THONG SO ==================== */
#define BAT_ADC_VREF          APP_ADC_VDDA_V
#define BAT_DIVIDER_RATIO     APP_BAT_DIVIDER_RATIO
#define BAT_VOLT_MIN          APP_BAT_VOLT_MIN
#define BAT_VOLT_MAX          APP_BAT_VOLT_MAX

/* He so loc EMA (0.0 < alpha <= 1.0; cang nho loc cang muot) */
#define BAT_EMA_ALPHA           0.15f

/* ==================== CAU TRUC DU LIEU ==================== */
typedef struct
{
  ADC_HandleTypeDef *hadc;      /* Con tro handle ADC (vi du &hadc2) */
  float divider_ratio;          /* Ty le cau chia ap */
  float volt_min;               /* Dien ap pin can (0%) */
  float volt_max;               /* Dien ap pin day (100%) */
  float ema_alpha;              /* He so bo loc EMA */

  uint8_t  is_first_read;       /* Co danh dau lan doc dau tien */
  bool     adc_calibrated;
  uint32_t last_sample_tick;
  bool     sample_valid;        /* ADC supplied enough valid readings this cycle */
  uint32_t adc_raw;             /* Gia tri ADC sau loc Trimmed Mean */
  float    voltage_adc;         /* Dien ap tai chan ADC (V) */
  float    voltage_raw;         /* Dien ap cua luot do nay sau loc cat ngon (V) */
  float    voltage_bat;         /* Dien ap pin sau loc EMA (V) */
  float    percent;             /* Phan tram pin (0.0f - 100.0f) */
} Battery_HandleTypeDef;

/* ==================== KHAI BAO HAM ==================== */
void  Battery_Init(Battery_HandleTypeDef *hbat, ADC_HandleTypeDef *hadc);
void  Battery_ResetFilter(Battery_HandleTypeDef *hbat);
float Battery_ReadPercent(Battery_HandleTypeDef *hbat);

#endif /* INC_BATTERY_H_ */
