/* Separate backend experiment, without the Windows artifact registry. */
#include <stdint.h>

typedef uint32_t Entry(const uint32_t *, uint32_t, uint64_t, uint32_t *, uint64_t *, uint32_t *);
extern Entry ncr_scalar_1, ncr_scalar_2, ncr_scalar_3;

int run_generated(uint32_t *values) {
    Entry *volatile table[] = {ncr_scalar_1, ncr_scalar_2, ncr_scalar_3};
    const uint32_t xs[] = {UINT32_MAX, 4, 11, UINT32_MAX, 5, 11, INT32_MAX};
    for (unsigned i = 0; i < 7; ++i) {
        uint32_t args[] = {xs[i], 6};
        unsigned index = i < 3 ? 0 : i < 6 ? 2 : 1;
        uint32_t offset = UINT32_MAX;
        uint64_t steps = UINT64_MAX;
        uint32_t count = index == 2 ? 2 : 1;
        Entry *entry = table[index];
        values[i] = 123;
        if (entry(args, count, 1, &values[i], &steps, &offset) != 2 ||
            values[i] != 123 || steps != 1 || offset != 1) return __LINE__;
        if (entry(args, count, 32, &values[i], &steps, &offset) != 0 ||
            steps < 2 || steps > 32) return __LINE__;
    }
    return 0;
}
