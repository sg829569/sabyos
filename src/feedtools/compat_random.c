#include <sys/random.h>
unsigned int arc4random(void) {
    unsigned int v = 0;
    if (getrandom(&v, sizeof(v), 0) != (ssize_t)sizeof(v)) v = 0x9e3779b9u;
    return v;
}
