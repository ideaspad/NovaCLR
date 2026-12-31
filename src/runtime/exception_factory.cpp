#include "vm/exception_driver.h"

#include "bcl/net10/core_bootstrap.h"
#include "types/assignability.h"
#include "vm/managed_access.h"
#include "vm/managed_heap.h"

#include <vector>

namespace novaclr::vm {
namespace {

// Inputs are validated UTF-8 slices from the defining image's #Strings heap.
// The runtime reports the metadata namespace and simple name. In particular,
// generic arity is retained and a nested type does not prepend its parent.
std::vector<std::uint8_t> initializer_name(types::InstantiationTable& table, std::uint32_t owner) {
    const auto definition = table.type(owner).definition;
    if ((definition.token >> 24) != 2) {
        throw Failure{Error::InternalError, "initializer owner is not a type definition"};
    }
    const auto& metadata = table.scope().image(definition.image).tables();
    const auto ns = metadata.string(metadata.column(definition.token, 2));
    const auto name = metadata.string(metadata.column(definition.token, 1));
    if (name.empty() || ns.size() > UINT32_MAX / 2 - 1 ||
        name.size() > UINT32_MAX / 2 - 1 - ns.size()) {
        throw Failure{Error::LimitExceeded, "invalid initializer name size"};
    }

    std::vector<std::uint8_t> bytes;
    bytes.reserve(2 * (ns.size() + name.size() + 1));
    auto unit = [&](std::uint32_t value) {
        bytes.push_back(static_cast<std::uint8_t>(value));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    };
    auto append = [&](std::string_view part) {
        for (std::size_t i = 0; i < part.size();) {
            const auto lead = static_cast<std::uint8_t>(part[i++]);
            const auto rest = lead < 0x80 ? 0u : lead < 0xe0 ? 1u : lead < 0xf0 ? 2u : 3u;
            if (rest > part.size() - i) {
                throw Failure{Error::BadImage, "truncated UTF-8 in initializer name"};
            }
            std::uint32_t scalar = rest ? lead & (0x3fu >> rest) : lead;
            for (unsigned j = 0; j < rest; ++j) {
                scalar = (scalar << 6) | (static_cast<std::uint8_t>(part[i++]) & 0x3fu);
            }
            if (scalar > 0xffff) {
                scalar -= 0x10000;
                unit(0xd800 + (scalar >> 10));
                unit(0xdc00 + (scalar & 0x3ff));
            } else {
                unit(scalar);
            }
        }
    };
    if (!ns.empty()) {
        append(ns);
        unit('.');
    }
    append(name);
    return bytes;
}

}  // namespace

// Composition point for implicit VM throws only. Explicit newobj still enters
// its actual constructor. Resolve the trusted seed and both offsets before
// allocating; the reference is published by the caller before the next stop.
gc::ObjectRef ExceptionDriver::exception_object(std::string_view name) {
    const bcl::CoreBootstrap core(table_);
    const auto type = core.implicit_exception_type(name);
    const auto seed = core.exception(type);
    const auto hresult = layouts_.field_offset(seed.hresult_field);
    const auto xcode = layouts_.field_offset(seed.xcode_field);
    const auto object = heap_.allocate(type);
    const auto data = ManagedAccess::payload(heap_.heap(), object);
    data.slice(hresult, 4).store_bits(seed.hresult);
    data.slice(xcode, 4).store_bits(seed.xcode);
    return object;
}

gc::ObjectRef ExceptionDriver::wrap_initializer(std::uint32_t owner, gc::ObjectRef inner,
                                                void (*collect)(void*), void* context) {
    const bcl::CoreBootstrap core(table_);
    if (!types::compatible(table_, heap_.type_id(inner), core.type(bcl::CoreType::Exception))) {
        throw Failure{Error::InternalError, "initializer failure is not an exception"};
    }
    const auto seed = core.initialization_failure();
    const auto hresult = layouts_.field_offset(seed.exception.hresult_field);
    const auto xcode = layouts_.field_offset(seed.exception.xcode_field);
    const auto inner_field = layouts_.field_offset(seed.inner_exception_field);
    const auto name_field = layouts_.field_offset(seed.type_name_field);
    const auto name = initializer_name(table_, owner);
    const auto string_type = core.type(bcl::CoreType::String);
    // Both descriptors are ready before entering the no-stop allocation
    // window. No managed callback or collection may run until publication.
    const auto& string_descriptor = heap_.descriptor(string_type);
    const auto& wrapper_descriptor = heap_.descriptor(seed.type);
    const auto length = static_cast<std::uint32_t>(name.size() / 2);
    if (collect && heap_.heap().should_collect(string_descriptor, length, wrapper_descriptor)) {
        collect(context);
    }
    const auto text = heap_.allocate_string(string_type, {name.data(), static_cast<std::uint32_t>(name.size())});
    const auto object = heap_.allocate(seed.type);
    const auto data = ManagedAccess::payload(heap_.heap(), object);
    data.slice(hresult, 4).store_bits(seed.exception.hresult);
    data.slice(xcode, 4).store_bits(seed.exception.xcode);
    data.slice(inner_field, sizeof(std::uintptr_t)).store_reference(inner);
    data.slice(name_field, sizeof(std::uintptr_t)).store_reference(text);
    return object;
}

}  // namespace novaclr::vm
