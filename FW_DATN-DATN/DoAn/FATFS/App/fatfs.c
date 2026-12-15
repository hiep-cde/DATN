/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file   fatfs.c
  * @brief  Code for fatfs applications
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
#include "fatfs.h"

uint8_t retUSER;    /* Return value for USER */
char USERPath[4];   /* USER logical drive path */
FATFS USERFatFS;    /* File system object for USER logical drive */
FIL USERFile;       /* File object for USER */

/* USER CODE BEGIN Variables */
#include "../../Core/Libraries/RTC_Lib/RTC_Lib.h"
#include "app_config.h"
/* USER CODE END Variables */

void MX_FATFS_Init(void)
{
  /*## FatFS: Link the USER driver ###########################*/
  retUSER = FATFS_LinkDriver(&USER_Driver, USERPath);

  /* USER CODE BEGIN Init */
  /* additional user code for init */
  /* USER CODE END Init */
}

/**
  * @brief  Gets Time from RTC
  * @param  None
  * @retval Time in DWORD
  */
DWORD get_fattime(void)
{
  /* USER CODE BEGIN get_fattime */
  uint32_t unix_sec = RTC_Lib_GetUnixTime() + ((uint32_t)APP_TIMEZONE_OFFSET_HOURS * 3600UL);
  RTC_DateTime_t dt;
  RTC_Lib_UnixToDateTime(unix_sec, &dt);

  if (dt.year < 1980U)
  {
    dt.year   = 2026U;
    dt.month  = 1U;
    dt.day    = 1U;
    dt.hour   = 0U;
    dt.minute = 0U;
    dt.second = 0U;
  }

  return (((DWORD)(dt.year - 1980U) & 0x7FUL) << 25)
       | (((DWORD)dt.month           & 0x0FUL) << 21)
       | (((DWORD)dt.day             & 0x1FUL) << 16)
       | (((DWORD)dt.hour            & 0x1FUL) << 11)
       | (((DWORD)dt.minute          & 0x3FUL) << 5)
       | (((DWORD)(dt.second >> 1)   & 0x1FUL));
  /* USER CODE END get_fattime */
}

/* USER CODE BEGIN Application */

/* USER CODE END Application */
