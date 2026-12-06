/* board_qemu.c - QEMU mps2-an386: CMSDK UART0 to the terminal, LEDs ignored. */
#include "board.h"
#include "cm4.h"

#define UART0          0x40004000u
#define UART_DATA      REG32(UART0 + 0x000)
#define UART_STATE     REG32(UART0 + 0x004)
#define UART_CTRL      REG32(UART0 + 0x008)
#define UART_BAUDDIV   REG32(UART0 + 0x010)
#define UART_STATE_TXFULL (1u << 0)
#define UART_CTRL_TXEN    (1u << 0)

void board_init(void)
{
    UART_BAUDDIV = 16;
    UART_CTRL = UART_CTRL_TXEN;
}

void board_putc(char c)
{
    while (UART_STATE & UART_STATE_TXFULL) {
    }
    UART_DATA = (uint8_t)c;
}

void board_led_set(unsigned led, int on)
{
    (void)led;
    (void)on; /* no LEDs; partitions print their activity instead */
}
