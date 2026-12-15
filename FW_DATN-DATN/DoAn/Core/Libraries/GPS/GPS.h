/*
 * GPS.h
 *
 *  Created on: Nov 27, 2026
 *      Author: LeTienDuc
 */

#ifndef LIBRARIES_GPS_GPS_H_
#define LIBRARIES_GPS_GPS_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"
#include <stdint.h>
#include <stdbool.h>

/* ==================== CAU HINH ==================== */
#define GPS_LINE_MAX_LEN            96U     // Do dai toi da 1 cau NMEA
#define GPS_LINE_QUEUE_SIZE         16U     // So luong cau NMEA trong hang doi vong (tranh rot cau RMC/GGA)
#define GPS_TIMEZONE_OFFSET_HOURS    7U     // Múi giờ Việt Nam (UTC+7)

/* ==================== DU LIEU GPS DA GIAI MA ==================== */
typedef struct {
    uint8_t  fix;           // 1 = Da bat duoc toa do (Fix OK), 0 = Chua fix
    uint8_t  fix_quality;   // Chat luong fix tu GGA (0=Invalid, 1=GPS, 2=DGPS)
    uint8_t  sats;          // So ve tinh dang bat duoc
    uint8_t  gga_valid;     // 1 = Da nhan duoc do cao tu cau GGA trong chu ky hien tai
    float    lat;           // Vi do (Decimal Degrees, VD: 10.762622)
    float    lon;           // Kinh do (Decimal Degrees, VD: 106.660172)
    float    altitude;      // Do cao so voi muc nuoc bien (met)
    float    speed_kmh;     // Toc do di chuyen (km/h)

    // Thoi gian & Ngay thang da chuyen doi sang gio Viet Nam (UTC+7)
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
    uint8_t  day;
    uint8_t  month;
    uint16_t year;
} GPS_Data_t;

/* ==================== DOI TUONG QUAN LY GPS ==================== */
typedef struct {
    // Cau hinh phan cung
    UART_HandleTypeDef *huart;                  // Con tro UART (VD: &huart4)
    uint8_t             rx_byte;                // Byte nhan tu ngat UART

    // Bo dem noi bo gom cau NMEA (hang doi vong chong rot cau NMEA)
    char                isr_line[GPS_LINE_MAX_LEN];
    uint8_t             isr_idx;
    char                line_queue[GPS_LINE_QUEUE_SIZE][GPS_LINE_MAX_LEN];
    uint32_t            line_rx_tick[GPS_LINE_QUEUE_SIZE]; /* Tick khi UART nhận trọn câu */
    uint32_t            last_fix_rx_tick;
    volatile uint8_t    q_head;
    volatile uint8_t    q_tail;

    // Du lieu & Debug (xem truc tiep tren Live Expressions)
    GPS_Data_t          data;
    uint8_t             is_sleeping;            // 1 = Dang o che do Standby ($PMTK161,0)
    uint8_t             ever_fixed;             // 1 = Da tung fix it nhat 1 lan tu khi cap nguon
    char                last_rmc[GPS_LINE_MAX_LEN]; // Cau RMC gan nhat
    volatile uint32_t   rx_count;               // Tong so byte nhan duoc
    volatile uint32_t   nmea_count;             // Tong so cau NMEA nhan duoc
    uint32_t            crc_err_count;          // So cau NMEA bi loi checksum
    uint32_t            err_count;              // So lan loi phan cung UART
    uint32_t            drop_count;             // So cau NMEA bi tran hang doi (neu co)
} GPS_Handle_t;

/* ==================== NGUYEN MAU HAM (API) ==================== */

/**
 * @brief  Khoi tao thu vien GPS va bat ngat nhan UART
 * @param  gps: Con tro toi cau truc GPS_Handle_t
 * @param  huart: Con tro UART ket noi voi module GPS (VD: &huart4)
 */
void GPS_Init(GPS_Handle_t *gps, UART_HandleTypeDef *huart);

/**
 * @brief  Dua module GPS L70-R vao che do ngu Standby ($PMTK161,0*28), giu SRAM/ephemeris.
 */
bool GPS_EnterSleep(GPS_Handle_t *gps);

/**
 * @brief  Danh thuc module GPS khoi Standby bang UART va khoi phuc ngat nhan sau Stop Mode.
 */
void GPS_WakeUp(GPS_Handle_t *gps);

/**
 * @brief  Xoa co loi UART va kich hoat lai ngat nhan sau khi MCU thoat STOP Mode
 */
void GPS_ResumeAfterSleep(GPS_Handle_t *gps);

/**
 * @brief  Xu ly va giai ma cau NMEA (goi lien tuc trong vong lap while(1))
 * @param  gps: Con tro toi cau truc GPS_Handle_t
 */
void GPS_Process(GPS_Handle_t *gps);

/**
 * @brief  Goi trong HAL_UART_RxCpltCallback() cua main.c
 */
void GPS_UART_RxCpltCallback(GPS_Handle_t *gps, UART_HandleTypeDef *huart);

/**
 * @brief  Goi trong HAL_UART_ErrorCallback() cua main.c
 */
void GPS_UART_ErrorCallback(GPS_Handle_t *gps, UART_HandleTypeDef *huart);

#ifdef __cplusplus
}
#endif

#endif /* LIBRARIES_GPS_GPS_H_ */
