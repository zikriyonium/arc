#ifndef ARC_KLOG_H
#define ARC_KLOG_H
#include <arc/compiler.h>
typedef enum {
    ARC_LOG_NONE  = 0,
    ARC_LOG_ERROR = 1,
    ARC_LOG_WARN  = 2,
    ARC_LOG_INFO  = 3,
    ARC_LOG_DEBUG = 4
} arc_log_level_t;
#ifndef ARC_LOG_COMPILE_LEVEL
#define ARC_LOG_COMPILE_LEVEL ARC_LOG_DEBUG
#endif
void arc_klog_set_level(arc_log_level_t level);
void arc_klog(arc_log_level_t level, const char *tag, const char *fmt, ...) ARC_PRINTF(3, 4);
#define ARC_LOGE(tag, ...) do { if (ARC_LOG_COMPILE_LEVEL >= ARC_LOG_ERROR) arc_klog(ARC_LOG_ERROR, tag, __VA_ARGS__); } while (0)
#define ARC_LOGW(tag, ...) do { if (ARC_LOG_COMPILE_LEVEL >= ARC_LOG_WARN) arc_klog(ARC_LOG_WARN,  tag, __VA_ARGS__); } while (0)
#define ARC_LOGI(tag, ...) do { if (ARC_LOG_COMPILE_LEVEL >= ARC_LOG_INFO) arc_klog(ARC_LOG_INFO,  tag, __VA_ARGS__); } while (0)
#define ARC_LOGD(tag, ...) do { if (ARC_LOG_COMPILE_LEVEL >= ARC_LOG_DEBUG) arc_klog(ARC_LOG_DEBUG, tag, __VA_ARGS__); } while (0)
#endif /* ARC_KLOG_H */
