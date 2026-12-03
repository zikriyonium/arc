/*
 * ESP32 GPIO through the IO_MUX and the simple GPIO registers. Pins are routed to the plain
 * GPIO function; peripheral routing (GPIO matrix) is left to the drivers that need it.
 */
#include <arc/gpio.h>
#include <arc/soc/regs.h>
#define GPIO_BASE            0x3FF44000u
#define GPIO_OUT_W1TS        (GPIO_BASE + 0x08u)
#define GPIO_OUT_W1TC        (GPIO_BASE + 0x0Cu)
#define GPIO_OUT1_W1TS       (GPIO_BASE + 0x14u)
#define GPIO_OUT1_W1TC       (GPIO_BASE + 0x18u)
#define GPIO_ENABLE_W1TS     (GPIO_BASE + 0x24u)
#define GPIO_ENABLE_W1TC     (GPIO_BASE + 0x28u)
#define GPIO_ENABLE1_W1TS    (GPIO_BASE + 0x30u)
#define GPIO_ENABLE1_W1TC    (GPIO_BASE + 0x34u)
#define GPIO_IN              (GPIO_BASE + 0x3Cu)
#define GPIO_IN1             (GPIO_BASE + 0x40u)
#define GPIO_FUNC_OUT_SEL(n) (GPIO_BASE + 0x530u + 4u * (n))
#define GPIO_SIG_SIMPLE_OUT  0x100u            /* "this pad is driven by GPIO_OUT" */
#define IO_MUX_BASE          0x3FF49000u
#define MUX_MCU_SEL_SHIFT    12u
#define MUX_MCU_SEL_MASK     (7u << MUX_MCU_SEL_SHIFT)
#define MUX_FUN_IE           (1u << 9)
#define MUX_FUN_WPU          (1u << 8)
#define MUX_FUN_WPD          (1u << 7)
#define MUX_FUNC_GPIO        2u
#define PIN_MAX              40u
#define PIN_NONE             0xFFu
/* IO_MUX register offset per GPIO; PIN_NONE = does not exist or is reserved
for flash/console. */
static const uint8_t k_mux_off[PIN_MAX] = {
    0x44, PIN_NONE, 0x40, PIN_NONE, 0x48, 0x6C, PIN_NONE, PIN_NONE, PIN_NONE, PIN_NONE,   /* 0-9: 1,3 console, 6-9 flash */
    PIN_NONE, PIN_NONE, 0x34, 0x38, 0x30, 0x3C, 0x4C, 0x50, 0x70, 0x74,
/* 10-19: 10,11 flash */
    PIN_NONE, 0x7C, 0x80, 0x8C, PIN_NONE, 0x24, 0x28, 0x2C, PIN_NONE, PIN_NONE,
/* 20-29 */
    PIN_NONE, PIN_NONE, 0x1C, 0x20, 0x14, 0x18, 0x04, 0x08, 0x0C, 0x10,
/* 30-39 */
};
static bool pin_ok(uint32_t pin)
{
    return pin < PIN_MAX && k_mux_off[pin] != PIN_NONE;
}
/* Pins configured as open-drain: write(1) releases the line instead of driving it high. */
static uint64_t g_open_drain;
static void drive(uint32_t pin, bool out_level, bool enable)
{
    uint32_t bit = (pin < 32u) ? (1u << pin) : (1u << (pin - 32u));
    uintptr_t set = (pin < 32u) ? GPIO_OUT_W1TS : GPIO_OUT1_W1TS;
    uintptr_t clr = (pin < 32u) ? GPIO_OUT_W1TC : GPIO_OUT1_W1TC;
    uintptr_t en_set = (pin < 32u) ? GPIO_ENABLE_W1TS : GPIO_ENABLE1_W1TS;
    uintptr_t en_clr = (pin < 32u) ? GPIO_ENABLE_W1TC : GPIO_ENABLE1_W1TC;
    arc_reg_write(out_level ? set : clr, bit);      /* set the data bit first, then (dis)connect the driver */
    arc_reg_write(enable ? en_set : en_clr, bit);
}
arc_status_t arc_gpio_config(uint32_t pin, arc_gpio_mode_t mode, arc_gpio_pull_t pull)
{
    if (!pin_ok(pin)) {
        return ARC_E_INVAL;
    }
    bool input_only = pin >= 34u;
    if (input_only && (mode != ARC_GPIO_INPUT || pull != ARC_GPIO_PULL_NONE)) {
        return ARC_E_INVAL;                    /* pins 34-39 cannot drive and have no pull resistors */
    }
    uintptr_t mux = IO_MUX_BASE + k_mux_off[pin];
    uint32_t v = arc_reg_read(mux);
    v &= ~(MUX_MCU_SEL_MASK | MUX_FUN_WPU | MUX_FUN_WPD);
    v |= (MUX_FUNC_GPIO << MUX_MCU_SEL_SHIFT) | MUX_FUN_IE;       /* input buffer always on: read-back works */
    if (pull == ARC_GPIO_PULL_UP) {
        v |= MUX_FUN_WPU;
    } else if (pull == ARC_GPIO_PULL_DOWN) {
        v |= MUX_FUN_WPD;
    }
    arc_reg_write(mux, v);
    uint64_t bit64 = (uint64_t)1 << pin;
    if (mode == ARC_GPIO_OPEN_DRAIN) {
        g_open_drain |= bit64;
    } else {
        g_open_drain &= ~bit64;
    }
    if (mode == ARC_GPIO_INPUT) {
        drive(pin, false, false);
    } else {
        arc_reg_write(GPIO_FUNC_OUT_SEL(pin), GPIO_SIG_SIMPLE_OUT);
        arc_gpio_write(pin, mode == ARC_GPIO_OPEN_DRAIN);          /* OD starts released, push-pull starts low */
    }
    return ARC_OK;
}
void arc_gpio_write(uint32_t pin, bool level)
{
    if (!pin_ok(pin) || pin >= 34u) {
        return;
    }
    if ((g_open_drain >> pin) & 1u) {
        drive(pin, false, !level);                  /* data bit stays 0:
enabled = low, disabled = released */
    } else {
        drive(pin, level, true);
    }
}
bool arc_gpio_read(uint32_t pin)
{
    if (!pin_ok(pin)) {
        return false;
    }
    if (pin < 32u) {
        return ((arc_reg_read(GPIO_IN) >> pin) & 1u) != 0u;
    }
    return ((arc_reg_read(GPIO_IN1) >> (pin - 32u)) & 1u) != 0u;
}
