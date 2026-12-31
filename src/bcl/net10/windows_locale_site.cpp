#include "windows_locale_site.h"

#include "il/verify.h"
#include "service_catalog.h"

#include <algorithm>
#include <initializer_list>

namespace novaclr::bcl::net10 {
namespace {

using Index = std::uint32_t;
using ir::Kind;
using ir::ManagedBinding;
using ir::ManagedOp;
using ir::ValueType;
using types::InstantiationTable;
using types::MethodId;

constexpr Index outer = 0x060034b4;
constexpr Index outer_int = 0x060034b5;
constexpr Index forward = 0x060034b6;
constexpr Index marshal = 0x06000052;
constexpr Index native = 0x060000f7;
constexpr Index constructor = 0x060009a1;
constexpr Index ui = 0x06003525;
constexpr Index preferred = 0x06000051;
constexpr Index units = 530;

void require(bool valid) {
    if (!valid) {
        throw Failure{Error::Unsupported, "Unverified Windows locale projection"};
    }
}

bool exact(Bytes bytes, std::initializer_list<std::uint8_t> expected) {
    return bytes.size == expected.size() && std::equal(expected.begin(), expected.end(), bytes.data);
}

bool verified_import(const metadata::CliTables& tables, Index token, std::string_view name) {
    const auto forwarded = ((token & 0xffffffu) << 1) | 1u;
    bool seen = false;
    for (Index i = 1; i <= tables.rows(28); ++i) {
        const auto row = 0x1c000000u | i;
        if (tables.column(row, 1) != forwarded) {
            continue;
        }
        const auto module = 0x1a000000u | tables.column(row, 3);
        if (seen || tables.column(row, 0) != 0x101 ||
            tables.string(tables.column(row, 2)) != name ||
            tables.string(tables.column(module, 0)) != "kernel32.dll") {
            return false;
        }
        seen = true;
    }
    return seen;
}

bool approved_kernel_chain(const InstantiationTable& table, Index image_id) {
    const auto& scope = table.scope();
    const auto& image = scope.image(image_id);
    const auto& rows = image.tables();
    const auto culture = scope.find_type(image_id, "System.Globalization", "CultureData").token;
    const auto bridge = image.method(forward);
    const auto proxy = image.method(marshal);
    const auto target = image.method(native);
    if (bridge.owner != culture || proxy.owner != 0x02000008 || target.owner != proxy.owner ||
        scope.enclosing({image_id, proxy.owner}) != scope.find_type(image_id, "", "Interop").token ||
        rows.string(rows.column(proxy.owner, 1)) != "Kernel32" ||
        bridge.name != "GetLocaleInfoEx" || proxy.name != bridge.name ||
        target.name != "<GetLocaleInfoEx>g____PInvoke|34_0" ||
        bridge.flags != 0x93 || bridge.impl_flags ||
        proxy.flags != 0x93 || proxy.impl_flags ||
        target.rva || target.flags != 0x2093 || target.impl_flags != 0x80 ||
        !exact(bridge.signature, {0,4,8,14,9,15,3,8}) ||
        !exact(proxy.signature, {0,4,8,14,9,15,1,8}) ||
        !exact(target.signature, {0,4,8,15,7,9,15,1,8}) ||
        !verified_import(rows, native, "GetLocaleInfoEx")) {
        return false;
    }
    const auto b = image.body(forward);
    const auto c = image.body(marshal);
    return !b.has_eh && !c.has_eh && b.max_stack >= 4 && c.max_stack >= 4 &&
        !b.local_signature && c.local_signature &&
        exact(rows.blob(rows.column(c.local_signature, 0)), {7,2,15,1,0x45,16,3}) &&
        exact(b.il, {2,3,4,5,0x28,0x52,0,0,6,0x2a}) &&
        exact(c.il, {2,0x28,0x9e,0x7f,0,6,11,7,0xe0,10,6,3,4,5,
                     0x28,0xf7,0,0,6,0x16,0xe0,11,0x2a});
}

// Require the pinned framework grant and the entire straight-line pointer
// lifetime. The only branch uses the result when GetLocaleInfoEx succeeds.
bool approved(const InstantiationTable& table, MethodId caller) {
    const auto& info = table.method(caller);
    const auto def = info.definition;
    const auto& scope = table.scope();
    if ((def.token != outer && def.token != forward && def.token != marshal) ||
        !info.arguments.empty() || scope.core_library() != def.image ||
        !scope.is_framework(def.image) || !approved_kernel_chain(table, def.image)) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto& rows = image.tables();
    const auto method = image.method(outer);
    const auto ctor = image.method(constructor);
    if (method.owner != scope.find_type(def.image, "System.Globalization", "CultureData").token ||
        ctor.owner != scope.find_type(def.image, "System", "String").token ||
        method.name != "GetLocaleInfoEx" || ctor.name != ".ctor" ||
        method.flags != 0x93 || method.impl_flags ||
        ctor.rva || ctor.flags != 0x1886 || ctor.impl_flags != 0x1000 ||
        !exact(method.signature, {0,2,14,14,9}) ||
        !exact(ctor.signature, {32,1,1,15,3})) {
        return false;
    }
    const auto a = image.body(outer);
    return !a.has_eh && a.max_stack >= 4 && a.local_signature &&
        exact(rows.blob(rows.column(a.local_signature, 0)), {7,1,15,3}) &&
        exact(a.il, {0x20,0x24,4,0,0,0xe0,0xfe,15,10,2,3,6,0x20,0x12,2,0,0,
                     0x28,0xb6,0x34,0,6,0x16,0x31,7,6,0x73,0xa1,9,0,6,0x2a,0x14,0x2a});
}

// Require the pinned GetLocaleInfoExInt wrapper and its downstream kernel32
// import chain. Local 0 is explicitly zeroed, then filled as a 4-byte DWORD.
bool approved_int(const InstantiationTable& table, MethodId caller) {
    const auto& info = table.method(caller);
    const auto def = info.definition;
    const auto& scope = table.scope();
    if (def.token != outer_int || !info.arguments.empty() ||
        scope.core_library() != def.image || !scope.is_framework(def.image) ||
        !approved_kernel_chain(table, def.image)) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto& rows = image.tables();
    const auto method = image.method(outer_int);
    if (method.owner != scope.find_type(def.image, "System.Globalization", "CultureData").token ||
        method.name != "GetLocaleInfoExInt" || method.flags != 0x93 || method.impl_flags ||
        !exact(method.signature, {0,2,8,14,9})) {
        return false;
    }
    const auto body = image.body(outer_int);
    return !body.has_eh && body.max_stack >= 4 && body.local_signature &&
        exact(rows.blob(rows.column(body.local_signature, 0)), {7,1,8}) &&
        exact(body.il, {0x03,0x20,0,0,0,0x20,0x60,0x10,1,0x16,0x0a,2,3,0x12,0,
                        0xe0,0x1a,0x28,0xb6,0x34,0,6,0x26,6,0x2a});
}

bool approved_ui(const InstantiationTable& table, MethodId caller) {
    const auto& method = table.method(caller);
    const auto def = method.definition;
    const auto& scope = table.scope();
    if (def.token != ui || scope.core_library() != def.image || !scope.is_framework(def.image) ||
        !method.arguments.empty()) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto& rows = image.tables();
    const auto info = image.method(ui);
    const auto target = image.method(preferred);
    const auto body = image.body(ui);
    return info.owner == scope.find_type(def.image, "System.Globalization", "CultureInfo").token &&
        info.name == "GetUserDefaultUICulture" && info.flags == 0x91 && !info.impl_flags &&
        exact(info.signature, {0,0,0x12,0x8a,0xb0}) &&
        target.owner == 0x02000008 && rows.string(rows.column(target.owner, 1)) == "Kernel32" &&
        scope.enclosing({def.image, target.owner}) == scope.find_type(def.image, "", "Interop").token &&
        target.name == "GetUserPreferredUILanguages" && target.flags == 0x2093 &&
        !target.rva && target.impl_flags == 0x80 &&
        exact(target.signature, {0,4,0x11,0x1c,9,15,9,15,3,15,9}) &&
        verified_import(rows, preferred, target.name) && !body.has_eh && body.max_stack >= 4 &&
        body.local_signature && exact(rows.blob(rows.column(body.local_signature, 0)),
            {7,7,9,9,0x15,0x11,0x87,0x1c,1,3,0x15,0x11,0x87,0x1c,1,3,8,15,3,0x45,16,3}) &&
        exact(body.il, {
        0x28,0x07,0x36,0x00,0x06,0x2c,0x06,0x28,0xf6,0x34,0x00,0x06,0x2a,0x16,0x0a,0x16,
        0x0b,0x1e,0x12,0x00,0xe0,0x16,0xe0,0x12,0x01,0xe0,0x28,0x51,0x00,0x00,0x06,0x2c,
        0x5f,0x07,0x20,0x00,0x01,0x00,0x00,0x35,0x14,0x07,0x13,0x04,0x11,0x04,0xe0,0x18,
        0xd9,0xfe,0x0f,0x11,0x04,0x73,0x09,0x00,0x00,0x0a,0x0d,0x2b,0x0c,0x07,0x8d,0x0b,
        0x01,0x00,0x02,0x28,0x0d,0x00,0x00,0x0a,0x0d,0x09,0x0c,0x12,0x02,0x28,0x3a,0x00,
        0x00,0x0a,0x13,0x06,0x11,0x06,0xe0,0x13,0x05,0x1e,0x12,0x00,0xe0,0x11,0x05,0x12,
        0x01,0xe0,0x28,0x51,0x00,0x00,0x06,0x2c,0x13,0x12,0x02,0xfe,0x16,0x06,0x00,0x00,
        0x1b,0x6f,0xef,0x06,0x00,0x06,0x28,0xe8,0x34,0x00,0x06,0x2a,0x16,0xe0,0x13,0x06,
        0x28,0xde,0x34,0x00,0x06,0x2a});
}

struct Projection {
    InstantiationTable& table;
    Index method;
    ManagedBinding bridge;
    ManagedBinding factory;

    static ManagedBinding bind(void* context, ManagedOp op, Index token, Index offset) {
        const auto& p = *static_cast<Projection*>(context);
        require(op == ManagedOp::Call);
        if (p.method == outer && offset == 0x1a && token == constructor) {
            return p.factory;
        }
        require(((p.method == outer || p.method == outer_int) && offset == 0x11 && token == forward) ||
                (p.method == forward && offset == 4 && token == marshal) ||
                (p.method == marshal && offset == 10 && token == native));
        return p.bridge;
    }
};

}  // namespace

std::optional<WindowsLanguageProof> prove_windows_languages(InstantiationTable& table, MethodId caller) {
    if (!approved_ui(table, caller)) {
        return std::nullopt;
    }
    const auto def = table.method(caller).definition;
    const auto& image = table.scope().image(def.image);
    const auto body = image.body(ui);
    WindowsLanguageProof proof;
    proof.code.assign(body.il.data, body.il.data + body.il.size);
    // Keep frame borrows as such. The first call takes a literal zero
    // instead of a raw pointer. There are no native pin handles to clear.
    for (auto offset : {0x14,0x16,0x19,0x56,0x5c,0x61,0x7c,0x7d}) {
        proof.code[offset] = 0;
    }
    proof.code[0x7e] = 0x2b; // same-width branch to the next instruction
    proof.code[0x7f] = 0;
    // Only the unsigned <= 256 branch reaches this multiplication. Widen
    // after the exact i32 product, retaining the original three charges.
    proof.code[0x2e] = 0x18;
    proof.code[0x2f] = 0x5a;
    proof.code[0x30] = 0xe0;
    proof.span_constructor = table.bind_method(caller, 0x0a000009);
    const auto& ctor = table.method(proof.span_constructor);
    const auto span = ctor.owner;
    const auto& type = table.type(span);
    const auto ch = table.primitive(3);
    require(ctor.definition == types::Definition{def.image, 0x06001e76} &&
            type.definition == table.scope().find_type(def.image, "System", "Span`1") &&
            type.arguments.size() == 1 && type.arguments[0] == ch &&
            exact(image.method(ctor.definition.token).signature, {32,2,1,15,1,8}) &&
            table.bind_type(caller, 0x1b000006) == span);
    const auto u32 = table.primitive(9);
    const auto i32 = table.primitive(8);
    const auto address = table.byref(ch);
    proof.locals = {u32, u32, span, span, i32, address, address};
    proof.size.symbol = table.bind_method(caller, preferred);
    proof.size.service = static_cast<Index>(Service::WindowsLanguageSize);
    proof.size.value = {Kind::I32, i32};
    proof.size.parameters = {{Kind::I32, u32}, {Kind::ByRef, u32}, {Kind::I32, i32}, {Kind::ByRef, u32}};
    proof.data = proof.size;
    proof.data.service = static_cast<Index>(Service::WindowsLanguageData);
    proof.data.parameters[2] = {Kind::ByRef, ch};
    return proof;
}

bool windows_locale_wrapper(const InstantiationTable& table, MethodId caller) {
    const auto& method = table.method(caller);
    const auto def = method.definition;
    return (def.token == outer || def.token == outer_int || def.token == forward ||
            def.token == marshal) &&
           method.arguments.empty() && table.scope().core_library() == def.image &&
           table.scope().is_framework(def.image);
}

ir::CheckedMethod verify_windows_locale_wrapper(InstantiationTable& table, MethodId caller,
                                                MethodId& next) {
    const auto def = table.method(caller).definition;
    const bool integer = def.token == outer_int;
    require(integer ? approved_int(table, caller) : approved(table, caller));
    const auto body = table.scope().image(def.image).body(def.token);
    const ValueType str{Kind::Ref, table.primitive(0x0e)};
    const ValueType field{Kind::I32, table.primitive(9)};
    const ValueType count{Kind::I32, table.primitive(8)};
    const ValueType buffer{Kind::ByRef, table.primitive(integer ? 8 : 3)};
    Projection projection{table, def.token, {}, {}};
    projection.bridge.parameters = {str, field, buffer, count};
    projection.bridge.value = count;
    projection.bridge.symbol = table.bind_method(caller,
        (def.token == outer || integer) ? forward : def.token == forward ? marshal : native);
    next = (def.token == marshal || integer) ? 0 : projection.bridge.symbol;
    il::ManagedInput input;
    input.bind = Projection::bind;
    input.arguments = projection.bridge.parameters;
    input.result = count;
    std::vector<std::uint8_t> code(body.il.data, body.il.data + body.il.size);
    if (integer) {
        input.arguments = {str, field};
        input.locals = {count};
        input.result = count;
        // Retain local 0 as a verified ByRef<int32> instead of widening
        // through conv.u to an unmanaged pointer. Preserves all IL offsets.
        code[0x0f] = 0;
        projection.bridge.service = static_cast<Index>(Service::WindowsLocaleInt);
    } else if (def.token == outer) {
        input.arguments = {str, field};
        input.locals = {buffer};
        input.result = str;
        input.primitive = [](void* ctx, std::uint8_t element) {
            return static_cast<Projection*>(ctx)->table.primitive(element);
        };
        input.local_allocation = [](void* ctx, Index offset) {
            require(offset == 6);
            return static_cast<Projection*>(ctx)->bridge.parameters[2];
        };
        input.local_buffer_elements = units;
        // An internalcall string constructor returns a fresh reference.
        // Its source is bounded to the just-filled, frame-owned buffer.
        code[0x1a] = 0x28;
        projection.factory.symbol = table.bind_method(caller, constructor);
        projection.factory.service = static_cast<Index>(Service::WindowsLocaleString);
        projection.factory.parameters = {buffer};
        projection.factory.value = str;
    } else if (def.token == marshal) {
        // Keep the string root instead of exposing a pinned pointer. Retain
        // one instruction per original operation including both pin clears.
        input.locals = {str, str};
        code = {2,0,11,7,0,10,6,3,4,5,0x28,0xf7,0,0,6,0,0,0,0x2a};
        projection.bridge.service = static_cast<Index>(Service::WindowsLocaleName);
    }
    auto checked = il::verify({{code.data(), static_cast<Index>(code.size())},
        static_cast<Index>(input.arguments.size()), static_cast<Index>(input.locals.size()),
        body.max_stack, body.init_locals, true, &projection, nullptr, &input});
    if (def.token == marshal) {
        constexpr Index offsets[] = {0,1,6,7,8,9,10,11,12,13,14,19,20,21,22};
        require(checked.instructions.size() == 15 && checked.blocks.size() == 1);
        for (Index i = 0; i < checked.instructions.size(); ++i) {
            auto& op = checked.instructions[i];
            op.il_offset = offsets[i];
            if (op.op == ir::Op::Managed) {
                checked.sites.at(op.y).il_offset = offsets[i];
            }
        }
    }
    return checked;
}

bool windows_locale_allocation(const InstantiationTable& table, MethodId caller, Index offset) {
    if (offset == 0x31) {
        return approved_ui(table, caller);
    }
    return offset == 6 && table.method(caller).definition.token == outer && approved(table, caller);
}

bool windows_locale_site(const InstantiationTable& table, MethodId caller,
                         const ir::ManagedSite& site) {
    const auto& b = site.binding;
    if (!b.symbol || b.owner.kind != Kind::Void || b.constructor || b.constrained_type ||
        site.op != ManagedOp::Call || site.destination != site.source ||
        !(site.result == b.value) || site.count != b.parameters.size() ||
        b.receiver_type || b.delegate || b.function ||
        b.string_length != UINT32_MAX || b.writes_last_argument || b.writes_receiver ||
        b.numeric != ir::Numeric::None || b.unaligned || b.readonly_element ||
        b.transfer != ir::CallTransfer::Normal || b.vararg_start != UINT32_MAX ||
        b.returns_typed_reference || b.argument_frame || b.nonzero_result ||
        b.host_callback || b.readonly_field || b.readonly_receiver) {
        return false;
    }
    const auto source = table.method(caller).definition;
    const auto sink = table.method(b.symbol).definition;
    const auto match = [&](ValueType value, Kind kind, std::uint8_t element) {
        return value.kind == kind && value.type && table.type(value.type).element == element &&
               !value.readonly_byref;
    };
    if (source.image != sink.image) {
        return false;
    }
    if (source.token == ui) {
        const bool sizing = b.service == static_cast<Index>(Service::WindowsLanguageSize);
        return (sizing || b.service == static_cast<Index>(Service::WindowsLanguageData)) &&
            approved_ui(table, caller) && site.il_offset == (sizing ? 0x1au : 0x62u) &&
            sink.token == preferred && site.count == 4 && match(b.value, Kind::I32, 8) &&
            match(b.parameters[0], Kind::I32, 9) && match(b.parameters[1], Kind::ByRef, 9) &&
            match(b.parameters[3], Kind::ByRef, 9) &&
            (sizing ? match(b.parameters[2], Kind::I32, 8) : match(b.parameters[2], Kind::ByRef, 3));
    }
    if (source.token == outer_int) {
        return b.service == static_cast<Index>(Service::WindowsLocaleInt) &&
            approved_int(table, caller) && site.il_offset == 0x11u && sink.token == forward &&
            site.count == 4 && match(b.parameters[0], Kind::Ref, 14) &&
            match(b.parameters[1], Kind::I32, 9) && match(b.parameters[2], Kind::ByRef, 8) &&
            match(b.parameters[3], Kind::I32, 8) && match(b.value, Kind::I32, 8);
    }
    if (!approved(table, caller)) {
        return false;
    }
    if (b.service == static_cast<Index>(Service::WindowsLocaleString)) {
        return source.token == outer && site.il_offset == 0x1a && sink.token == constructor &&
               site.count == 1 && match(b.parameters[0], Kind::ByRef, 3) && match(b.value, Kind::Ref, 14);
    }
    return b.service == static_cast<Index>(Service::WindowsLocaleName) &&
        source.token == marshal && site.il_offset == 14 && sink.token == native && site.count == 4 &&
        match(b.parameters[0], Kind::Ref, 14) && match(b.parameters[1], Kind::I32, 9) &&
        match(b.parameters[2], Kind::ByRef, 3) && match(b.parameters[3], Kind::I32, 8) &&
        match(b.value, Kind::I32, 8);
}

}  // namespace novaclr::bcl::net10
