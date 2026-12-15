/**
 * @file    bootloader_main.h
 * @brief   Giao dien Bootloader OTA an toan doc file ota.bin tu the SD qua SPI1 + FatFS,
 *          dong bo Backup Registers BKP->DR4..DR8 voi Application (khong malloc).
 */

#ifndef __BOOTLOADER_MAIN_H
#define __BOOTLOADER_MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "../../../Shared/ota_flash.h"
#include <stdbool.h>
#include <stdint.h>

/* Gioi han Flash/RAM cua Application STM32F103RCT6 (256KB Flash, 48KB RAM) */
#define BOOT_APP_ORIGIN                 OTA_APP_BASE
#define BOOT_APP_MAX_SIZE               OTA_SLOT_SIZE
#define BOOT_APP_END_ADDR               (BOOT_APP_ORIGIN + BOOT_APP_MAX_SIZE)
#define BOOT_RAM_START                  OTA_RAM_START
#define BOOT_RAM_END                    OTA_RAM_END

/* Bang anh xa Backup Registers BKP->DR4 .. BKP->DR8 (dung chung tu Shared/ota_flash.h) */
#define BOOT_BKP_OTA_FLAG_NONE          OTA_BKP_FLAG_NONE
#define BOOT_BKP_OTA_FLAG_PENDING       OTA_BKP_FLAG_PENDING  /* App bao co ota.bin hop le cho Bootloader nap */
#define BOOT_BKP_OTA_FLAG_UPDATED       OTA_BKP_FLAG_UPDATED  /* Bootloader bao da nap xong cho App gui UPDATED */
#define BOOT_BKP_OTA_FLAG_FAILED        OTA_BKP_FLAG_FAILED   /* Bootloader tu choi ota.bin o buoc precheck */

/* Duong dan file tam tren the nho SD */
#define BOOT_OTA_BIN_PATH               "ota.bin"

/* So lan thu ghi Flash toi da khi xay ra loi ghi/verify */
#define BOOT_FLASH_MAX_WRITE_RETRIES    2U

/**
 * @brief  Kiem tra nhanh BKP->DR4 ngay sau HAL_Init(): neu khong co co OTA va App hop le thi nhay thang sang App.
 */
void Bootloader_TryFastBoot(void);

/**
 * @brief  Xu ly nap OTA tu ota.bin tren the SD (verify CRC32 truoc khi xoa Flash, retry toi da 2 lan).
 *         Duoc goi sau khi main.c da khoi tao SystemClock, GPIO, SPI1 va FATFS.
 */
void Bootloader_Main(void);

#ifdef __cplusplus
}
#endif

#endif /* __BOOTLOADER_MAIN_H */
