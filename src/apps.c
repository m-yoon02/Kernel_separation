/* apps.c - two example partitions plus the static system configuration.
 *
 * Partition code runs unprivileged. It may only:
 *   - read/execute flash (code and string constants),
 *   - read/write its own RAM block (variables marked PART_A / PART_B, plus its stack),
 *   - call the kernel through syscall.h.
 * Partition variables live in their partition's block and are zeroed on every (re)start.
 */
#include "kernel.h"
#include "syscall.h"

#define PART_A __attribute__((section(".part_a")))
#define PART_B __attribute__((section(".part_b")))

extern uint8_t __part_a_start[], __part_a_end[];
extern uint8_t __part_b_start[], __part_b_end[];

/* Build "prefix<number>" in buf without any library calls (no globals, so any partition can use it). */
static const char *fmt_num(char *buf, const char *prefix, uint32_t v)
{
    char *p = buf;
    while (*prefix)
        *p++ = *prefix++;
    char tmp[10];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *p++ = tmp[--n];
    *p = '\0';
    return buf;
}

/* ---- Partition A: the well-behaved one --------------------------------- */

PART_A volatile uint32_t a_heartbeats;   /* B will try to overwrite this */

static void part_a_main(uint32_t restarts)
{
    char line[40];
    (void)restarts;
    sys_puts("hello from partition A");

    for (;;) {
        a_heartbeats++;
        sys_led(0, a_heartbeats & 1);
        if (a_heartbeats % 4 == 0)
            sys_puts(fmt_num(line, "heartbeat ", a_heartbeats));
        sys_sleep(500);
    }
}

/* ---- Partition B: misbehaves on purpose -------------------------------- */

PART_B uint32_t b_blinks;

#ifdef DEMO_STACK_OVERFLOW
#pragma GCC diagnostic ignored "-Winfinite-recursion"   /* on purpose */
static uint32_t __attribute__((noinline)) recurse(uint32_t depth)
{
    volatile uint32_t pad[16];   /* 64 bytes per call */
    pad[0] = depth;
    return recurse(depth + 1) + pad[0];
}
#endif

static void part_b_main(uint32_t restarts)
{
    char line[40];
    sys_puts(fmt_num(line, "started, restart count = ", restarts));

    /* 1. Device rights: LED 0 belongs to A. */
    if (sys_led(0, 1) == E_PERM)
        sys_puts("kernel refused LED 0 (owned by A)");

    /* 2. Confused deputy: ask the kernel to print A's memory for us. */
    if (sys_puts((const char *)&a_heartbeats) == E_FAULT)
        sys_puts("kernel refused to read A's memory on my behalf");

    /* 3. Do some honest work. */
    for (b_blinks = 0; b_blinks < 6; b_blinks++) {
        sys_led(1, b_blinks & 1);
        sys_sleep(200);
    }

#ifdef DEMO_STACK_OVERFLOW
    /* 4b. Alternative demo: unbounded recursion runs the stack off the bottom of
     * B's block. The first push below the block faults instead of corrupting A. */
    sys_puts("recursing until my stack overflows...");
    recurse(0);
#else
    /* 4. Go rogue: write straight into A's memory. The MPU stops this. */
    sys_puts("writing 0xDEADBEEF into partition A's heartbeat counter...");
    a_heartbeats = 0xDEADBEEFu;
#endif

    sys_puts("ERROR: isolation failed, this line must never print");
    sys_exit();
}

/* ---- Static configuration ---------------------------------------------- */

const struct partition_cfg g_partitions[] = {
    {"A", part_a_main, __part_a_start, __part_a_end, 1u << 0},
    {"B", part_b_main, __part_b_start, __part_b_end, 1u << 1},
};
const unsigned g_num_partitions = sizeof g_partitions / sizeof g_partitions[0];

/* ---- main --------------------------------------------------------------- */

#include "board.h"

int main(void)
{
    board_init();
    kernel_start();
}
