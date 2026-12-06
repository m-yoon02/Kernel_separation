/* QEMU mps2-an386: code SRAM at 0x0, data SRAM at 0x20000000. */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 4096K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 256K
}
INCLUDE common.ld
