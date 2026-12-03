#include <arc/soc/regs.h>
#include <arc/soc/soc.h>
const char *arc_soc_chip_name(void)
{
    return "ESP32";
}
/* Factory-programmed base MAC (48 bit), stored in eFuse block 0. */
void arc_soc_read_mac(uint8_t mac[6])
{
    uint32_t lo = arc_reg_read(ARC_EFUSE_BLK0_RDATA1);
    uint32_t hi = arc_reg_read(ARC_EFUSE_BLK0_RDATA2) & 0xFFFFu;
    mac[0] = (uint8_t)(hi >> 8);
    mac[1] = (uint8_t)hi;
    mac[2] = (uint8_t)(lo >> 24);
    mac[3] = (uint8_t)(lo >> 16);
    mac[4] = (uint8_t)(lo >> 8);
    mac[5] = (uint8_t)lo;
}
