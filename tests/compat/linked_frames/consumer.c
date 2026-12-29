#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t inputs[] = {7, -3, 0, INT32_MIN, INT32_MAX, 1, -1, 65537, -65537, 0x23456789};
static const char *const names[] = {
    "Caught", "Uncaught", "Signed", "Unsigned", "Wide", "WideUnsigned", "Direct", "Nested", "Swapped",
    "Owner", "OwnerRelay", "OwnerEcho", "Local", "LocalOwner", "Widths"
};
enum { rows = sizeof inputs / sizeof inputs[0], methods = sizeof names / sizeof names[0] };
static const int32_t sentinel = 0x346789ab;
static uint64_t context;
static const char *phase;
static const char *entry;

static void fail(const char *expr, int line) {
    uint32_t needed = 0;
    char text[1024] = {0};
    (void)novaclr_diagnostic(text, sizeof text, &needed);
    fprintf(stderr, "%s %s line=%d failed %s\n%s\n", phase, entry, line, expr, text);
    if (context) {
        (void)novaclr_destroy(context);
    }
    exit(EXIT_FAILURE);
}

#define CHECK(expr) do { if (!(expr)) fail(#expr, __LINE__); } while (0)

static uint64_t load(const char *path) {
    FILE *file = fopen(path, "rb");
    CHECK(file && fseek(file, 0, SEEK_END) == 0);
    const long size = ftell(file);
    CHECK(size > 0 && size <= 64L * 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *image = malloc((size_t)size);
    CHECK(image && fread(image, 1, (size_t)size, file) == (size_t)size && fclose(file) == 0);
    uint64_t assembly = UINT64_MAX;
    const int32_t status = novaclr_load(context, image, (uint32_t)size, &assembly);
    free(image);
    CHECK(status == 0 && assembly && assembly != UINT64_MAX);
    return assembly;
}

static uint64_t resolve_type(uint64_t assembly, const char *type, const char *name) {
    uint64_t method = UINT64_MAX;
    entry = name;
    CHECK(novaclr_resolve(context, assembly, type, name, "i32(i32)", &method) == 0);
    CHECK(method && method != UINT64_MAX);
    return method;
}

static uint64_t resolve(uint64_t assembly, const char *name) {
    return resolve_type(assembly, "Linked.Entry", name);
}

static void check_error(int32_t status, int batch) {
    uint32_t needed = 0;
    char text[1024];
    CHECK(novaclr_diagnostic(text, sizeof text, &needed) == 0 && needed > 1);
    CHECK(strstr(text, " IL_") != NULL);
    if (strcmp(entry, "RoundTrip") == 0 || strcmp(entry, "MixedPair") == 0 || strcmp(entry, "PairAlias") == 0) {
        CHECK(strstr(text, "0x06000006 IL_0004: generic type constraint failed "
                           "[FrameRelay.dll!Linked.Shift`1.Move]") != NULL);
    }
    if (strcmp(entry, "WrittenLong") == 0) {
        CHECK(strstr(text, "assembly: missing identity [FrameBridge.dll!Linked.Bridge.WrittenLong]") != NULL);
    }
    if (strcmp(entry, "Ordered") == 0) {
        CHECK(strstr(text, "0x06000006 IL_0004: generic type constraint failed "
                           "[FrameRelay.dll!Linked.Shift`1.Move]") != NULL);
    }
    if (strcmp(entry, "WrittenPair") == 0) {
        CHECK(strstr(text, "0x06000011 IL_0025: assembly: missing identity "
                           "[FrameBridge.dll!Linked.Bridge.WrittenPair]") != NULL);
    }
    if (strcmp(entry, "PairValue") == 0) {
        CHECK(strstr(text, "0x0600000A IL_001E: generic type constraint failed "
                           "[FrameBridge.dll!Linked.Bridge.PairValue]") != NULL);
    } else if (strcmp(entry, "WrongPair") == 0) {
        CHECK(strstr(text, "0x0600000B IL_0001:") && strstr(text, "[FrameBridge.dll!Linked.Bridge.WrongPair]"));
    } else if (strcmp(entry, "WrongImage") == 0) {
        CHECK(strstr(text, "0x0600000C IL_0001:") && strstr(text, "[FrameBridge.dll!Linked.Bridge.WrongImage]"));
    }
    if (status == 6) {
        CHECK(strstr(text, "0x06000002 IL_0001: System.OverflowException "
                           "[FrameEntry.dll!Linked.Entry.Uncaught] "
                           "origin=0x06000001 IL_0002 [FrameLeaf.dll!Linked.Leaf.Guard]") != NULL);
    } else if (strcmp(entry, "ForwardMixed") == 0 || strcmp(entry, "ForwardAlias") == 0) {
        CHECK(strstr(text, "0x06000002 IL_0004: generic type constraint failed "
                           "[FrameRelay.dll!Linked.Route`1.Reverse]") != NULL);
    } else if (strcmp(entry, "Different") == 0) {
        CHECK(strstr(text, "0x06000008 IL_0009: generic type constraint failed "
                           "[FrameBridge.dll!Linked.Bridge.Different]") != NULL);
    } else if (strcmp(entry, "Dropped") == 0) {
        CHECK(strstr(text, "0x06000009 IL_000A: generic special constraint failed "
                           "[FrameBridge.dll!Linked.Bridge.Dropped]") != NULL);
    } else if (strcmp(entry, "Foreign") == 0) {
        CHECK(strstr(text, "0x06000002 IL_0009: generic type constraint failed "
                           "[FrameBridge.dll!Linked.Bridge.Foreign]") != NULL);
    } else if (strcmp(entry, "Mixed") == 0) {
        CHECK(strstr(text, "0x0600000A IL_0014: generic type constraint failed "
                           "[FrameMiddle.dll!Linked.Pairs.Mixed]") != NULL);
    } else if (strcmp(entry, "Local") == 0) {
        // A scalar backend can reject Local at IL_0000 before the typed
        // verifier reaches the true failing call in its closed helper.
        CHECK(strstr(text, "0x0600000D IL_0004") != NULL);
        CHECK(strstr(text, "[FrameEntry.dll!Linked.Entry.Relay]") != NULL);
    } else if (strcmp(entry, "LocalOwner") == 0) {
        CHECK(strstr(text, "0x06000011 IL_0004") != NULL);
        CHECK(strstr(text, "[FrameEntry.dll!Linked.Caller`1.Forward]") != NULL);
    }
    if (batch) {
        CHECK(strstr(text, status == 6 ? "row=4 " : "row=0 ") != NULL);
    } else {
        CHECK(strstr(text, "row=") == NULL);
    }
}

static void rejected(uint64_t method) {
    int32_t output[rows + 1];
    for (unsigned i = 0; i <= rows; ++i) {
        output[i] = sentinel;
    }
    const int32_t single = novaclr_invoke_i32(context, method, inputs, 1, output);
    if (single != 5) {
        fprintf(stderr, "single rejection returned %" PRId32 ", expected 5\n", single);
    }
    CHECK(single == 5 && output[0] == sentinel);
    check_error(5, 0);
    const int32_t batch = novaclr_invoke_i32_batch(context, method, inputs, 1, rows, output);
    if (batch != 5) {
        fprintf(stderr, "batch rejection returned %" PRId32 ", expected 5\n", batch);
    }
    CHECK(batch == 5);
    check_error(5, 1);
    for (unsigned i = 0; i <= rows; ++i) {
        CHECK(output[i] == sentinel);
    }
}

static void reject_all(const uint64_t *handles) {
    for (unsigned i = 0; i < methods; ++i) {
        entry = names[i];
        rejected(handles[i]);
    }
}

static int verify(uint64_t method) {
    const int escapes = strcmp(entry, "Uncaught") == 0;
    int32_t singles[rows], batch[rows + 1];
    printf("%s", entry);
    for (unsigned i = 0; i < rows; ++i) {
        singles[i] = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, &inputs[i], 1, &singles[i]);
        CHECK(status == 0 || singles[i] == sentinel);
        if (status != (escapes && inputs[i] == INT32_MAX ? 6 : 0)) {
            char text[1024] = {0};
            uint32_t needed = 0;
            (void)novaclr_diagnostic(text, sizeof text, &needed);
            printf(" input=%" PRId32 " status=%" PRId32 " %s\n", inputs[i], status, text);
            return 0;
        }
        if (status == 6) {
            check_error(status, 0);
            printf(" OverflowException");
        } else {
            CHECK(singles[i] != sentinel);
            printf(" %" PRId32, singles[i]);
        }
    }
    putchar('\n');
    for (unsigned i = 0; i <= rows; ++i) {
        batch[i] = sentinel;
    }
    if (escapes) {
        CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, rows, batch) == 6);
        check_error(6, 1);
        for (unsigned i = 0; i <= rows; ++i) {
            CHECK(batch[i] == sentinel);
        }
        // Retry a clean suffix on the same handle after the failed row.
        CHECK(novaclr_invoke_i32_batch(context, method, inputs + 5, 1, rows - 5, batch) == 0);
        CHECK(memcmp(batch, singles + 5, sizeof singles - 5 * sizeof *singles) == 0);
        CHECK(batch[rows - 5] == sentinel);
    } else {
        CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, rows, batch) == 0);
        CHECK(memcmp(batch, singles, sizeof singles) == 0 && batch[rows] == sentinel);
    }
    return 1;
}

static void check_twins(char **argv) {
    for (int mismatch = 0; mismatch <= 1; ++mismatch) {
        phase = mismatch ? "enum constraint" : "enum identity";
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        const uint64_t assembly = load(argv[1]);
        load(argv[2]);
        load(argv[3 + mismatch]);
        const uint64_t same = resolve_type(assembly, "Linked.Twins", "Same");
        CHECK(verify(same));
        const uint64_t mixed = resolve_type(assembly, "Linked.Twins", "Mixed");
        if (mismatch) {
            rejected(mixed);
            puts("Mixed rejected");
        } else {
            CHECK(verify(mixed));
        }
        entry = "Same";
        CHECK(verify(same));
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
}

static void check_transfer(char **argv) {
    for (int strict = 0; strict <= 1; ++strict) {
        phase = strict ? "strict transfer" : "transfer";
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        const uint64_t bridge = load(argv[2]);
        if (strict) load(argv[5]);
        load(argv[3]);
        load(argv[strict ? 6 : 4]);
        if (!strict) load(argv[5]);
        const uint64_t same = resolve_type(bridge, "Linked.Bridge", "PairSame");
        CHECK(verify(same));
        const char *const targets[] = {"RoundTrip", "MixedPair", "PairAlias"};
        for (unsigned i = 0; i < 3; ++i) {
            const uint64_t target = resolve_type(bridge, "Linked.Bridge", targets[i]);
            if (strict) {
                rejected(target);
                printf("%s rejected\n", targets[i]);
            } else {
                CHECK(verify(target));
            }
        }
        entry = "PairSame";
        CHECK(verify(same));
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
}

static void check_pair(char **argv) {
    phase = "direct pair";
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t direct = load(argv[2]);
    load(argv[7]);
    load(argv[4]);
    load(argv[5]);
    CHECK(verify(resolve_type(direct, "Linked.Bridge", "PairValue")));
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
    phase = "pair";
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t bridge = load(argv[2]);
    load(argv[3]);
    load(argv[4]);
    load(argv[5]);
    const uint64_t pair = resolve_type(bridge, "Linked.Bridge", "PairValue");
    CHECK(verify(pair));
    rejected(resolve_type(bridge, "Linked.Bridge", "WrongPair"));
    puts("WrongPair rejected");
    rejected(resolve_type(bridge, "Linked.Bridge", "WrongImage"));
    puts("WrongImage rejected");
    entry = "PairValue";
    CHECK(verify(pair));
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
    phase = "strict pair";
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t other = load(argv[2]);
    load(argv[5]);
    load(argv[3]);
    load(argv[6]);
    rejected(resolve_type(other, "Linked.Bridge", "PairValue"));
    puts("PairValue rejected");
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
}

static void check_hierarchy(char **argv) {
    for (int strict = 0; strict <= 1; ++strict) {
        phase = strict ? "inherited strict" : "inherited";
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        const uint64_t assembly = load(argv[2]);
        load(argv[5]);
        load(argv[6]);
        if (strict) load(argv[4]);
        load(argv[strict ? 7 : 3]);
        if (!strict) load(argv[4]);
        const uint64_t inherited = resolve_type(assembly, "Linked.Gate", "Inherited");
        CHECK(verify(inherited));
        const uint64_t different = resolve_type(assembly, "Linked.Gate", "Different");
        if (strict) {
            rejected(different);
            puts("Different rejected");
        } else {
            CHECK(verify(different));
        }
        rejected(resolve_type(assembly, "Linked.Gate", "Dropped"));
        puts("Dropped rejected");
        entry = "Inherited";
        CHECK(verify(inherited));
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
}

static void check_leaves(char **argv, int mismatch) {
    for (int reversed = 0; reversed <= 1; ++reversed) {
        phase = reversed ? "mirror first" : "leaf first";
        CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
        const uint64_t assembly = load(argv[2]);
        load(argv[5]);
        load(argv[6]);
        load(argv[3 + reversed]);
        load(argv[4 - reversed]);
        const uint64_t across = resolve_type(assembly, "Linked.Gate", "Across");
        CHECK(verify(across));
        CHECK(verify(resolve_type(assembly, "Linked.Gate", "ReturnPath")));
        const uint64_t foreign = resolve_type(assembly, "Linked.Gate", "Foreign");
        if (mismatch) {
            rejected(foreign);
            puts("Foreign rejected");
        } else {
            CHECK(verify(foreign));
        }
        const uint64_t same = resolve_type(assembly, "Linked.Gate", "ForwardSame");
        CHECK(verify(same));
        const uint64_t mixed = resolve_type(assembly, "Linked.Gate", "ForwardMixed");
        if (mismatch) {
            rejected(mixed);
            puts("ForwardMixed rejected");
        } else {
            CHECK(verify(mixed));
        }
        const uint64_t alias = resolve_type(assembly, "Linked.Gate", "ForwardAlias");
        if (mismatch) {
            rejected(alias);
            puts("ForwardAlias rejected");
        } else {
            CHECK(verify(alias));
        }
        entry = "ForwardSame";
        CHECK(verify(same));
        entry = "Across";
        CHECK(verify(across));
        CHECK(novaclr_destroy(context) == 0);
        context = 0;
    }
}

int main(int argc, char **argv) {
    uint64_t handles[methods];
    phase = "initial";
    entry = "Entry";
    CHECK(novaclr_abi_version() == NOVACLR_ABI_V1);
    if (argc == 9 && strcmp(argv[1], "--wide-pairs") == 0) {
        const char *const wide[] = {"LongKey", "LongValue", "LongBoth", "Ordered"};
        for (int strict = 0; strict <= 1; ++strict) {
            phase = strict ? "strict mixed pairs" : "mixed pairs";
            CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
            const uint64_t bridge = load(argv[2]);
            load(argv[3]);
            load(argv[strict ? 8 : 4]);
            load(argv[5]);
            uint64_t first = 0;
            for (unsigned i = 0; i < sizeof wide / sizeof wide[0]; ++i) {
                const uint64_t method = resolve_type(bridge, "Linked.Bridge", wide[i]);
                if (!i) first = method;
                if (strict && strcmp(wide[i], "Ordered") == 0) {
                    rejected(method);
                    puts("Ordered rejected");
                } else {
                    CHECK(verify(method));
                }
            }
            const uint64_t written = resolve_type(bridge, "Linked.Bridge", "WrittenLong");
            rejected(written);
            load(argv[6 + strict]);
            rejected(written);
            load(argv[7 - strict]);
            CHECK(verify(written));
            entry = wide[0];
            CHECK(verify(first));
            CHECK(novaclr_destroy(context) == 0);
            context = 0;
        }
        return EXIT_SUCCESS;
    }
    if (argc == 6 && strcmp(argv[1], "--records") == 0) {
        for (int reversed = 0; reversed <= 1; ++reversed) {
            phase = "record signatures";
            CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
            const uint64_t bridge = load(argv[2]);
            load(argv[3]);
            const uint64_t written = resolve_type(bridge, "Linked.Bridge", "WrittenPair");
            rejected(written);
            load(argv[4 + reversed]);
            rejected(written);
            load(argv[5 - reversed]);
            CHECK(verify(written));
            CHECK(novaclr_destroy(context) == 0);
            context = 0;
        }
        return EXIT_SUCCESS;
    }
    if (argc == 7 && strcmp(argv[1], "--transfer") == 0) {
        check_transfer(argv);
        return EXIT_SUCCESS;
    }
    if (argc == 8 && strcmp(argv[1], "--pair") == 0) {
        check_pair(argv);
        return EXIT_SUCCESS;
    }
    if (argc == 8 && strcmp(argv[1], "--hierarchy") == 0) {
        check_hierarchy(argv);
        return EXIT_SUCCESS;
    }
    if (argc == 7 && (strcmp(argv[1], "--leaves") == 0 || strcmp(argv[1], "--regular-leaves") == 0)) {
        check_leaves(argv, strcmp(argv[1], "--leaves") == 0);
        return EXIT_SUCCESS;
    }
    if (argc == 5) {
        check_twins(argv);
        return EXIT_SUCCESS;
    }
    CHECK(argc == 6);
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t assembly = load(argv[1]);
    for (unsigned i = 0; i < methods; ++i) {
        handles[i] = resolve(assembly, names[i]);
    }
    reject_all(handles);
    phase = "missing leaf";
    load(argv[2]);
    reject_all(handles);
    phase = "lower version";
    load(argv[5]);
    reject_all(handles);
    phase = "complete";
    load(argv[3]);
    printf("Inputs");
    for (unsigned i = 0; i < rows; ++i) {
        printf(" %" PRId32, inputs[i]);
    }
    putchar('\n');
    int passed = 1;
    for (unsigned i = 0; i < methods; ++i) {
        CHECK(resolve(assembly, names[i]) == handles[i]);
        if (!verify(handles[i])) {
            passed = 0;
        }
    }
    phase = "duplicate";
    load(argv[3]);
    reject_all(handles);
    CHECK(novaclr_destroy(context) == 0);
    context = 0;

    phase = "mismatch";
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    const uint64_t other = load(argv[1]);
    load(argv[2]);
    load(argv[4]);
    rejected(resolve(other, "Uncaught"));
    rejected(resolve(other, "Wide"));
    rejected(resolve(other, "Direct"));
    rejected(resolve(other, "Nested"));
    rejected(resolve(other, "Local"));
    rejected(resolve(other, "Widths"));
    const uint64_t good = resolve(other, "WideUnsigned");
    int32_t value = sentinel;
    CHECK(novaclr_invoke_i32(context, good, &inputs[1], 1, &value) == 0);
    printf("WideUnsigned %" PRId32 "\n", value);
    CHECK(novaclr_destroy(context) == 0);
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
