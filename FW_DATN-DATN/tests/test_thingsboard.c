#include "test_common.h"
#include "../DoAn/Core/Libraries/ThingsBoard/ThingsBoard.c"

extern void     mock_sd_reset(void);
extern void     mock_sd_put(const char *filename, const void *buf, uint32_t len);
extern char     stub_last_pub_topic[64];
extern char     stub_last_pub_payload[1024];
extern uint32_t stub_pub_count;
extern uint32_t stub_nvic_reset_count;

void run_thingsboard_tests(void) {
    /* 1. CSV Store-and-Forward row parsing (20-col v1.1.2+ schema & legacy 19-col) */
    char row20[] = "1765363200,10/12/2026 10:40:00,10.762622,106.660172,1,85.5,4.02,42.3,10.77,"
                   "55.2,28.4,1.25,6.8,12,24,36,400,600,0x0266,0\r\n";
    SensorData_t sample = {0};
    TEST_ASSERT(TbParseSavedSample(row20, &sample));
    TEST_ASSERT(sample.timestamp_unix == 1765363200UL);
    TEST_ASSERT(sample.gps_valid && sample.soil_valid && sample.water_valid && sample.bat_valid);
    TEST_ASSERT(sample.alert_flags == 0x0266U);
    TEST_ASSERT_NEAR(sample.latitude, 10.762622f, 0.0001f);
    TEST_ASSERT_NEAR(sample.soil_moisture, 55.2f, 0.01f);

    char row_sent[] = "1765363200,10/12/2026 10:40:00,10.762622,106.660172,1,85.5,4.02,42.3,10.77,"
                      "55.2,28.4,1.25,6.8,12,24,36,400,600,0x0266,1\r\n";
    TEST_ASSERT(!TbParseSavedSample(row_sent, &sample));

    char row_bad[] = "bad,row,0\n";
    TEST_ASSERT(!TbParseSavedSample(row_bad, &sample));

    /* 2. RPC setMode with string params ("sleep", "stop") and integer params (0), setConfig, reboot */
    A7670C_Handle_t sim = {.power_mode = A7670C_MODE_ACTIVE};
    App_RuntimeConfig_t cfg = {
        .system_mode = APP_MODE_CONTINUOUS,
        .wake_time_sec = 10U,
        .sleep_time_sec = 1800U,
        .stop_time_sec = 1800U,
        .samples_per_wake = 1U,
        .continuous_delay_sec = 5U,
        .gps_wait_ms = APP_GPS_TIMEOUT_MS,
        .moisture_min = 0.0f,
        .ph_min = 0.0f,
        .ph_max = 14.0f,
        .battery_min = 0.0f
    };
    ThingsBoard_Init(&sim);
    ThingsBoard_BindConfig(&cfg);
    g_tb_mqtt_connected = true;

    /* A full live sample fits in one publish even at 0% battery. */
    SensorData_t live = {
        .timestamp_unix = 1765363200UL, .wake_reason = "rest_setup_failed",
        .system_mode = APP_MODE_STOP, .wake_count = UINT32_MAX, .sample_in_wake = 100U,
        .soil_valid = true, .soil_n = 65535, .soil_p = 65535, .soil_k = 65535,
        .soil_salinity = 65535, .soil_tds = 65535, .water_valid = true,
        .gps_valid = true, .latitude = -89.99f, .longitude = -179.99f,
        .sd_card_ok = true, .sim_csq = 31, .bat_valid = true, .bat_voltage = 3.0f
    };
    cfg.battery_min = 25.0f;
    live.alert_flags = ThingsBoard_GetAlertFlags(&live);
    TEST_ASSERT(ThingsBoard_PublishOnce(&live, false));
    TEST_ASSERT(strstr(stub_last_pub_payload, "\"battery_percent\":0.0") != NULL);
    TEST_ASSERT(strstr(stub_last_pub_payload, "\"alert_battery_low\":true") != NULL);
    TEST_ASSERT(strstr(stub_last_pub_payload, "\"sd_card_ok\":true") != NULL);
    TEST_ASSERT(strstr(stub_last_pub_payload, "\"sim_csq\":31") != NULL);
    TEST_ASSERT(strstr(stub_last_pub_payload, "\"system_mode\":2") != NULL);
    live.bat_valid = false;
    live.sd_card_ok = false;
    TEST_ASSERT(ThingsBoard_PublishOnce(&live, false));
    TEST_ASSERT(strstr(stub_last_pub_payload, "\"sd_card_ok\":false") != NULL);
    TEST_ASSERT(strstr(stub_last_pub_payload, "\"battery_percent\"") == NULL);
    TEST_ASSERT(ThingsBoard_PublishOnce(&sample, true));
    TEST_ASSERT(strstr(stub_last_pub_payload, "\"sd_card_ok\"") == NULL);

    uint8_t msg_sleep[] = "{\"method\":\"setMode\",\"params\":\"sleep\"}";
    bool cfg_changed = false, reboot_req = false;
    TbHandleRemoteMessage(APP_TB_TOPIC_ROOT "/rpc/request/42", msg_sleep, (uint16_t)strlen((char *)msg_sleep),
                          &cfg, &cfg_changed, &reboot_req);
    TEST_ASSERT(cfg_changed && cfg.system_mode == APP_MODE_SLEEP && g_system_mode == APP_MODE_SLEEP && !reboot_req);
    TEST_ASSERT(strcmp(stub_last_pub_topic, APP_TB_TOPIC_RPC_RESP_PREFIX "42") == 0);
    TEST_ASSERT(strcmp(stub_last_pub_payload, "{\"power_mode\":\"sleep\"}") == 0);

    uint8_t msg_stop[] = "{\"method\":\"setMode\",\"params\":\"stop\"}";
    cfg_changed = false;
    TbHandleRemoteMessage(APP_TB_TOPIC_ROOT "/rpc/request/43", msg_stop, (uint16_t)strlen((char *)msg_stop),
                          &cfg, &cfg_changed, &reboot_req);
    TEST_ASSERT(cfg_changed && cfg.system_mode == APP_MODE_STOP && g_system_mode == APP_MODE_STOP);
    TEST_ASSERT(strcmp(stub_last_pub_payload, "{\"power_mode\":\"stop\"}") == 0);

    uint8_t msg_cont[] = "{\"method\":\"setMode\",\"params\":0}";
    cfg_changed = false;
    TbHandleRemoteMessage(APP_TB_TOPIC_ROOT "/rpc/request/44", msg_cont, (uint16_t)strlen((char *)msg_cont),
                          &cfg, &cfg_changed, &reboot_req);
    TEST_ASSERT(cfg_changed && cfg.system_mode == APP_MODE_CONTINUOUS && g_system_mode == APP_MODE_CONTINUOUS);
    TEST_ASSERT(strcmp(stub_last_pub_payload, "{\"power_mode\":\"continuous\"}") == 0);

    /* Reject invalid pH range (ph_min >= ph_max) while accepting valid config fields */
    uint8_t msg_cfg[] = "{\"wake_time_sec\":45,\"samples_per_wake\":3,\"stop_time_sec\":900,\"ph_min\":8.0,\"ph_max\":6.0}";
    cfg_changed = false;
    TbHandleRemoteMessage(APP_TB_TOPIC_ATTRIBUTES, msg_cfg, (uint16_t)strlen((char *)msg_cfg),
                          &cfg, &cfg_changed, &reboot_req);
    TEST_ASSERT(cfg_changed && cfg.wake_time_sec == 45U && cfg.samples_per_wake == 3U && cfg.stop_time_sec == 900U);
    TEST_ASSERT_NEAR(cfg.ph_min, 0.0f, 0.001f);
    TEST_ASSERT_NEAR(cfg.ph_max, 14.0f, 0.001f);

    /* Reboot RPC triggers response + NVIC_SystemReset via ThingsBoard_HandleIncoming */
    stub_nvic_reset_count = 0U;
    uint8_t msg_reboot[] = "{\"method\":\"reboot\",\"params\":{}}";
    ThingsBoard_HandleIncoming(APP_TB_TOPIC_ROOT "/rpc/request/99", msg_reboot, (uint16_t)strlen((char *)msg_reboot));
    TEST_ASSERT(stub_nvic_reset_count == 1U);

    /* 3. Atomic config SD fallback to .TMP when primary CONFIG file is absent/corrupted */
    mock_sd_reset();
    TbConfigBlob_t tmp_blob = {0};
    tmp_blob.magic = TB_CFG_BLOB_MAGIC;
    tmp_blob.cfg = cfg;
    tmp_blob.cfg.sleep_time_sec = 600U;
    tmp_blob.cfg.system_mode = APP_MODE_SLEEP;
    tmp_blob.crc32 = TbComputeBlobCrc32(&tmp_blob);
    mock_sd_put(APP_SD_CFG_TMP_FILENAME, &tmp_blob, sizeof(tmp_blob));

    App_RuntimeConfig_t loaded = cfg;
    loaded.sleep_time_sec = 1800U;
    loaded.system_mode = APP_MODE_CONTINUOUS;
    ThingsBoard_LoadSavedConfig(&loaded);
    TEST_ASSERT(loaded.sleep_time_sec == 600U && loaded.system_mode == APP_MODE_SLEEP);

    /* 4. Shared BKP->DR4 OTA magic macros match Shared/ota_flash.h */
    TEST_ASSERT(APP_BKP_OTA_MAGIC_NONE == OTA_BKP_FLAG_NONE);
    TEST_ASSERT(APP_BKP_OTA_MAGIC_PENDING == OTA_BKP_FLAG_PENDING);
    TEST_ASSERT(APP_BKP_OTA_MAGIC_UPDATED == OTA_BKP_FLAG_UPDATED);
    TEST_ASSERT(APP_BKP_OTA_MAGIC_FAILED == OTA_BKP_FLAG_FAILED);
}
