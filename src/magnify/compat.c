/*
 * compat.c - keep C++/Qt5 apps built on newer glibc (Ubuntu 24.04, glibc 2.39)
 * runnable on Debian 12 (glibc 2.36).
 *
 * Newer glibc headers redirect strtol()/strtoul()/sscanf() and friends to
 * __isoc23_* entry points (GLIBC_2.38) when _GNU_SOURCE is set (g++ sets it).
 * Qt5 inline functions in the headers then call those symbols, and a binary
 * built on the newer system refuses to start on Debian 12.  These small
 * wrappers are compiled as plain C (no __isoc23_* redirect) and linked into
 * the app, so the binary only needs glibc 2.36 symbols.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

unsigned long __isoc23_strtoul(const char *nptr, char **endptr, int base) {
    return strtoul(nptr, endptr, base);
}

long __isoc23_strtol(const char *nptr, char **endptr, int base) {
    return strtol(nptr, endptr, base);
}

unsigned long long __isoc23_strtoull(const char *nptr, char **endptr, int base) {
    return strtoull(nptr, endptr, base);
}

long long __isoc23_strtoll(const char *nptr, char **endptr, int base) {
    return strtoll(nptr, endptr, base);
}

double __isoc23_strtod(const char *nptr, char **endptr) {
    return strtod(nptr, endptr);
}

int __isoc23_sscanf(const char *str, const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    int r = vsscanf(str, format, ap);
    va_end(ap);
    return r;
}
