/* Halim Jarrar, 2026. GPL-3.0-or-later.
 * FatFs disk glue for gbaSD's cart_io (SuperCard SD, EZ-Flash Omega,
 * EverDrive GBA), after gbamp3's diskio.c: requests are split into commands
 * of at most 16 sectors so that one call never holds the card for long. The
 * sound keeps running from its interrupt meanwhile (all three drivers leave
 * interrupts on; on the Omega, ezfo_irq_live is set in main.c). */
#include "ff.h"
#include "diskio.h"
#include "cart_io.h"
#include "hw.h"

#define CHUNK 16u
static DSTATUS state = STA_NOINIT;
uint32_t disk_sectors_read;

DSTATUS disk_status(BYTE d) { return d ? STA_NOINIT : state; }

DSTATUS disk_initialize(BYTE d) {
  if (d) return STA_NOINIT;
  state = cart_sd_init() ? STA_NOINIT : 0;
  return state;
}

DRESULT disk_read(BYTE d, BYTE *buf, LBA_t sector, UINT count) {
  if (d || state) return RES_NOTRDY;
  while (count) {
    unsigned k = count < CHUNK ? count : CHUNK;
#ifdef GBV_TEST_IME_OFF
    /* test build: interrupts off for the read and 3 ms longer (a driver
     * that masks them on a slow card): sound refills are lost */
    uint16_t ime_saved = R16(REG_IME);
    R16(REG_IME) = 0;
    int bad = cart_read(buf, sector, k);
    for (uint32_t t0 = cycles(); cycles() - t0 < 50000u;) {}
    R16(REG_IME) = ime_saved;
    if (bad) return RES_ERROR;
#else
    if (cart_read(buf, sector, k)) return RES_ERROR;
#endif
    disk_sectors_read += k;
    buf += 512 * k; sector += k; count -= k;
  }
  return RES_OK;
}

DRESULT disk_write(BYTE d, const BYTE *buf, LBA_t sector, UINT count) {
  if (d || state) return RES_NOTRDY;
  while (count) {
    unsigned k = count < CHUNK ? count : CHUNK;
    if (cart_write(buf, sector, k)) return RES_ERROR;
    buf += 512 * k; sector += k; count -= k;
  }
  return RES_OK;
}

DRESULT disk_ioctl(BYTE d, BYTE cmd, void *buf) {
  if (d) return RES_PARERR;
  if (cmd == CTRL_SYNC) return RES_OK;
  if (cmd == GET_SECTOR_SIZE) { *(WORD *)buf = 512; return RES_OK; }
  return RES_PARERR;
}
