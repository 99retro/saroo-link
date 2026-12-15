// What the stock mcuapp.bin's FatFs left out (it links only what the SAROO uses): f_mkdir and f_rename, for
// making a game's folder and putting a file aside from the web page and the TV. The SAROO's own ff.c (R0.15, its
// ffconf.h: TINY, LFN 1, exFAT) is fetched at build (Makefile: build/ff) and compiled here, so its structures are
// the stock's to the byte; it then works on the stock's own mounted volume: FatFs[0] is pointed at the stock's
// FATFS, whose sector window and long-name buffer are the ones the stock uses. Called only through the gate
// (link.c: LOCKED), like every other file call of ours.
#include "ff.c"

// Stock v0.9 (sha256 5dc0f912...), RE.md: FatFs[] at 0x2000040c (mount_volume, 0x8788); disk_read 0x2804 and
// disk_write 0x3004 (the semaphore, sd_read_sector / sd_write_sector, 4 tries). disk_status and disk_ioctl are
// return-OK stubs there too.
#define STOCK_FATFS (*(FATFS **)0x2000040c)
#define STOCK(addr, ret, ...) ((ret (*)(__VA_ARGS__))((addr) | 1))

DSTATUS disk_status(BYTE pdrv) { return 0; }
DSTATUS disk_initialize(BYTE pdrv) { return 0; }
DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) { return STOCK(0x2804, DRESULT, BYTE, BYTE *, LBA_t, UINT)(pdrv, buff, sector, count); }
DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) { return STOCK(0x3004, DRESULT, BYTE, const BYTE *, LBA_t, UINT)(pdrv, buff, sector, count); }
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
  if (cmd == GET_SECTOR_SIZE) *(WORD *)buff = 512;
  return RES_OK;
}

// 0 or FatFs's FRESULT. 12 (FR_NOT_ENABLED): the stock has not mounted the card.
int ff_link_mkdir(const char *path) { return (FatFs[0] = STOCK_FATFS) ? f_mkdir(path) : FR_NOT_ENABLED; }
int ff_link_rename(const char *from, const char *to) { return (FatFs[0] = STOCK_FATFS) ? f_rename(from, to) : FR_NOT_ENABLED; }
