/*
 * WaterLevel.c
 *
 *  Created on: Nov 27, 2026
 *      Author: LeTienDuc
 */


#include "WaterLevel.h"
#include "sensor_adc.h"

/**
  * @brief  Khoi tao cam bien, dua chan nguon ve LOW an toan va hieu chuan ADC
  */
void WaterLevel_Init(WaterLevel_HandleTypeDef *hwl,
                     ADC_HandleTypeDef *hadc,
                     GPIO_TypeDef *pwr_port,
                     uint16_t pwr_pin)
{
  if (hwl == NULL) return;
  hwl->hadc            = hadc;
  hwl->pwr_port        = pwr_port;
  hwl->pwr_pin         = pwr_pin;

  hwl->max_range_cm    = WATER_SENSOR_MAX_CM;
  hwl->zero_current_mA = WATER_ZERO_CURRENT_MA;
  hwl->full_current_mA = APP_WATER_FULL_CURRENT_MA;
  hwl->ema_alpha       = WATER_EMA_ALPHA;

  hwl->is_first_read   = 1;
  hwl->status          = WATER_LEVEL_ERR_ADC;
  hwl->adc_raw         = 0;
  hwl->voltage_adc     = 0.0f;
  hwl->current_mA      = 0.0f;
  hwl->level_raw_cm    = 0.0f;
  hwl->level_cm        = 0.0f;

  /* Giu chan nguon 12V o muc LOW an toan truoc khi bat */
  if (hwl->pwr_port != NULL)
  {
    HAL_GPIO_WritePin(hwl->pwr_port, hwl->pwr_pin, GPIO_PIN_RESET);
  }

  /* Hieu chuan (Calibrate) ADC1 tren STM32F103 */
  hwl->last_sample_tick = 0U;
  hwl->adc_calibrated = hadc != NULL && HAL_ADCEx_Calibration_Start(hadc) == HAL_OK;
}

/**
  * @brief  Reset bo loc EMA
  */
void WaterLevel_ResetFilter(WaterLevel_HandleTypeDef *hwl)
{
  hwl->is_first_read = 1;
}

/**
  * @brief  Doc va tinh toan muc nuoc (cm) qua 2 tang loc (Trimmed Mean + EMA)
  * @retval Muc nuoc tinh bang cm
  */
float WaterLevel_ReadCM(WaterLevel_HandleTypeDef *hwl)
{
  if (hwl == NULL) return 0.0f;

  float adc_mean = 0.0f;
  if (!(hwl->full_current_mA > hwl->zero_current_mA) ||
      !SensorAdc_ReadTrimmed(hwl->hadc, &hwl->adc_calibrated, &adc_mean)) {
    hwl->status = WATER_LEVEL_ERR_ADC;
    hwl->is_first_read = 1U;
    hwl->current_mA = 0.0f;
    return hwl->level_cm;
  }

  uint32_t now = HAL_GetTick();
  hwl->adc_raw     = (uint32_t)(adc_mean + 0.5f);
  hwl->voltage_adc = adc_mean * WATER_ADC_VREF / SENSOR_ADC_FULL_SCALE;
  hwl->current_mA  = hwl->voltage_adc / WATER_CIRCUIT_COEFF;

  /* Chan doan loi dut day hoac qua dong */
  if (hwl->current_mA < WATER_CURR_MIN_VALID_MA)
  {
    hwl->is_first_read = 1U;
    hwl->status       = WATER_LEVEL_ERR_BROKEN_WIRE;
    hwl->level_raw_cm = 0.0f;
    hwl->level_cm     = 0.0f;
    return 0.0f;
  }
  else if (hwl->current_mA > WATER_CURR_MAX_VALID_MA)
  {
    hwl->is_first_read = 1U;
    hwl->status       = WATER_LEVEL_ERR_OVERCURRENT;
    hwl->level_raw_cm = hwl->max_range_cm;
    hwl->level_cm     = hwl->max_range_cm;
    return hwl->max_range_cm;
  }
  else
  {
    hwl->status = WATER_LEVEL_OK;
  }

  /* Quy doi sang muc nuoc (cm) tren thang do 4-20mA (span giua hai moc hieu chuan) */
  if (hwl->current_mA <= hwl->zero_current_mA)
  {
    hwl->level_raw_cm = 0.0f;
  }
  else
  {
    hwl->level_raw_cm = ((hwl->current_mA - hwl->zero_current_mA) / (hwl->full_current_mA - hwl->zero_current_mA)) * hwl->max_range_cm;
    if (hwl->level_raw_cm > hwl->max_range_cm)
    {
      hwl->level_raw_cm = hwl->max_range_cm;
    }
  }

  /* Tang 2: Loc lam muot EMA */
  if (hwl->is_first_read)
  {
    hwl->level_cm      = hwl->level_raw_cm;
    hwl->is_first_read = 0;
  }
  else
  {
    float weight = SensorAdc_EmaWeight(hwl->ema_alpha, now - hwl->last_sample_tick);
    hwl->level_cm += weight * (hwl->level_raw_cm - hwl->level_cm);
  }
  hwl->last_sample_tick = now;

  return hwl->level_cm;
}
