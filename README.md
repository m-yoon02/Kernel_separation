# mpu-kernel: a tiny separation kernel for Cortex-M4

A minimal partitioning kernel for the Arm Cortex-M4 (nRF52840), written from the reset vector up, with no vendor SDK or RTOS. Two independent "firmware" partitions share one core. Each one runs unprivileged, on its own stack, inside its own MPU region. When one misbehaves, the kernel stops it, scrubs its memory and restarts it, and the other partition never notices.
<img width="608" height="539" alt="image" src="https://github.com/user-attachments/assets/3d9031b2-e148-489b-b82e-bcb9b0c73701" />

About 4 KB of flash in total.

## What it demonstrates

| Feature | Where |
|---|---|
| Startup code and linker script written by hand (vector table, `.data` copy, `.bss` zero) | `src/startup.c`, `linker/` |
| Preemptive round-robin scheduling: 1 ms SysTick, 10 ms time slices, `sleep()` blocking, idle thread with `WFI` | `kernel.c`: `SysTick_Handler`, `kernel_schedule` |
| Context switch in Thumb-2 assembly (PendSV, PSP per task) | `kernel.c`: `PendSV_Handler` |
| Privilege separation: partitions run unprivileged in thread mode | `CONTROL.nPRIV` set on every switch |
| System-call API via `SVC`, with pointer validation (no confused deputy) and per-partition device rights | `syscall.h`, `kernel.c`: `svc_dispatch` |
| MPU isolation: flash RO/exec, partition RAM RW/XN, everything else denied | `kernel.c`: `mpu_init`, `mpu_map_partition` |
| Fault containment: MemManage, BusFault and UsageFault in a partition cause a stop, a memory scrub and a restart. A fault in the kernel causes a panic | `kernel.c`: `fault_dispatch` |
| Static configuration: partitions, memory and LED rights fixed at build time | `apps.c`: `g_partitions[]` |
| Measurement: code size, context-switch count, scheduler cycle count (DWT, on hardware) | `make size`, periodic report |
| Bring-up on emulation (QEMU) and silicon (nRF52840-DK) from one code base | `board_*.c`, `Makefile` |

## Demo output (QEMU)

```
[kernel] booting on QEMU mps2-an386 (Cortex-M4 @ 25 MHz)
[kernel] partition A: RAM 0x20000800-0x20001000 (2048 bytes), LEDs 0x1
[kernel] partition B: RAM 0x20001000-0x20001800 (2048 bytes), LEDs 0x2
[kernel] MPU on, SysTick 1000 Hz, starting partitions

[A] hello from partition A
[B] started, restart count = 0
[B] kernel refused LED 0 (owned by A)
[kernel] B: sys_puts rejected pointer 0x20000800
[B] kernel refused to read A's memory on my behalf
[B] writing 0xDEADBEEF into partition A's heartbeat counter...
[kernel] MemManage in partition B: access to 0x20000800 pc=0x000009b0 cfsr=0x00000082
[kernel] partition B stopped; restart in 1000 ms. Other partitions unaffected.
[A] heartbeat 4
[kernel] restarting partition B (restart #1)
...
[kernel] t=5000 ms, 54 context switches
         partition A: faults=0
         partition B: faults=2
[A] heartbeat 12
```

A's heartbeat keeps counting (4, 8, 12, ...). B's write was blocked before it reached memory.

`make BOARD=qemu DEMO=overflow run` swaps the rogue write for unbounded recursion. B's stack runs off the bottom of its block, and the first push outside it faults (`cfsr=0x92`, a stacking error) instead of corrupting A's stack.

## Memory map (nRF52840)

```
0x00000000  flash   vector table, kernel + partition code, constants      MPU region 0: RO, exec, all
0x20000000  RAM     kernel .data/.bss, idle stack                          privileged only (PRIVDEFENA)
0x20000800          partition A  [vars ... <- stack]  2 KiB, 2 KiB aligned  MPU region 1 when A runs: RW, XN
0x20001000          partition B  [vars ... <- stack]  2 KiB, 2 KiB aligned  MPU region 1 when B runs: RW, XN
...
0x20040000          top of RAM = initial MSP (kernel/handler stack)
```

The ARMv7-M MPU needs regions that are a power of two in size and aligned to that size. That's why the linker script places each partition in its own `ALIGN(2048)` block, and why `kernel_start` checks this at boot.

## Build

Needs `arm-none-eabi-gcc` and `make`. On macOS: `brew install --cask gcc-arm-embedded`. On Ubuntu: `apt install gcc-arm-none-eabi qemu-system-arm`.

```
make BOARD=qemu run      # emulator; quit with Ctrl-A then X
make                     # nRF52840-DK build -> build/nrf52840dk/kernel.hex
make size                # footprint
make disasm              # annotated disassembly in build/<board>/kernel.lst
```

## Run on the nRF52840-DK

1. Plug the DK in through the J-Link USB port (the short side of the board).
2. Flash it with `make flash` (needs Nordic's `nrfjprog`; the newer `nrfutil device` or J-Link Commander also work with the .hex).
3. Open the serial port at 115200 8N1. On Mac it's something like `/dev/tty.usbmodem*`, so run `screen /dev/tty.usbmodem* 115200`. LED1 blinks for A and LED2 for B. B's LED stops for a second each time it is restarted.

The nRF52840 is a Cortex-M4F, but the kernel is built with `-mfloat-abi=soft`, so the FPU is off and the context switch doesn't need to save FPU registers.

**Not a DK?** Change `led_pins[]` and `UART_TX_PIN` in `board_nrf52840dk.c`. If your board has a USB bootloader instead of a debugger (nRF52840 Dongle, Adafruit Feather, Seeed XIAO), the flash `ORIGIN` in `linker/nrf52840.ld` must move above the bootloader, and you'll need a debug probe for the GDB steps.

### Debugging over SWD with GDB

```
JLinkGDBServer -device nRF52840_xxAA -if SWD -speed 4000      # terminal 1
arm-none-eabi-gdb build/nrf52840dk/kernel.elf                  # terminal 2
(gdb) target remote :2331
(gdb) monitor reset
(gdb) break fault_dispatch
(gdb) continue
(gdb) p/x *(uint32_t*)0xE000ED28       # CFSR
(gdb) p/x *(uint32_t*)0xE000ED34       # MMFAR: the address B tried to write
(gdb) info registers psp
```

To do the same without hardware, run `make BOARD=qemu debug-qemu` and `target remote :1234` in GDB.

## How a context switch works

1. SysTick decrements the time slice. When it runs out (or a task sleeps or yields), the kernel sets PendSV pending.
2. PendSV has the lowest priority, so it runs only once no other handler is active.
3. On entry, the hardware has already pushed R0-R3, R12, LR, PC and xPSR onto the task's PSP.
4. `PendSV_Handler` pushes R4-R11 onto the same stack and passes that PSP to `kernel_schedule`.
5. `kernel_schedule` saves the PSP, picks the next READY task, reprograms MPU region 1 to that task's block, and sets CONTROL.nPRIV. It then returns the new PSP.
6. The handler pops R4-R11 from the new stack, writes PSP, and does `bx lr` with EXC_RETURN 0xFFFFFFFD (return to thread mode, use PSP). The hardware pops the rest, and the new task resumes.

New tasks get a fake frame built by `frame_init` that looks exactly as if they had been interrupted at their first instruction.

## Known limitations and next steps

These are honest gaps, and good to bring up yourself in an interview:

- **UART output is blocking, inside handlers, with interrupts masked.** This adds latency and jitter (ticks can be lost while printing). Fix: a per-partition ring buffer drained by a low-priority context.
- **Round robin with no priorities or time partitioning.** Real separation kernels often use a fixed, cyclic time-partition schedule (ARINC 653-style) for guaranteed timing. That would be a natural next step.
- **Stack and variables share one region.** A partition can overflow its stack into its own variables before it faults. Fix: a separate stack region, with the variables placed above the stack, so overflow faults immediately.
- **No inter-partition communication yet.** The next feature would be a kernel-copied message queue (`sys_send` / `sys_recv`) with a static channel table.
- **FPU off.** Supporting it means lazy stacking plus saving S16-S31 depending on EXC_RETURN bit 4.
- **No tests or CI.** QEMU makes this easy: run headless, grep the UART log for expected lines, and run it in GitHub Actions.
- On ARMv8-M (Cortex-M33) the MPU uses base/limit registers instead of power-of-two regions, which removes the alignment constraint.
