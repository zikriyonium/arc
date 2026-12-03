#ifndef ARC_COMPILER_H
#define ARC_COMPILER_H
#define ARC_NORETURN          __attribute__((noreturn))
#define ARC_NOINLINE          __attribute__((noinline))
#define ARC_USED              __attribute__((used))
#define ARC_UNUSED            __attribute__((unused))
#define ARC_WEAK              __attribute__((weak))
#define ARC_ALIGNED(n)        __attribute__((aligned(n)))
#define ARC_SECTION(s)        __attribute__((section(s)))
#define ARC_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))
#define ARC_NO_TAIL_CALL      __attribute__((optimize("no-optimize-sibling-calls")))
#define ARC_NO_LOOP_IDIOMS    __attribute__((optimize("no-tree-loop-distribute-patterns")))
#define ARC_ARRAY_SIZE(a)     (sizeof(a) / sizeof((a)[0]))
#define ARC_STATIC_ASSERT(c, m) _Static_assert(c, m)
#define ARC_LIKELY(x)         __builtin_expect(!!(x), 1)
#define ARC_UNLIKELY(x)       __builtin_expect(!!(x), 0)
#endif /* ARC_COMPILER_H */
