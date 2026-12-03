#ifndef ARC_SOC_FLASH_H
#define ARC_SOC_FLASH_H
#include <arc/types.h>
/*
 * Read from SPI flash using the chip ROM driver (boot stage only; no cache or
 * flash mapping required). offset, dst and len must all be 4-byte aligned.
 */
arc_status_t arc_soc_flash_read(uint32_t offset, void *dst, size_t len);
#endif /* ARC_SOC_FLASH_H */
