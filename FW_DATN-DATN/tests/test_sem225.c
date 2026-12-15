#include "test_common.h"
#include "../DoAn/Core/Libraries/SEM225/SEM225.c"

extern uint8_t           stub_uart_rx_data[64];
extern uint16_t          stub_uart_rx_len;
extern HAL_StatusTypeDef stub_uart_rx_status;

static void make_sem225_frame(const uint16_t regs[9], uint8_t addr) {
    stub_uart_rx_data[0] = addr;
    stub_uart_rx_data[1] = 0x03U;
    stub_uart_rx_data[2] = 18U;
    for (unsigned i = 0; i < 9U; i++) {
        stub_uart_rx_data[3U + 2U * i] = (uint8_t)(regs[i] >> 8);
        stub_uart_rx_data[4U + 2U * i] = (uint8_t)(regs[i] & 0xFFU);
    }
    uint16_t crc = SEM225_CalcCRC16(stub_uart_rx_data, 21U);
    stub_uart_rx_data[21] = (uint8_t)(crc & 0xFFU);
    stub_uart_rx_data[22] = (uint8_t)(crc >> 8);
    stub_uart_rx_len = 23U;
    stub_uart_rx_status = HAL_OK;
}

void run_sem225_tests(void) {
    /* 1. Modbus CRC16 check on standard read holding registers request */
    const uint8_t req[6] = {0x01U, 0x03U, 0x00U, 0x00U, 0x00U, 0x09U};
    uint16_t crc = SEM225_CalcCRC16(req, 6U);
    TEST_ASSERT(crc == 0xCC85U);

    USART_TypeDef usart3 = {0};
    UART_HandleTypeDef huart3 = {.Instance = &usart3};
    SEM225_Handle_t dev;
    SEM225_Init(&dev, &huart3, GPIOB, GPIO_PIN_1, 0x01U);

    /* 2. Negative two's complement temperature (-10.0 C = 0xFF9C) and zero moisture */
    const uint16_t regs_neg[9] = {0U, 0xFF9CU, 1200U, 65U, 12U, 24U, 36U, 500U, 750U};
    make_sem225_frame(regs_neg, 0x01U);
    TEST_ASSERT(SEM225_ReadAll(&dev) == SEM225_OK);
    TEST_ASSERT(dev.data.valid == 1U);
    TEST_ASSERT_NEAR(dev.data.moisture, 0.0f, 0.01f);
    TEST_ASSERT_NEAR(dev.data.temperature, -10.0f, 0.01f);
    TEST_ASSERT_NEAR(dev.data.ph, 6.5f, 0.01f);
    TEST_ASSERT(dev.data.ec == 1200U && dev.data.nitrogen == 12U && dev.data.tds == 750U);

    /* 3. Corrupted CRC must invalidate data */
    stub_uart_rx_data[21] ^= 0xFFU;
    TEST_ASSERT(SEM225_ReadAll(&dev) == SEM225_CRC_ERROR);
    TEST_ASSERT(dev.data.valid == 0U);
}
