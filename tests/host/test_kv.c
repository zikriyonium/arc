/*
 * Host test of the KV store on a simulated NOR flash (bits only clear on write, erase sets 0xFF,
 * 4-byte alignment enforced). The power-cut test interrupts EVERY flash operation of a scripted
 * workload (torn writes and torn erases), remounts, and checks that each key holds either its
 * old or its new value - never garbage, never lost.
 */
#include <arc/kv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SECTOR 512u
#define NSEC   3u

static uint8_t g_mem[SECTOR * NSEC];
static long g_ops, g_cut;            /* operation counter; -1 = never cut */
static bool g_dead;
static int g_failures;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s (line %d)\n", m, __LINE__); g_failures++; } } while (0)

static arc_status_t f_read(void *c, uint32_t off, void *dst, size_t n)
{
    (void)c;
    if (off + n > sizeof(g_mem)) { return ARC_E_INVAL; }
    memcpy(dst, g_mem + off, n);
    return ARC_OK;
}

static arc_status_t f_write(void *c, uint32_t off, const void *src, size_t n)
{
    (void)c;
    if (g_dead) { return ARC_E_IO; }
    if ((off & 3u) != 0u || (n & 3u) != 0u || off + n > sizeof(g_mem)) { printf("BAD WRITE off=%u n=%zu\n", off, n); abort(); }
    const uint8_t *s = src;
    size_t done = n;
    if (g_cut >= 0 && g_ops++ == g_cut) {            /* power cut: only part of the data reaches the cells */
        done = (n / 2u) & ~3u;
        g_dead = true;
    }
    for (size_t i = 0; i < done; i++) { g_mem[off + i] &= s[i]; }
    return g_dead ? ARC_E_IO : ARC_OK;
}

static arc_status_t f_erase(void *c, uint32_t sec)
{
    (void)c;
    if (g_dead) { return ARC_E_IO; }
    if (g_cut >= 0 && g_ops++ == g_cut) {            /* torn erase: half erased, half garbage */
        for (uint32_t i = 0; i < SECTOR; i++) { g_mem[sec * SECTOR + i] = (i < SECTOR / 2u) ? 0xFFu : (uint8_t)(i * 37u); }
        g_dead = true;
        return ARC_E_IO;
    }
    memset(g_mem + sec * SECTOR, 0xFF, SECTOR);
    return ARC_OK;
}

static const arc_flash_dev_t g_dev = { SECTOR, NSEC, f_read, f_write, f_erase, NULL };

typedef struct { const char *key; const char *val; } op_t;     /* val NULL = delete */
static const op_t k_ops[] = {
    { "wifi.ssid", "farm-net" }, { "wifi.pass", "s3cr3t" }, { "tower.id", "REOTI-01" },
    { "cal.soil.dry", "3100" }, { "cal.soil.wet", "1200" }, { "wifi.ssid", "farm-net-2" },
    { "wifi.pass", NULL }, { "boot.count", "1" }, { "boot.count", "2" }, { "boot.count", "3" },
    { "log.last", "0123456789012345678901234567890123456789012345678901234567890123456789" },
    { "boot.count", "4" }, { "boot.count", "5" }, { "tower.id", "REOTI-02" }, { "boot.count", "6" },
    { "log.last", "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij" },
    { "boot.count", "7" }, { "wifi.pass", "newpass" }, { "boot.count", "8" }, { "boot.count", "9" },
    { "boot.count", "10" }, { "cal.soil.dry", "3200" }, { "boot.count", "11" }, { "boot.count", "12" },
};
#define NOPS (sizeof(k_ops) / sizeof(k_ops[0]))
static const char *k_keys[] = { "wifi.ssid", "wifi.pass", "tower.id", "cal.soil.dry", "cal.soil.wet", "boot.count", "log.last" };
#define NKEYS (sizeof(k_keys) / sizeof(k_keys[0]))

typedef struct { bool has[NKEYS]; char val[NKEYS][96]; } model_t;

static void model_apply(model_t *m, const op_t *o)
{
    for (size_t k = 0; k < NKEYS; k++) {
        if (strcmp(k_keys[k], o->key) == 0) {
            m->has[k] = o->val != NULL;
            if (o->val != NULL) { strcpy(m->val[k], o->val); }
        }
    }
}

static arc_status_t do_op(arc_kv_t *kv, const op_t *o)
{
    return o->val != NULL ? arc_kv_set(kv, o->key, o->val, strlen(o->val)) : arc_kv_del(kv, o->key);
}

static bool matches(arc_kv_t *kv, const model_t *m, size_t k)
{
    char buf[96] = { 0 };
    size_t n = 0;
    arc_status_t rc = arc_kv_get(kv, k_keys[k], buf, sizeof(buf) - 1u, &n);
    if (!m->has[k]) { return rc != ARC_OK; }
    return rc == ARC_OK && n == strlen(m->val[k]) && memcmp(buf, m->val[k], n) == 0;
}

static void test_basic(void)
{
    arc_kv_t kv;
    char buf[300];
    size_t n = 0;
    unsigned char big[ARC_KV_MAX_VALUE];

    memset(g_mem, 0xFF, sizeof(g_mem));
    g_cut = -1; g_dead = false;
    CHECK(arc_kv_mount(&kv, &g_dev) == ARC_OK, "mount formats an empty region");
    CHECK(arc_kv_get(&kv, "nothing", buf, sizeof(buf), &n) == ARC_E_INVAL, "missing key");
    CHECK(arc_kv_set(&kv, "a", "hello", 5) == ARC_OK && arc_kv_get(&kv, "a", buf, sizeof(buf), &n) == ARC_OK && n == 5 && memcmp(buf, "hello", 5) == 0, "set/get");
    CHECK(arc_kv_set(&kv, "a", "", 0) == ARC_OK && arc_kv_get(&kv, "a", buf, sizeof(buf), &n) == ARC_OK && n == 0, "empty value");
    CHECK(arc_kv_del(&kv, "a") == ARC_OK && arc_kv_get(&kv, "a", buf, sizeof(buf), &n) == ARC_E_INVAL, "delete");
    CHECK(arc_kv_del(&kv, "never-existed") == ARC_OK, "deleting a missing key is fine");
    CHECK(arc_kv_set(&kv, "", "x", 1) == ARC_E_INVAL, "empty key refused");
    CHECK(arc_kv_set(&kv, "k", big, ARC_KV_MAX_VALUE + 1u) == ARC_E_INVAL, "oversized value refused");
    memset(big, 0x5A, sizeof(big));
    CHECK(arc_kv_set(&kv, "big", big, sizeof(big)) == ARC_OK, "maximum-size value fits");
    arc_kv_t again;
    CHECK(arc_kv_mount(&again, &g_dev) == ARC_OK && arc_kv_get(&again, "big", buf, sizeof(buf), &n) == ARC_OK && n == sizeof(big) && buf[100] == 0x5A, "data survives a remount");
    /* heavy rewriting forces many compactions and wear-levelling across the sectors */
    for (int i = 0; i < 2000; i++) {
        char v[16];
        snprintf(v, sizeof(v), "%d", i);
        CHECK(arc_kv_set(&kv, "counter", v, strlen(v)) == ARC_OK, "rewrite");
    }
    CHECK(arc_kv_get(&kv, "counter", buf, sizeof(buf), &n) == ARC_OK && n == 4 && memcmp(buf, "1999", 4) == 0, "latest value after 2000 rewrites");
    CHECK(arc_kv_get(&kv, "big", buf, sizeof(buf), &n) == ARC_OK && n == sizeof(big), "other keys survive compaction");
    CHECK(kv.seq > 10u, "sectors were rotated (wear levelling)");
}

static void test_power_cuts(void)
{
    /* dry run to count flash operations */
    arc_kv_t kv;
    memset(g_mem, 0xFF, sizeof(g_mem));
    g_cut = -1; g_dead = false; g_ops = 0;
    long total = 0;
    CHECK(arc_kv_mount(&kv, &g_dev) == ARC_OK, "mount");
    for (size_t i = 0; i < NOPS; i++) { (void)do_op(&kv, &k_ops[i]); }
    /* count ops by re-running with counting enabled (cut beyond the end) */
    memset(g_mem, 0xFF, sizeof(g_mem));
    g_cut = 1000000; g_dead = false; g_ops = 0;
    (void)arc_kv_mount(&kv, &g_dev);
    for (size_t i = 0; i < NOPS; i++) { (void)do_op(&kv, &k_ops[i]); }
    total = g_ops;

    long checked = 0;
    for (long cut = 0; cut < total; cut++) {
        memset(g_mem, 0xFF, sizeof(g_mem));
        g_cut = cut; g_dead = false; g_ops = 0;
        model_t before, after;
        memset(&before, 0, sizeof(before));
        if (arc_kv_mount(&kv, &g_dev) != ARC_OK) {            /* cut during the very first format */
            g_dead = false; g_cut = -1;
            CHECK(arc_kv_mount(&kv, &g_dev) == ARC_OK, "remount after a cut during format");
            checked++;
            continue;
        }
        size_t interrupted = NOPS;
        for (size_t i = 0; i < NOPS; i++) {
            after = before;
            model_apply(&after, &k_ops[i]);
            if (do_op(&kv, &k_ops[i]) != ARC_OK) { interrupted = i; break; }
            before = after;
        }
        if (interrupted == NOPS) { continue; }
        g_dead = false; g_cut = -1;                           /* power returns */
        arc_kv_t kv2;
        CHECK(arc_kv_mount(&kv2, &g_dev) == ARC_OK, "remount after a power cut");
        for (size_t k = 0; k < NKEYS; k++) {
            if (!matches(&kv2, &before, k) && !matches(&kv2, &after, k)) {
                printf("  cut %ld, op %zu, key %s: neither old nor new value\n", cut, interrupted, k_keys[k]);
                g_failures++;
            }
        }
        /* the store must keep working after recovery */
        CHECK(arc_kv_set(&kv2, "after.cut", "ok", 2) == ARC_OK, "write after recovery");
        char b[8]; size_t n = 0;
        CHECK(arc_kv_get(&kv2, "after.cut", b, sizeof(b), &n) == ARC_OK && n == 2, "read after recovery");
        for (int i = 0; i < 300; i++) { CHECK(arc_kv_set(&kv2, "spin", "xxxxxxxx", 8) == ARC_OK, "keeps working through more compactions"); if (g_failures > 20) { return; } }
        checked++;
    }
    printf("power-cut test: %ld cut points over %ld flash operations, all recovered\n", checked, total);
}

int main(void)
{
    test_basic();
    test_power_cuts();
    printf(g_failures == 0 ? "kv host tests: ALL PASS\n" : "kv host tests: %d FAILURE(S)\n", g_failures);
    return g_failures != 0;
}
