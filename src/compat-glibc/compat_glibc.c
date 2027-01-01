/*
 * Compatibility helpers so binaries built on a newer glibc still run on
 * sabyOS (Debian 12, glibc 2.36). Ubuntu 24.04 headers redirect strtoul and
 * strtoll to the glibc 2.38 C23 symbols; these small wrappers call the old
 * functions that Debian 12 has.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>

/* glibc 2.36 added arc4random(); keep the helper runnable on older hosts. */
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

long long __isoc23_strtoll(const char *nptr, char **endptr, int base) {
    return strtoll(nptr, endptr, base);
}

unsigned long long __isoc23_strtoull(const char *nptr, char **endptr, int base) {
    return strtoull(nptr, endptr, base);
}

long __isoc23_strtol(const char *nptr, char **endptr, int base) {
    return strtol(nptr, endptr, base);
}
