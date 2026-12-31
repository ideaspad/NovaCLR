/* C11, Windows x64. Run from the directory prepared by values.ps1. */
#include <novaclr/api.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "values.c:%d failed %s\n", __LINE__, #test); return EXIT_FAILURE; \
} } while (0)

typedef NCR_Status (NCR_CALL *Load)(NCR_Handle, NCR_Bytes, NCR_Handle *);

static NCR_Status load_file(Load load, NCR_Handle context, const char *name, NCR_Handle *image) {
    FILE *file = NULL;
    if (fopen_s(&file, name, "rb") != 0) return NCR_BAD_ARGUMENT;
    const long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NCR_BAD_IMAGE;
    }
    uint8_t *data = malloc((size_t)size);
    const NCR_Bytes pe = {data, (uint32_t)size};
    NCR_Status status = NCR_OUT_OF_MEMORY;
    if (data) status = fread(data, 1, pe.size, file) == pe.size ? load(context, pe, image) : NCR_BAD_IMAGE;
    fclose(file);
    free(data);
    return status;
}

static NCR_Bytes text(const char *s) {
    const NCR_Bytes bytes = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return bytes;
}

typedef struct Host {
    const NCR_ApiR8 *api;
    NCR_Handle context, image;
} Host;

static NCR_Status call(Host host, const char *name, const char *signature,
                       const NCR_Value *args, uint32_t count, NCR_Value *result) {
    NCR_Handle method = 0;
    NCR_Status status = host.api->resolve_values(host.context, host.image, text("Examples.ValueCells"),
                                                text(name), text(signature), &method);
    if (status != NCR_OK) return status;
    return host.api->invoke_values(host.context, method, args, count, NULL, result, NULL);
}

static int run(Host host) {
    const NCR_ApiR3 *r3 = &host.api->base.base.base;
    NCR_Handle framework = 0;
    CHECK(load_file(r3->base.load, host.context, "ValueCells.dll", &host.image) == NCR_OK);
    CHECK(load_file(r3->load_framework, host.context, "System.Private.CoreLib.dll", &framework) == NCR_OK);
    CHECK(load_file(r3->load_framework, host.context, "System.Runtime.dll", &framework) == NCR_OK);
    CHECK(load_file(r3->load_framework, host.context, "System.Collections.dll", &framework) == NCR_OK);
    CHECK(r3->base.seal(host.context) == NCR_OK);

    /* Two independently releasable leases can identify one managed object. */
    const NCR_Value seed = {NCR_VALUE_I32, 0, 40};
    NCR_Value pair[2], result;
    CHECK(call(host, "Create", "object(i32)", &seed, 1, &pair[0]) == NCR_OK);
    CHECK(pair[0].kind == NCR_VALUE_OBJECT && pair[0].bits);
    CHECK(call(host, "Alias", "object(object)", pair, 1, &pair[1]) == NCR_OK);
    CHECK(pair[1].kind == NCR_VALUE_OBJECT && pair[1].bits && pair[0].bits != pair[1].bits);
    CHECK(call(host, "Same", "i32(object,object)", pair, 2, &result) == NCR_OK);
    CHECK(result.kind == NCR_VALUE_I32 && result.bits == 1);
    const uint64_t same = result.bits;
    const NCR_Value add[] = {pair[0], {NCR_VALUE_I32, 0, 2}};
    CHECK(call(host, "Add", "i32(object,i32)", add, 2, &result) == NCR_OK);
    CHECK(result.kind == NCR_VALUE_I32 && result.bits == 42);
    CHECK(host.api->release_ref(host.context, pair[0].bits) == NCR_OK);
    CHECK(call(host, "Read", "i32(object)", &pair[0], 1, &result) == NCR_STALE_HANDLE);
    CHECK(call(host, "Read", "i32(object)", &pair[1], 1, &result) == NCR_OK);
    CHECK(result.kind == NCR_VALUE_I32 && result.bits == 42);
    const uint64_t observed = result.bits;

    /* Copy IEEE bits without aliasing pointers. The upper 32 bits stay zero. */
    const float x = 1.25f;
    const double z = -0.5;
    uint32_t x_bits;
    uint64_t z_bits;
    memcpy(&x_bits, &x, sizeof(x_bits));
    memcpy(&z_bits, &z, sizeof(z_bits));
    const NCR_Value mix[] = {
        {NCR_VALUE_F32, 0, x_bits}, {NCR_VALUE_I64, 0, UINT64_C(4294967297)},
        {NCR_VALUE_F64, 0, z_bits}, {NCR_VALUE_I32, 0, (uint32_t)-2}, pair[1]
    };
    CHECK(call(host, "Mix", "f64(f32,i64,f64,i32,object)", mix, 5, &result) == NCR_OK);
    CHECK(result.kind == NCR_VALUE_F64 && !result.reserved);
    double total;
    memcpy(&total, &result.bits, sizeof(total));
    CHECK(total == 4294967337.75);
    CHECK(host.api->release_ref(host.context, pair[1].bits) == NCR_OK);
    const NCR_Value before = result;
    CHECK(call(host, "Read", "i32(object)", &pair[1], 1, &result) == NCR_STALE_HANDLE);
    CHECK(memcmp(&result, &before, sizeof(result)) == 0);
    printf("same=%" PRIu64 " value=%" PRIu64 " mix=%.2f\n", same, observed, total);
    return EXIT_SUCCESS;
}

int main(void) {
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR8), &base) == NCR_OK);
    CHECK(base && base->major == NCR_API_MAJOR && base->size >= sizeof(NCR_ApiR8));
    Host host = {(const NCR_ApiR8 *)base, 0, 0};
    CHECK(base->create(&host.context) == NCR_OK);
    const int result = run(host);
    if (result != EXIT_SUCCESS) {
        uint8_t message[512];
        uint32_t needed = 0;
        if (base->diagnostic(message, sizeof(message), &needed) == NCR_OK && needed > 1)
            fprintf(stderr, "%s\n", (const char *)message);
    }
    /* Close retires any remaining leases if an earlier check failed. */
    CHECK(base->close(host.context) == NCR_OK);
    return result;
}
