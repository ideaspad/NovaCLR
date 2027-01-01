#include "field_span.h"

#include "il/decode.h"
#include "il/verify.h"
#include "span_return.h"
#include "type_query_internal.h"
#include "types/relation_index.h"

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <map>
#include <set>

namespace novaclr::bcl::net10 {
namespace {

using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using ir::ValueType;
using types::InstantiationTable;
using types::MethodId;
using types::TypeId;
using query_detail::Id;
using query_detail::operand;
using query_detail::site_at;

constexpr Id initialize_array_token = 0x060080f9;
constexpr Id read_only_span_ptr_ctor = 0x06001cd6;

void require(bool valid, Id offset = unknown_offset) {
    if (!valid) throw Failure{Error::Unsupported, "Unverified RVA field projection", unknown_offset, offset};
}

template<std::size_t N>
bool matches_bytes(Bytes bytes, const std::uint8_t (&expected)[N]) {
    return bytes.size == N && std::equal(expected, expected + N, bytes.data);
}

bool matches_list(Bytes bytes, std::initializer_list<std::uint8_t> expected) {
    return bytes.size == expected.size() && std::equal(expected.begin(), expected.end(), bytes.data);
}

bool trusted_core_mvid(const metadata::CliTables& tables) {
    constexpr std::uint8_t mvid[] = {
        0x16, 0x76, 0xf8, 0x47, 0x44, 0xcc, 0xdb, 0x40,
        0x91, 0xdb, 0xa3, 0x91, 0x40, 0x06, 0x00, 0x03
    };
    return matches_bytes(tables.guid(tables.column(1, 2)), mvid);
}

Id unique_row(const types::RelationIndex::Rows& rows, Id key) {
    Id result = 0;
    rows.visit(key, [&](Id row) {
        if (result) throw Failure{Error::BadImage, "Ambiguous RVA field declaration"};
        result = row;
    });
    if (!result) throw Failure{Error::BadImage, "Missing RVA field declaration"};
    return result;
}

Id width(std::uint8_t element) {
    switch (element) {
    case 2: case 4: case 5: return 1;
    case 3: case 6: case 7: return 2;
    case 8: case 9: case 12: return 4;
    case 10: case 11: case 13: return 8;
    default: throw Failure{Error::Unsupported, "RVA view requires a fixed-width primitive"};
    }
}

bool named(const InstantiationTable& table, MethodId id, std::string_view name) {
    const auto& method = table.method(id);
    const auto def = method.definition;
    if (def.image != table.scope().core_library() || !(method.flags & 0x10)) return false;
    const auto& image = table.scope().image(def.image);
    const auto info = image.method(def.token);
    const auto& tables = image.tables();
    return info.name == name && info.rva && info.owner == table.type(method.owner).definition.token &&
           tables.string(tables.column(info.owner, 1)) == "RuntimeHelpers" &&
           tables.string(tables.column(info.owner, 2)) == "System.Runtime.CompilerServices";
}

void remove_root(ir::ManagedSite& site, Id slot) {
    auto& roots = site.roots;
    roots.erase(std::remove_if(roots.begin(), roots.end(),
                               [slot](ir::Root root) { return root.slot == slot; }), roots.end());
}

bool is_little_endian_field(const InstantiationTable& table, Id image_index, types::FieldId id) {
    const auto& field = table.field(id);
    const auto owner = table.type(field.owner).definition;
    const auto& tables = table.scope().image(image_index).tables();
    return field.definition.image == image_index && field.flags == 0x36 &&
           tables.string(tables.column(field.definition.token, 1)) == "IsLittleEndian" &&
           table.type(field.value).element == 2 && owner.image == image_index &&
           tables.string(tables.column(owner.token, 1)) == "BitConverter" &&
           tables.string(tables.column(owner.token, 2)) == "System";
}

Bytes field_rva_layout(InstantiationTable& table, types::FieldId field, Id& rva) {
    const auto& source = table.field(field);
    const auto def = source.definition;
    const auto& owner = table.type(source.owner);
    require((source.flags & 0xfff8) == 0x0130 && owner.arguments.empty() &&
            owner.definition.image == def.image);
    const auto& image = table.scope().image(def.image);
    const auto& rows = table.relations(def.image);
    const auto& tables = image.tables();
    rva = tables.column(unique_row(rows.field_rvas, def.token & 0xffffff), 0);
    const auto& type = table.type(source.value);
    Id length = 0;
    if (type.element) {
        length = width(type.element);
    } else {
        const auto token = type.definition.token;
        const auto rid = token & 0xffffff;
        require(type.definition.image == def.image && token && type.arguments.empty() &&
                (tables.column(token, 0) & 0x118) == 0x110 &&
                table.base_type(source.value) == table.core_type("ValueType"));
        const auto end = rid == tables.rows(2) ? tables.rows(4) + 1 : tables.column(token + 1, 4);
        require(tables.column(token, 4) == end);
        const auto layout = unique_row(rows.class_sizes, rid);
        const auto pack = tables.column(layout, 0);
        require(pack && pack <= 8 && !(pack & (pack - 1)));
        length = tables.column(layout, 1);
    }
    require(rva && length);
    return image.pe().at_rva(rva, length);
}

std::set<Id> branch_and_eh_targets(const metadata::MethodBody& body, const std::vector<il::Decoded>& code) {
    std::set<Id> targets;
    for (const auto& ins : code) {
        if (ins.code == il::Code::Switch) {
            targets.insert(ins.targets.begin(), ins.targets.end());
        } else if ((ins.code >= il::Code::Br && ins.code < il::Code::Switch) ||
                   ins.code == il::Code::Leave) {
            targets.insert(ins.operand);
        }
    }
    for (const auto& clause : body.clauses) {
        targets.insert(clause.try_offset);
        targets.insert(clause.handler_offset);
        if (clause.flags == 1) {
            targets.insert(clause.class_token_or_filter_offset);
        }
    }
    return targets;
}

// The authenticated CreateSpan<T> body has a single straight-line consumer
// of both handles. Preserve its managed frame, normal span constructor, and
// every IL position. Neither handle becomes a managed object or a pointer.
void lower(InstantiationTable& table, MethodId caller, ir::CheckedMethod& method) {
    constexpr Id offsets[]{0, 1, 6, 11, 16, 18, 23, 28, 29, 34};
    require(method.instructions.size() == std::size(offsets) && method.blocks.size() == 1 &&
            method.argument_count == 1 && method.local_count == 1 && method.returns_value);
    for (Id i = 0; i < std::size(offsets); ++i) {
        require(method.instructions[i].il_offset == offsets[i], offsets[i]);
    }
    const auto element = table.method(caller).arguments.front();
    const auto arg = site_at(method, 0);
    const auto token = site_at(method, 1);
    const auto from = site_at(method, 2);
    const auto get = site_at(method, 3);
    const auto data = site_at(method, 5);
    const auto cast = site_at(method, 6);
    const auto ctor = site_at(method, 8);
    require(arg && arg->op == ManagedOp::Copy && arg->source == 0 && arg->destination == 2 &&
            token && token->op == ManagedOp::TypeToken && token->destination == 3 &&
            token->binding.symbol == element && from && from->op == ManagedOp::Call &&
            query_detail::has_projection(table.scope(), table.method(from->binding.symbol).definition,
                                         Service::TypeFromHandle) &&
            get && get->op == ManagedOp::CallVirt && get->result.type == table.core_type("RuntimeTypeHandle") &&
            get->binding.owner.type == table.core_type("Type"), 1);
    const auto property = table.method(get->binding.symbol).definition;
    require(property.image == table.scope().core_library() &&
            table.scope().image(property.image).method(property.token).name == "get_TypeHandle", 11);
    require(data && data->op == ManagedOp::Call && data->count == 3 && data->source == 2 &&
            data->binding.writes_last_argument && span_data_call(table, caller, data->binding.symbol, 18) &&
            data->result == ValueType{Kind::ByRef, table.primitive(5)}, 18);
    require(cast && cast->op == ManagedOp::Call && cast->count == 1 && cast->source == 2 &&
            cast->result == ValueType{Kind::ByRef, element} && ctor && ctor->op == ManagedOp::NewObject &&
            ctor->result.type == table.method(caller).result, 23);
    const auto& intrinsic = table.method(cast->binding.symbol);
    const auto def = intrinsic.definition;
    require(intrinsic.arguments.size() == 2 && intrinsic.arguments[0] == table.primitive(5) &&
            intrinsic.arguments[1] == element && def.image == table.scope().core_library() &&
            table.scope().image(def.image).method(def.token).name == "As", 23);
    const ValueType scalar{Kind::I32, table.primitive(8)};
    auto& leaf = method.sites[method.instructions[5].y];
    // GetSpanDataFrom reads this static at IL_0077. The read is a real
    // initialization trigger, even though this target is little-endian.
    const auto source = table.method(leaf.binding.symbol).definition;
    const auto body = table.scope().image(source.image).body(source.token);
    require(body.il.size == 148 && body.il.data[119] == 0x7e, 18);
    leaf.binding.symbol = table.bind_field(leaf.binding.symbol, operand(body.il.data + 119));
    leaf.binding.parameters[0] = scalar;
    leaf.binding.parameters[1] = scalar;
    leaf.binding.service = static_cast<Id>(Service::FieldSpanData);
    leaf.input_facts.clear();
    auto& reinterpretation = method.sites[method.instructions[6].y];
    reinterpretation.binding.service = static_cast<Id>(Service::FieldSpanCast);
    method.instructions[0] = {Op::Move, 2, 0, 0, 0};
    method.instructions[1] = {Op::ConstI32, 3, element, 0, 1};
    method.instructions[2] = {Op::Nop, 0, 0, 0, 6};
    method.instructions[3] = {Op::Nop, 0, 0, 0, 11};
    query_detail::compact_sites(method);
    for (auto& site : method.sites) {
        remove_root(site, 0);
        if (site.il_offset <= 18) {
            remove_root(site, 2);
            remove_root(site, 3);
        }
    }
    require(field_span_service(table, caller, method.sites[method.instructions[5].y]), 18);
    require(field_span_service(table, caller, method.sites[method.instructions[6].y]), 23);
}

}  // namespace

const RvaSpanSite* RvaSpanPlan::at_address(Id offset) const noexcept {
    for (const auto& site : sites) {
        if (site.address_offset == offset) return &site;
    }
    return nullptr;
}

const RvaSpanSite* RvaSpanPlan::at_constructor(MethodId target, Id offset) const noexcept {
    for (const auto& site : sites) {
        if (site.constructor_offset == offset && site.constructor == target) return &site;
    }
    return nullptr;
}

bool RvaSpanPlan::matches_constructor(MethodId target, Id offset) const noexcept {
    return at_constructor(target, offset) != nullptr;
}

bool is_field_span(const InstantiationTable& table, MethodId method) {
    const auto& target = table.method(method);
    return target.arguments.size() == 1 && target.parameters.size() == 1 &&
           named(table, method, "CreateSpan") && read_only_span(table, target.result) &&
           table.type(target.result).arguments == target.arguments;
}

bool is_initialize_array(const InstantiationTable& table, MethodId method) {
    const auto& target = table.method(method);
    const auto def = target.definition;
    const auto& scope = table.scope();
    if (def.token != initialize_array_token || !target.arguments.empty() || target.parameters.size() != 2 ||
        !named(table, method, "InitializeArray") || !scope.is_framework(def.image)) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    return trusted_core_mvid(image.tables()) && info.flags == 0x96 && !info.impl_flags &&
           matches_list(info.signature, {0x00, 0x02, 0x01, 0x12, 0x81, 0xd0, 0x11, 0x82, 0xc0});
}

bool is_rva_span_constructor(const InstantiationTable& table, MethodId method) {
    const auto& ctor = table.method(method);
    const auto def = ctor.definition;
    const auto& scope = table.scope();
    if (def.token != read_only_span_ptr_ctor || scope.core_library() != def.image ||
        !scope.is_framework(def.image) || !ctor.arguments.empty() || ctor.parameters.size() != 2 ||
        !read_only_span(table, ctor.owner) || table.type(ctor.parameters[0]).element != 0x0f ||
        table.type(ctor.parameters[1]).element != 8 || table.type(ctor.result).element != 1) {
        return false;
    }
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    if (!trusted_core_mvid(image.tables()) || info.name != ".ctor" ||
        info.owner != table.type(ctor.owner).definition.token || info.flags != 0x1886 ||
        info.impl_flags != 0x100 || !matches_list(info.signature, {0x20, 2, 1, 0x0f, 1, 8})) {
        return false;
    }
    const auto init = image.body(def.token);
    constexpr std::uint8_t expected[] = {
        0x28, 0xb4, 0x04, 0x00, 0x2b, 0x2c, 0x0f, 0xd0, 0x04, 0x00, 0x00, 0x1b, 0x28, 0x81, 0x0a, 0x00,
        0x06, 0x28, 0x48, 0x24, 0x00, 0x06, 0x04, 0x16, 0x2f, 0x05, 0x28, 0x4a, 0x24, 0x00, 0x06, 0x02,
        0x03, 0x7d, 0x1d, 0x08, 0x00, 0x0a, 0x02, 0x04, 0x7d, 0x1e, 0x08, 0x00, 0x0a, 0x2a
    };
    return !init.has_eh && !init.local_signature && matches_bytes(init.il, expected);
}

bool span_data_call(const InstantiationTable& table, MethodId caller, MethodId callee, Id offset) {
    return offset == 18 && is_field_span(table, caller) && named(table, callee, "GetSpanDataFrom");
}

// Project the authenticated RuntimeHelpers.InitializeArray(Array, RuntimeFieldHandle)
// body without exposing raw void*/MethodTable*/TypeHandle locals. Preserves the real
// InitializeArray frame, BitConverter.IsLittleEndian initialization trigger, array
// data lookup, and real managed CoreLib SpanHelpers.Memmove execution.
ir::CheckedMethod project_initialize_array(InstantiationTable& table, MethodId caller, MethodId& next) {
    require(is_initialize_array(table, caller));
    const auto def = table.method(caller).definition;
    const auto& scope = table.scope();
    const auto& image = scope.image(def.image);
    const auto body = image.body(def.token);
    constexpr std::uint8_t locals[] = {
        0x07, 0x07, 0x0f, 0x01, 0x09, 0x0f, 0x11, 0x9c, 0x34, 0x11, 0x9c, 0x4c, 0x19, 0x10, 0x05, 0x10, 0x05
    };
    constexpr std::uint8_t original[] = {
        0x02, 0x2d, 0x06, 0x18, 0x28, 0x73, 0x24, 0x00, 0x06, 0x0f, 0x01, 0x28, 0xca, 0x07, 0x00, 0x06,
        0x2c, 0x0b, 0x28, 0xb7, 0x20, 0x00, 0x06, 0x73, 0x87, 0x0c, 0x00, 0x06, 0x7a, 0x0f, 0x01, 0x28,
        0xc8, 0x07, 0x00, 0x06, 0x25, 0x6f, 0xc3, 0x07, 0x00, 0x06, 0x12, 0x00, 0x12, 0x01, 0x28, 0xdc,
        0x07, 0x00, 0x06, 0x2d, 0x0b, 0x28, 0xeb, 0x23, 0x00, 0x06, 0x73, 0x87, 0x0c, 0x00, 0x06, 0x7a,
        0x02, 0x28, 0x1b, 0x81, 0x00, 0x06, 0x0c, 0x08, 0x28, 0x57, 0x81, 0x00, 0x06, 0x0d, 0x12, 0x03,
        0x28, 0x6d, 0x81, 0x00, 0x06, 0x2d, 0x0e, 0x12, 0x03, 0x28, 0x6e, 0x81, 0x00, 0x06, 0x28, 0x4f,
        0x81, 0x00, 0x06, 0x2d, 0x0b, 0x28, 0xec, 0x23, 0x00, 0x06, 0x73, 0x87, 0x0c, 0x00, 0x06, 0x7a,
        0x08, 0x7b, 0x06, 0x16, 0x00, 0x04, 0xe0, 0x02, 0x6f, 0x69, 0x02, 0x00, 0x06, 0x5a, 0x13, 0x04,
        0x11, 0x04, 0x07, 0xe0, 0x36, 0x0b, 0x28, 0xeb, 0x23, 0x00, 0x06, 0x73, 0x87, 0x0c, 0x00, 0x06,
        0x7a, 0x06, 0x13, 0x05, 0x28, 0xe0, 0x05, 0x00, 0x06, 0x02, 0x28, 0xaa, 0x7b, 0x00, 0x06, 0x13,
        0x06, 0x7e, 0xd8, 0x03, 0x00, 0x04, 0x26, 0x11, 0x06, 0x11, 0x05, 0x11, 0x04, 0x28, 0xab, 0x1e,
        0x00, 0x06, 0x2a
    };
    const auto& rows = image.tables();
    require(!body.has_eh && body.local_signature && body.max_stack >= 4 &&
            matches_bytes(rows.blob(rows.column(body.local_signature, 0)), locals) &&
            matches_bytes(body.il, original));
    const auto array_type = table.core_type("Array");
    const auto i32 = table.primitive(8);
    const auto u8 = table.primitive(5);
    const auto nuint = table.primitive(0x19);
    const auto u8_ref = table.byref(u8);
    const auto endian_field = table.bind_field(caller, 0x040003d8);
    const auto payload_method = table.bind_method(caller, 0x06007baa);
    const auto memmove_method = table.bind_method(caller, 0x06001eab);
    const auto& payload = table.method(payload_method);
    const auto& memmove = table.method(memmove_method);
    require(is_little_endian_field(table, def.image, endian_field), 0xa1);
    require(matches_array_projection(scope, payload.definition, Service::ArrayPayload) &&
            payload.arguments.empty() && payload.parameters == std::vector<TypeId>{array_type} &&
            payload.result == u8_ref, 0x9a);
    require(memmove.definition == types::Definition{def.image, 0x06001eab} &&
            (memmove.flags & 0x10) && memmove.arguments.empty() &&
            memmove.parameters == std::vector<TypeId>{u8_ref, u8_ref, nuint} &&
            table.type(memmove.result).element == 1, 0xad);

    struct BindContext {
        InstantiationTable& table;
        ir::ManagedBinding init_data;
        ir::ManagedBinding payload;
        ir::ManagedBinding memmove;
    };
    BindContext context{table, {}, {}, {}};
    context.init_data.symbol = endian_field;
    context.init_data.service = static_cast<Id>(Service::InitializeArrayData);
    context.init_data.parameters = {{Kind::Ref, array_type}, {Kind::I32, i32}, {Kind::ByRef, nuint}};
    context.init_data.value = {Kind::ByRef, u8};

    context.payload.symbol = payload_method;
    context.payload.service = static_cast<Id>(Service::ArrayPayload);
    context.payload.parameters = {{Kind::Ref, array_type}};
    context.payload.value = {Kind::ByRef, u8};

    context.memmove.symbol = memmove_method;
    context.memmove.parameters = {{Kind::ByRef, u8}, {Kind::ByRef, u8}, {Kind::NativeInt, nuint}};
    context.memmove.value = {};

    il::ManagedInput input;
    input.arguments = {{Kind::Ref, array_type}, {Kind::I32, i32}};
    input.locals = {{Kind::NativeInt, nuint}, {Kind::ByRef, u8}, {Kind::ByRef, u8}};
    input.result = {};
    input.primitive = [](void* raw, std::uint8_t element) {
        return static_cast<BindContext*>(raw)->table.primitive(element);
    };
    input.compatible = [](void*, ValueType actual, ValueType expected) {
        if (actual.kind != expected.kind) return false;
        if (actual.kind == Kind::ByRef) {
            return actual.type && actual.type == expected.type &&
                   (!actual.readonly_byref || expected.readonly_byref);
        }
        return actual.type == expected.type || actual.kind == Kind::I32 ||
               actual.kind == Kind::NativeInt;
    };
    input.bind = [](void* raw, ManagedOp op, Id token, Id offset) {
        auto& ctx = *static_cast<BindContext*>(raw);
        require(op == ManagedOp::Call, offset);
        if (token == 0x060007dc && offset == 7) return ctx.init_data;
        if (token == 0x06007baa && offset == 14) return ctx.payload;
        if (token == 0x06001eab && offset == 23) return ctx.memmove;
        require(false, offset);
        return ir::ManagedBinding{};
    };
    constexpr std::uint8_t projected[] = {
        0x16,                          // off 0  -> 0x00: ldc.i4.0
        0xe0,                          // off 1  -> 0x01: conv.u
        0x0a,                          // off 2  -> 0x09: stloc.0
        0x02,                          // off 3  -> 0x1d: ldarg.0
        0x03,                          // off 4  -> 0x1f: ldarg.1
        0x12, 0x00,                    // off 5  -> 0x2c: ldloca.s 0
        0x28, 0xdc, 0x07, 0x00, 0x06,  // off 7  -> 0x2e: call InitializeArrayData
        0x0b,                          // off 12 -> 0x92: stloc.1
        0x02,                          // off 13 -> 0x99: ldarg.0
        0x28, 0xaa, 0x7b, 0x00, 0x06,  // off 14 -> 0x9a: call ArrayPayload
        0x0c,                          // off 19 -> 0x9f: stloc.2
        0x08,                          // off 20 -> 0xa7: ldloc.2
        0x07,                          // off 21 -> 0xa9: ldloc.1
        0x06,                          // off 22 -> 0xab: ldloc.0
        0x28, 0xab, 0x1e, 0x00, 0x06,  // off 23 -> 0xad: call SpanHelpers::Memmove
        0x2a                           // off 28 -> 0xb2: ret
    };
    constexpr Id proj_offsets[] = {0, 1, 2, 3, 4, 5, 7, 12, 13, 14, 19, 20, 21, 22, 23, 28};
    constexpr Id orig_offsets[] = {
        0x00, 0x01, 0x09, 0x1d, 0x1f, 0x2c, 0x2e, 0x92,
        0x99, 0x9a, 0x9f, 0xa7, 0xa9, 0xab, 0xad, 0xb2
    };
    static_assert(std::size(proj_offsets) == std::size(orig_offsets));
    auto remap = [&](Id offset) -> Id {
        for (std::size_t i = 0; i < std::size(proj_offsets); ++i) {
            if (proj_offsets[i] == offset) return orig_offsets[i];
        }
        require(false, offset);
        return unknown_offset;
    };
    auto checked = il::verify({{projected, sizeof(projected)}, 2, 3, 4, false, false,
                               &context, nullptr, &input});
    require(checked.instructions.size() == std::size(orig_offsets) && checked.blocks.size() == 1);
    for (std::size_t i = 0; i < std::size(orig_offsets); ++i) {
        require(checked.instructions[i].il_offset == proj_offsets[i]);
        checked.instructions[i].il_offset = orig_offsets[i];
    }
    bool verified_init = false;
    for (auto& site : checked.sites) {
        site.il_offset = remap(site.il_offset);
        if (site.binding.service == static_cast<Id>(Service::InitializeArrayData)) {
            require(!verified_init && field_span_service(table, caller, site), site.il_offset);
            verified_init = true;
        }
    }
    require(verified_init);
    next = memmove_method;
    return checked;
}

namespace {

RvaSpanPlan prove_rva_spans_impl(InstantiationTable& table, MethodId caller,
                                 const std::vector<TypeId>* provided_locals) {
    const auto def = table.method(caller).definition;
    const auto body = table.scope().image(def.image).body(def.token);
    if (!body.il.size || std::find(body.il.data, body.il.data + body.il.size, 0x7fu) == body.il.data + body.il.size) {
        return {};
    }
    const auto code = il::decode(body.il);
    const auto targets = branch_and_eh_targets(body, code);
    std::vector<TypeId> fetched_locals;
    bool locals_loaded = provided_locals != nullptr;
    RvaSpanPlan plan;
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i].code != il::Code::Ldsflda || !code[i].prefixes.empty() ||
            (code[i].operand >> 24) != 4) {
            continue;
        }
        const auto field = table.bind_field(caller, code[i].operand);
        if ((table.field(field).flags & 0x0100u) == 0) {
            continue;
        }
        const auto off = code[i].il_offset;
        require(i + 2 < code.size() && !targets.count(code[i + 1].il_offset) &&
                !targets.count(code[i + 2].il_offset) &&
                code[i + 1].code == il::Code::LdcI4 && code[i + 1].prefixes.empty() &&
                (code[i + 2].code == il::Code::Newobj || code[i + 2].code == il::Code::Call) &&
                code[i + 2].prefixes.empty(), off);
        const bool in_place = code[i + 2].code == il::Code::Call;
        Id local_index = 0;
        if (in_place) {
            require(i >= 1 && !targets.count(off) &&
                    code[i - 1].code == il::Code::Ldloca && code[i - 1].prefixes.empty(), off);
            local_index = code[i - 1].operand;
        }
        require(table.initializer(table.field(field).owner) == 0, off);
        const auto ctor = table.bind_method(caller, code[i + 2].operand);
        require(is_rva_span_constructor(table, ctor), off);
        if (in_place) {
            if (!locals_loaded) {
                std::map<Id, types::IndirectSignature> functions;
                fetched_locals = table.locals(caller, functions);
                locals_loaded = true;
            }
            const auto& locals = provided_locals ? *provided_locals : fetched_locals;
            require(local_index < locals.size() && locals[local_index] == table.method(ctor).owner, off);
        }
        const auto element = table.type(table.method(ctor).owner).arguments.front();
        const auto data = field_span_data(table, field, element);
        const auto count = code[i + 1].operand;
        require(count <= INT32_MAX && count <= data.count, off);
        plan.sites.push_back({off, code[i + 2].il_offset, field, ctor, element, count,
                              in_place, local_index});
    }
    return plan;
}

}  // namespace

RvaSpanPlan prove_rva_spans(InstantiationTable& table, MethodId caller) {
    return prove_rva_spans_impl(table, caller, nullptr);
}

RvaSpanPlan prove_rva_spans(InstantiationTable& table, MethodId caller,
                            const std::vector<TypeId>& locals) {
    return prove_rva_spans_impl(table, caller, &locals);
}

bool field_span_service(const InstantiationTable& table, MethodId caller, const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    if (site.op != ManagedOp::Call ||
        binding.owner.kind != Kind::Void || site.result.kind != Kind::ByRef ||
        site.result.readonly_byref || !(site.result == binding.value) ||
        site.source == UINT32_MAX || site.source != site.destination ||
        binding.parameters.size() != site.count || binding.host_callback ||
        binding.constructor || binding.delegate || binding.constrained_type ||
        binding.function || binding.vararg_start != UINT32_MAX ||
        binding.transfer != ir::CallTransfer::Normal || binding.writes_receiver) return false;
    const auto operation = static_cast<Service>(binding.service);
    const auto def = table.method(caller).definition;
    const auto& image = table.scope().image(def.image);
    const auto& tables = image.tables();
    if (operation == Service::InitializeArrayData) {
        if (!is_initialize_array(table, caller) || site.il_offset != 0x2e || site.count != 3 ||
            binding.writes_last_argument || !is_little_endian_field(table, def.image, binding.symbol) ||
            site.source > UINT32_MAX - 2) return false;
        const auto& array_param = binding.parameters[0];
        const auto& field_param = binding.parameters[1];
        const auto& out_param = binding.parameters[2];
        if (array_param.kind != Kind::Ref || array_param.readonly_byref || !array_param.type ||
            array_param.type != table.method(caller).parameters[0] ||
            field_param.kind != Kind::I32 || field_param.readonly_byref ||
            out_param.kind != Kind::ByRef || out_param.readonly_byref || !out_param.type ||
            table.type(out_param.type).element != 0x19 ||
            table.type(site.result.type).element != 5) return false;
        bool rooted_array = false;
        bool rooted_out = false;
        for (const auto& root : site.roots) {
            if (root.slot == site.source + 1) return false;
            if (root.slot == site.source) {
                if (rooted_array || !(root.value == array_param)) return false;
                rooted_array = true;
            } else if (root.slot == site.source + 2) {
                if (rooted_out || !(root.value == out_param)) return false;
                rooted_out = true;
            }
        }
        return rooted_array && rooted_out;
    }
    if (!is_field_span(table, caller)) return false;
    if (operation == Service::FieldSpanData && site.il_offset == 18 && site.count == 3) {
        const auto& out_param = binding.parameters[2];
        if (!binding.writes_last_argument || !is_little_endian_field(table, def.image, binding.symbol) ||
            binding.parameters[0].kind != Kind::I32 || binding.parameters[0].readonly_byref ||
            binding.parameters[1].kind != Kind::I32 || binding.parameters[1].readonly_byref ||
            out_param.kind != Kind::ByRef || out_param.readonly_byref || !out_param.type ||
            table.type(out_param.type).element != 8 || table.type(site.result.type).element != 5 ||
            site.source > UINT32_MAX - 2) return false;
        bool rooted = false;
        for (const auto& root : site.roots) {
            if (root.slot == site.source || root.slot == site.source + 1) return false;
            if (root.slot != site.source + 2) continue;
            if (rooted || !(root.value == out_param)) return false;
            rooted = true;
        }
        return rooted;
    }
    if (operation != Service::FieldSpanCast || site.il_offset != 23 || site.count != 1 ||
        binding.writes_last_argument) return false;
    const auto& input = binding.parameters[0];
    if (input.kind != Kind::ByRef || input.readonly_byref || !input.type ||
        table.type(input.type).element != 5) return false;
    bool rooted = false;
    for (const auto& root : site.roots) {
        if (root.slot != site.source) continue;
        if (rooted || !(root.value == input)) return false;
        rooted = true;
    }
    if (!rooted) return false;
    const auto& intrinsic = table.method(binding.symbol);
    if (intrinsic.definition.image != def.image || intrinsic.arguments.size() != 2) return false;
    const auto info = image.method(intrinsic.definition.token);
    return info.name == "As" && tables.string(tables.column(info.owner, 1)) == "Unsafe" &&
           tables.string(tables.column(info.owner, 2)) == "System.Runtime.CompilerServices" &&
           table.type(intrinsic.arguments[0]).element == 5 &&
           intrinsic.arguments[1] == table.method(caller).arguments.front() &&
           site.result.type == intrinsic.arguments[1];
}

Id find_unique_table_row(const metadata::CliTables& tables, Id table_id, Id key_col, Id key) {
    Id result = 0;
    const auto count = tables.rows(table_id);
    for (Id row = 1; row <= count; ++row) {
        const auto token = (table_id << 24) | row;
        if (tables.column(token, key_col) != key) continue;
        if (result) return 0;
        result = token;
    }
    return result;
}

bool has_type_cctor(const metadata::CliImage& image, Id type_token) {
    const auto& tables = image.tables();
    const auto rid = type_token & 0xffffffu;
    if (!rid || rid > tables.rows(2)) return true;
    const auto begin = tables.column(type_token, 5);
    const auto end = rid == tables.rows(2) ? tables.rows(6) + 1 : tables.column(type_token + 1, 5);
    for (Id row = begin; row < end; ++row) {
        const auto token = 0x06000000u | row;
        const auto info = image.method(token);
        if (info.name == ".cctor" && (info.flags & 0x1810u) == 0x1810u) return true;
    }
    return false;
}

bool valid_rva_extent(const InstantiationTable& table, types::FieldId field_id, TypeId element, Id count) {
    const auto& source = table.field(field_id);
    const auto def = source.definition;
    const auto& owner = table.type(source.owner);
    if ((source.flags & 0xfff8u) != 0x0130u || !owner.arguments.empty() ||
        owner.definition.image != def.image || !owner.definition.token) {
        return false;
    }
    const auto& image = table.scope().image(def.image);
    if (has_type_cctor(image, owner.definition.token)) return false;
    const auto& tables = image.tables();
    const auto rva_row = find_unique_table_row(tables, 29, 1, def.token & 0xffffffu);
    if (!rva_row) return false;
    const Id rva = tables.column(rva_row, 0);
    const auto& type = table.type(source.value);
    Id length = 0;
    if (type.element) {
        length = width(type.element);
    } else {
        const auto token = type.definition.token;
        const auto rid = token & 0xffffffu;
        if (type.definition.image != def.image || !token || !type.arguments.empty() ||
            (tables.column(token, 0) & 0x118u) != 0x110u || !table.is_value_type(source.value)) {
            return false;
        }
        const auto end = rid == tables.rows(2) ? tables.rows(4) + 1 : tables.column(token + 1, 4);
        if (tables.column(token, 4) != end) return false;
        const auto layout = find_unique_table_row(tables, 15, 2, rid);
        if (!layout) return false;
        const auto pack = tables.column(layout, 0);
        if (!pack || pack > 8 || (pack & (pack - 1))) return false;
        length = tables.column(layout, 1);
    }
    const auto size = width(table.type(element).element);
    if (!rva || !length || (rva % size) || (length % size)) return false;
    (void)image.pe().at_rva(rva, length);
    return count <= INT32_MAX && count <= length / size;
}

bool rva_span_ctor_matches_il(const InstantiationTable& table, MethodId caller,
                              Id ctor_tok, MethodId ctor_id, TypeId expected_element) {
    const auto& caller_method = table.method(caller);
    const auto def = caller_method.definition;
    const auto& scope = table.scope();
    const auto& ctor = table.method(ctor_id);
    const auto ctor_owner = table.type(ctor.owner).definition;
    const auto tag = ctor_tok >> 24;
    if (tag == 0x06) {
        const auto& caller_owner = table.type(caller_method.owner);
        return ctor.definition == types::Definition{def.image, ctor_tok} &&
               caller_owner.definition == ctor_owner &&
               caller_owner.arguments == table.type(ctor.owner).arguments;
    }
    if (tag != 0x0a) return false;
    const auto& tables = scope.image(def.image).tables();
    const auto rid = ctor_tok & 0xffffffu;
    if (!rid || rid > tables.rows(10)) return false;
    const auto parent = tables.column(ctor_tok, 0);
    if ((parent & 7u) != 4u) return false;
    const auto spec_rid = parent >> 3;
    if (!spec_rid || spec_rid > tables.rows(0x1b)) return false;
    const auto spec_tok = 0x1b000000u | spec_rid;
    const auto spec = metadata::parse_signature(
        tables.blob(tables.column(spec_tok, 0)), metadata::SignatureKind::TypeSpec).return_type;
    if (spec.element != 0x15 || spec.generic_kind != 0x11 || spec.pinned ||
        !spec.modifiers.empty() || spec.children.size() != 1 ||
        scope.type(def.image, spec.token) != ctor_owner) {
        return false;
    }
    const auto& arg = spec.children[0];
    if (arg.pinned || !arg.modifiers.empty() || !arg.children.empty()) return false;
    const auto& expected = table.type(expected_element);
    bool arg_ok = false;
    if (arg.element >= 0x02 && arg.element <= 0x0d) {
        arg_ok = expected.element == arg.element;
    } else if (arg.element == 0x13) {
        const auto& owner_args = table.type(caller_method.owner).arguments;
        arg_ok = arg.index < owner_args.size() && owner_args[arg.index] == expected_element;
    } else if (arg.element == 0x1e) {
        arg_ok = arg.index < caller_method.arguments.size() &&
                 caller_method.arguments[arg.index] == expected_element;
    } else if (arg.element == 0x11) {
        arg_ok = expected.definition.token != 0 &&
                 scope.type(def.image, arg.token) == expected.definition;
    }
    if (!arg_ok) return false;
    return ctor_owner.image == ctor.definition.image &&
           scope.find_declaration(def.image, ctor_tok, ctor_owner, false) == ctor.definition.token;
}

bool valid_rva_span_site(const InstantiationTable& table, MethodId caller,
                         const ir::CheckedMethod& checked, const ir::ManagedSite& site) {
    const auto& binding = site.binding;
    if (site.op != ManagedOp::Call ||
        static_cast<Service>(binding.service) != Service::RvaFieldAddress ||
        site.count != 0 || site.source != site.destination ||
        site.destination >= checked.slot_count || !binding.symbol ||
        binding.owner.kind != Kind::Void || !binding.parameters.empty() ||
        site.result.kind != Kind::ByRef || site.result.readonly_byref || !site.result.type ||
        !(site.result == binding.value) || binding.host_callback || binding.constructor ||
        binding.delegate || binding.constrained_type || binding.function ||
        binding.vararg_start != UINT32_MAX || binding.transfer != ir::CallTransfer::Normal ||
        binding.writes_receiver || binding.writes_last_argument) {
        return false;
    }
    for (const auto& root : site.roots) {
        if (root.slot >= site.source) return false;
    }
    Id index = UINT32_MAX;
    for (Id i = 0; i < checked.instructions.size(); ++i) {
        const auto& ins = checked.instructions[i];
        if (ins.op == Op::Managed && ins.y < checked.sites.size() && &checked.sites[ins.y] == &site) {
            if (index != UINT32_MAX || ins.x != site.source || ins.z != 0 || ins.il_offset != site.il_offset) {
                return false;
            }
            index = i;
        }
    }
    if (index == UINT32_MAX || index + 2 >= checked.instructions.size()) {
        return false;
    }
    const auto& length_ins = checked.instructions[index + 1];
    const auto* ctor = site_at(checked, index + 2);
    if (length_ins.op != Op::ConstI32 || length_ins.x != site.destination + 1 ||
        !ctor || ctor->binding.service || !ctor->binding.constructor ||
        ctor->binding.delegate || ctor->binding.host_callback ||
        ctor->binding.constrained_type || ctor->binding.function ||
        ctor->binding.vararg_start != UINT32_MAX ||
        ctor->binding.transfer != ir::CallTransfer::Normal ||
        ctor->binding.parameters.size() != 2 || !(ctor->binding.parameters[0] == site.result) ||
        ctor->binding.parameters[1].kind != Kind::I32 ||
        !is_rva_span_constructor(table, ctor->binding.symbol)) {
        return false;
    }
    const auto owner_type = table.method(ctor->binding.symbol).owner;
    if (table.type(owner_type).arguments.front() != site.result.type) {
        return false;
    }
    const bool in_place = ctor->op == ManagedOp::Call;
    const ir::ManagedSite* addr = nullptr;
    Id local_index = 0;
    if (in_place) {
        if (index == 0 || !query_detail::single_block(checked, index - 1, 4)) {
            return false;
        }
        addr = site_at(checked, index - 1);
        if (!addr || addr->op != ManagedOp::Address || !(addr->binding == ir::ManagedBinding{}) ||
            addr->count != 1 ||
            addr->source < checked.argument_count ||
            addr->source - checked.argument_count >= checked.locals.size() ||
            addr->destination + 1 != site.destination ||
            addr->result.readonly_byref ||
            !(addr->result == ValueType{Kind::ByRef, owner_type})) {
            return false;
        }
        local_index = addr->source - checked.argument_count;
        if (!(checked.locals[local_index] == ValueType{Kind::Value, owner_type}) ||
            ctor->count != 3 || ctor->source != addr->destination || ctor->destination != 0 ||
            ctor->result.kind != Kind::Void || !(ctor->binding.value == ValueType{}) ||
            !ctor->binding.writes_receiver || ctor->binding.writes_last_argument ||
            !(ctor->binding.owner == ValueType{Kind::Value, owner_type})) {
            return false;
        }
        bool found_recv_root = false;
        bool found_ptr_root = false;
        for (const auto& root : ctor->roots) {
            if (root.slot == ctor->source && root.value == ValueType{Kind::ByRef, owner_type}) {
                found_recv_root = true;
            }
            if (root.slot == ctor->source + 1 && root.value == site.result) {
                found_ptr_root = true;
            }
        }
        if (!found_recv_root || !found_ptr_root) {
            return false;
        }
    } else {
        if (ctor->op != ManagedOp::NewObject || !query_detail::single_block(checked, index, 3) ||
            ctor->count != 2 || ctor->source != site.destination ||
            ctor->destination != site.destination ||
            !(ctor->result == ValueType{Kind::Value, owner_type})) {
            return false;
        }
    }
    const auto count = length_ins.y;
    try {
        const auto def = table.method(caller).definition;
        const auto& scope = table.scope();
        const auto body = scope.image(def.image).body(def.token);
        const auto code = il::decode(body.il);
        const auto targets = branch_and_eh_targets(body, code);
        const auto& field = table.field(binding.symbol);
        if (field.definition.image != def.image) return false;
        bool matched_il = false;
        for (std::size_t i = 0; i + 2 < code.size(); ++i) {
            if (code[i].il_offset != site.il_offset) continue;
            const bool prefix_ok = !in_place ||
                (i >= 1 && !targets.count(code[i].il_offset) &&
                 code[i - 1].il_offset == addr->il_offset &&
                 code[i - 1].code == il::Code::Ldloca && code[i - 1].prefixes.empty() &&
                 code[i - 1].operand == local_index);
            matched_il = prefix_ok &&
                         code[i].code == il::Code::Ldsflda && code[i].prefixes.empty() &&
                         code[i].operand == field.definition.token &&
                         !targets.count(code[i + 1].il_offset) && !targets.count(code[i + 2].il_offset) &&
                         code[i + 1].il_offset == length_ins.il_offset &&
                         code[i + 1].code == il::Code::LdcI4 && code[i + 1].prefixes.empty() &&
                         code[i + 1].operand == count &&
                         code[i + 2].il_offset == ctor->il_offset &&
                         code[i + 2].code == (in_place ? il::Code::Call : il::Code::Newobj) &&
                         code[i + 2].prefixes.empty() &&
                         rva_span_ctor_matches_il(table, caller, code[i + 2].operand,
                                                  ctor->binding.symbol, site.result.type);
            break;
        }
        return matched_il && valid_rva_extent(table, binding.symbol, site.result.type, count);
    } catch (const Failure&) {
        return false;
    }
}

// The sealed image directory owns this memory for the lifetime of all
// executions. Never use the address of a caller-provided file buffer.
Bytes field_rva_bytes(InstantiationTable& table, types::FieldId field) {
    Id rva = 0;
    return field_rva_layout(table, field, rva);
}

FieldSpanData field_span_data(InstantiationTable& table, types::FieldId field, TypeId element) {
    Id rva = 0;
    const auto bytes = field_rva_layout(table, field, rva);
    const auto size = width(table.type(element).element);
    require(!(rva % size) && !(bytes.size % size));
    return {bytes, bytes.size / size};
}

void project_field_spans(InstantiationTable& table, MethodId caller,
                         ir::CheckedMethod& method, const std::vector<ir::Fact>& inputs,
                         const RvaSpanPlan* rva_spans) {
    if (is_field_span(table, caller)) {
        lower(table, caller, method);
        return;
    }
    bool changed = false;
    for (Id i = 0; i < method.instructions.size(); ++i) {
        const auto site = site_at(method, i);
        if (!site) continue;
        if (rva_spans && site->op == ManagedOp::StaticAddress && !site->binding.service) {
            if (const auto* rva = rva_spans->at_address(site->il_offset)) {
                require(rva->field == site->binding.symbol &&
                        site->result == ValueType{Kind::ByRef, rva->element} &&
                        i + 2 < method.instructions.size(), site->il_offset);
                const auto& length_ins = method.instructions[i + 1];
                const auto* ctor = site_at(method, i + 2);
                if (rva->in_place) {
                    require(i >= 1 && query_detail::single_block(method, i - 1, 4), site->il_offset);
                    const auto* addr = site_at(method, i - 1);
                    const auto owner_type = table.method(rva->constructor).owner;
                    require(addr && addr->op == ManagedOp::Address &&
                            addr->binding == ir::ManagedBinding{} && addr->count == 1 &&
                            addr->source == method.argument_count + rva->local_index &&
                            addr->destination + 1 == site->destination &&
                            !addr->result.readonly_byref &&
                            addr->result == ValueType{Kind::ByRef, owner_type} &&
                            length_ins.op == Op::ConstI32 && length_ins.x == site->destination + 1 &&
                            length_ins.y == rva->count && ctor && ctor->op == ManagedOp::Call &&
                            !ctor->binding.service && ctor->il_offset == rva->constructor_offset &&
                            ctor->binding.symbol == rva->constructor && ctor->binding.constructor &&
                            ctor->binding.writes_receiver && ctor->count == 3 &&
                            ctor->source == addr->destination && ctor->destination == 0 &&
                            ctor->result.kind == Kind::Void, site->il_offset);
                } else {
                    require(query_detail::single_block(method, i, 3) &&
                            length_ins.op == Op::ConstI32 && length_ins.x == site->destination + 1 &&
                            length_ins.y == rva->count && ctor && ctor->op == ManagedOp::NewObject &&
                            !ctor->binding.service && ctor->il_offset == rva->constructor_offset &&
                            ctor->binding.symbol == rva->constructor && ctor->count == 2 &&
                            ctor->source == site->destination, site->il_offset);
                }
                auto& producer = method.sites[method.instructions[i].y];
                producer.op = ManagedOp::Call;
                producer.source = producer.destination;
                producer.count = 0;
                producer.binding = {};
                producer.binding.symbol = rva->field;
                producer.binding.service = static_cast<Id>(Service::RvaFieldAddress);
                producer.binding.value = producer.result;
                producer.input_facts.clear();
                method.instructions[i].x = producer.source;
                method.instructions[i].z = 0;
                if (!rva->in_place && i + 3 < method.instructions.size() &&
                    query_detail::single_block(method, i + 2, 2)) {
                    const auto use = site_at(method, i + 3);
                    if (use && use->op == ManagedOp::Call && !use->binding.service && use->count == 1 &&
                        use->source == ctor->destination && use->binding.owner.kind == Kind::Void &&
                        use->binding.parameters.size() == 1 && use->binding.parameters[0] == ctor->result) {
                        auto& edge = method.sites[method.instructions[i + 3].y];
                        edge.input_facts = {{ir::FactKind::SpanLength, rva->count}};
                    }
                }
                require(valid_rva_span_site(table, caller, method, producer), producer.il_offset);
                continue;
            }
        }
        if (site->op == ManagedOp::Call && !site->binding.service &&
            table.method(site->binding.symbol).read_only_index &&
            read_only_span(table, table.method(site->binding.symbol).owner)) {
            // A verified read-only pinned char indexer (e.g. fixed (char* p = ros))
            // carries readonly_byref=true into an immediately following same-block
            // store into a declared readonly_byref char local.
            if (site->result.readonly_byref && site->binding.value.readonly_byref &&
                site->result.kind == Kind::ByRef && site->result.type &&
                table.type(site->result.type).element == 3u) {
                const auto store = i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2)
                    ? site_at(method, i + 1) : nullptr;
                const auto first_local = method.argument_count;
                if (store && store->op == ManagedOp::Copy && !store->binding.service &&
                    store->count == 1 && store->source == site->destination &&
                    store->destination >= first_local &&
                    store->destination - first_local < method.locals.size() &&
                    method.locals[store->destination - first_local] ==
                        ir::ValueType{Kind::ByRef, site->result.type, true}) {
                    continue;
                }
            }
            // The modreq(InAttribute) reference may only be read and discarded,
            // or returned directly from a verified readonly-byref method.
            require(i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2),
                    site->il_offset);
            const auto read = site_at(method, i + 1);
            if (read && read->op == ManagedOp::Return && read->count == 1 &&
                read->source == site->destination &&
                site->result.readonly_byref && site->binding.value.readonly_byref &&
                table.method(caller).read_only_index) {
                continue;
            }
            require(read && read->op == ManagedOp::LoadIndirect && read->source == site->destination &&
                    read->count == 1 && read->binding.value.type == site->result.type, site->il_offset);
            // A non-aliased incoming value passed straight to its indexer.
            // Restrict the hand-off to a single block with no re-entry.
            const auto last = static_cast<Id>(method.instructions.size() - 1);
            const auto* ret_site = site_at(method, last);
            const bool returns = method.instructions[last].op == Op::Ret ||
                (ret_site && ret_site->op == ManagedOp::Return);
            if (i == 2 && method.blocks.size() == 1 && method.regions.empty() && returns &&
                method.instructions[1].op == Op::ConstI32 &&
                method.instructions[1].x == site->source + 1 && site->input_facts.size() == 2) {
                const auto address = site_at(method, 0);
                if (address && address->op == ManagedOp::Address && address->source < inputs.size() &&
                    address->source < method.argument_count && address->destination == site->source &&
                    inputs[address->source].kind == ir::FactKind::SpanLength) {
                    auto& target_facts = method.sites[method.instructions[i].y].input_facts;
                    target_facts[0] = inputs[address->source];
                    const auto limit = inputs[address->source].bits;
                    if (limit && method.instructions[1].y < limit) {
                        target_facts[1] = {ir::FactKind::BelowUnsigned, limit};
                    }
                }
            }
        }
        if (site->op == ManagedOp::TypeToken && !site->binding.symbol) {
            require(i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2),
                    site->il_offset);
            const auto next = site_at(method, i + 1);
            require(next && next->op == ManagedOp::Call && !next->binding.service &&
                    (is_field_span(table, next->binding.symbol) ||
                     is_initialize_array(table, next->binding.symbol)), site->il_offset);
            continue;
        }
        if (site->op != ManagedOp::Call || site->binding.service) continue;
        const bool span_call = is_field_span(table, site->binding.symbol);
        const bool array_call = !span_call && is_initialize_array(table, site->binding.symbol);
        if (!span_call && !array_call) continue;
        const auto off = site->il_offset;
        require(i && query_detail::single_block(method, i - 1, 2), off);
        const auto token = site_at(method, i - 1);
        const auto handle_index = array_call ? 1u : 0u;
        const auto handle_slot = site->source + handle_index;
        require(token && token->op == ManagedOp::TypeToken && !token->binding.symbol &&
                token->result == ValueType{Kind::Value, table.core_type("RuntimeFieldHandle")} &&
                site->count == (array_call ? 2u : 1u) && token->destination == handle_slot &&
                (array_call ? (site->result.kind == Kind::Void && site->binding.parameters.size() == 2 &&
                               site->binding.parameters[0].kind == Kind::Ref &&
                               site->binding.parameters[1] == token->result)
                            : (site->source == site->destination && site->binding.parameters.size() == 1 &&
                               site->binding.parameters[0] == token->result)), off);
        const auto def = table.method(caller).definition;
        const auto il = table.scope().image(def.image).body(def.token).il;
        const auto first = token->il_offset;
        require(first < il.size && il.size - first >= 10 && off == first + 5, off);
        const auto p = il.data + first;
        require(p[0] == 0xd0 && (operand(p) >> 24) == 4 && p[5] == 0x28 &&
                table.bind_method(caller, operand(p + 5)) == site->binding.symbol, off);
        const auto field = table.bind_field(caller, operand(p));
        if (span_call) {
            const auto id = table.method(site->binding.symbol).arguments.front();
            const auto span = field_span_data(table, field, id);
            // No intervening store, call or branch may alias or replace the
            // newly produced by-value span before a direct one-argument consumer.
            if (i + 1 < method.instructions.size() && query_detail::single_block(method, i, 2)) {
                const auto use = site_at(method, i + 1);
                if (use && use->op == ManagedOp::Call && !use->binding.service && use->count == 1 &&
                    use->source == site->destination && use->binding.owner.kind == Kind::Void &&
                    use->binding.parameters.size() == 1 && use->binding.parameters[0] == site->result) {
                    auto& edge = method.sites[method.instructions[i + 1].y];
                    edge.input_facts = {{ir::FactKind::SpanLength, span.count}};
                }
            }
        } else {
            (void)field_rva_bytes(table, field);
        }
        auto& call = method.sites[method.instructions[i].y];
        method.instructions[i - 1] = {Op::ConstI32, handle_slot, field, 0, first};
        call.binding.parameters[handle_index] = {Kind::I32, table.primitive(8)};
        call.input_facts.clear();
        remove_root(call, handle_slot);
        changed = true;
    }
    if (changed) query_detail::compact_sites(method);
}

}  // namespace novaclr::bcl::net10
