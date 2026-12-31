/* Windows x64 C11 host. Run with the reference suite's original KernelCases.dll.
 * This standalone process owns the context until CLOSED or process exit. */
#include <novaclr/api.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static NCR_Bytes text(const char *s) {
    NCR_Bytes bytes = {(const uint8_t *)s, (uint32_t)strlen(s)};
    return bytes;
}

static NCR_Status load_file(const NCR_ApiR1 *api, NCR_Handle context, const char *path, NCR_Handle *image) {
    FILE *file = NULL;
    if (fopen_s(&file, path, "rb") != 0) return NCR_BAD_ARGUMENT;
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NCR_BAD_IMAGE;
    }
    uint8_t *data = (uint8_t *)malloc((size_t)size);
    if (!data) {
        fclose(file);
        return NCR_OUT_OF_MEMORY;
    }
    const NCR_Bytes pe = {data, (uint32_t)size};
    NCR_Status status = fread(data, 1, pe.size, file) == pe.size
        ? api->load(context, pe, image) : NCR_BAD_IMAGE;
    fclose(file);
    free(data);
    return status;
}

static int pump(const NCR_ApiR7 *api, NCR_Handle context, uint64_t request) {
    int delivered = 0;
    int verified = 0;
    int released = 0;
    for (;;) {
        NCR_AsyncProgress step;
        NCR_CloseReport report;
        uint32_t needed = 0;
        NCR_Status status = api->advance(context, &step, &report, sizeof(report), &needed);
        if (status != NCR_OK) return 4;
        switch (step.event) {
        case NCR_EVENT_PENDING:
            /* An interactive host can return to its event loop here. */
            Sleep(1);
            break;
        case NCR_EVENT_COMPLETED:
        case NCR_EVENT_CANCELED:
        case NCR_EVENT_FAILED:
            if (delivered || step.request != request) return 5;
            delivered = 1;
            verified = step.event == NCR_EVENT_COMPLETED && step.result == 10 && step.steps > 0;
            printf("event=%u status=%d result=%d\n", step.event, step.status, step.result);
            if (api->request_close(context) != NCR_OK) return 6;
            break;
        case NCR_EVENT_RELEASED:
            if (released || step.request != request) return 7;
            released = 1;
            if (!delivered && api->request_close(context) != NCR_OK) return 8;
            break;
        case NCR_EVENT_CLOSED:
            if (needed != sizeof(report) || report.context != context || report.status != NCR_OK) return 9;
            return verified && released ? 0 : 10;
        default:
            return 11;
        }
    }
}

int main(int argc, char **argv) {
    const NCR_Api *table = NULL;
    if (argc != 2 || ncr_query(NCR_API_MAJOR, sizeof(NCR_ApiR7), &table) != NCR_OK ||
        !table || table->major != NCR_API_MAJOR || table->size < sizeof(NCR_ApiR7)) return 1;
    const NCR_ApiR7 *api = (const NCR_ApiR7 *)table;
    const NCR_ApiR1 *r1 = &api->base.base.base;
    NCR_Handle context = 0, image = 0, method = 0;
    if (table->create(&context) != NCR_OK) return 2;
    const int32_t value = 11;
    int32_t direct = 0;
    uint64_t request = 0;
    if (load_file(r1, context, argv[1], &image) != NCR_OK || r1->seal(context) != NCR_OK ||
        r1->resolve(context, image, text("Nova.Tests.KernelCases"), text("Clamp"),
                    text("i32(i32)"), &method) != NCR_OK ||
        r1->invoke_i32(context, method, &value, 1, &direct) != NCR_OK || direct != 10 ||
        api->start_timer(context, method, 5, value, &request) != NCR_OK) {
        table->close(context);
        return 3;
    }
    return pump(api, context, request);
}
