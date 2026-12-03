#ifndef ARC_GPIO_H
#define ARC_GPIO_H
#include <arc/types.h>
typedef enum {
    ARC_GPIO_INPUT = 0,
    ARC_GPIO_OUTPUT,
    ARC_GPIO_OPEN_DRAIN     /* write(0) drives low, write(1) releases the line (needs a pull-up) */
} arc_gpio_mode_t;
typedef enum {
    ARC_GPIO_PULL_NONE = 0,
    ARC_GPIO_PULL_UP,
    ARC_GPIO_PULL_DOWN
} arc_gpio_pull_t;
/*
 * Pin access. Pin numbers are the chip's GPIO numbers. config() refuses pins that are reserved
 * (flash, console), do not exist, cannot drive (input-only pins) or have no pull resistor.
 * Implemented per SoC (soc/<chip>/src/gpio.c).
 */
arc_status_t arc_gpio_config(uint32_t pin, arc_gpio_mode_t mode, arc_gpio_pull_t pull);
void arc_gpio_write(uint32_t pin, bool level);
bool arc_gpio_read(uint32_t pin);
#endif /* ARC_GPIO_H */
