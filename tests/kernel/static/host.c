#include <novaclr/api.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const NCR_ApiR6* api;
static const NCR_ApiR1* common;

static void require(int ok, int line) {
    if (!ok) {
        unsigned char text[256] = {0};
        uint32_t size = 0;
        if (common) {
            common->base.diagnostic(text, sizeof(text), &size);
        }
        fprintf(stderr, "static host check failed at line %d: %s\n", line, (const char*)text);
        exit(1);
    }
}

#define CHECK(expr) require((expr), __LINE__)

static NCR_Bytes bytes(const char* name) {
    const NCR_Bytes result = {(const uint8_t*)name, (uint32_t)strlen(name)};
    return result;
}

static NCR_Handle load(NCR_Handle context, const char* name, int framework) {
    FILE* file = NULL;
    CHECK(fopen_s(&file, name, "rb") == 0);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    const long length = ftell(file);
    CHECK(length > 0 && length <= 64 * 1024 * 1024);
    rewind(file);
    uint8_t* data = (uint8_t*)malloc((size_t)length);
    CHECK(data != NULL);
    CHECK(fread(data, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    NCR_Handle image = 0;
    const NCR_Bytes input = {data, (uint32_t)length};
    const NCR_Status status = framework ? api->base.load_framework(context, input, &image)
                                        : common->load(context, input, &image);
    free(data);
    CHECK(status == NCR_OK && image != 0);
    return image;
}

static int32_t invoke(NCR_Handle context, NCR_Handle image, const char* type,
                      const char* name, int32_t input) {
    NCR_Handle method = 0;
    CHECK(common->resolve(context, image, bytes(type), bytes(name), bytes("i32(i32)"), &method) == NCR_OK);
    int32_t result = INT32_MIN;
    CHECK(common->invoke_i32(context, method, &input, 1, &result) == NCR_OK);
    return result;
}

static void rejected(NCR_Handle context, NCR_Handle image, uint32_t id, NCR_Status expected) {
    CHECK(api->seal_static(context, id) == expected);
    NCR_FailureInfo failure;
    uint32_t needed = 0;
    CHECK(common->failure_info(NCR_FAILURE_VERSION, &failure, sizeof(failure), &needed) == NCR_OK);
    CHECK(failure.status == expected && failure.stage == NCR_STAGE_SEAL);
    CHECK(failure.steps == 0 && failure.effects == 0);
    NCR_Handle handle = 123;
    CHECK(common->resolve(context, image, bytes("Sample.Calls"), bytes("Pending"),
                          bytes("i32(i32)"), &handle) == NCR_WRONG_STATE && handle == 123);
}

static void retry(void) {
    NCR_Handle context = 0;
    CHECK(common->base.create(&context) == NCR_OK);
    const NCR_Handle image = load(context, "Calls.dll", 0);
    const NCR_Handle provider = load(context, "accepted/Provider.dll", 0);
    // Each attempt receives a different static test fixture from retry.cpp.
    // A failure must leave the very same catalog open and unpublished.
    rejected(context, image, 77, NCR_BAD_IMAGE);
    rejected(context, image, 77, NCR_BAD_IMAGE);
    rejected(context, image, 77, NCR_UNSUPPORTED);
    rejected(context, image, 77, NCR_RESOLUTION_FAILED);
    rejected(context, image, 77, NCR_RESOLUTION_FAILED);
    CHECK(api->seal_static(context, 77) == NCR_OK);
    CHECK(invoke(context, provider, "Upstream.Audit", "Read", 0) == 0);
    CHECK(invoke(context, image, "Sample.Calls", "Writes", 0) == 0);
    puts("corrected package sealed before first call");
    CHECK(invoke(context, image, "Sample.Calls", "Pending", 7) == 22);
    CHECK(invoke(context, provider, "Upstream.Audit", "Read", 0) == 1);
    CHECK(invoke(context, image, "Sample.Calls", "Writes", 0) == 1);
    CHECK(invoke(context, image, "Sample.Calls", "Pending", -1) == -2);
    CHECK(invoke(context, provider, "Upstream.Audit", "Read", 0) == 1);
    CHECK(invoke(context, image, "Sample.Calls", "Writes", 0) == 2);
    CHECK(common->base.close(context) == NCR_OK);
}

static void run(int managed, NCR_Status expected, int ordinary) {
    NCR_Handle context = 0;
    CHECK(common->base.create(&context) == NCR_OK);
    const NCR_Handle image = load(context, managed ? "KernelCases.dll" : "Calls.dll", 0);
    if (managed) {
        load(context, "System.Private.CoreLib.dll", 1);
        load(context, "System.Runtime.dll", 1);
        load(context, "System.Collections.dll", 1);
    } else {
        load(context, "Provider.dll", 0);
    }
    rejected(context, image, 0, NCR_BAD_ARGUMENT);
    rejected(context, image, 78, NCR_UNSUPPORTED);
    if (!ordinary && expected == NCR_OK) {
        CHECK(api->seal_static(context, 77) == NCR_OK);
    } else {
        if (!ordinary) {
            rejected(context, image, 77, expected);
        }
        // A separate caller choice, never an implicit runtime fallback.
        CHECK(common->seal(context) == NCR_OK);
    }
    CHECK(api->seal_static(context, 77) == NCR_WRONG_STATE);
    CHECK(common->seal(context) == NCR_WRONG_STATE);
    if (managed) {
        CHECK(invoke(context, image, "Nova.Tests.KernelCases", "Interior", 37) == 37);
        CHECK(invoke(context, image, "Nova.Tests.KernelCases", "Clamp", 19) == 10);
        CHECK(invoke(context, image, "Nova.Tests.KernelCases", "Interior", -9) == -9);
    } else {
        CHECK(invoke(context, image, "Sample.Calls", "Writes", 0) == 0);
        CHECK(invoke(context, image, "Sample.Calls", "Pending", 7) == 22);
        CHECK(invoke(context, image, "Sample.Calls", "Writes", 0) == 1);
        CHECK(invoke(context, image, "Sample.Calls", "Pending", -1) == -2);
        CHECK(invoke(context, image, "Sample.Calls", "Writes", 0) == 2);
    }
    CHECK(common->base.close(context) == NCR_OK);
    CHECK(api->seal_static(context, 77) == NCR_STALE_HANDLE);
}

static void cross_entry(int pinned) {
    NCR_Handle context = 0;
    CHECK(common->base.create(&context) == NCR_OK);
    const NCR_Handle image = load(context, "Cross.dll", 0);
    const char* type = "Kernel.Delegates.Cross";
    load(context, "System.Private.CoreLib.dll", 1);
    load(context, "System.Runtime.dll", 1);
    load(context, "System.Collections.dll", 1);
    CHECK((pinned ? api->seal_static(context, 77) : common->seal(context)) == NCR_OK);
    CHECK(invoke(context, image, type, "Invoke", 7) == 1007);
    CHECK(invoke(context, image, type, "Save", 42) == 42);
    if (pinned) {
        NCR_Handle method = 0;
        CHECK(common->resolve(context, image, bytes(type), bytes("Invoke"), bytes("i32(i32)"), &method) == NCR_OK);
        int32_t arg = 7;
        int32_t result = INT32_MIN;
        CHECK(common->invoke_i32(context, method, &arg, 1, &result) == NCR_UNSUPPORTED && result == INT32_MIN);
        NCR_FailureInfo failure;
        uint32_t needed = 0;
        CHECK(common->failure_info(NCR_FAILURE_VERSION, &failure, sizeof(failure), &needed) == NCR_OK);
        CHECK(failure.stage == NCR_STAGE_PREPARE && !failure.steps && !failure.effects);
    } else {
        CHECK(invoke(context, image, type, "Invoke", 7) == 49);
    }
    CHECK(common->base.close(context) == NCR_OK);
}

static void single_image(const char* filename, int generated) {
    NCR_Handle context = 0;
    CHECK(common->base.create(&context) == NCR_OK);
    const NCR_Handle image = load(context, filename, 0);
    rejected(context, image, 0, NCR_BAD_ARGUMENT);
    rejected(context, image, 78, NCR_UNSUPPORTED);
    if (generated) {
        CHECK(api->seal_static(context, 77) == NCR_OK);
    } else {
        rejected(context, image, 77, NCR_UNSUPPORTED);
        CHECK(common->seal(context) == NCR_OK);
    }
    CHECK(invoke(context, image, "Sample.Calls", "Twice", 5) == 15);
    CHECK(invoke(context, image, "Sample.Calls", "Offset", -5) == 0);
    CHECK(common->base.close(context) == NCR_OK);
}

int main(int argc, char** argv) {
    const NCR_Api* table = NULL;
    CHECK(argc == 3);
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &table) == NCR_OK);
    CHECK(table != NULL && table->size >= sizeof(NCR_ApiR6));
    const NCR_Api* oversized = NULL;
    CHECK(table->size < UINT32_MAX);
    CHECK(ncr_query(NCR_API_MAJOR, table->size + 1, &oversized) == NCR_VERSION_MISMATCH);
    CHECK(oversized == NULL);
    api = (const NCR_ApiR6*)table;
    common = &api->base.base;
    if (strcmp(argv[1], "linked") == 0 || strcmp(argv[1], "absent") == 0) {
        single_image(argv[2], strcmp(argv[1], "linked") == 0);
        return 0;
    }
    if (strcmp(argv[1], "factory") == 0) {
        NCR_Handle context = 0;
        CHECK(common->base.create(&context) == NCR_OK);
        const NCR_Handle image = load(context, "TypeCases.dll", 0);
        load(context, "System.Private.CoreLib.dll", 1);
        load(context, "System.Runtime.dll", 1);
        // Missing section, marker, size, caller, types, direction, count,
        // then both argument/interface/constructor tuples.
        for (unsigned i = 0; i < 14; ++i) rejected(context, image, 77, NCR_BAD_IMAGE);
        CHECK(api->seal_static(context, 77) == NCR_OK);
        puts("activation proof verified before first call");
        CHECK(invoke(context, image, "TypeCases", "FactoryEqual", 0) == 1);
        CHECK(invoke(context, image, "TypeCases", "FactoryEqual", 17) == 0);
        CHECK(common->base.close(context) == NCR_OK);
        return 0;
    }
    if (strcmp(argv[1], "retry") == 0) {
        retry();
        return 0;
    }
    if (strcmp(argv[1], "cross") == 0) {
        cross_entry(1);
        cross_entry(0);
        return 0;
    }
    const int managed = strcmp(argv[1], "managed") == 0;
    const NCR_Status expected = (NCR_Status)atoi(argv[2]);
    run(managed, expected, 0);
    run(managed, expected, 1);
    printf("C11 host %s seal_static=%d and ordinary seal passed\n", argv[1], expected);
    return 0;
}
