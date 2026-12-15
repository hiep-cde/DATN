/*
 * Battery.c
 *
 *  Created on: Nov 27, 2026
 *      Author: LeTienDuc
 */

#include "Battery.h"
#include "sensor_adc.h"

/* Ước lượng dung lượng từ điện áp Li-ion 1S; tải, nhiệt độ và lão hóa ảnh hưởng kết quả. */
typedef struct
{
  float voltage;
  float percent;
} Battery_LUT_t;

static const Battery_LUT_t s_liion_lut[] = {
  { BAT_VOLT_MAX, 100.0f },
  { 4.10f,  90.0f },
  { 4.00f,  80.0f },
  { 3.92f,  70.0f },
  { 3.85f,  60.0f },
  { 3.79f,  50.0f },
  { 3.74f,  40.0f },
  { 3.68f,  30.0f },
  { 3.60f,  20.0f },
  { 3.48f,  10.0f },
  { 3.30f,   5.0f },
  { BAT_VOLT_MIN,   0.0f }
};

#define BAT_LUT_SIZE (sizeof(s_liion_lut) / sizeof(s_liion_lut[0]))

/**
 * @brief  Quy doi dien ap sang phan tram pin bang noi suy tuyen tinh tung doan (LUT)
 */
static float Battery_VoltageToPercent(float voltage)
{
  if (voltage >= s_liion_lut[0].voltage)
  {
    return 100.0f;
  }
  if (voltage <= s_liion_lut[BAT_LUT_SIZE - 1].voltage)
  {
    return 0.0f;
  }

  for (uint8_t i = 0; i < BAT_LUT_SIZE - 1; i++)
  {
    float v_high = s_liion_lut[i].voltage;
    float v_low  = s_liion_lut[i + 1].voltage;

    if (voltage <= v_high && voltage >= v_low)
    {
      float p_high = s_liion_lut[i].percent;
      float p_low  = s_liion_lut[i + 1].percent;
      return p_low + ((voltage - v_low) / (v_high - v_low)) * (p_high - p_low);
    }
  }

  return 0.0f;
}

/**
 * @brief  Khoi tao struct do pin va hieu chuan ADC
 */
void Battery_Init(Battery_HandleTypeDef *hbat, ADC_HandleTypeDef *hadc)
{
  if (hbat == NULL || hadc == NULL)
  {
    return;
  }

  hbat->hadc          = hadc;
  hbat->divider_ratio = BAT_DIVIDER_RATIO;
  hbat->volt_min      = BAT_VOLT_MIN;
  hbat->volt_max      = BAT_VOLT_MAX;
  hbat->ema_alpha     = BAT_EMA_ALPHA;

  hbat->is_first_read = 1;
  hbat->sample_valid  = false;
  hbat->adc_raw       = 0;
  hbat->voltage_adc   = 0.0f;
  hbat->voltage_raw   = 0.0f;
  hbat->voltage_bat   = 0.0f;
  hbat->percent       = 0.0f;

  /* Hieu chuan ADC tren STM32F103 */
  hbat->last_sample_tick = 0U;
  hbat->adc_calibrated = HAL_ADCEx_Calibration_Start(hadc) == HAL_OK;
}

/**
 * @brief  Reset bo loc EMA (dung khi vua cam/rut sac hoac thay pin)
 */
void Battery_ResetFilter(Battery_HandleTypeDef *hbat)
{
  if (hbat == NULL)
  {
    return;
  }
  hbat->is_first_read = 1;
}

/**
 * @brief  Doc dien ap va tinh phan tram pin (0.0f - 100.0f)
 * @note   Chi goi ham nay ben trong FreeRTOS Task (sau osKernelStart)
 */
float Battery_ReadPercent(Battery_HandleTypeDef *hbat)
{
  if (hbat == NULL)
  {
    return 0.0f;
  }

  float adc_mean = 0.0f;
  hbat->sample_valid = SensorAdc_ReadTrimmed(hbat->hadc, &hbat->adc_calibrated, &adc_mean)
                    && adc_mean > 0.0f && adc_mean < SENSOR_ADC_FULL_SCALE;
  if (!hbat->sample_valid) {
    Battery_ResetFilter(hbat);
    return hbat->percent;
  }

  uint32_t now = HAL_GetTick();
  hbat->adc_raw     = (uint32_t)(adc_mean + 0.5f);
  hbat->voltage_adc = adc_mean * BAT_ADC_VREF / SENSOR_ADC_FULL_SCALE;
  hbat->voltage_raw = hbat->voltage_adc * hbat->divider_ratio;

  /* Tang 2: Loc lam muot EMA cho dien ap pin */
  if (hbat->is_first_read)
  {
    hbat->voltage_bat   = hbat->voltage_raw;
    hbat->is_first_read = 0;
  }
  else
  {
    float weight = SensorAdc_EmaWeight(hbat->ema_alpha, now - hbat->last_sample_tick);
    hbat->voltage_bat += weight * (hbat->voltage_raw - hbat->voltage_bat);
  }
  hbat->last_sample_tick = now;

  /* Quy doi sang phan tram pin */
  hbat->percent = Battery_VoltageToPercent(hbat->voltage_bat);

  return hbat->percent;
}
