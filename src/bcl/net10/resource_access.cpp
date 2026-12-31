#include "resource_access.h"

#include "service_catalog.h"
#include "vm/assembly_borrow.h"
#include "vm/managed_heap.h"

#include <cstring>

namespace novaclr::bcl::net10 {
namespace {

using Index = std::uint32_t;
constexpr Index wrapper_token = 0x060085e4;
constexpr Index call_site = 0x15;

void require(bool ok, const char* message) {
    if (!ok) {
        throw Failure{Error::Unsupported, message, unknown_offset, call_site, wrapper_token};
    }
}

template<std::size_t N>
bool exact(Bytes bytes, const std::uint8_t (&expected)[N]) {
    return bytes.size == N && std::memcmp(bytes.data, expected, N) == 0;
}

void verify_consumer(const metadata::CliImage& image, Index owner, Index token) {
    // Local 0 is the assembly root, local 1 is the sole result alias, and
    // local 2 is the size. Only a null comparison and the read-only stream
    // constructor consume the returned window. Both lengths use local 2.
    constexpr std::uint8_t signature[] = {0x20, 0x01, 0x12, 0xa3, 0x28, 0x0e};
    constexpr std::uint8_t locals[] = {0x07, 0x03, 0x12, 0x9f, 0xa8, 0x0f, 0x05, 0x09};
    constexpr std::uint8_t code[] = {
        0x02, 0x0a, 0x12, 0x00, 0x73, 0xbd, 0x83, 0x00, 0x06, 0x03, 0x12, 0x02,
        0x28, 0xe4, 0x85, 0x00, 0x06, 0x0b, 0x07, 0x16, 0xe0, 0x2e, 0x0d, 0x02,
        0x07, 0x08, 0x6e, 0x08, 0x6e, 0x17, 0x73, 0x28, 0x86, 0x00, 0x06, 0x2a,
        0x14, 0x2a
    };
    const auto info = image.method(token);
    const auto body = image.body(token);
    const auto& rows = image.tables();
    require(info.owner == owner && info.name == "GetManifestResourceStream" &&
            info.flags == 0xc6 && !info.impl_flags && exact(info.signature, signature) &&
            body.max_stack == 5 && !body.init_locals && !body.has_eh && body.local_signature &&
            exact(rows.blob(rows.column(body.local_signature, 0)), locals) && exact(body.il, code),
            "Unverified manifest stream consumer");
}

void verify_wrapper(const metadata::CliImage& image, Index owner) {
    // stind.i4 zero, pin the size and marshalled UTF-16 name, call the
    // private import with those two aliases, clear both pins and return.
    constexpr std::uint8_t signature[] = {0x00, 0x03, 0x0f, 0x05, 0x11, 0x9f, 0x10, 0x0e, 0x10, 0x09};
    constexpr std::uint8_t locals[] = {0x07, 0x04, 0x0f, 0x09, 0x45, 0x10, 0x09, 0x0f, 0x01, 0x45, 0x10, 0x03};
    constexpr std::uint8_t code[] = {
        0x04, 0x16, 0x54, 0x04, 0x0b, 0x07, 0xe0, 0x0a, 0x03, 0x28, 0x9e, 0x7f,
        0x00, 0x06, 0x0d, 0x09, 0xe0, 0x0c, 0x02, 0x08, 0x06, 0x28, 0x21, 0x86,
        0x00, 0x06, 0x16, 0xe0, 0x0d, 0x16, 0xe0, 0x0b, 0x2a
    };
    const auto info = image.method(wrapper_token);
    const auto body = image.body(wrapper_token);
    const auto& rows = image.tables();
    require(info.owner == owner && info.name == "GetResource" &&
            info.flags == 0x91 && !info.impl_flags && exact(info.signature, signature) &&
            body.max_stack == 3 && !body.init_locals && !body.has_eh && body.local_signature &&
            exact(rows.blob(rows.column(body.local_signature, 0)), locals) && exact(body.il, code),
            "Unverified resource pin chain");
}

}  // namespace

ResourceAccess ResourceAccess::bind(types::InstantiationTable& table, types::Definition consumer,
                                    Index wrapper_offset, types::Definition wrapper,
                                    Index import_offset, types::Definition target) {
    const auto& scope = table.scope();
    const auto image = consumer.image;
    require(scope.core_library() == image && scope.is_framework(image) &&
            consumer.token == 0x060085e6 && wrapper_offset == 0x0c &&
            wrapper == types::Definition{image, wrapper_token} && import_offset == call_site &&
            target == types::Definition{image, 0x06008621},
            "Wrong resource import call chain");
    const auto owner = scope.find_type(image, "System.Reflection", "RuntimeAssembly");
    verify_consumer(scope.image(image), owner.token, consumer.token);
    verify_wrapper(scope.image(image), owner.token);
    require(classify_service(scope, target, {Service::ManifestResource}) == Service::ManifestResource,
            "Unexpected assembly resource import");
    const auto reader = table.entry(consumer);
    const auto method = table.bind_method(reader, wrapper.token);
    require(table.method(method).definition == wrapper &&
            table.method(table.bind_method(method, target.token)).definition == target,
            "Mismatched resource method instances");
    return ResourceAccess(table, reader, method);
}

vm::ResourceWindow ResourceAccess::open(vm::ManagedHeap& heap, const vm::AssemblyBorrow& assembly,
                                        vm::ManagedValues& values) const {
    if (&heap.instances() != &table_ || !assembly.belongs_to(heap) || !values.belongs_to(heap.heap()) ||
        !assembly.belongs_to(values)) {
        throw Failure{Error::StaleHandle, "Resource call belongs to another execution",
                      unknown_offset, call_site, wrapper_token};
    }
    const auto& scope = table_.scope();
    const auto image = assembly.image(scope);
    require(values.call_chain(consumer_, 0x0c, wrapper_, call_site), "Inactive resource call site");
    require(scope.core_library() == image && scope.is_framework(image),
            "Unverified manifest resource assembly");
    const auto size = values.address(2);
    // verify_consumer established ldloca.0 and ldloca.2. The same image
    // or scalar in a different active slot does not fulfill either borrow.
    require(assembly.from_caller_local(0) && size.is_caller_local(2),
            "Resource import arguments do not borrow the verified caller locals");
    require(size.writable_storage() && size.size_bytes() == 4 && !size.contains_reference() &&
            size.load_bits() == 0,
            "Missing zero-initialized resource length");
    const auto name = values.reference(1);
    require(name.address && heap.type_id(name) == table_.primitive(0x0e), "Expected a resource name");
    const auto units = vm::ManagedAccess::string_units(heap.heap(), name);
    const auto* bytes = heap.heap().data(name).data + units.offset_bytes();
    // AssemblyNative_GetResource takes LPCWSTR, with no explicit length.
    // Stop on a whole UTF-16 code unit, within the rooted string. Neither
    // the managed value nor exact metadata lookups use this convention.
    Index length = 0;
    while (length < units.size_bytes() && (bytes[length] || bytes[length + 1])) {
        length += 2;
    }
    require(length != 0, "Empty resource name requires managed exception handling");
    const auto resource = metadata::ManifestResource::find_utf16(scope.image(image), {bytes, length});
    require(resource.has_value(), "Resource miss requires ResourceResolve");
    const auto window = heap.resources().open(image, *resource);
    size.store_bits(window.size_bytes());
    return window;
}

}  // namespace novaclr::bcl::net10
