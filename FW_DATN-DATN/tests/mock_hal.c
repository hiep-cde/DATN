#include "stm32f1xx_hal.h"
#include "app_data.h"
#include "app_power.h"
#include "SimA7670C.h"
#include <string.h>

GPIO_TypeDef stub_gpioa;
GPIO_TypeDef stub_gpiob;
GPIO_TypeDef stub_gpioc;
GPIO_TypeDef stub_gpiod;
IWDG_TypeDef stub_iwdg;
RTC_TypeDef  stub_rtc;
BKP_TypeDef  stub_bkp;
RCC_TypeDef  stub_rcc;
EXTI_TypeDef stub_exti;
uint32_t     stub_tick_ms = 1U;
uint32_t     stub_nvic_reset_count = 0U;
int          stub_lse_ready = 1;
int          stub_lsi_ready = 1;
int          stub_rtc_hw_ready = 0;

uint8_t           stub_uart_rx_data[64];
uint16_t          stub_uart_rx_len = 0U;
HAL_StatusTypeDef stub_uart_rx_status = HAL_OK;

volatile uint8_t g_system_mode = 0U;

typedef struct {
    char     name[24];
    uint8_t  data[128];
    uint32_t len;
    bool     valid;
} MockSdFile_t;

static MockSdFile_t s_mock_files[2];

void mock_sd_reset(void) {
    memset(s_mock_files, 0, sizeof(s_mock_files));
}

void mock_sd_put(const char *filename, const void *buf, uint32_t len) {
    for (size_t i = 0; i < 2; i++) {
        if (!s_mock_files[i].valid || strcmp(s_mock_files[i].name, filename) == 0) {
            strncpy(s_mock_files[i].name, filename, sizeof(s_mock_files[i].name) - 1U);
            s_mock_files[i].name[sizeof(s_mock_files[i].name) - 1U] = '\0';
            uint32_t n = (len <= sizeof(s_mock_files[i].data)) ? len : (uint32_t)sizeof(s_mock_files[i].data);
            memcpy(s_mock_files[i].data, buf, n);
            s_mock_files[i].len = len;
            s_mock_files[i].valid = true;
            return;
        }
    }
}

uint32_t HAL_GetTick(void) {
    if (stub_rtc_hw_ready) {
        stub_rtc.CRL |= RTC_CRL_RSF | RTC_CRL_RTOFF;
    }
    return stub_tick_ms;
}

void HAL_Delay(uint32_t ms) {
    stub_tick_ms += ms;
}

void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state) {
    if (port == NULL) return;
    if (state == GPIO_PIN_SET) port->ODR |= pin;
    else port->ODR &= ~pin;
}

void HAL_PWR_EnableBkUpAccess(void) {}
void HAL_NVIC_SetPriority(int irqn, uint32_t prio, uint32_t sub) { (void)irqn; (void)prio; (void)sub; }
void HAL_NVIC_EnableIRQ(int irqn) { (void)irqn; }
void HAL_NVIC_ClearPendingIRQ(int irqn) { (void)irqn; }

HAL_StatusTypeDef HAL_RCCEx_PeriphCLKConfig(RCC_PeriphCLKInitTypeDef *cfg) {
    if (cfg != NULL) {
        stub_rcc.BDCR = (stub_rcc.BDCR & ~RCC_BDCR_RTCSEL) | cfg->RTCClockSelection;
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *huart, uint8_t *data, uint16_t size, uint32_t timeout) {
    (void)huart; (void)data; (void)size; (void)timeout;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Receive(UART_HandleTypeDef *huart, uint8_t *data, uint16_t size, uint32_t timeout) {
    (void)huart; (void)timeout;
    if (data != NULL && stub_uart_rx_len >= size) {
        memcpy(data, stub_uart_rx_data, size);
    }
    return stub_uart_rx_status;
}

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *data, uint16_t size) {
    (void)huart; (void)data; (void)size;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Abort(UART_HandleTypeDef *huart) { (void)huart; return HAL_OK; }
HAL_StatusTypeDef HAL_UART_AbortReceive(UART_HandleTypeDef *huart) { (void)huart; return HAL_OK; }

HAL_StatusTypeDef HAL_FLASH_Unlock(void) { return HAL_OK; }
HAL_StatusTypeDef HAL_FLASH_Lock(void) { return HAL_OK; }
HAL_StatusTypeDef HAL_FLASHEx_Erase(FLASH_EraseInitTypeDef *pEraseInit, uint32_t *PageError) {
    (void)pEraseInit;
    if (PageError) *PageError = 0xFFFFFFFFU;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_FLASH_Program(uint32_t TypeProgram, uint32_t Address, uint64_t Data) {
    (void)TypeProgram; (void)Address; (void)Data;
    return HAL_OK;
}

void NVIC_SystemReset(void) {
    stub_nvic_reset_count++;
}

void Error_Handler(void) {}
void App_Iwdg_Refresh(void) {}

static SensorData_t s_mock_sensor_data;
void App_Data_Lock(void) {}
void App_Data_Unlock(void) {}
SensorData_t *App_Data_Get(void) { return &s_mock_sensor_data; }

bool App_Data_SD_ReadFile(const char *filename, void *buf, uint32_t len) {
    if (filename == NULL || buf == NULL) return false;
    for (size_t i = 0; i < 2; i++) {
        if (s_mock_files[i].valid && strcmp(s_mock_files[i].name, filename) == 0 && s_mock_files[i].len == len) {
            memcpy(buf, s_mock_files[i].data, len);
            return true;
        }
    }
    return false;
}

bool App_Data_SD_WriteFileAtomic(const char *filename, const char *tmp_filename, const void *buf, uint32_t len) {
    (void)tmp_filename;
    mock_sd_put(filename, buf, len);
    return true;
}

bool App_Data_SD_GetUnsentRecord(char *out_line, size_t max_len, uint32_t *out_file_offset) {
    (void)out_line; (void)max_len; (void)out_file_offset;
    return false;
}
bool App_Data_SD_MarkSent(uint32_t file_offset) { (void)file_offset; return true; }
void App_Data_SD_SkipMalformedRecord(void) {}
void App_Data_SD_Unmount(void) {}

char     stub_last_pub_topic[64];
char     stub_last_pub_payload[1024];
uint16_t stub_last_pub_len = 0U;
uint32_t stub_pub_count = 0U;

A7670C_Status_t A7670C_PowerOn(A7670C_Handle_t *dev) { (void)dev; return A7670C_OK; }
A7670C_Status_t A7670C_HardwareReset(A7670C_Handle_t *dev) { (void)dev; return A7670C_OK; }
A7670C_Status_t A7670C_EnterDtrSleep(A7670C_Handle_t *dev) { (void)dev; return A7670C_OK; }
A7670C_Status_t A7670C_WakeUpFromDtrSleep(A7670C_Handle_t *dev) { (void)dev; return A7670C_OK; }
A7670C_Status_t A7670C_HardPowerOff(A7670C_Handle_t *dev) { (void)dev; return A7670C_OK; }
A7670C_Status_t A7670C_Ping(A7670C_Handle_t *dev) { (void)dev; return A7670C_OK; }
A7670C_Status_t A7670C_AutoRegisterNetwork(A7670C_Handle_t *dev, uint32_t timeout_ms) {
    (void)dev; (void)timeout_ms; return A7670C_OK;
}
A7670C_Status_t A7670C_GetSignalQuality(A7670C_Handle_t *dev) { (void)dev; return A7670C_OK; }
A7670C_Status_t A7670C_SendAtCommand(A7670C_Handle_t *dev, const char *cmd, const char *expected_rsp, uint32_t timeout_ms) {
    (void)dev; (void)cmd; (void)expected_rsp; (void)timeout_ms; return A7670C_OK;
}
size_t A7670C_CopyLastResponse(const A7670C_Handle_t *dev, char *dst, size_t dst_size) {
    (void)dev; if (dst && dst_size) dst[0] = '\0'; return 0U;
}
A7670C_Status_t A7670C_MqttSubscribe(A7670C_Handle_t *dev, const char *topic, uint8_t qos, uint32_t timeout_ms) {
    (void)dev; (void)topic; (void)qos; (void)timeout_ms; return A7670C_OK;
}
A7670C_Status_t A7670C_MqttPublish(A7670C_Handle_t *dev, const char *topic, const uint8_t *payload,
                                   uint16_t payload_len, uint8_t qos, uint32_t timeout_ms) {
    (void)dev; (void)qos; (void)timeout_ms;
    stub_pub_count++;
    if (topic != NULL) {
        strncpy(stub_last_pub_topic, topic, sizeof(stub_last_pub_topic) - 1U);
        stub_last_pub_topic[sizeof(stub_last_pub_topic) - 1U] = '\0';
    }
    if (payload != NULL) {
        uint16_t n = (payload_len < sizeof(stub_last_pub_payload) - 1U)
                     ? payload_len : (uint16_t)(sizeof(stub_last_pub_payload) - 1U);
        memcpy(stub_last_pub_payload, payload, n);
        stub_last_pub_payload[n] = '\0';
        stub_last_pub_len = payload_len;
    }
    return A7670C_OK;
}
A7670C_Status_t A7670C_MqttPollRx(A7670C_Handle_t *dev, char *topic_buf, uint16_t topic_cap, uint16_t *out_topic_len,
                                  uint8_t *payload_buf, uint16_t payload_cap, uint16_t *out_payload_len,
                                  uint32_t timeout_ms, bool scan_from_last_rsp) {
    (void)dev; (void)topic_buf; (void)topic_cap; (void)out_topic_len;
    (void)payload_buf; (void)payload_cap; (void)out_payload_len;
    (void)timeout_ms; (void)scan_from_last_rsp;
    return A7670C_ERR_TIMEOUT;
}
