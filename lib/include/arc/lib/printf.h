#ifndef ARC_LIB_PRINTF_H
#define ARC_LIB_PRINTF_H
#include <arc/compiler.h>
#include <stdarg.h>
#include <stddef.h>
typedef void (*arc_putc_fn)(char c, void *ctx);
/* Streaming formatter: no buffers, no allocation. Returns characters produced.
*/
int arc_vformat(arc_putc_fn put, void *ctx, const char *fmt, va_list ap);
int arc_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int arc_snprintf(char *buf, size_t size, const char *fmt, ...) ARC_PRINTF(3, 4);
#endif /* ARC_LIB_PRINTF_H */
