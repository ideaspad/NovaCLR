/* An installed-SDK-only C11 consumer. No CLR host, runtime-private headers,
 * metadata reader or generated answer tables are linked into this process. */
#include <novaclr/api.h>

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); \
} } while (0)

static const NCR_ApiR1 *api;
static NCR_Handle context;
static const int32_t sentinel = INT32_C(0x526E5A31);

static NCR_Bytes text(const char *s) {
    NCR_Bytes view = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return view;
}

static NCR_FailureInfo snapshot(void) {
    NCR_FailureInfo info;
    uint32_t size = 0;
    CHECK(api->failure_info(NCR_FAILURE_VERSION, &info, sizeof(info), &size) == NCR_OK);
    CHECK(size == sizeof(info) && info.version == NCR_FAILURE_VERSION && info.size == size);
    if (info.status != NCR_OK) {
        uint8_t diagnostic[512];
        uint32_t needed = 0;
        CHECK(api->base.diagnostic(diagnostic, sizeof(diagnostic), &needed) == NCR_OK && needed > 1);
        fprintf(stderr, "request=%" PRIu64 " status=%" PRId32 " stage=%" PRIu32
                " effects=%" PRIu32 " health=%" PRIu32 " next=%" PRIu32 " steps=%" PRIu64
                " image=%" PRIu64 " method=%" PRIu64 " token=%08" PRIx32 " il=%08" PRIx32 " reason=%s\n",
                info.request_id, info.status, info.stage, info.effects, info.health,
                info.disposition, info.steps, info.image, info.method, info.token, info.il_offset,
                (const char *)diagnostic);
    }
    return info;
}

static void start(void) {
    context = 0;
    CHECK(api->base.create(&context) == NCR_OK && context != 0);
}

static NCR_Handle load(const char *path) {
    FILE *file = NULL;
    CHECK(fopen_s(&file, path, "rb") == 0 && file);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t *data = (uint8_t *)malloc((size_t)length);
    CHECK(data && fread(data, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    const NCR_Bytes pe = {data, (uint32_t)length};
    NCR_Handle image = 0;
    NCR_Status status = api->load(context, pe, &image);
    free(data);
    fprintf(stderr, "load %s status=%" PRId32 "\n", path, status);
    CHECK(status == NCR_OK && image != 0);
    return image;
}

static NCR_Handle resolve(NCR_Handle image, const char *type, const char *name, const char *sig) {
    NCR_Handle method = 0;
    CHECK(api->resolve(context, image, text(type), text(name), text(sig), &method) == NCR_OK);
    CHECK(method != 0);
    return method;
}

static NCR_Handle entry(NCR_Handle image, const char *name) {
    return resolve(image, "Sample.Calls", name, "i32(i32)");
}

static int32_t invoke(NCR_Handle method, int32_t x) {
    int32_t result = sentinel;
    NCR_Status status = api->invoke_i32(context, method, &x, 1, &result);
    NCR_FailureInfo info = snapshot();
    CHECK(status == NCR_OK && info.status == NCR_OK && result != sentinel);
    return result;
}

static void check_value(const char *name, int32_t value, int32_t expected) {
    printf("%s,%" PRId32 "\n", name, value);
    CHECK(value == expected);
}

static NCR_FailureInfo reject(NCR_Handle method, NCR_Status expected) {
    int32_t x = 7;
    int32_t result = sentinel;
    NCR_Status status = api->invoke_i32(context, method, &x, 1, &result);
    NCR_FailureInfo info = snapshot();
    CHECK(status == expected && result == sentinel);
    CHECK(info.context == context && info.status == status && info.request_id != 0);
    CHECK(!(info.effects & NCR_EFFECT_RESULT_COMMITTED));
    return info;
}

static void check_budget(NCR_Handle image) {
    NCR_Handle writes = entry(image, "Writes");
    NCR_Handle after_write = entry(image, "AfterWrite");
    NCR_FailureInfo clean = reject(entry(image, "ReadOnly"), NCR_LIMIT_EXCEEDED);
    CHECK(clean.stage == NCR_STAGE_EXECUTE && clean.steps == 1000000 && clean.il_offset == 0);
    CHECK(clean.effects == NCR_EFFECT_ENTERED && clean.health == NCR_HEALTH_HEALTHY);
    CHECK(clean.disposition == NCR_DISPOSITION_CONTINUE && invoke(writes, 0) == 1);
    NCR_FailureInfo dirty = reject(after_write, NCR_LIMIT_EXCEEDED);
    CHECK(dirty.stage == NCR_STAGE_EXECUTE && dirty.steps == 1000000 && dirty.il_offset == 0);
    CHECK(dirty.effects == (NCR_EFFECT_ENTERED | NCR_EFFECT_MAY_HAVE_WRITTEN));
    CHECK(dirty.health == NCR_HEALTH_FAULTED && dirty.disposition == NCR_DISPOSITION_CLOSE_ONLY);
    CHECK(clean.token != 0 && dirty.token == clean.token && dirty.method == after_write);
    CHECK(clean.request_id != dirty.request_id);
    NCR_FailureInfo blocked = reject(writes, NCR_WRONG_STATE);
    CHECK(blocked.health == NCR_HEALTH_FAULTED && blocked.disposition == NCR_DISPOSITION_CLOSE_ONLY);
    CHECK(blocked.effects == 0 && blocked.steps == 0);
    NCR_Handle unchanged = UINT64_MAX;
    CHECK(api->resolve(context, image, text("Sample.Calls"), text("Offset"), text("i32(i32)"),
                       &unchanged) == NCR_WRONG_STATE && unchanged == UINT64_MAX);
    CHECK(api->seal(context) == NCR_WRONG_STATE);
    CHECK(api->base.close(context) == NCR_OK);
}

static void check_valid(const char *route) {
    start();
    NCR_Handle provider;
    NCR_Handle image;
    const int delta = !strcmp(route, "forwarded") ? -1 : (!strcmp(route, "back") ? 2 : 0);
    if (!strcmp(route, "forwarded")) {
        provider = load("Destination.dll");
        load("forward/Provider.dll");
        image = load("Calls.dll");
    } else {
        image = load("Calls.dll");
        provider = load(!strcmp(route, "back") ? "back/Provider.dll" : "Provider.dll");
    }
    NCR_Handle cases = load("KernelCases.dll");
    NCR_Handle probe = load("Probe.dll");
    CHECK(api->seal(context) == NCR_OK);
    NCR_Handle statics = resolve(cases, "Nova.Tests.KernelCases", "Statics", "i32(i32)");
    NCR_Handle isolated = entry(image, "Isolated");
    puts("case,result");
    check_value("statics", invoke(statics, 0), 112);
    NCR_Handle unchanged = UINT64_MAX;
    CHECK(api->resolve(context, image, text("Sample.Calls"), text("NotDeclared"), text("i32(i32)"),
                       &unchanged) == NCR_RESOLUTION_FAILED && unchanged == UINT64_MAX);
    CHECK(snapshot().stage == NCR_STAGE_RESOLVE);
    check_value("other-generics", invoke(isolated, 0), 13);
    check_value("same-token-1", invoke(resolve(cases, "Nova.Tests.KernelCases", "Clamp", "i32(i32)"), 19), 10);
    NCR_Handle two = resolve(probe, "Probe", "Clamp", "i32(i32,i32)");
    const int32_t args[] = {19, 8};
    int32_t result = sentinel;
    CHECK(api->invoke_i32(context, two, args, 2, &result) == NCR_OK);
    check_value("same-token-2", result, 8);
    check_value("same-token-3", invoke(entry(image, "Offset"), 19), 24);
    check_value("same-token-4", invoke(resolve(provider, "Upstream.Counter", "Scale", "i32(i32)"), 19), 56 + delta);
    check_value("nested", invoke(entry(image, "Twice"), 5), 15);
    check_value("recursive", invoke(entry(image, "Sum"), 9), 45);
    check_value("cross-assembly", invoke(entry(image, "Remote"), 7), 22 + delta);
    NCR_Handle init = entry(image, "Initialized");
    check_value("before-cctor", invoke(init, 0), 0);
    check_value("first-cctor", invoke(init, 1), 142);
    check_value("repeat-cctor", invoke(init, 1), 142);
    check_value("statics-next", invoke(statics, 0), 324);
    check_value("other-generics-next", invoke(isolated, 0), 36);
    check_value("write-then-call", invoke(entry(image, "Pending"), 7), 22 + delta);
    check_value("writes", invoke(entry(image, "Writes"), 0), 1);
    check_budget(image);

    start();
    image = load("Calls.dll");
    cases = load("KernelCases.dll");
    CHECK(api->seal(context) == NCR_OK);
    reject(statics, NCR_STALE_HANDLE);
    check_value("fresh", invoke(resolve(cases, "Nova.Tests.KernelCases", "Statics", "i32(i32)"), 0), 112);
    check_value("fresh-starts", invoke(entry(image, "Initialized"), 0), 0);
    CHECK(invoke(entry(image, "Writes"), 0) == 0);
    CHECK(api->base.close(context) == NCR_OK);
}

/* Pending contains a static write before its unresolved call. Failure must
 * occur during preparation, even though all files exist in the process cwd. */
enum Dependency { Missing, WrongVersion, ForwardCycle };

static void check_dependency(enum Dependency issue) {
    start();
    NCR_Handle image = load("Calls.dll");
    if (issue == ForwardCycle) {
        load("forward/Provider.dll");
        load("cycle/Destination.dll");
    } else if (issue == WrongVersion) {
        load("changed/Provider.dll");
    }
    CHECK(api->seal(context) == NCR_OK);
    NCR_Handle pending = entry(image, "Pending");
    NCR_FailureInfo info = reject(pending, issue == ForwardCycle ? NCR_BAD_IMAGE : NCR_RESOLUTION_FAILED);
    CHECK(info.stage == NCR_STAGE_PREPARE && info.effects == 0 && info.steps == 0);
    CHECK(info.health == NCR_HEALTH_HEALTHY && info.disposition == NCR_DISPOSITION_CONTINUE);
    CHECK(invoke(entry(image, "Writes"), 0) == 0);
    CHECK(api->base.close(context) == NCR_OK);
}

/* The host requested Pending or Remote in Calls.dll. Report the original
 * method handle together with the defining image and token of Scale. Move
 * that image between slots and through a forwarder to detect index mix-ups. */
static void check_remote_failure(const char *route, int spin) {
    start();
    NCR_Handle image;
    NCR_Handle target;
    const char *provider = spin ? "spin/Provider.dll" : "unsupported/Provider.dll";
    if (!strcmp(route, "forwarded")) {
        image = load("Calls.dll");
        load("forward/Provider.dll");
        target = load(spin ? "spin/Destination.dll" : "unsupported/Destination.dll");
    } else if (!strcmp(route, "back")) {
        target = load(provider);
        image = load("Calls.dll");
    } else {
        image = load("Calls.dll");
        target = load(provider);
    }
    CHECK(api->seal(context) == NCR_OK);
    NCR_Handle pending = entry(image, "Pending");
    NCR_Handle writes = entry(image, "Writes");
    NCR_Handle remote = entry(image, "Remote");
    NCR_Handle scale = resolve(target, "Upstream.Counter", "Scale", "i32(i32)");
    CHECK(image != target && scale != pending && scale != remote);
    if (!spin) {
        NCR_FailureInfo early = reject(pending, NCR_UNSUPPORTED);
        CHECK(early.image == target && early.method == pending && early.token == 0x06000001);
        CHECK(early.stage == NCR_STAGE_PREPARE && early.il_offset == 1);
        CHECK(early.effects == 0 && early.steps == 0);
        CHECK(early.health == NCR_HEALTH_HEALTHY && early.disposition == NCR_DISPOSITION_CONTINUE);
        CHECK(invoke(writes, 0) == 0);
    } else {
        NCR_FailureInfo clean = reject(remote, NCR_LIMIT_EXCEEDED);
        CHECK(clean.image == target && clean.method == remote && clean.token == 0x06000001);
        CHECK(clean.stage == NCR_STAGE_EXECUTE && clean.il_offset == 0 && clean.steps == 1000000);
        CHECK(clean.effects == NCR_EFFECT_ENTERED && clean.health == NCR_HEALTH_HEALTHY);
        CHECK(clean.disposition == NCR_DISPOSITION_CONTINUE && invoke(writes, 0) == 0);
        NCR_FailureInfo dirty = reject(pending, NCR_LIMIT_EXCEEDED);
        CHECK(dirty.image == target && dirty.method == pending && dirty.token == 0x06000001);
        CHECK(dirty.stage == NCR_STAGE_EXECUTE && dirty.il_offset == 0 && dirty.steps == 1000000);
        CHECK(dirty.effects == (NCR_EFFECT_ENTERED | NCR_EFFECT_MAY_HAVE_WRITTEN));
        CHECK(dirty.health == NCR_HEALTH_FAULTED && dirty.disposition == NCR_DISPOSITION_CLOSE_ONLY);
        reject(writes, NCR_WRONG_STATE);
    }
    CHECK(api->base.close(context) == NCR_OK);
}

int main(int argc, char **argv) {
    CHECK(argc == 2 && (!strcmp(argv[1], "direct") || !strcmp(argv[1], "forwarded") || !strcmp(argv[1], "back")));
    const NCR_Api *base = NULL;
    CHECK(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR1), &base) == NCR_OK);
    CHECK(base && base->size >= sizeof(NCR_ApiR1));
    api = (const NCR_ApiR1 *)base;
    check_valid(argv[1]);
    check_dependency(Missing);
    check_dependency(WrongVersion);
    check_dependency(ForwardCycle);
    check_remote_failure(argv[1], 0);
    check_remote_failure(argv[1], 1);
    return EXIT_SUCCESS;
}
