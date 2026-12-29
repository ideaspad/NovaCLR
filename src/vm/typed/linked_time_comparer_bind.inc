// Included by linked_scalar.cpp. Resolve closed generic comparer declarations
// before admitting an override as a root of a typed managed graph.
bool order_interface(const Module& module, const TimeComparerRequest& request) {
    return request.name == "Compare" && request.parent >> 24 == 1 &&
           runtime_type(module, request.parent & 0xffffffu, "IComparer`1", TimeComparerRequest::ns);
}

bool TimeComparerRequest::read(const Module& module, uint32_t member) {
    const auto& t = module.tables;
    const auto row = member & 0xffffffu;
    if (member >> 24 != 10 || !row || row > t.count(10)) return false;
    const auto owner_ref = t.get(10, row, 0);
    if ((owner_ref & 7) != 4 || !(owner_ref >> 3) || owner_ref >> 3 > t.count(27)) return false;
    name = t.string(t.get(10, row, 1));
    if (!getter() && !factory() && !hash() && name != "Compare" && name != "Equals") return false;
    Shape owner_type(module, t.blob(t.get(27, owner_ref >> 3, 0)));
    if (!owner_type.take({0x15, 0x12}) || !owner_type.type_ref(parent) || !owner_type.take({1})) return false;
    const auto rid = parent & 0xffffffu;
    const bool eq = assembly_type_ref(module, rid, "EqualityComparer`1", ns, assembly);
    if (!eq && !assembly_type_ref(module, rid, "Comparer`1", ns, assembly) && !order_interface(module, *this)) return false;
    if (owner_type.take({0x15, 0x11})) {
        if (eq || !owner_type.runtime("Nullable`1", "System", &argument) || !owner_type.take({1})) return false;
        for (uint8_t tag = 4; tag <= 11; ++tag)
            if (owner_type.end({tag})) receiver = nullable_order_type(tag);
        if (!nullable_tag()) return false;
    } else if (owner_type.take({0x11})) {
        if ((!owner_type.type_ref(argument) && !owner_type.type_def(argument)) || !owner_type.end()) return false;
        const auto value = argument & 0xffffffu;
        if (argument >> 24 == 2) {
            const auto type = module.classes.find(argument);
            enum_tag = enum_storage_tag(module, argument);
            if (type == module.classes.end() || type->second.generic ||
                (!enum_tag && !type->second.value_type)) return false;
            receiver = local_comparer_type(argument, eq);
        } else if (runtime_type(module, value, "DateTime")) receiver = time_comparer_type(Kind::DateTime, eq);
        else if (runtime_type(module, value, "TimeSpan")) receiver = time_comparer_type(Kind::TimeSpan, eq);
        else if (runtime_type(module, value, "DateOnly")) receiver = time_comparer_type(Kind::DateOnly, eq);
        else if (runtime_type(module, value, "TimeOnly")) receiver = time_comparer_type(Kind::TimeOnly, eq);
        else return false;
    } else {
        if (eq) return false;
        for (uint8_t tag = 4; tag <= 11; ++tag)
            if (owner_type.end({tag})) receiver = integer_order_type(tag);
        if (!ordering_tag()) return false;
    }
    if (order_interface(module, *this) && !scalar()) return false;
    Shape sig(module, t.blob(t.get(10, row, 2)));
    if (factory()) {
        uint32_t result = 0;
        return ordering_tag() == 8 && sig.take({0, 1, 0x15, 0x12}) && sig.type_ref(result) &&
               result == parent && sig.take({1, 0x13, 0, 0x15, 0x12}) &&
               sig.runtime("Comparison`1", "System", &argument) && sig.end({1, 0x13, 0});
    }
    if (getter()) {
        uint32_t result = 0;
        return sig.take({0, 0, 0x15, 0x12}) && sig.type_ref(result) &&
               result == parent && sig.end({1, 0x13, 0});
    }
    if (hash()) return eq && sig.end({0x20, 1, 8, 0x13, 0});
    return eq ? name == "Equals" && sig.end({0x20, 2, 2, 0x13, 0, 0x13, 0})
              : name == "Compare" && sig.end({0x20, 2, 8, 0x13, 0, 0x13, 0});
}

namespace comparer_bind {

constexpr uint32_t mask = 0xffffffu;
const Method& unique(const Module& module, uint32_t type, std::string_view name,
                     const std::function<bool(Shape)>& accepts, uint16_t flags, uint16_t impl = 0) {
    const auto& t = module.tables;
    const auto row = type & mask;
    const auto end = row == t.count(2) ? t.count(6) + 1 : t.get(2, row + 1, 5);
    const Method* match = nullptr;
    for (auto i = t.get(2, row, 5); i < end; ++i) {
        const auto& method = definition(module.image, 0x06000000u | i);
        if (method.name != name || !accepts(Shape(module, t.blob(t.get(6, i, 4))))) continue;
        if (match || method.flags != flags || method.impl_flags != impl ||
            module.owners.at(method.token) != type || bool(method.il_size) == bool(flags & 0x400))
            unsupported("invalid comparer slot");
        match = &method;
    }
    if (!match) unsupported("missing comparer slot");
    return *match;
}

bool instance(const Module& core, uint32_t spec, uint32_t owner, uint32_t value = 0, uint8_t primitive = 0) {
    const auto& t = core.tables;
    if ((spec & 3) != 2 || !(spec >> 2) || spec >> 2 > t.count(27)) return false;
    Shape shape(core, t.blob(t.get(27, spec >> 2, 0)));
    uint32_t actual = 0;
    if (!shape.take({0x15, 0x12}) || !shape.type_def(actual) || owner != actual) return false;
    if (primitive) return value && shape.end({1, primitive});
    return value ? shape.take({1, 0x11}) && shape.type_def(actual) && actual == value && shape.end()
                 : shape.end({1, 0x13, 0});
}

uint32_t arity(const Module& core, uint32_t owner, uint32_t constraint, uint16_t flags = 0) {
    const auto& t = core.tables;
    uint32_t parameter = 0;
    for (uint32_t i = 1; i <= t.count(42); ++i) {
        if (t.get(42, i, 2) != (owner & mask) * 2) continue;
        if (parameter || t.get(42, i, 0) || t.get(42, i, 1) != flags)
            unsupported("invalid comparer type parameter");
        parameter = i;
    }
    bool found = false;
    for (uint32_t i = 1; i <= t.count(44); ++i) {
        if (t.get(44, i, 0) != parameter) continue;
        if (found || !constraint || !instance(core, t.get(44, i, 1), constraint))
            unsupported("invalid comparer constraint");
        found = true;
    }
    if (!parameter || found != bool(constraint)) unsupported("missing comparer type parameter or constraint");
    return 0x2a000000u | parameter;
}

uint32_t named(const Module& core, std::string_view full_name, uint32_t flags) {
    const auto& t = core.tables;
    const auto separator = full_name.rfind('.');
    uint32_t found = 0;
    for (uint32_t i = 1; i <= t.count(2); ++i) {
        if (t.string(t.get(2, i, 1)) != full_name.substr(separator + 1) ||
            t.string(t.get(2, i, 2)) != full_name.substr(0, separator)) continue;
        if (found || t.get(2, i, 0) != flags) unsupported("ambiguous or invalid comparer type");
        found = i;
    }
    if (!found) unsupported("missing comparer type");
    return 0x02000000u | found;
}

// Resolve the exact closed interface as represented by the application's
// TypeSpec. The forwarded declaration must belong to the same CoreLib as the
// selected comparer. A second InterfaceImpl for the same slot is ambiguous.
void local_interface(const LinkedModules& modules, const Module& core, uint32_t value_type,
                     const TimeComparerRequest& request, TimeComparerTarget& target) {
    const auto& source = *target.argument_module;
    const auto& t = source.tables;
    const auto owner = target.element & mask;
    const auto base = t.get(2, owner, 3);
    uint32_t definition_token = 0;
    if (local_comparer_owner(request.receiver) != target.element || &source.image == &core.image ||
        (t.get(2, owner, 0) & 0x1a0) != 0x100 || (base & 3) != 1 ||
        modules.runtime_definition(source, 0x01000000u | (base >> 2), definition_token) != &core ||
        definition_token != value_type || !ValueLayout::load(source.image, target.element).pool_storage())
        unsupported("invalid local comparer argument");
    for (uint32_t i = 1; i <= t.count(9); ++i) {
        if (t.get(9, i, 0) != owner) continue;
        const auto coded = t.get(9, i, 1);
        if ((coded & 3) != 2) continue;
        Shape shape(source, t.blob(t.get(27, coded >> 2, 0)));
        uint32_t interface_ref = 0, argument = 0;
        if (!shape.take({0x15, 0x12}) ||
            !shape.runtime(request.equality() ? "IEquatable`1" : "IComparable`1", "System", &interface_ref) ||
            !shape.take({1, 0x11}) || !shape.type_def(argument) || argument != target.element ||
            !shape.end()) continue;
        if (target.interface_spec ||
            modules.runtime_definition(source, interface_ref, definition_token) != &core ||
            definition_token != target.constraint) unsupported("invalid comparer interface forwarding");
        target.interface_spec = 0x1b000000u | (coded >> 2);
    }
    if (!target.interface_spec) unsupported("missing closed comparer interface");
}

// A MethodImpl can identify a private implementation whose name differs
// from the declaration. Resolve it before considering an implicit match.
const Method& local_slot(const TimeComparerTarget& target, std::string_view name, uint8_t tag, bool hash) {
    const auto& source = *target.argument_module;
    const auto& t = source.tables;
    const auto accepts = [&](Shape sig) {
        if (hash) return sig.end({0x20, 0, 8});
        uint32_t value = 0;
        return sig.take({0x20, 1, tag, 0x11}) && sig.type_def(value) && value == target.element && sig.end();
    };
    const Method* implementation = nullptr;
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        if (t.get(25, i, 0) != (target.element & mask)) continue;
        const auto declaration = t.get(25, i, 2);
        if (!(declaration & 1)) continue;
        const auto member = declaration >> 1;
        const auto parent = t.get(10, member, 0);
        if (hash) {
            if (t.string(t.get(10, member, 1)) == name) unsupported("explicit Object hash override");
            continue;
        }
        if (parent != (((target.interface_spec & mask) << 3) | 4u)) continue;
        const auto body = t.get(25, i, 1);
        if (implementation || (body & 1) || t.string(t.get(10, member, 1)) != name ||
            !Shape(source, t.blob(t.get(10, member, 2))).end({0x20, 1, tag, 0x13, 0}))
            unsupported("invalid explicit comparer declaration");
        const auto& method = definition(source.image, 0x06000000u | (body >> 1));
        if (source.owners.at(method.token) != target.element || method.flags != 0x1e1 ||
            method.impl_flags || !method.il_size || !accepts(Shape(source, t.blob(t.get(6, body >> 1, 4)))))
            unsupported("invalid explicit comparer implementation");
        implementation = &method;
    }
    if (implementation) return *implementation;
    return unique(source, target.element, name, accepts, hash ? 0xc6 : 0x1e6);
}

bool slot_method(const LinkedFunction& body, const Instruction& ins, const Method& method) {
    const auto& core = *body.module;
    const auto& t = core.tables;
    const auto row = ins.operand & mask;
    const auto var = ins.constraint & mask;
    if (ins.op != 0x6f || ins.constraint >> 24 != 27 || !var || var > t.count(27) ||
        !Shape(core, t.blob(t.get(27, var, 0))).end({0x13, 0})) return false;
    if (body.function.method->name == "GetHashCode") {
        if (ins.operand >> 24 != 6 || method.name != "GetHashCode" || method.parameter_count) return false;
        const auto& declaration = definition(core.image, ins.operand);
        return declaration.type == "System.Object" && declaration.name == method.name &&
               declaration.flags == 0x1c6 && !declaration.impl_flags && declaration.il_size &&
               signature(core.image, declaration) == Bytes{0x20, 0, 8};
    }
    const bool equality = body.receiver.token & 1;
    const auto name = equality ? "Equals" : "CompareTo";
    const bool explicit_body = body.local_comparer() && method.flags == 0x1e1;
    if (ins.operand >> 24 != 10 || !row || row > t.count(10) ||
        (!explicit_body && (method.name != name || method.flags != 0x1e6)) ||
        method.parameter_count != 1 || t.string(t.get(10, row, 1)) != name) return false;
    const auto parent = t.get(10, row, 0);
    const auto face = body.scope.types.find(ins.constraint);
    if (face == body.scope.types.end() || face->second.kind != Kind::Object || (parent & 7) != 4 ||
        !instance(core, ((parent >> 3) << 2) | 2, face->second.token)) return false;
    const auto tag = static_cast<uint8_t>(equality ? 2 : 8);
    return Shape(core, t.blob(t.get(10, row, 2))).end({0x20, 1, tag, 0x13, 0});
}

bool slot(const LinkedFunction& body, const Instruction& ins, const LinkedFunction& target) {
    return target.time_kind() == time_comparer_element(body.receiver) &&
           slot_method(body, ins, *target.function.method);
}

bool valid(const LinkedFunction& body) {
    const auto& m = *body.function.method;
    const auto local = local_comparer_owner(body.receiver);
    const Type element = local ? Type{Kind::Struct, local} : Type{time_comparer_element(body.receiver)};
    const bool equality = body.receiver.token & 1;
    const bool hash = m.name == "GetHashCode";
    const auto count = hash ? 1u : 2u;
    const auto tag = static_cast<uint8_t>(equality && !hash ? 2 : 8);
    const auto& sig = body.slots.signature;
    TimeComparerRequest request;
    request.receiver = body.receiver;
    const auto& generic = body.arguments;
    if (generic.declaring != Bytes{0x11} || !generic.method.empty() ||
        generic.enum_types.size() != 1 || !generic.enum_types.front().image) return false;
    if (local) {
        if (generic.enum_types.front().image == &body.module->image || generic.enum_token(0) != local)
            return false;
    } else {
        const auto* layout = linked_time::layout(request.element_name());
        if (!layout || generic.enum_types.front().image != &body.module->image ||
            !linked_time::storage(*body.module, generic.enum_token(0), *layout)) return false;
    }
    return element.kind != Kind::Void && !body.borrow && linked_core_module(*body.module) &&
           m.flags == 0xc6 && m.impl_flags == 0x100 && !m.local_count && !m.has_sections && m.il_size &&
           m.type == request.implementation() && (equality ? hash || m.name == "Equals" : m.name == "Compare") &&
           m.parameter_count == count && body.function.locals.empty() && sig.instance &&
           sig.result == Type{Kind::I32} && sig.parameters == std::vector<Type>(count, element) &&
           body.slots.result == tag && body.slots.parameters == Bytes(count, 0x11) &&
           !body.slots.readonly_parameters && !body.slots.out_parameters &&
           indirect::equal(sig, body.function.signature);
}

bool local_call(const LinkedFunction& body, const Instruction& ins, const LinkedEdge& edge) {
    if (!body.local_comparer() || !body.module || !body.function.method ||
        body.function.origin != &body.module->image || body.scope.image != body.function.origin ||
        !valid(body) || edge.kind != LinkedKind::ConstrainedValue || edge.target || edge.service ||
        edge.field != LinkedField::None || edge.data.size() != 1 || edge.exception ||
        !edge.text.empty() || edge.element) return false;
    const auto& method = definition(*body.arguments.enum_types.front().image, edge.data.front());
    const auto count = body.function.method->name == "GetHashCode" ? 0u : 1u;
    const Type value{Kind::Struct, local_comparer_owner(body.receiver)};
    return edge.signature.instance && edge.signature.result == Type{Kind::I32} &&
           edge.signature.parameters == std::vector<Type>(count, value) &&
           method.il_size && !method.impl_flags && method.parameter_count == count &&
           (count || method.flags == 0xc6) && slot_method(body, ins, method);
}

}  // namespace comparer_bind

#include "vm/typed/linked_order_interface.inc"

// Enum comparers and their corresponding RuntimeHelpers methods require
// the exact struct + System.Enum constraints. Validate each owner separately.
void validate_comparer_enum_parameter(const Module& core, uint32_t owner, uint32_t enum_base) {
    using namespace comparer_bind;
    const auto& t = core.tables;
    const auto coded_owner = (owner & mask) * 2 + (owner >> 24 == 6 ? 1u : 0u);
    uint32_t parameter = 0;
    for (uint32_t row = 1; row <= t.count(42); ++row) {
        if (t.get(42, row, 2) != coded_owner) continue;
        if (parameter || t.get(42, row, 0) || t.get(42, row, 1) != 0x18)
            unsupported("invalid enum comparer parameter");
        parameter = row;
    }
    const auto value_type = t.get(2, enum_base & mask, 3);
    uint32_t found = 0;
    for (uint32_t row = 1; row <= t.count(44); ++row) {
        if (t.get(44, row, 0) != parameter) continue;
        const auto item = t.get(44, row, 1);
        const auto flag = item == (enum_base & mask) * 4 ? 1u : item == value_type ? 2u : 0u;
        if (!flag || (found & flag)) unsupported("invalid enum comparer constraint");
        found |= flag;
    }
    if (!parameter || found != 3) unsupported("missing enum comparer constraint");
}

#include "vm/typed/linked_nullable_order_target.inc"

static TimeComparerTarget resolve_time_comparer(const Module& core, const TimeComparerRequest& request,
                                        uint32_t owner, uint32_t element, const Module* source,
                                        const LinkedModules* modules) {
    using namespace comparer_bind;
    TimeComparerTarget result;
    const auto* layout = source || request.nullable_tag() ? nullptr : linked_time::layout(request.element_name());
    const auto integer = request.integer_tag();
    const auto primitive = integer ? integer : request.floating_tag();
    // CLI primitive type arguments have no TypeRef in the caller. Resolve
    // them only within the same CoreLib as the forwarded Comparer<T>.
    if (integer) {
        if (source || element || (request.argument && !request.factory()) || request.enum_tag ||
            (request.equality() && !request.getter() && request.name != "Equals"))
            unsupported("invalid primitive comparer reference");
        element = named(core, request.element_name(), 0x102109);
    }
    if (!linked_core_module(core) || request.local() != bool(source) || (source && !modules) ||
        (!source && !integer && !request.nullable_tag() &&
         (primitive ? !request.getter() || element != named(core, request.element_name(), 0x102109) :
                      !layout || !linked_time::storage(core, element, *layout))) ||
        owner != named(core, request.owner(), 0x102081)) unsupported("invalid closed comparer reference");
    const auto& t = core.tables;
    result.owner = owner;
    result.argument_module = source;
    result.element = element;
    if (request.nullable_tag()) return nullable_order_target(core, request, owner, element);
    if (request.factory()) {
        if (request.ordering_tag() != 8 || request.argument >> 24 != 1) unsupported("invalid comparison factory");
        result.implementation = named(core, "System.Collections.Generic.ComparisonComparer`1", 0x100100);
        result.constraint = named(core, "System.Comparison`1", 0x101);
        const auto row = result.implementation & mask;
        const auto object = named(core, "System.Object", 0x102001);
        const auto multicast = named(core, "System.MulticastDelegate", 0x100081);
        if (row >= t.count(2) || t.get(2, owner & mask, 3) != (object & mask) * 4 ||
            t.get(2, element & mask, 3) != (named(core, "System.ValueType", 0x102081) & mask) * 4 ||
            t.get(2, result.constraint & mask, 3) != (multicast & mask) * 4 ||
            !instance(core, t.get(2, row, 3), owner) || t.get(2, row, 4) + 1 != t.get(2, row + 1, 4))
            unsupported("invalid comparison factory hierarchy");
        arity(core, owner, 0);
        arity(core, result.implementation, 0);
        result.parameter = arity(core, result.constraint, 0, 0x22);
        const auto compare = [](Shape sig) { return sig.end({0x20, 2, 8, 0x13, 0, 0x13, 0}); };
        result.declaration = &unique(core, owner, "Compare", compare, 0x5c6);
        result.method = &unique(core, result.implementation, "Compare", compare, 0xc6);
        for (uint32_t i = 1; i <= t.count(25); ++i)
            if (t.get(25, i, 0) == row) unsupported("explicit comparison override");
        return result;
    }
    const bool enum_order = request.enum_tag && !request.equality();
    result.implementation = named(core, request.implementation(), enum_order ? 0x102100 : 0x102101);
    result.constraint = named(core, request.constraint(), 0x1000a1);
    const auto row = result.implementation & mask;
    const auto object = named(core, "System.Object", 0x102001);
    const auto value_type = named(core, "System.ValueType", 0x102081);
    if (row >= t.count(2) || (owner & mask) >= t.count(2) ||
        t.get(2, owner & mask, 3) != (object & mask) * 4 ||
        (!source && t.get(2, element & mask, 3) != (value_type & mask) * 4) ||
        t.get(2, value_type & mask, 3) != (object & mask) * 4 ||
        !instance(core, t.get(2, row, 3), owner) || t.get(2, row, 4) != t.get(2, row + 1, 4))
        unsupported("invalid closed comparer base or fields");
    arity(core, owner, 0);
    result.parameter = arity(core, result.constraint, 0, request.equality() ? 0x20 : 0x22);
    if (request.enum_tag) {
        if (!source || local_comparer_owner(request.receiver) != element ||
            request.enum_tag != enum_storage_tag(*source, element))
            unsupported("invalid enum comparer argument");
        validate_enum_storage(*source, element);
        const auto& local = source->tables;
        const auto rid = element & mask;
        const auto base = local.get(2, rid, 3);
        uint32_t forwarded = 0;
        const auto enumeration = named(core, "System.Enum", 0x102081);
        if ((base & 3) != 1 || &source->image == &core.image ||
            modules->runtime_definition(*source, 0x01000000u | (base >> 2), forwarded) != &core ||
            forwarded != enumeration || t.get(2, enumeration & mask, 3) != (value_type & mask) * 4 ||
            local.get(2, rid, 5) != (rid == local.count(2) ? local.count(6) + 1 : local.get(2, rid + 1, 5)))
            unsupported("invalid forwarded enum base or methods");
        // C# enums declare no interfaces. Exclude a forged implementation
        // before the runtime tests assignability to the closed interface.
        for (uint32_t i = 1; i <= local.count(9); ++i)
            if (local.get(9, i, 0) == rid) unsupported("unexpected local enum interface");
        for (uint32_t i = 1; i <= local.count(25); ++i)
            if (local.get(25, i, 0) == rid) unsupported("unexpected local enum method override");
        for (uint32_t i = 1; i <= t.count(9); ++i) {
            const auto parent = t.get(9, i, 0);
            if (parent != (enumeration & mask) && parent != (value_type & mask) && parent != (object & mask))
                continue;
            if ((t.get(9, i, 1) & 3) || t.get(9, i, 1) == (result.constraint & mask) * 4)
                unsupported("unexpected generic enum base interface");
        }
        result.enum_base = enumeration;
        result.enum_tag = request.enum_tag;
        validate_comparer_enum_parameter(core, result.implementation, enumeration);
    } else arity(core, result.implementation, result.constraint);
    if (source && !result.enum_tag) {
        local_interface(*modules, core, value_type, request, result);
        // A closed interface declaration must have a usable implementation
        // even if this method only reads Default or asks for the hash.
        const auto slot_name = request.equality() ? "Equals" : "CompareTo";
        const auto slot_tag = static_cast<uint8_t>(request.equality() ? 2 : 8);
        unique(core, result.constraint, slot_name,
               [slot_tag](Shape sig) { return sig.end({0x20, 1, slot_tag, 0x13, 0}); }, 0x5c6);
        result.value = &local_slot(result, slot_name, slot_tag, false);
    } else if (!source) {
        uint32_t implemented = 0;
        for (uint32_t i = 1; i <= t.count(9); ++i)
            if (t.get(9, i, 0) == (element & mask) && instance(core, t.get(9, i, 1), result.constraint, element, primitive))
                ++implemented;
        if (implemented != 1) unsupported("closed value does not implement comparer constraint");
    }
    const auto check = [&](Shape sig) {
        if (request.getter()) {
            uint32_t self = 0;
            return sig.take({0, 0, 0x15, 0x12}) && sig.type_def(self) && self == owner && sig.end({1, 0x13, 0});
        }
        if (request.hash()) return sig.end({0x20, 1, 8, 0x13, 0});
        return sig.end({0x20, 2, static_cast<uint8_t>(request.equality() ? 2 : 8), 0x13, 0, 0x13, 0});
    };
    result.declaration = &unique(core, owner, request.name, check, request.getter() ? 0x896 : 0x5c6);
    if (request.getter()) return result;
    result.method = &unique(core, result.implementation, request.name, check, 0xc6, enum_order ? 0 : 0x100);
    const auto tag = static_cast<uint8_t>(request.equality() && !request.hash() ? 2 : 8);
    const auto name = request.equality() ? request.name : std::string_view("CompareTo");
    if (request.hash()) {
        const auto hash = [](Shape sig) { return sig.end({0x20, 0, 8}); };
        unique(core, object, name, hash, 0x1c6);
        unique(core, value_type, name, hash, 0xc6);
    } else if (!source) {
        unique(core, result.constraint, name, [tag](Shape sig) { return sig.end({0x20, 1, tag, 0x13, 0}); }, 0x5c6);
    }
    if (enum_order) {
        // EnumCompareTo<T> directly names the System.Enum implementation,
        // unlike EnumEquals<T> which uses the Object declaration.
        const auto face = named(core, "System.IComparable", 0x1000a1);
        const auto signature = [](Shape sig) { return sig.end({0x20, 1, 8, 0x1c}); };
        uint32_t implemented = 0;
        for (uint32_t i = 1; i <= t.count(9); ++i)
            if (t.get(9, i, 0) == (result.enum_base & mask) && t.get(9, i, 1) == (face & mask) * 4)
                ++implemented;
        if (implemented != 1) unsupported("invalid enum IComparable implementation");
        unique(core, face, name, signature, 0x5c6);
        result.value = &unique(core, result.enum_base, name, signature, 0x1e6);
    } else if (result.enum_tag) {
        const auto virtual_slot = [&](Shape sig) {
            return request.hash() ? sig.end({0x20, 0, 8}) : sig.end({0x20, 1, 2, 0x1c});
        };
        if (!request.hash()) {
            unique(core, object, name, virtual_slot, 0x1c6);
            unique(core, value_type, name, virtual_slot, 0xc6);
        }
        result.value = &unique(core, result.enum_base, name, virtual_slot, 0xc6);
    } else if (source) {
        if (request.hash()) result.value = &local_slot(result, name, tag, true);
    } else result.value = &unique(core, element, name, [&](Shape sig) {
        if (request.hash()) return sig.end({0x20, 0, 8});
        if (integer) return sig.end({0x20, 1, tag, integer});
        uint32_t actual = 0;
        return sig.take({0x20, 1, tag, 0x11}) && sig.type_def(actual) && actual == element && sig.end();
    }, request.hash() ? 0xc6 : 0x1e6);
    for (uint32_t i = 1; i <= t.count(25); ++i) {
        const auto type = t.get(25, i, 0);
        if (type != row && (source || type != (element & mask)) && type != (result.enum_base & mask) &&
            !((request.hash() || result.enum_tag) && type == (value_type & mask))) continue;
        const auto decl = t.get(25, i, 2);
        const auto member = decl >> 1;
        const auto declared = decl & 1 ? t.string(t.get(10, member, 1)) : t.string(t.get(6, member, 3));
        if (declared == (type == row ? request.name : name)) unsupported("explicit comparer override");
    }
    return result;
}

TimeComparerTarget time_comparer_target(const Module& core, const TimeComparerRequest& request,
                                        uint32_t owner, uint32_t element, const Module* source,
                                        const LinkedModules& modules) {
    return resolve_time_comparer(core, request, owner, element, source, &modules);
}

TimeComparerTarget time_comparer_target(const Module& core, const TimeComparerRequest& request,
                                        uint32_t owner, uint32_t element) {
    return resolve_time_comparer(core, request, owner, element, nullptr, nullptr);
}

LinkedGraph::LinkedGraph(const ManagedCalls* owner, const Image& source, uint32_t member,
                         const LinkedModules& modules, const Module& core,
                         const TimeComparerRequest& site, const TimeComparerTarget& target)
    : owner_(owner), source_(&source), member_(member), constructed_(false) {
    if (!site.local() || !target.argument_module || &target.argument_module->image != &source)
        unsupported("invalid local comparer image");
    prepend_comparer(site, target, core, modules);
}

void LinkedGraph::prepend_comparer(const TimeComparerRequest& site, const TimeComparerTarget& target,
                                   const Module& core, const LinkedModules& bindings) {
    const auto* value = functions_.empty() ? nullptr : &root();
    if (site.getter() || !target.method || !target.value || site.local() != (value == nullptr) ||
        (value && (value->module != &core || value->function.method != target.value ||
                   value->time_kind() != time_comparer_element(site.receiver) || !valid_linked_internal(*value))))
        unsupported("invalid constrained comparer target");
    const Type argument = value ? Type{value->time_kind()} : Type{Kind::Struct, target.element};
    const auto* image = value ? &core.image : source_;
    functions_.emplace_front();
    auto& wrapper = functions_.front();
    wrapper.bindings = &bindings;
    wrapper.module = &core;
    wrapper.arguments = {{0x11}, {}, {{image, target.element}}};
    wrapper.receiver = site.receiver;
    wrapper.scope.image = &core.image;
    wrapper.scope.entry = target.method->token;
    auto& fn = wrapper.function;
    fn.method = target.method;
    fn.origin = &core.image;
    fn.owner = target.implementation;
    fn.signature.instance = true;
    fn.signature.result = {Kind::I32};
    fn.signature.parameters.assign(site.hash() ? 1 : 2, argument);
    wrapper.slots = {fn.signature, static_cast<uint8_t>(site.equality() && !site.hash() ? 2 : 8),
                     Bytes(fn.signature.parameters.size(), 0x11)};
    if (!valid_linked_internal(wrapper) || fn.method->il_size > 4096 || fn.method->max_stack > 16)
        unsupported("invalid comparer implementation");
    decode(core, fn);
    uint32_t calls = 0;
    for (const auto& ins : fn.code) {
        if (ins.tail || ins.alignment || ins.read_only || ins.is_volatile ||
            (ins.op != 0x6f && ins.constraint)) unsupported("invalid comparer prefix");
        if (ins.op == 0x6f) {
            wrapper.scope.types.emplace(ins.constraint, Type{Kind::Object, target.constraint});
            if (++calls != 1) unsupported("duplicate comparer constrained call");
            auto& edge = wrapper.edges[ins.il];
            if (value) {
                edge.target = value;
                edge.signature = value->function.signature;
            } else {
                edge.kind = LinkedKind::ConstrainedValue;
                edge.data = {target.value->token};
                edge.signature = {{Kind::I32}, std::vector<Type>(site.hash() ? 0 : 1, argument), true};
            }
            if (!valid_linked_internal_call(wrapper, ins, edge)) unsupported("invalid comparer constrained call");
        } else if (ins.op == 0x8c) {
            if (ins.operand >> 24 != 27 || blob(core, 27, ins.operand & 0xffffffu, 0) != Bytes{0x13, 0})
                unsupported("invalid comparer box variable");
            auto& edge = wrapper.edges[ins.il];
            edge.kind = LinkedKind::Box;
            edge.element = 0x11;
            edge.signature = {value ? Type{Kind::Object} : Type{Kind::BoxedStruct, target.element},
                              {argument}, false};
        } else if (ins.op != 0x03 && ins.op != 0x04 && ins.op != 0x0f && ins.op != 0x2a &&
                   ins.op != 0x2c && ins.op != 0x2d && (ins.op < 0x15 || ins.op > 0x17)) {
            unsupported("unsupported generic comparer instruction");
        }
    }
    if (calls != 1 || bytes_ + fn.method->il_size > 1024 * 1024)
        unsupported("incomplete comparer graph");
    bytes_ += fn.method->il_size;
    auto map = verify_linked_frame(wrapper);
    if (map->storage_bytes() > frame_map_limit - frame_bytes_)
        throw ParseError{7, 0, "comparer frame map limit"};
    frame_bytes_ += map->storage_bytes();
    fn.frame_map = std::move(map);
}
