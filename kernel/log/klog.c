#include <arc/console.h>
#include <arc/klog.h>
static volatile arc_log_level_t g_level = ARC_LOG_INFO;
void arc_klog_set_level(arc_log_level_t level)
{
    g_level = level;
}
void arc_klog(arc_log_level_t level, const char *tag, const char *fmt, ...) {
    static const char letters[] = { '-', 'E', 'W', 'I', 'D' };
    va_list ap;
    if (level == ARC_LOG_NONE || level > g_level) {
        return;
    }
    arc_kprintf("%c %s: ", letters[level], tag);
    va_start(ap, fmt);
    (void)arc_kvprintf(fmt, ap);
    va_end(ap);
    arc_console_putc('\n');
}
