#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "loader/framework_input.h"
#include "metadata/cli_image.h"

#include <cstdio>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using novaclr::Bytes;
using novaclr::Error;
using novaclr::Failure;
using novaclr::bcl::net10::Service;
using novaclr::bcl::net10::classify_service;
using novaclr::bcl::net10::classify_service_at;
using novaclr::bcl::net10::matches_array_projection;
using novaclr::bcl::net10::matches_string_allocator;
using novaclr::bcl::net10::matches_string_constructor;
using novaclr::bcl::net10::supports_service;
using novaclr::bcl::net10::validate_collection;
using novaclr::il::Code;
using novaclr::loader::FrameworkInput;
using novaclr::loader::FrameworkRole;
using novaclr::types::BindingScope;
using novaclr::types::Definition;
using novaclr::metadata::CliImage;
using novaclr::metadata::PeMode;
using Buffer = std::vector<std::uint8_t>;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

Buffer read_file(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    check(size > 0 && size <= UINT32_MAX, "fixture size");
    Buffer data(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(data.data()), size);
    check(file.good(), "fixture read");
    return data;
}

Bytes view(const Buffer& bytes) {
    return {bytes.data(), static_cast<std::uint32_t>(bytes.size())};
}

template<class Action>
void rejects(Error expected, Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        check(failure.code == expected, failure.reason);
        return;
    }
    throw std::runtime_error("expected rejection");
}

Definition call(const BindingScope& scope, Definition caller, std::uint32_t position,
                Code opcode = Code::Call) {
    check(classify_service(scope, caller) == Service::Managed, "expected ordinary IL");
    const auto body = scope.image(caller.image).body(caller.token);
    for (const auto& instruction : novaclr::il::decode(body.il)) {
        if (instruction.il_offset == position && instruction.code == opcode) {
            return scope.method(caller.image, instruction.operand);
        }
    }
    throw std::runtime_error("missing managed call edge");
}

void verify_interior(const BindingScope& scope) {
    const auto& user = scope.image(0);
    const auto root = user.resolve_i32("Nova.Tests.KernelCases", "Interior", "i32(i32)");
    const auto ctor = call(scope, {0, root}, 0x0d, Code::Newobj);
    const auto object_ctor = call(scope, ctor, 1);
    check(object_ctor.image == scope.core_library() &&
          classify_service(scope, object_ctor) == Service::Managed, "Object constructor not managed");
    const auto body = scope.image(object_ctor.image).body(object_ctor.token);
    const auto il = novaclr::il::decode(body.il);
    check(il.size() == 1 && il[0].code == Code::Ret, "Object constructor IL");

    const auto reader = call(scope, {0, root}, 0x29);
    const auto collect = call(scope, reader, 0);
    const auto wrapper = call(scope, collect, 3);
    const auto imported = call(scope, wrapper, 9);
    check(collect == Definition{1, 0x060005da} && wrapper == Definition{1, 0x060005cd} &&
          imported == Definition{1, 0x06000612}, "wrong framework target");
    check(classify_service(scope, imported) == Service::Collect, "missing collection service");
    rejects(Error::Unsupported, [] { validate_collection(0, 2, 0); });
    rejects(Error::Unsupported, [] { validate_collection(-1, 0, 0); });
    rejects(Error::Unsupported, [] { validate_collection(-1, 2, 1); });
    validate_collection(-1, 2, 0);
}

void verify_catalog(const BindingScope& scope) {
    const auto& core = scope.image(1);
    const auto& user = scope.image(0);

    // Only the three original wrappers may call these two private FCALLs.
    const Definition assembly_wrapper{1, 0x06000720};
    const auto lookup = call(scope, assembly_wrapper, 1);
    check(lookup.token == 0x06000721 && classify_service_at(scope, assembly_wrapper, lookup) ==
          Service::GetAssemblyIfExists, "RuntimeTypeHandle.GetAssembly binding");
    rejects(Error::Unsupported, [&] { classify_service(scope, lookup); });
    rejects(Error::Unsupported, [&] { classify_service(scope, lookup, {Service::GetAssemblyIfExists}); });
    rejects(Error::Unsupported, [&] { classify_service_at(scope, {1, 0x06000706}, lookup); });
    const auto check_monitor = [&](Definition wrapper, std::uint32_t offset, Service expected) {
        const auto target = call(scope, wrapper, offset);
        check(classify_service_at(scope, wrapper, target) == expected, "monitor binding");
        rejects(Error::Unsupported, [&] { classify_service(scope, target); });
        rejects(Error::Unsupported, [&] { classify_service(scope, target, {expected}); });
        rejects(Error::Unsupported, [&] { classify_service_at(scope, {0, 0x06000001}, target); });
        const auto other = expected == Service::MonitorEnter ? 0x06003e3bu : 0x06003e36u;
        rejects(Error::Unsupported, [&] { classify_service_at(scope, {1, other}, target); });
    };
    check_monitor({1, 0x06003e2e}, 8, Service::MonitorEnter);
    check_monitor({1, 0x06003e36}, 0x11, Service::MonitorEnter);
    check_monitor({1, 0x06003e3b}, 8, Service::MonitorExit);
    check(classify_service(scope, {1, 0x060006eb}) == Service::Managed &&
          classify_service(scope, {1, 0x06000b36}) == Service::Managed &&
          classify_service(scope, {1, 0x06000b35}) == Service::Managed &&
          classify_service(scope, {1, 0x060006eb}, {Service::ObjectGetType}) == Service::ObjectGetType &&
          classify_service(scope, {1, 0x06000b36}, {Service::TypeInequality}) == Service::TypeInequality &&
          classify_service(scope, {1, 0x06000b35}, {Service::TypeEquality}) == Service::TypeEquality &&
          classify_service(scope, {1, 0x06000b35}, {Service::TypeInequality}) == Service::Managed &&
          !supports_service(Service::ObjectGetType) && !supports_service(Service::TypeInequality) &&
          !supports_service(Service::TypeEquality),
          "array type comparison must be a verified complete projection");
    rejects(Error::Unsupported, [&] { classify_service(scope, {1, 0x06003e31}); });
    rejects(Error::Unsupported, [&] { classify_service(scope, {1, 0x06003e39}); });
    check(matches_string_constructor(scope, {1, 0x060009ae}, false) &&
          matches_string_constructor(scope, {1, 0x060009af}, true) &&
          !matches_string_constructor(scope, {1, 0x060009ae}, true) &&
          !matches_string_constructor(scope, {1, 0x060009ad}, true) &&
          !matches_string_constructor(scope, {1, 0x06000000}, true) &&
          !matches_string_constructor(scope, {1, 0x06ffffff}, true) &&
          !matches_string_constructor(scope, {0, 0x06000001}, false), "string constructor identity");
    const auto allocator = call(scope, {1, 0x060009af}, 0x17);
    const auto allocate = call(scope, allocator, 0x0e);
    check(matches_string_allocator(scope, allocator) && !matches_string_allocator(scope, allocate) &&
          classify_service_at(scope, allocator, allocate) == Service::FastAllocateString,
          "string allocation wrapper");
    rejects(Error::Unsupported, [&] { classify_service_at(scope, {1, 0x060009af}, allocate); });
    const auto mark = call(scope, {1, 0x0600054d}, 7);
    const auto marshal = call(scope, mark, 0x0f);
    const auto terminal = call(scope, marshal, 0x18);
    check(classify_service_at(scope, marshal, terminal) == Service::RefuseFailFast &&
          !supports_service(Service::RefuseFailFast), "terminal import requires a driver refusal");
    rejects(Error::Unsupported, [&] { classify_service_at(scope, mark, terminal); });
    rejects(Error::Unsupported, [&] { classify_service_at(scope, {0, 0x06000001}, terminal); });
    rejects(Error::Unsupported, [&] { classify_service(scope, terminal, {Service::RefuseFailFast}); });
    const auto resource_lookup = call(scope, {1, 0x060085e6}, 0x0c);
    const auto resource = call(scope, resource_lookup, 0x15);
    check(classify_service(scope, resource, {Service::ManifestResource}) == Service::ManifestResource &&
          !supports_service(Service::ManifestResource), "resource import requires a separate proof");
    rejects(Error::Unsupported, [&] { classify_service(scope, resource); });
    rejects(Error::Unsupported, [&] { classify_service_at(scope, resource_lookup, resource); });
    rejects(Error::Unsupported, [&] { classify_service(scope, resource, {Service::Collect}); });

    // MethodDefs taken from the pinned win-x64 10.0.14 CoreLib. These indices
    // are fixture observations, not service keys in the runtime.
    struct Case {
        std::uint32_t method;
        Service operation;
    };
    constexpr Case checks[] = {
        {0x060004a3, Service::DelegateMulticastInvoke},
        {0x060004a6, Service::DelegateInvokeMethod},
        {0x06000719, Service::InternalAllocNoChecks},
        {0x0600071a, Service::InternalAllocFast},
        {0x06007ba9, Service::ArrayData},
        {0x06008363, Service::AddInt32},
        {0x06008364, Service::AddNativeInt},
        {0x06008366, Service::AddNativeUInt},
        {0x06008362, Service::ReinterpretByRef},
        {0x06008367, Service::AddBytesNativeUInt},
        {0x0600837c, Service::AddBytesNativeInt},
        {0x06008368, Service::SameAddress},
        {0x06008381, Service::ByteDistance},
        {0x0600835f, Service::BorrowSlot},
        {0x06008134, Service::ContainsReferences},
        {0x06002e19, Service::VectorAcceleration},
        {0x06004f37, Service::VectorAcceleration},
        {0x0600513f, Service::VectorAcceleration},
        {0x0600531f, Service::VectorAcceleration},
        {0x06000612, Service::Collect},
        {0x0600810f, Service::AllocateClone}
    };
    check(classify_service(scope, {1, 0x060054fe}) == Service::Managed,
          "Vector64 acceleration must retain its real IL");
    for (const auto& entry : checks) {
        rejects(Error::Unsupported, [&] { classify_service(scope, {1, entry.method}, {}); });
        check(classify_service(scope, {1, entry.method}, {entry.operation}) == entry.operation,
              "exact service not found");
        if (entry.operation == Service::Collect || entry.operation == Service::ArrayData ||
            entry.operation == Service::AddInt32 || entry.operation == Service::AddNativeInt ||
            entry.operation == Service::AddNativeUInt || entry.operation == Service::ContainsReferences ||
            entry.operation == Service::VectorAcceleration) {
            check(classify_service(scope, {1, entry.method}) == entry.operation, "missing profile entry");
        } else {
            rejects(Error::Unsupported, [&] { classify_service(scope, {1, entry.method}); });
        }
    }
    check(!supports_service(Service::Collect) && !supports_service(Service::AllocateClone) &&
          !supports_service(Service::DelegateMulticastInvoke) && !supports_service(Service::DelegateInvokeMethod) &&
          !supports_service(Service::InternalAllocNoChecks) && !supports_service(Service::InternalAllocFast) &&
          !supports_service(Service::TypeIsValue), "non-leaf or unverified service exposed");
    constexpr Case projections[] = {
        {0x0600811b, Service::ArrayTypeView}, {0x06008147, Service::ArraySameType},
        {0x06008149, Service::ArrayIsVector}, {0x06008143, Service::ArrayContainsReferences},
        {0x04001606, Service::ArrayComponentSize}, {0x06008361, Service::ArrayRawView},
        {0x040015f8, Service::ArrayLength}, {0x040015fa, Service::ArrayPayload},
        {0x06007baa, Service::ArrayPayload},
        {0x0600814a, Service::ArrayMultiDimensionalRank}
    };
    for (const auto& projection : projections) {
        check(matches_array_projection(scope, {1, projection.method}, projection.operation),
              "array projection missing");
        check(!matches_array_projection(scope, {0, projection.method}, projection.operation) &&
              !matches_array_projection(scope, {1, projection.method}, Service::Collect),
              "array projection privilege escaped");
    }
    check(!matches_array_projection(scope, {1, 0x04001608}, Service::ArrayComponentSize) &&
          !matches_array_projection(scope, {1, 0x06008362}, Service::ArrayRawView),
          "wrong layout consumer or overload");
    using novaclr::bcl::net10::matches_array_identity;
    const Definition cast{1, 0x06008361};
    check(matches_array_identity(scope, {0, 0x06000001}, cast) &&
          !matches_array_identity(scope, {1, 0x060042db}, cast) &&
          !matches_array_identity(scope, {0, 0x06000001}, {1, 0x06008362}) &&
          !matches_array_identity(scope, {1, 0x060042db}, {0, cast.token}),
          "array projection must not displace the validated volatile consumer");
    rejects(Error::Unsupported, [&] { classify_service(scope, cast, {Service::ExactArrayIdentity}); });
    const Definition rva{1, 0x060007f3};
    check(classify_service_at(scope, {1, 0x060007dc}, rva) == Service::RvaFieldData,
          "RVA field info import");
    rejects(Error::Unsupported, [&] { classify_service(scope, rva); });
    rejects(Error::Unsupported, [&] { classify_service(scope, rva, {Service::RvaFieldData}); });
    rejects(Error::Unsupported, [&] { classify_service_at(scope, {1, 0x06000720}, rva); });
    rejects(Error::Unsupported, [&] { classify_service_at(scope, {0, 0x06000001}, rva); });
    using novaclr::bcl::net10::atomic_object_wrapper;
    check(atomic_object_wrapper(scope, {1, 0x06003dfb}, false) &&
          atomic_object_wrapper(scope, {1, 0x06003dff}, true) &&
          !atomic_object_wrapper(scope, {1, 0x06003dfb}, true) &&
          !atomic_object_wrapper(scope, {1, 0x06003dff}, false) &&
          !atomic_object_wrapper(scope, {0, 0x06003dff}, true), "atomic wrapper identity");
    const auto verify_move = [&](std::uint32_t source, std::uint32_t target, Service service) {
        check(classify_service_at(scope, {1, source}, {1, target}) == service, "move binding");
        rejects(Error::Unsupported, [&] { classify_service_at(scope, {0, 0x06000001}, {1, target}); });
        rejects(Error::Unsupported, [&] { classify_service_at(scope, {1, 0x060002bf}, {1, target}); });
    };
    verify_move(0x06000369, 0x0600035f, Service::MoveBytes);
    verify_move(0x0600036c, 0x06000360, Service::MoveReferences);
    verify_move(0x0600036d, 0x06003eac, Service::PollGc);
    // A grant alone cannot authorize an operation that requires its original caller.
    for (const auto& entry : {Case{0x0600035f, Service::MoveBytes},
                              Case{0x06000360, Service::MoveReferences},
                              Case{0x06003eac, Service::PollGc}}) {
        rejects(Error::Unsupported, [&] { classify_service(scope, {1, entry.method}); });
        rejects(Error::Unsupported, [&] { classify_service(scope, {1, entry.method}, {entry.operation}); });
    }
    verify_move(0x0600036c, 0x06003eac, Service::PollGc);
    verify_move(0x0600036d, 0x06008367, Service::AddBytesNativeUInt);
    verify_move(0x0600027f, 0x06008367, Service::AddBytesNativeUInt);
    verify_move(0x06000280, 0x06008367, Service::AddBytesNativeUInt);
    verify_move(0x0600036b, 0x06008362, Service::ReinterpretByRef);
    verify_move(0x060002d5, 0x06008110, Service::BitwiseEquatable);
    rejects(Error::Unsupported, [&] { classify_service_at(scope, {1, 0x060002d4}, {1, 0x06008110}); });
    for (const auto helper : {0x0600a585u, 0x0600a586u, 0x0600a587u, 0x0600a588u}) {
        verify_move(helper, 0x06008362, Service::InlineElement);
    }
    for (const auto helper : {0x0600a585u, 0x06007bb4u, 0x06007bb5u, 0x06001cd7u}) {
        verify_move(helper, 0x06008380, Service::InlineBorrow);
    }
    rejects(Error::Unsupported, [&] { classify_service_at(scope, {1, 0x0600a588}, {1, 0x06008380}); });
    rejects(Error::Unsupported, [&] { classify_service(scope, {1, 0x06008380}, {Service::InlineBorrow}); });
    rejects(Error::Unsupported, [&] { classify_service_at(scope, {1, 0x0600027e}, {1, 0x06008367}); });
    verify_move(0x06001eab, 0x06008368, Service::SameAddress);
    // This caller contains both operations. A correct declaration elsewhere
    // in the body is insufficient at the requested instruction boundary.
    const Definition equal{1, 0x06001e9e};
    const Definition same{1, 0x06008368};
    const auto work = scope.image(equal.image).body(equal.token).il.size * 3u;
    auto remaining = work - 1;
    using novaclr::bcl::net10::classify_planned_service;
    rejects(Error::LimitExceeded, [&] { classify_planned_service(scope, equal, same, 0x73, remaining); });
    check(remaining == work - 1, "query review overran the work budget");
    remaining = work;
    rejects(Error::Unsupported, [&] { classify_planned_service(scope, equal, same, 0x31, remaining); });
    check(remaining == 0, "rejected query skipped the scan cost");
    remaining = work;
    check(classify_planned_service(scope, equal, same, 0x73, remaining) == Service::SameAddress &&
          remaining == 0, "incorrect closed query reservation");
    verify_move(0x06001eab, 0x06008381, Service::ByteDistance);
    verify_move(0x06001eab, 0x06008379, Service::ReadUnaligned);
    verify_move(0x06001eab, 0x0600837b, Service::WriteUnaligned);
    rejects(Error::Unsupported, [&] {
        classify_service(scope, {1, 0x06008364}, {Service::AddNativeUInt});
    });
    rejects(Error::Unsupported, [&] {
        classify_service(scope, {1, 0x0600811b}, {Service::ContainsGcPointers});
    });
    // Same instance bool() signature on MethodTable, but get_IsValueType is
    // not the approved consumer. Rejecting it must not poison another site.
    rejects(Error::Unsupported, [&] {
        classify_service(scope, {1, 0x0600811b}, {Service::ContainsGcPointers, 0x0600814c});
    });
    check(classify_service(scope, {1, 0x0600811b}, {Service::ContainsGcPointers, 0x06008143}) ==
          Service::ContainsGcPointers, "layout query");
    check(classify_service(scope, {1, 0x06000a81}, {Service::TypeFromHandle}) == Service::TypeFromHandle &&
          classify_service(scope, {1, 0x06000acc}, {Service::TypeIsValue}) == Service::TypeIsValue,
          "explicit type projection");
    check(classify_service(scope, {1, 0x06000a81}) == Service::Managed &&
          classify_service(scope, {1, 0x06000acc}) == Service::Managed,
          "type projection leaked to ordinary call");
    rejects(Error::Unsupported, [&] {
        classify_service(scope, {1, 0x06008125}, {Service::Collect});  // Different QCall.
    });
    rejects(Error::ResolutionFailed, [&] { classify_service(scope, {1, 0x0a000001}); });

    constexpr std::uint32_t managed[] = {
        0x0600027e, 0x0600027f, 0x06000280, 0x0600028c,  // Array.Copy, CopyImpl and GetLowerBound
        0x06000369, 0x0600036b, 0x0600036c, 0x0600036d, 0x06001eab,  // original move wrappers
        0x06000966, 0x060009af,  // String.FastAllocateString(nint), Ctor(ReadOnlySpan<char>)
        0x060002be, 0x060002bf, 0x06001e85, 0x06001ebc,  // Array, Span, SpanHelpers Fill
        0x0600a445, 0x0600a451, 0x0600a461, 0x0600a463, 0x0600a46f, 0x0600a470,
        0x060005da, 0x060005cd, 0x060005e0,  // GC.Collect, _Collect, KeepAlive
        0x060006eb, 0x060006ec, 0x06000a81, 0x06000acc,  // Object and Type methods
        0x06008360, 0x06007baa, 0x06008115  // sizeof, non-generic overload, raw size
    };
    for (const auto token : managed) {
        check(core.body(token).il.size != 0, "missing original IL");
        check(classify_service(scope, {1, token}, {Service::ArrayData}) == Service::Managed,
              "managed algorithm claimed by service");
    }
    bool found_fill = false;
    for (std::uint32_t i = 1; i <= user.tables().rows(6); ++i) {
        const auto token = 0x06000000u | i;
        if (user.method(token).name == "Fill") {
            found_fill = true;
            check(classify_service(scope, {0, token}, {Service::ArrayData}) == Service::Managed,
                  "user method claimed by service");
        }
    }
    check(found_fill, "user Fill fixture missing");

    // Inventory the pinned build, including nested X64, VL, V256 and V512
    // declarations. Neither a concrete instruction nor an ordinary BCL
    // algorithm may be mapped to the runtime's Boolean availability test.
    std::uint32_t probes = 0;
    for (std::uint32_t i = 1; i <= core.tables().rows(6); ++i) {
        const auto info = core.method(0x06000000u | i);
        if (info.name != "get_IsSupported") continue;
        auto owner = info.owner;
        while (const auto outer = scope.enclosing({1, owner})) owner = outer;
        if (core.tables().string(core.tables().column(owner, 2)) != "System.Runtime.Intrinsics.X86") continue;
        const auto body = novaclr::il::decode(core.body(info.token).il);
        check(body.size() == 2 && body[0].code == Code::Call && body[0].operand == info.token &&
              body[1].code == Code::Ret && classify_service(scope, {1, info.token}) == Service::X86IsSupported,
              "unexpected x86 capability stub");
        ++probes;
    }
    check(probes == 74 && supports_service(Service::X86IsSupported), "x86 probe inventory drift");
    for (const auto token : {0x06007841u, 0x06007843u, 0x06007a7cu, 0x06007a81u}) {
        check(classify_service(scope, {1, token}, {Service::X86IsSupported}) == Service::X86IsSupported,
              "missing capability grant");
        rejects(Error::Unsupported, [&] { classify_service(scope, {1, token}, {}); });
        rejects(Error::Unsupported, [&] { classify_service(scope, {1, token}, {Service::VectorAcceleration}); });
        rejects(Error::Unsupported, [&] { classify_service(scope, {1, token}, {Service::X86IsSupported, token}); });
    }
    for (const auto token : {0x06007842u, 0x06007844u, 0x06007a7eu, 0x06007a82u}) {
        rejects(Error::Unsupported, [&] { classify_service(scope, {1, token}); });
    }
    for (const auto token : {0x06002cfdu, 0x06002cfeu, 0x06002d14u, 0x06002d15u,
                             0x06002d0cu, 0x06002d0fu, 0x06002d16u, 0x06002d18u}) {
        check(classify_service(scope, {1, token}) == Service::Managed, "ordinary software fallback replaced");
    }

    // Identical bytes in a different scope have no grant. In particular the
    // same QCall metadata must not be accepted by the original scope.
    const CliImage duplicate(core.file(), PeMode::FrameworkIL);
    const BindingScope untrusted({&duplicate});
    check(classify_service(untrusted, {0, 0x06007841}, {Service::X86IsSupported}) == Service::Managed,
          "untrusted capability stub gained a grant");
    rejects(Error::Unsupported, [&] {
        classify_service(untrusted, {0, 0x06000612});
    });
    check(classify_service(untrusted, {0, 0x06008364}, {Service::AddNativeInt}) == Service::Managed,
          "same signature from another image claimed by service");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 5, "usage: catalog_test KernelCases.dll CoreLib.dll Runtime.dll Collections.dll");
        const CliImage user(view(read_file(argv[1])));
        const FrameworkInput core(view(read_file(argv[2])), "win-x64", FrameworkRole::CoreLib);
        const FrameworkInput runtime(view(read_file(argv[3])), "win-x64", FrameworkRole::Runtime);
        const FrameworkInput collections(view(read_file(argv[4])), "win-x64", FrameworkRole::Collections);
        const BindingScope scope({&user, &core.image(), &runtime.image(), &collections.image()},
                                 {&core, &runtime, &collections});
        verify_catalog(scope);
        verify_interior(scope);
        std::puts("CoreLib service catalog OK (authenticated metadata and IL only)");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s (token %08x)\n", failure.reason, failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
