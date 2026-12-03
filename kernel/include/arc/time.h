#ifndef ARC_TIME_H
#define ARC_TIME_H
#include <arc/types.h>
/* Start (or re-program) the system tick at `hz` ticks per second (10..10000).
*/
arc_status_t arc_tick_init(uint32_t hz);
uint32_t arc_tick_hz(void);
uint64_t arc_tick_count(void);
uint32_t arc_tick_count32(void);        /* low 32 bits; callable from any context */
uint64_t arc_uptime_ms(void);
/* Ticks lost because the tick interrupt was serviced late (counted, never dropped from time). */
uint32_t arc_tick_missed(void);
/* Busy-wait using the CPU cycle counter (works with interrupts off). */
void arc_delay_us(uint32_t us);
#endif /* ARC_TIME_H */
