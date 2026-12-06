/* board.h - the only things the kernel needs from a board. */
#pragma once
#include <stdint.h>

#if defined(BOARD_NRF52840DK)
#define BOARD_NAME     "nRF52840-DK (Cortex-M4F @ 64 MHz)"
#define BOARD_CPU_HZ   64000000u
#define BOARD_FLASH_BASE 0x00000000u
#define BOARD_FLASH_LOG2 20          /* 1 MiB */
#define BOARD_HAS_DWT  1
#elif defined(BOARD_QEMU)
#define BOARD_NAME     "QEMU mps2-an386 (Cortex-M4 @ 25 MHz)"
#define BOARD_CPU_HZ   25000000u
#define BOARD_FLASH_BASE 0x00000000u
#define BOARD_FLASH_LOG2 22          /* 4 MiB code SRAM */
#define BOARD_HAS_DWT  0
#else
#error "Define BOARD_NRF52840DK or BOARD_QEMU"
#endif

void board_init(void);
void board_putc(char c);
void board_led_set(unsigned led, int on);
