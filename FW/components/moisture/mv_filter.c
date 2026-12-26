/* Averaging of moisture samples (see mv_filter.h). */
#include "mv_filter.h"

uint16_t mv_trimmed_mean(uint16_t *mv, size_t n, size_t trim)
{
    if (n <= 2 * trim) {
        return 0;
    }
    for (size_t i = 1; i < n; i++) { /* insertion sort: n is small */
        uint16_t v = mv[i];
        size_t j = i;
        while (j > 0 && mv[j - 1] > v) {
            mv[j] = mv[j - 1];
            j--;
        }
        mv[j] = v;
    }
    uint32_t sum = 0;
    size_t kept = n - 2 * trim;
    for (size_t i = trim; i < n - trim; i++) {
        sum += mv[i];
    }
    return (uint16_t)((sum + kept / 2) / kept);
}
