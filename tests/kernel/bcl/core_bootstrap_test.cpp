#include "bcl/net10/core_bootstrap.h"
#include "bcl/net10/span_return.h"
#include "loader/framework_input.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {

using namespace novaclr;
using bcl::CoreType;
using loader::FrameworkInput;
using loader::FrameworkRole;
using Buffer = std::vector<std::uint8_t>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Buffer load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    require(input.good(), "missing input DLL");
    return Buffer(std::istreambuf_iterator<char>(input), {});
}

Bytes bytes(const Buffer& buffer) {
    require(buffer.size() < UINT32_MAX, "oversized input");
    return {buffer.data(), static_cast<std::uint32_t>(buffer.size())};
}

template<class Action>
void rejects(Action action, Error expected) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == expected) return;
        throw;
    }
    throw std::runtime_error("expected rejection");
}

void verify_index(types::InstantiationTable& table, std::uint32_t core) {
    // Probe the authenticated formatter's actual call operand, then exercise
    // the consumer proof independently of the rest of its resource closure.
    const auto& image = table.scope().image(core);
    const auto caller = image.method(0x06004bfd);
    const auto body = image.body(caller.token).il;
    require(caller.name == "AppendFormatHelper" && body.size > 0x1e5 &&
            body.data[0x1e0] == 0x28 && body.data[0x1e5] == 0x50, "formatter IL changed");
    const auto owner = table.bind_type_in(table.module_type(core), caller.owner);
    const auto current = table.declared_method(owner, caller.token);
    std::uint32_t token = 0;
    for (unsigned byte = 0; byte < 4; ++byte) {
        token |= std::uint32_t{body.data[0x1e1 + byte]} << (8 * byte);
    }
    const auto target = table.bind_method(current, token);
    const auto& getter = table.method(target);
    const auto element = table.primitive(0x1c);
    require(getter.read_only_index && bcl::net10::read_only_span(table, getter.owner) &&
            getter.result == table.byref(element) && getter.parameters.size() == 1 &&
            getter.parameters.front() == table.primitive(8), "readonly index signature");
    require(bcl::net10::indexed_span_return(table, target), "readonly indexed borrow proof");
    const auto copy = table.entry({core, 0x060009b9});  // String.TryCopyTo(Span<char>)
    const auto span = table.method(copy).parameters.at(0);
    const auto writable = table.declared_method(span, 0x06001e79);
    require(!table.method(writable).read_only_index &&
            table.method(writable).result == table.byref(table.primitive(3)) &&
            bcl::net10::indexed_span_return(table, writable), "writable indexed borrow proof");
    require(!bcl::net10::indexed_span_return(table, table.declared_method(span, 0x06001e7a)) &&
            !bcl::net10::indexed_span_return(table, copy), "unrelated index proof");

    ir::CheckedMethod code;
    code.instructions = {{ir::Op::Managed, 0, 0, 2, 0x1e0}, {ir::Op::Managed, 0, 1, 1, 0x1e5}};
    code.blocks = {{0, 2, 2}};
    code.sites.resize(2);
    auto& call = code.sites[0];
    call.op = ir::ManagedOp::Call;
    call.count = 2;
    call.binding.symbol = target;
    call.il_offset = 0x1e0;
    call.result = {ir::Kind::ByRef, element};
    auto& read = code.sites[1];
    read.op = ir::ManagedOp::LoadIndirect;
    read.count = 1;
    read.il_offset = 0x1e5;
    read.binding.value = {ir::Kind::Ref, element};
    const auto check_use = [&] { bcl::net10::validate_read_only_indices(table, code); };
    check_use();
    read.op = ir::ManagedOp::StoreIndirect;
    rejects(check_use, Error::Unsupported);
    call.binding.symbol = writable;
    check_use();  // A writable index is not subject to the readonly immediate-load rule.
    call.binding.symbol = target;
    read.op = ir::ManagedOp::LoadIndirect;
    read.binding.value = {ir::Kind::I32, table.primitive(8)};
    rejects(check_use, Error::Unsupported);
    read.binding.value = {ir::Kind::Ref, element};
    code.blocks = {{0, 1, 2}, {1, 1, 1}};
    rejects(check_use, Error::Unsupported);
}

void verify(const types::BindingScope& scope, std::uint32_t expected_index) {
    types::InstantiationTable limited(scope, 4);
    rejects([&] { bcl::CoreBootstrap rejected(limited); }, Error::LimitExceeded);
    types::InstantiationTable types(scope);
    const bcl::CoreBootstrap core(types);
    require(core.is_empty_string_field(types, core.empty_string_field()), "trusted empty string");
    require(core.type(CoreType::Int32) == types.primitive(8), "int32 identity");
    require(core.type(CoreType::IntPtr) == types.primitive(0x18), "intptr identity");
    require(core.type(CoreType::String) == types.primitive(0x0e), "string identity");
    require(core.type(CoreType::Object) == types.primitive(0x1c), "object identity");
    require(types.base_type(core.type(CoreType::Array)) == core.type(CoreType::Object), "array base");
    require(types.base_type(core.type(CoreType::Int32)) == core.type(CoreType::ValueType), "int32 base");
    const auto& constructor = types.method(core.object_constructor());
    require(constructor.definition.image == expected_index &&
            constructor.owner == core.type(CoreType::Object) && constructor.parameters.empty(),
            "object constructor identity");
    const auto body = scope.image(expected_index).body(constructor.definition.token);
    require(body.il.size == 1 && body.il.data[0] == 0x2a, "object constructor IL");
    require(types.initializer(core.type(CoreType::Enum)) != 0, "deferred initializer must remain visible");
    const auto seed = core.exception(core.type(CoreType::OverflowException));
    require(seed.xcode == 0xe0434352 && seed.hresult == 0x80131516, "overflow exception seed");
    require(!core.is_empty_string_field(types, seed.xcode_field), "unrelated field granted string service");
    require(seed.xcode_field != seed.hresult_field, "distinct exception fields");
    for (const auto id : {seed.xcode_field, seed.hresult_field}) {
        const auto& field = types.field(id);
        require(field.owner == core.type(CoreType::Exception) &&
                field.value == core.type(CoreType::Int32) && !(field.flags & 0x10), "exception fields");
    }
    require(core.exception(core.type(CoreType::DivideByZeroException)).hresult == 0x80020012 &&
            core.exception(core.type(CoreType::InvalidCastException)).hresult == 0x80004002 &&
            core.exception(core.type(CoreType::NullReferenceException)).hresult == 0x80004003 &&
            core.exception(core.type(CoreType::IndexOutOfRangeException)).hresult == 0x80131508 &&
            core.exception(core.type(CoreType::ArrayTypeMismatchException)).hresult == 0x80131503,
            "implicit throw protocol");
    const auto sync = core.implicit_exception_type("Threading.SynchronizationLockException");
    const auto sync_def = scope.find_type(expected_index, "System.Threading", "SynchronizationLockException");
    require(sync == core.type(CoreType::SynchronizationLockException) &&
            types.type(sync).definition == sync_def &&
            types.base_type(sync) == core.type(CoreType::SystemException) &&
            core.exception(sync).hresult == 0x80131518 &&
            core.exception(sync).xcode == 0xe0434352, "synchronization exception seed");
    require(core.implicit_exception_type("OverflowException") == core.type(CoreType::OverflowException),
            "simple VM fault identity");
    for (const auto* name : {"SynchronizationLockException", "TypeInitializationException", "Exception", ""}) {
        rejects([&] { core.implicit_exception_type(name); }, Error::Unsupported);
    }
    const auto init = core.initialization_failure();
    require(init.type == types.core_type("TypeInitializationException") &&
            types.base_type(init.type) == core.type(CoreType::SystemException) &&
            types.field(init.type_name_field).owner == init.type &&
            types.field(init.type_name_field).value == core.type(CoreType::String) &&
            types.field(init.inner_exception_field).owner == core.type(CoreType::Exception) &&
            types.field(init.inner_exception_field).value == core.type(CoreType::Exception) &&
            init.exception.hresult == 0x80131534 && init.exception.xcode == 0xe0434352,
            "initializer wrapper contract");
    rejects([&] { core.exception(init.type); }, Error::Unsupported);
    rejects([&] { core.exception(core.type(CoreType::Object)); }, Error::Unsupported);
    rejects([&] { core.type(CoreType::Count); }, Error::BadArgument);
    verify_index(types, expected_index);
    const auto rt_id = bcl::CoreBootstrap::runtime_identity(types);
    require(rt_id.runtime == types.core_type("RuntimeType") &&
            rt_id.handle == types.core_type("RuntimeTypeHandle") &&
            types.field(rt_id.referent).owner == rt_id.handle &&
            types.field(rt_id.keepalive).owner == rt_id.runtime &&
            types.field(rt_id.cache).owner == rt_id.runtime &&
            types.field(rt_id.native_type).owner == rt_id.runtime &&
            types.field(rt_id.native_assembly).owner == rt_id.assembly,
            "runtime type identity mismatch");
    const auto cache_id = bcl::CoreBootstrap::runtime_type_cache_identity(types);
    require(cache_id.cache && !types.is_value_type(cache_id.cache) &&
            types.base_type(cache_id.cache) == core.type(CoreType::Object) &&
            !types.initializer(cache_id.cache) &&
            types.field(cache_id.runtime_type).owner == cache_id.cache &&
            types.field(cache_id.runtime_type).value == rt_id.runtime &&
            types.field(cache_id.name).owner == cache_id.cache &&
            types.field(cache_id.name).value == core.type(CoreType::String) &&
            types.field(cache_id.to_string).owner == cache_id.cache &&
            types.field(cache_id.to_string).value == core.type(CoreType::String) &&
            types.field(cache_id.is_global).owner == cache_id.cache &&
            types.field(cache_id.is_global).value == types.primitive(0x02) &&
            types.field(cache_id.intptr_zero).owner == core.type(CoreType::IntPtr) &&
            types.field(cache_id.intptr_zero).flags == 0x36u,
            "runtime type cache identity mismatch");
    const bcl::CoreBootstrap again(types);
    require(again.object_constructor() == core.object_constructor() &&
            again.type(CoreType::Exception) == core.type(CoreType::Exception), "unstable bootstrap");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 5, "expected CoreLib Runtime Collections and user DLL paths");
        const FrameworkInput core(bytes(load(argv[1])), "win-x64", FrameworkRole::CoreLib);
        const FrameworkInput runtime(bytes(load(argv[2])), "win-x64", FrameworkRole::Runtime);
        const FrameworkInput collections(bytes(load(argv[3])), "win-x64", FrameworkRole::Collections);
        const metadata::CliImage user(bytes(load(argv[4])));
        const std::vector<const FrameworkInput*> framework{&runtime, &collections, &core};
        // Merely placing even the real image into the user directory does
        // not grant any privileged CoreLib bindings.
        const types::BindingScope untrusted({&user, &core.image()});
        types::InstantiationTable without_framework(untrusted);
        rejects([&] { bcl::CoreBootstrap denied(without_framework); }, Error::ResolutionFailed);
        rejects([&] { (void)bcl::CoreBootstrap::runtime_identity(without_framework); }, Error::ResolutionFailed);
        rejects([&] { (void)bcl::CoreBootstrap::runtime_type_cache_identity(without_framework); },
                Error::ResolutionFailed);
        verify(types::BindingScope({&core.image(), &runtime.image(), &collections.image(), &user},
                                   framework), 0);
        verify(types::BindingScope({&user, &collections.image(), &runtime.image(), &core.image()},
                                   framework), 3);
        std::puts("CoreLib bootstrap: authenticated identities, deferred .cctor, exception seeds OK");
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr, "unexpected failure %d %s token %08x offset %08x\n",
                     static_cast<int>(failure.code), failure.reason, failure.token, failure.file_offset);
    } catch (const std::exception& failure) {
        std::fprintf(stderr, "%s\n", failure.what());
    }
    return 1;
}
