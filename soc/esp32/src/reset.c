#include <arc/arch/cpu.h>
#include <arc/soc/regs.h>
#include <arc/soc/soc.h>
arc_reset_reason_t arc_soc_reset_reason(void)
{
    switch (arc_reg_read(ARC_RTCCNTL_RESET_STATE) & ARC_RTCCNTL_RESET_MASK) {
    case 1:  return ARC_RESET_POWERON;
    case 3:
    case 12: return ARC_RESET_SOFTWARE;
    case 5:  return ARC_RESET_DEEPSLEEP;
    case 4:
    case 7:
    case 8:
    case 9:
    case 11:
    case 13:
    case 16: return ARC_RESET_WATCHDOG;
    case 15: return ARC_RESET_BROWNOUT;
    case 14: return ARC_RESET_EXTERNAL;
    case 0:  return ARC_RESET_UNKNOWN;
    default: return ARC_RESET_OTHER;
    }
}
const char *arc_reset_reason_str(arc_reset_reason_t reason)
{
    switch (reason) {
    case ARC_RESET_POWERON:   return "power-on";
    case ARC_RESET_SOFTWARE:  return "software";
    case ARC_RESET_DEEPSLEEP: return "deep-sleep wake";
    case ARC_RESET_WATCHDOG:  return "watchdog";
    case ARC_RESET_BROWNOUT:  return "brown-out";
    case ARC_RESET_EXTERNAL:  return "external";
    case ARC_RESET_OTHER:     return "other";
    default:                  return "unknown";
    }
}
void arc_soc_reset(void)
{
    arc_reg_write(ARC_RTCCNTL_OPTIONS0_REG, ARC_RTCCNTL_SW_SYS_RST);
    arc_arch_halt();
}
