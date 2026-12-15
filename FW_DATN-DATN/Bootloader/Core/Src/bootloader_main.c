#include "../../../Shared/ota_flash.h"
/**
 * @file    bootloader_main.c
 * @brief   Bootloader OTA an toan chong brick cho STM32F103RCT6:
 *          - Kiem tra BKP->DR4..DR8 (Magic Flag, image size, local CRC32 computed by the application)
 *          - Verify CRC32 IEEE 802.3 cua ota.bin tren the SD truoc khi xoa Flash
 *          - Xoa theo page 2KB, ghi Flash half-word, verify CRC32 doc nguoc tu Flash
 *          - Retry toi da 2 lan neu loi ghi Flash, giu co OTA de lan reset sau tu nap lai
 */

#include "bootloader_main.h"
#include "fatfs.h"
#include <string.h>

extern SPI_HandleTypeDef hspi1;

typedef enum {
    BOOT_OTA_ERR_NONE = 0,
    BOOT_OTA_ERR_PRECHECK,      /* Loi truoc khi xoa Flash (SD/file/size/CRC32/vector) -> an toan ve App cu */
    BOOT_OTA_ERR_FLASH_WRITE    /* Loi trong hoac sau khi xoa/ghi Flash -> retry toi da 2 lan */
} Boot_OtaStatus_t;

/* Buffer tinh 512 byte doc/ghi ota.bin (khong dung malloc, khong ton stack) */
static uint8_t s_boot_buf[512];
static FIL     s_boot_file;

static inline void Boot_Iwdg_Refresh(void)
{
    IWDG->KR = 0xAAAAU;
}

static void Boot_BkpEnableAccess(void)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_RCC_BKP_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
}

static void Boot_BkpSetOtaResult(uint16_t flag)
{
    Boot_BkpEnableAccess();
    BKP->DR5 = 0U;
    BKP->DR6 = 0U;
    BKP->DR7 = 0U;
    BKP->DR8 = 0U;
    BKP->DR4 = flag;
}

static bool Boot_IsAppValid(void)
{
    uint32_t app_msp   = *(volatile uint32_t *)(BOOT_APP_ORIGIN);
    uint32_t app_reset = *(volatile uint32_t *)(BOOT_APP_ORIGIN + 4UL);
    return OtaVectorValid(app_msp, app_reset, BOOT_APP_MAX_SIZE);
}

static void Boot_JumpToApp(bool deinit_peripherals)
{
    uint32_t app_msp   = *(volatile uint32_t *)(BOOT_APP_ORIGIN);
    uint32_t app_reset = *(volatile uint32_t *)(BOOT_APP_ORIGIN + 4UL);

    if (deinit_peripherals) {
        (void)HAL_SPI_DeInit(&hspi1);
        HAL_GPIO_WritePin(CS_SD_GPIO_Port, CS_SD_Pin, GPIO_PIN_SET);
        (void)HAL_RCC_DeInit();
    }

    __disable_irq();

    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;
    SCB->ICSR     = SCB_ICSR_PENDSTCLR_Msk;

    for (uint32_t i = 0U; i < 8U; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFUL;
        NVIC->ICPR[i] = 0xFFFFFFFFUL;
    }

    SCB->VTOR = BOOT_APP_ORIGIN;
    __set_CONTROL(0U);
    __set_MSP(app_msp);
    __DSB();
    __ISB();
    __enable_irq();

    ((void (*)(void))app_reset)();
}

static bool Boot_VerifySdImage(bool check_metadata, uint32_t *io_fw_size, uint32_t *io_fw_crc)
{
    if (io_fw_size == NULL || io_fw_crc == NULL) {
        return false;
    }

    uint32_t file_sz = (uint32_t)f_size(&s_boot_file);
    if (file_sz < 16U || file_sz > BOOT_APP_MAX_SIZE) {
        return false;
    }

    if (check_metadata) {
        if (*io_fw_size < 16U || *io_fw_size > BOOT_APP_MAX_SIZE || file_sz != *io_fw_size) {
            return false;
        }
    } else {
        *io_fw_size = file_sz;
    }

    if (f_lseek(&s_boot_file, 0U) != FR_OK) {
        return false;
    }

    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t rem = *io_fw_size;
    bool first_block = true;

    while (rem > 0U) {
        Boot_Iwdg_Refresh();
        UINT chunk = (rem > sizeof(s_boot_buf)) ? (UINT)sizeof(s_boot_buf) : (UINT)rem;
        UINT got = 0U;
        if (f_read(&s_boot_file, s_boot_buf, chunk, &got) != FR_OK || got != chunk) {
            return false;
        }
        if (first_block) {
            uint32_t msp = 0U, reset_vec = 0U;
            memcpy(&msp, &s_boot_buf[0], 4U);
            memcpy(&reset_vec, &s_boot_buf[4], 4U);
            if (!OtaVectorValid(msp, reset_vec, file_sz)) {
                return false;
            }
            first_block = false;
        }
        crc = OtaFlashCrcUpdate(crc, s_boot_buf, (uint32_t)got);
        rem -= (uint32_t)got;
    }

    crc = ~crc;
    if (check_metadata) {
        return (crc == *io_fw_crc);
    }

    *io_fw_crc = crc;
    return true;
}

static bool Boot_FlashAndVerifyOnce(uint32_t fw_size, uint32_t expected_crc)
{
    if (f_lseek(&s_boot_file, 0U) != FR_OK) {
        return false;
    }

    HAL_FLASH_Unlock();
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPERR);

    /* Xoa du so page 2KB trong vung Application (0x08008000..) */
    uint32_t num_pages = (fw_size + FLASH_PAGE_SIZE - 1U) / FLASH_PAGE_SIZE;
    FLASH_EraseInitTypeDef erase_init = {
        .TypeErase   = FLASH_TYPEERASE_PAGES,
        .Banks       = FLASH_BANK_1,
        .PageAddress = BOOT_APP_ORIGIN,
        .NbPages     = 1U
    };

    for (uint32_t p = 0U; p < num_pages; p++) {
        Boot_Iwdg_Refresh();
        uint32_t page_err = 0U;
        erase_init.PageAddress = BOOT_APP_ORIGIN + (p * FLASH_PAGE_SIZE);
        if (HAL_FLASHEx_Erase(&erase_init, &page_err) != HAL_OK || page_err != 0xFFFFFFFFUL) {
            HAL_FLASH_Lock();
            return false;
        }
    }

    /* Ghi 0x08008008.. truoc, giu 8 byte vector dau (MSP + Reset_Handler) ghi sau cung */
    uint32_t write_addr = BOOT_APP_ORIGIN;
    uint32_t rem = fw_size;
    uint16_t first_hw[4] = {0xFFFFU, 0xFFFFU, 0xFFFFU, 0xFFFFU};
    uint32_t vec_idx = 0U;
    while (rem > 0U) {
        Boot_Iwdg_Refresh();
        UINT chunk = (rem > sizeof(s_boot_buf)) ? (UINT)sizeof(s_boot_buf) : (UINT)rem;
        UINT got = 0U;
        if (f_read(&s_boot_file, s_boot_buf, chunk, &got) != FR_OK || got != chunk) {
            HAL_FLASH_Lock();
            return false;
        }

        for (UINT off = 0U; off < got; off += 2U) {
            uint16_t hw = (uint16_t)s_boot_buf[off];
            if ((off + 1U) < got) {
                hw |= (uint16_t)((uint16_t)s_boot_buf[off + 1U] << 8U);
            } else {
                hw |= 0xFF00U;
            }
            if (vec_idx < 4U) {
                first_hw[vec_idx++] = hw;
            } else {
                if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, write_addr, hw) != HAL_OK) {
                    HAL_FLASH_Lock();
                    return false;
                }
            }
            write_addr += 2U;
        }
        rem -= (uint32_t)got;
    }

    /* Verify the Flash body before making the reset vector bootable. */
    uint32_t crc = OtaFlashCrcUpdate(0xFFFFFFFFUL, (const uint8_t *)first_hw, sizeof(first_hw));
    uint32_t offset = sizeof(first_hw);
    while (offset < fw_size) {
        Boot_Iwdg_Refresh();
        uint32_t step = fw_size - offset;
        if (step > 4096UL) {
            step = 4096UL;
        }
        crc = OtaFlashCrcUpdate(crc, (const uint8_t *)(BOOT_APP_ORIGIN + offset), step);
        offset += step;
    }

    if ((~crc) != expected_crc) {
        HAL_FLASH_Lock();
        return false;
    }
    for (uint32_t i = 0U; i < vec_idx; i++) {
        Boot_Iwdg_Refresh();
        uint32_t addr = BOOT_APP_ORIGIN + (i * 2U);
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, addr, first_hw[i]) != HAL_OK ||
            *(volatile uint16_t *)addr != first_hw[i]) {
            HAL_FLASH_Lock();
            return false;
        }
    }
    HAL_FLASH_Lock();
    return Boot_IsAppValid();
}

static Boot_OtaStatus_t Boot_ExecuteOtaFromSd(bool check_metadata, uint32_t fw_size, uint32_t fw_crc)
{
    Boot_Iwdg_Refresh();
    if (f_mount(&USERFatFS, "", 1) != FR_OK) {
        return BOOT_OTA_ERR_PRECHECK;
    }

    if (f_open(&s_boot_file, BOOT_OTA_BIN_PATH, FA_READ) != FR_OK) {
        (void)f_mount(NULL, "", 1);
        return BOOT_OTA_ERR_PRECHECK;
    }

    /* Kiem tra dung luong + vector + CRC32 tren SD truoc khi dong vao Flash noi */
    if (!Boot_VerifySdImage(check_metadata, &fw_size, &fw_crc)) {
        (void)f_close(&s_boot_file);
        (void)f_mount(NULL, "", 1);
        return BOOT_OTA_ERR_PRECHECK;
    }

    /* Thu ghi Flash toi da 2 lan */
    bool flashed_ok = false;
    for (uint8_t attempt = 0U; attempt < BOOT_FLASH_MAX_WRITE_RETRIES; attempt++) {
        Boot_Iwdg_Refresh();
        if (Boot_FlashAndVerifyOnce(fw_size, fw_crc)) {
            flashed_ok = true;
            break;
        }
    }

    (void)f_close(&s_boot_file);
    (void)f_mount(NULL, "", 1);

    return flashed_ok ? BOOT_OTA_ERR_NONE : BOOT_OTA_ERR_FLASH_WRITE;
}

void Bootloader_TryFastBoot(void)
{
    Boot_Iwdg_Refresh();
    Boot_BkpEnableAccess();

    const OtaFlashRecord *rec = (const OtaFlashRecord *)OTA_PENDING_PAGE;
    if (OtaRecordValid(rec)) {
        const uint32_t *vectors = (const uint32_t *)OTA_STAGE_BASE;
        bool staged_ok = OtaVectorValid(vectors[0], vectors[1], rec->size) &&
                         OtaFlashCrc(vectors, rec->size) == rec->crc;
        if (staged_ok) {
            bool app_written = (OtaFlashCrc((const void *)OTA_APP_BASE, rec->size) == rec->crc);
            for (uint8_t attempt = 0U; !app_written && attempt < BOOT_FLASH_MAX_WRITE_RETRIES; attempt++) {
                if (OtaErasePages(OTA_APP_BASE, rec->size) &&
                    OtaWriteFlash(OTA_APP_BASE + 8, vectors + 2, rec->size - 8) &&
                    OtaWriteFlash(OTA_APP_BASE, vectors, 8) &&
                    OtaFlashCrc((const void *)OTA_APP_BASE, rec->size) == rec->crc) {
                    app_written = true;
                }
            }
            if (!app_written || !OtaCommitRecord(OTA_CURRENT_PAGE, rec)) {
                for (uint8_t w = 0U; w < 4U; w++) {
                    Boot_Iwdg_Refresh();
                    HAL_Delay(500U);
                }
                NVIC_SystemReset();
            }
        }
        Boot_BkpSetOtaResult(staged_ok ? BOOT_BKP_OTA_FLAG_UPDATED : BOOT_BKP_OTA_FLAG_FAILED);
        if (!OtaErasePages(OTA_PENDING_PAGE, FLASH_PAGE_SIZE)) {
            Boot_Iwdg_Refresh();
            HAL_Delay(500U);
            NVIC_SystemReset();
        }
    }
    uint16_t ota_flag = (uint16_t)BKP->DR4;
    if (ota_flag != BOOT_BKP_OTA_FLAG_PENDING && Boot_IsAppValid()) {
        Boot_JumpToApp(false);
    }
}

void Bootloader_Main(void)
{
    Boot_Iwdg_Refresh();
    Boot_BkpEnableAccess();

    uint16_t ota_flag = (uint16_t)BKP->DR4;
    uint32_t fw_size  = (uint32_t)BKP->DR5 | ((uint32_t)BKP->DR6 << 16U);
    uint32_t fw_crc   = (uint32_t)BKP->DR7 | ((uint32_t)BKP->DR8 << 16U);
    bool     app_ok   = Boot_IsAppValid();

    while (ota_flag == BOOT_BKP_OTA_FLAG_PENDING) {
        Boot_OtaStatus_t res = Boot_ExecuteOtaFromSd(true, fw_size, fw_crc);
        if (res == BOOT_OTA_ERR_NONE) {
            /* Nap thanh cong -> xoa metadata tam, dat co UPDATED (0xD04E) va reset vao App moi */
            Boot_BkpSetOtaResult(BOOT_BKP_OTA_FLAG_UPDATED);
            (void)HAL_SPI_DeInit(&hspi1);
            HAL_GPIO_WritePin(CS_SD_GPIO_Port, CS_SD_Pin, GPIO_PIN_SET);
            NVIC_SystemReset();
        } else if (res == BOOT_OTA_ERR_PRECHECK && app_ok) {
            /* Loi kiem tra SD truoc khi xoa Flash -> danh dau BKP->DR4=FAILED va quay ve App cu */
            Boot_BkpSetOtaResult(BOOT_BKP_OTA_FLAG_FAILED);
            Boot_JumpToApp(true);
        } else {
            /* A write may have erased the old app. Keep recovery in the bootloader. */
            app_ok = false;
            for (uint8_t i = 0U; i < 60U; i++) {
                Boot_Iwdg_Refresh();
                HAL_Delay(500U);
            }
        }
    }

    if (app_ok) {
        Boot_JumpToApp(true);
    }

    /* Du phong khi mat dien giua chung ma khong co pin VBAT (Flash hong & BKP->DR4 == 0):
     * thu phuc hoi tu ota.bin tren the SD moi ~2s cho den khi nap thanh cong. */
    for (;;) {
        if (Boot_ExecuteOtaFromSd(false, 0U, 0U) == BOOT_OTA_ERR_NONE) {
            Boot_BkpSetOtaResult(BOOT_BKP_OTA_FLAG_UPDATED);
            (void)HAL_SPI_DeInit(&hspi1);
            HAL_GPIO_WritePin(CS_SD_GPIO_Port, CS_SD_Pin, GPIO_PIN_SET);
            NVIC_SystemReset();
        }
        for (uint8_t i = 0U; i < 4U; i++) {
            Boot_Iwdg_Refresh();
            HAL_Delay(500U);
        }
    }
}
