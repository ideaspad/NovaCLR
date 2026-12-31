// Reuse the common installed-header C11 loader without linking any VM headers.
#define main baseline_static_main
#include "../host.c"
#undef main

int main(int argc, char** argv) {
    const NCR_Api* table = NULL;
    CHECK(argc == 4 && ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR6), &table) == NCR_OK);
    api = (const NCR_ApiR6*)table;
    common = &api->base.base;
    NCR_Handle context = 0;
    CHECK(common->base.create(&context) == NCR_OK);
    const NCR_Handle app = load(context, "Consumer.dll", 0);
    load(context, "Supplier.dll", 0);
    load(context, "System.Private.CoreLib.dll", 1);
    load(context, "System.Runtime.dll", 1);
    if (strcmp(argv[3], "static") == 0) {
        CHECK(api->seal_static(context, 77) == NCR_OK);
    } else {
        CHECK(strcmp(argv[3], "interp") == 0 && common->seal(context) == NCR_OK);
    }
    const int32_t inputs[] = {-8, 0, 11, INT32_MIN, INT32_MAX};
    for (size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i) {
        const int32_t value = invoke(context, app, argv[1], argv[2], inputs[i]);
        printf("result,%d,%d\n", inputs[i], value);
    }
    CHECK(common->base.close(context) == NCR_OK);
    return 0;
}
