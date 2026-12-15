#include "fatfs.h"

uint8_t retUSER;
char USERPath[4];
FATFS USERFatFS;
FIL USERFile;

void MX_FATFS_Init(void)
{
  retUSER = FATFS_LinkDriver(&USER_Driver, USERPath);
}

DWORD get_fattime(void)
{
  return 0UL;
}
