#ifndef OTA_FLASH_H
#define OTA_FLASH_H

#include "stm32f1xx_hal.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* 256 KiB: boot 32 KiB, application and staging 110 KiB each, two metadata pages. */
#define OTA_APP_BASE     0x08008000UL
#define OTA_SLOT_SIZE    (110UL * 1024UL)
#define OTA_STAGE_BASE   (OTA_APP_BASE + OTA_SLOT_SIZE)
#define OTA_PENDING_PAGE (OTA_STAGE_BASE + OTA_SLOT_SIZE)
#define OTA_CURRENT_PAGE (OTA_PENDING_PAGE + 2048UL)
#define OTA_RAM_START    0x20000000UL
#define OTA_RAM_END      0x2000C000UL
#define OTA_RECORD_MAGIC 0x46574131UL

/* Backup register BKP->DR4 handshake flags shared between Bootloader and Application. */
#define OTA_BKP_FLAG_NONE    0x0000U
#define OTA_BKP_FLAG_PENDING 0xB007U
#define OTA_BKP_FLAG_UPDATED 0xD04EU
#define OTA_BKP_FLAG_FAILED  0xFA1LU
typedef struct {
    uint32_t magic, size, crc;
    char imei[16], version[64];
    uint32_t record_crc;
} OtaFlashRecord;

static inline uint32_t OtaFlashCrcUpdate(uint32_t crc, const void *data, uint32_t len) {
    const uint8_t *bytes = data;
    for (uint32_t i = 0; i < len; ++i) {
        if ((i & 1023U) == 0) IWDG->KR = 0xAAAA;
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1U) ? 0xEDB88320UL : 0);
    }
    return crc;
}

static inline uint32_t OtaFlashCrc(const void *data, uint32_t len) {
    return ~OtaFlashCrcUpdate(UINT32_MAX, data, len);
}

static inline bool OtaRecordValid(const OtaFlashRecord *rec) {
    return rec->magic == OTA_RECORD_MAGIC && rec->size >= 16 && rec->size <= OTA_SLOT_SIZE &&
           rec->imei[15] == 0 && memchr(rec->version, 0, sizeof(rec->version)) &&
           rec->record_crc == OtaFlashCrc(rec, offsetof(OtaFlashRecord, record_crc));
}

static inline bool OtaVectorValid(uint32_t msp, uint32_t reset_vec, uint32_t image_size) {
    if (msp <= OTA_RAM_START || msp > OTA_RAM_END || (msp & 0x3U) != 0U) {
        return false;
    }
    uint32_t entry = reset_vec & ~1UL;
    if (image_size < 16U || image_size > OTA_SLOT_SIZE ||
        (reset_vec & 1U) == 0U || entry < OTA_APP_BASE + 8U ||
        entry - OTA_APP_BASE > image_size - 2U) {
        return false;
    }
    return true;
}

/* Callers select only the application slot, staging slot or metadata pages. */
static inline bool OtaErasePages(uint32_t address, uint32_t len) {
    if (!len || (address % FLASH_PAGE_SIZE) || address < OTA_APP_BASE ||
        address >= OTA_CURRENT_PAGE + FLASH_PAGE_SIZE ||
        len > OTA_CURRENT_PAGE + FLASH_PAGE_SIZE - address) return false;
    if (HAL_FLASH_Unlock() != HAL_OK) return false;
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPERR);
    bool ok = true;
    for (uint32_t off = 0; ok && off < len; off += FLASH_PAGE_SIZE) {
        IWDG->KR = 0xAAAA;
        FLASH_EraseInitTypeDef erase = {.TypeErase = FLASH_TYPEERASE_PAGES,
                                       .PageAddress = address + off, .NbPages = 1};
        uint32_t failed;
        ok = HAL_FLASHEx_Erase(&erase, &failed) == HAL_OK;
    }
    HAL_FLASH_Lock();
    return ok;
}

static inline bool OtaWriteFlash(uint32_t address, const void *data, uint32_t len) {
    const uint8_t *bytes = data;
    if (!len || (address & 1U) || address < OTA_APP_BASE || address >= OTA_CURRENT_PAGE + FLASH_PAGE_SIZE ||
        len > OTA_CURRENT_PAGE + FLASH_PAGE_SIZE - address || HAL_FLASH_Unlock() != HAL_OK) return false;
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPERR);
    bool ok = true;
    for (uint32_t i = 0; ok && i < len; i += 2) {
        uint16_t half = bytes[i] | ((i + 1 < len ? bytes[i+1] : 0xffU) << 8);
        if ((i & 1023U) == 0) IWDG->KR = 0xAAAA;
        ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, address + i, half) == HAL_OK;
    }
    HAL_FLASH_Lock();
    return ok && !memcmp((const void *)address, data, len);
}

/* Commit magic last. Interrupted metadata writes cannot trigger installation. */
static inline bool OtaCommitRecord(uint32_t address, const OtaFlashRecord *record) {
    return OtaErasePages(address, FLASH_PAGE_SIZE) &&
           OtaWriteFlash(address + 4, (const uint8_t *)record + 4, sizeof(*record)-4) &&
           OtaWriteFlash(address, record, 4) && OtaRecordValid((const OtaFlashRecord *)address);
}
#endif
