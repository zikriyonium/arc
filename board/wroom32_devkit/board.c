#include "board.h"
const char *arc_board_name(void)
{
    return ARC_BOARD_NAME;
}
/* Pin muxing and board power rails are configured here as drivers arrive. */
void arc_board_early_init(void)
{
}
