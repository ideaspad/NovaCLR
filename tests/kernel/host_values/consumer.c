/* Compile using only the installed public header and archive. */
#include <novaclr/api.h>

#include <assert.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static_assert(sizeof(NCR_Value) == 16 && offsetof(NCR_Value, bits) == 8, "wire value");
static_assert(offsetof(NCR_ApiR8, resolve_values) == sizeof(NCR_ApiR7), "unchanged prefix");
static_assert(sizeof(NCR_ApiR8) == (sizeof(void*) == 8 ? 144 : 76), "table");
static_assert(sizeof(NCR_Callback) == (sizeof(void*) == 8 ? 32 : 24), "callback");

static const NCR_ApiR8 *api;
static const NCR_ApiR1 *scalar;
static NCR_Handle context, image;
static NCR_Callback binding;
static const NCR_Value marker = {99, 77, UINT64_MAX};

static void fail(int line, const char *expr) {
    fprintf(stderr, "consumer.c:%d %s\n", line, expr);
    if (scalar) {
        uint8_t text[512];
        uint32_t needed = 0;
        NCR_FailureInfo info;
        if (scalar->failure_info(1, &info, sizeof(info), &needed) == NCR_OK &&
            scalar->base.diagnostic(text, sizeof(text), &needed) == NCR_OK)
            fprintf(stderr, "status=%d stage=%u image=%" PRIu64 " token=%08x il=%08x steps=%" PRIu64 " %s\n",
                info.status, info.stage, info.image, info.token, info.il_offset, info.steps, (char *)text);
    }
    exit(EXIT_FAILURE);
}
#define CHECK(expr) do { if (!(expr)) fail(__LINE__, #expr); } while (0)

static NCR_Bytes bytes(const char *name) {
    NCR_Bytes span = {(const uint8_t *)name, (uint32_t)strlen(name)};
    return span;
}

static NCR_Handle load(const char *path, int framework) {
    FILE *f = NULL;
    CHECK(fopen_s(&f, path, "rb") == 0 && f);
    CHECK(fseek(f, 0, SEEK_END) == 0);
    const long length = ftell(f);
    CHECK(length > 0 && fseek(f, 0, SEEK_SET) == 0);
    uint8_t *data = (uint8_t *)malloc((size_t)length);
    CHECK(data && fread(data, 1, (size_t)length, f) == (size_t)length);
    CHECK(fclose(f) == 0);
    NCR_Handle handle = 0;
    const NCR_Bytes view = {data, (uint32_t)length};
    CHECK((framework ? api->base.base.base.load_framework(context, view, &handle)
                     : scalar->load(context, view, &handle)) == NCR_OK);
    memset(data, 0, (size_t)length);
    free(data);
    return handle;
}

static void open_domain(void) {
    CHECK(scalar->base.create(&context) == NCR_OK);
    image = load("Values.dll", 0);
    load("System.Private.CoreLib.dll", 1);
    load("System.Runtime.dll", 1);
    load("System.Collections.dll", 1);
    CHECK(scalar->seal(context) == NCR_OK);
    binding.image = image;
}

static NCR_Handle resolve(const char *name, const char *signature) {
    NCR_Handle method = 0;
    CHECK(api->resolve_values(context, image, bytes("Independent.Values"), bytes(name),
        bytes(signature), &method) == NCR_OK && method);
    return method;
}

static NCR_Value value(uint32_t kind, uint64_t bits) {
    NCR_Value item = {kind, 0, bits};
    return item;
}

static NCR_Value invoke(const char *name, const char *signature, const NCR_Value *args,
                        uint32_t count, const NCR_Callback *callback, uint32_t type) {
    const NCR_Handle method = resolve(name, signature);
    NCR_Handle error = UINT64_MAX;
    NCR_Value output = marker;
    CHECK(api->invoke_values(context, method, args, count, callback, &output, &error) == NCR_OK);
    CHECK(error == UINT64_MAX && output.kind == type && !output.reserved);
    if (type == NCR_VALUE_I32 || type == NCR_VALUE_F32) CHECK(output.bits <= UINT32_MAX);
    return output;
}

static void rejected(NCR_Handle method, const NCR_Value *arg, const NCR_Callback *grant, NCR_Status expected) {
    NCR_Handle error = UINT64_MAX;
    NCR_Value output = marker;
    CHECK(api->invoke_values(context, method, arg, 1, grant, &output, &error) == expected);
    CHECK(memcmp(&output, &marker, sizeof(output)) == 0 && error == UINT64_MAX);
    NCR_FailureInfo info;
    uint32_t needed = 0;
    CHECK(scalar->failure_info(1, &info, sizeof(info), &needed) == NCR_OK);
    CHECK(info.status == expected);
    if (expected == NCR_CALLBACK_FAILED) {
        CHECK(info.stage == NCR_STAGE_EXECUTE && info.steps > 0);
        CHECK(info.effects == (NCR_EFFECT_ENTERED | NCR_EFFECT_MAY_HAVE_WRITTEN));
        CHECK(info.disposition == NCR_DISPOSITION_CLOSE_ONLY);
    } else {
        CHECK(info.steps == 0 && info.effects == 0);
    }
}

struct State { unsigned calls; int fail; };
static NCR_Status NCR_CALL callback(void *opaque, int32_t input, int32_t *output) {
    struct State *state = (struct State *)opaque;
    ++state->calls;
    CHECK(scalar->base.close(context) == NCR_WRONG_STATE);
    CHECK(api->release_ref(context, UINT64_MAX) == NCR_WRONG_STATE);
    *output = input * 3 + 5;
    return state->fail ? NCR_BAD_ARGUMENT : NCR_OK;
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base) == NCR_OK && base->size >= sizeof(NCR_ApiR8));
    api = (const NCR_ApiR8 *)base;
    scalar = &api->base.base.base.base;
    for (size_t i = 0; i < 5; ++i) {
        const uint32_t lengths[] = {sizeof(NCR_Api), sizeof(NCR_ApiR1), sizeof(NCR_ApiR3),
            sizeof(NCR_ApiR6), sizeof(NCR_ApiR7)};
        const NCR_Api *old = NULL;
        CHECK(ncr_query(NCR_API_MAJOR, lengths[i], &old) == NCR_OK && old == base);
    }
    struct State state = {0, 0};
    binding.token = (uint32_t)strtoul(argv[1], NULL, 16);
    binding.invoke = callback;
    binding.user = &state;
    printf("Map,%08X\n", binding.token);
    open_domain();
    NCR_Handle invalid = UINT64_MAX;
    CHECK(api->resolve_values(context, image, bytes("Independent.Values"), bytes("Long"),
        bytes("i32(i64,i32)"), &invalid) == NCR_RESOLUTION_FAILED && invalid == UINT64_MAX);
    CHECK(api->resolve_values(context, image, bytes("Independent.Values"), bytes("Long"),
        bytes("i64(i64, i32)"), &invalid) == NCR_BAD_ARGUMENT && invalid == UINT64_MAX);
    const NCR_Value start = value(NCR_VALUE_I32, 37);
    NCR_Value pair[2];
    pair[0] = invoke("Make", "object(i32)", &start, 1, NULL, NCR_VALUE_OBJECT);
    pair[1] = invoke("Echo", "object(object)", pair, 1, NULL, NCR_VALUE_OBJECT);
    CHECK(pair[0].bits && pair[1].bits && pair[0].bits != pair[1].bits);
    printf("Read,%d\n", (int32_t)invoke("Read", "i32(object)", pair, 1, NULL, NCR_VALUE_I32).bits);
    printf("Same,%d\n", (int32_t)invoke("Same", "i32(object,object)", pair, 2, NULL, NCR_VALUE_I32).bits);
    const NCR_Value update[] = {pair[1], {NCR_VALUE_I32, 0, 5}};
    printf("Update,%d\n", (int32_t)invoke("Update", "i32(object,i32)", update, 2, NULL, NCR_VALUE_I32).bits);
    CHECK(api->release_ref(context, pair[1].bits) == NCR_OK);
    CHECK(api->release_ref(context, pair[1].bits) == NCR_STALE_HANDLE);
    /* Only the host lease retains the object at this collection. */
    CHECK(invoke("Sweep", "i32(i32)", &start, 1, NULL, NCR_VALUE_I32).bits == 37);
    NCR_Handle read = resolve("Read", "i32(object)");
    rejected(read, &pair[1], NULL, NCR_STALE_HANDLE);
    printf("After,%d\n", (int32_t)invoke("Read", "i32(object)", pair, 1, NULL, NCR_VALUE_I32).bits);
    const NCR_Value nil = value(NCR_VALUE_OBJECT, 0);
    const NCR_Value empty = invoke("Echo", "object(object)", &nil, 1, NULL, NCR_VALUE_OBJECT);
    CHECK(!empty.bits);
    printf("Empty,%d\n", (int32_t)invoke("Read", "i32(object)", &empty, 1, NULL, NCR_VALUE_I32).bits);
    const NCR_Value arg = value(NCR_VALUE_I32, 11);
    const NCR_Handle apply = resolve("Apply", "i32(i32)");
    rejected(apply, &arg, NULL, NCR_UNSUPPORTED);
    NCR_Callback wrong = binding;
    wrong.invoke = NULL;
    rejected(apply, &arg, &wrong, NCR_BAD_ARGUMENT);
    wrong = binding;
    wrong.reserved = 1;
    rejected(apply, &arg, &wrong, NCR_BAD_ARGUMENT);
    wrong = binding;
    ++wrong.token;
    rejected(apply, &arg, &wrong, NCR_UNSUPPORTED);
    rejected(resolve("Denied", "i32(i32)"), &arg, &wrong, NCR_UNSUPPORTED);
    rejected(resolve("Sweep", "i32(i32)"), &arg, &binding, NCR_UNSUPPORTED);
    CHECK(!state.calls);
    printf("Apply,%d\n", (int32_t)invoke("Apply", "i32(i32)", &arg, 1, &binding, NCR_VALUE_I32).bits);
    CHECK(state.calls == 1);
    rejected(apply, &arg, NULL, NCR_UNSUPPORTED);
    printf("Twice,%d\n", (int32_t)invoke("Twice", "i32(i32)", &arg, 1, &binding, NCR_VALUE_I32).bits);
    CHECK(state.calls == 3);
    const NCR_Value wide[] = {{NCR_VALUE_I64, 0, UINT64_C(0x123456789abcde)}, {NCR_VALUE_I32, 0, (uint32_t)-17}};
    printf("Long,%" PRIu64 "\n", invoke("Long", "i64(i64,i32)", wide, 2, NULL, NCR_VALUE_I64).bits);
    const NCR_Value single = value(NCR_VALUE_F32, UINT32_C(0x80000000));
    printf("Single,%08X\n", (uint32_t)invoke("Single", "f32(f32)", &single, 1, NULL, NCR_VALUE_F32).bits);
    const NCR_Value real = value(NCR_VALUE_F64, UINT64_C(0x7ff80000000000c5));
    printf("Double,%016" PRIX64 "\n", invoke("Double", "f64(f64)", &real, 1, NULL, NCR_VALUE_F64).bits);
    const NCR_Value mix[] = {{NCR_VALUE_F32, 0, 0x3fa00000}, {NCR_VALUE_I64, 0, 7},
        {NCR_VALUE_F64, 0, UINT64_C(0xc000000000000000)}, {NCR_VALUE_I32, 0, (uint32_t)-3}, pair[0]};
    printf("Mix,%016" PRIX64 "\n", invoke("Mix", "f64(f32,i64,f64,i32,object)", mix, 5, NULL, NCR_VALUE_F64).bits);
    const NCR_Handle raise = resolve("Raise", "i32(i32)");
    NCR_Value output = marker;
    NCR_Handle exception = 0;
    CHECK(api->invoke_values(context, raise, &arg, 1, NULL, &output, &exception) == NCR_MANAGED_EXCEPTION);
    CHECK(exception && memcmp(&output, &marker, sizeof(output)) == 0);
    NCR_FailureInfo failure;
    uint32_t needed = 0;
    CHECK(scalar->failure_info(1, &failure, sizeof(failure), &needed) == NCR_OK);
    CHECK(failure.status == NCR_MANAGED_EXCEPTION && failure.stage == NCR_STAGE_EXECUTE &&
          failure.method == raise && failure.image == image && failure.steps &&
          !(failure.effects & NCR_EFFECT_RESULT_COMMITTED) && failure.disposition == NCR_DISPOSITION_CONTINUE);
    CHECK(invoke("Sweep", "i32(i32)", &start, 1, NULL, NCR_VALUE_I32).bits == 37);
    const NCR_Value error = value(NCR_VALUE_OBJECT, exception);
    printf("Inspect,%d\n", (int32_t)invoke("Inspect", "i32(object)", &error, 1, NULL, NCR_VALUE_I32).bits);
    CHECK(api->release_ref(context, exception) == NCR_OK);
    const NCR_Value zero = value(NCR_VALUE_I32, 0);
    NCR_Value overlap = arg;
    CHECK(api->invoke_values(context, raise, &overlap, 1, NULL, &overlap, NULL) == NCR_MANAGED_EXCEPTION);
    CHECK(memcmp(&overlap, &arg, sizeof(overlap)) == 0);
    overlap = zero;
    CHECK(api->invoke_values(context, raise, &overlap, 1, NULL, &overlap, NULL) == NCR_OK);
    CHECK(overlap.kind == NCR_VALUE_I32 && overlap.bits == 97);
    printf("Recovered,%d\n", (int32_t)invoke("Raise", "i32(i32)", &zero, 1, NULL, NCR_VALUE_I32).bits);
    rejected(raise, &single, NULL, NCR_BAD_ARGUMENT);
    NCR_Value bad = value(NCR_VALUE_I32, UINT64_MAX);
    rejected(raise, &bad, NULL, NCR_BAD_ARGUMENT);
    bad = zero;
    bad.reserved = 1;
    rejected(raise, &bad, NULL, NCR_BAD_ARGUMENT);
    bad = value(NCR_VALUE_OBJECT, image);
    rejected(read, &bad, NULL, NCR_BAD_ARGUMENT);
    CHECK(api->release_ref(context, 0) == NCR_BAD_ARGUMENT);
    CHECK(api->invoke_values(context, raise, &zero, 1, NULL, &output, &output.bits) == NCR_BAD_ARGUMENT);
    int32_t oldResult = 12345;
    CHECK(scalar->invoke_i32(context, raise, NULL, 0, &oldResult) == NCR_BAD_ARGUMENT && oldResult == 12345);
    NCR_Handle oldMethod = 0;
    CHECK(scalar->resolve(context, image, bytes("Independent.Values"), bytes("Sweep"), bytes("i32(i32)"),
        &oldMethod) == NCR_OK);
    rejected(oldMethod, &zero, NULL, NCR_BAD_ARGUMENT);
    /* Changing only the kind byte must not authorize either call path. */
    const uint64_t serial = UINT64_C(0x00ffffffffffffff);
    rejected((raise & ~serial) | (oldMethod & serial), &zero, NULL, NCR_BAD_ARGUMENT);
    CHECK(scalar->invoke_i32(context, (oldMethod & ~serial) | (raise & serial), &oldResult, 1,
        &oldResult) == NCR_BAD_ARGUMENT && oldResult == 12345);
    uint64_t timer = UINT64_MAX;
    CHECK(api->base.start_timer(context, oldMethod, 1, 1, &timer) == NCR_WRONG_STATE && timer == UINT64_MAX);
    CHECK(scalar->invoke_i32(context, oldMethod, &oldResult, 1, &oldResult) == NCR_OK && oldResult == 12345);
    const NCR_Handle oldImage = image;
    CHECK(scalar->base.close(context) == NCR_OK);
    open_domain();
    rejected(read, &pair[0], NULL, NCR_STALE_HANDLE);
    read = resolve("Read", "i32(object)");
    rejected(read, &pair[0], NULL, NCR_STALE_HANDLE);
    CHECK(api->release_ref(context, pair[0].bits) == NCR_STALE_HANDLE);
    wrong = binding;
    wrong.image = oldImage;
    rejected(resolve("Apply", "i32(i32)"), &arg, &wrong, NCR_STALE_HANDLE);
    state.fail = 1;
    rejected(resolve("Twice", "i32(i32)"), &arg, &binding, NCR_CALLBACK_FAILED);
    CHECK(state.calls == 4);
    rejected(read, &nil, NULL, NCR_WRONG_STATE);
    CHECK(scalar->base.close(context) == NCR_OK);
    return 0;
}
