#ifndef ARC_CONSOLE_H
#define ARC_CONSOLE_H
#include <arc/compiler.h>
#include <stdarg.h>
void arc_console_putc(char c);
int  arc_kvprintf(const char *fmt, va_list ap);
int  arc_kprintf(const char *fmt, ...) ARC_PRINTF(1, 2);
#endif /* ARC_CONSOLE_H */
