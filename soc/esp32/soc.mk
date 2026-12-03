ARCH := xtensa
CROSS_DEFAULT := xtensa-esp32-elf-
CPU_FLAGS := -mlongcalls -mtext-section-literals
LD_TEMPLATE := soc/esp32/ld/esp32.ld.in
SOC_INC := -Isoc/esp32/include
SOC_SRCS := soc/esp32/src/soc_init.c soc/esp32/src/uart.c soc/esp32/src/wdt.c \
            soc/esp32/src/efuse.c soc/esp32/src/reset.c soc/esp32/src/spi_flash_rom.c \
            soc/esp32/src/clock.c soc/esp32/src/gpio.c

# RAM windows. Boot stage runs low; the kernel image is loaded above it
# (keep in sync with boot/boot_config.h).
BOOT_LD_DEFS   := -DIRAM_ORG=0x40080000 -DIRAM_LEN=0x10000 -DDRAM_ORG=0x3FFB0000 -DDRAM_LEN=0x10000 -DSTACK_SIZE=0x3000
KERNEL_LD_DEFS := -DIRAM_ORG=0x40090000 -DIRAM_LEN=0x10000 -DDRAM_ORG=0x3FFC0000 -DDRAM_LEN=0x20000 -DSTACK_SIZE=0x2000
ESPTOOL_CHIP := esp32
FLASH_MODE := dio
FLASH_FREQ := 40m
FLASH_SIZE := 4MB
BOOT_OFFSET := 0x1000
KERNEL_OFFSET := 0x10000
