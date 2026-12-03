/*
 * Freestanding, allocation-free printf engine.
 * Supports: %c %s %d %i %u %x %X %o %p %%, flags "-0+ #", width, .precision,
 * '*' for width/precision, and length modifiers hh h l ll z t j.
 * Floating point is intentionally not supported.
 */
#include <arc/lib/printf.h>
#include <arc/lib/string.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
typedef enum { LEN_INT, LEN_CHAR, LEN_SHORT, LEN_LONG, LEN_LL, LEN_SIZE, LEN_PTRDIFF, LEN_MAX } len_t;
typedef struct {
    bool left, zero, plus, space, alt;
    int width;
    int prec; /* -1 = unspecified */
} spec_t;
typedef struct {
    arc_putc_fn put;
    void *ctx;
    int count;
} sink_t;
static void sink_putc(sink_t *s, char c)
{
    s->put(c, s->ctx);
    if (s->count < INT_MAX) {
        s->count++;
    }
}
static void sink_pad(sink_t *s, char c, int n)
{
    while (n-- > 0) {
        sink_putc(s, c);
    }
}
static size_t utoa_rev(char *buf, unsigned long long v, unsigned base, bool upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    size_t n = 0u;
    if (v <= UINT32_MAX) {
        uint32_t w = (uint32_t)v;
        do {
            buf[n++] = digits[w % base];
            w /= base;
        } while (w != 0u);
    } else {
        do {
            buf[n++] = digits[(unsigned)(v % base)];
            v /= base;
        } while (v != 0ull);
    }
    return n;
}
static void emit_number(sink_t *s, const spec_t *sp, unsigned long long mag, bool neg,
                        unsigned base, bool upper, bool force_0x)
{
    char tmp[24];
    char prefix[3];
    size_t np = 0u;
    size_t nd = (mag == 0ull && sp->prec == 0) ? 0u : utoa_rev(tmp, mag, base, upper);
    if (neg) {
        prefix[np++] = '-';
    } else if (sp->plus) {
        prefix[np++] = '+';
    } else if (sp->space) {
        prefix[np++] = ' ';
    }
    if (base == 16u && (force_0x || (sp->alt && mag != 0ull))) {
        prefix[np++] = '0';
        prefix[np++] = upper ? 'X' : 'x';
    }
    int zeros = 0;
    if (sp->prec >= 0 && (size_t)sp->prec > nd) {
        zeros = sp->prec - (int)nd;
    }
    int total = (int)np + zeros + (int)nd;
    int pad = sp->width > total ? sp->width - total : 0;
    bool zero_pad = sp->zero && !sp->left && sp->prec < 0;
    if (!sp->left && !zero_pad) {
        sink_pad(s, ' ', pad);
    }
    for (size_t i = 0u; i < np; i++) {
        sink_putc(s, prefix[i]);
    }
    if (zero_pad) {
        sink_pad(s, '0', pad);
    }
    sink_pad(s, '0', zeros);
    while (nd > 0u) {
        sink_putc(s, tmp[--nd]);
    }
    if (sp->left) {
        sink_pad(s, ' ', pad);
    }
}
static int parse_int(const char **p)
{
    int v = 0;
    while (**p >= '0' && **p <= '9') {
        if (v < 100000) {
            v = v * 10 + (**p - '0');
        }
        (*p)++;
    }
    return v;
}
int arc_vformat(arc_putc_fn put, void *ctx, const char *fmt, va_list ap)
{
    sink_t s = { put, ctx, 0 };
    while (*fmt != '\0') {
        if (*fmt != '%') {
            sink_putc(&s, *fmt++);
            continue;
        }
        fmt++;
        spec_t sp = { false, false, false, false, false, 0, -1 };
        for (bool more = true; more;) {
            switch (*fmt) {
            case '-': sp.left = true;  fmt++; break;
            case '0': sp.zero = true;  fmt++; break;
            case '+': sp.plus = true;  fmt++; break;
            case ' ': sp.space = true; fmt++; break;
            case '#': sp.alt = true;   fmt++; break;
            default:  more = false;    break;
            }
        }
        if (*fmt == '*') {
            int w = va_arg(ap, int);
            if (w < 0) {
                sp.left = true;
                w = -w;
            }
            sp.width = w;
            fmt++;
        } else {
            sp.width = parse_int(&fmt);
        }
        if (*fmt == '.') {
            fmt++;
            if (*fmt == '*') {
                int p = va_arg(ap, int);
                sp.prec = p < 0 ? -1 : p;
                fmt++;
            } else {
                sp.prec = parse_int(&fmt);
            }
        }
        len_t len = LEN_INT;
        switch (*fmt) {
        case 'h': fmt++; if (*fmt == 'h') { fmt++; len = LEN_CHAR; } else { len = LEN_SHORT; } break;
        case 'l': fmt++; if (*fmt == 'l') { fmt++; len = LEN_LL; } else { len = LEN_LONG; } break;
        case 'z': fmt++; len = LEN_SIZE; break;
        case 't': fmt++; len = LEN_PTRDIFF; break;
        case 'j': fmt++; len = LEN_MAX; break;
        default: break;
        }
        char c = *fmt;
        if (c == '\0') {
            break;
        }
        fmt++;
        switch (c) {
        case 'd':
        case 'i': {
            long long sv;
            switch (len) {
            case LEN_LL:
            case LEN_MAX:     sv = va_arg(ap, long long); break;
            case LEN_LONG:    sv = va_arg(ap, long); break;
            case LEN_SIZE:
            case LEN_PTRDIFF: sv = va_arg(ap, ptrdiff_t); break;
            case LEN_SHORT:   sv = (short)va_arg(ap, int); break;
            case LEN_CHAR:    sv = (signed char)va_arg(ap, int); break;
            default:          sv = va_arg(ap, int); break;
            }
            bool neg = sv < 0;
            unsigned long long mag = neg ? (0ull - (unsigned long long)sv) : (unsigned long long)sv;
            emit_number(&s, &sp, mag, neg, 10u, false, false);
            break;
        }
        case 'u':
        case 'x':
        case 'X':
        case 'o': {
            unsigned long long uv;
            switch (len) {
            case LEN_LL:
            case LEN_MAX:     uv = va_arg(ap, unsigned long long); break;
            case LEN_LONG:    uv = va_arg(ap, unsigned long); break;
            case LEN_SIZE:
            case LEN_PTRDIFF: uv = va_arg(ap, size_t); break;
            case LEN_SHORT:   uv = (unsigned short)va_arg(ap, unsigned int);
break;
            case LEN_CHAR:    uv = (unsigned char)va_arg(ap, unsigned int);
break;
            default:          uv = va_arg(ap, unsigned int); break;
            }
            unsigned base = (c == 'u') ? 10u : (c == 'o') ? 8u : 16u;
            emit_number(&s, &sp, uv, false, base, c == 'X', false);
            break;
        }
        case 'p': {
            spec_t ps = sp;
            ps.prec = 8;
            ps.zero = false;
            emit_number(&s, &ps, (unsigned long long)(uintptr_t)va_arg(ap, void *), false, 16u, false, true);
            break;
        }
        case 'c': {
            int pad = sp.width > 1 ? sp.width - 1 : 0;
            if (!sp.left) {
                sink_pad(&s, ' ', pad);
            }
            sink_putc(&s, (char)va_arg(ap, int));
            if (sp.left) {
                sink_pad(&s, ' ', pad);
            }
            break;
        }
        case 's': {
            const char *str = va_arg(ap, const char *);
            if (str == NULL) {
                str = "(null)";
            }
            size_t n = (sp.prec >= 0) ? strnlen(str, (size_t)sp.prec) : strlen(str);
            int pad = sp.width > (int)n ? sp.width - (int)n : 0;
            if (!sp.left) {
                sink_pad(&s, ' ', pad);
            }
            for (size_t i = 0u; i < n; i++) {
                sink_putc(&s, str[i]);
            }
            if (sp.left) {
                sink_pad(&s, ' ', pad);
            }
            break;
        }
        case '%':
            sink_putc(&s, '%');
            break;
        default:
            sink_putc(&s, '%');
            sink_putc(&s, c);
            break;
        }
    }
    return s.count;
}
typedef struct {
    char *buf;
    size_t size;
    size_t pos;
} snprintf_ctx_t;
static void snprintf_put(char c, void *ctx)
{
    snprintf_ctx_t *sc = ctx;
    if (sc->size > 0u && sc->pos + 1u < sc->size) {
        sc->buf[sc->pos] = c;
    }
    sc->pos++;
}
int arc_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    snprintf_ctx_t sc = { buf, size, 0u };
    int n = arc_vformat(snprintf_put, &sc, fmt, ap);
    if (size > 0u) {
        buf[sc.pos < size ? sc.pos : size - 1u] = '\0';
    }
    return n;
}
int arc_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = arc_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
