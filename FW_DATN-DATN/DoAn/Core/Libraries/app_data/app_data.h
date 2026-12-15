/**
 * @file    app_data.h
 * @brief   Định nghĩa cấu trúc dữ liệu chung SensorData_t, cơ chế khóa Mutex
 *          và dịch vụ ghi log thẻ nhớ SD theo định dạng CSV
 * (Store-and-Forward).
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#ifndef LIBRARIES_APP_DATA_APP_DATA_H_
#define LIBRARIES_APP_DATA_APP_DATA_H_

#include "app_config.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bits 9..12 of CSV status_flags preserve alert decisions at sample time. */
#define APP_LOG_ALERTS_VALID (1U << 9)
#define APP_LOG_MOIST_LOW (1U << 10)
#define APP_LOG_PH_ALERT (1U << 11)
#define APP_LOG_BAT_LOW (1U << 12)

/**
 * @brief Cấu trúc dữ liệu thu thập toàn diện trong 1 chu kỳ quan trắc
 */
typedef struct {
  /* 1. Dữ liệu đất SEM225 (9 thông số) */
  float soil_moisture;    /**< Độ ẩm đất (%vol) */
  float soil_temp;        /**< Nhiệt độ đất (°C) */
  float soil_ec;          /**< Độ dẫn điện EC (uS/cm) */
  float soil_ph;          /**< Độ pH đất (0 - 14) */
  uint16_t soil_n;        /**< Đạm Nitơ N (mg/kg) */
  uint16_t soil_p;        /**< Lân Photpho P (mg/kg) */
  uint16_t soil_k;        /**< Kali K (mg/kg) */
  uint16_t soil_salinity; /**< Độ mặn (mg/L) */
  uint16_t soil_tds;      /**< Tổng chất rắn hòa tan TDS (mg/L) */
  bool soil_valid; /**< true nếu dữ liệu đọc Modbus thành công và hợp lệ */

  /* 2. Dữ liệu mực nước 4-20mA */
  float water_level_cm;   /**< Mực nước (0 - 100 cm) */
  float water_current_mA; /**< Dòng điện đo được (mA) */
  bool water_valid;       /**< true nếu nằm trong dải 3.8 - 20.5 mA */
  bool water_wire_broken; /**< true nếu dòng < 3.8mA (đứt cáp cảm biến) */
  bool water_sensor_fault; /**< true nếu dòng > 20.5mA (ngắn mạch / lỗi cảm
                              biến) */

  /* 3. Dữ liệu năng lượng Pin */
  float bat_voltage; /**< Điện áp đo được của cell pin (V) */
  float bat_percent; /**< Phần trăm pin (0.0 - 100.0%) */
  bool bat_valid;    /**< true nếu đọc ADC pin hợp lệ */

  /* 4. Dữ liệu định vị & Thời gian GPS L70-R */
  float latitude;          /**< Vĩ độ (Decimal Degrees) */
  float longitude;         /**< Kinh độ (Decimal Degrees) */
  float altitude;          /**< Độ cao so với mực nước biển (m) */
  bool gps_valid;          /**< true nếu GPS đã Fix được tọa độ mới */
  uint32_t timestamp_unix; /**< Giờ Unix thời điểm lấy mẫu (giây) */
  char datetime_str[24];   /**< Chuỗi ngày giờ: "dd/mm/yyyy hh:mm:ss" */

  /* 5. Cờ trạng thái hệ thống và lỗi từng khối (Debug Monitor) */
  bool boost_12v_active; /**< Trạng thái mạch Boost 12V đang BẬT */
  bool sd_card_ok;       /**< Thẻ SD sẵn sàng và mount thành công */
  bool sim_registered;   /**< SIM đã đăng ký được mạng 4G/2G */
  bool send_success;     /**< Gửi ThingsBoard thành công trong chu kỳ */
  uint8_t sim_csq;       /**< Mức sóng di động (0 - 31, 99 = mất sóng) */
  uint16_t sim_fail_consecutive; /**< Số chu kỳ SIM lỗi liên tiếp */
  uint8_t
      system_mode; /**< Chế độ hoạt động (0: Gửi liên tục, 1: Sleep, 2: Stop) */
  const char
      *wake_reason; /**< Live sample only, NULL for historical CSV records. */
  uint32_t wake_count;
  uint16_t alert_flags;
  uint32_t sample_in_wake;
} SensorData_t;

/**
 * @brief Cấu trúc biến Debug thẻ nhớ SD (theo dõi trực tiếp trong Live
 * Expressions: g_sd_debug)
 */
typedef struct {
  bool mounted;         /**< true nếu f_mount thành công */
  uint8_t last_fresult; /**< Mã lỗi FatFS FRESULT gần nhất (0=FR_OK, 1=DISK_ERR,
                           3=NOT_READY, 13=NO_FS) */
  uint8_t last_op; /**< Tác vụ gần nhất (0=None, 1=Mount, 2=OpenLog, 3=WriteLog,
                      4=OpenUnsent, 5=MarkSent) */
  uint32_t
      file_size_bytes; /**< Kích thước file CSV đang thao tác hiện tại (byte) */
  uint32_t write_ok_count;     /**< Số lần ghi bản ghi thành công */
  uint32_t write_err_count;    /**< Số lần ghi thất bại */
  uint32_t last_bytes_written; /**< Số byte ghi được ở lần gần nhất */
  char current_file[16];       /**< Tên file CSV hiện hành theo tháng (VD:
                                  "2026_12.CSV") */
  char last_line[128];         /**< Bản ghi CSV vừa ghi gần nhất */
} SD_Debug_t;

extern volatile SD_Debug_t g_sd_debug;

/**
 * @brief  Khởi tạo module dữ liệu và Mutex bảo vệ luồng FreeRTOS
 */
void App_Data_Init(void);

/**
 * @brief  Khóa Mutex bảo vệ SensorData trước khi đọc/ghi
 */
void App_Data_Lock(void);

/**
 * @brief  Mở khóa Mutex sau khi hoàn thành thao tác
 */
void App_Data_Unlock(void);

/**
 * @brief  Lấy con trỏ tới vùng nhớ SensorData dùng chung
 */
SensorData_t *App_Data_Get(void);

/**
 * @brief  Khởi tạo và Mount hệ thống tập tin FatFS trên thẻ nhớ SD
 */
bool App_Data_SD_Mount(void);

/**
 * @brief  Tạo tên file CSV chuẩn 8.3 xoay vòng theo tháng (VD: "2026_12.CSV"
 * hoặc "B2026_12.CSV"). Khi RTC chưa đồng bộ (< 1700000000), trả về
 * APP_SD_CSV_FILENAME ("DATA.CSV" / "BENCH.CSV").
 */
void App_Data_FormatCsvFilename(uint32_t timestamp_unix, char *out_name,
                                size_t out_size);

/**
 * @brief  Kiểm tra tên file trên SD có thuộc tập file log CSV của cấu hình
 * build hiện tại hay không.
 */
bool App_Data_IsManagedCsvFile(const char *filename);

/**
 * @brief  So sánh thứ tự thời gian của hai tên file CSV (file dự phòng <
 * YYYY_MM.CSV tăng dần).
 */
int App_Data_CsvNameCompare(const char *a, const char *b);

/**
 * @brief  Ghi bản ghi CSV và trả về byte offset của ký tự cờ sent ('0'/'1') để
 * cập nhật sau khi gửi
 */
bool App_Data_SD_LogCSV_WithOffset(const SensorData_t *data, bool sent_flag,
                                   uint32_t *out_sent_flag_offset);

/**
 * @brief  Tìm bản ghi cũ chưa được gửi (sent = 0) trong thẻ nhớ để gửi bù
 * (Store-and-Forward)
 * @param  out_line: Bộ đệm nhận dòng dữ liệu CSV
 * @param  max_len: Kích thước tối đa bộ đệm
 * @param  out_file_offset: Vị trí byte trong file để cập nhật cờ sent
 */
bool App_Data_SD_GetUnsentRecord(char *out_line, size_t max_len,
                                 uint32_t *out_file_offset);

/**
 * @brief  Cập nhật cờ sent = 1 cho bản ghi đã gửi bù thành công
 */
bool App_Data_SD_MarkSent(uint32_t file_offset);

/* Advance the RAM scan cursor only. Preserve malformed CSV rows for diagnosis.
 */
void App_Data_SD_SkipMalformedRecord(void);

/**
 * @brief  Unmount thẻ nhớ SD an toàn trước khi vào chế độ ngủ
 */
void App_Data_SD_Unmount(void);

/**
 * @brief  Đọc đúng `len` byte từ file nhị phân trên thẻ SD (dùng cho
 * CONFIG.BIN)
 */
bool App_Data_SD_ReadFile(const char *filename, void *buf, uint32_t len);

/**
 * @brief  Ghi đè nguyên tử `len` byte qua tệp tạm rồi đổi tên (tránh hỏng
 * CONFIG.BIN khi mất điện)
 */
bool App_Data_SD_WriteFileAtomic(const char *filename, const char *tmp_filename,
                                 const void *buf, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* LIBRARIES_APP_DATA_APP_DATA_H_ */
