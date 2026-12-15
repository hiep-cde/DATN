/**
 * @file    app_config.h
 * @brief   Tập trung toàn bộ cấu hình tham số hệ thống, chân phần cứng, ngưỡng bảo vệ
 *          cho thiết bị quan trắc môi trường thông minh (ĐATN).
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#ifndef INC_APP_CONFIG_H_
#define INC_APP_CONFIG_H_

#include "main.h"
#include "../../../Shared/ota_flash.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. CẤU HÌNH CHU KỲ HOẠT ĐỘNG & QUẢN LÝ NĂNG LƯỢNG
 * ============================================================================ */
#define APP_CYCLE_PERIOD_MINUTES        30U      /**< Chu kỳ đo định kỳ (30 phút) */
#define APP_CYCLE_TIMEOUT_MS            360000U  /**< Giới hạn tối đa 1 chu kỳ thức (6 phút: đủ cho Cold Start GPS 3p + cảm biến + SIM) */
#define APP_BOOST_WARMUP_MS             1500U    /**< Thời gian ổn định nguồn 12V và cảm biến (ms) */

/**
 * @brief Chế độ gỡ lỗi (Debug Mode):
 *        - 1: Đang Debug qua mạch nạp ST-Link/USB. MCU dùng osDelay thay vì Stop Mode,
 *             giúp không ngắt kết nối SWD và tránh hiện tượng SysTick đánh thức lập tức
 *             gây chu kỳ bật/tắt nguồn 12V liên tục.
 *        - 0: Chế độ chạy thực tế (Production). MCU vào Stop Mode và RTC Alarm đánh thức
 *             (nếu phát hiện đang cắm Debug ST-Link vẫn tự động dùng osDelay an toàn).
 */
#define APP_DEBUG_MODE                  0

/**
 * @brief Lựa chọn chân điều khiển Boost 12V
 *        - Đặt = 1 nếu đã cấu hình chân PC12 trên phần cứng mới (theo yêu cầu đề bài).
 *        - Đặt = 0 nếu dùng chân PC2 (ON_OFF_12V) theo sơ đồ CubeMX hiện tại.
 */
#define APP_USE_PC12_FOR_BOOST          0

#if (APP_USE_PC12_FOR_BOOST == 1)
  #define APP_BOOST_12V_PORT            GPIOC
  #define APP_BOOST_12V_PIN             GPIO_PIN_12
#else
  #define APP_BOOST_12V_PORT            ON_OFF_12V_GPIO_Port
  #define APP_BOOST_12V_PIN             ON_OFF_12V_Pin
#endif

/* ============================================================================
 * 2. CẤU HÌNH CHÍNH SÁCH NĂNG LƯỢNG PIN LI-ION
 * ============================================================================ */
#define APP_BAT_VOLT_MIN                3.00f    /**< 0% pin (V, dong bo LUT Battery.c) */
#define APP_BAT_VOLT_MAX                4.20f    /**< 100% pin (V) */

/* PA5/ADC2 đo pin; PA1/ADC1 đo vòng dòng. Thay VDDA bằng điện áp đo trên bo. */
#define APP_ADC_VDDA_V                  3.30f
/* Hệ số đã đo trên bo: Vpin / V_PA5 = 4.0 / 1.8. */
#define APP_BAT_DIVIDER_RATIO           (4.0f / 1.8f)
#define APP_BAT_ADC_HANDLE              (&hadc2) /**< ADC đo pin (mặc định theo CubeMX mới: ADC2 - PA5) */
#define APP_WATER_ADC_HANDLE            (&hadc1) /**< ADC đo mực nước (mặc định: ADC1 - PA1) */

/* ============================================================================
 * 3. CẤU HÌNH CẢM BIẾN MỰC NƯỚC 4-20mA (QUA SHUNT 150 OHM)
 * ============================================================================ */
#define APP_WATER_MAX_CM                100.0f   /**< Thang đo cực đại: 100 cm */
#define APP_WATER_SHUNT_OHM             150.0f   /**< Điện trở Shunt lấy mẫu dòng: 150 Ohm */
#define APP_WATER_CURRENT_MIN_MA        3.80f    /**< Dưới 3.8mA: Báo lỗi đứt dây (Broken Wire) */
#define APP_WATER_CURRENT_MAX_MA        20.50f   /**< Trên 20.5mA: Báo lỗi quá dòng/cảm biến lỗi (Sensor Fault) */
#define APP_WATER_ZERO_CURRENT_MA       4.00f    /**< Dòng chuẩn tại 0cm (4.0mA hoặc hiệu chuẩn theo thực tế) */

#define APP_WATER_FULL_CURRENT_MA       20.00f   /**< Dòng ở mực nước toàn thang. */
/* R58 bị tải bởi R59+R61 (200 kΩ); U11 có gain (1 + R62/R60) sau cầu chia 1/2. */
#define APP_WATER_INPUT_LOAD_OHM        200000.0f
#define APP_WATER_FRONTEND_GAIN         0.60f

/* ============================================================================
 * 4. CẤU HÌNH CẢM BIẾN ĐẤT SEM225 (RS485 MODBUS RTU)
 * ============================================================================ */
#define APP_SEM225_SLAVE_ADDR           0x02U    /**< Địa chỉ SEM225 đang dùng trên bo (xuất xưởng 0x01) */
#define APP_SEM225_MAX_RETRY            3U       /**< Số lần thử lại tối đa khi lỗi đường truyền */
#define APP_SEM225_TIMEOUT_MS           300U     /**< Timeout phản hồi Modbus (ms) */

/* ============================================================================
 * 5. CẤU HÌNH GPS QUECTEL L70-R (UART4)
 * ============================================================================ */
#define APP_GPS_TIMEOUT_MS              45000U   /**< Thời gian tối đa chờ GPS Fix (Hot/Warm Start, 45s) */
#define APP_GPS_COLD_TIMEOUT_MS         180000U  /**< Thời gian tối đa chờ GPS Fix lần đầu / chưa có fix (Cold Start, 3 phút) */
#define APP_GPS_FIX_MAX_AGE_MS          3000U    /**< GPS phát RMC ở 1 Hz; hết hạn sau ba giây mất dữ liệu */
#define APP_GPS_AWAKE_TIMEOUT_MS        5000U    /**< Chờ GPS giữa các lượt đo trong cửa sổ thức Sleep/Stop */
#define APP_GPS_RTC_SYNC_THRESHOLD_SEC  60U      /**< Đồng bộ RTC nếu lệch quá 60s hoặc lần fix đầu */
#define APP_TIMEZONE_OFFSET_HOURS       7U       /**< Múi giờ Việt Nam UTC+7 */

/* ============================================================================
 * 6. CẤU HÌNH THẺ NHỚ SD & FATFS & OTA FIRMWARE
 * ============================================================================ */
#ifndef APP_GPS_SIM_BENCH
#ifdef DEBUG
#define APP_GPS_SIM_BENCH               1
#else
#define APP_GPS_SIM_BENCH               0
#endif
#endif
#if APP_GPS_SIM_BENCH
#define APP_SD_CSV_FILENAME             "BENCH.CSV"     /**< File CSV dự phòng khi RTC chưa đồng bộ (đã đồng bộ: BYYYY_MM.CSV) */
#define APP_SD_CFG_FILENAME             "BENCHCFG.BIN"
#define APP_SD_CFG_TMP_FILENAME         "BENCHCFG.TMP"
#define APP_OTA_POLL_EVERY_N_UPLOADS    3U
#else
#define APP_SD_CSV_FILENAME             "DATA.CSV"      /**< File CSV dự phòng khi RTC chưa đồng bộ (đã đồng bộ: YYYY_MM.CSV) */
#define APP_SD_CFG_FILENAME             "CONFIG.BIN"
#define APP_SD_CFG_TMP_FILENAME         "CONFIG.TMP"
#define APP_OTA_POLL_EVERY_N_UPLOADS    12U
#endif
#define APP_SD_STORE_FORWARD_LIMIT      5U       /**< Số bản tin gửi bù tối đa mỗi chu kỳ */

/* Nạp trực tiếp bằng SWD: nhãn ban đầu. Sau OTA, đọc Version từ bản ghi trong flash.
 * Title lấy từ IMEI 15 số của modem (AT+CGSN), dùng chung cho cả hai cấu hình build. */
#ifndef CURRENT_FW_VERSION
#define CURRENT_FW_VERSION              "factory"
#endif
#define APP_OTA_CHUNK_SIZE              1024U
#define APP_OTA_CHUNK_TIMEOUT_MS        12000U   /**< Timeout cho moi manh OTA (12s, trong khoang 10-15s) */
#define APP_OTA_CHUNK_MAX_RETRIES       3U       /**< So lan thu lai toi da cho moi manh OTA */
#define APP_OTA_REQ_ID                  1U       /**< Request ID cho topic v2/fw/request/{req_id}/chunk/{idx} */
#define APP_OTA_CYCLE_TIMEOUT_MS        900000U  /**< Gioi han thoi gian toi da cho phien tai OTA (15 phut) */
#define APP_OTA_MAX_ATTEMPTS            3U       /**< So lan thu OTA toi da cho cung phien ban/checksum */
#define APP_FLASH_APP_ORIGIN            OTA_APP_BASE
#define APP_FLASH_APP_MAX_SIZE          OTA_SLOT_SIZE
#define APP_BKP_OTA_MAGIC_NONE          OTA_BKP_FLAG_NONE     /**< BKP->DR4: Khong co tac vu OTA */
#define APP_BKP_OTA_MAGIC_PENDING       OTA_BKP_FLAG_PENDING  /**< Cờ của luồng OTA từ SD cũ. OTA qua MQTT dùng bản ghi pending trong flash. */
#define APP_BKP_OTA_MAGIC_UPDATED       OTA_BKP_FLAG_UPDATED  /**< BKP->DR4: Bootloader bao da nap xong, App gui fw_state=UPDATED */
#define APP_BKP_OTA_MAGIC_FAILED        OTA_BKP_FLAG_FAILED   /**< BKP->DR4: Bootloader tu choi anh OTA truoc khi xoa Flash */

/* ============================================================================
 * 7. CẤU HÌNH SIM A7670C & MQTT - NHÁNH DATN
 * ============================================================================ */

/* EMQX Public Broker + Bridge ThingsBoard DATN */
#define APP_TB_SERVER_HOST              "broker.emqx.io"
#define APP_TB_SERVER_PORT              1883U
#define APP_TB_CLIENT_ID                "datn_letienduc029_letienduc"
#define APP_TB_DEVICE_TOKEN             "YUTsDrJmM44FFmvxJOxj"
#define APP_TB_TOPIC_ROOT               "datn/letienduc029/" APP_TB_DEVICE_TOKEN
#define APP_TB_TOPIC_TELEMETRY          APP_TB_TOPIC_ROOT "/telemetry"
#define APP_TB_TOPIC_ATTRIBUTES         APP_TB_TOPIC_ROOT "/attributes"
#define APP_TB_TOPIC_ATTR_REQ_1         APP_TB_TOPIC_ROOT "/attributes/request/1"
#define APP_TB_TOPIC_ATTR_REQ_2         APP_TB_TOPIC_ROOT "/attributes/request/2"
#define APP_TB_TOPIC_ATTR_RESP_SUB      APP_TB_TOPIC_ROOT "/attributes/response/+"
#define APP_TB_TOPIC_RPC_REQ_SUB        APP_TB_TOPIC_ROOT "/rpc/request/+"
#define APP_TB_TOPIC_RPC_RESP_PREFIX    APP_TB_TOPIC_ROOT "/rpc/response/"
#define APP_TB_TOPIC_FW_RESP_SUB        APP_TB_TOPIC_ROOT "/fw/response/+/chunk/+"
#define APP_TB_TOPIC_FW_REQ_FMT         APP_TB_TOPIC_ROOT "/fw/request/%u/chunk/%lu"

#define APP_SIM_NET_REG_TIMEOUT_MS      45000U   /**< Thời gian tối đa chờ đăng ký mạng (45s, thoát ngay khi có sóng) */
#define APP_SIM_MAX_FAIL_CYCLES         3U       /**< Số chu kỳ lỗi liên tiếp trước khi Hard Reset SIM */

/* ============================================================================
 * 8. CHẾ ĐỘ HOẠT ĐỘNG HỆ THỐNG
 * ============================================================================ */
typedef enum {
    APP_MODE_CONTINUOUS = 0,
    APP_MODE_SLEEP = 1,
    APP_MODE_STOP = 2
} App_Mode_t;

#define APP_DEFAULT_SYSTEM_MODE         APP_MODE_CONTINUOUS  /**< Bo chưa có cấu hình đã lưu */
#define APP_DEFAULT_SAMPLES_PER_WAKE    1U
#define APP_MAX_SAMPLES_PER_WAKE        100U
#define APP_DEFAULT_STOP_TIME_SEC       (APP_CYCLE_PERIOD_MINUTES * 60UL)
#define APP_DEFAULT_WAKE_TIME_SEC       10U      /**< Thời gian duy trì thức tối thiểu mỗi chu kỳ Sleep hoặc Stop (giây) */
#define APP_DEFAULT_SLEEP_TIME_SEC      (APP_CYCLE_PERIOD_MINUTES * 60UL) /**< Thời gian Sleep mặc định (giây) */
#define APP_CONTINUOUS_DELAY_SEC        5U       /**< Chu kỳ đọc cảm biến, ghi SD & gửi server khi chạy liên tục (giây) */
#define APP_DEFAULT_MOISTURE_MIN        0.0f     /**< Ngưỡng độ ẩm đất thấp mặc định (%, 0 = tắt cảnh báo) */
#define APP_DEFAULT_PH_MIN              0.0f     /**< Ngưỡng pH tối thiểu mặc định */
#define APP_DEFAULT_PH_MAX              14.0f    /**< Ngưỡng pH tối đa mặc định */
#define APP_DEFAULT_BATTERY_MIN         0.0f     /**< Ngưỡng pin yếu mặc định (%, 0 = tắt cảnh báo) */
#define APP_TB_RETRY_INTERVAL_SEC       60U      /**< Khoảng chờ ban đầu khi gửi ThingsBoard lỗi (giây) */
#define APP_TB_RETRY_BACKOFF_MAX_SEC    300U     /**< Giới hạn giãn cách tối đa khi mất mạng kéo dài (5 phút) */

#ifdef __cplusplus
}
#endif

#endif /* INC_APP_CONFIG_H_ */
