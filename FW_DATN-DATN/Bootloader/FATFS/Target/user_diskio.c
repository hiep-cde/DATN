#include <string.h>
#include "ff_gen_drv.h"
#include "main.h"

extern SPI_HandleTypeDef hspi1;

#define CMD0    (0)
#define CMD1    (1)
#define CMD8    (8)
#define CMD9    (9)
#define CMD12   (12)
#define CMD16   (16)
#define CMD17   (17)
#define CMD18   (18)
#define CMD41   (41)
#define CMD55   (55)
#define CMD58   (58)

#define CT_MMC      0x01
#define CT_SD1      0x02
#define CT_SD2      0x04
#define CT_BLOCK    0x08

static volatile DSTATUS Stat = STA_NOINIT;
static BYTE CardType = 0;

static inline void SD_KickIwdg(void)
{
  IWDG->KR = 0xAAAAU;
}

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
  (void)HAL_SPI_TransmitReceive(&hspi1, &data, &rx, 1U, 100U);
  return rx;
}

static BYTE SD_WaitReady(UINT wt)
{
  BYTE dummy = 0xFFU;
  BYTE d;
  uint32_t tickstart = HAL_GetTick();
  do {
    SD_KickIwdg();
    if (HAL_SPI_TransmitReceive(&hspi1, &dummy, &d, 1U, 100U) != HAL_OK) return 0;
    if (d == 0xFF) return 1;
  } while ((HAL_GetTick() - tickstart) < wt);
  return 0;
}

static void SD_Deselect(void)
{
  SD_CS_High();
  (void)SD_SPI_TxRx(0xFF);
}

static int SD_Select(void)
{
  SD_CS_Low();
  (void)SD_SPI_TxRx(0xFF);
  if (SD_WaitReady(200U)) return 1;
  SD_Deselect();
  return 0;
}

static BYTE SD_SendCmd(BYTE cmd, DWORD arg)
{
  BYTE n, res;

  if (cmd & 0x80) {
    cmd &= 0x7F;
    res = SD_SendCmd(CMD55, 0);
    if (res > 1) return res;
  }

  if (cmd != CMD0 && cmd != CMD12) {
    SD_Deselect();
    if (!SD_Select()) return 0xFF;
  } else if (cmd == CMD0) {
    SD_CS_Low();
    (void)SD_SPI_TxRx(0xFF);
  }

  BYTE packet[6] = { (BYTE)(0x40U | cmd), (BYTE)(arg >> 24), (BYTE)(arg >> 16),
                     (BYTE)(arg >> 8), (BYTE)arg, 0x01U };
  if (cmd == CMD0) packet[5] = 0x95U;
  if (cmd == CMD8) packet[5] = 0x87U;
  if (HAL_SPI_Transmit(&hspi1, packet, sizeof(packet), 100U) != HAL_OK) return 0xFFU;

  if (cmd == CMD12) (void)SD_SPI_TxRx(0xFF);
  n = 10;
  do {
    res = SD_SPI_TxRx(0xFF);
  } while ((res & 0x80) && --n);

  return res;
}

static int SD_RxDataBlock(BYTE *buff, UINT btr)
{
  BYTE token;
  uint32_t tickstart = HAL_GetTick();

  do {
    SD_KickIwdg();
    token = SD_SPI_TxRx(0xFF);
    if ((HAL_GetTick() - tickstart) > 200U) return 0;
  } while (token == 0xFF);

  if (token != 0xFE) return 0;

  memset(buff, 0xFF, btr);
  if (HAL_SPI_Receive(&hspi1, buff, (uint16_t)btr, 1000U) != HAL_OK) {
    return 0;
  }

  (void)SD_SPI_TxRx(0xFF);
  (void)SD_SPI_TxRx(0xFF);
  return 1;
}

DSTATUS USER_initialize(BYTE pdrv);
DSTATUS USER_status(BYTE pdrv);
DRESULT USER_read(BYTE pdrv, BYTE *buff, DWORD sector, UINT count);
#if _USE_WRITE == 1
DRESULT USER_write(BYTE pdrv, const BYTE *buff, DWORD sector, UINT count);
#endif
#if _USE_IOCTL == 1
DRESULT USER_ioctl(BYTE pdrv, BYTE cmd, void *buff);
#endif

Diskio_drvTypeDef USER_Driver = {
  USER_initialize,
  USER_status,
  USER_read,
#if _USE_WRITE == 1
  USER_write,
#endif
#if _USE_IOCTL == 1
  USER_ioctl,
#endif
};

DSTATUS USER_initialize(BYTE pdrv)
{
  BYTE n, ty, ocr[4];
  uint32_t tickstart;

  if (pdrv != 0) return STA_NOINIT;

  Stat = STA_NOINIT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256;
  if (HAL_SPI_Init(&hspi1) != HAL_OK) {
    return STA_NOINIT;
  }

  ty = 0;
  BYTE cmd0_ok = 0;
  for (uint8_t attempt = 0; attempt < 3U; attempt++) {
    SD_KickIwdg();
    if (attempt > 0U) {
      /* Flush any aborted SPI block write/multi-read if MCU reset without cutting SD VCC. */
      SD_CS_Low();
      for (uint16_t k = 0U; k < 520U; k++) {
        if ((k & 63U) == 0U) SD_KickIwdg();
        (void)SD_SPI_TxRx(0xFFU);
      }
      (void)SD_SendCmd(CMD12, 0);
    }
    SD_Deselect();
    for (n = 10; n; n--) (void)SD_SPI_TxRx(0xFF);
    if (SD_SendCmd(CMD0, 0) == 1) {
      cmd0_ok = 1;
      break;
    }
  }

  if (cmd0_ok) {
    tickstart = HAL_GetTick();
    if (SD_SendCmd(CMD8, 0x1AA) == 1) {
      for (n = 0; n < 4; n++) ocr[n] = SD_SPI_TxRx(0xFF);
      if (ocr[2] == 0x01 && ocr[3] == 0xAA) {
        while ((HAL_GetTick() - tickstart) < 1000U) {
          SD_KickIwdg();
          if (SD_SendCmd(CMD41 | 0x80, 1UL << 30) == 0) break;
        }
        if ((HAL_GetTick() - tickstart) < 1000U && SD_SendCmd(CMD58, 0) == 0) {
          for (n = 0; n < 4; n++) ocr[n] = SD_SPI_TxRx(0xFF);
          ty = (ocr[0] & 0x40) ? (CT_SD2 | CT_BLOCK) : CT_SD2;
        }
      }
    } else {
      if (SD_SendCmd(CMD41 | 0x80, 0) <= 1) {
        ty = CT_SD1;
        while ((HAL_GetTick() - tickstart) < 1000U) {
          SD_KickIwdg();
          if (SD_SendCmd(CMD41 | 0x80, 0) == 0) break;
        }
      } else {
        ty = CT_MMC;
        while ((HAL_GetTick() - tickstart) < 1000U) {
          SD_KickIwdg();
          if (SD_SendCmd(CMD1, 0) == 0) break;
        }
      }
      if ((HAL_GetTick() - tickstart) >= 1000U || SD_SendCmd(CMD16, 512) != 0) {
        ty = 0;
      }
    }
  }

  CardType = ty;
  SD_Deselect();

  if (ty) {
    hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_32;
    if (HAL_SPI_Init(&hspi1) == HAL_OK) Stat &= ~STA_NOINIT;
  } else {
    Stat = STA_NOINIT;
  }

  return Stat;
}

DSTATUS USER_status(BYTE pdrv)
{
  if (pdrv != 0) return STA_NOINIT;
  return Stat;
}

DRESULT USER_read(BYTE pdrv, BYTE *buff, DWORD sector, UINT count)
{
  if (pdrv != 0 || !count) return RES_PARERR;
  if (Stat & STA_NOINIT) return RES_NOTRDY;

  if (!(CardType & CT_BLOCK)) sector *= 512U;

  if (count == 1U) {
    if ((SD_SendCmd(CMD17, sector) == 0) && SD_RxDataBlock(buff, 512U)) {
      count = 0U;
    }
  } else {
    if (SD_SendCmd(CMD18, sector) == 0) {
      do {
        if (!SD_RxDataBlock(buff, 512U)) break;
        buff += 512U;
      } while (--count);
      if (SD_SendCmd(CMD12, 0) != 0) count = 1;
    }
  }
  SD_Deselect();

  return count ? RES_ERROR : RES_OK;
}

#if _USE_WRITE == 1
DRESULT USER_write(BYTE pdrv, const BYTE *buff, DWORD sector, UINT count)
{
  (void)pdrv; (void)buff; (void)sector; (void)count;
  return RES_WRPRT;
}
#endif

#if _USE_IOCTL == 1
DRESULT USER_ioctl(BYTE pdrv, BYTE cmd, void *buff)
{
  DRESULT res = RES_ERROR;

  if (pdrv != 0) return RES_PARERR;
  if (Stat & STA_NOINIT) return RES_NOTRDY;

  switch (cmd) {
    case GET_SECTOR_SIZE:
      *(WORD *)buff = 512;
      res = RES_OK;
      break;
    default:
      res = RES_PARERR;
      break;
  }

  return res;
}
#endif
