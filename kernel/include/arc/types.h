#ifndef ARC_TYPES_H
#define ARC_TYPES_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Status codes: 0 = success, negative = failure. */
typedef int32_t arc_status_t;
#define ARC_OK          0
#define ARC_E_INVAL    (-1)
#define ARC_E_NOMEM    (-2)
#define ARC_E_TIMEOUT  (-3)
#define ARC_E_BUSY     (-4)
#define ARC_E_IO       (-5)
#define ARC_E_UNSUPP   (-6)
#endif /* ARC_TYPES_H */
