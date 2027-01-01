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
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>

/* glibc 2.36 added arc4random(); the static libstdc++ random_device helper
 * uses it. Keep Qt binaries runnable on glibc 2.35 (Ubuntu 22.04 CI). */
unsigned int arc4random(void) {
    uint32_t v = 0;
    long n;
    do {
        n = syscall(SYS_getrandom, &v, sizeof v, 0);
    } while (n < 0 && errno == EINTR);
    if (n != (long)sizeof v) {
        int fd = open("/dev/urandom", O_RDONLY);
        if (fd >= 0) {
            ssize_t r = read(fd, &v, sizeof v);
            (void)r;
            close(fd);
        }
    }
    return (unsigned int)v;
}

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
