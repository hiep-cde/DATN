#include "../../../../Shared/ota_flash.h"
#include "../../../../Shared/tb_json.h"
/**
 * @file    ota_manager.c
 * @brief   Trien khai State Machine OTA qua ThingsBoard MQTT + SIM A7670C + internal Flash.
 */

#include "ota_manager.h"
#include "sha-256.h"
#include "../ThingsBoard/ThingsBoard.h"
#include "../app_data/app_data.h"
#include "../app_power/app_power.h"
#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OTA_ERR_NONE            0U
#define OTA_ERR_MQTT_SUB        1U
#define OTA_ERR_ATTR_REQ        2U
#define OTA_ERR_ATTR_TIMEOUT    3U
#define OTA_ERR_BAD_SIZE        4U
#define OTA_ERR_BAD_ALGO        5U
#define OTA_ERR_BAD_CHECKSUM    6U
#define OTA_ERR_BENCH_SUPPLY    7U
#define OTA_ERR_CHUNK_TIMEOUT   9U
#define OTA_ERR_BAD_VECTOR      10U
#define OTA_ERR_FLASH_WRITE        11U
#define OTA_ERR_FLASH_VERIFY       12U
#define OTA_ERR_CRC_MISMATCH    13U
#define OTA_ERR_BAD_TITLE       14U
#define OTA_ERR_MAX_ATTEMPTS    15U
#define OTA_ERR_SHA_MISMATCH    16U
#define OTA_ERR_BAD_VERSION     17U

#define OTA_ATTR_REQ_TIMEOUT_MS 5000U

volatile OtaManager_t g_ota_debug = {0};

static A7670C_Handle_t *s_sim = NULL;
static OtaManager_t     s_ota;

#if APP_GPS_SIM_BENCH
/* On the externally powered bench ADC1 is free. Check VDDA via VREFINT
 * without treating the floating battery input as a voltage reading. */
static bool OtaBenchSupplyReady(void) {
    extern ADC_HandleTypeDef hadc1;
    static bool configured;
    if (!configured) {
        ADC_ChannelConfTypeDef channel = {0};
        channel.Channel = ADC_CHANNEL_VREFINT;
        channel.Rank = ADC_REGULAR_RANK_1;
        channel.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
        if (HAL_ADCEx_Calibration_Start(&hadc1) != HAL_OK ||
            HAL_ADC_ConfigChannel(&hadc1, &channel) != HAL_OK) return false;
        HAL_Delay(1U);
        configured = true;
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (HAL_ADC_Start(&hadc1) != HAL_OK) return false;
        HAL_StatusTypeDef result = HAL_ADC_PollForConversion(&hadc1, 5U);
        uint32_t adc = HAL_ADC_GetValue(&hadc1);
        if (HAL_ADC_Stop(&hadc1) != HAL_OK || result != HAL_OK || adc == 0U) return false;
        uint32_t supply_mv = 1200UL * 4095UL / adc;
        if (supply_mv < 3000U || supply_mv > 3600U) return false;
    }
    return true;
}
#endif
static char             s_rx_topic[64];
static uint8_t          s_rx_buf[APP_OTA_CHUNK_SIZE + 64U];

static void OtaSyncDebug(void) {
    g_ota_debug = s_ota;
}

static void OtaSetState(OtaState_t next_state, uint8_t err_code) {
    s_ota.state       = next_state;
    s_ota.last_error  = err_code;
    s_ota.defer_sleep = (next_state == OTA_DOWNLOADING ||
                         next_state == OTA_VERIFYING ||
                         next_state == OTA_READY_RESET);
    OtaSyncDebug();
}

static void OtaBkpEnableWrite(void) {
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_RCC_BKP_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
}

static void OtaBkpClearPendingFlags(bool reset_attempts) {
    OtaBkpEnableWrite();
    BKP->DR4 = APP_BKP_OTA_MAGIC_NONE;
    BKP->DR5 = 0U;
    BKP->DR6 = 0U;
    BKP->DR7 = 0U;
    BKP->DR8 = 0U;
    if (reset_attempts) {
        BKP->DR9  = 0U;
        BKP->DR10 = 0U;
    }
}

static void OtaBkpResetAttempts(void) {
    OtaBkpEnableWrite();
    BKP->DR9  = 0U;
    BKP->DR10 = 0U;
}

static uint16_t OtaComputeTargetHash(const char *title, const char *ver, const char *crc_hex) {
    uint32_t h = 2166136261UL;
    const char *parts[3] = {title, ver, crc_hex};
    for (uint8_t p = 0U; p < 3U; p++) {
        const char *s = (parts[p] != NULL) ? parts[p] : "";
        while (*s != '\0') {
            h ^= (uint8_t)(*s++);
            h *= 16777619UL;
        }
        h ^= 0x3AU;
        h *= 16777619UL;
    }
    uint16_t h16 = (uint16_t)((h ^ (h >> 16U)) & 0xFFFFU);
    return (h16 == 0U) ? 1U : h16;
}

static void OtaBkpSyncTarget(uint16_t target_hash) {
    OtaBkpEnableWrite();
    if ((uint16_t)BKP->DR10 != target_hash) {
        BKP->DR10 = target_hash;
        BKP->DR9  = 0U;
    }
}

static void OtaBkpIncrementAttempt(void) {
    OtaBkpEnableWrite();
    uint16_t cnt = (uint16_t)BKP->DR9;
    if (cnt < 0xFFFFU) {
        BKP->DR9 = (uint16_t)(cnt + 1U);
    }
}

static bool OtaStrCaseEq(const char *a, const char *b) {
    if (a == NULL || b == NULL) return false;
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static bool OtaParseHexUint32(const char *hex_str, uint32_t *out) {
    if (hex_str == NULL || out == NULL || hex_str[0] == '\0') return false;
    if (hex_str[0] == '0' && (hex_str[1] == 'x' || hex_str[1] == 'X')) {
        hex_str += 2;
    }
    size_t len = strlen(hex_str);
    if (len == 0U || len > 8U) return false;
    for (size_t i = 0U; i < len; i++) {
        if (!isxdigit((unsigned char)hex_str[i])) return false;
    }
    char *endp = NULL;
    *out = (uint32_t)strtoul(hex_str, &endp, 16);
    return (endp != hex_str && *endp == '\0');
}

static bool OtaDecodeSha256(const char *hex, uint8_t digest[SIZE_OF_SHA_256_HASH]) {
    if (strlen(hex) != 2U * SIZE_OF_SHA_256_HASH) return false;
    for (size_t i = 0; i < SIZE_OF_SHA_256_HASH; ++i) {
        char byte[3] = {hex[2U * i], hex[2U * i + 1U], '\0'};
        if (!isxdigit((unsigned char)byte[0]) || !isxdigit((unsigned char)byte[1])) return false;
        digest[i] = (uint8_t)strtoul(byte, NULL, 16);
    }
    return true;
}

static bool OtaIsVectorValid(const uint8_t *first_8_bytes) {
    if (first_8_bytes == NULL) return false;
    uint32_t msp = 0U;
    uint32_t reset_vec = 0U;
    memcpy(&msp, &first_8_bytes[0], 4U);
    memcpy(&reset_vec, &first_8_bytes[4], 4U);
    return OtaVectorValid(msp, reset_vec, s_ota.fw_size);
}

static bool OtaPublishFwStatus(const char *fw_state, const char *fw_error) {
    if (s_sim == NULL || fw_state == NULL) return false;
    char payload[128];
    int len = snprintf(payload, sizeof(payload),
                       "{\"fw_state\":\"%s\",\"fw_error\":\"%s\"}",
                       fw_state, fw_error != NULL ? fw_error : "");
    if (len <= 0 || len >= (int)sizeof(payload)) return false;
    return (A7670C_MqttPublish(s_sim,
                               APP_TB_TOPIC_TELEMETRY,
                               (const uint8_t *)payload,
                               (uint16_t)len,
                               1U,
                               15000U) == A7670C_OK);
}

static bool OtaFail(uint8_t err_code, const char *err_reason, bool count_attempt) {
    if (count_attempt) {
        OtaBkpIncrementAttempt();
    }
    (void)OtaPublishFwStatus("FAILED", err_reason);
    OtaSetState(OTA_ERROR, err_code);
    s_ota.state = OTA_IDLE;
    OtaSyncDebug();
    return false;
}

static bool OtaParseChunkTopic(const char *topic, uint32_t *out_req_id, uint32_t *out_chunk_idx) {
    const char *wildcard = strchr(APP_TB_TOPIC_FW_RESP_SUB, '+');
    size_t prefix_len = wildcard ? (size_t)(wildcard - APP_TB_TOPIC_FW_RESP_SUB) : 0U;
    if (topic == NULL || !prefix_len ||
        strncmp(topic, APP_TB_TOPIC_FW_RESP_SUB, prefix_len) != 0) {
        return false;
    }
    const char *p = topic + prefix_len;
    char *endp = NULL;
    unsigned long req_id = strtoul(p, &endp, 10);
    if (endp == p || strncmp(endp, "/chunk/", 7) != 0) {
        return false;
    }
    const char *q = endp + 7;
    unsigned long chunk_idx = strtoul(q, &endp, 10);
    if (endp == q || *endp != '\0') {
        return false;
    }
    *out_req_id    = (uint32_t)req_id;
    *out_chunk_idx = (uint32_t)chunk_idx;
    return true;
}

static bool OtaDownloadChunksToFlash(void) {
    OtaSetState(OTA_DOWNLOADING, OTA_ERR_NONE);
    (void)OtaPublishFwStatus("DOWNLOADING", NULL);

    if (A7670C_MqttSubscribe(s_sim, APP_TB_TOPIC_FW_RESP_SUB, 1U, 5000U) != A7670C_OK) {
        return OtaFail(OTA_ERR_MQTT_SUB, "MQTT_SUB", true);
    }

    if (!OtaErasePages(OTA_PENDING_PAGE, FLASH_PAGE_SIZE) ||
        !OtaErasePages(OTA_STAGE_BASE, s_ota.fw_size)) {
        return OtaFail(OTA_ERR_FLASH_WRITE, "FLASH_ERASE", true);
    }

    s_ota.total_chunks   = (s_ota.fw_size + APP_OTA_CHUNK_SIZE - 1U) / APP_OTA_CHUNK_SIZE;
    s_ota.bytes_received = 0U;
    uint32_t ota_start_tick = HAL_GetTick();

    for (uint32_t idx = 0U; idx < s_ota.total_chunks; idx++) {
        if ((uint32_t)(HAL_GetTick() - ota_start_tick) >= APP_OTA_CYCLE_TIMEOUT_MS) {

            return OtaFail(OTA_ERR_CHUNK_TIMEOUT, "CYCLE_TIMEOUT", true);
        }
        App_Iwdg_Refresh();
        s_ota.chunk_index = idx;
        OtaSyncDebug();

        uint32_t rem = s_ota.fw_size - s_ota.bytes_received;
        uint16_t expected_len = (rem > APP_OTA_CHUNK_SIZE) ? (uint16_t)APP_OTA_CHUNK_SIZE : (uint16_t)rem;

        char req_topic[96];
        char size_str[12];
        snprintf(req_topic, sizeof(req_topic), APP_TB_TOPIC_FW_REQ_FMT,
                 (unsigned)APP_OTA_REQ_ID, (unsigned long)idx);
        int size_len = snprintf(size_str, sizeof(size_str), "%u", (unsigned)APP_OTA_CHUNK_SIZE);

        bool got_chunk = false;
        uint16_t rx_payload_len = 0U;

        for (uint8_t retry = 0U; retry < APP_OTA_CHUNK_MAX_RETRIES && !got_chunk; retry++) {
            App_Iwdg_Refresh();
            if (A7670C_MqttPublish(s_sim,
                                   req_topic,
                                   (const uint8_t *)size_str,
                                   (uint16_t)size_len,
                                   1U,
                                   15000U) != A7670C_OK) {
                continue;
            }

            bool scan_last = true;
            uint32_t start_tick = HAL_GetTick();
            while ((uint32_t)(HAL_GetTick() - start_tick) < APP_OTA_CHUNK_TIMEOUT_MS) {
                App_Iwdg_Refresh();
                uint32_t elapsed = (uint32_t)(HAL_GetTick() - start_tick);
                if (elapsed >= APP_OTA_CHUNK_TIMEOUT_MS) {
                    break;
                }
                uint32_t rem_ms = APP_OTA_CHUNK_TIMEOUT_MS - elapsed;

                uint16_t rx_topic_len = 0U;
                rx_payload_len = 0U;
                A7670C_Status_t pst = A7670C_MqttPollRx(s_sim,
                                                        s_rx_topic, sizeof(s_rx_topic), &rx_topic_len,
                                                        s_rx_buf, (uint16_t)sizeof(s_rx_buf), &rx_payload_len,
                                                        rem_ms, scan_last);
                scan_last = false;
                if (pst == A7670C_ERR_TIMEOUT) {
                    continue;
                }
                if (pst != A7670C_OK) {
                    break;
                }

                uint32_t rx_req = 0U;
                uint32_t rx_idx = 0U;
                if (OtaParseChunkTopic(s_rx_topic, &rx_req, &rx_idx) &&
                    rx_req == (uint32_t)APP_OTA_REQ_ID &&
                    rx_idx == idx &&
                    rx_payload_len == expected_len) {
                    got_chunk = true;
                    break;
                }
            }
        }

        if (!got_chunk) {

            return OtaFail(OTA_ERR_CHUNK_TIMEOUT, "CHUNK_TIMEOUT", true);
        }

        if (idx == 0U) {
            if (rx_payload_len < 8U || !OtaIsVectorValid(s_rx_buf)) {

                return OtaFail(OTA_ERR_BAD_VECTOR, "BAD_VECTOR", true);
            }
        }

        if (!OtaWriteFlash(OTA_STAGE_BASE + s_ota.bytes_received, s_rx_buf, rx_payload_len))
            return OtaFail(OTA_ERR_FLASH_WRITE, "FLASH_WRITE", true);

        s_ota.bytes_received += rx_payload_len;
        OtaSyncDebug();
    }

    return true;
}

static bool OtaVerifyFlash(const uint8_t *expected_sha256) {
    OtaSetState(OTA_VERIFYING, OTA_ERR_NONE);
    if (s_ota.bytes_received != s_ota.fw_size)
        return OtaFail(OTA_ERR_FLASH_VERIFY, "FLASH_SIZE", true);
    const uint8_t *image = (const uint8_t *)OTA_STAGE_BASE;
    s_ota.computed_crc32 = OtaFlashCrc(image, s_ota.fw_size);
    struct Sha_256 sha;
    uint8_t digest[SIZE_OF_SHA_256_HASH];
    if (expected_sha256 != NULL) {
        sha_256_init(&sha, digest);
        sha_256_write(&sha, image, s_ota.fw_size);
    }
    OtaSyncDebug();
    /* Gói SHA-256 của ThingsBoard được đối chiếu bằng toàn bộ digest 32 byte. */
    if (expected_sha256 != NULL) {
        sha_256_close(&sha);
        if (memcmp(digest, expected_sha256, sizeof(digest)) != 0) {

            return OtaFail(OTA_ERR_SHA_MISMATCH, "SHA256_MISMATCH", true);
        }
    } else if (s_ota.computed_crc32 != s_ota.expected_crc32 &&
               __REV(s_ota.computed_crc32) != s_ota.expected_crc32) {

        /* Gói ghi rõ CRC32: cả thứ tự byte của Guava và hex số nguyên đều không khớp. */
        return OtaFail(OTA_ERR_CRC_MISMATCH, "CRC_MISMATCH", true);
    }

    return true;
}

/* The label belongs to a verified image, not to the build filename.
 * Keep the previous installed label until the new image actually runs. */
static char s_running_version[sizeof(s_ota.fw_version)] = CURRENT_FW_VERSION;


static bool OtaHasImei(void) {
    const char *imei = s_sim->identity.imei;
    if (strlen(imei) == 15U && strspn(imei, "0123456789") == 15U) return true;
    return A7670C_GetImei(s_sim) == A7670C_OK;
}

static bool OtaValidLabel(const char *label) {
    if (!label[0]) return false;
    for (const unsigned char *p = (const unsigned char *)label; *p; ++p) {
        if (*p < 0x20U || *p == 0x7FU || *p == '"' || *p == '\\') return false;
    }
    return true;
}

static bool OtaSavePendingLabel(void) {
    OtaFlashRecord rec = {.magic = OTA_RECORD_MAGIC, .size = s_ota.fw_size, .crc = s_ota.computed_crc32};
    memcpy(rec.imei, s_sim->identity.imei, sizeof(rec.imei));
    memcpy(rec.version, s_ota.fw_version, sizeof(rec.version));
    rec.record_crc = OtaFlashCrc(&rec, offsetof(OtaFlashRecord, record_crc));
    return OtaCommitRecord(OTA_PENDING_PAGE, &rec);
}

void OtaManager_Init(A7670C_Handle_t *sim_handle) {
    s_sim = sim_handle;

    memset(&s_ota, 0, sizeof(s_ota));
    s_ota.state = OTA_IDLE;
    OtaSyncDebug();
}

bool OtaManager_IsSleepDeferred(void) {
    return s_ota.defer_sleep;
}

bool OtaManager_IsUpdatedBoot(void) {
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_RCC_BKP_CLK_ENABLE();
    return ((uint16_t)BKP->DR4 == APP_BKP_OTA_MAGIC_UPDATED);
}

void OtaManager_ReportBootStatus(void) {
    if (s_sim == NULL || s_ota.boot_report_sent || !ThingsBoard_Connect() || !OtaHasImei()) return;

    bool updated = OtaManager_IsUpdatedBoot();
    bool failed = (uint16_t)BKP->DR4 == APP_BKP_OTA_MAGIC_FAILED;
    const OtaFlashRecord *rec = (const OtaFlashRecord *)OTA_CURRENT_PAGE;
    if (OtaRecordValid(rec) && !strcmp(rec->imei, s_sim->identity.imei) &&
        OtaFlashCrc((const void *)OTA_APP_BASE, rec->size) == rec->crc)
        memcpy(s_running_version, rec->version, sizeof(s_running_version));
    const char *status = updated ? ",\"fw_state\":\"UPDATED\",\"fw_error\":\"\"" :
                         failed ? ",\"fw_state\":\"FAILED\",\"fw_error\":\"BOOT_PRECHECK\"" : "";
    char msg[224];
    int n = snprintf(msg, sizeof(msg),
                     "{\"current_fw_title\":\"%s\",\"current_fw_version\":\"%s\"%s}",
                     s_sim->identity.imei, s_running_version, status);
    if (n <= 0 || n >= (int)sizeof(msg) ||
        A7670C_MqttPublish(s_sim, APP_TB_TOPIC_TELEMETRY, (const uint8_t *)msg,
                           (uint16_t)n, 1U, 15000U) != A7670C_OK) return;
    if (updated || failed) {
        if (failed) OtaBkpIncrementAttempt();
        OtaBkpClearPendingFlags(updated);

    }
    s_ota.boot_report_sent = true;
    OtaSyncDebug();
}

bool OtaManager_ProcessWakeCycle(void) {
    if (s_sim == NULL || !s_ota.boot_report_sent || !ThingsBoard_Connect() || !OtaHasImei()) {
        return false;
    }

    OtaSetState(OTA_CHECK, OTA_ERR_NONE);
    memset(s_ota.fw_title, 0, sizeof(s_ota.fw_title));
    memset(s_ota.fw_version, 0, sizeof(s_ota.fw_version));
    memset(s_ota.fw_checksum_hex, 0, sizeof(s_ota.fw_checksum_hex));
    memset(s_ota.fw_algo, 0, sizeof(s_ota.fw_algo));
    s_ota.fw_size        = 0U;
    s_ota.expected_crc32 = 0U;
    s_ota.computed_crc32 = 0U;
    s_ota.bytes_received = 0U;
    s_ota.chunk_index    = 0U;
    s_ota.total_chunks   = 0U;
    OtaSyncDebug();

    if (!ThingsBoard_IsAttrRespSubscribed() &&
        A7670C_MqttSubscribe(s_sim, APP_TB_TOPIC_ATTR_RESP_SUB, 1U, 4000U) != A7670C_OK) {
        OtaSetState(OTA_IDLE, OTA_ERR_MQTT_SUB);
        return false;
    }

    static const char attr_req[] =
        "{\"sharedKeys\":\"fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm\"}";

    if (A7670C_MqttPublish(s_sim,
                           APP_TB_TOPIC_ATTR_REQ_1,
                           (const uint8_t *)attr_req,
                           (uint16_t)(sizeof(attr_req) - 1U),
                           1U,
                           15000U) != A7670C_OK) {
        OtaSetState(OTA_IDLE, OTA_ERR_ATTR_REQ);
        return false;
    }

    bool got_attr_resp = false;
    bool invalid_version = false;
    bool scan_last     = true;
    uint32_t wait_start = HAL_GetTick();
    while ((uint32_t)(HAL_GetTick() - wait_start) < OTA_ATTR_REQ_TIMEOUT_MS) {
        App_Iwdg_Refresh();
        uint16_t rx_topic_len   = 0U;
        uint16_t rx_payload_len = 0U;
        A7670C_Status_t pst = A7670C_MqttPollRx(s_sim,
                                                s_rx_topic, sizeof(s_rx_topic), &rx_topic_len,
                                                s_rx_buf, (uint16_t)(sizeof(s_rx_buf) - 1U), &rx_payload_len,
                                                2000U, scan_last);
        scan_last = false;
        if (pst == A7670C_ERR_TIMEOUT) {
            continue;
        }
        if (pst != A7670C_OK) {
            break;
        }

        const char *response_id = strchr(APP_TB_TOPIC_ATTR_RESP_SUB, '+');
        size_t response_prefix_len = response_id ? (size_t)(response_id - APP_TB_TOPIC_ATTR_RESP_SUB) : 0U;
        if (response_prefix_len &&
            strncmp(s_rx_topic, APP_TB_TOPIC_ATTR_RESP_SUB, response_prefix_len) == 0 &&
            strcmp(s_rx_topic + response_prefix_len, "1") == 0) {
            s_rx_buf[rx_payload_len] = '\0';
            const char *json = (const char *)s_rx_buf;
            (void)TbJsonGetString(json, "fw_title", s_ota.fw_title, sizeof(s_ota.fw_title));
            const char *version = TbJsonFindValue(json, "fw_version");
            if (version != NULL && strncmp(version, "null", 4U) != 0) {
                invalid_version = !TbJsonGetString(json, "fw_version", s_ota.fw_version, sizeof(s_ota.fw_version)) ||
                                  !OtaValidLabel(s_ota.fw_version);
            }
            (void)TbJsonGetUint32(json, "fw_size", &s_ota.fw_size);
            (void)TbJsonGetString(json, "fw_checksum", s_ota.fw_checksum_hex, sizeof(s_ota.fw_checksum_hex));
            (void)TbJsonGetString(json, "fw_checksum_algorithm", s_ota.fw_algo, sizeof(s_ota.fw_algo));
            got_attr_resp = true;
            break;
        } else if (strncmp(s_rx_topic, APP_TB_TOPIC_RPC_REQ_SUB,
                           (size_t)(strchr(APP_TB_TOPIC_RPC_REQ_SUB, '+') - APP_TB_TOPIC_RPC_REQ_SUB)) == 0 ||
                   strncmp(s_rx_topic, APP_TB_TOPIC_ATTRIBUTES, strlen(APP_TB_TOPIC_ATTRIBUTES)) == 0) {
            ThingsBoard_HandleIncoming(s_rx_topic, s_rx_buf, rx_payload_len);
        }
    }

    if (!got_attr_resp) {
        OtaSetState(OTA_IDLE, OTA_ERR_ATTR_TIMEOUT);
        return false;
    }

    if (invalid_version) return OtaFail(OTA_ERR_BAD_VERSION, "BAD_VERSION", false);
    /* Không có gói được gán. Không so sánh nhãn theo thứ tự số/semver. */
    if (s_ota.fw_version[0] == '\0') {
        OtaBkpResetAttempts();
        OtaSetState(OTA_IDLE, OTA_ERR_NONE);
        return true;
    }

    /* Dong bo goi OTA dang theo doi trong BKP->DR9/DR10 va gioi han so lan thu lai */
    uint16_t target_hash = OtaComputeTargetHash(s_ota.fw_title, s_ota.fw_version, s_ota.fw_checksum_hex);
    OtaBkpSyncTarget(target_hash);
    if (strcmp(s_ota.fw_title, s_sim->identity.imei) == 0 && strcmp(s_ota.fw_version, s_running_version) == 0) {
        OtaBkpResetAttempts();
        OtaSetState(OTA_IDLE, OTA_ERR_NONE);
        return true;
    }

    if ((uint16_t)BKP->DR9 >= APP_OTA_MAX_ATTEMPTS) {
        OtaSetState(OTA_ERROR, OTA_ERR_MAX_ATTEMPTS);
        s_ota.state = OTA_IDLE;
        OtaSyncDebug();
        return false;
    }

    /* Title phải là IMEI của chính modem mà bo đã báo trên ThingsBoard. */
    if (strcmp(s_ota.fw_title, s_sim->identity.imei) != 0) {
        return OtaFail(OTA_ERR_BAD_TITLE, "BAD_TITLE", true);
    }

    /* Kiem tra dung luong nam trong gioi han 110 KiB Application */
    if (s_ota.fw_size < 16U || s_ota.fw_size > APP_FLASH_APP_MAX_SIZE) {
        return OtaFail(OTA_ERR_BAD_SIZE, "BAD_SIZE", true);
    }

    uint8_t sha_digest[SIZE_OF_SHA_256_HASH];
    const uint8_t *expected_sha256 = NULL;
    if (OtaStrCaseEq(s_ota.fw_algo, "SHA256") || OtaStrCaseEq(s_ota.fw_algo, "SHA-256")) {
        if (!OtaDecodeSha256(s_ota.fw_checksum_hex, sha_digest)) {
            return OtaFail(OTA_ERR_BAD_CHECKSUM, "BAD_CHECKSUM", true);
        }
        expected_sha256 = sha_digest;
    } else if (OtaStrCaseEq(s_ota.fw_algo, "CRC32")) {
        if (!OtaParseHexUint32(s_ota.fw_checksum_hex, &s_ota.expected_crc32)) {
            return OtaFail(OTA_ERR_BAD_CHECKSUM, "BAD_CHECKSUM", true);
        }
    } else {
        return OtaFail(OTA_ERR_BAD_ALGO, "BAD_ALGO", true);
    }

#if APP_GPS_SIM_BENCH
    if (!OtaBenchSupplyReady()) {
        OtaSetState(OTA_ERROR, OTA_ERR_BENCH_SUPPLY);
        s_ota.state = OTA_IDLE;
        OtaSyncDebug();
        return false;
    }
#endif

    /* Co ban moi hop le -> tam hoan di ngu va tai tung manh vao Flash */
    if (!OtaDownloadChunksToFlash()) {
        return false;
    }

    /* Verify the server checksum in staging flash. The bootloader also needs our computed CRC32. */
    if (!OtaVerifyFlash(expected_sha256)) {
        return false;
    }

    /* Checksum gói đã khớp. Gửi VERIFIED và chuyển CRC32 của ảnh trong flash cho bootloader. */
#if APP_GPS_SIM_BENCH
    if (!OtaBenchSupplyReady()) return OtaFail(OTA_ERR_BENCH_SUPPLY, "SUPPLY_VOLTAGE", false);
#endif
    if (!OtaSavePendingLabel()) {
        return OtaFail(OTA_ERR_FLASH_WRITE, "FLASH_VERSION", false);
    }
    (void)OtaPublishFwStatus("VERIFIED", NULL);
    /* The pending record survives loss of VBAT. */
    OtaSetState(OTA_READY_RESET, OTA_ERR_NONE);

    ThingsBoard_PowerOffSim();
    App_Data_SD_Unmount();
    App_Iwdg_Refresh();
    NVIC_SystemReset();
    return true;
}
