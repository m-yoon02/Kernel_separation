/* cm4.h - Cortex-M4 core registers used by the kernel (ARMv7-M).
 * Written out by hand instead of pulling in CMSIS so every address is visible.
 */
#pragma once
#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(addr))

/* System Control Block */
#define SCB_ICSR   REG32(0xE000ED04u) /* Interrupt Control and State */
#define SCB_CCR    REG32(0xE000ED14u) /* Configuration and Control */
#define SCB_SHPR2  REG32(0xE000ED1Cu) /* priority: SVCall [31:24] */
#define SCB_SHPR3  REG32(0xE000ED20u) /* priority: SysTick [31:24], PendSV [23:16] */
#define SCB_SHCSR  REG32(0xE000ED24u) /* System Handler Control and State */
#define SCB_CFSR   REG32(0xE000ED28u) /* Configurable Fault Status */
#define SCB_HFSR   REG32(0xE000ED2Cu) /* HardFault Status */
#define SCB_MMFAR  REG32(0xE000ED34u) /* MemManage Fault Address */
#define SCB_BFAR   REG32(0xE000ED38u) /* BusFault Address */

#define ICSR_PENDSVSET      (1u << 28)
#define CCR_DIV_0_TRP       (1u << 4)
#define SHCSR_MEMFAULTENA   (1u << 16)
#define SHCSR_BUSFAULTENA   (1u << 17)
#define SHCSR_USGFAULTENA   (1u << 18)

/* CFSR, MemManage part (bits 7:0) */
#define CFSR_IACCVIOL   (1u << 0) /* instruction fetch violation */
#define CFSR_DACCVIOL   (1u << 1) /* data access violation */
#define CFSR_MUNSTKERR  (1u << 3) /* fault while unstacking on exception return */
#define CFSR_MSTKERR    (1u << 4) /* fault while stacking on exception entry */
#define CFSR_MMARVALID  (1u << 7) /* MMFAR holds the faulting address */
#define CFSR_STKERR_ANY ((1u << 3) | (1u << 4) | (1u << 11) | (1u << 12))

/* SysTick */
#define SYST_CSR   REG32(0xE000E010u)
#define SYST_RVR   REG32(0xE000E014u)
#define SYST_CVR   REG32(0xE000E018u)
#define SYST_CSR_ENABLE    (1u << 0)
#define SYST_CSR_TICKINT   (1u << 1)
#define SYST_CSR_CLKSOURCE (1u << 2) /* 1 = processor clock */

/* MPU (PMSAv7) */
#define MPU_TYPE   REG32(0xE000ED90u)
#define MPU_CTRL   REG32(0xE000ED94u)
#define MPU_RNR    REG32(0xE000ED98u)
#define MPU_RBAR   REG32(0xE000ED9Cu)
#define MPU_RASR   REG32(0xE000EDA0u)

#define MPU_CTRL_ENABLE     (1u << 0)
#define MPU_CTRL_PRIVDEFENA (1u << 2) /* privileged code falls back to the default memory map */

#define MPU_RASR_ENABLE     (1u << 0)
#define MPU_RASR_SIZE(log2) ((uint32_t)((log2) - 1) << 1) /* region size = 2^log2 bytes */
#define MPU_RASR_B          (1u << 16)
#define MPU_RASR_C          (1u << 17)
#define MPU_RASR_S          (1u << 18)
#define MPU_RASR_AP_NONE    (0u << 24) /* no access for anyone */
#define MPU_RASR_AP_FULL    (3u << 24) /* priv RW, unpriv RW */
#define MPU_RASR_AP_RO      (6u << 24) /* priv RO, unpriv RO */
#define MPU_RASR_XN         (1u << 28) /* execute never */

/* DWT cycle counter (for benchmarks; not modelled by QEMU) */
#define DEMCR      REG32(0xE000EDFCu)
#define DWT_CTRL   REG32(0xE0001000u)
#define DWT_CYCCNT REG32(0xE0001004u)
#define DEMCR_TRCENA (1u << 24)

static inline void dsb(void) { __asm volatile("dsb" ::: "memory"); }
static inline void isb(void) { __asm volatile("isb" ::: "memory"); }

static inline uint32_t irq_save(void)
{
    uint32_t primask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(primask)::"memory");
    return primask;
}

static inline void irq_restore(uint32_t primask)
{
    __asm volatile("msr primask, %0" ::"r"(primask) : "memory");
}
