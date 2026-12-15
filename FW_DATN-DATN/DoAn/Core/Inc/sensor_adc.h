/* ADC acquisition shared by PA1 (water) and PA5 (battery), called from the sensor task. */
#ifndef SENSOR_ADC_H
#define SENSOR_ADC_H

#include "stm32f1xx_hal.h"
#include "cmsis_os.h"
#include <stdbool.h>

#define SENSOR_ADC_SAMPLES       20U
#define SENSOR_ADC_TRIM           5U
#define SENSOR_ADC_MIN_VALID     16U
#define SENSOR_ADC_FULL_SCALE  4095U

/* Keep the fractional ADC count after discarding five extremes at each end.
 * One RTOS tick between attempts spreads the samples; it is not a 50 Hz notch filter. */
static inline bool SensorAdc_ReadTrimmed(ADC_HandleTypeDef *adc, bool *calibrated, float *mean)
{
    if (adc == NULL) return false;
    if (!*calibrated) {
        *calibrated = HAL_ADCEx_Calibration_Start(adc) == HAL_OK;
        if (!*calibrated) return false;
    }
    uint16_t sorted[SENSOR_ADC_SAMPLES];
    unsigned count = 0U;
    for (unsigned i = 0U; i < SENSOR_ADC_SAMPLES; ++i) {
        HAL_StatusTypeDef status = HAL_ADC_Start(adc);
        if (status == HAL_OK) status = HAL_ADC_PollForConversion(adc, 3U);
        uint32_t value = status == HAL_OK ? HAL_ADC_GetValue(adc) : UINT32_MAX;
        if (HAL_ADC_Stop(adc) != HAL_OK) {
            *calibrated = false;
            return false;
        }
        if (value <= SENSOR_ADC_FULL_SCALE) {
            unsigned j = count++;
            while (j > 0U && sorted[j - 1U] > value) {
                sorted[j] = sorted[j - 1U];
                --j;
            }
            sorted[j] = (uint16_t)value;
        }
        osDelay(1U);
    }
    if (count < SENSOR_ADC_MIN_VALID) return false;
    uint32_t sum = 0U;
    for (unsigned j = SENSOR_ADC_TRIM; j < count - SENSOR_ADC_TRIM; ++j) sum += sorted[j];
    *mean = (float)sum / (float)(count - 2U * SENSOR_ADC_TRIM);
    return true;
}

/* First-order low-pass. The configured alpha is the weight at the default 5 s cadence. */
static inline float SensorAdc_EmaWeight(float alpha, uint32_t elapsed_ms)
{
    if (!(alpha > 0.0f && alpha < 1.0f)) return 1.0f;
    float tau_ms = 5000.0f * (1.0f - alpha) / alpha;
    return (float)elapsed_ms / (tau_ms + (float)elapsed_ms);
}
#endif
