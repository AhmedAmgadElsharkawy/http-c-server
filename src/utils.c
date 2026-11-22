#include "utils.h"

#include <limits.h>
#include <stddef.h>

int parse_lnum(const char *s, long *out)
{

    if (s == NULL || *s == '\0')
        return 0;

    long v = 0;

    for (const char *p = s; *p != '\0'; p++) {
        if (*p < '0' || *p > '9')
            return 0; 

        long d = *p - '0';

        // check overflow
        if (v > (LONG_MAX - d) / 10)
            return 0; 

        v = v * 10 + d;
    }

    *out = v;
    return 1;
}
