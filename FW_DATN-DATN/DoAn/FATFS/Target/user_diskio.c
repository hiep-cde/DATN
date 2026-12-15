/* USER CODE BEGIN Header */
/**
 ******************************************************************************
  * @file    user_diskio.c
  * @brief   This file includes a diskio driver skeleton to be completed by the user.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
 /* USER CODE END Header */

#ifdef USE_OBSOLETE_USER_CODE_SECTION_0
/*
 * Warning: the user section 0 is no more in use (starting from CubeMx version 4.16.0)
 * To be suppressed in the future.
 * Kept to ensure backward compatibility with previous CubeMx versions when
 * migrating projects.
 * User code previously added there should be copied in the new user sections before
 * the section contents can be deleted.
 */
/* USER CODE BEGIN 0 */
/* USER CODE END 0 */
#endif

/* USER CODE BEGIN DECL */

/* Includes ------------------------------------------------------------------*/
#include <string.h>
#include "ff_gen_drv.h"
#include "main.h"
#include "../../Core/Libraries/app_power/app_power.h"

extern SPI_HandleTypeDef hspi1;

/* SD Card Commands */
#define CMD0    (0)         /* GO_IDLE_STATE */
#define CMD1    (1)         /* SEND_OP_COND */
#define CMD8    (8)         /* SEND_IF_COND */
#define CMD9    (9)         /* SEND_CSD */
#define CMD10   (10)        /* SEND_CID */
#define CMD12   (12)        /* STOP_TRANSMISSION */
#define CMD16   (16)        /* SET_BLOCKLEN */
#define CMD17   (17)        /* READ_SINGLE_BLOCK */
#define CMD18   (18)        /* READ_MULTIPLE_BLOCK */
#define CMD23   (23)        /* SET_BLOCK_COUNT */
#define CMD24   (24)        /* WRITE_BLOCK */
#define CMD25   (25)        /* WRITE_MULTIPLE_BLOCK */
#define CMD41   (41)        /* SEND_OP_COND (ACMD) */
#define CMD55   (55)        /* APP_CMD */
#define CMD58   (58)        /* READ_OCR */

/* Card type flags (CardType) */
#define CT_MMC      0x01    /* MMC ver 3 */
#define CT_SD1      0x02    /* SD ver 1 */
#define CT_SD2      0x04    /* SD ver 2 */
#define CT_SDC      (CT_SD1|CT_SD2) /* SD */
#define CT_BLOCK    0x08    /* Block addressing */

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/
/* Disk status */
static volatile DSTATUS Stat = STA_NOINIT;
static BYTE CardType = 0;

/* Helper functions */
static inline void SD_CS_Low(void)
{
  HAL_GPIO_WritePin(CS_SD_GPIO_Port, CS_SD_Pin, GPIO_PIN_RESET);
}

static inline void SD_CS_High(void)
{
  HAL_GPIO_WritePin(CS_SD_GPIO_Port, CS_SD_Pin, GPIO_PIN_SET);
}

static BYTE SD_SPI_TxRx(BYTE data)
{
  BYTE rx = 0xFF;
  HAL_SPI_TransmitReceive(&hspi1, &data, &rx, 1, 100);
  return rx;
}

static BYTE SD_WaitReady(UINT wt)
{
  BYTE dummy = 0xFFU;
  BYTE d;
  uint32_t tickstart = HAL_GetTick();
  do {
    if (HAL_SPI_TransmitReceive(&hspi1, &dummy, &d, 1U, 100U) != HAL_OK) return 0;
    if (d == 0xFF) return 1;
  } while ((HAL_GetTick() - tickstart) < wt);
  return 0;
}

static void SD_Deselect(void)
{
  SD_CS_High();
  SD_SPI_TxRx(0xFF); /* Dummy clock */
}

static int SD_Select(void)
{
  SD_CS_Low();
  SD_SPI_TxRx(0xFF); /* Dummy clock */
  if (SD_WaitReady(200)) return 1;
  SD_Deselect();
  return 0;
}

static BYTE SD_SendCmd(BYTE cmd, DWORD arg)
{
  BYTE n, res;

  if (cmd & 0x80) { /* ACMD<n> is the command sequence of CMD55-CMD<n> */
    cmd &= 0x7F;
    res = SD_SendCmd(CMD55, 0);
    if (res > 1) return res;
  }

  /* Select the card and wait for ready (rieng CMD0 keo CS LOW truc tiep) */
  if (cmd != CMD0 && cmd != CMD12) {
    SD_Deselect();
    if (!SD_Select()) return 0xFF;
  } else if (cmd == CMD0) {
    SD_CS_Low();
    SD_SPI_TxRx(0xFF);
  }

  BYTE packet[6] = { (BYTE)(0x40U | cmd), (BYTE)(arg >> 24), (BYTE)(arg >> 16),
                     (BYTE)(arg >> 8), (BYTE)arg, 0x01U };
  if (cmd == CMD0) packet[5] = 0x95U;
  if (cmd == CMD8) packet[5] = 0x87U;
  if (HAL_SPI_Transmit(&hspi1, packet, sizeof(packet), 100U) != HAL_OK) return 0xFFU;

  /* Receive command response */
  if (cmd == CMD12) SD_SPI_TxRx(0xFF);      /* Skip a stuff byte when stop reading */
  n = 10;                                   /* Wait for response (10 attempts) */
  do {
    res = SD_SPI_TxRx(0xFF);
  } while ((res & 0x80) && --n);

  return res;                               /* Return with the response value */
}

static int SD_RxDataBlock(BYTE *buff, UINT btr)
{
  BYTE token;
  uint32_t tickstart = HAL_GetTick();

  do {
    token = SD_SPI_TxRx(0xFF);
    if ((HAL_GetTick() - tickstart) > 200) return 0;
  } while (token == 0xFF);

  if (token != 0xFE) return 0; /* Invalid token */
  App_Iwdg_Refresh();

  /* Read data block */
  /* The F1 HAL transmits the receive buffer in master two-wire mode. */
  memset(buff, 0xFF, btr);
  if (HAL_SPI_Receive(&hspi1, buff, (uint16_t)btr, 1000) != HAL_OK) {
    return 0;
  }

  /* Discard 2-byte CRC */
  SD_SPI_TxRx(0xFF);
  SD_SPI_TxRx(0xFF);

  return 1;
}

#if _USE_WRITE == 1
static int SD_TxDataBlock(const BYTE *buff, BYTE token)
{
  BYTE resp;

  if (!SD_WaitReady(500)) return 0;

  if (HAL_SPI_Transmit(&hspi1, &token, 1U, 100U) != HAL_OK) return 0;
  if (token != 0xFD) { /* Not Stop Tran token */
    if (HAL_SPI_Transmit(&hspi1, (BYTE*)buff, 512, 1000) != HAL_OK) {
      return 0;
    }
    /* Send 2 dummy CRC bytes */
    BYTE crc[2] = {0xFFU, 0xFFU};
    if (HAL_SPI_Transmit(&hspi1, crc, sizeof(crc), 100U) != HAL_OK) return 0;

    resp = SD_SPI_TxRx(0xFF);
    if ((resp & 0x1F) != 0x05) return 0; /* Data accepted? */
    App_Iwdg_Refresh();
  }

  return 1;
}
#endif
/* USER CODE END DECL */

/* Private function prototypes -----------------------------------------------*/
DSTATUS USER_initialize (BYTE pdrv);
DSTATUS USER_status (BYTE pdrv);
DRESULT USER_read (BYTE pdrv, BYTE *buff, DWORD sector, UINT count);
#if _USE_WRITE == 1
  DRESULT USER_write (BYTE pdrv, const BYTE *buff, DWORD sector, UINT count);
#endif /* _USE_WRITE == 1 */
#if _USE_IOCTL == 1
  DRESULT USER_ioctl (BYTE pdrv, BYTE cmd, void *buff);
#endif /* _USE_IOCTL == 1 */

Diskio_drvTypeDef  USER_Driver =
{
  USER_initialize,
  USER_status,
  USER_read,
#if  _USE_WRITE
  USER_write,
#endif  /* _USE_WRITE == 1 */
#if  _USE_IOCTL == 1
  USER_ioctl,
#endif /* _USE_IOCTL == 1 */
};

/* Private functions ---------------------------------------------------------*/

/**
  * @brief  Initializes a Drive
  * @param  pdrv: Physical drive number (0..)
  * @retval DSTATUS: Operation status
  */
DSTATUS USER_initialize (
	BYTE pdrv           /* Physical drive nmuber to identify the drive */
)
{
  /* USER CODE BEGIN INIT */
  BYTE n, ty, ocr[4];
  uint32_t tickstart;

  if (pdrv != 0) return STA_NOINIT;

  Stat = STA_NOINIT;
  /* 1. Set low SPI speed during initialization (<= 400kHz) */
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256;
  if (HAL_SPI_Init(&hspi1) != HAL_OK) {
    return STA_NOINIT;
  }

  /* 2. Provide >= 74 dummy clock cycles with CS high, retry CMD0 up to 3 times */
  ty = 0;
  BYTE cmd0_ok = 0;
  for (uint8_t attempt = 0; attempt < 3U; attempt++) {
    App_Iwdg_Refresh();
    if (attempt > 0U) {
      /* Flush any aborted SPI block write/multi-read if MCU reset without cutting SD VCC. */
      SD_CS_Low();
      for (uint16_t k = 0U; k < 520U; k++) {
        if ((k & 63U) == 0U) App_Iwdg_Refresh();
        (void)SD_SPI_TxRx(0xFFU);
      }
      (void)SD_SendCmd(CMD12, 0);
    }
    SD_Deselect();
    for (n = 10; n; n--) SD_SPI_TxRx(0xFF);
    if (SD_SendCmd(CMD0, 0) == 1) { /* Put card in SPI mode (Idle state) */
      cmd0_ok = 1;
      break;
    }
  }

  if (cmd0_ok) {
    tickstart = HAL_GetTick();
    if (SD_SendCmd(CMD8, 0x1AA) == 1) { /* SDv2? */
      for (n = 0; n < 4; n++) ocr[n] = SD_SPI_TxRx(0xFF); /* Get trailing return value of R7 resp */
      if (ocr[2] == 0x01 && ocr[3] == 0xAA) { /* The card can work at vdd range of 2.7-3.6V */
        while ((HAL_GetTick() - tickstart) < 1000) {
          if (SD_SendCmd(CMD41 | 0x80, 1UL << 30) == 0) break; /* ACMD41 with HCS bit */
        }
        if ((HAL_GetTick() - tickstart) < 1000 && SD_SendCmd(CMD58, 0) == 0) { /* Check CCS bit in OCR */
          for (n = 0; n < 4; n++) ocr[n] = SD_SPI_TxRx(0xFF);
          ty = (ocr[0] & 0x40) ? CT_SD2 | CT_BLOCK : CT_SD2; /* SDv2 (HC or SC) */
        }
      }
    } else { /* SDv1 or MMC */
      if (SD_SendCmd(CMD41 | 0x80, 0) <= 1) {
        ty = CT_SD1;
        while ((HAL_GetTick() - tickstart) < 1000) {
          if (SD_SendCmd(CMD41 | 0x80, 0) == 0) break;
        }
      } else {
        ty = CT_MMC;
        while ((HAL_GetTick() - tickstart) < 1000) {
          if (SD_SendCmd(CMD1, 0) == 0) break;
        }
      }
      if ((HAL_GetTick() - tickstart) >= 1000 || SD_SendCmd(CMD16, 512) != 0) {
        ty = 0;
      }
    }
  }

  CardType = ty;
  SD_Deselect();

  if (ty) {
    /* 3. Initialization succeeded -> Switch to 9 MHz (prescaler 8) on APB2 72MHz for clean margin */
    hspi1.Init.BaudRatePrescaler = APP_GPS_SIM_BENCH ? SPI_BAUDRATEPRESCALER_32 : SPI_BAUDRATEPRESCALER_8;
    if (HAL_SPI_Init(&hspi1) == HAL_OK) Stat &= ~STA_NOINIT;
  } else {
    Stat = STA_NOINIT;
  }

  return Stat;
  /* USER CODE END INIT */
}

/**
  * @brief  Gets Disk Status
  * @param  pdrv: Physical drive number (0..)
  * @retval DSTATUS: Operation status
  */
DSTATUS USER_status (
	BYTE pdrv       /* Physical drive number to identify the drive */
)
{
  /* USER CODE BEGIN STATUS */
  if (pdrv != 0) return STA_NOINIT;
  return Stat;
  /* USER CODE END STATUS */
}

/**
  * @brief  Reads Sector(s)
  * @param  pdrv: Physical drive number (0..)
  * @param  *buff: Data buffer to store read data
  * @param  sector: Sector address (LBA)
  * @param  count: Number of sectors to read (1..128)
  * @retval DRESULT: Operation result
  */
DRESULT USER_read (
	BYTE pdrv,      /* Physical drive nmuber to identify the drive */
	BYTE *buff,     /* Data buffer to store read data */
	DWORD sector,   /* Sector address in LBA */
	UINT count      /* Number of sectors to read */
)
{
  /* USER CODE BEGIN READ */
  if (pdrv != 0 || !count) return RES_PARERR;
  if (Stat & STA_NOINIT) return RES_NOTRDY;

  if (!(CardType & CT_BLOCK)) sector *= 512; /* Convert LBA to byte address if needed */

  if (count == 1) { /* Single block read */
    if ((SD_SendCmd(CMD17, sector) == 0) && SD_RxDataBlock(buff, 512)) {
      count = 0;
    }
  } else { /* Multiple block read */
    if (SD_SendCmd(CMD18, sector) == 0) {
      do {
        if (!SD_RxDataBlock(buff, 512)) break;
        buff += 512;
      } while (--count);
      if (SD_SendCmd(CMD12, 0) != 0) count = 1;
    }
  }
  SD_Deselect();

  return count ? RES_ERROR : RES_OK;
  /* USER CODE END READ */
}

/**
  * @brief  Writes Sector(s)
  * @param  pdrv: Physical drive number (0..)
  * @param  *buff: Data to be written
  * @param  sector: Sector address (LBA)
  * @param  count: Number of sectors to write (1..128)
  * @retval DRESULT: Operation result
  */
#if _USE_WRITE == 1
DRESULT USER_write (
	BYTE pdrv,          /* Physical drive nmuber to identify the drive */
	const BYTE *buff,   /* Data to be written */
	DWORD sector,       /* Sector address in LBA */
	UINT count          /* Number of sectors to write */
)
{
  /* USER CODE BEGIN WRITE */
  if (pdrv != 0 || !count) return RES_PARERR;
  if (Stat & STA_NOINIT) return RES_NOTRDY;
  if (Stat & STA_PROTECT) return RES_WRPRT;

  if (!(CardType & CT_BLOCK)) sector *= 512;

  if (count == 1) { /* Single block write */
    if ((SD_SendCmd(CMD24, sector) == 0) && SD_TxDataBlock(buff, 0xFE)) {
      count = 0;
    }
  } else { /* Multiple block write */
    if (CardType & CT_SDC) SD_SendCmd(CMD23 | 0x80, count); /* ACMD23 for pre-erase */
    if (SD_SendCmd(CMD25, sector) == 0) {
      do {
        if (!SD_TxDataBlock(buff, 0xFC)) break;
        buff += 512;
      } while (--count);
      if (!SD_TxDataBlock(0, 0xFD)) count = 1; /* Stop token */
    }
  }
  SD_Deselect();

  return count ? RES_ERROR : RES_OK;
  /* USER CODE END WRITE */
}
#endif /* _USE_WRITE == 1 */

/**
  * @brief  I/O control operation
  * @param  pdrv: Physical drive number (0..)
  * @param  cmd: Control code
  * @param  *buff: Buffer to send/receive control data
  * @retval DRESULT: Operation result
  */
#if _USE_IOCTL == 1
DRESULT USER_ioctl (
	BYTE pdrv,      /* Physical drive nmuber (0..) */
	BYTE cmd,       /* Control code */
	void *buff      /* Buffer to send/receive control data */
)
{
  /* USER CODE BEGIN IOCTL */
  DRESULT res = RES_ERROR;
  BYTE n, csd[16];
  DWORD csize;

  if (pdrv != 0) return RES_PARERR;
  if (Stat & STA_NOINIT) return RES_NOTRDY;

  switch (cmd) {
    case CTRL_SYNC:
      if (SD_Select()) {
        SD_Deselect();
        res = RES_OK;
      }
      break;

    case GET_SECTOR_COUNT:
      if ((SD_SendCmd(CMD9, 0) == 0) && SD_RxDataBlock(csd, 16)) {
        if ((csd[0] >> 6) == 1) { /* SDC ver 2.00 (SDHC/SDXC) */
          csize = csd[9] + ((WORD)csd[8] << 8) + ((DWORD)(csd[7] & 63) << 16) + 1;
          *(DWORD*)buff = csize << 10;
        } else { /* SDC ver 1.XX or MMC */
          n = (csd[5] & 15) + ((csd[10] & 128) >> 7) + ((csd[9] & 3) << 1) + 2;
          csize = (csd[8] >> 6) + ((WORD)csd[7] << 2) + ((WORD)(csd[6] & 3) << 10) + 1;
          *(DWORD*)buff = csize << (n - 9);
        }
        res = RES_OK;
      }
      SD_Deselect();
      break;

    case GET_SECTOR_SIZE:
      *(WORD*)buff = 512;
      res = RES_OK;
      break;

    case GET_BLOCK_SIZE:
      *(DWORD*)buff = 1;
      res = RES_OK;
      break;

    default:
      res = RES_PARERR;
      break;
  }

  return res;
  /* USER CODE END IOCTL */
}
#endif /* _USE_IOCTL == 1 */

