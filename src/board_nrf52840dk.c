/* board_nrf52840dk.c - nRF52840-DK (PCA10056): 4 LEDs, UART over the J-Link USB port. */
#include "board.h"
#include "cm4.h"

#define GPIO_P0      0x50000000u
#define GPIO_OUTSET  REG32(GPIO_P0 + 0x508)
#define GPIO_OUTCLR  REG32(GPIO_P0 + 0x50C)
#define GPIO_DIRSET  REG32(GPIO_P0 + 0x518)

#define UART0              0x40002000u
#define UART_TASKS_STARTTX REG32(UART0 + 0x008)
#define UART_EVENTS_TXDRDY REG32(UART0 + 0x11C)
#define UART_ENABLE        REG32(UART0 + 0x500)
#define UART_PSELRTS       REG32(UART0 + 0x508)
#define UART_PSELTXD       REG32(UART0 + 0x50C)
#define UART_PSELCTS       REG32(UART0 + 0x510)
#define UART_PSELRXD       REG32(UART0 + 0x514)
#define UART_TXD           REG32(UART0 + 0x51C)
#define UART_BAUDRATE      REG32(UART0 + 0x524)

#define UART_TX_PIN 6u              /* P0.06 -> J-Link virtual COM port */
#define BAUD_115200 0x01D7E000u

static const uint8_t led_pins[] = {13, 14, 15, 16}; /* LED1..LED4, active low */

void board_init(void)
{
    for (unsigned i = 0; i < sizeof led_pins; i++) {
        GPIO_OUTSET = 1u << led_pins[i]; /* off */
        GPIO_DIRSET = 1u << led_pins[i];
    }

    GPIO_OUTSET = 1u << UART_TX_PIN; /* UART idles high */
    GPIO_DIRSET = 1u << UART_TX_PIN;
    UART_PSELTXD = UART_TX_PIN;
    UART_PSELRXD = 0xFFFFFFFFu; /* disconnected */
    UART_PSELRTS = 0xFFFFFFFFu;
    UART_PSELCTS = 0xFFFFFFFFu;
    UART_BAUDRATE = BAUD_115200;
    UART_ENABLE = 4;
    UART_TASKS_STARTTX = 1;
}

void board_putc(char c)
{
    if (c == '\n')
        board_putc('\r');
    UART_EVENTS_TXDRDY = 0;
    UART_TXD = (uint8_t)c;
    while (UART_EVENTS_TXDRDY == 0) {
    }
}

void board_led_set(unsigned led, int on)
{
    if (led >= sizeof led_pins)
        return;
    if (on)
        GPIO_OUTCLR = 1u << led_pins[led];
    else
        GPIO_OUTSET = 1u << led_pins[led];
}
