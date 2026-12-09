import sys
def patch(path, edits):
    s = open(path).read()
    for name, old, new, marker in edits:
        if marker in s:
            continue
        if old not in s:
            sys.exit("PATCH FAILED in %s (%s): send me this file" % (path, name))
        s = s.replace(old, new, 1)
    open(path, "w").write(s)

patch("lib/include/arc/lib/string.h", [("strstr_ decl", "int    strncmp(const char *a, const char *b, size_t n);",
  "int    strncmp(const char *a, const char *b, size_t n);\nconst char *strstr_(const char *hay, const char *needle);   /* NULL if absent */", "strstr_")])
s = open("lib/string.c").read()
if "strstr_" not in s:
    s += '''
const char *strstr_(const char *hay, const char *needle)
{
    size_t n = strlen(needle);

    if (n == 0u) {
        return hay;
    }
    for (; *hay != '\\0'; hay++) {
        if (strncmp(hay, needle, n) == 0) {
            return hay;
        }
    }
    return NULL;
}
'''
    open("lib/string.c", "w").write(s)
patch("Makefile", [
 ("sources", "kernel/sensors/sim.c \\\n               $(GEN)/sensors_cfg.c",
  "kernel/sensors/sim.c \\\n               kernel/storage/kv.c kernel/net/at.c kernel/net/modem.c \\\n               $(GEN)/sensors_cfg.c", "kernel/storage/kv.c"),
 ("host tests", "\tbuild/host/test_sensors\n",
  "\tbuild/host/test_sensors\n\t$(HOSTCC) -std=c17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \\\n\t  -fno-sanitize-recover=undefined -Itests/host/shim -Ikernel/include -Ilib/include \\\n\t  tests/host/test_kv.c kernel/storage/kv.c -o build/host/test_kv\n\tbuild/host/test_kv\n\t$(HOSTCC) -std=c17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \\\n\t  -fno-sanitize-recover=undefined -Itests/host/shim -Ikernel/include -Ilib/include \\\n\t  tests/host/test_at.c kernel/net/at.c kernel/net/modem.c lib/printf.c lib/string.c -o build/host/test_at\n\tbuild/host/test_at\n", "build/host/test_kv"),
])
print("patched step 8a")
