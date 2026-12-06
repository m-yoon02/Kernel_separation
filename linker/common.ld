/* common.ld - section layout shared by all boards. Each board script defines MEMORY then INCLUDEs this.
 *
 * Partition memory: each partition gets one PART_SIZE block, aligned to PART_SIZE,
 * because an ARMv7-M MPU region must be a power of two in size and aligned to its size.
 * The partition's variables sit at the bottom of the block and its stack grows down from the top.
 */
PART_SIZE  = 2048;
PART_STACK_MIN = 1024;   /* link fails if a partition's variables leave less than this for its stack */

ENTRY(Reset_Handler)

SECTIONS
{
    .isr_vector : { KEEP(*(.isr_vector)) } > FLASH

    .text :
    {
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    .ARM.exidx : { *(.ARM.exidx*) } > FLASH

    _sidata = LOADADDR(.data);
    .data :
    {
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH

    .bss (NOLOAD) :
    {
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    .part_a (NOLOAD) : ALIGN(PART_SIZE)
    {
        __part_a_start = .;
        KEEP(*(.part_a*))
        __part_a_data_end = .;
        . = __part_a_start + PART_SIZE;
        __part_a_end = .;
    } > RAM

    .part_b (NOLOAD) : ALIGN(PART_SIZE)
    {
        __part_b_start = .;
        KEEP(*(.part_b*))
        __part_b_data_end = .;
        . = __part_b_start + PART_SIZE;
        __part_b_end = .;
    } > RAM

    _estack = ORIGIN(RAM) + LENGTH(RAM);

    ASSERT(__part_a_data_end - __part_a_start <= PART_SIZE - PART_STACK_MIN, "partition A: variables leave too little stack")
    ASSERT(__part_b_data_end - __part_b_start <= PART_SIZE - PART_STACK_MIN, "partition B: variables leave too little stack")
    ASSERT(__part_b_end <= _estack - 2048, "not enough RAM left for the kernel's main stack")

    /DISCARD/ : { *(.ARM.attributes) *(.comment) }
}
