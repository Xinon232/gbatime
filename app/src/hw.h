/* halimj, 2026. GPL-3.0-or-later. GBA registers and helpers (from the Phase 0 test ROM). */
#ifndef GBV_HW_H
#define GBV_HW_H
#include <stdint.h>
#ifdef GBT_PORT
/* The DS and 3DS (app/port): no GBA registers; the keys in the GBA's bits,
 * a 16.76 MHz counter, halt() waits for the next refresh. */
#include "port.h"
#define KEY_A 0x0001u
#define KEY_B 0x0002u
#define KEY_SELECT 0x0004u
#define KEY_START 0x0008u
#define KEY_RIGHT 0x0010u
#define KEY_LEFT 0x0020u
#define KEY_UP 0x0040u
#define KEY_DOWN 0x0080u
#define KEY_L 0x0200u
#define KEY_R 0x0100u
#define CYCLES_PER_LINE 1232u
#define CYCLES_PER_REFRESH 280896u
#define CPU_HZ 16777216u
#define IWRAM_CODE
#define IWRAM_BSS
#define IRQ_SAVE() unsigned ime_ = port_irq_off()
#define IRQ_RESTORE() port_irq_restore(ime_)
static inline uint32_t cycles(void) { return port_ticks(); }
static inline void halt(void) { port_halt(); }
static inline unsigned keys_held(void) { return port_keys(); }
#else

#define R16(a) (*(volatile uint16_t *)(a))
#define R32(a) (*(volatile uint32_t *)(a))
#define REG_DISPCNT 0x04000000u
#define REG_DISPSTAT 0x04000004u
#define REG_VCOUNT 0x04000006u
#define REG_BG2PA 0x04000020u
#define REG_BG2PB 0x04000022u
#define REG_BG2PC 0x04000024u
#define REG_BG2PD 0x04000026u
#define REG_BG2X 0x04000028u
#define REG_BG2Y 0x0400002Cu
#define REG_SOUNDCNT_L 0x04000080u
#define REG_SOUNDCNT_H 0x04000082u
#define REG_SOUNDCNT_X 0x04000084u
#define REG_FIFO_A 0x040000A0u
#define REG_FIFO_B 0x040000A4u
#define REG_TM0CNT 0x04000100u
#define REG_TM1CNT 0x04000104u
#define REG_TM2CNT 0x04000108u
#define REG_TM3CNT 0x0400010Cu
#define REG_KEYINPUT 0x04000130u
#define REG_KEYCNT 0x04000132u
#define REG_IE 0x04000200u
#define REG_IF 0x04000202u
#define REG_WAITCNT 0x04000204u
#define REG_IME 0x04000208u
#define BIOS_IF 0x03007FF8u
#define IRQ_VECTOR 0x03007FFCu
#define VRAM ((uint16_t *)0x06000000u)
#define OBJ_TILES ((uint32_t *)0x06014000u)   /* tiles 512.. (the part bitmap modes leave to sprites) */
#define OBJ_PAL ((uint16_t *)0x05000200u)
#define OAM ((volatile uint16_t *)0x07000000u)

#define IRQ_VBLANK 0x0001u
#define IRQ_TIMER1 0x0010u
#define IRQ_TIMER3 0x0040u

#define KEY_A 0x0001u
#define KEY_B 0x0002u
#define KEY_SELECT 0x0004u
#define KEY_START 0x0008u
#define KEY_RIGHT 0x0010u
#define KEY_LEFT 0x0020u
#define KEY_UP 0x0040u
#define KEY_DOWN 0x0080u
#define KEY_L 0x0200u
#define KEY_R 0x0100u

#define CYCLES_PER_LINE 1232u
#define CYCLES_PER_REFRESH 280896u
#define CPU_HZ 16777216u

#define IWRAM_CODE __attribute__((section(".iwram.code"), target("arm"), noinline))
#define IWRAM_BSS __attribute__((section(".iwram_bss")))

/* Free-running cycle counter: timer 2 (1 cycle) cascaded into timer 3. */
static inline uint32_t cycles(void) {
  uint32_t hi, lo;
  do { hi = R16(REG_TM3CNT); lo = R16(REG_TM2CNT); } while (hi != R16(REG_TM3CNT));
  return hi << 16 | lo;
}

/* BIOS Halt: sleeps until the next interrupt. */
static inline void halt(void) {
#ifdef __thumb__
  __asm__ volatile("swi 0x02" ::: "r0", "r1", "r2", "r3", "memory");
#else
  __asm__ volatile("swi 0x020000" ::: "r0", "r1", "r2", "r3", "memory");
#endif
}

static inline unsigned keys_held(void) { return ~R16(REG_KEYINPUT) & 0x3FFu; }
#define IRQ_SAVE() uint16_t ime_ = R16(REG_IME); R16(REG_IME) = 0
#define IRQ_RESTORE() R16(REG_IME) = ime_

#endif
#endif
