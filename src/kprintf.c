/* kprintf.c - tiny printf for the kernel: %s %c %d %u %x %p, with width and '0' padding. */
#include <stdarg.h>
#include "board.h"
#include "cm4.h"
#include "kernel.h"

static void put_str(const char *s)
{
    while (*s)
        board_putc(*s++);
}

static void put_uint(uint32_t v, unsigned base, int width, char pad)
{
    char buf[11];
    int n = 0;
    do {
        unsigned d = v % base;
        buf[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v /= base;
    } while (v);
    while (width-- > n)
        board_putc(pad);
    while (n)
        board_putc(buf[--n]);
}

void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    uint32_t key = irq_save(); /* keep lines from interleaving */

    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            board_putc(*fmt);
            continue;
        }
        fmt++;
        char pad = ' ';
        int width = 0;
        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');

        switch (*fmt) {
        case 's': put_str(va_arg(ap, const char *)); break;
        case 'c': board_putc((char)va_arg(ap, int)); break;
        case 'u': put_uint(va_arg(ap, uint32_t), 10, width, pad); break;
        case 'x': put_uint(va_arg(ap, uint32_t), 16, width, pad); break;
        case 'p': put_str("0x"); put_uint(va_arg(ap, uint32_t), 16, 8, '0'); break;
        case 'd': {
            int32_t v = va_arg(ap, int32_t);
            if (v < 0) {
                board_putc('-');
                v = -v;
            }
            put_uint((uint32_t)v, 10, width, pad);
            break;
        }
        case '%': board_putc('%'); break;
        default: board_putc('?'); break;
        }
    }

    irq_restore(key);
    va_end(ap);
}
