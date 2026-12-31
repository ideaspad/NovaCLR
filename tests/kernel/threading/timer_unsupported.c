/* External C11 consumer for a Wasm32 build without native timers. */
#include <novaclr/api.h>

#include <string.h>

_Static_assert(sizeof(NCR_ApiR7) == 64, "Wasm32 R7 prefix");
_Static_assert(sizeof(NCR_AsyncProgress) == 40, "R7 progress layout");
_Static_assert(sizeof(NCR_CloseReport) == 32, "R7 terminal report layout");

#define REQUIRE(check) do { if (!(check)) return __LINE__; } while (0)
#define TEXT(s) ((NCR_Bytes){(const uint8_t *)(s), sizeof(s) - 1})

int check_timer_unsupported(const uint8_t *image, uint32_t size) {
    const NCR_Api *api = NULL;
    REQUIRE(ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR7), &api) == NCR_OK);
    REQUIRE(api && api->size >= sizeof(NCR_ApiR7) && api->major == NCR_API_MAJOR);
    const NCR_ApiR7 *timer = (const NCR_ApiR7 *)api;
    const NCR_ApiR1 *sync = &timer->base.base.base;
    const NCR_Bytes pe = {image, size};
    NCR_Handle context = 0, assembly = 0, method = 0;
    REQUIRE(api->create(&context) == NCR_OK);
    REQUIRE(sync->load(context, pe, &assembly) == NCR_OK);
    REQUIRE(sync->seal(context) == NCR_OK);
    REQUIRE(sync->resolve(context, assembly, TEXT("Nova.Tests.KernelCases"), TEXT("Clamp"),
                          TEXT("i32(i32)"), &method) == NCR_OK);

    uint64_t request = UINT64_MAX;
    REQUIRE(timer->start_timer(context, method, 0, 11, &request) == NCR_UNSUPPORTED);
    REQUIRE(request == UINT64_MAX);
    NCR_FailureInfo failure;
    uint32_t needed = 0;
    REQUIRE(sync->failure_info(NCR_FAILURE_VERSION, &failure, sizeof(failure), &needed) == NCR_OK);
    REQUIRE(needed == sizeof(failure) && failure.stage == NCR_STAGE_START_TIMER);
    REQUIRE(failure.status == NCR_UNSUPPORTED && failure.effects == 0 && failure.steps == 0);
    REQUIRE(failure.health == NCR_HEALTH_HEALTHY && failure.disposition == NCR_DISPOSITION_CONTINUE);

    REQUIRE(timer->cancel_timer(context, UINT64_C(0x0400000000000001)) == NCR_UNSUPPORTED);
    REQUIRE(timer->request_close(context) == NCR_UNSUPPORTED);
    NCR_AsyncProgress step;
    NCR_CloseReport report;
    memset(&step, 0xa5, sizeof(step));
    memset(&report, 0x5a, sizeof(report));
    const NCR_AsyncProgress original_step = step;
    const NCR_CloseReport original_report = report;
    needed = UINT32_MAX;
    REQUIRE(timer->advance(context, &step, &report, sizeof(report), &needed) == NCR_UNSUPPORTED);
    REQUIRE(memcmp(&step, &original_step, sizeof(step)) == 0 && needed == UINT32_MAX);
    REQUIRE(memcmp(&report, &original_report, sizeof(report)) == 0);

    const int32_t input = 11;
    int32_t result = 0;
    REQUIRE(sync->invoke_i32(context, method, &input, 1, &result) == NCR_OK && result == 10);
    REQUIRE(api->close(context) == NCR_OK);
    return 0;
}
