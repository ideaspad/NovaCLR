#include "novaclr.h"

#include "context.h"
#include "diagnostic.h"
#include "invoke.h"
#include "metadata/image.h"
#include "metadata/utf8.h"
#include "vm/registry.h"

#include <cstddef>
#include <cstdio>
#include <new>
#include <stdexcept>
#include <string_view>

namespace novaclr::host {
namespace {

constexpr std::size_t max_name_bytes = 1024;
constexpr std::size_t max_signature_bytes = 4096;

bool read_text(const char* text, std::size_t limit, std::string_view& out) noexcept {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    // The limit excludes the terminator. Stop at the first NUL even when
    // the caller supplied fewer than limit + 1 readable bytes.
    for (std::size_t length = 1; length <= limit; ++length) {
        if (text[length] == '\0') {
            out = std::string_view(text, length);
            return metadata::valid_utf8(out);
        }
    }
    return false;
}

// Guard all allocations, including candidate parsing and table growth, against
// nested host calls. Only a validated result leaves the C++ boundary.
template<typename Operation>
int32_t with_registry(uint64_t context, uint64_t& out, Operation operation) noexcept {
    vm::Registry* registry = nullptr;
    const int32_t status = get_registry(context, registry);
    if (status != 0) {
        return status;
    }
    ExecutionScope scope(context);
    if (scope.status() != 0) {
        return scope.status();
    }
    try {
        uint64_t candidate = 0;
        const int32_t result = operation(*registry, candidate);
        if (result == 0) {
            out = candidate;
        }
        return result;
    } catch (const metadata::ParseError& error) {
        char message[512]{};
        std::snprintf(message, sizeof(message), "load: file_offset=%zu: %s",
                      error.offset, error.reason);
        return fail(error.status, message);
    } catch (const std::bad_alloc&) {
        return fail(7, "loader: allocation failed");
    } catch (const std::length_error&) {
        return fail(7, "loader: container size limit exceeded");
    } catch (...) {
        return fail(6, "loader: unexpected internal exception");
    }
}

}  // namespace
}  // namespace novaclr::host

extern "C" int32_t novaclr_load(uint64_t context, const uint8_t* pe, uint32_t size,
                                uint64_t* assembly) {
    using namespace novaclr::host;
    if (pe == nullptr || size == 0 || assembly == nullptr) {
        return fail(2, "load: expected nonempty image and assembly output");
    }
    return with_registry(context, *assembly, [&](novaclr::vm::Registry& registry, uint64_t& out) {
        if (!registry.load(pe, size, out)) {
            return fail(7, "load: image, registry or handle limit exceeded");
        }
        invalidate_programs();
        return int32_t{0};
    });
}

extern "C" int32_t novaclr_resolve(uint64_t context, uint64_t assembly,
                                   const char* type_utf8, const char* name_utf8,
                                   const char* signature_utf8, uint64_t* method) {
    using namespace novaclr::host;
    std::string_view type, name, signature;
    if (method == nullptr || !read_text(type_utf8, max_name_bytes, type) ||
        !read_text(name_utf8, max_name_bytes, name) ||
        !read_text(signature_utf8, max_signature_bytes, signature) ||
        signature.find_first_of(" \t\n\r\v\f") != std::string_view::npos) {
        return fail(2, "resolve: expected bounded UTF-8 names, compact signature and output");
    }
    return with_registry(context, *method, [&](novaclr::vm::Registry& registry, uint64_t& out) {
        const int32_t status = registry.resolve(assembly, type, name, signature, out);
        switch (status) {
            case 0:
                return status;
            case 2:
                return fail(status, "resolve: invalid or expired assembly handle");
            case 4:
                return fail(status, "resolve: no unique match for the complete signature");
            case 5:
                return fail(status, "resolve: unsupported method");
            default:
                return fail(status, "resolve: method handle limit exceeded");
        }
    });
}
