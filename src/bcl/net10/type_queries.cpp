#include "type_queries.h"

#include "array_assignment.h"
#include "array_view.h"
#include "intrinsic_call.h"
#include "readonly_bytes.h"
#include "type_query_internal.h"
#include "il/decode.h"
#include "types/layout_table.h"

#include <iterator>
#include <utility>

namespace novaclr::bcl::net10 {
namespace {

using query_detail::compact_sites;
using query_detail::has_projection;
using query_detail::operand;
using query_detail::single_block;
using query_detail::site_at;
using ir::Kind;
using ir::ManagedOp;
using ir::Op;
using ir::ValueType;
using Id = std::uint32_t;

// Only a normal return can establish this fact. A null input throws in
// GetType, and the original body and both calls still have to execute.
bool same_type_exit(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                    const ir::Fact* args, Id count, Id* remaining) {
    if (count != 2 || !args || binding.owner.kind != Kind::Void ||
        binding.value.kind != Kind::I32 || binding.parameters.size() != 2 ||
        binding.writes_receiver || binding.writes_last_argument || binding.constructor ||
        binding.delegate || binding.host_callback || binding.function ||
        binding.transfer != ir::CallTransfer::Normal) return false;
    const auto exact = [](ir::Fact value) {
        using ir::FactKind;
        return value.kind == FactKind::MaybeReference || value.kind == FactKind::NonNull ||
               value.kind == FactKind::Fresh ? value.object_type : 0u;
    };
    if (!exact(args[0]) || exact(args[0]) != exact(args[1])) return false;
    const auto def = table.method(binding.symbol).definition;
    const auto& scope = table.scope();
    if (def.image != scope.core_library()) return false;
    const auto& image = scope.image(def.image);
    const auto info = image.method(def.token);
    if (!info.rva || (info.flags & 0x2450) != 0x10 || (info.impl_flags & 0x1027)) return false;
    const auto body = image.body(def.token);
    if (body.has_eh || body.il.size > 128) return false;
    if (remaining) intrinsic_call::reserve_scans(def, unknown_offset, body.il.size, *remaining);
    const auto code = il::decode(body.il);
    using il::Code;
    constexpr Code steps[]{Code::Ldarg, Code::Callvirt, Code::Ldarg, Code::Callvirt,
                           Code::Call, Code::Brfalse, Code::LdcI4, Code::Ret};
    if (code.size() < std::size(steps)) return false;
    for (std::size_t i = 0; i < std::size(steps); ++i) {
        if (!code[i].prefixes.empty() || code[i].code != steps[i]) return false;
    }
    return code[0].operand == 0 && code[2].operand == 1 && code[6].operand == 1 &&
           code[1].operand == code[3].operand && (code[1].operand >> 24) == 6 &&
           (code[4].operand >> 24) == 6 &&
           has_projection(scope, {def.image, code[1].operand}, Service::ObjectGetType) &&
           has_projection(scope, {def.image, code[4].operand}, Service::TypeEquality);
}

bool table_backed(const types::TypeInstance& closed) {
    return closed.element != 0x01 && closed.element != 0x0f && closed.element != 0x10 &&
           (closed.definition.token != 0 || closed.element == 0x1d);
}

bool is_primitive_type(const types::TypeInstance& closed) {
    const auto element = closed.element;
    return !closed.open_definition && closed.arguments.empty() &&
           ((element >= 0x02 && element <= 0x0d) || element == 0x18 || element == 0x19);
}

}  // namespace

std::optional<TypeQuery> prove_type_query(types::InstantiationTable& table, types::MethodId caller,
                                          const ir::CheckedMethod& method, Id index) {
    const auto size = method.instructions.size();
    if (index >= size || size - index < 3 || !single_block(method, index, 3)) {
        return std::nullopt;
    }
    const auto* token = site_at(method, index);
    const auto* from = site_at(method, index + 1);
    const auto* get = site_at(method, index + 2);
    if (!token || token->op != ManagedOp::TypeToken || token->count != 0 ||
        !from || from->op != ManagedOp::Call || from->count != 1 ||
        !get || (get->op != ManagedOp::Call && get->op != ManagedOp::CallVirt) || get->count != 1) {
        return std::nullopt;
    }
    if (token->binding.service || from->binding.service || get->binding.service ||
        token->binding.constrained_type || from->binding.constrained_type || get->binding.constrained_type) {
        return std::nullopt;
    }
    const auto slot = token->destination;
    if (slot >= method.slot_count || slot < method.argument_count + method.local_count ||
        from->source != slot || from->destination != slot || get->source != slot || get->destination != slot) {
        return std::nullopt;
    }

    const auto& scope = table.scope();
    const auto source = table.method(caller).definition;
    const auto body = scope.image(source.image).body(source.token);
    const auto offset = token->il_offset;
    if (offset > body.il.size || body.il.size - offset < 15 ||
        from->il_offset != offset + 5 || get->il_offset != offset + 10) {
        return std::nullopt;
    }
    const auto* p = body.il.data + offset;
    if (p[0] != 0xd0 || p[5] != 0x28 || p[10] != (get->op == ManagedOp::Call ? 0x28 : 0x6f)) {
        return std::nullopt;
    }
    const auto id = table.bind_type_token(caller, operand(p));
    const auto factory = table.bind_method(caller, operand(p + 5));
    const auto getter = table.bind_method(caller, operand(p + 10));
    const auto getter_def = table.method(getter).definition;
    const bool is_value = has_projection(scope, getter_def, Service::TypeIsValue);
    const bool is_primitive = !is_value && has_projection(scope, getter_def, Service::TypeIsPrimitive);
    if (token->binding.symbol != id || from->binding.symbol != factory || get->binding.symbol != getter ||
        !has_projection(scope, table.method(factory).definition, Service::TypeFromHandle) ||
        (!is_value && !is_primitive)) {
        return std::nullopt;
    }
    const ValueType handle{Kind::Value, table.core_type("RuntimeTypeHandle")};
    const ValueType type{Kind::Ref, table.core_type("Type")};
    const ValueType boolean{Kind::I32, table.primitive(0x02)};
    ir::ManagedBinding expected_token;
    expected_token.symbol = id;
    expected_token.value = handle;
    ir::ManagedBinding expected_from;
    expected_from.symbol = factory;
    expected_from.value = type;
    expected_from.parameters.push_back(handle);
    ir::ManagedBinding expected_get;
    expected_get.symbol = getter;
    expected_get.owner = type;
    expected_get.value = boolean;
    if (get->op == ManagedOp::CallVirt) {
        expected_get.receiver_type = get->binding.receiver_type;
        if (expected_get.receiver_type && expected_get.receiver_type != type.type) {
            return std::nullopt;
        }
    }
    if (!(token->binding == expected_token) || !(token->result == handle) ||
        !(from->binding == expected_from) || !(from->result == type) ||
        !(get->binding == expected_get) || !(get->result == boolean)) {
        return std::nullopt;
    }

    // Authenticated win-x64 10.0.14 only. These two intrinsic methods consume
    // a non-null ldtoken result. Its handle has m_type of sealed RuntimeType.
    // For closed table-backed types (not TypeDesc), RuntimeType.IsValueTypeImpl
    // reads the value-type category and retains its receiver through KeepAlive.
    // The projected value never materializes either handle and cannot escape.
    // No static field is accessed. All participating types are BeforeFieldInit.
    const auto& closed = table.type(id);
    if (!table_backed(closed)) {
        return std::nullopt;
    }
    return TypeQuery{id, factory, getter, is_value ? table.is_value_type(id) : is_primitive_type(closed),
                     offset, offset + 5, offset + 10};
}

void project_type_queries(types::InstantiationTable& table, types::MethodId caller, ir::CheckedMethod& method,
                          std::vector<TypeQuery>* evidence) {
    // Finish all fallible analysis first. Each site has exactly one owner in
    // instruction order, as required by the reverse-checking slot encoder.
    std::vector<std::pair<Id, TypeQuery>> approved;
    Id site = 0;
    for (Id i = 0; i < method.instructions.size(); ++i) {
        const auto& ins = method.instructions[i];
        if (ins.op != Op::Managed) {
            continue;
        }
        if (ins.y != site || site >= method.sites.size()) {
            throw Failure{Error::InternalError, "Invalid managed site order", unknown_offset, ins.il_offset};
        }
        if (method.sites[site].op == ManagedOp::TypeToken) {
            if (auto query = prove_type_query(table, caller, method, i)) {
                approved.emplace_back(i, *query);
            }
        }
        ++site;
    }
    if (site != method.sites.size()) {
        throw Failure{Error::InternalError, "Unreferenced managed site"};
    }
    if (approved.empty()) {
        return;
    }
    if (evidence) {
        evidence->reserve(evidence->size() + approved.size());
    }
    for (const auto& item : approved) {
        const auto index = item.first;
        const auto& query = item.second;
        if (evidence) {
            evidence->push_back(query);
        }
        // Retain the original three metering and trace positions, not a
        // single fused operation. No child IL frame is claimed or entered.
        auto* first = method.instructions.data() + index;
        const auto dest = method.sites[first[2].y].destination;
        first[0] = {Op::Nop, 0, 0, 0, query.token_il};
        first[1] = {Op::Nop, 0, 0, 0, query.from_handle_il};
        first[2] = {Op::ConstI32, dest, query.result ? 1u : 0u, 0, query.is_value_il};
    }
    compact_sites(method);
}

ir::Fact maybe_array(types::InstantiationTable& table, ValueType value) {
    if (value.kind != Kind::Ref || !value.type) {
        return {};
    }
    const auto& vector = table.type(value.type);
    if (vector.element != 0x1d || vector.arguments.size() != 1) {
        return {};
    }
    const auto element = vector.arguments.front();
    if (const auto reduced = reduced_integral_element(table, element)) {
        return {ir::FactKind::MaybeReducedArray, reduced};
    }
    const auto& type = table.type(element);
    // A value-type vector cannot be covariant. Exclude primitive and enum
    // storage because signed/unsigned reduced-element compatibility permits
    // an actual array whose element identity differs from the declared one.
    if ((type.element && type.element != 0x0eu) || !type.definition.token) {
        return {};
    }
    if (table.is_value_type(element)) {
        if (table.base_type(element) == table.core_type("Enum")) {
            return {};
        }
    } else {
        // The planner validates all array allocations and field declarations
        // before using facts. Constraint validation rejects sealed parents.
        // Restrict this case to a non-generic concrete sealed object subclass.
        const auto& rows = table.scope().image(type.definition.image).tables();
        if ((rows.column(type.definition.token, 0) & 0x1a0) != 0x100 ||
            !type.arguments.empty() || table.base_type(element) != table.core_type("Object")) {
            return {};
        }
    }
    return {ir::FactKind::MaybeArray, 0, element};
}

bool bitwise_equatable(types::InstantiationTable& table, types::MethodId method) {
    const auto& target = table.method(method);
    if (target.arguments.size() != 1 || !target.parameters.empty() ||
        target.definition.image != table.scope().core_library() || target.definition.token != 0x06008110 ||
        target.result != table.primitive(2)) {
        throw Failure{Error::Unsupported, "Unverified bitwise comparison query"};
    }
    // CoreCLR jitinterface.cpp, getILIntrinsicImplementationForRuntimeHelpers:
    // the listed integral primitives are explicit positives, whereas the
    // fallback IsBitwiseEquatable rejects references before examining fields.
    const auto id = target.arguments[0];
    const auto& type = table.type(id);
    const auto code = type.element;
    if (((code >= 2 && code <= 0x0b) || code == 0x18 || code == 0x19) && table.primitive(code) == id) {
        return true;
    }
    if (code == 0x0c || code == 0x0d) {
        return false;
    }
    if (code == 0x1d || (type.definition.token && !table.is_value_type(id))) {
        return false;
    }
    throw Failure{Error::Unsupported, "Unreviewed bitwise comparison type"};
}

ir::Fact fold_call(types::InstantiationTable& table, const ir::ManagedBinding& binding,
                   const ir::Fact* args, Id count, types::LayoutTable* layouts,
                   types::MethodId caller, Id* remaining) {
    using ir::FactKind;
    if (!binding.symbol || binding.constrained_type || binding.writes_receiver ||
        binding.writes_last_argument || binding.constructor || binding.delegate ||
        binding.host_callback || binding.function || binding.transfer != ir::CallTransfer::Normal) {
        return {};
    }
    if (const auto assignment = fold_assignment(table, binding, args, count)) {
        return *assignment;
    }
    const auto service = static_cast<Service>(binding.service);
    if (service == Service::ExactArrayIdentity && args && count == 1 &&
        args->kind == FactKind::Array && args->element_type &&
        binding.value.kind == Kind::Ref && binding.value.type &&
        table.type(binding.value.type).element == 0x1du &&
        table.type(binding.value.type).arguments.size() == 1 &&
        table.type(binding.value.type).arguments.front() == args->element_type) {
        return *args;
    }
    if (service == Service::Managed && same_type_exit(table, binding, args, count, remaining)) {
        return {FactKind::I32, 1};
    }
    if (service == Service::BitwiseEquatable) {
        if (!caller || count || !binding.parameters.empty() || binding.owner.kind != Kind::Void ||
            binding.value.kind != Kind::I32 || binding.value.type != table.primitive(2) ||
            table.method(binding.symbol).arguments.size() != 1 ||
            (!readonly_bytes::query(table, caller, binding) &&
             classify_service_at(table.scope(), table.method(caller).definition,
                                 table.method(binding.symbol).definition) != service)) {
            return {};
        }
        return {FactKind::I32, bitwise_equatable(table, binding.symbol) ? 1u : 0u};
    }
    if (service == Service::ArrayElementCorType) {
        if (!caller || !layouts || !args || count != 1 || !binding.parameters.empty() ||
            !(binding.owner == ValueType{Kind::Ref, table.core_type("Array")}) ||
            binding.value.kind != Kind::I32 || !args[0].element_type ||
            (args[0].kind != FactKind::Array && args[0].kind != FactKind::NonNull &&
             args[0].kind != FactKind::MaybeArray) ||
            classify_service_at(table.scope(), table.method(caller).definition,
                                table.method(binding.symbol).definition) != service) {
            return {};
        }
        const auto elem = args[0].element_type;
        const auto& et = table.type(elem);
        if (et.open_definition) return {};
        std::uint8_t cor = 0;
        switch (et.element) {
        case 0x02u: case 0x03u: case 0x04u: case 0x05u:
        case 0x06u: case 0x07u: case 0x08u: case 0x09u:
        case 0x0au: case 0x0bu: case 0x0cu: case 0x0du:
        case 0x18u: case 0x19u: case 0x1du: case 0x0fu:
            cor = et.element;
            break;
        case 0x0eu:
        case 0x1cu:
            cor = 0x12u;
            break;
        case 0x00u:
            if (!et.definition.token) return {};
            if (table.is_value_type(elem)) {
                if (table.base_type(elem) == table.core_type("Enum")) {
                    const auto code = layouts->integer_element(elem);
                    if (code < 0x02u || (code > 0x0bu && code != 0x18u && code != 0x19u)) return {};
                    cor = code;
                } else {
                    cor = 0x11u;
                }
            } else {
                cor = 0x12u;
            }
            break;
        default:
            return {};
        }
        return {FactKind::I32, cor};
    }
    if (service == Service::Managed && args && count == 1 && args[0].kind == FactKind::I32 &&
        binding.owner.kind == Kind::Void && binding.parameters.size() == 1 &&
        binding.value == ValueType{Kind::I32, table.primitive(2)}) {
        const auto def = table.method(binding.symbol).definition;
        const auto& scope = table.scope();
        if (def.image == scope.core_library() && scope.is_framework(def.image)) {
            const auto& image = scope.image(def.image);
            const auto info = image.method(def.token);
            if (info.rva && (info.flags & 0x2410u) == 0x10u && !(info.impl_flags & 0x1027u)) {
                const auto body = image.body(def.token);
                if (!body.has_eh && !body.local_signature && body.il.size == 16u) {
                    if (remaining) intrinsic_call::reserve_scans(def, unknown_offset, body.il.size, *remaining);
                    const auto code = il::decode(body.il);
                    using il::Code;
                    bool ok = code.size() == 10 &&
                              code[0].code == Code::LdcI4 && code[0].operand == 1u &&
                              code[1].code == Code::Ldarg && code[1].operand == 0u &&
                              code[2].code == Code::LdcI4 && code[2].operand == 31u &&
                              code[3].code == Code::And && code[4].code == Code::Shl &&
                              code[5].code == Code::LdcI4 && code[5].operand == 0x03003ffcu &&
                              code[6].code == Code::And &&
                              code[7].code == Code::LdcI4 && code[7].operand == 0u &&
                              code[8].code == Code::CgtUn && code[9].code == Code::Ret;
                    for (std::size_t i = 0; ok && i < code.size(); ++i) {
                        ok = code[i].prefixes.empty();
                    }
                    if (ok) {
                        return {FactKind::I32, ((1u << (args[0].bits & 31u)) & 0x03003ffcu) != 0 ? 1u : 0u};
                    }
                }
            }
        }
    }
    if (service == Service::Managed && args && count == 2 &&
        binding.owner == ValueType{Kind::Ref, table.core_type("Array")} &&
        binding.parameters.size() == 1 &&
        binding.parameters[0] == ValueType{Kind::Ref, table.primitive(0x1c)} &&
        binding.value == ValueType{Kind::I32, table.primitive(2)} &&
        args[0].element_type &&
        (args[0].kind == FactKind::Array || args[0].kind == FactKind::NonNull ||
         args[0].kind == FactKind::MaybeArray) &&
        args[1].object_type &&
        (args[1].kind == FactKind::NonNull || args[1].kind == FactKind::Fresh ||
         args[1].kind == FactKind::MaybeReference)) {
        const auto elem = args[0].element_type;
        const auto obj = args[1].object_type;
        if (!table.type(elem).open_definition && !table.type(obj).open_definition &&
            table_backed(table.type(elem)) && table_backed(table.type(obj))) {
            const auto def = table.method(binding.symbol).definition;
            const auto& scope = table.scope();
            if (def.image == scope.core_library() && scope.is_framework(def.image)) {
                const auto& image = scope.image(def.image);
                const auto info = image.method(def.token);
                if (info.rva && !(info.flags & 0x2410u) && !(info.impl_flags & 0x1027u)) {
                    const auto body = image.body(def.token);
                    if (!body.has_eh && !body.local_signature && body.il.size == 20u) {
                        if (remaining) intrinsic_call::reserve_scans(def, unknown_offset, body.il.size, *remaining);
                        const auto code = il::decode(body.il);
                        using il::Code;
                        const auto mt_tok = scope.find_type(def.image, "System.Runtime.CompilerServices",
                                                            "MethodTable").token;
                        bool ok = code.size() == 7 &&
                                  code[0].code == Code::Ldarg && code[0].operand == 0u &&
                                  code[1].code == Code::Call && (code[1].operand >> 24) == 6u &&
                                  code[2].code == Code::Ldfld && (code[2].operand >> 24) == 4u &&
                                  code[3].code == Code::Ldarg && code[3].operand == 1u &&
                                  code[4].code == Code::Call && code[4].operand == code[1].operand &&
                                  code[5].code == Code::Ceq && code[6].code == Code::Ret;
                        for (std::size_t i = 0; ok && i < code.size(); ++i) {
                            ok = code[i].prefixes.empty();
                        }
                        if (ok &&
                            matches_array_projection(scope, {def.image, code[1].operand}, Service::ArrayTypeView)) {
                            const auto& tables = image.tables();
                            const auto f_row = code[2].operand & 0x00ffffffu;
                            const auto t_row = mt_tok & 0x00ffffffu;
                            const auto f_start = tables.column(mt_tok, 4);
                            const auto f_end = t_row < tables.rows(2) ? tables.column(mt_tok + 1u, 4)
                                                                      : tables.rows(4) + 1u;
                            if (f_row >= f_start && f_row < f_end &&
                                tables.string(tables.column(code[2].operand, 1)) == "ElementType") {
                                return {FactKind::I32, elem == obj ? 1u : 0u};
                            }
                        }
                    }
                }
            }
        }
    }
    if (service == Service::Managed && layouts && args && count == 1 &&
        binding.parameters.empty() && binding.value.kind == Kind::I32 &&
        binding.owner == ValueType{Kind::Ref, table.core_type("Enum")} &&
        args[0].object_type &&
        (args[0].kind == FactKind::NonNull || args[0].kind == FactKind::Fresh ||
         args[0].kind == FactKind::MaybeReference)) {
        const auto obj = args[0].object_type;
        if (!table.type(obj).open_definition && !table.type(obj).element &&
            table.is_value_type(obj) && table.base_type(obj) == table.core_type("Enum")) {
            const auto def = table.method(binding.symbol).definition;
            const auto& scope = table.scope();
            if (def.image == scope.core_library() && scope.is_framework(def.image)) {
                const auto& image = scope.image(def.image);
                const auto info = image.method(def.token);
                if (info.rva && !(info.flags & 0x2410u) && !(info.impl_flags & 0x1027u)) {
                    const auto body = image.body(def.token);
                    if (!body.has_eh && !body.local_signature && body.il.size == 18u) {
                        if (remaining) intrinsic_call::reserve_scans(def, unknown_offset, body.il.size, *remaining);
                        const auto code = il::decode(body.il);
                        using il::Code;
                        const auto gc_tok = scope.find_type(def.image, "System", "GC").token;
                        bool ok = code.size() == 6 &&
                                  code[0].code == Code::Ldarg && code[0].operand == 0u &&
                                  code[1].code == Code::Call && (code[1].operand >> 24) == 6u &&
                                  code[2].code == Code::Call && (code[2].operand >> 24) == 6u &&
                                  code[3].code == Code::Ldarg && code[3].operand == 0u &&
                                  code[4].code == Code::Call && (code[4].operand >> 24) == 6u &&
                                  code[5].code == Code::Ret;
                        for (std::size_t i = 0; ok && i < code.size(); ++i) {
                            ok = code[i].prefixes.empty();
                        }
                        if (ok &&
                            matches_array_projection(scope, {def.image, code[1].operand}, Service::ArrayTypeView) &&
                            metadata_member(scope, {def.image, code[2].operand}) == MetadataMember::Primitive &&
                            image.method(code[4].operand).owner == gc_tok &&
                            image.method(code[4].operand).name == "KeepAlive") {
                            const auto elem_code = layouts->integer_element(obj);
                            if (elem_code >= 0x04u && elem_code <= 0x0bu) {
                                return {FactKind::I32, elem_code};
                            }
                        }
                    }
                }
            }
        }
    }
    if (service == Service::AtomicReferenceView && args && count == 1 &&
        args[0].kind == FactKind::NonNull && binding.owner.kind == Kind::Void &&
        binding.parameters.size() == 1 && binding.parameters.front().kind == Kind::ByRef &&
        binding.value.kind == Kind::ByRef &&
        has_projection(table.scope(), table.method(binding.symbol).definition, Service::ReinterpretByRef)) {
        return {FactKind::NonNull};
    }
    if (service == Service::IsNullLocation && caller && args && count == 1 &&
        binding.parameters.size() == 1 && binding.parameters.front().kind == Kind::ByRef) {
        const auto def = table.method(caller).definition;
        if (remaining) {
            const auto bytes = table.scope().image(def.image).body(def.token).il.size;
            // Account for rescanning the original call declaration.
            intrinsic_call::reserve_scans(def, unknown_offset, bytes, *remaining);
        }
        if (classify_service_at(table.scope(), def, table.method(binding.symbol).definition) != service) return {};
        // A managed argument can be the unbound ref field of a zero-initialized value.
        if (args[0].kind == FactKind::NonNull) return {FactKind::I32, 0};
        return {};
    }
    if (service == Service::MonitorEnter || service == Service::MonitorExit) {
        if (!caller || count != 1 || !args || args->kind == FactKind::Null ||
            binding.owner.kind != Kind::Void || binding.parameters.size() != 1 ||
            binding.parameters.front().kind != Kind::Ref || binding.value.kind != Kind::I32 ||
            classify_service_at(table.scope(), table.method(caller).definition,
                                table.method(binding.symbol).definition) != service) {
            return {};
        }
        // The single-threaded handler must raise every failure. The call
        // remains in place, so ownership changes and exceptional exits run.
        return {FactKind::I32, service == Service::MonitorEnter ? 1u : 0u};
    }
    if (service == Service::ContainsReferences || service == Service::VectorAcceleration ||
        service == Service::X86IsSupported) {
        if (count || !binding.parameters.empty() || binding.owner.kind != Kind::Void ||
            binding.value.kind != Kind::I32) {
            return {};
        }
        const auto& method = table.method(binding.symbol);
        if (method.definition.image != table.scope().core_library() ||
            classify_service(table.scope(), method.definition) != service) {
            return {};
        }
        if (service == Service::X86IsSupported && method.arguments.empty() &&
            binding.value.type == table.primitive(2)) {
            return {FactKind::I32, x86_intrinsics_supported ? 1u : 0u};
        }
        if (service == Service::VectorAcceleration && method.arguments.empty()) {
            return {FactKind::I32, vector_accelerated ? 1u : 0u};
        }
        if (service == Service::ContainsReferences && layouts && method.arguments.size() == 1) {
            const auto elem = method.arguments.front();
            const auto layout = query_layout(table, *layouts, elem);
            const bool guarded = caller != 0 &&
                contains_function_guarded_caller(table.scope(), table.method(caller).definition);
            const bool has_slots = layout.contains_references ||
                (guarded && layouts->storage(elem).contains_functions());
            return {FactKind::I32, has_slots ? 1u : 0u};
        }
        return {};
    }
    // Only the exact identity supplied by a vector allocation survives a
    // covariant upcast. No inference from an object or array signature.
    // The original GetType call (including its null fault) and comparison
    // retain their checked execution sites.
    if (service == Service::Managed && args && count == 1 && args->element_type &&
        (args->kind == FactKind::Array || args->kind == FactKind::NonNull) &&
        binding.owner.kind == Kind::Ref && binding.parameters.empty() &&
        binding.value == ValueType{Kind::Ref, table.core_type("Type")} &&
        has_projection(table.scope(), table.method(binding.symbol).definition, Service::ObjectGetType)) {
        return {FactKind::Type, table.szarray(args->element_type)};
    }
    // A verified box is also an exact allocation. No identity is
    // inferred for maybe-null boxes, merged classes, or declared types.
    if (service == Service::Managed && count == 1 && args && args->kind == FactKind::NonNull &&
        args->object_type && !args->element_type && binding.parameters.empty() &&
        binding.owner == ValueType{Kind::Ref, table.primitive(0x1c)} &&
        binding.value == ValueType{Kind::Ref, table.core_type("Type")} &&
        has_projection(table.scope(), table.method(binding.symbol).definition, Service::ObjectGetType) &&
        table.is_value_type(args->object_type) && !table.type(args->object_type).open_definition) {
        return {FactKind::Type, args->object_type};
    }
    if (service == Service::Managed && args && count == 2 && args[0].bits &&
        args[0].kind == FactKind::Type && args[1].kind == FactKind::Type &&
        args[0].bits == args[1].bits &&
        (table.type(args[0].bits).element == 0x1d || table.is_value_type(args[0].bits)) &&
        binding.owner.kind == Kind::Void && binding.parameters.size() == 2 &&
        binding.parameters[0] == ValueType{Kind::Ref, table.core_type("Type")} &&
        binding.parameters[1] == binding.parameters[0] &&
        binding.value == ValueType{Kind::I32, table.primitive(2)} &&
        has_projection(table.scope(), table.method(binding.symbol).definition, Service::TypeInequality)) {
        return {FactKind::I32, 0};
    }
    // Two closed table-backed RuntimeType singletons have canonical TypeIds.
    // The original Type::op_Equality call site remains in checked IR.
    if (service == Service::Managed && args && count == 2 && args[0].bits && args[1].bits &&
        args[0].kind == FactKind::Type && args[1].kind == FactKind::Type &&
        !table.type(args[0].bits).open_definition && !table.type(args[1].bits).open_definition &&
        table_backed(table.type(args[0].bits)) && table_backed(table.type(args[1].bits)) &&
        binding.owner.kind == Kind::Void && binding.parameters.size() == 2 &&
        binding.parameters[0] == ValueType{Kind::Ref, table.core_type("Type")} &&
        binding.parameters[1] == binding.parameters[0] &&
        binding.value == ValueType{Kind::I32, table.primitive(2)} &&
        has_projection(table.scope(), table.method(binding.symbol).definition, Service::TypeEquality)) {
        return {FactKind::I32, args[0].bits == args[1].bits ? 1u : 0u};
    }
    if (service == Service::Managed && count == 1 && args && binding.parameters.empty() &&
        binding.owner == ValueType{Kind::Ref, table.primitive(0x1c)} &&
        binding.value == ValueType{Kind::Ref, table.core_type("Type")} &&
        has_projection(table.scope(), table.method(binding.symbol).definition, Service::ObjectGetType)) {
        // Normal return of the verified GetType body. This describes the
        // result object's class, not the type represented by that object.
        return {FactKind::NonNull, 0, 0, table.core_type("RuntimeType")};
    }
    if (service == Service::Managed && binding.value.kind == Kind::I32) {
        const auto dimension = fold_array_dimension(table, binding, args, count);
        if (dimension.kind != FactKind::Unknown) {
            return dimension;
        }
    }
    if (service == Service::Managed && count == 1 && args && args->kind == FactKind::Array) {
        const auto length = fold_array_length(table, binding, *args);
        if (length.kind != FactKind::Unknown) return length;
    }
    if (service == Service::ArrayLength || service == Service::ArrayComponentSize) {
        if (!args || count != 1 || !binding.parameters.empty() || binding.value.kind != Kind::I32 ||
            !(binding.owner == ValueType{Kind::Ref, table.core_type("Array")}) ||
            !matches_array_projection(table.scope(), table.field(binding.symbol).definition, service)) {
            return {};
        }
        if (service == Service::ArrayLength) {
            return args->kind == FactKind::Array ? ir::Fact{FactKind::I32, args->bits} : ir::Fact{};
        }
        if (!layouts || !args->element_type ||
            (args->kind != FactKind::Array && args->kind != FactKind::NonNull)) {
            return {};
        }
        const auto size = query_layout(table, *layouts, args->element_type).size_bytes;
        return size && size <= UINT16_MAX ? ir::Fact{FactKind::I32, size} : ir::Fact{};
    }
    // CopyImpl's pair of GetType calls projects directly to rooted array
    // references. Never use the declared System.Array type as an identity.
    if (service == Service::ArrayTypeView && binding.owner.kind != Kind::Void) {
        if (!args || count != 1 || !binding.parameters.empty() ||
            !(binding.owner == ValueType{Kind::Ref, table.core_type("Array")}) ||
            !(binding.value == binding.owner) ||
            !has_projection(table.scope(), table.method(binding.symbol).definition, Service::ObjectGetType)) {
            return {};
        }
        if (args->kind == FactKind::MaybeReducedArray && args->bits) {
            return *args;
        }
        if (!args->element_type ||
            (args->kind != FactKind::Array && args->kind != FactKind::NonNull &&
             args->kind != FactKind::MaybeArray)) {
            return {};
        }
        return args->kind == FactKind::MaybeArray ? ir::Fact{FactKind::NonNull, 0, args->element_type} : *args;
    }
    if (service == Service::ArrayTypeView || service == Service::ArrayRawView ||
        service == Service::ArraySameType || service == Service::ArrayDifferentType ||
        service == Service::ArrayIsVector ||
        service == Service::ArrayContainsReferences || service == Service::ArrayMultiDimensionalRank) {
        const bool different = service == Service::ArrayDifferentType;
        const bool comparison = service == Service::ArraySameType || different;
        if (!args || count != (comparison ? 2u : 1u) || binding.parameters.size() != count ||
            binding.owner.kind != Kind::Void) {
            return {};
        }
        const auto def = table.method(binding.symbol).definition;
        if (!matches_array_projection(table.scope(), def, service) &&
            !(comparison && has_projection(table.scope(), def,
                                            different ? Service::TypeInequality : Service::TypeEquality))) {
            return {};
        }
        // Do not infer exact element identity from a static signature, even
        // after an upcast. Only the allocation facts survive covariance.
        const auto array = ValueType{Kind::Ref, table.core_type("Array")};
        const bool view = service == Service::ArrayTypeView || service == Service::ArrayRawView;
        if (!comparison && args[0].kind == FactKind::MaybeReducedArray && args[0].bits &&
            binding.parameters[0] == array) {
            if (view && binding.value == array) {
                return args[0];
            }
            if (binding.value.kind == Kind::I32) {
                if (service == Service::ArrayContainsReferences) {
                    return {FactKind::I32, 0};
                }
                if (service == Service::ArrayIsVector) {
                    return {FactKind::I32, 1};
                }
            }
            return {};
        }
        for (Id i = 0; i < count; ++i) {
            if (!(binding.parameters[i] == array) || !args[i].element_type ||
                (args[i].kind != FactKind::Array && args[i].kind != FactKind::NonNull &&
                 !(view && args[i].kind == FactKind::MaybeArray))) {
                return {};
            }
        }
        if (view) {
            if (!(binding.value == array)) {
                return {};
            }
            // A failed null check cannot reach this normal result. The
            // original service is retained at its original fault offset.
            return args->kind == FactKind::MaybeArray ? ir::Fact{FactKind::NonNull, 0, args->element_type} : *args;
        }
        if (binding.value.kind != Kind::I32) {
            return {};
        }
        if (comparison) {
            const bool same = args[0].element_type == args[1].element_type;
            return {FactKind::I32, same != different ? 1u : 0u};
        }
        if (service == Service::ArrayContainsReferences) {
            if (!layouts) {
                return {};
            }
            const auto layout = query_layout(table, *layouts, args->element_type);
            const bool has_slots = layout.contains_references ||
                                   layouts->storage(args->element_type).contains_functions();
            return {FactKind::I32, has_slots ? 1u : 0u};
        }
        return {FactKind::I32, service == Service::ArrayIsVector ? 1u : 0u};
    }
    if (service != Service::Managed || count != 1 || !args || !args->bits ||
        (args->kind != FactKind::TypeToken && args->kind != FactKind::Type)) {
        return {};
    }
    const auto& method = table.method(binding.symbol);
    if (method.definition.image != table.scope().core_library() ||
        !table_backed(table.type(args->bits))) {
        return {};
    }
    const ValueType type{Kind::Ref, table.core_type("Type")};
    if (args->kind == FactKind::TypeToken && binding.owner.kind == Kind::Void &&
        binding.parameters.size() == 1 && binding.value == type &&
        binding.parameters.front() == ValueType{Kind::Value, table.core_type("RuntimeTypeHandle")} &&
        has_projection(table.scope(), method.definition, Service::TypeFromHandle)) {
        return {FactKind::Type, args->bits};
    }
    if (args->kind == FactKind::Type && binding.owner == type && binding.parameters.empty() &&
        binding.value == ValueType{Kind::I32, table.primitive(0x02)}) {
        if (has_projection(table.scope(), method.definition, Service::TypeIsValue)) {
            return {FactKind::I32, table.is_value_type(args->bits) ? 1u : 0u};
        }
        if (has_projection(table.scope(), method.definition, Service::TypeIsPrimitive)) {
            return {FactKind::I32, is_primitive_type(table.type(args->bits)) ? 1u : 0u};
        }
    }
    return {};
}

bool contains_function_guarded_caller(const types::BindingScope& scope, types::Definition caller) {
    if (!caller.token || scope.core_library() != caller.image || !scope.is_framework(caller.image)) {
        return false;
    }
    const auto info = scope.image(caller.image).method(caller.token);
    if (!info.rva || (info.impl_flags & 0x1007u)) {
        return false;
    }
    const auto match_sig = [&](std::initializer_list<std::uint8_t> expected) {
        return info.signature.size == expected.size() &&
               std::equal(expected.begin(), expected.end(), info.signature.data);
    };
    if (info.name == "Memmove" && (info.flags & 0x10u) &&
        info.owner == scope.find_type(caller.image, "System", "Buffer").token &&
        match_sig({0x10, 0x01, 0x03, 0x01, 0x10, 0x1e, 0x00, 0x10, 0x1e, 0x00, 0x19})) {
        return true;
    }
    if (info.name == "Clear" && !(info.flags & 0x10u) &&
        info.owner == scope.find_type(caller.image, "System", "Span`1").token &&
        match_sig({0x20, 0x00, 0x01})) {
        return true;
    }
    return false;
}

LayoutQuery query_layout(types::InstantiationTable& table, types::LayoutTable& layouts, types::TypeId type) {
    if (!layouts.belongs_to(table)) {
        throw Failure{Error::BadArgument, "Layout query crossed a type scope"};
    }
    const auto& layout = layouts.storage(type);
    return {layout.size_bytes(), !layout.reference_offsets().empty()};
}

}  // namespace novaclr::bcl::net10
