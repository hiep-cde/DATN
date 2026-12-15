/*
 * SEM225.c
 *
 *  Created on: Nov 27, 2026
 *      Author: LeTienDuc
 */

/**
 * @file    sem225.c
 * @brief   Hien thuc thu vien cam bien dat 9-in-1 SEM225 (Modbus RTU)
 */

#include "SEM225.h"
#include "cmsis_os.h"
#include <string.h>

/* ==================== HAM NOI BO (STATIC) ==================== */

static void SEM225_SafeDelayMs(uint32_t ms)
{
    if (osKernelGetState() == osKernelRunning) {
        osDelay(ms);
    } else {
        HAL_Delay(ms);
    }
}

/**
 * @brief Tinh ma kiem tra Modbus CRC16 (Poly 0xA001)
 */
static uint16_t SEM225_CalcCRC16(const uint8_t *buf, uint16_t len)
{
    uint16_t crc = 0xFFFFU;
    for (uint16_t i = 0; i < len; i++) {
        crc ^= (uint16_t)buf[i];
        for (uint8_t j = 0; j < 8U; j++) {
            if (crc & 0x0001U) {
                crc = (crc >> 1U) ^ 0xA001U;
            } else {
                crc >>= 1U;
            }
        }
    }
    return crc;
}

/**
 * @brief Xoa sach rac trong bo dem nhan UART truoc khi giao tiep
 */
static void SEM225_FlushRx(UART_HandleTypeDef *huart)
{
    (void)HAL_UART_Abort(huart);
    for (uint8_t i = 0; i < 4U; i++) {
        if (__HAL_UART_GET_FLAG(huart, UART_FLAG_RXNE)) {
            (void)huart->Instance->DR;
        } else {
            break;
        }
    }
    __HAL_UART_CLEAR_OREFLAG(huart);
    __HAL_UART_CLEAR_FEFLAG(huart);
    __HAL_UART_CLEAR_NEFLAG(huart);
}

/**
 * @brief Thuc hien 1 phien truyen/nhan khung Modbus qua RS485 Half-Duplex
 */
static HAL_StatusTypeDef SEM225_Transfer(SEM225_Handle_t *dev,
                                         const uint8_t *tx_buf, uint16_t tx_len,
                                         uint8_t *rx_buf, uint16_t rx_len)
{
    if (dev == NULL || dev->huart == NULL || dev->dir_port == NULL) {
        return HAL_ERROR;
    }

    SEM225_FlushRx(dev->huart);

    // Chuyen sang che do phat (DE/RE = HIGH)
    HAL_GPIO_WritePin(dev->dir_port, dev->dir_pin, GPIO_PIN_SET);

    dev->tx_count++;
    __HAL_UART_CLEAR_FLAG(dev->huart, UART_FLAG_TC);
    HAL_StatusTypeDef tx_st = HAL_UART_Transmit(dev->huart, (uint8_t *)tx_buf, tx_len, 150U);
    if (tx_st != HAL_OK) {
        HAL_GPIO_WritePin(dev->dir_port, dev->dir_pin, GPIO_PIN_RESET);
        return HAL_ERROR;
    }

    /* Blocking HAL_UART_Transmit already waits for TC before returning HAL_OK. */
    HAL_GPIO_WritePin(dev->dir_port, dev->dir_pin, GPIO_PIN_RESET);

    return HAL_UART_Receive(dev->huart, rx_buf, rx_len, SEM225_RX_TIMEOUT_MS);
}

/* ==================== HAM CONG KHAI (PUBLIC API) ==================== */

void SEM225_Init(SEM225_Handle_t *dev,
                 UART_HandleTypeDef *huart,
                 GPIO_TypeDef *dir_port,
                 uint16_t dir_pin,
                 uint8_t addr)
{
    if (dev == NULL) {
        return;
    }

    memset(dev, 0, sizeof(SEM225_Handle_t));
    dev->huart      = huart;
    dev->dir_port   = dir_port;
    dev->dir_pin    = dir_pin;
    dev->slave_addr = (addr != 0U) ? addr : SEM225_DEFAULT_ADDR;

    // Dat chan DE/RE ve che do thu (LOW) an toan
    if (dev->dir_port != NULL) {
        HAL_GPIO_WritePin(dev->dir_port, dev->dir_pin, GPIO_PIN_RESET);
    }
}

uint8_t SEM225_ScanAddress(SEM225_Handle_t *dev)
{
    if (dev == NULL) {
        return 0U;
    }

    uint8_t tx_buf[8];
    uint8_t rx_buf[23];

    for (uint8_t addr = SEM225_SCAN_MIN_ADDR; addr <= SEM225_SCAN_MAX_ADDR; addr++) {
        tx_buf[0] = addr;
        tx_buf[1] = 0x03U; // Read Holding Registers
        tx_buf[2] = 0x00U; // Start Addr High (0x0000)
        tx_buf[3] = 0x00U; // Start Addr Low
        tx_buf[4] = 0x00U; // Quantity High (9 registers)
        tx_buf[5] = 0x09U; // Quantity Low

        uint16_t crc = SEM225_CalcCRC16(tx_buf, 6U);
        tx_buf[6] = (uint8_t)(crc & 0xFFU);
        tx_buf[7] = (uint8_t)((crc >> 8U) & 0xFFU);

        memset(rx_buf, 0, sizeof(rx_buf));
        HAL_StatusTypeDef st = SEM225_Transfer(dev, tx_buf, 8U, rx_buf, 23U);

        if (st == HAL_OK && rx_buf[0] == addr && rx_buf[1] == 0x03U && rx_buf[2] == 18U) {
            uint16_t calc_crc = SEM225_CalcCRC16(rx_buf, 21U);
            uint16_t recv_crc = (uint16_t)rx_buf[21] | ((uint16_t)rx_buf[22] << 8U);
            if (calc_crc == recv_crc) {
                dev->slave_addr = addr;
                return addr;
            }
        }
        SEM225_SafeDelayMs(30U);
    }

    return 0U; // Khong tim thay cam bien
}

SEM225_Status_t SEM225_ReadAll(SEM225_Handle_t *dev)
{
    if (dev == NULL) {
        return SEM225_ERROR;
    }

    uint8_t tx_buf[8] = {
        dev->slave_addr, 0x03U, 0x00U, 0x00U, 0x00U, 0x09U, 0x00U, 0x00U
    };
    uint16_t crc = SEM225_CalcCRC16(tx_buf, 6U);
    tx_buf[6] = (uint8_t)(crc & 0xFFU);
    tx_buf[7] = (uint8_t)((crc >> 8U) & 0xFFU);

    uint8_t rx_buf[23] = {0};
    HAL_StatusTypeDef hal_st = SEM225_Transfer(dev, tx_buf, 8U, rx_buf, 23U);
    memcpy(dev->rx_buf, rx_buf, 23U);

    // 1. Kiem tra loi tang vat ly / Timeout
    if (hal_st == HAL_TIMEOUT) {
        // Kiem tra xem cam bien co tra ve ma loi Modbus Exception (0x83) khong
        if (rx_buf[0] == dev->slave_addr && rx_buf[1] == 0x83U) {
            dev->inv_resp_count++;
            dev->data.valid  = 0U;
            dev->last_status = SEM225_INVALID_RESPONSE;
            return SEM225_INVALID_RESPONSE;
        }
        dev->timeout_count++;
        dev->data.valid  = 0U;
        dev->last_status = SEM225_TIMEOUT;
        return SEM225_TIMEOUT;
    }
    if (hal_st != HAL_OK) {
        dev->data.valid  = 0U;
        dev->last_status = SEM225_ERROR;
        return SEM225_ERROR;
    }

    // 2. Kiem tra Header khung Modbus RTU
    if (rx_buf[0] != dev->slave_addr || rx_buf[1] != 0x03U || rx_buf[2] != 18U) {
        dev->inv_resp_count++;
        dev->data.valid  = 0U;
        dev->last_status = SEM225_INVALID_RESPONSE;
        return SEM225_INVALID_RESPONSE;
    }

    // 3. Kiem tra ma CRC16
    uint16_t calc_crc = SEM225_CalcCRC16(rx_buf, 21U);
    uint16_t recv_crc = (uint16_t)rx_buf[21] | ((uint16_t)rx_buf[22] << 8U);
    if (calc_crc != recv_crc) {
        dev->crc_err_count++;
        dev->data.valid  = 0U;
        dev->last_status = SEM225_CRC_ERROR;
        return SEM225_CRC_ERROR;
    }

    /* SEM225 manual V22080512W, registers 0x0000..0x0008, MSB first. */
    uint16_t reg[9];
    for (unsigned i = 0U; i < 9U; ++i) {
        reg[i] = ((uint16_t)rx_buf[3U + 2U * i] << 8U) | rx_buf[4U + 2U * i];
    }
    const int32_t temp_tenths = (reg[1] & 0x8000U) ? (int32_t)reg[1] - 65536 : (int32_t)reg[1];
    /* Publish every register from the verified Modbus response, including zero. */
    dev->data.moisture    = reg[0] / 10.0f;
    dev->data.temperature = temp_tenths / 10.0f;
    dev->data.ec          = (float)reg[2];
    dev->data.ph          = reg[3] / 10.0f;
    dev->data.nitrogen    = reg[4];
    dev->data.phosphorus  = reg[5];
    dev->data.potassium   = reg[6];
    dev->data.salinity    = reg[7];
    dev->data.tds         = reg[8];
    dev->data.valid       = 1U;

    dev->rx_ok_count++;
    dev->last_status = SEM225_OK;
    return SEM225_OK;
}

SEM225_Status_t SEM225_SetAddress(SEM225_Handle_t *dev, uint8_t new_addr)
{
    if (dev == NULL || new_addr < 0x01U || new_addr > 0xF7U) {
        return SEM225_ERROR;
    }

    // Lenh Modbus 0x06 (Write Single Register) vao thanh ghi dia chi 0x07D0 (2000)
    uint8_t tx_buf[8] = {
        dev->slave_addr, 0x06U, 0x07U, 0xD0U, 0x00U, new_addr, 0x00U, 0x00U
    };
    uint16_t crc = SEM225_CalcCRC16(tx_buf, 6U);
    tx_buf[6] = (uint8_t)(crc & 0xFFU);
    tx_buf[7] = (uint8_t)((crc >> 8U) & 0xFFU);

    uint8_t rx_buf[8] = {0};
    HAL_StatusTypeDef st = SEM225_Transfer(dev, tx_buf, 8U, rx_buf, 8U);
    if (st != HAL_OK) {
        return (st == HAL_TIMEOUT) ? SEM225_TIMEOUT : SEM225_ERROR;
    }

    // Xac nhan phan hoi echo lai dung khung lenh
    if (memcmp(tx_buf, rx_buf, 8U) != 0) {
        return SEM225_INVALID_RESPONSE;
    }

    dev->slave_addr = new_addr;
    return SEM225_OK;
}
