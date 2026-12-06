/* syscall.h - the API partitions use. Each call is an SVC instruction:
 * arguments go in r0/r1, the call number is encoded in the instruction,
 * and the kernel writes the result back into the caller's stacked r0. */
#pragma once
#include <stdint.h>

enum {
    SYS_YIELD = 0,
    SYS_SLEEP = 1,
    SYS_LED   = 2,
    SYS_PUTS  = 3,
    SYS_EXIT  = 4,
    SYS_TICKS = 5,
};

#define E_OK     0
#define E_FAULT (-14) /* bad pointer */
#define E_PERM  (-1)  /* not allowed for this partition */
#define E_NOSYS (-38) /* unknown call */

#define SVC_CALL(num, a0, a1) ({                                     \
    register uint32_t r0_ __asm("r0") = (uint32_t)(a0);              \
    register uint32_t r1_ __asm("r1") = (uint32_t)(a1);              \
    __asm volatile("svc %[n]" : "+r"(r0_) : [n] "I"(num), "r"(r1_)   \
                   : "memory");                                      \
    (int32_t)r0_; })

static inline void     sys_yield(void)               { SVC_CALL(SYS_YIELD, 0, 0); }
static inline void     sys_sleep(uint32_t ms)        { SVC_CALL(SYS_SLEEP, ms, 0); }
static inline int32_t  sys_led(unsigned led, int on) { return SVC_CALL(SYS_LED, led, on); }
static inline int32_t  sys_puts(const char *s)       { return SVC_CALL(SYS_PUTS, s, 0); }
static inline uint32_t sys_ticks(void)               { return (uint32_t)SVC_CALL(SYS_TICKS, 0, 0); }
static inline __attribute__((noreturn)) void sys_exit(void)                { SVC_CALL(SYS_EXIT, 0, 0); for (;;) {} }
