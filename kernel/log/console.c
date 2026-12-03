#include <arc/console.h>
#include <arc/lib/printf.h>
#include <arc/soc/soc.h>
void arc_console_putc(char c)
{
    if (c == '\n') {
        arc_soc_putc('\r');
    }
    arc_soc_putc(c);
}
static void console_put(char c, void *ctx)
{
    (void)ctx;
    arc_console_putc(c);
}
int arc_kvprintf(const char *fmt, va_list ap)
{
    return arc_vformat(console_put, NULL, fmt, ap);
}
int arc_kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = arc_kvprintf(fmt, ap);
    va_end(ap);
    return n;
}
