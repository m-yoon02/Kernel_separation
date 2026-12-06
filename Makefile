# make                 -> build for the nRF52840-DK
# make BOARD=qemu run  -> build and run in QEMU (Ctrl-A then X to quit)
# make flash           -> program the DK with nrfjprog
# make size            -> code/RAM footprint

BOARD ?= nrf52840dk

ifeq ($(BOARD),nrf52840dk)
  BOARD_DEF  = -DBOARD_NRF52840DK
  BOARD_SRC  = src/board_nrf52840dk.c
  LDSCRIPT   = nrf52840.ld
else ifeq ($(BOARD),qemu)
  BOARD_DEF  = -DBOARD_QEMU
  BOARD_SRC  = src/board_qemu.c
  LDSCRIPT   = qemu_mps2.ld
else
  $(error Unknown BOARD '$(BOARD)', use nrf52840dk or qemu)
endif

CROSS  = arm-none-eabi-
CC     = $(CROSS)gcc
OBJCOPY= $(CROSS)objcopy
OBJDUMP= $(CROSS)objdump
SIZE   = $(CROSS)size

BUILD  = build/$(BOARD)
SRCS   = src/startup.c src/kernel.c src/kprintf.c src/apps.c $(BOARD_SRC)
OBJS   = $(SRCS:src/%.c=$(BUILD)/%.o)

CFLAGS = -mcpu=cortex-m4 -mthumb -mfloat-abi=soft \
         -Os -g3 -std=gnu11 -Wall -Wextra \
         -ffreestanding -fno-common -ffunction-sections -fdata-sections \
         $(BOARD_DEF)
ifeq ($(DEMO),overflow)
  CFLAGS += -DDEMO_STACK_OVERFLOW
  BUILD  := $(BUILD)-overflow
endif
LDFLAGS= -nostdlib -Wl,--gc-sections -Llinker -T $(LDSCRIPT) \
         -Wl,-Map=$(BUILD)/kernel.map -Wl,--no-warn-rwx-segments

all: $(BUILD)/kernel.elf $(BUILD)/kernel.hex size

$(BUILD)/%.o: src/%.c src/*.h | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/kernel.elf: $(OBJS) linker/common.ld linker/$(LDSCRIPT)
	$(CC) $(CFLAGS) $(OBJS) $(LDFLAGS) -lgcc -o $@

$(BUILD)/kernel.hex: $(BUILD)/kernel.elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD):
	mkdir -p $@

size: $(BUILD)/kernel.elf
	$(SIZE) $<

disasm: $(BUILD)/kernel.elf
	$(OBJDUMP) -d -S $< > $(BUILD)/kernel.lst
	@echo "wrote $(BUILD)/kernel.lst"

run: $(BUILD)/kernel.elf
	qemu-system-arm -M mps2-an386 -nographic -kernel $<

# Start QEMU halted with a GDB server on :1234, then: arm-none-eabi-gdb build/qemu/kernel.elf -ex "target remote :1234"
debug-qemu: $(BUILD)/kernel.elf
	qemu-system-arm -M mps2-an386 -nographic -kernel $< -S -s

flash: $(BUILD)/kernel.hex
	nrfjprog -f nrf52 --program $< --chiperase --verify --reset

clean:
	rm -rf build

.PHONY: all size disasm run debug-qemu flash clean
