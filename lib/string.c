/*
 * Freestanding string/memory primitives. The compiler may emit calls to
 * memcpy/memmove/memset/memcmp on its own, so loop-idiom recognition is
 * disabled here to avoid self-recursion.
 */
#include <arc/compiler.h>
#include <arc/lib/string.h>
#include <stdint.h>
#define WORD_MASK (sizeof(uint32_t) - 1u)
ARC_NO_LOOP_IDIOMS
void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    if ((((uintptr_t)d | (uintptr_t)s) & WORD_MASK) == 0u) {
        uint32_t *dw = (uint32_t *)(void *)d;
        const uint32_t *sw = (const uint32_t *)(const void *)s;
        while (n >= sizeof(uint32_t)) {
            *dw++ = *sw++;
            n -= sizeof(uint32_t);
        }
        d = (uint8_t *)dw;
        s = (const uint8_t *)sw;
    }
    while (n-- > 0u) {
        *d++ = *s++;
    }
    return dst;
}
ARC_NO_LOOP_IDIOMS
void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    if (d == s || n == 0u) {
        return dst;
    }
    if (d < s || d >= s + n) {
        return memcpy(dst, src, n);
    }
    d += n;
    s += n;
    while (n-- > 0u) {
        *--d = *--s;
    }
    return dst;
}
ARC_NO_LOOP_IDIOMS
void *memset(void *dst, int c, size_t n)
{
    uint8_t *d = dst;
    uint8_t b = (uint8_t)c;
    while (n > 0u && (((uintptr_t)d) & WORD_MASK) != 0u) {
        *d++ = b;
        n--;
    }
    if (n >= sizeof(uint32_t)) {
        uint32_t w = (uint32_t)b * 0x01010101u;
        uint32_t *dw = (uint32_t *)(void *)d;
        while (n >= sizeof(uint32_t)) {
            *dw++ = w;
            n -= sizeof(uint32_t);
        }
        d = (uint8_t *)dw;
    }
    while (n-- > 0u) {
        *d++ = b;
    }
    return dst;
}
ARC_NO_LOOP_IDIOMS
int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *pa = a;
    const uint8_t *pb = b;
    while (n-- > 0u) {
        if (*pa != *pb) {
            return (int)*pa - (int)*pb;
        }
        pa++;
        pb++;
    }
    return 0;
}
ARC_NO_LOOP_IDIOMS
size_t strnlen(const char *s, size_t max)
{
    size_t n = 0u;
    while (n < max && s[n] != '\0') {
        n++;
    }
    return n;
}
ARC_NO_LOOP_IDIOMS
size_t strlen(const char *s)
{
    size_t n = 0u;
    while (s[n] != '\0') {
        n++;
    }
    return n;
}
int strcmp(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}
int strncmp(const char *a, const char *b, size_t n)
{
    while (n > 0u && *a != '\0' && *a == *b) {
        a++;
        b++;
        n--;
    }
    if (n == 0u) {
        return 0;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

const char *strstr_(const char *hay, const char *needle)
{
    size_t n = strlen(needle);

    if (n == 0u) {
        return hay;
    }
    for (; *hay != '\0'; hay++) {
        if (strncmp(hay, needle, n) == 0) {
            return hay;
        }
    }
    return NULL;
}
