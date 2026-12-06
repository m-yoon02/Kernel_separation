/* nRF52840: 1 MiB flash, 256 KiB RAM. Assumes no bootloader/SoftDevice (DK flashed over SWD). */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 1024K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 256K
}
INCLUDE common.ld
