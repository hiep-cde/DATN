/**
 * @file    app_data.c
 * @brief   Triển khai cấu trúc dữ liệu chung bảo vệ bằng Mutex và ghi log thẻ
 * nhớ SD FatFS.
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#include "app_data.h"
#include "../RTC_Lib/RTC_Lib.h"
#include "cmsis_os.h"
#include "fatfs.h"
#include <stdio.h>
#include <string.h>

#define APP_CSV_MIN_VALID_UNIX 1700000000UL

/* ============================================================================
 * BIẾN NỘI BỘ VÀ KHỐI BẢO VỆ DỮ LIỆU
 * ============================================================================
 */
static SensorData_t g_sensor_data;
static osMutexId_t g_data_mutex = NULL;
static StaticSemaphore_t g_mutex_cb;
static const osMutexAttr_t g_mutex_attr = {.name = "DataMutex",
                                           .attr_bits = osMutexRecursive |
                                                        osMutexPrioInherit,
                                           .cb_mem = &g_mutex_cb,
                                           .cb_size = sizeof(g_mutex_cb)};

static FATFS g_sd_fs;
static FIL g_sd_file;
static DIR s_sd_dir;
static FILINFO s_sd_fno;
static bool g_sd_mounted = false;
static char s_active_mark_file[16] = "";
static char s_scan_file[16] = "";
static DWORD s_unsent_scan_pos = 0U;
static DWORD s_after_pending_row = 0U;
static bool s_scan_at_latest_file = false;

/* ============================================================================
 * QUẢN LÝ DỮ LIỆU VÀ KHÓA LUỒNG
 * ============================================================================
 */

void App_Data_Init(void) {
  memset(&g_sensor_data, 0, sizeof(SensorData_t));
  memset((void *)&g_sd_debug, 0, sizeof(SD_Debug_t));
  s_active_mark_file[0] = '\0';
  s_scan_file[0] = '\0';
  s_unsent_scan_pos = 0U;
  s_after_pending_row = 0U;
  s_scan_at_latest_file = false;

  if (g_data_mutex == NULL) {
    g_data_mutex = osMutexNew(&g_mutex_attr);
  }
}

void App_Data_Lock(void) {
  if (g_data_mutex != NULL && osKernelGetState() == osKernelRunning) {
    (void)osMutexAcquire(g_data_mutex, osWaitForever);
  }
}

void App_Data_Unlock(void) {
  if (g_data_mutex != NULL && osKernelGetState() == osKernelRunning) {
    (void)osMutexRelease(g_data_mutex);
  }
}

SensorData_t *App_Data_Get(void) { return &g_sensor_data; }

/* ============================================================================
 * GHI VÀ TRUY VẤN THẺ NHỚ SD (FATFS)
 * ============================================================================
 */

bool App_Data_SD_Mount(void) {
  if (g_sd_mounted) {
    return true;
  }

  g_sd_debug.last_op = 1U;
  FRESULT fr = f_mount(&g_sd_fs, "", 1);
  g_sd_debug.last_fresult = (uint8_t)fr;

  if (fr == FR_OK) {
    g_sd_mounted = true;
    g_sd_debug.mounted = true;
    return true;
  }

  g_sd_mounted = false;
  g_sd_debug.mounted = false;
  return false;
}

void App_Data_SD_Unmount(void) {
  if (g_sd_mounted) {
    (void)f_mount(NULL, "", 1);
    g_sd_mounted = false;
    g_sd_debug.mounted = false;
  }
}

static void App_Data_ToUpperName(const char *src, char *dst, size_t dst_size) {
  if (dst == NULL || dst_size == 0U)
    return;
  size_t i = 0U;
  if (src != NULL) {
    for (; src[i] != '\0' && (i + 1U) < dst_size; ++i) {
      char c = src[i];
      if (c >= 'a' && c <= 'z') {
        c = (char)(c - ('a' - 'A'));
      }
      dst[i] = c;
    }
  }
  dst[i] = '\0';
}

static bool App_Data_IsDigit(char c) { return (c >= '0' && c <= '9'); }

void App_Data_FormatCsvFilename(uint32_t timestamp_unix, char *out_name,
                                size_t out_size) {
  if (out_name == NULL || out_size == 0U)
    return;

  if (timestamp_unix >= APP_CSV_MIN_VALID_UNIX) {
    RTC_DateTime_t dt = {0};
    uint32_t local_ts =
        timestamp_unix + ((uint32_t)APP_TIMEZONE_OFFSET_HOURS * 3600UL);
    if (local_ts < timestamp_unix) {
      local_ts = timestamp_unix;
    }
    RTC_Lib_UnixToDateTime(local_ts, &dt);
    if (dt.year >= 2023U && dt.year <= 2106U && dt.month >= 1U &&
        dt.month <= 12U) {
#if APP_GPS_SIM_BENCH
      (void)snprintf(out_name, out_size, "B%04u_%02u.CSV", (unsigned)dt.year,
                     (unsigned)dt.month);
#else
      (void)snprintf(out_name, out_size, "%04u_%02u.CSV", (unsigned)dt.year,
                     (unsigned)dt.month);
#endif
      return;
    }
  }

  strncpy(out_name, APP_SD_CSV_FILENAME, out_size - 1U);
  out_name[out_size - 1U] = '\0';
}

bool App_Data_IsManagedCsvFile(const char *filename) {
  if (filename == NULL || filename[0] == '\0')
    return false;
  char up[16];
  if (strlen(filename) >= sizeof(up))
    return false;
  App_Data_ToUpperName(filename, up, sizeof(up));

  if (strcmp(up, APP_SD_CSV_FILENAME) == 0) {
    return true;
  }

#if APP_GPS_SIM_BENCH
  /* Format 8.3: BYYYY_MM.CSV (12 chars) */
  if (strlen(up) != 12U || up[0] != 'B')
    return false;
  const char *ym = &up[1];
#else
  /* Format 8.3: YYYY_MM.CSV (11 chars) */
  if (strlen(up) != 11U)
    return false;
  const char *ym = &up[0];
#endif
  if (!App_Data_IsDigit(ym[0]) || !App_Data_IsDigit(ym[1]) ||
      !App_Data_IsDigit(ym[2]) || !App_Data_IsDigit(ym[3]) || ym[4] != '_' ||
      !App_Data_IsDigit(ym[5]) || !App_Data_IsDigit(ym[6]) ||
      strcmp(&ym[7], ".CSV") != 0) {
    return false;
  }
  unsigned month = (unsigned)(ym[5] - '0') * 10U + (unsigned)(ym[6] - '0');
  return (month >= 1U && month <= 12U);
}

int App_Data_CsvNameCompare(const char *a, const char *b) {
  char ua[16], ub[16];
  App_Data_ToUpperName(a, ua, sizeof(ua));
  App_Data_ToUpperName(b, ub, sizeof(ub));

  if (ua[0] == '\0' && ub[0] == '\0')
    return 0;
  if (ua[0] == '\0')
    return -1;
  if (ub[0] == '\0')
    return 1;

  bool a_fallback = (strcmp(ua, APP_SD_CSV_FILENAME) == 0);
  bool b_fallback = (strcmp(ub, APP_SD_CSV_FILENAME) == 0);
  if (a_fallback && b_fallback)
    return 0;
  if (a_fallback)
    return -1;
  if (b_fallback)
    return 1;

  return strcmp(ua, ub);
}

static bool App_Data_SD_FindNextCsvFile(const char *after_name, char *out_name,
                                        size_t out_size, bool *out_io_ok) {
  if (out_io_ok != NULL)
    *out_io_ok = false;
  if (out_name == NULL || out_size == 0U)
    return false;

  FRESULT fr = f_opendir(&s_sd_dir, "");
  g_sd_debug.last_fresult = (uint8_t)fr;
  if (fr != FR_OK) {
    return false;
  }

  char best[16] = "";
  bool has_best = false;

  for (;;) {
    fr = f_readdir(&s_sd_dir, &s_sd_fno);
    if (fr != FR_OK || s_sd_fno.fname[0] == '\0') {
      break;
    }
    if ((s_sd_fno.fattrib & AM_DIR) != 0U) {
      continue;
    }
    if (!App_Data_IsManagedCsvFile(s_sd_fno.fname)) {
      continue;
    }
    char cand[16];
    App_Data_ToUpperName(s_sd_fno.fname, cand, sizeof(cand));
    if (App_Data_CsvNameCompare(cand, after_name) <= 0) {
      continue;
    }
    if (!has_best || App_Data_CsvNameCompare(cand, best) < 0) {
      strncpy(best, cand, sizeof(best) - 1U);
      best[sizeof(best) - 1U] = '\0';
      has_best = true;
    }
  }

  FRESULT fr_close = f_closedir(&s_sd_dir);
  if (fr == FR_OK && fr_close != FR_OK) {
    fr = fr_close;
  }
  g_sd_debug.last_fresult = (uint8_t)fr;
  if (fr != FR_OK) {
    return false;
  }

  if (out_io_ok != NULL)
    *out_io_ok = true;
  if (!has_best) {
    return false;
  }

  strncpy(out_name, best, out_size - 1U);
  out_name[out_size - 1U] = '\0';
  return true;
}

bool App_Data_SD_LogCSV_WithOffset(const SensorData_t *data, bool sent_flag,
                                   uint32_t *out_sent_flag_offset) {
  if (data == NULL)
    return false;

  if (!App_Data_SD_Mount()) {
    g_sd_debug.write_err_count++;
    return false;
  }

  char csv_filename[16];
  App_Data_FormatCsvFilename(data->timestamp_unix, csv_filename,
                             sizeof(csv_filename));
  strncpy((char *)g_sd_debug.current_file, csv_filename,
          sizeof(g_sd_debug.current_file) - 1U);
  g_sd_debug.current_file[sizeof(g_sd_debug.current_file) - 1U] = '\0';

  g_sd_debug.last_op = 2U;
  FRESULT fr =
      f_open(&g_sd_file, csv_filename, FA_OPEN_ALWAYS | FA_READ | FA_WRITE);
  g_sd_debug.last_fresult = (uint8_t)fr;
  if (fr != FR_OK) {
    App_Data_SD_Unmount();
    g_sd_debug.write_err_count++;
    return false;
  }

  /* Nếu file mới tạo rỗng (kích thước = 0), ghi dòng tiêu đề CSV */
  if (f_size(&g_sd_file) == 0) {
    static const char csv_header[] =
        "timestamp,datetime,lat,lon,gps_valid,bat_pct,bat_volt,water_cm,water_"
        "mA,soil_moist,soil_temp,soil_ec,soil_ph,soil_n,soil_p,soil_k,soil_sal,"
        "soil_tds,status_flags,sent\r\n";
    UINT hdr_len = (UINT)(sizeof(csv_header) - 1U);
    UINT bw = 0;
    fr = f_write(&g_sd_file, csv_header, hdr_len, &bw);
    if (fr != FR_OK || bw != hdr_len) {
      g_sd_debug.last_fresult = (uint8_t)fr;
      (void)f_close(&g_sd_file);
      App_Data_SD_Unmount();
      g_sd_debug.write_err_count++;
      return false;
    }
  } else {
    /* Isolate an incomplete final row after power loss before appending a new
     * sample. */
    char tail = 0;
    UINT n = 0U;
    fr = f_lseek(&g_sd_file, f_size(&g_sd_file) - 1U);
    if (fr == FR_OK)
      fr = f_read(&g_sd_file, &tail, 1U, &n);
    if (fr == FR_OK && n != 1U)
      fr = FR_DISK_ERR;
    if (fr == FR_OK && tail != '\n') {
      fr = f_write(&g_sd_file, "\r\n", 2U, &n);
      if (fr == FR_OK && n != 2U)
        fr = FR_DISK_ERR;
    }
    if (fr != FR_OK) {
      g_sd_debug.last_fresult = (uint8_t)fr;
      (void)f_close(&g_sd_file);
      App_Data_SD_Unmount();
      g_sd_debug.write_err_count++;
      return false;
    }
  }

  /* Mã hóa cờ trạng thái thành 1 số nguyên 16-bit để debug gọn */
  uint16_t status_flags = data->alert_flags;
  if (data->boost_12v_active)
    status_flags |= (1U << 0);
  if (data->soil_valid)
    status_flags |= (1U << 1);
  if (data->water_valid)
    status_flags |= (1U << 2);
  if (data->water_wire_broken)
    status_flags |= (1U << 3);
  if (data->water_sensor_fault)
    status_flags |= (1U << 4);
  if (data->bat_valid)
    status_flags |= (1U << 5);
  if (data->gps_valid)
    status_flags |= (1U << 6);
  if (data->sim_registered)
    status_flags |= (1U << 7);
  if (data->sd_card_ok)
    status_flags |= (1U << 8);

  char line_buf[256];
  int len = snprintf(
      line_buf, sizeof(line_buf),
      "%lu,%s,%.6f,%.6f,%d,%.1f,%.2f,%.1f,%.2f,%.1f,%.1f,%.2f,%.1f,%u,%u,%u,%u,"
      "%u,0x%04X,%d\r\n",
      (unsigned long)data->timestamp_unix,
      (data->datetime_str[0] != '\0') ? data->datetime_str : "N/A",
      data->latitude, data->longitude, data->gps_valid ? 1 : 0,
      data->bat_percent, data->bat_voltage, data->water_level_cm,
      data->water_current_mA, data->soil_moisture, data->soil_temp,
      data->soil_ec, data->soil_ph, data->soil_n, data->soil_p, data->soil_k,
      data->soil_salinity, data->soil_tds, status_flags, sent_flag ? 1 : 0);

  if (len <= 0 || len >= (int)sizeof(line_buf)) {
    (void)f_close(&g_sd_file);
    g_sd_debug.write_err_count++;
    return false;
  }

  g_sd_debug.last_op = 3U;
  uint32_t line_start = (uint32_t)f_tell(&g_sd_file);
  UINT bytes_written = 0;
  fr = f_write(&g_sd_file, line_buf, (UINT)len, &bytes_written);
  g_sd_debug.last_bytes_written = (uint32_t)bytes_written;
  g_sd_debug.file_size_bytes = (uint32_t)f_size(&g_sd_file);
  /* f_close() trong FatFS tu dong goi sync_fs() xuong the SD, khong can goi
   * f_sync() trung lap */
  FRESULT fr_close = f_close(&g_sd_file);
  if (fr == FR_OK && fr_close != FR_OK) {
    fr = fr_close;
  }
  g_sd_debug.last_fresult = (uint8_t)fr;

  bool ok = (fr == FR_OK && bytes_written == (UINT)len);
  if (ok) {
    strncpy(s_active_mark_file, csv_filename, sizeof(s_active_mark_file) - 1U);
    s_active_mark_file[sizeof(s_active_mark_file) - 1U] = '\0';
    if (!sent_flag && s_scan_file[0] != '\0') {
      int cmp = App_Data_CsvNameCompare(csv_filename, s_scan_file);
      if (cmp < 0) {
        strncpy(s_scan_file, csv_filename, sizeof(s_scan_file) - 1U);
        s_scan_file[sizeof(s_scan_file) - 1U] = '\0';
        s_unsent_scan_pos = line_start;
        s_scan_at_latest_file = false;
      } else if (cmp > 0) {
        s_scan_at_latest_file = false;
      }
    }
    if (out_sent_flag_offset != NULL && len >= 3) {
      *out_sent_flag_offset = line_start + (uint32_t)(len - 3);
    }
    g_sd_debug.write_ok_count++;
    strncpy((char *)g_sd_debug.last_line, line_buf,
            sizeof(g_sd_debug.last_line) - 1U);
    g_sd_debug.last_line[sizeof(g_sd_debug.last_line) - 1U] = '\0';
  } else {
    g_sd_debug.write_err_count++;
    App_Data_SD_Unmount();
  }
  return ok;
}

bool App_Data_SD_GetUnsentRecord(char *out_line, size_t max_len,
                                 uint32_t *out_file_offset) {
  if (out_line == NULL || out_file_offset == NULL || max_len < 64)
    return false;

  if (!App_Data_SD_Mount())
    return false;

  uint32_t scan_start = HAL_GetTick();
  char line_buf[256];

  for (;;) {
    if (s_scan_file[0] == '\0') {
      bool io_ok = false;
      if (!App_Data_SD_FindNextCsvFile("", s_scan_file, sizeof(s_scan_file),
                                       &io_ok)) {
        if (!io_ok) {
          App_Data_SD_Unmount();
        }
        return false;
      }
      s_unsent_scan_pos = 0U;
      s_scan_at_latest_file = false;
    }

    g_sd_debug.last_op = 4U;
    FRESULT fr = f_open(&g_sd_file, s_scan_file, FA_READ | FA_WRITE);
    g_sd_debug.last_fresult = (uint8_t)fr;
    if (fr != FR_OK) {
      if (fr == FR_NO_FILE) {
        /* File đã bị xóa hoặc thẻ SD vừa đổi -> tiến tới file kế tiếp, hoặc đặt
         * lại về đầu ở chu kỳ sau */
        char next_after_missing[16];
        bool io_ok = false;
        s_unsent_scan_pos = 0U;
        s_scan_at_latest_file = false;
        if (App_Data_SD_FindNextCsvFile(s_scan_file, next_after_missing,
                                        sizeof(next_after_missing), &io_ok) &&
            (uint32_t)(HAL_GetTick() - scan_start) < 400U) {
          strncpy(s_scan_file, next_after_missing, sizeof(s_scan_file) - 1U);
          s_scan_file[sizeof(s_scan_file) - 1U] = '\0';
          continue;
        }
        s_scan_file[0] = '\0';
        if (!io_ok) {
          App_Data_SD_Unmount();
        }
        return false;
      }
      App_Data_SD_Unmount();
      return false;
    }

    bool found = false;
    bool budget_exhausted = false;
    DWORD line_start_pos = 0U;
    DWORD fsz = f_size(&g_sd_file);
    bool header_ok = false;

    if (s_unsent_scan_pos > fsz) {
      s_unsent_scan_pos = 0U;
      s_scan_at_latest_file = false;
    }

    if (s_unsent_scan_pos < fsz) {
      if (s_unsent_scan_pos > 0U) {
        if (f_lseek(&g_sd_file, s_unsent_scan_pos) != FR_OK) {
          (void)f_close(&g_sd_file);
          App_Data_SD_Unmount();
          return false;
        }
        header_ok = true;
      } else {
        header_ok = f_gets(line_buf, sizeof(line_buf), &g_sd_file) != NULL &&
                    !f_error(&g_sd_file);
        if (header_ok) {
          s_unsent_scan_pos = f_tell(&g_sd_file);
        }
      }

      if (header_ok) {
        /* Continue from the saved row next cycle, even on a transient read
         * error. */
        for (unsigned scanned = 0U; f_tell(&g_sd_file) < fsz; ++scanned) {
          if ((scanned & 31U) == 0U) {
            extern void App_Iwdg_Refresh(void);
            App_Iwdg_Refresh();
            if (scanned > 0U &&
                (uint32_t)(HAL_GetTick() - scan_start) >= 400U) {
              budget_exhausted = true;
              break;
            }
          }
          line_start_pos = f_tell(&g_sd_file);
          if (f_gets(line_buf, sizeof(line_buf), &g_sd_file) == NULL ||
              f_error(&g_sd_file)) {
            break;
          }

          size_t l = strlen(line_buf);
          /* Tìm trường 'sent' (trường cuối cùng) bằng cách tìm dấu phẩy CUỐI
           * CÙNG */
          char *last_comma = NULL;
          for (size_t ci = l; ci > 0U; ci--) {
            if (line_buf[ci - 1U] == ',') {
              last_comma = &line_buf[ci - 1U];
              break;
            }
          }
          /* Kiểm tra trường sent = '0' (chưa gửi) */
          if (last_comma != NULL && *(last_comma + 1) == '0' &&
              (*(last_comma + 2) == '\r' || *(last_comma + 2) == '\n' ||
               *(last_comma + 2) == '\0')) {
            strncpy(out_line, line_buf, max_len - 1U);
            out_line[max_len - 1U] = '\0';
            *out_file_offset = (uint32_t)(line_start_pos +
                                          (size_t)(last_comma + 1 - line_buf));
            s_after_pending_row = f_tell(&g_sd_file);
            s_unsent_scan_pos = line_start_pos;
            strncpy(s_active_mark_file, s_scan_file,
                    sizeof(s_active_mark_file) - 1U);
            s_active_mark_file[sizeof(s_active_mark_file) - 1U] = '\0';
            found = true;
            break;
          }
          s_unsent_scan_pos = f_tell(&g_sd_file);
        }
      }
    }

    bool read_ok = !f_error(&g_sd_file);
    FRESULT close_result = f_close(&g_sd_file);
    if (!read_ok || close_result != FR_OK) {
      App_Data_SD_Unmount();
      return false;
    }
    if (found) {
      return true;
    }
    if (budget_exhausted || s_unsent_scan_pos < fsz) {
      return false;
    }

    /* Đã quét hết EOF của s_scan_file: chuyển sang file tháng kế tiếp nếu có */
    if (s_scan_at_latest_file) {
      return false;
    }

    char next_file[16];
    bool io_ok = false;
    if (!App_Data_SD_FindNextCsvFile(s_scan_file, next_file, sizeof(next_file),
                                     &io_ok)) {
      if (!io_ok) {
        App_Data_SD_Unmount();
        return false;
      }
      s_scan_at_latest_file = true;
      return false;
    }

    strncpy(s_scan_file, next_file, sizeof(s_scan_file) - 1U);
    s_scan_file[sizeof(s_scan_file) - 1U] = '\0';
    s_unsent_scan_pos = 0U;
    if ((uint32_t)(HAL_GetTick() - scan_start) >= 400U) {
      return false;
    }
  }
}

void App_Data_SD_SkipMalformedRecord(void) {
  s_unsent_scan_pos = s_after_pending_row;
}

bool App_Data_SD_MarkSent(uint32_t file_offset) {
  if (!App_Data_SD_Mount())
    return false;

  const char *target_file = (s_active_mark_file[0] != '\0')
                                ? s_active_mark_file
                                : APP_SD_CSV_FILENAME;
  g_sd_debug.last_op = 5U;
  FRESULT fr = f_open(&g_sd_file, target_file, FA_WRITE | FA_READ);
  g_sd_debug.last_fresult = (uint8_t)fr;
  if (fr != FR_OK) {
    App_Data_SD_Unmount();
    return false;
  }

  /* FatFS extends writable files when seeking beyond EOF. */
  fr = (file_offset < f_size(&g_sd_file)) ? f_lseek(&g_sd_file, file_offset)
                                          : FR_INVALID_PARAMETER;
  if (fr == FR_OK) {
    UINT bw = 0;
    char flag = '1';
    fr = f_write(&g_sd_file, &flag, 1, &bw);
    if (fr == FR_OK && bw != 1U) {
      fr = FR_DISK_ERR;
    }
  }
  FRESULT fr_close = f_close(&g_sd_file);
  if (fr == FR_OK && fr_close != FR_OK) {
    fr = fr_close;
  }
  g_sd_debug.last_fresult = (uint8_t)fr;

  if (fr != FR_OK)
    App_Data_SD_Unmount();
  return (fr == FR_OK);
}

bool App_Data_SD_ReadFile(const char *filename, void *buf, uint32_t len) {
  if (filename == NULL || buf == NULL || len == 0U || !App_Data_SD_Mount()) {
    return false;
  }

  FRESULT fr = f_open(&g_sd_file, filename, FA_READ);
  if (fr != FR_OK) {
    if (fr != FR_NO_FILE) {
      App_Data_SD_Unmount();
    }
    return false;
  }

  if ((uint32_t)f_size(&g_sd_file) != len) {
    (void)f_close(&g_sd_file);
    return false;
  }

  UINT br = 0U;
  fr = f_read(&g_sd_file, buf, (UINT)len, &br);
  FRESULT fr_close = f_close(&g_sd_file);
  if (fr == FR_OK && fr_close != FR_OK) {
    fr = fr_close;
  }
  return (fr == FR_OK && br == (UINT)len);
}

bool App_Data_SD_WriteFileAtomic(const char *filename, const char *tmp_filename,
                                 const void *buf, uint32_t len) {
  if (filename == NULL || tmp_filename == NULL || buf == NULL || len == 0U ||
      !App_Data_SD_Mount()) {
    return false;
  }

  FRESULT fr = f_open(&g_sd_file, tmp_filename, FA_CREATE_ALWAYS | FA_WRITE);
  if (fr != FR_OK) {
    App_Data_SD_Unmount();
    return false;
  }

  UINT bw = 0U;
  fr = f_write(&g_sd_file, buf, (UINT)len, &bw);
  FRESULT fr_close = f_close(&g_sd_file);
  if (fr == FR_OK && fr_close != FR_OK) {
    fr = fr_close;
  }
  if (fr != FR_OK || bw != (UINT)len) {
    (void)f_unlink(tmp_filename);
    App_Data_SD_Unmount();
    return false;
  }

  /* Swap only after the temp file is flushed so a mid-write reset preserves the
   * prior config. */
  fr = f_unlink(filename);
  if (fr != FR_OK && fr != FR_NO_FILE) {
    App_Data_SD_Unmount();
    return false;
  }
  fr = f_rename(tmp_filename, filename);
  if (fr != FR_OK) {
    App_Data_SD_Unmount();
    return false;
  }
  return true;
}
