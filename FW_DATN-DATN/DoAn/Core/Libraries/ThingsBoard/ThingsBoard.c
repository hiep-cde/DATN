/**
 * @file    ThingsBoard.c
 * @brief   Triển khai thư viện giao tiếp ThingsBoard IoT Server qua SIM A7670C MQTT.
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#include "ThingsBoard.h"
#include "../../../../Shared/ota_flash.h"
#include "../../../../Shared/tb_json.h"
#include "../app_power/app_power.h"
#include "../ota_manager/ota_manager.h"
#include "cmsis_os.h"
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>

/* ============================================================================
 * BIẾN NỘI BỘ VÀ TIỆN ÍCH DELAY AN TOÀN
 * ============================================================================ */

static A7670C_Handle_t           *g_tb_sim = NULL;
static App_RuntimeConfig_t       *g_tb_active_cfg = NULL;
static bool                       g_tb_mqtt_connected = false;
static bool                       g_tb_subscribed = false;
static bool                       g_tb_shared_request_pending = true;
static bool                       g_tb_cfg_boot_synced = false;
static bool                       g_tb_cfg_save_pending = false;
volatile ThingsBoard_Debug_t g_tb_debug = {0};

static void TbRecordStage(uint8_t stage, bool is_error) {
    g_tb_debug.last_stage = stage;
    if (g_tb_sim != NULL) {
        (void)A7670C_CopyLastResponse(g_tb_sim, (char *)g_tb_debug.last_at_rsp, sizeof(g_tb_debug.last_at_rsp));
    }
    if (is_error) {
        g_tb_debug.fail_count++;
    }
}

static void SafeDelayMs(uint32_t ms) {
#if (A7670C_USE_FREERTOS == 1)
    if (osKernelGetState() == osKernelRunning) {
        osDelay(ms);
    } else {
        HAL_Delay(ms);
    }
#else
    HAL_Delay(ms);
#endif
}

/* ============================================================================
 * KHỞI TẠO VÀ QUẢN LÝ NGUỒN SIM CHO THINGSBOARD
 * ============================================================================ */

void ThingsBoard_Init(A7670C_Handle_t *sim_handle) {
    g_tb_sim = sim_handle;
    g_tb_mqtt_connected = false;
    g_tb_subscribed = false;
    g_tb_cfg_boot_synced = false;
    g_tb_cfg_save_pending = false;
    g_tb_shared_request_pending = true;
    memset((void *)&g_tb_debug, 0, sizeof(g_tb_debug));
}

void ThingsBoard_BindConfig(App_RuntimeConfig_t *cfg) {
    g_tb_active_cfg = cfg;
}

bool ThingsBoard_IsAttrRespSubscribed(void) {
    return g_tb_mqtt_connected && g_tb_subscribed;
}

bool ThingsBoard_WakeSim(void) {
    if (g_tb_sim == NULL) return false;

    /* Nếu đã biết SIM đang TẮT NGUỒN hoàn toàn -> bật thẳng bằng chân PWRKEY luôn */
    if (g_tb_sim->power_mode == A7670C_MODE_POWER_OFF) {
        g_tb_mqtt_connected = false;
        g_tb_subscribed = false;
        A7670C_Status_t st = A7670C_PowerOn(g_tb_sim);
        g_tb_debug.last_sim_status = (uint8_t)st;
        if (st != A7670C_OK) {
            TbRecordStage(1U, true);
            return false;
        }
        return true;
    }

    /* Nếu SIM đang ở trạng thái ACTIVE và phản hồi AT ngay -> trả về luôn */
    if (g_tb_sim->power_mode == A7670C_MODE_ACTIVE && A7670C_Ping(g_tb_sim) == A7670C_OK) {
        return true;
    }

    /* 1. Kéo DTR xuống LOW để kích hoạt module thức giấc từ CSCLK=1 */
    A7670C_WakeUpFromDtrSleep(g_tb_sim);

    /* 2. Thử gửi lệnh AT tối đa 3 lần để xác nhận SIM đã tỉnh UART */
    for (uint8_t i = 0; i < 3; i++) {
        if (A7670C_Ping(g_tb_sim) == A7670C_OK) {
            return true;
        }
        SafeDelayMs(200);
    }

    /* 3. Fallback: Nếu Ping vẫn chưa phản hồi (module tắt nguồn hoàn toàn / Cold Boot),
     *    tiến hành kích xung chân PWRKEY để khởi động module */
    g_tb_mqtt_connected = false;
    g_tb_subscribed = false;
    A7670C_Status_t st = A7670C_PowerOn(g_tb_sim);
    g_tb_debug.last_sim_status = (uint8_t)st;
    if (st == A7670C_OK) {
        return true;
    }

    TbRecordStage(1U, true);
    return false;
}

bool ThingsBoard_CheckNetwork(void) {
    if (g_tb_sim == NULL) return false;

    /* Kiểm tra đăng ký mạng 4G/2G với thời gian timeout giới hạn */
    A7670C_Status_t st = A7670C_AutoRegisterNetwork(g_tb_sim, APP_SIM_NET_REG_TIMEOUT_MS);
    g_tb_debug.last_sim_status = (uint8_t)st;
    bool registered = (st == A7670C_OK);

    if (registered) {
        /* Cho ngan nhip 400ms sau khi vao mang de PDP Data & DNS san sang cho MQTT */
        SafeDelayMs(400U);
    } else {
        TbRecordStage(2U, true);
    }

    A7670C_Status_t signal_status = A7670C_GetSignalQuality(g_tb_sim);

    App_Data_Lock();
    SensorData_t *data = App_Data_Get();
    data->sim_registered = registered;
    data->sim_csq        = (signal_status == A7670C_OK && g_tb_sim->network.rssi <= 31U)
                           ? g_tb_sim->network.rssi : 99U;
    App_Data_Unlock();

    return registered;
}

/* ============================================================================
 * KẾT NỐI VÀ GỬI DỮ LIỆU TELEMETRY LÊN THINGSBOARD
 * ============================================================================ */

bool ThingsBoard_Connect(void) {
    if (g_tb_mqtt_connected) {
        return true;
    }
    if (g_tb_sim == NULL) return false;

    char cmd[160];

    /* Khởi động service MQTT của A7670C; nếu service hoặc client cũ còn treo -> dọn dẹp và khởi động lại sạch */
    A7670C_Status_t st = A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTSTART\r\n", "OK", 3000);
    if (st != A7670C_OK) {
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTDISC=0,120\r\n", "OK", 2000);
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTREL=0\r\n", "OK", 1000);
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTSTOP\r\n", "OK", 1000);
        SafeDelayMs(200U);
        st = A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTSTART\r\n", "OK", 3000);
        if (st != A7670C_OK) {
            g_tb_debug.last_sim_status = (uint8_t)st;
            TbRecordStage(3U, true);
            g_tb_mqtt_connected = false;
            return false;
        }
    }
    /* Cho +CMQTTSTART: 0 hoan tat khoi tao stack MQTT truoc khi cap phat Client */
    SafeDelayMs(300U);

    snprintf(cmd, sizeof(cmd), "AT+CMQTTACCQ=0,\"%s\"\r\n", APP_TB_CLIENT_ID);
    st = A7670C_SendAtCommand(g_tb_sim, cmd, "OK", 2000);
    if (st != A7670C_OK) {
        /* Nếu Client 0 đã bị chiếm từ phiên trước -> giải phóng rồi cấp phát lại */
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTREL=0\r\n", "OK", 1000);
        st = A7670C_SendAtCommand(g_tb_sim, cmd, "OK", 2000);
        if (st != A7670C_OK) {
            g_tb_debug.last_sim_status = (uint8_t)st;
            TbRecordStage(4U, true);
            (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTSTOP\r\n", "OK", 1000);
            g_tb_mqtt_connected = false;
            return false;
        }
    }

    /* Kết nối đến MQTT Broker (Access Token chỉ có Username, Basic Auth có Username/Password, hoặc ẩn danh)
     * KeepAlive = 180s để tránh mất kết nối khi chờ GPS hoặc đọc cảm biến lâu */
    const char *mqtt_user = "";
    const char *mqtt_pass = "";
#ifdef APP_TB_USERNAME
    mqtt_user = APP_TB_USERNAME;
#endif
#ifdef APP_TB_PASSWORD
    mqtt_pass = APP_TB_PASSWORD;
#endif

    if (mqtt_user[0] != '\0') {
        if (mqtt_pass[0] != '\0') {
            snprintf(cmd, sizeof(cmd), "AT+CMQTTCONNECT=0,\"tcp://%s:%u\",180,1,\"%s\",\"%s\"\r\n",
                     APP_TB_SERVER_HOST, APP_TB_SERVER_PORT, mqtt_user, mqtt_pass);
            st = A7670C_SendAtCommand(g_tb_sim, cmd, "+CMQTTCONNECT: 0,0", 20000);
        } else {
            /* Access Token: thử password rỗng "" trước; nếu SIM trả AT ERROR thì bỏ tham số password */
            snprintf(cmd, sizeof(cmd), "AT+CMQTTCONNECT=0,\"tcp://%s:%u\",180,1,\"%s\",\"\"\r\n",
                     APP_TB_SERVER_HOST, APP_TB_SERVER_PORT, mqtt_user);
            st = A7670C_SendAtCommand(g_tb_sim, cmd, "+CMQTTCONNECT: 0,0", 20000);
            if (st == A7670C_ERR_AT_ERROR) {
                snprintf(cmd, sizeof(cmd), "AT+CMQTTCONNECT=0,\"tcp://%s:%u\",180,1,\"%s\"\r\n",
                         APP_TB_SERVER_HOST, APP_TB_SERVER_PORT, mqtt_user);
                st = A7670C_SendAtCommand(g_tb_sim, cmd, "+CMQTTCONNECT: 0,0", 20000);
            }
        }
    } else {
        snprintf(cmd, sizeof(cmd), "AT+CMQTTCONNECT=0,\"tcp://%s:%u\",180,1\r\n",
                 APP_TB_SERVER_HOST, APP_TB_SERVER_PORT);
        st = A7670C_SendAtCommand(g_tb_sim, cmd, "+CMQTTCONNECT: 0,0", 20000);
    }
    g_tb_debug.last_sim_status = (uint8_t)st;
    if (st == A7670C_OK) {
        g_tb_mqtt_connected = true;
        g_tb_subscribed = false;
        return true;
    }

    TbRecordStage(5U, true);
    /* Kết nối thất bại -> dọn dẹp Client để tránh kẹt ở chu kỳ sau */
    (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTREL=0\r\n", "OK", 1000);
    (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTSTOP\r\n", "OK", 1000);
    g_tb_mqtt_connected = false;
    g_tb_subscribed = false;
    return false;
}

void ThingsBoard_Disconnect(void) {
    if (g_tb_sim != NULL && g_tb_mqtt_connected) {
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTDISC=0,120\r\n", "OK", 3000);
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTREL=0\r\n", "OK", 2000);
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTSTOP\r\n", "OK", 2000);
        g_tb_mqtt_connected = false;
        g_tb_subscribed = false;
    }
}

static bool ThingsBoard_PublishTopic(const char *topic, const char *payload, uint16_t payload_len, bool record_telemetry_ok) {
    if (g_tb_sim == NULL || topic == NULL || payload == NULL) return false;

    A7670C_Status_t st = A7670C_MqttPublish(g_tb_sim, topic, (const uint8_t *)payload, payload_len, 1U, 15000U);
    g_tb_debug.last_sim_status = (uint8_t)st;
    if (st == A7670C_OK) {
        if (record_telemetry_ok) {
            g_tb_debug.ok_count++;
            TbRecordStage(9U, false);
        }
        return true;
    }

    TbRecordStage(8U, true);
    g_tb_mqtt_connected = false;
    g_tb_subscribed = false;
    return false;
}

static bool TbAppendJson(char *buf, size_t cap, int *pos, const char *fmt, ...) {
    if (*pos < 0 || (size_t)(*pos) >= cap) {
        return false;
    }
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(&buf[*pos], cap - (size_t)(*pos), fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= (cap - (size_t)(*pos))) {
        return false;
    }
    *pos += n;
    return true;
}

uint16_t ThingsBoard_GetAlertFlags(const SensorData_t *data) {
    if (g_tb_active_cfg == NULL) return 0U;
    bool alert_moist = data->soil_valid &&
                           (g_tb_active_cfg->moisture_min > 0.0f) &&
                           (data->soil_moisture < g_tb_active_cfg->moisture_min);
    bool alert_ph    = data->soil_valid &&
                           (((g_tb_active_cfg->ph_min > 0.0f) && (data->soil_ph < g_tb_active_cfg->ph_min)) ||
                            ((g_tb_active_cfg->ph_max < 14.0f) && (data->soil_ph > g_tb_active_cfg->ph_max)));
    bool alert_bat   = data->bat_valid &&
                           (g_tb_active_cfg->battery_min > 0.0f) &&
                           (data->bat_percent < g_tb_active_cfg->battery_min);
    return APP_LOG_ALERTS_VALID | (alert_moist ? APP_LOG_MOIST_LOW : 0U) |
           (alert_ph ? APP_LOG_PH_ALERT : 0U) | (alert_bat ? APP_LOG_BAT_LOW : 0U);
}

static bool ThingsBoard_PublishOnce(const SensorData_t *data, bool replayed) {
    char payload[896];
    int len = 0;
    bool has_ts = (data->timestamp_unix >= 1700000000UL);

    /* Luu y: newlib-nano khong ho tro %llu 64-bit trong snprintf; dung %lu000 cho epoch ms
     * de tranh lech va_arg tren Cortex-M3. Chi dinh kem "ts" khi RTC da dong bo >= nam 2023. */
    if (has_ts) {
        if (!TbAppendJson(payload, sizeof(payload), &len,
                          "{\"ts\":%lu000,\"values\":{",
                          (unsigned long)data->timestamp_unix)) {
            return false;
        }
    } else {
        if (!TbAppendJson(payload, sizeof(payload), &len, "{")) {
            return false;
        }
    }

    if (!TbAppendJson(payload, sizeof(payload), &len,
                      "\"soil_valid\":%s,"
                      "\"water_valid\":%s,"
                      "\"water_wire_broken\":%s,"
                      "\"water_sensor_fault\":%s,"
                      "\"gps_valid\":%s,"
                      "\"rtc_valid\":%s,"
                      "\"bat_valid\":%s,"
                      "\"replayed\":%s",
                      data->soil_valid ? "true" : "false",
                      data->water_valid ? "true" : "false",
                      data->water_wire_broken ? "true" : "false",
                      data->water_sensor_fault ? "true" : "false",
                      data->gps_valid ? "true" : "false",
                      has_ts ? "true" : "false",
                      data->bat_valid ? "true" : "false",
                      replayed ? "true" : "false")) {
        return false;
    }

    if (!replayed && !TbAppendJson(payload, sizeof(payload), &len,
            ",\"board_state\":\"awake\",\"sim_csq\":%u,\"sd_card_ok\":%s",
            (unsigned)data->sim_csq, data->sd_card_ok ? "true" : "false")) return false;
    if (data->wake_reason && !TbAppendJson(payload, sizeof(payload), &len,
            ",\"wake_reason\":\"%s\",\"wake_count\":%lu,\"sample_in_wake\":%lu,\"system_mode\":%u",
            data->wake_reason, (unsigned long)data->wake_count, (unsigned long)data->sample_in_wake,
            (unsigned)data->system_mode)) return false;

    if (data->bat_valid && !TbAppendJson(payload, sizeof(payload), &len,
            ",\"battery_percent\":%.1f,\"bat_voltage\":%.2f", data->bat_percent, data->bat_voltage)) {
        return false;
    }
    if (data->soil_valid) {
        if (!TbAppendJson(payload, sizeof(payload), &len,
                          ",\"soil_moisture\":%.1f,"
                          "\"soil_temp\":%.1f,"
                          "\"soil_ec\":%.2f,"
                          "\"soil_ph\":%.1f,"
                          "\"soil_n\":%u,"
                          "\"soil_p\":%u,"
                          "\"soil_k\":%u,"
                          "\"soil_salinity\":%u,"
                          "\"soil_tds\":%u",
                          data->soil_moisture,
                          data->soil_temp,
                          data->soil_ec,
                          data->soil_ph,
                          data->soil_n,
                          data->soil_p,
                          data->soil_k,
                          data->soil_salinity,
                          data->soil_tds)) {
            return false;
        }
    }

    if (data->water_valid) {
        if (!TbAppendJson(payload, sizeof(payload), &len,
                          ",\"water_level_cm\":%.1f,\"water_current_mA\":%.2f",
                          data->water_level_cm, data->water_current_mA)) {
            return false;
        }
    }

    if (data->gps_valid) {
        if (!TbAppendJson(payload, sizeof(payload), &len,
                          ",\"latitude\":%.6f,\"longitude\":%.6f",
                          data->latitude,
                          data->longitude)) {
            return false;
        }
    }

    /* Historical CSV rows do not contain altitude. */
    if (!replayed && data->gps_valid && !TbAppendJson(payload, sizeof(payload), &len,
            ",\"altitude\":%.1f", data->altitude)) return false;

    uint16_t alerts = data->alert_flags;
    if ((alerts & APP_LOG_ALERTS_VALID) != 0U) {
        if (!TbAppendJson(payload, sizeof(payload), &len,
                          ",\"alert_moisture_low\":%s,\"alert_ph\":%s,\"alert_battery_low\":%s",
                          (alerts & APP_LOG_MOIST_LOW) ? "true" : "false",
                          (alerts & APP_LOG_PH_ALERT) ? "true" : "false",
                          (alerts & APP_LOG_BAT_LOW) ? "true" : "false")) {
            return false;
        }
    }

    if (!TbAppendJson(payload, sizeof(payload), &len, has_ts ? "}}" : "}")) {
        return false;
    }

    return ThingsBoard_PublishTopic(APP_TB_TOPIC_TELEMETRY, payload, (uint16_t)len, true);
}

bool ThingsBoard_SendTelemetry(const SensorData_t *data) {
    if (g_tb_sim == NULL || data == NULL) return false;

    for (uint8_t attempt = 0U; attempt < 2U; attempt++) {
        if (ThingsBoard_Connect() && ThingsBoard_PublishOnce(data, false)) {
            return true;
        }

        /* Neu phien MQTT cu dut hoac lan dau DNS/Broker chua san sang -> don sach va thu lai 1 lan */
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTDISC=0,120\r\n", "OK", 1000);
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTREL=0\r\n", "OK", 1000);
        (void)A7670C_SendAtCommand(g_tb_sim, "AT+CMQTTSTOP\r\n", "OK", 1000);
        g_tb_mqtt_connected = false;
        g_tb_subscribed = false;

        if (attempt == 0U) {
            SafeDelayMs(1000U);
        }
    }

    return false;
}

/* ============================================================================
 * CƠ CHẾ GỬI BÙ DỮ LIỆU CŨ TỪ THẺ NHỚ SD (STORE-AND-FORWARD)
 * ============================================================================ */

static bool TbCsvUint(const char *s, unsigned base, uint32_t limit, uint32_t *out) {
    if (!isdigit((unsigned char)*s)) return false;
    errno = 0;
    char *end;
    unsigned long value = strtoul(s, &end, base);
    if (*end || errno == ERANGE || value > limit) return false;
    *out = (uint32_t)value;
    return true;
}

static bool TbCsvFloat(const char *s, float *out) {
    char *end;
    float value = strtof(s, &end);
    if (end == s || *end || !isfinite(value)) return false;
    *out = value;
    return true;
}

/* Current schema has flags before sent. The older complete row has only sent. */
static bool TbParseSavedSample(char *line, SensorData_t *d) {
    char *col[20];
    size_t count = 0U;
    line[strcspn(line, "\r\n")] = '\0';
    for (char *p = line; p != NULL;) {
        if (count == 20U) return false;
        col[count++] = p;
        p = strchr(p, ',');
        if (p) *p++ = '\0';
    }
    if ((count != 19U && count != 20U) || strcmp(col[count - 1U], "0") != 0) return false;
    uint32_t gps_valid, flags = 0U;
    if (!TbCsvUint(col[0], 10, UINT32_MAX, &d->timestamp_unix) ||
        !TbCsvFloat(col[2], &d->latitude) || !TbCsvFloat(col[3], &d->longitude) ||
        !TbCsvUint(col[4], 10, 1U, &gps_valid)) return false;
    float *measurements[] = {&d->bat_percent, &d->bat_voltage, &d->water_level_cm, &d->water_current_mA,
                             &d->soil_moisture, &d->soil_temp, &d->soil_ec, &d->soil_ph};
    for (size_t i = 0; i < sizeof(measurements)/sizeof(measurements[0]); ++i)
        if (!TbCsvFloat(col[5U + i], measurements[i])) return false;
    uint16_t *soil[] = {&d->soil_n, &d->soil_p, &d->soil_k, &d->soil_salinity, &d->soil_tds};
    for (size_t i = 0; i < sizeof(soil)/sizeof(soil[0]); ++i) {
        uint32_t value;
        if (!TbCsvUint(col[13U + i], 10, UINT16_MAX, &value)) return false;
        *soil[i] = (uint16_t)value;
    }
    if (count == 20U && !TbCsvUint(col[18], 16, UINT16_MAX, &flags)) return false;
    d->gps_valid = gps_valid || (flags & (1U << 6));
    d->soil_valid = count == 19U || (flags & (1U << 1));
    d->water_valid = count == 19U || (flags & (1U << 2));
    d->bat_valid = count == 19U || (flags & (1U << 5));
    d->water_wire_broken = (flags & (1U << 3)) != 0U;
    d->water_sensor_fault = (flags & (1U << 4)) != 0U;
    d->alert_flags = (uint16_t)flags;
    return true;
}

void ThingsBoard_ProcessStoreAndForward(uint32_t cycle_start, uint32_t interval_ms) {
    char line[256];
    uint32_t flag_offset;
    /* Always try one queued row after a live upload. Additional rows use available cycle time. */
    for (unsigned i = 0; i < APP_SD_STORE_FORWARD_LIMIT; ++i) {
        App_Iwdg_Refresh();
        if (i && (uint32_t)(HAL_GetTick() - cycle_start) >= interval_ms) break;
        if (!App_Data_SD_GetUnsentRecord(line, sizeof(line), &flag_offset)) break;
        SensorData_t saved = {0};
        if (!TbParseSavedSample(line, &saved)) {
            App_Data_SD_SkipMalformedRecord();
            continue;
        }
        /* Live MQTT session, one QoS 1 attempt. Retry the same row after any failure. */
        if (!ThingsBoard_PublishOnce(&saved, true) || !App_Data_SD_MarkSent(flag_offset)) break;
    }
}

/* ============================================================================
 * ĐƯA SIM VÀO CHẾ ĐỘ NGỦ VÀ XỬ LÝ LỖI
 * ============================================================================ */

bool ThingsBoard_ReportEnteringRest(App_Mode_t mode) {
    if (!g_tb_mqtt_connected) return false;
    const char *payload;
    if (mode == APP_MODE_STOP) {
        payload = "{\"board_state\":\"entering_stop\"}";
    } else if (mode == APP_MODE_SLEEP) {
        payload = "{\"board_state\":\"entering_sleep\"}";
    } else {
        return false;
    }
    return ThingsBoard_PublishTopic(APP_TB_TOPIC_TELEMETRY, payload, (uint16_t)strlen(payload), false);
}

bool ThingsBoard_PutSimToSleep(void) {
    if (g_tb_sim == NULL) return false;
    if (g_tb_sim->power_mode == A7670C_MODE_POWER_OFF && !ThingsBoard_WakeSim()) return false;
    ThingsBoard_Disconnect();
    return A7670C_EnterDtrSleep(g_tb_sim) == A7670C_OK;
}

bool ThingsBoard_PowerOffSim(void) {
    if (g_tb_sim == NULL) return false;
    ThingsBoard_Disconnect();
    return A7670C_HardPowerOff(g_tb_sim) == A7670C_OK;
}

void ThingsBoard_HandleFailureCount(bool cycle_success) {
    bool need_reset = false;

    App_Data_Lock();
    SensorData_t *data = App_Data_Get();
    if (cycle_success) {
        data->sim_fail_consecutive = 0;
    } else {
        data->sim_fail_consecutive++;
        if (data->sim_fail_consecutive >= APP_SIM_MAX_FAIL_CYCLES && g_tb_sim != NULL) {
            data->sim_fail_consecutive = 0;
            need_reset = true;
        }
    }
    App_Data_Unlock();

    if (need_reset && g_tb_sim->power_mode != A7670C_MODE_POWER_OFF) {
        A7670C_HardwareReset(g_tb_sim);
        g_tb_mqtt_connected = false;
        g_tb_subscribed = false;
    }
}

/* ============================================================================
 * ĐIỀU KHIỂN TỪ XA (SHARED ATTRIBUTES PUSH / RPC)
 * ============================================================================ */

#define TB_CFG_BLOB_MAGIC 0x43464732UL /* CFG2 appends stop_time_sec and samples_per_wake */

typedef struct {
    uint32_t            magic;
    App_RuntimeConfig_t cfg;
    uint32_t            crc32;
} TbConfigBlob_t;

static bool TbIsConfigValid(const App_RuntimeConfig_t *cfg) {
    if (cfg == NULL) return false;
    if (cfg->samples_per_wake < 1U || cfg->samples_per_wake > APP_MAX_SAMPLES_PER_WAKE) return false;
    if (cfg->stop_time_sec < 10U || cfg->stop_time_sec > 86400U) return false;
    if (cfg->system_mode > APP_MODE_STOP) return false;
    if (cfg->wake_time_sec < 10U || cfg->wake_time_sec > 86400U) return false;
    if (cfg->sleep_time_sec < 10U || cfg->sleep_time_sec > 86400U) return false;
    if (cfg->continuous_delay_sec < 1U || cfg->continuous_delay_sec > 3600U) return false;
    if (cfg->gps_wait_ms > APP_GPS_TIMEOUT_MS) return false;
    if (cfg->moisture_min < 0.0f || cfg->moisture_min > 100.0f) return false;
    if (cfg->ph_min < 0.0f || cfg->ph_max > 14.0f || cfg->ph_min >= cfg->ph_max) return false;
    if (cfg->battery_min < 0.0f || cfg->battery_min > 100.0f) return false;
    return true;
}

static uint32_t TbComputeBlobCrc32(const TbConfigBlob_t *blob) {
    return OtaFlashCrc((const void *)blob, (uint32_t)offsetof(TbConfigBlob_t, crc32));
}

static bool TbSaveConfigToSd(const App_RuntimeConfig_t *cfg) {
    if (!TbIsConfigValid(cfg)) return false;
    TbConfigBlob_t blob;
    memset(&blob, 0, sizeof(blob));
    blob.magic = TB_CFG_BLOB_MAGIC;
    blob.cfg   = *cfg;
    blob.crc32 = TbComputeBlobCrc32(&blob);
    return App_Data_SD_WriteFileAtomic(APP_SD_CFG_FILENAME, APP_SD_CFG_TMP_FILENAME,
                                       &blob, (uint32_t)sizeof(blob));
}

static bool TbApplySchedule(App_RuntimeConfig_t *cfg, uint8_t mode, uint32_t interval_sec) {
    bool changed = (cfg->system_mode != mode || cfg->continuous_delay_sec != interval_sec);
    cfg->system_mode = mode;
    cfg->continuous_delay_sec = interval_sec;
    g_system_mode = mode;
    return changed;
}

/* CFG1 stored the first 36 bytes of the configuration. Its only periodic mode
 * powered off the modem and used STOP. Validate the old image before migration. */
typedef struct {
    uint32_t magic;
    uint8_t config[36];
    uint32_t crc32;
} TbLegacyBlob_t;
_Static_assert(offsetof(App_RuntimeConfig_t, stop_time_sec) == 36, "CFG1 layout changed");

static bool TbTryLoadConfigFile(const char *path, App_RuntimeConfig_t *cfg, bool *needs_save) {
    TbConfigBlob_t blob;
    if (App_Data_SD_ReadFile(path, &blob, (uint32_t)sizeof(blob))) {
        if (blob.magic != TB_CFG_BLOB_MAGIC ||
            blob.crc32 != TbComputeBlobCrc32(&blob) ||
            !TbIsConfigValid(&blob.cfg)) {
            return false;
        }
        *cfg = blob.cfg;
        (void)TbApplySchedule(cfg, cfg->system_mode, cfg->continuous_delay_sec);
        return true;
    }

    TbLegacyBlob_t old;
    if (!App_Data_SD_ReadFile(path, &old, sizeof(old)) ||
        old.magic != 0x43464731UL || old.config[0] > 1U ||
        old.crc32 != OtaFlashCrc((const void *)&old, (uint32_t)offsetof(TbLegacyBlob_t, crc32))) {
        return false;
    }
    App_RuntimeConfig_t migrated = *cfg;
    memcpy(&migrated, old.config, sizeof(old.config));
    if (migrated.system_mode == 1U) migrated.system_mode = APP_MODE_STOP;
    migrated.stop_time_sec = migrated.sleep_time_sec;
    migrated.samples_per_wake = APP_DEFAULT_SAMPLES_PER_WAKE;
    if (!TbIsConfigValid(&migrated)) {
        return false;
    }
    *cfg = migrated;
    g_system_mode = migrated.system_mode;
    *needs_save = true;
    return true;
}

void ThingsBoard_LoadSavedConfig(App_RuntimeConfig_t *cfg) {
    if (cfg == NULL) return;
    if (TbTryLoadConfigFile(APP_SD_CFG_FILENAME, cfg, &g_tb_cfg_save_pending)) {
        return;
    }
    /* Recover from temp file if power dropped between unlink and rename. */
    if (TbTryLoadConfigFile(APP_SD_CFG_TMP_FILENAME, cfg, &g_tb_cfg_save_pending)) {
        g_tb_cfg_save_pending = true;
    }
}

static const char *TbModeName(uint8_t mode) {
    if (mode == APP_MODE_STOP) return "stop";
    return mode == APP_MODE_SLEEP ? "sleep" : "continuous";
}

static bool TbParseModeName(const char *name, uint8_t *out_mode) {
    if (name == NULL || out_mode == NULL) return false;
    for (uint8_t m = APP_MODE_CONTINUOUS; m <= APP_MODE_STOP; ++m) {
        if (strcmp(name, TbModeName(m)) == 0) {
            *out_mode = m;
            return true;
        }
    }
    return false;
}

static void TbApplyUint(const char *json, const char *key, uint32_t min, uint32_t max,
                        uint32_t *field, bool *changed) {
    uint32_t value;
    if (TbJsonGetUint32(json, key, &value) && value >= min && value <= max && value != *field) {
        *field = value;
        *changed = true;
    }
}

static void TbApplyConfigJson(const char *json, App_RuntimeConfig_t *cfg, bool *cfg_changed) {
    char str_val[24] = {0};
    uint32_t val = 0U;
    float fval = 0.0f;
    uint8_t mode = cfg->system_mode;
    uint32_t interval_sec = cfg->continuous_delay_sec;

    if (TbJsonGetString(json, "power_mode", str_val, sizeof(str_val))) {
        (void)TbParseModeName(str_val, &mode);
    } else if (TbJsonGetUint32(json, "system_mode", &val) && val <= APP_MODE_STOP) {
        mode = (uint8_t)val;
    }

    TbApplyUint(json, "wake_time_sec", 10U, 86400U, &cfg->wake_time_sec, cfg_changed);
    if (mode == APP_MODE_SLEEP && TbJsonFindValue(json, "sleep_time_sec") == NULL &&
        TbJsonGetUint32(json, "cycle_min", &val) && val >= 1U && val <= 1440U &&
        cfg->sleep_time_sec != val * 60U) {
        cfg->sleep_time_sec = val * 60U;
        *cfg_changed = true;
    }
    TbApplyUint(json, "sleep_time_sec", 10U, 86400U, &cfg->sleep_time_sec, cfg_changed);
    TbApplyUint(json, "stop_time_sec", 10U, 86400U, &cfg->stop_time_sec, cfg_changed);
    TbApplyUint(json, "samples_per_wake", 1U, APP_MAX_SAMPLES_PER_WAKE, &cfg->samples_per_wake, cfg_changed);

    /* 4. Chu ky gui che do lien tuc / khi dang thuc (giay: 5..3600; hoac fallback cont_delay_s) */
    if (TbJsonGetUint32(json, "send_interval_sec", &val) && val >= 5U && val <= 3600U) {
        interval_sec = val;
    } else if (TbJsonGetUint32(json, "cont_delay_s", &val) && val >= 1U && val <= 3600U) {
        interval_sec = val;
    }
    if (TbApplySchedule(cfg, mode, interval_sec)) {
        *cfg_changed = true;
    }

    if (TbJsonGetUint32(json, "gps_wait_ms", &val) && val <= APP_GPS_TIMEOUT_MS) {
        if (cfg->gps_wait_ms != val) {
            cfg->gps_wait_ms = val;
            *cfg_changed = true;
        }
    }

    /* 5. Cac nguong canh bao tu Dashboard */
    if (TbJsonGetFloat(json, "moisture_min", &fval) && fval >= 0.0f && fval <= 100.0f) {
        float diff = fval - cfg->moisture_min;
        if (diff < -0.01f || diff > 0.01f) {
            cfg->moisture_min = fval;
            *cfg_changed = true;
        }
    }
    float next_ph_min = cfg->ph_min;
    float next_ph_max = cfg->ph_max;
    if (TbJsonGetFloat(json, "ph_min", &fval) && fval >= 0.0f && fval <= 14.0f) {
        next_ph_min = fval;
    }
    if (TbJsonGetFloat(json, "ph_max", &fval) && fval >= 0.0f && fval <= 14.0f) {
        next_ph_max = fval;
    }
    if (next_ph_min < next_ph_max) {
        float diff_min = next_ph_min - cfg->ph_min;
        if (diff_min < -0.01f || diff_min > 0.01f) {
            cfg->ph_min = next_ph_min;
            *cfg_changed = true;
        }
        float diff_max = next_ph_max - cfg->ph_max;
        if (diff_max < -0.01f || diff_max > 0.01f) {
            cfg->ph_max = next_ph_max;
            *cfg_changed = true;
        }
    }
    if (TbJsonGetFloat(json, "battery_min", &fval) && fval >= 0.0f && fval <= 100.0f) {
        float diff = fval - cfg->battery_min;
        if (diff < -0.01f || diff > 0.01f) {
            cfg->battery_min = fval;
            *cfg_changed = true;
        }
    }
}

static void TbHandleRemoteMessage(const char *topic, uint8_t *payload, uint16_t payload_len,
                                  App_RuntimeConfig_t *cfg, bool *cfg_changed, bool *reboot_req) {
    /* The receive buffer reserves one byte beyond the modem's payload capacity. */
    payload[payload_len] = 0U;
    const char *json = (const char *)payload;

    const char *rpc_wildcard = strchr(APP_TB_TOPIC_RPC_REQ_SUB, '+');
    size_t rpc_prefix_len = rpc_wildcard ? (size_t)(rpc_wildcard - APP_TB_TOPIC_RPC_REQ_SUB) : 0U;
    if (rpc_prefix_len && strncmp(topic, APP_TB_TOPIC_RPC_REQ_SUB, rpc_prefix_len) == 0) {
        const char *req_id = topic + rpc_prefix_len;
        char method[24] = {0};
        (void)TbJsonGetString(json, "method", method, sizeof(method));

        /* "response" is one character longer than "request" in a 64-byte RX topic. */
        char resp_topic[65];
        int topic_len = snprintf(resp_topic, sizeof(resp_topic), "%s%s", APP_TB_TOPIC_RPC_RESP_PREFIX, req_id);
        if (topic_len < 0 || (size_t)topic_len >= sizeof(resp_topic)) return;

        if (strcmp(method, "setMode") == 0) {
            uint32_t p = 0U;
            char p_str[24] = {0};
            uint8_t next_mode = 0U;
            if (TbJsonGetUint32(json, "params", &p)) {
                if (p <= APP_MODE_STOP && TbApplySchedule(cfg, (uint8_t)p, cfg->continuous_delay_sec)) {
                    *cfg_changed = true;
                }
            } else if (TbJsonGetString(json, "params", p_str, sizeof(p_str))) {
                if (TbParseModeName(p_str, &next_mode) &&
                    TbApplySchedule(cfg, next_mode, cfg->continuous_delay_sec)) {
                    *cfg_changed = true;
                }
            } else {
                TbApplyConfigJson(json, cfg, cfg_changed);
            }
            char rsp[48];
            const char *mode_str = TbModeName(cfg->system_mode);
            int n = snprintf(rsp, sizeof(rsp), "{\"power_mode\":\"%s\"}", mode_str);
            (void)ThingsBoard_PublishTopic(resp_topic, rsp, (uint16_t)n, false);
        } else if (strcmp(method, "setConfig") == 0) {
            TbApplyConfigJson(json, cfg, cfg_changed);
            char rsp[160];
            const char *mode_str = TbModeName(cfg->system_mode);
            int n = snprintf(rsp, sizeof(rsp),
                             "{\"power_mode\":\"%s\",\"wake_time_sec\":%lu,\"sleep_time_sec\":%lu,\"stop_time_sec\":%lu,\"samples_per_wake\":%lu,\"send_interval_sec\":%lu}",
                             mode_str,
                             (unsigned long)cfg->wake_time_sec,
                             (unsigned long)cfg->sleep_time_sec,
                             (unsigned long)cfg->stop_time_sec, (unsigned long)cfg->samples_per_wake,
                             (unsigned long)cfg->continuous_delay_sec);
            if (n > 0 && n < (int)sizeof(rsp)) {
                (void)ThingsBoard_PublishTopic(resp_topic, rsp, (uint16_t)n, false);
            }
        } else if (strcmp(method, "reboot") == 0) {
            (void)ThingsBoard_PublishTopic(resp_topic, "{\"ok\":true}", 11U, false);
            *reboot_req = true;
        }
    } else if (strncmp(topic, APP_TB_TOPIC_ATTRIBUTES, strlen(APP_TB_TOPIC_ATTRIBUTES)) == 0) {
        TbApplyConfigJson(json, cfg, cfg_changed);
    }
}

static void TbFlushConfigState(App_RuntimeConfig_t *cfg, bool cfg_changed, bool reboot_req);

void ThingsBoard_SyncRemoteConfig(App_RuntimeConfig_t *cfg, bool force_attr_poll) {
    if (cfg == NULL || g_tb_sim == NULL) return;
    g_tb_active_cfg = cfg;
    if (!ThingsBoard_Connect()) return;

    if (force_attr_poll || !g_tb_subscribed) g_tb_shared_request_pending = true;
    if (!g_tb_subscribed) {
        g_tb_subscribed =
            (A7670C_MqttSubscribe(g_tb_sim, APP_TB_TOPIC_ATTRIBUTES, 1U, 4000U) == A7670C_OK) &&
            (A7670C_MqttSubscribe(g_tb_sim, APP_TB_TOPIC_ATTR_RESP_SUB, 1U, 4000U) == A7670C_OK) &&
            (A7670C_MqttSubscribe(g_tb_sim, APP_TB_TOPIC_RPC_REQ_SUB, 1U, 4000U) == A7670C_OK);
        if (!g_tb_subscribed) {
            return;
        }
    }

    static char     rx_topic[64];
    static uint8_t  rx_payload[512U + 1U];
    uint16_t rx_topic_len   = 0U;
    uint16_t rx_payload_len = 0U;
    bool cfg_changed = false;
    bool reboot_req  = false;

    /* 1. Doc cac ban tin Shared Attributes / RPC dang cho san (neu giu ket noi o che do lien tuc) */
    for (unsigned handled = 0; handled < 4U && !reboot_req; ++handled) {
        if (A7670C_MqttPollRx(g_tb_sim, rx_topic, sizeof(rx_topic), &rx_topic_len,
                              rx_payload, sizeof(rx_payload) - 1U, &rx_payload_len, 40U, false) != A7670C_OK) break;
        TbHandleRemoteMessage(rx_topic, rx_payload, rx_payload_len, cfg, &cfg_changed, &reboot_req);
    }

    /* 2. Chu dong hoi Shared Attributes tu server (quan trong khi thiet bi vua thuc day tu Sleep Mode) */
    if (g_tb_shared_request_pending && !reboot_req) {
        static const char attr_req[] =
            "{\"sharedKeys\":\"power_mode,wake_time_sec,sleep_time_sec,stop_time_sec,samples_per_wake,send_interval_sec,moisture_min,ph_min,ph_max,battery_min,gps_wait_ms\"}";
        if (ThingsBoard_PublishTopic(APP_TB_TOPIC_ATTR_REQ_2, attr_req, (uint16_t)(sizeof(attr_req) - 1U), false)) {
            bool scan_last = true;
            uint32_t wait_start = HAL_GetTick();
            while ((uint32_t)(HAL_GetTick() - wait_start) < 2500U) {
                App_Iwdg_Refresh();
                uint32_t elapsed = (uint32_t)(HAL_GetTick() - wait_start);
                uint32_t rem_ms  = (elapsed < 2500U) ? (2500U - elapsed) : 0U;
                if (rem_ms == 0U) {
                    break;
                }
                A7670C_Status_t pst = A7670C_MqttPollRx(g_tb_sim, rx_topic, sizeof(rx_topic), &rx_topic_len,
                                                        rx_payload, sizeof(rx_payload) - 1U, &rx_payload_len,
                                                        rem_ms, scan_last);
                scan_last = false;
                if (pst == A7670C_ERR_TIMEOUT) {
                    continue;
                }
                if (pst != A7670C_OK) {
                    break;
                }
                TbHandleRemoteMessage(rx_topic, rx_payload, rx_payload_len, cfg, &cfg_changed, &reboot_req);
                const char *response_id = strchr(APP_TB_TOPIC_ATTR_RESP_SUB, '+');
                size_t response_prefix_len = response_id ? (size_t)(response_id - APP_TB_TOPIC_ATTR_RESP_SUB) : 0U;
                if (response_prefix_len &&
                    strncmp(rx_topic, APP_TB_TOPIC_ATTR_RESP_SUB, response_prefix_len) == 0 &&
                    strcmp(rx_topic + response_prefix_len, "2") == 0) {
                    g_tb_shared_request_pending = false;
                    break;
                }
            }
        }
    }

    TbFlushConfigState(cfg, cfg_changed, reboot_req);
}

static void TbFlushConfigState(App_RuntimeConfig_t *cfg, bool cfg_changed, bool reboot_req) {
    if (cfg_changed) {
        g_tb_cfg_save_pending = true;
        g_tb_cfg_boot_synced = false;
    }
    if (g_tb_cfg_save_pending && TbSaveConfigToSd(cfg)) {
        g_tb_cfg_save_pending = false;
    }

    if (!g_tb_cfg_boot_synced) {
        char attr_pub[256];
        const char *mode_str = TbModeName(cfg->system_mode);
        int n = snprintf(attr_pub, sizeof(attr_pub),
                         "{\"power_mode\":\"%s\",\"wake_time_sec\":%lu,\"sleep_time_sec\":%lu,"
                         "\"stop_time_sec\":%lu,\"samples_per_wake\":%lu,\"gps_wait_ms\":%lu,\"send_interval_sec\":%lu,\"moisture_min\":%.1f,\"ph_min\":%.1f,"
                         "\"ph_max\":%.1f,\"battery_min\":%.1f}",
                         mode_str,
                         (unsigned long)cfg->wake_time_sec,
                         (unsigned long)cfg->sleep_time_sec,
                         (unsigned long)cfg->stop_time_sec, (unsigned long)cfg->samples_per_wake,
                         (unsigned long)cfg->gps_wait_ms, (unsigned long)cfg->continuous_delay_sec,
                         cfg->moisture_min,
                         cfg->ph_min,
                         cfg->ph_max,
                         cfg->battery_min);
        if (n > 0 && n < (int)sizeof(attr_pub) &&
            ThingsBoard_PublishTopic(APP_TB_TOPIC_ATTRIBUTES, attr_pub, (uint16_t)n, false)) {
            g_tb_cfg_boot_synced = true;
        }
    }

    if (reboot_req) {
        ThingsBoard_PowerOffSim();
        App_Data_SD_Unmount();
        NVIC_SystemReset();
    }
}

void ThingsBoard_HandleIncoming(const char *topic, uint8_t *payload, uint16_t payload_len) {
    if (topic == NULL || payload == NULL || g_tb_active_cfg == NULL) return;
    bool cfg_changed = false;
    bool reboot_req  = false;
    TbHandleRemoteMessage(topic, payload, payload_len, g_tb_active_cfg, &cfg_changed, &reboot_req);
    TbFlushConfigState(g_tb_active_cfg, cfg_changed, reboot_req);
}
