/* kernel.h - kernel-side interface. Partitions include syscall.h instead. */
#pragma once
#include <stdint.h>

/* Static partition configuration, defined by the system integrator (apps.c).
 * Like a real separation kernel, nothing is created at runtime: the set of
 * partitions, their memory and their device rights are fixed at build time. */
struct partition_cfg {
    const char *name;
    void (*entry)(uint32_t restart_count);
    uint8_t *mem_start;   /* power-of-two sized and aligned block */
    uint8_t *mem_end;
    uint32_t led_mask;    /* which LEDs this partition may drive (a simple capability) */
};

extern const struct partition_cfg g_partitions[];
extern const unsigned g_num_partitions;

void kernel_start(void) __attribute__((noreturn));
void kprintf(const char *fmt, ...);
