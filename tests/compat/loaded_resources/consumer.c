#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "novaclr.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t inputs[] = {0, 42, -9, INT32_MIN, INT32_MAX};
static const char *const names[] = {
    "Direct", "Entry", "Simple", "Context", "Exact", "Identity", "EntryReferences", "References",
    "EntryStream", "StreamNames", "PeerStream", "PeerManifest"
};
enum { rows = sizeof inputs / sizeof inputs[0], count = sizeof names / sizeof names[0] };
enum { local_resource = 1, peer_resource = 2, peer_stream = 10 };
static const int32_t sentinel = -31003847;
static uint64_t context;
static uint64_t app;
static uint64_t methods[count];
static const char *phase = "init";
static const char *entry = "init";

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
    entry = path;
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

static uint64_t resolve(const char *name) {
    uint64_t method = UINT64_MAX;
    entry = name;
    CHECK(novaclr_resolve(context, app, "Loaded.App", name, "i32(i32)", &method) == 0);
    CHECK(method && method != UINT64_MAX);
    return method;
}

static void open_app(const char *path, int dynamic_only) {
    CHECK(novaclr_create(NOVACLR_ABI_V1, &context) == 0 && context);
    app = load(path);
    methods[0] = 0;
    for (unsigned i = dynamic_only ? 1 : 0; i < count; ++i) {
        methods[i] = resolve(names[i]);
    }
}

static void close_app(void) {
    CHECK(novaclr_destroy(context) == 0);
    context = 0;
}

static void check_error(int32_t status, int batch, const char *manifest_reason) {
    char text[1024];
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(text, sizeof text, &needed) == 0 && needed > 1);
    CHECK(strstr(text, " IL_") != NULL);
    CHECK(batch ? strstr(text, "row=0 ") != NULL : strstr(text, "row=") == NULL);
    if (status == 6) {
        CHECK(strstr(text, "System.IO.FileLoadException") != NULL);
    } else if (status == 3) {
        CHECK(manifest_reason && strstr(text, manifest_reason) != NULL);
        if (batch) {
            fprintf(stderr, "%s %s\n", phase, text);
        }
    }
}

static void verify(unsigned index, const char *manifest_reason) {
    const uint64_t method = methods[index];
    CHECK(resolve(names[index]) == method);
    int32_t singles[rows], batch[rows + 1];
    int32_t first = -1;
    printf("%s %s", phase, entry);
    for (unsigned i = 0; i < rows; ++i) {
        singles[i] = sentinel;
        const int32_t status = novaclr_invoke_i32(context, method, &inputs[i], 1, &singles[i]);
        if (i == 0) {
            first = status;
        }
        CHECK(first == status);
        if (status == 0) {
            CHECK(singles[i] != sentinel);
            printf(" %" PRId32, singles[i]);
        } else {
            CHECK((status == 3 || status == 5 || status == 6) && singles[i] == sentinel);
            check_error(status, 0, manifest_reason);
            printf(" status=%" PRId32, status);
        }
    }
    putchar('\n');
    for (unsigned i = 0; i <= rows; ++i) {
        batch[i] = sentinel;
    }
    CHECK(novaclr_invoke_i32_batch(context, method, inputs, 1, rows, batch) == first);
    if (first != 0) {
        check_error(first, 1, manifest_reason);
    }
    CHECK(memcmp(batch, singles, sizeof singles) == 0 && batch[rows] == sentinel);
}

static void snapshot(const char *label) {
    phase = label;
    for (unsigned i = 0; i < count; ++i) {
        if (methods[i]) {
            verify(i, NULL);
        }
    }
}

static void malformed(const char *app_path, const char *bad_path, const char *good_path,
                      const char *label, const char *recovered, const char *reason) {
    phase = label;
    open_app(app_path, 0);
    load(bad_path);
    verify(peer_resource, reason);
    verify(peer_stream, reason);
    verify(local_resource, NULL);
    // The only image was 1.9.9.9. Adding 2.0 lets the declared edge choose
    // the healthy image. Reuse the same method and context after the error.
    phase = recovered;
    load(good_path);
    verify(peer_resource, NULL);
    verify(peer_stream, NULL);
    close_app();
}

int main(int argc, char **argv) {
    CHECK(argc == 11 && novaclr_abi_version() == NOVACLR_ABI_V1);
    open_app(argv[1], 0);
    snapshot("missing");
    load(argv[2]);
    snapshot("original");
    load(argv[3]);
    snapshot("duplicate");
    const uint64_t old_context = context;
    const uint64_t old_app = app;
    const uint64_t old_method = methods[peer_resource];
    close_app();

    phase = "reload";
    open_app(argv[1], 0);
    load(argv[3]);
    uint64_t method = UINT64_MAX;
    int32_t result = sentinel;
    CHECK(novaclr_destroy(old_context) == 2);
    CHECK(novaclr_resolve(context, old_app, "Loaded.App", "Simple", "i32(i32)", &method) == 2);
    CHECK(method == UINT64_MAX);
    CHECK(novaclr_invoke_i32(context, old_method, inputs, 1, &result) == 2 && result == sentinel);
    snapshot("alternate");
    close_app();

    phase = "versions";
    open_app(argv[1], 0);
    load(argv[4]);
    snapshot("lower");
    load(argv[2]);
    snapshot("mixed");
    close_app();

    phase = "unqualified";
    open_app(argv[5], 1);
    load(argv[2]);
    snapshot("dynamic");
    load(argv[4]);
    snapshot("ambiguous");
    close_app();
    malformed(argv[1], argv[6], argv[2], "visibility", "visibility-recovered", "resource visibility");
    malformed(argv[1], argv[7], argv[2], "offset", "offset-recovered", "resource offset");
    malformed(argv[1], argv[8], argv[2], "overlap", "overlap-recovered", "overlapping manifest resources");
    malformed(argv[1], argv[9], argv[2], "rva", "rva-recovered", "missing resource RVA");
    malformed(argv[1], argv[10], argv[2], "size", "size-recovered", "missing resource size");
    return EXIT_SUCCESS;
}
