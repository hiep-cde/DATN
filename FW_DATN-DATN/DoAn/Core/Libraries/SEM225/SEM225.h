/*
 * SEM225.h
 *
 *  Created on: Nov 27, 2026
 *      Author: LeTienDuc
 */

/**
 * @file    sem225.h
 * @brief   Thu vien giao tiep cam bien dat 9-in-1 SEM225 qua RS485 Modbus RTU
 *          Phan cung: USART3 (PB10/PB11), DE/RE (PB1), Baudrate 4800 bps
 */

#ifndef LIBRARIES_SEM225_SEM225_H_
#define LIBRARIES_SEM225_SEM225_H_


#ifdef __cplusplus
extern "C" {
#endif

#include "app_config.h"
#include <stdint.h>

/* ==================== CAU HINH MAC DINH ==================== */
#define SEM225_DEFAULT_ADDR     APP_SEM225_SLAVE_ADDR  // Địa chỉ đã cấu hình cho bo này
#define SEM225_RX_TIMEOUT_MS    APP_SEM225_TIMEOUT_MS
#define SEM225_SCAN_MIN_ADDR    0x01U   // Dia chi bat dau quet
#define SEM225_SCAN_MAX_ADDR    0x0FU   // Dia chi ket thuc quet

/* ==================== MA TRANG THAI ==================== */
typedef enum {
    SEM225_OK               = 0, // Doc thanh cong, du lieu hop le
    SEM225_ERROR            = 1, // Loi UART / Modbus Exception
    SEM225_TIMEOUT          = 2, // Khong co phan hoi tu cam bien
    SEM225_CRC_ERROR        = 3, // Sai ma kiem tra CRC16
    SEM225_INVALID_RESPONSE = 4  // Sai dia chi, function code hoac byte count
} SEM225_Status_t;

/* ==================== DU LIEU 9 THONG SO DAT ==================== */
typedef struct {
    float    moisture;      // Do am dat (%vol: 0.0 - 100.0)
    float    temperature;   // Nhiet do dat (do C: -40.0 - 80.0)
    float    ec;            // Do dan dien EC (uS/cm: 0 - 20000)
    float    ph;            // Do pH (3.0 - 9.0)
    uint16_t nitrogen;      // Ham luong Dam N (mg/kg)
    uint16_t phosphorus;    // Ham luong Lan P (mg/kg)
    uint16_t potassium;     // Ham luong Kali K (mg/kg)
    uint16_t salinity;      // Do man tu thanh ghi 0x0007
    uint16_t tds;           // TDS tu thanh ghi 0x0008
    uint8_t  valid;         // 1 = Du lieu hop le, 0 = Du lieu loi
} SEM225_Data_t;

/* ==================== DOI TUONG QUAN LY CAM BIEN ==================== */
typedef struct {
    // Cau hinh phan cung
    UART_HandleTypeDef *huart;      // Con tro UART (VD: &huart3)
    GPIO_TypeDef       *dir_port;   // Port chan DE/RE (VD: GPIOB)
    uint16_t            dir_pin;    // Pin chan DE/RE (VD: GPIO_PIN_1)
    uint8_t             slave_addr; // Dia chi Modbus hien tai cua cam bien

    // Du lieu & Trang thai
    SEM225_Data_t       data;       // 9 thong so dat da quy doi
    SEM225_Status_t     last_status;// Trang thai lan doc gan nhat
    uint8_t             rx_buf[23]; // 23 byte raw phan hoi lan cuoi (de debug)

    // Bo dem thong ke phuc vu Debug / Live Expressions
    uint32_t            tx_count;       // Tong so goi tin da gui
    uint32_t            rx_ok_count;    // So lan doc thanh cong
    uint32_t            timeout_count;  // So lan mat ket noi (Timeout)
    uint32_t            crc_err_count;  // So lan nhieu duong truyen (Sai CRC)
    uint32_t            inv_resp_count; // So lan phan hoi sai dinh dang
} SEM225_Handle_t;

/* ==================== NGUYEN MAU HAM (API) ==================== */

/**
 * @brief  Khoi tao doi tuong cam bien SEM225
 * @param  dev: Con tro toi cau truc SEM225_Handle_t
 * @param  huart: Con tro UART su dung cho RS485 (VD: &huart3)
 * @param  dir_port: Port chan DE/RE (VD: GPIOB)
 * @param  dir_pin: Pin chan DE/RE (VD: GPIO_PIN_1)
 * @param  addr: Dia chi Slave ban dau (truyen 0 neu chua biet de dung dia chi cau hinh cua bo)
 */
void SEM225_Init(SEM225_Handle_t *dev,
                 UART_HandleTypeDef *huart,
                 GPIO_TypeDef *dir_port,
                 uint16_t dir_pin,
                 uint8_t addr);

/**
 * @brief  Quet tu dong dia chi Modbus cua cam bien tu 0x01 den 0x0F
 * @param  dev: Con tro toi cau truc SEM225_Handle_t
 * @return Dia chi tim thay (0x01..0x0F), hoac 0 neu khong tim thay cam bien nao
 */
uint8_t SEM225_ScanAddress(SEM225_Handle_t *dev);

/**
 * @brief  Doc toan bo 9 thong so dat tu cam bien SEM225
 * @param  dev: Con tro toi cau truc SEM225_Handle_t
 * @return Ma trang thai SEM225_Status_t (SEM225_OK neu thanh cong)
 */
SEM225_Status_t SEM225_ReadAll(SEM225_Handle_t *dev);

/**
 * @brief  Thay doi dia chi Modbus (Slave ID) cua cam bien (ghi vao thanh ghi 0x07D0)
 * @param  dev: Con tro toi cau truc SEM225_Handle_t
 * @param  new_addr: Dia chi moi muon cai dat (0x01 .. 0xF7)
 * @return SEM225_OK neu doi dia chi thanh cong
 */
SEM225_Status_t SEM225_SetAddress(SEM225_Handle_t *dev, uint8_t new_addr);

#ifdef __cplusplus
}
#endif


#endif /* LIBRARIES_SEM225_SEM225_H_ */
