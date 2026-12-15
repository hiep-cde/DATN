/*
 * GPS.c
 *
 *  Created on: Nov 27, 2026
 *      Author: LeTienDuc
 */


/**
 * @file    gps.c
 * @brief   Hien thuc thu vien giai ma GPS NMEA-0183 (RMC & GGA)
 */

#include "GPS.h"
#include "app_config.h"
#include "cmsis_os.h"
#include <ctype.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

/* ==================== HAM NOI BO (STATIC) ==================== */

static void GPS_SafeDelayMs(uint32_t ms)
{
    if (osKernelGetState() == osKernelRunning) {
        osDelay(ms);
    } else {
        HAL_Delay(ms);
    }
}

static bool GPS_SendCmd(GPS_Handle_t *gps, const char *cmd)
{
    if (gps != NULL && gps->huart != NULL && cmd != NULL) {
        return HAL_UART_Transmit(gps->huart, (uint8_t *)cmd, (uint16_t)strlen(cmd), 100U) == HAL_OK;
    }
    return false;
}

/**
 * @brief Kich hoat lai ngat nhan 1 byte tren UART GPS
 */
static void GPS_ArmRxInterrupt(GPS_Handle_t *gps)
{
    if (gps != NULL && gps->huart != NULL) {
        (void)HAL_UART_Receive_IT(gps->huart, &gps->rx_byte, 1U);
    }
}

/**
 * @brief Kiem tra ma Checksum NMEA (*XX) de loai bo cau bi nhieu
 * @return 1 = Hop le (hoac khong co *), 0 = Loi Checksum
 */
static uint8_t GPS_VerifyChecksum(const char *line)
{
    if (line[0] != '$') {
        return 0U;
    }

    const char *star = strchr(line, '*');
    if (star == NULL ||
        !isxdigit((unsigned char)star[1]) ||
        !isxdigit((unsigned char)star[2]) ||
        star[3] != '\0') {
        return 0U;
    }

    uint8_t calc = 0U;
    for (const char *p = line + 1; p < star; p++) {
        calc ^= (uint8_t)(*p);
    }

    char hex[3] = { star[1], star[2], '\0' };
    uint8_t recv = (uint8_t)strtoul(hex, NULL, 16);
    return (calc == recv) ? 1U : 0U;
}

/**
 * @brief Kiem tra nam nhuan de tinh so ngay trong thang 2
 */
static inline uint8_t GPS_IsLeapYear(uint16_t year)
{
    return ((year % 4U == 0U && year % 100U != 0U) || (year % 400U == 0U)) ? 1U : 0U;
}

/**
 * @brief Chuyen doi thoi gian UTC tu ve tinh sang gio dia phuong (gio Viet Nam UTC+7)
 *        Xu ly day du truong hop tran qua 24h sang ngay hom sau, doi thang va doi nam.
 */
static void GPS_ApplyTimezoneOffset(GPS_Data_t *data, uint8_t offset_hours)
{
    if (offset_hours == 0U || data->year < 2000U || data->month < 1U || data->month > 12U) {
        return;
    }

    static const uint8_t days_in_month[] = {
        31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U
    };

    data->hour += offset_hours;
    if (data->hour >= 24U) {
        data->hour -= 24U;
        data->day++;

        uint8_t max_days = days_in_month[data->month - 1U];
        if (data->month == 2U && GPS_IsLeapYear(data->year)) {
            max_days = 29U;
        }

        if (data->day > max_days) {
            data->day = 1U;
            data->month++;
            if (data->month > 12U) {
                data->month = 1U;
                data->year++;
            }
        }
    }
}

/**
 * @brief Chuyen doi toa do NMEA (ddmm.mmmm / dddmm.mmmm) sang Decimal Degrees
 */
static bool GPS_ReadCoordinate(const char *s, char hemi, bool latitude, float *out)
{
    unsigned digits = latitude ? 4U : 5U;
    if (hemi != (latitude ? 'N' : 'E') && hemi != (latitude ? 'S' : 'W')) return false;
    for (unsigned i = 0U; i < digits; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
    }
    if (s[digits] && s[digits] != '.') return false;
    for (const char *p = s + digits + (s[digits] == '.'); *p; ++p) {
        if (*p < '0' || *p > '9') return false;
    }
    float raw = strtof(s, NULL);
    unsigned degrees = (unsigned)(raw / 100.0f);
    float minutes = raw - degrees * 100.0f;
    unsigned limit = latitude ? 90U : 180U;
    if (minutes >= 60.0f || degrees > limit || (degrees == limit && minutes != 0.0f)) return false;
    float value = degrees + minutes / 60.0f;
    *out = (hemi == 'S' || hemi == 'W') ? -value : value;
    return true;
}

/**
 * @brief Tach cau NMEA thanh mang cac truong (xu ly an toan truong rong ",,")
 */
static uint8_t GPS_SplitFields(char *line, char **fields, uint8_t max_fields)
{
    uint8_t f_idx = 0U;
    char *p = line;

    // Cat bo phan checksum "*XX" neu co
    char *star = strchr(line, '*');
    if (star != NULL) {
        *star = '\0';
    }

    fields[f_idx++] = p;
    while (*p != '\0' && f_idx < max_fields) {
        if (*p == ',') {
            *p = '\0';
            fields[f_idx++] = p + 1;
        }
        p++;
    }
    return f_idx;
}

static uint8_t GPS_AreFirstDigits(const char *s, uint8_t n)
{
    if (s == NULL) {
        return 0U;
    }
    for (uint8_t i = 0U; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return 0U;
        }
    }
    return 1U;
}

/**
 * @brief Giai ma 1 cau NMEA hoan chinh (RMC va GGA)
 */
static void GPS_ParseLine(GPS_Handle_t *gps, char *line, uint32_t received_at)
{
    if (!GPS_VerifyChecksum(line)) {
        gps->crc_err_count++;
        return;
    }

    // 1. Cau RMC: Thoi gian, Trang thai Fix, Vi do, Kinh do, Toc do, Ngay thang
    if (strstr(line, "RMC,") != NULL) {
        strncpy(gps->last_rmc, line, sizeof(gps->last_rmc) - 1U);
        gps->last_rmc[sizeof(gps->last_rmc) - 1U] = '\0';

        char *fields[16] = {0};
        uint8_t f_cnt = GPS_SplitFields(line, fields, 16U);

        /* Một fix có thể thiếu ngày giờ. Chỉ dùng ngày giờ từ chính câu RMC này để đồng bộ RTC. */
        gps->data.year = 0U;
        if (f_cnt >= 10U && GPS_AreFirstDigits(fields[1], 6U) && GPS_AreFirstDigits(fields[9], 6U)) {
            uint8_t  hh = (uint8_t)((fields[1][0] - '0') * 10 + (fields[1][1] - '0'));
            uint8_t  mm = (uint8_t)((fields[1][2] - '0') * 10 + (fields[1][3] - '0'));
            uint8_t  ss = (uint8_t)((fields[1][4] - '0') * 10 + (fields[1][5] - '0'));
            uint8_t  dy = (uint8_t)((fields[9][0] - '0') * 10 + (fields[9][1] - '0'));
            uint8_t  mo = (uint8_t)((fields[9][2] - '0') * 10 + (fields[9][3] - '0'));
            uint16_t yr = (uint16_t)(2000U + (fields[9][4] - '0') * 10U + (fields[9][5] - '0'));

            if (hh < 24U && mm < 60U && ss < 60U && mo >= 1U && mo <= 12U && dy >= 1U && dy <= 31U) {
                gps->data.hour   = hh;
                gps->data.minute = mm;
                gps->data.second = ss;
                gps->data.day    = dy;
                gps->data.month  = mo;
                gps->data.year   = yr;

                /* Tu dong chuyen doi gio UTC sang gio Viet Nam (UTC+7) kem tran ngay */
                GPS_ApplyTimezoneOffset(&gps->data, GPS_TIMEZONE_OFFSET_HOURS);
            }
        }

        // Kiem tra trang thai Fix ('A' = Active/Valid, 'V' = Void)
        float lat, lon;
        if (f_cnt >= 7U && fields[2][0] == 'A' &&
            GPS_ReadCoordinate(fields[3], fields[4][0], true, &lat) &&
            GPS_ReadCoordinate(fields[5], fields[6][0], false, &lon)) {
            gps->data.fix   = 1U;
            gps->ever_fixed = 1U;
            gps->last_fix_rx_tick = received_at;
            gps->data.lat   = lat;
            gps->data.lon = lon;

            // Toc do tu Knots sang km/h (1 knot = 1.852 km/h)
            if (f_cnt >= 8U && fields[7][0] != '\0') {
                float speed_kn = strtof(fields[7], NULL);
                if (isfinite(speed_kn) && speed_kn >= 0.0f) {
                    gps->data.speed_kmh = speed_kn * 1.852f;
                }
            }
        } else {
            gps->data.fix = 0U;
        }
    }
    // 2. Cau GGA: Chat luong Fix, So ve tinh, Do cao
    else if (strstr(line, "GGA,") != NULL) {
        char *fields[16] = {0};
        uint8_t f_cnt = GPS_SplitFields(line, fields, 16U);

        if (f_cnt >= 7U && fields[6][0] != '\0') {
            gps->data.fix_quality = (uint8_t)atoi(fields[6]);
        }
        if (f_cnt >= 8U && fields[7][0] != '\0') {
            gps->data.sats = (uint8_t)atoi(fields[7]);
        }
        if (f_cnt >= 10U && fields[9][0] != '\0') {
            float alt = strtof(fields[9], NULL);
            if (isfinite(alt)) {
                gps->data.altitude = alt;
                if (gps->data.fix_quality > 0U) {
                    gps->data.gga_valid = 1U;
                }
            }
        }
    }
}

/* ==================== HAM CONG KHAI (PUBLIC API) ==================== */

static void GPS_ConfigureWakeOutput(GPS_Handle_t *gps)
{
    /* Bat ky byte UART nao cung danh thuc L70-R khoi Standby; chi bat RMC + GGA de nhe UART */
    GPS_SendCmd(gps, "\r\n$PMTK000*32\r\n");
    GPS_SafeDelayMs(25U);
    GPS_SendCmd(gps, "$PMTK314,0,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0*28\r\n");
}

void GPS_Init(GPS_Handle_t *gps, UART_HandleTypeDef *huart)
{
    if (gps == NULL) {
        return;
    }

    memset(gps, 0, sizeof(GPS_Handle_t));
    gps->huart = huart;

    if (gps->huart != NULL) {
        __HAL_UART_CLEAR_OREFLAG(gps->huart);
        __HAL_UART_CLEAR_NEFLAG(gps->huart);
        __HAL_UART_CLEAR_FEFLAG(gps->huart);
    }
    GPS_ArmRxInterrupt(gps);
    GPS_ConfigureWakeOutput(gps);
}

bool GPS_EnterSleep(GPS_Handle_t *gps)
{
    if (gps == NULL || gps->huart == NULL) return false;
    if (gps->is_sleeping != 0U) return true;

    (void)HAL_UART_AbortReceive(gps->huart);
    if (!GPS_SendCmd(gps, "$PMTK161,0*28\r\n")) {
        GPS_ArmRxInterrupt(gps);
        return false;
    }
    GPS_SafeDelayMs(20U);
    gps->is_sleeping = 1U;
    return true;
}

void GPS_WakeUp(GPS_Handle_t *gps)
{
    if (gps == NULL || gps->huart == NULL) {
        return;
    }

    if (gps->is_sleeping != 0U) {
        GPS_ResumeAfterSleep(gps);
        GPS_ConfigureWakeOutput(gps);
        gps->is_sleeping = 0U;
    }
}

void GPS_ResumeAfterSleep(GPS_Handle_t *gps)
{
    if (gps == NULL || gps->huart == NULL) {
        return;
    }

    /* Bo qua doan cau NMEA dang do truoc khi ngu va xoa co loi UART sau STOP Mode */
    (void)HAL_UART_AbortReceive(gps->huart);
    __HAL_UART_CLEAR_OREFLAG(gps->huart);
    __HAL_UART_CLEAR_NEFLAG(gps->huart);
    __HAL_UART_CLEAR_FEFLAG(gps->huart);

    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    gps->isr_idx = 0U;
    gps->q_head  = 0U;
    gps->q_tail  = 0U;
    if (primask == 0U) {
        __enable_irq();
    }

    GPS_ArmRxInterrupt(gps);
}

void GPS_Process(GPS_Handle_t *gps)
{
    if (gps == NULL) {
        return;
    }

    /* Tu dong khoi dong lai ngat nhan UART neu bi ngung do loi/thoi gian cho dai */
    if (gps->huart != NULL && gps->huart->RxState == HAL_UART_STATE_READY) {
        GPS_ArmRxInterrupt(gps);
    }

    /* Giai ma TOAN BO cac cau NMEA dang nam trong hang doi vong (bao ve PRIMASK chong xung dot ISR) */
    for (unsigned n = 0U; n < GPS_LINE_QUEUE_SIZE; ++n) {
        char local_line[GPS_LINE_MAX_LEN];
        uint8_t has_line = 0U;
        uint32_t received_at = 0U;

        uint32_t primask = __get_PRIMASK();
        __disable_irq();
        if (gps->q_tail != gps->q_head) {
            uint8_t tail = gps->q_tail;
            received_at = gps->line_rx_tick[tail];
            memcpy(local_line, gps->line_queue[tail], sizeof(local_line));
            gps->q_tail = (uint8_t)((tail + 1U) % GPS_LINE_QUEUE_SIZE);
            has_line = 1U;
        }
        if (primask == 0U) {
            __enable_irq();
        }

        if (!has_line) {
            break;
        }
        GPS_ParseLine(gps, local_line, received_at);
    }
    if ((uint32_t)(HAL_GetTick() - gps->last_fix_rx_tick) > APP_GPS_FIX_MAX_AGE_MS) {
        gps->data.fix = 0U;
    }
}

void GPS_UART_RxCpltCallback(GPS_Handle_t *gps, UART_HandleTypeDef *huart)
{
    if (gps == NULL || gps->huart == NULL || huart->Instance != gps->huart->Instance) {
        return;
    }

    uint8_t rx = gps->rx_byte;
    GPS_ArmRxInterrupt(gps);

    gps->rx_count++;

    if (rx == '$') {
        gps->isr_idx = 0U;
        gps->isr_line[gps->isr_idx++] = '$';
    } else if (gps->isr_idx > 0U) {
        if (rx == '\r' || rx == '\n') {
            gps->isr_line[gps->isr_idx] = '\0';
            gps->nmea_count++;

            uint8_t head      = gps->q_head;
            uint8_t next_head = (uint8_t)((head + 1U) % GPS_LINE_QUEUE_SIZE);
            if (next_head == gps->q_tail) {
                /* Hang doi day: day q_tail len 1 de giu cau NMEA moi nhat */
                gps->q_tail = (uint8_t)((gps->q_tail + 1U) % GPS_LINE_QUEUE_SIZE);
                gps->drop_count++;
            }

            memcpy(gps->line_queue[head], gps->isr_line, gps->isr_idx + 1U);
            gps->line_rx_tick[head] = HAL_GetTick();
            gps->q_head = next_head;

            gps->isr_idx = 0U;
        } else if (gps->isr_idx < (GPS_LINE_MAX_LEN - 1U)) {
            gps->isr_line[gps->isr_idx++] = (char)rx;
        } else {
            gps->isr_idx = 0U; // Tran bo dem -> bo qua cau nay
        }
    }
}

void GPS_UART_ErrorCallback(GPS_Handle_t *gps, UART_HandleTypeDef *huart)
{
    if (gps == NULL || gps->huart == NULL || huart->Instance != gps->huart->Instance) {
        return;
    }

    __HAL_UART_CLEAR_OREFLAG(huart);
    __HAL_UART_CLEAR_NEFLAG(huart);
    __HAL_UART_CLEAR_FEFLAG(huart);

    gps->err_count++;
    (void)HAL_UART_AbortReceive(huart);
    GPS_ArmRxInterrupt(gps);
}
