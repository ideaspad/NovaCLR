/* Compile priority/consumer.c with main renamed to memory_view_consumer.
 * Link this file without that definition, using the same audit configuration.
 * Each replay owns a fresh ABI context and releases it before returning.
 */
#include <string.h>

int memory_view_consumer(int argc, char **argv);

int main(int argc, char **argv) {
    int start = 0;
    while (start < argc) {
        int end = start + 1;
        while (end < argc && strcmp(argv[end], "--next") != 0) ++end;
        if (end - start < 3 || memory_view_consumer(end - start, argv + start)) return 1;
        start = end;
    }
    return 0;
}
