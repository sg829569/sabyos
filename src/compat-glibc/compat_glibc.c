/*
 * Compatibility helpers so binaries built on a newer glibc still run on
 * sabyOS (Debian 12, glibc 2.36). Ubuntu 24.04 headers redirect strtoul and
 * strtoll to the glibc 2.38 C23 symbols; these small wrappers call the old
 * functions that Debian 12 has.
 */
#include <stdlib.h>

unsigned long __isoc23_strtoul(const char *nptr, char **endptr, int base) {
    return strtoul(nptr, endptr, base);
}

long long __isoc23_strtoll(const char *nptr, char **endptr, int base) {
    return strtoll(nptr, endptr, base);
}

unsigned long long __isoc23_strtoull(const char *nptr, char **endptr, int base) {
    return strtoull(nptr, endptr, base);
}

long __isoc23_strtol(const char *nptr, char **endptr, int base) {
    return strtol(nptr, endptr, base);
}
