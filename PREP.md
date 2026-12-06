# 3-day plan and interview prep (private, don't commit this file)

## Day 1 (today/tomorrow): understand it and get it running
- [ ] Build and run in QEMU (`make BOARD=qemu run`). Read the output next to `apps.c`.
- [ ] Read `startup.c`, the linker scripts and `board_nrf52840dk.c`. Open `build/nrf52840dk/kernel.map` and find `__part_a_start` and `vector_table`.
- [ ] Flash the DK and get the UART output and LEDs working. If something doesn't work, that's your first bring-up story: write down what broke and how you found it.
- [ ] Put it on GitHub with README.md (not this file).

## Day 2: the core, line by line
- [ ] Step through the first context switch in GDB (QEMU or the DK): break on `PendSV_Handler`, `stepi`, and watch `psp`, `lr` and `control`.
- [ ] Draw the task stack frame from memory (R4-R11, then R0-R3, R12, LR, PC, xPSR).
- [ ] Break on `fault_dispatch` and read CFSR and MMFAR yourself. Decode `0x82` and `0x92` by hand.
- [ ] Make one change yourself so it's partly yours, line for line. Good small ones:
  - add a `sys_toggle_led` or `sys_get_restart_count` syscall
  - add a third partition
  - make B's LED blink faster after each restart

## Day 3: polish and apply
- [ ] Run `make size`, and on the DK note the scheduler cycle numbers from the report. Put both numbers in the README.
- [ ] Optional stretch: an automated QEMU test (run for 6 s, check that "heartbeat 8" and "MemManage in partition B" both appear), plus a GitHub Actions workflow. That ticks off "tests and CI" from the posting.
- [ ] Add the project to your resume and apply.

## Resume bullet (edit to match what you actually ran)

**Partitioning kernel for Arm Cortex-M4 (C, Thumb-2 assembly)**: a bare-metal separation kernel on the nRF52840 with hand-written startup code and linker script, a preemptive scheduler (SysTick/PendSV context switch), and an SVC system-call API with pointer validation. Each partition gets its own MPU region, and faulting partitions are contained and restarted automatically. About 4 KB of flash; brought up on QEMU and real hardware, debugged over SWD with GDB.

Only write "real hardware" and "SWD" once you've actually done them.

## On AI help

The posting explicitly asks for "experience using AI coding tools... with the judgment to review, verify, and debug what they produce in low-level code." So don't hide it. Say you used an AI assistant to scaffold the kernel, then verified it: you stepped through the context switch in GDB, read the fault registers, tested the overflow case, and changed or fixed things yourself. Have one concrete example of something you checked or caught. That answer only works if you really can explain every line, which is what Day 2 is for.

## Questions you should be able to answer cold

1. **What happens between power-on and `main`?** The core loads MSP from address 0 and PC from address 4, which is Reset_Handler. Reset_Handler copies `.data` from flash to RAM, zeroes `.bss`, then calls main.
2. **Why PendSV for the context switch, and why the lowest priority?** So a switch never interrupts another handler. The switch is deferred until all other handlers are done, and it tail-chains efficiently.
3. **Which registers does the hardware save, and which do you save, and why?** Hardware saves R0-R3, R12, LR, PC and xPSR, the caller-saved set under AAPCS, so a C function can be the handler. The kernel saves R4-R11, the callee-saved set, but only when it actually switches tasks.
4. **What is EXC_RETURN and why 0xFFFFFFFD?** It's a magic LR value. Bit 3 means return to thread mode, bit 2 means use PSP, and bit 4 means no FPU frame.
5. **MSP vs PSP?** Handlers and the kernel use MSP. Each task has its own PSP, so a task's stack overflow can't break the kernel's stack.
6. **What does PRIVDEFENA do?** Privileged code that misses every MPU region uses the default memory map. That way the kernel doesn't need regions for itself, and unprivileged code gets only what's explicitly mapped.
7. **Why must partition blocks be power-of-two sized and aligned?** It's a PMSAv7 constraint: the region base must be a multiple of its size. ARMv8-M replaces it with base/limit registers.
8. **Why copy user strings into the kernel and check every byte?** Otherwise a partition could pass a pointer to another partition's memory and make the privileged kernel read it (a confused deputy). The kernel checks against the same rules the MPU enforces.
9. **What if the faulting partition's stack pointer is garbage?** The fault handler parks PSP on a dead scratch stack before PendSV pushes R4-R11. Then it doesn't matter.
10. **Why `dsb` and `isb` after changing the MPU or CONTROL?** To make sure the new settings take effect before the next memory access or instruction fetch.
11. **What's `volatile` for here, and what isn't it for?** It makes the compiler re-read `ticks` and hardware registers. It's not a lock: shared state is protected by masking interrupts (PRIMASK) or by priority design.
12. **Where are the latency and jitter in this kernel?** Mainly blocking UART prints with interrupts masked, a time slice of up to 10 ms before a woken task runs, and the scheduler loop being O(n). See README "Known limitations".
13. **What would you add for real products?** Fixed cyclic time partitioning, IPC, per-partition stack guards, watchdog integration, static analysis (e.g. MISRA, cppcheck) and fuzzing of the syscall interface.
