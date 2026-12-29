#include "vm/typed/basic_runtime.h"
#include "vm/typed/late_binding.h"

#include "interp/arithmetic.h"
#include "vm/typed/convert_value.h"
#include "vm/typed/binary.h"
#include "vm/typed/date_value.h"
#include "vm/typed/basic_date.h"
#include <charconv>
#include "vm/typed/char_bind.h"
#include "vm/typed/decimal_value.h"
#include "vm/typed/nfloat.h"
#include <iterator>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr std::string_view assembly =
    "Microsoft.VisualBasic.Core, Version=15.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view ns = "Microsoft.VisualBasic.CompilerServices";

enum class Op { Call, Get, Set, IndexGet, IndexSet, InvokeDefault, GetDefault, DynamicDefault };

struct MethodShape {
    bool legacy;
    std::string_view name;
    Op op;
    std::string_view args;
    bool returns;
};

// T, G and C require null at the call site. They are distinct metadata
// signatures for the declaring type, generic arguments and copy-back flags.
constexpr MethodShape methods[] = {
    {true, "LateCall", Op::Call, "OTSANC", false},
    {true, "LateGet", Op::Get, "OTSANC", true},
    {true, "LateIndexGet", Op::IndexGet, "OAN", true},
    {true, "LateIndexSet", Op::IndexSet, "OAN", false},
    {true, "LateIndexSetComplex", Op::IndexSet, "OANBB", false},
    {true, "LateSet", Op::Set, "OTSAN", false},
    {true, "LateSetComplex", Op::Set, "OTSANBB", false},
    {false, "FallbackCall", Op::Call, "OSANB", true},
    {false, "FallbackGet", Op::Get, "OSAN", true},
    {false, "FallbackIndexSet", Op::IndexSet, "OAN", false},
    {false, "FallbackIndexSetComplex", Op::IndexSet, "OANBB", false},
    {false, "FallbackInvokeDefault1", Op::DynamicDefault, "OANB", true},
    {false, "FallbackInvokeDefault2", Op::InvokeDefault, "OANB", true},
    {false, "FallbackSet", Op::Set, "OSA", false},
    {false, "FallbackSetComplex", Op::Set, "OSABB", false},
    {false, "LateCall", Op::Call, "OTSANGCB", true},
    {false, "LateGet", Op::Get, "OTSANGC", true},
    {false, "LateCallInvokeDefault", Op::InvokeDefault, "OANB", true},
    {false, "LateGetInvokeDefault", Op::GetDefault, "OANB", true},
    {false, "LateIndexGet", Op::IndexGet, "OAN", true},
    {false, "LateIndexSet", Op::IndexSet, "OAN", false},
    {false, "LateIndexSetComplex", Op::IndexSet, "OANBB", false},
    {false, "LateSet", Op::Set, "OTSANG", false},
    {false, "LateSet", Op::Set, "OTSANGBBK", false},
    {false, "LateSetComplex", Op::Set, "OTSANGBB", false}
};

bool argument(const Module& module, Shape& s, char tag, Type& type) {
    uint32_t token = 0;
    switch (tag) {
    case 'O': type = {Kind::Object}; return s.take({0x1c});
    case 'S': type = {Kind::String}; return s.take({0x0e});
    case 'A': type = {Kind::ObjectArray}; return s.take({0x1d, 0x1c});
    case 'N': type = {Kind::StringArray}; return s.take({0x1d, 0x0e});
    case 'T': type = {Kind::Null}; return s.take({0x12}) && s.runtime("Type");
    case 'G': type = {Kind::Null}; return s.take({0x1d, 0x12}) && s.runtime("Type");
    case 'C': type = {Kind::Null}; return s.take({0x1d, 2});
    case 'B': type = {Kind::I32}; return s.take({2});
    case 'K':
        type = {Kind::I32};
        return s.take({0x11}) && s.type_ref(token) &&
               assembly_type_ref(module, token & 0xffffff, "CallType", "Microsoft.VisualBasic", assembly);
    default: return false;
    }
}

[[noreturn]] void unsupported() {
    throw StorageError{5, "unsupported Visual Basic late binding"};
}

#include "basic_value.inc"
#include "basic_coercion.inc"

[[noreturn]] void missing() {
    throw StorageError{6, "System.MissingMemberException"};
}

bool same_name(std::u16string_view name, std::string_view other) {
    if (name.size() != other.size()) return false;
    const auto fold = [](unsigned c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; };
    for (size_t i = 0; i < name.size(); ++i) {
        if (fold(name[i]) != fold(static_cast<unsigned char>(other[i]))) return false;
    }
    return true;
}

// Resolve direct, public Int32 fields only. An arbitrary metadata name must
// never acquire access to private, static, initonly or unplanned storage.
uint32_t find_field(const Plan& plan, uint32_t owner, std::u16string_view name, bool writing) {
    const metadata::PeView pe(plan.image->bytes);
    const metadata::Tables tables(pe);
    uint32_t found = 0;
    for (const auto& entry : plan.fields) {
        const auto& field = entry.second;
        const uint32_t token = entry.first;
        if (field.owner != owner || field.is_static || (token >> 24) != 4) continue;
        const auto row = token & 0xffffff;
        if ((tables.get(4, row, 0) & 7) != 6 || !same_name(name, tables.string(tables.get(4, row, 1)))) continue;
        const auto blob = tables.blob(tables.get(4, row, 2));
        if (found || (writing && field.read_only) || field.type != Type{Kind::I32} ||
            blob.size != 2 || pe.bytes()[blob.offset] != 6 || pe.bytes()[blob.offset + 1] != 8) unsupported();
        found = token;
    }
    if (!found) unsupported();
    return found;
}

}  // namespace

#include "basic_runtime.inc"

bool vb_date_argument(const Call& call) {
    if (call.id < vb::base || call.id - vb::base >= std::size(vb::methods)) return false;
    const auto& m = vb::methods[call.id - vb::base];
    if (m.first != vb::object_tag) return false;
    return m.op == vb::Operation::ConvertDate || m.op == vb::Operation::IsDate ||
           m.op == vb::Operation::TypeName || m.op == vb::Operation::VarType ||
           (m.op == vb::Operation::Convert && m.result == 14);
}

bool bind_late_binding(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    const auto row = request.parent >> 3;
    const bool legacy = assembly_type_ref(request.module, row, "LateBinding", ns, assembly);
    if (!legacy && !assembly_type_ref(request.module, row, "NewLateBinding", ns, assembly))
        return bind_basic(request, result) || vb::bind(request, result);
    for (uint32_t i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i) {
        const auto& spec = methods[i];
        if (spec.legacy != legacy || spec.name != request.name) continue;
        auto s = request.shape;
        if (!s.take({0, static_cast<uint8_t>(spec.args.size()),
                     static_cast<uint8_t>(spec.returns ? 0x1c : 1)})) continue;
        Signature signature{spec.returns ? Type{Kind::Object} : Type{}, {}, false};
        for (const char tag : spec.args) {
            Type type;
            if (!argument(request.module, s, tag, type)) return false;
            signature.parameters.push_back(type);
        }
        if (!s.end()) return false;
        result = {std::move(signature), {}, request.token, Builtin::LateBinding, i};
        return true;
    }
    return false;
}

Number invoke_late_binding(const Plan& plan, Storage& storage, StringPool& strings,
                           const Call& call, const std::vector<Number>& args,
                           Bytes& bytes, Chars& chars, DecimalValues& decimals) {
    if (call.id >= vb::base)
        return vb::Context{storage, strings, bytes, chars, decimals}.invoke(call.id - vb::base, args);
    if (call.id >= basic_base) return basic_call(strings, call.id - basic_base, args);
    constexpr Number done{Kind::Void, 0};
    if (call.id >= sizeof(methods) / sizeof(methods[0])) unsupported();
    const auto& spec = methods[call.id];
    const auto op = spec.op;
    const auto self = args.at(0);
    const auto id = static_cast<uint32_t>(self.bits);
    const auto arg = [&](char tag) {
        const auto at = spec.args.find(tag);
        return at == std::string_view::npos ? 0u : static_cast<uint32_t>(args.at(at).bits);
    };
    if (arg('T') || arg('G') || arg('C') || (arg('N') && strings.array_length(arg('N')))) unsupported();
    const auto list = arg('A');
    const auto count = list ? storage.length(list) : 0;
    if (op == Op::GetDefault && !count) return self;
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (op == Op::DynamicDefault) {
        // This overload requires IDynamicMetaObjectProvider. Arrays and
        // strings fail the managed cast before default member lookup.
        if (self.kind == Kind::Array || self.kind == Kind::String) {
            throw StorageError{6, "System.InvalidCastException"};
        }
        unsupported();
    }
    if (((spec.name == "FallbackCall" || spec.name == "FallbackGet") && (!arg('N') || !list)) ||
        (spec.name == "FallbackInvokeDefault2" && !list && !arg('B'))) {
        throw StorageError{6, "System.NullReferenceException"};
    }
    const auto value = [&](int32_t i) {
        const auto item = storage.object_element(list, i);
        if (item.kind != Kind::Object || !storage.boxed(item.bits)) unsupported();
        return storage.unbox(item.bits);
    };
    const auto box = [&](int32_t i) { return Number{Kind::Object, storage.box(i)}; };

    if (op == Op::IndexGet || op == Op::IndexSet || op == Op::InvokeDefault || op == Op::GetDefault) {
        if (spec.legacy && !list) throw StorageError{6, "System.NullReferenceException"};
        if (self.kind == Kind::Array) {
            const bool write = op == Op::IndexSet;
            if (count != (write ? 2 : 1)) throw StorageError{6, "System.RankException"};
            const auto index = value(0);
            if (!write) return box(storage.element(id, index));
            storage.set_element(id, index, value(1));
            return done;
        }
        if (self.kind == Kind::String && op != Op::IndexSet) {
            if (count != 1) missing();
            const auto index = static_cast<uint32_t>(value(0));
            const auto& text = strings.text(id);
            if (index >= text.size()) throw StorageError{6, "System.IndexOutOfRangeException"};
            return {Kind::Object, storage.box(text[index], Kind::Character)};
        }
        unsupported();
    }

    const auto name = arg('S') ? std::u16string_view(strings.text(arg('S'))) : std::u16string_view{};
    if (op == Op::Set) {
        if (count != 1 || self.kind != Kind::Object || (arg('K') && arg('K') != 4)) unsupported();
        const auto field = find_field(plan, storage.type(id), name, true);
        storage.write(id, field, static_cast<uint32_t>(value(0)));
        return done;
    }
    if (self.kind == Kind::Object && op == Op::Get && !count) {
        return box(interp::signed_bits(storage.read(id, find_field(plan, storage.type(id), name, false))));
    }
    if (self.kind == Kind::Array && !count && same_name(name, "Length")) return box(storage.length(id));
    if (self.kind != Kind::String) unsupported();
    if (op == Op::Get && !count && same_name(name, "Length")) {
        return box(static_cast<int32_t>(strings.text(id).size()));
    }
    if (same_name(name, "Substring") && (count == 1 || count == 2)) {
        const auto start = value(0);
        const auto result = count == 1 ? strings.substring(id, start) : strings.substring(id, start, value(1));
        return spec.returns ? Number{Kind::String, result} : done;
    }
    if (!count && same_name(name, "ToString")) return spec.returns ? self : done;
    missing();
}

}  // namespace novaclr::vm::typed
