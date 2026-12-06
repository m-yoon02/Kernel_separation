/* kernel.c - a minimal separation kernel for ARMv7-M (Cortex-M4).
 *
 *   - Each partition runs unprivileged, on its own stack, inside its own MPU region.
 *   - Round-robin preemptive scheduling: SysTick every 1 ms, context switch in PendSV.
 *   - Partitions reach hardware only through SVC system calls; the kernel checks
 *     every pointer and every device right.
 *   - A partition that faults (MPU violation, bad instruction, ...) is stopped,
 *     its memory scrubbed, and it is restarted. The other partitions keep running.
 *
 * Exception priorities (lower number = more urgent):
 *   SVC, MemManage, BusFault, UsageFault : 0x00
 *   SysTick                              : 0x80
 *   PendSV                               : 0xFF  (lowest, so a switch never interrupts another handler)
 */
#include "kernel.h"
#include "board.h"
#include "cm4.h"
#include "syscall.h"

#define TICK_HZ          1000u
#define SLICE_TICKS      10u     /* time slice per partition, in ms */
#define RESTART_DELAY_MS 1000u   /* how long a faulted partition stays down */
#define REPORT_PERIOD_MS 5000u
#define MAX_PARTITIONS   4
#define PUTS_MAX         96

#define IDLE 0                   /* tcbs[0] is the kernel's idle thread; partitions are 1..n */

enum task_state { T_UNUSED, T_READY, T_BLOCKED, T_FAULTED, T_STOPPED };

struct tcb {
    uint32_t sp;                 /* saved PSP; points at r4 of the saved context */
    enum task_state state;
    uint32_t wake_tick;
    uint32_t restart_tick;
    uint32_t faults;
    int privileged;
    const struct partition_cfg *cfg;
};

static struct tcb tcbs[1 + MAX_PARTITIONS];
static unsigned nparts;
static volatile int current = -1;
static volatile uint32_t ticks;
static uint32_t slice_left = SLICE_TICKS;

/* stats */
static uint32_t ctx_switches;
static uint32_t sched_cycles_min = 0xFFFFFFFFu, sched_cycles_max;

static uint32_t idle_stack[256] __attribute__((aligned(8)));
static uint32_t boot_psp[32] __attribute__((aligned(8)));   /* throwaway stack for the first switch */
static uint32_t dead_psp[32] __attribute__((aligned(8)));   /* parked PSP for a partition that faulted */

static void panic(const char *why, uint32_t a, uint32_t b) __attribute__((noreturn));

/* ------------------------------------------------------------------------- */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------- */

static inline void pend_switch(void) { SCB_ICSR = ICSR_PENDSVSET; }

static unsigned log2_exact(uint32_t v)
{
    unsigned n = 0;
    while ((1u << n) < v)
        n++;
    return ((1u << n) == v) ? n : 0;
}

static inline void set_control(uint32_t v)
{
    __asm volatile("msr control, %0\n isb" ::"r"(v) : "memory");
}

/* Where a partition lands if its entry function ever returns. Runs unprivileged. */
static void __attribute__((noinline, noreturn)) partition_return(void)
{
    sys_exit();
}

/* Build a stack that looks as if the task had just been interrupted, so the
 * normal exception return in PendSV "resumes" it at its entry point. */
static uint32_t frame_init(uint32_t stack_top, void (*entry)(uint32_t), uint32_t arg)
{
    uint32_t *sp = (uint32_t *)(stack_top & ~7u);   /* AAPCS: 8-byte aligned */

    /* hardware-stacked part (popped automatically on exception return) */
    *--sp = 0x01000000u;                            /* xPSR: Thumb bit set */
    *--sp = (uint32_t)entry & ~1u;                  /* PC */
    *--sp = (uint32_t)partition_return;             /* LR */
    *--sp = 0;                                      /* R12 */
    *--sp = 0;                                      /* R3 */
    *--sp = 0;                                      /* R2 */
    *--sp = 0;                                      /* R1 */
    *--sp = arg;                                    /* R0 = first argument */

    /* software-stacked part (popped by PendSV): R11..R4 */
    for (int i = 0; i < 8; i++)
        *--sp = 0;

    return (uint32_t)sp;
}

/* (Re)start partition i: scrub its memory and give it a fresh context. */
static void partition_start(unsigned i)
{
    struct tcb *t = &tcbs[i];
    const struct partition_cfg *c = t->cfg;

    for (uint8_t *p = c->mem_start; p < c->mem_end; p++)
        *p = 0;

    t->sp = frame_init((uint32_t)c->mem_end, c->entry, t->faults);
    t->state = T_READY;   /* set last: the scheduler may pick it as soon as this is visible */
}

/* ------------------------------------------------------------------------- */
/* MPU                                                                       */
/* ------------------------------------------------------------------------- */

/* Region 0: all of flash, read-only + executable for everyone.
 * Region 1: the running partition's RAM block, read/write, never executable.
 * Everything else: unprivileged code faults, privileged code (kernel) uses the
 * default map thanks to PRIVDEFENA. */
static void mpu_init(void)
{
    if ((MPU_TYPE >> 8 & 0xFF) < 2)
        panic("MPU missing or too few regions", MPU_TYPE, 0);

    MPU_CTRL = 0;

    MPU_RNR = 0;
    MPU_RBAR = BOARD_FLASH_BASE;
    MPU_RASR = MPU_RASR_AP_RO | MPU_RASR_C | MPU_RASR_SIZE(BOARD_FLASH_LOG2) | MPU_RASR_ENABLE;

    MPU_RNR = 1;
    MPU_RASR = 0;   /* filled in at each context switch */

    MPU_CTRL = MPU_CTRL_ENABLE | MPU_CTRL_PRIVDEFENA;
    dsb();
    isb();
}

static void mpu_map_partition(const struct partition_cfg *c)
{
    MPU_RNR = 1;
    if (!c) {
        MPU_RASR = 0;
        return;
    }
    uint32_t size = (uint32_t)(c->mem_end - c->mem_start);
    MPU_RBAR = (uint32_t)c->mem_start;
    MPU_RASR = MPU_RASR_XN | MPU_RASR_AP_FULL | MPU_RASR_C | MPU_RASR_B | MPU_RASR_S |
               MPU_RASR_SIZE(log2_exact(size)) | MPU_RASR_ENABLE;
}

/* ------------------------------------------------------------------------- */
/* Scheduler and context switch                                              */
/* ------------------------------------------------------------------------- */

/* Called from PendSV with interrupts masked. Saves the old task's PSP, picks the
 * next task, reprograms the MPU and privilege level, returns the new PSP. */
__attribute__((used)) uint32_t kernel_schedule(uint32_t old_sp)
{
    uint32_t t0 = BOARD_HAS_DWT ? DWT_CYCCNT : 0;

    if (current >= 0 && tcbs[current].state != T_FAULTED)
        tcbs[current].sp = old_sp;

    /* round robin over partitions, starting after the current one */
    unsigned base = (current < 1) ? 0 : (unsigned)current;
    int next = IDLE;
    for (unsigned k = 1; k <= nparts; k++) {
        unsigned cand = (base + k - 1) % nparts + 1;
        if (tcbs[cand].state == T_READY) {
            next = (int)cand;
            break;
        }
    }

    struct tcb *t = &tcbs[next];
    mpu_map_partition(t->cfg);
    set_control(t->privileged ? 0u : 1u);   /* CONTROL.nPRIV for thread mode */
    dsb();
    isb();

    if (next != current)
        ctx_switches++;
    current = next;
    slice_left = SLICE_TICKS;

    if (BOARD_HAS_DWT) {
        uint32_t dt = DWT_CYCCNT - t0;
        if (dt < sched_cycles_min) sched_cycles_min = dt;
        if (dt > sched_cycles_max) sched_cycles_max = dt;
    }
    return t->sp;
}

/* Hardware has already pushed R0-R3, R12, LR, PC, xPSR onto the task's PSP.
 * We push R4-R11, swap stacks, pop R4-R11 of the next task, and return. */
__attribute__((naked)) void PendSV_Handler(void)
{
    __asm volatile(
        "mrs    r0, psp            \n"
        "stmdb  r0!, {r4-r11}      \n"
        "cpsid  i                  \n"
        "push   {r3, lr}           \n"   /* keep EXC_RETURN; r3 keeps MSP 8-byte aligned */
        "bl     kernel_schedule    \n"
        "pop    {r3, lr}           \n"
        "cpsie  i                  \n"
        "ldmia  r0!, {r4-r11}      \n"
        "msr    psp, r0            \n"
        "bx     lr                 \n");
}

void SysTick_Handler(void)
{
    ticks++;
    int need_switch = 0;

    for (unsigned i = 1; i <= nparts; i++) {
        struct tcb *t = &tcbs[i];
        if (t->state == T_BLOCKED && (int32_t)(ticks - t->wake_tick) >= 0) {
            t->state = T_READY;
            need_switch = 1;
        } else if (t->state == T_FAULTED && (int32_t)(ticks - t->restart_tick) >= 0) {
            kprintf("[kernel] restarting partition %s (restart #%u)\n", t->cfg->name, t->faults);
            partition_start(i);
            need_switch = 1;
        }
    }

    if (current == IDLE) {
        if (need_switch)
            pend_switch();
    } else if (--slice_left == 0) {
        pend_switch();
    }
}

/* ------------------------------------------------------------------------- */
/* System calls                                                              */
/* ------------------------------------------------------------------------- */

/* Is [addr, addr+len) something the calling partition is allowed to read?
 * Must match what the MPU would allow, or the kernel becomes a confused deputy
 * that reads other partitions' memory on their behalf. */
static int user_readable(const struct partition_cfg *c, uint32_t addr, uint32_t len)
{
    uint32_t end = addr + len;
    if (end < addr)
        return 0;   /* wrapped */
    if (addr >= (uint32_t)c->mem_start && end <= (uint32_t)c->mem_end)
        return 1;
    uint32_t fbase = BOARD_FLASH_BASE, fend = BOARD_FLASH_BASE + (1u << BOARD_FLASH_LOG2);
    return addr >= fbase && end <= fend;
}

static int32_t sys_puts_impl(struct tcb *t, uint32_t addr)
{
    char buf[PUTS_MAX + 1];
    unsigned n = 0;

    /* copy into kernel memory first, checking every byte, then print the copy */
    for (; n < PUTS_MAX; n++) {
        if (!user_readable(t->cfg, addr + n, 1)) {
            kprintf("[kernel] %s: sys_puts rejected pointer %p\n", t->cfg->name, addr + n);
            return E_FAULT;
        }
        buf[n] = *(const char *)(addr + n);
        if (buf[n] == '\0')
            break;
    }
    buf[n] = '\0';
    kprintf("[%s] %s\n", t->cfg->name, buf);
    return E_OK;
}

/* frame points at the caller's hardware-stacked R0..xPSR. */
__attribute__((used)) void svc_dispatch(uint32_t *frame)
{
    /* The SVC number is the low byte of the 16-bit SVC instruction just before the return PC. */
    uint8_t num = ((const uint8_t *)frame[6])[-2];
    struct tcb *t = &tcbs[current];
    int32_t ret = E_OK;

    switch (num) {
    case SYS_YIELD:
        pend_switch();
        break;
    case SYS_SLEEP:
        t->wake_tick = ticks + frame[0];
        t->state = T_BLOCKED;
        pend_switch();
        break;
    case SYS_LED:
        if (frame[0] >= 32 || !(t->cfg->led_mask & (1u << frame[0])))
            ret = E_PERM;
        else
            board_led_set(frame[0], (int)frame[1]);
        break;
    case SYS_PUTS:
        ret = sys_puts_impl(t, frame[0]);
        break;
    case SYS_EXIT:
        kprintf("[kernel] partition %s exited\n", t->cfg->name);
        t->state = T_STOPPED;
        pend_switch();
        break;
    case SYS_TICKS:
        ret = (int32_t)ticks;
        break;
    default:
        ret = E_NOSYS;
        break;
    }
    frame[0] = (uint32_t)ret;   /* becomes r0 in the caller after exception return */
}

__attribute__((naked)) void SVC_Handler(void)
{
    __asm volatile(
        "tst    lr, #4             \n"   /* EXC_RETURN bit 2: which stack holds the frame? */
        "ite    eq                 \n"
        "mrseq  r0, msp            \n"
        "mrsne  r0, psp            \n"
        "b      svc_dispatch       \n");
}

/* ------------------------------------------------------------------------- */
/* Fault handling                                                            */
/* ------------------------------------------------------------------------- */

static const char *const fault_names[] = {"HardFault", "MemManage", "BusFault", "UsageFault"};

__attribute__((used)) void fault_dispatch(uint32_t *frame, uint32_t exc_return, uint32_t kind)
{
    uint32_t cfsr = SCB_CFSR;
    uint32_t mmfar = SCB_MMFAR;
    uint32_t bfar = SCB_BFAR;
    int from_thread = (exc_return & 8u) != 0;
    int frame_valid = !(cfsr & CFSR_STKERR_ANY);

    /* A fault in the kernel itself (or the idle thread) is a kernel bug: stop. */
    if (kind == 0 || !from_thread || current <= 0 || tcbs[current].privileged) {
        kprintf("\n[kernel] PANIC: %s in kernel\n", fault_names[kind]);
        kprintf("  CFSR=%p HFSR=%p MMFAR=%p BFAR=%p\n", cfsr, SCB_HFSR, mmfar, bfar);
        if (frame_valid)
            kprintf("  PC=%p LR=%p\n", frame[6], frame[5]);
        panic("unrecoverable fault", cfsr, kind);
    }

    struct tcb *t = &tcbs[current];
    kprintf("[kernel] %s in partition %s:", fault_names[kind], t->cfg->name);
    if (kind == 1 && (cfsr & CFSR_MMARVALID))
        kprintf(" %s %p", (cfsr & CFSR_IACCVIOL) ? "fetch" : "access to", mmfar);
    if (frame_valid)
        kprintf(" pc=%p", frame[6]);
    kprintf(" cfsr=%p\n", cfsr);
    kprintf("[kernel] partition %s stopped; restart in %u ms. Other partitions unaffected.\n",
            t->cfg->name, RESTART_DELAY_MS);

    SCB_CFSR = cfsr;   /* write-1-to-clear */

    t->state = T_FAULTED;
    t->faults++;
    t->restart_tick = ticks + RESTART_DELAY_MS;

    /* PendSV will run next (tail-chained) and push R4-R11 onto the current PSP.
     * The faulting PSP might be bad (e.g. stack overflow), so park it somewhere safe. */
    __asm volatile("msr psp, %0" ::"r"(&dead_psp[32]) : "memory");
    pend_switch();
}

#define FAULT_ENTRY(name, kind)                       \
    __attribute__((naked)) void name(void)            \
    {                                                 \
        __asm volatile("tst    lr, #4      \n"        \
                       "ite    eq          \n"        \
                       "mrseq  r0, msp     \n"        \
                       "mrsne  r0, psp     \n"        \
                       "mov    r1, lr      \n"        \
                       "movs   r2, #" #kind "\n"      \
                       "b      fault_dispatch\n");    \
    }

FAULT_ENTRY(HardFault_Handler, 0)
FAULT_ENTRY(MemManage_Handler, 1)
FAULT_ENTRY(BusFault_Handler, 2)
FAULT_ENTRY(UsageFault_Handler, 3)

static void panic(const char *why, uint32_t a, uint32_t b)
{
    __asm volatile("cpsid i");
    kprintf("[kernel] halted: %s (%p, %p)\n", why, a, b);
    for (unsigned i = 0; i < 4; i++)
        board_led_set(i, 1);
    for (;;) {
    }
}

/* ------------------------------------------------------------------------- */
/* Idle thread (privileged, part of the kernel)                              */
/* ------------------------------------------------------------------------- */

static void report(void)
{
    kprintf("[kernel] t=%u ms, %u context switches", ticks, ctx_switches);
    if (BOARD_HAS_DWT)
        kprintf(", scheduler %u..%u cycles", sched_cycles_min, sched_cycles_max);
    kprintf("\n");
    for (unsigned i = 1; i <= nparts; i++)
        kprintf("         partition %s: faults=%u\n", tcbs[i].cfg->name, tcbs[i].faults);
}

static void idle_main(uint32_t unused)
{
    (void)unused;
    uint32_t next_report = REPORT_PERIOD_MS;
    for (;;) {
        if ((int32_t)(ticks - next_report) >= 0) {
            next_report += REPORT_PERIOD_MS;
            report();
        }
        __asm volatile("wfi");   /* sleep until the next interrupt */
    }
}

/* ------------------------------------------------------------------------- */
/* Boot                                                                      */
/* ------------------------------------------------------------------------- */

void kernel_start(void)
{
    kprintf("\n[kernel] booting on %s\n", BOARD_NAME);

    tcbs[IDLE].privileged = 1;
    tcbs[IDLE].cfg = 0;
    tcbs[IDLE].sp = frame_init((uint32_t)&idle_stack[256], idle_main, 0);
    tcbs[IDLE].state = T_READY;

    nparts = g_num_partitions;
    if (nparts > MAX_PARTITIONS)
        panic("too many partitions", nparts, MAX_PARTITIONS);

    for (unsigned i = 1; i <= nparts; i++) {
        const struct partition_cfg *c = &g_partitions[i - 1];
        uint32_t base = (uint32_t)c->mem_start, size = (uint32_t)(c->mem_end - c->mem_start);
        unsigned l2 = log2_exact(size);
        if (l2 < 5 || (base & (size - 1)))
            panic("partition memory must be a power of two >= 32 and aligned to its size", base, size);
        tcbs[i].cfg = c;
        partition_start(i);
        kprintf("[kernel] partition %s: RAM %p-%p (%u bytes), LEDs 0x%x\n",
                c->name, base, (uint32_t)c->mem_end, size, c->led_mask);
    }

    mpu_init();
    SCB_SHCSR |= SHCSR_MEMFAULTENA | SHCSR_BUSFAULTENA | SHCSR_USGFAULTENA;
    SCB_CCR |= CCR_DIV_0_TRP;

    SCB_SHPR3 = (0x80u << 24) | (0xFFu << 16);   /* SysTick 0x80, PendSV 0xFF */

    if (BOARD_HAS_DWT) {
        DEMCR |= DEMCR_TRCENA;
        DWT_CYCCNT = 0;
        DWT_CTRL |= 1u;
    }

    SYST_RVR = BOARD_CPU_HZ / TICK_HZ - 1;
    SYST_CVR = 0;
    SYST_CSR = SYST_CSR_CLKSOURCE | SYST_CSR_TICKINT | SYST_CSR_ENABLE;

    kprintf("[kernel] MPU on, SysTick %u Hz, starting partitions\n\n", TICK_HZ);

    /* First switch: move thread mode onto a throwaway PSP, pend PendSV, unmask.
     * PendSV saves a meaningless context there (ignored because current == -1)
     * and "returns" into the first task. We never come back here. */
    __asm volatile("cpsid i" ::: "memory");
    pend_switch();
    __asm volatile(
        "msr    psp, %0     \n"
        "movs   r0, #2      \n"   /* CONTROL.SPSEL = 1: thread mode uses PSP */
        "msr    control, r0 \n"
        "isb                \n"
        "cpsie  i           \n"
        "1: b   1b          \n" ::"r"(&boot_psp[32])
        : "r0", "memory");
    __builtin_unreachable();
}
