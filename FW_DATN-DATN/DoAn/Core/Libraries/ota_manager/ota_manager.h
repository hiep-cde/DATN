/**
 * @file    ota_manager.h
 * @brief   Quan ly cap nhat firmware OTA an toan tu ThingsBoard MQTT vao Flash noi
 *          cho STM32F103RCT6 (khong cap phat dong, dung mang tinh va Backup Registers DR4..DR8).
 */

#ifndef LIBRARIES_OTA_MANAGER_OTA_MANAGER_H_
#define LIBRARIES_OTA_MANAGER_OTA_MANAGER_H_

#include "app_config.h"
#include "../SimA7670C/SimA7670C.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Trang thai State Machine OTA tren Application.
 */
typedef enum {
    OTA_IDLE = 0,
    OTA_CHECK,
    OTA_DOWNLOADING,
    OTA_VERIFYING,
    OTA_READY_RESET,
    OTA_ERROR
} OtaState_t;

/**
 * @brief Trang thai va thong so phien OTA (chi dung mang tinh, theo doi duoc qua Live Expressions).
 */
typedef struct {
    OtaState_t state;
    bool       defer_sleep;
    bool       boot_report_sent;
    char       fw_title[32];
    char       fw_version[64];     /* Nhãn gói trên ThingsBoard, tối đa 63 byte + NUL. */
    char       fw_checksum_hex[65]; /* Server checksum in hex, up to 64 SHA-256 characters plus NUL */
    char       fw_algo[16];
    uint32_t   fw_size;
    uint32_t   expected_crc32;  /* Only for packages explicitly tagged CRC32. */
    uint32_t   computed_crc32;  /* Local CRC of ota.bin passed to the bootloader. */
    uint32_t   bytes_received;
    uint32_t   chunk_index;
    uint32_t   total_chunks;
    uint8_t    last_error;
} OtaManager_t;

extern volatile OtaManager_t g_ota_debug;

/**
 * @brief  Khoi tao OTA Manager va lien ket handle SIM A7670C.
 */
void OtaManager_Init(A7670C_Handle_t *sim_handle);

/**
 * @brief  Kiem tra xem OTA co dang yeu cau tam hoan lenh di ngu hay khong.
 */
bool OtaManager_IsSleepDeferred(void);

/**
 * @brief  Kiem tra co bao cap nhat thanh cong tu Bootloader (BKP->DR4 == 0xD04E).
 */
bool OtaManager_IsUpdatedBoot(void);

/**
 * @brief  Gui bao cao phien ban hien tai / fw_state=UPDATED sau khi App moi khoi dong va ket noi MQTT.
 */
void OtaManager_ReportBootStatus(void);

/**
 * @brief  Chay chu trinh kiem tra va tai OTA (Pull Shared Attributes -> Chunk Download -> Verify package checksum in staging flash -> commit manifest -> Reset).
 * @return true neu dang chuan bi reset hoac da xu ly xong chu ky khong loi; false neu loi/khong cap nhat.
 */
bool OtaManager_ProcessWakeCycle(void);

#ifdef __cplusplus
}
#endif

#endif /* LIBRARIES_OTA_MANAGER_OTA_MANAGER_H_ */
