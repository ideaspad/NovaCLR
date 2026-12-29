#include "vm/typed/linked_span.h"
#include "vm/typed/linked_xml.h"
#include "vm/typed/strings.h"

#include "metadata/field_data.h"
#include "metadata/type_spec.h"
#include "metadata/unsafe_accessor.h"
#include "vm/typed/indirect.h"
#include "vm/typed/bind_extension.h"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace novaclr::vm::typed {
namespace {

using metadata::ElementType;
using metadata::FileRange;
constexpr uint32_t rid_mask = 0x00ffffffu;

constexpr LinkedSpanBorrow views[] = {
    {{Kind::ReadOnlyCharSpan}, {Kind::CharAddress}, 3},
    {{Kind::ReadOnlyByteSpan}, {Kind::ByteAddress}, 5},
    {{Kind::ReadOnlySpan}, {Kind::ByRef}, 8},
    {{Kind::ReadOnlySpan, 9}, {Kind::ByRef, 9}, 9},
    {{Kind::ReadOnlyNumericSpan, 2}, {Kind::NarrowElementAddress, 2}, 2},
    {{Kind::ReadOnlyNumericSpan, 4}, {Kind::NarrowElementAddress, 4}, 4},
    {{Kind::ReadOnlyNumericSpan, 6}, {Kind::NarrowElementAddress, 6}, 6},
    {{Kind::ReadOnlyNumericSpan, 7}, {Kind::NarrowElementAddress, 7}, 7},
    {{Kind::ReadOnlyNumericSpan, 10}, {Kind::NativeAddress, 10}, 10},
    {{Kind::ReadOnlyNumericSpan, 11}, {Kind::NativeAddress, 11}, 11},
    {{Kind::ReadOnlyNumericSpan, 13}, {Kind::NativeAddress, 13}, 13},
    {{Kind::ReadOnlySingleSpan}, {Kind::SingleAddress}, 12},
    {{Kind::ReadOnlyStringSpan}, {Kind::ReadOnlyStringAddress}, 14},
    {{Kind::ReadOnlyObjectSpan}, {Kind::ReadOnlyObjectAddress}, 28},
    {{Kind::GenerationView}, {Kind::GenerationItem}, 0x11, "GCGenerationInfo", "System"},
    {{Kind::PauseView}, {Kind::PauseItem}, 0x11, "TimeSpan", "System"},
    {{Kind::TaskSpan, 1}, {Kind::TaskElementAddress, 1}, 0x12, "Task", "System.Threading.Tasks"},
    {{Kind::TaskSpan}, {Kind::TaskElementAddress}, 0x15, "Task`1", "System.Threading.Tasks"},
    {{Kind::ByteSpan}, {Kind::ByteAddress}, 5},
    {{Kind::CharSpan}, {Kind::CharAddress}, 3},
    {{Kind::Span}, {Kind::ByRef}, 8},
    {{Kind::Span, 9}, {Kind::ByRef, 9}, 9},
    {{Kind::NumericSpan, 2}, {Kind::NarrowElementAddress, 2}, 2},
    {{Kind::NumericSpan, 4}, {Kind::NarrowElementAddress, 4}, 4},
    {{Kind::NumericSpan, 6}, {Kind::NarrowElementAddress, 6}, 6},
    {{Kind::NumericSpan, 7}, {Kind::NarrowElementAddress, 7}, 7},
    {{Kind::NumericSpan, 10}, {Kind::NativeAddress, 10}, 10},
    {{Kind::NumericSpan, 11}, {Kind::NativeAddress, 11}, 11},
    {{Kind::NumericSpan, 13}, {Kind::NativeAddress, 13}, 13},
    {{Kind::SingleSpan}, {Kind::SingleAddress}, 12},
    {{Kind::RangeSpan}, span_element_address(Kind::RangeValue), 0x11, "Range", "System"},
    {value_span_type(Kind::RangeValue, true), span_element_address(Kind::RangeValue), 0x11, "Range", "System"},
    {value_span_type(Kind::Decimal, false), span_element_address(Kind::Decimal), 0x11, "Decimal", "System"},
    {value_span_type(Kind::Decimal, true), span_element_address(Kind::Decimal), 0x11, "Decimal", "System"},
    {value_span_type(Kind::TimeSpan, false), span_element_address(Kind::TimeSpan), 0x11, "TimeSpan", "System"}
};

bool closed_element(Shape shape, uint32_t scope, const LinkedSpanBorrow& view) {
    if (!view.name) return shape.end({1, view.tag});
    uint32_t element = 0;
    const bool generic = view.tag == 0x15;
    return shape.take({1, view.tag}) && (!generic || shape.take({0x12})) &&
           shape.runtime(view.name, view.ns, &element) &&
           shape.module().tables.get(1, element & rid_mask, 0) == scope &&
           (generic ? shape.end({1, 8}) : shape.end());
}

// Shape::type_ref only accepts external TypeRefs. CoreLib's own value types
// and required modifiers instead encode local TypeDefs in the same column.
class Slots {
public:
    Slots(const Module& module, FileRange range)
        : bytes_(module.image.bytes, range), pos_(range.offset), end_(range.offset + range.size) {}

    bool take(std::initializer_list<uint8_t> tags) {
        if (tags.size() > end_ - pos_) return false;
        auto next = pos_;
        for (auto tag : tags) {
            if (bytes_.read8(next++) != tag) return false;
        }
        pos_ = next;
        return true;
    }

    bool end() const { return pos_ == end_; }
    uint32_t number() { return metadata::accessor::compressed(bytes_, pos_); }

    uint32_t definition() {
        const auto coded = number();
        const auto rid = coded >> 2;
        return (coded & 3u) || !rid || rid > rid_mask ? 0u : 0x02000000u | rid;
    }

private:
    metadata::ByteReader bytes_;
    size_t pos_;
    size_t end_;
};

bool named(const Module& module, uint32_t token, std::string_view ns, std::string_view name) {
    const auto& t = module.tables;
    const auto row = token & rid_mask;
    return (token >> 24) == 2 && row && row <= t.count(2) &&
           t.string(t.get(2, row, 1)) == name && t.string(t.get(2, row, 2)) == ns;
}

bool top_level(const Module& module, uint32_t token, std::string_view ns, std::string_view name,
               uint32_t attributes, std::string_view base, bool generic = false) {
    const auto found = module.classes.find(token);
    if (found == module.classes.end() || !named(module, token, ns, name)) return false;
    const auto& type = found->second;
    return type.generic == generic && !type.enclosing && type.attributes == attributes &&
           named(module, type.base, "System", base);
}

bool span_type(const Module& module, uint32_t token, bool writable = false) {
    return top_level(module, token, "System", writable ? "Span`1" : "ReadOnlySpan`1", 0x100109u, "ValueType", true);
}

bool dec_calc(const Module& module, uint32_t token) {
    if (!named(module, token, "", "DecCalc")) return false;
    const auto& type = module.classes.at(token);
    return type.attributes == 0x100113u && !type.generic &&
           named(module, type.enclosing, "System", "Decimal") &&
           named(module, type.base, "System", "ValueType");
}

uint32_t owner(const Module& module, const Method& method) {
    const auto rid = method.token & rid_mask;
    if ((method.token >> 24) != 6 || !rid || rid > module.image.methods.size() ||
        &module.image.methods[rid - 1] != &method || !method.il_size) return 0;
    const auto& t = module.tables;
    const auto sig = t.blob(t.get(6, rid, 4));
    if (sig.offset != method.signature_offset || sig.size != method.signature_size ||
        t.get(6, rid, 1) != method.impl_flags || t.get(6, rid, 2) != method.flags ||
        t.string(t.get(6, rid, 3)) != method.name) return 0;
    const auto found = module.owners.find(method.token);
    return found == module.owners.end() ? 0 : found->second;
}

bool span_slot(const Module& module, Slots& slots, uint8_t element = 9) {
    if (!slots.take({0x15, 0x11}) || !span_type(module, slots.definition())) return false;
    return slots.take({1, element});
}

// Both MemberRef parents are TypeSpecs. get_Item binds the concrete
// argument. Its field references use the declaring type's !0, never !!0.
uint32_t span_parent(const Module& module, uint32_t member, ElementType element, bool writable = false) {
    const auto row = member & rid_mask;
    const auto& t = module.tables;
    if ((member >> 24) != 10 || !row || row > t.count(10)) return 0;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return 0;
    const auto spec = metadata::read_type_spec(module.pe, t, 0x1b000000u | (parent >> 3),
        element == ElementType::MethodVar ? metadata::GenericScope{0, 1} : metadata::GenericScope{1, 0});
    const auto& parts = spec.type.children;
    if (spec.type.kind != ElementType::GenericInst || parts.size() != 2 ||
        parts[0].kind != ElementType::ValueType || !span_type(module, parts[0].type_token, writable) ||
        parts[1].kind != element || parts[1].variable != 0) return 0;
    return parts[0].type_token;
}

bool same_blob(const Module& module, FileRange left, FileRange right) {
    const auto* data = module.image.bytes.data();
    return left.size == right.size &&
           std::equal(data + left.offset, data + left.offset + left.size, data + right.offset);
}

bool caller_shape(const LinkedFunction& body, Type receiver) {
    const auto* module = body.module;
    const auto& fn = body.function;
    if (!module || !fn.method || fn.origin != &module->image || body.scope.image != fn.origin ||
        body.scope.entry != fn.method->token || body.receiver != receiver ||
        fn.signature.instance != (receiver == Type{Kind::LinkedU32SpanAddress}) ||
        !fn.owner || owner(*module, *fn.method) != fn.owner) return false;
    LinkedSignature slots;
    return linked_span_signature(*module, *fn.method, slots) &&
           indirect::equal(slots.signature, fn.signature) && indirect::equal(slots.signature, body.slots.signature) &&
           slots.parameters == body.slots.parameters && slots.result == body.slots.result;
}

}  // namespace

const LinkedSpanBorrow* linked_span_request(const Module& source, uint32_t member, uint32_t& assembly_ref,
                                           uint8_t& count) {
    const auto& t = source.tables;
    const auto row = member & rid_mask;
    if (member >> 24 != 10 || !row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
    Shape owner_sig(source, t.blob(t.get(27, parent >> 3, 0)));
    Shape method(source, t.blob(t.get(10, row, 2)));
    uint32_t type = 0;
    if (!owner_sig.take({0x15, 0x11})) return nullptr;
    const bool writable = owner_sig.runtime("Span`1", "System", &type);
    if (!writable && !owner_sig.runtime("ReadOnlySpan`1", "System", &type)) return nullptr;
    const auto scope = t.get(1, type & rid_mask, 0);
    if ((scope & 3u) != 2 || !(scope >> 2)) return nullptr;
    const auto name = t.string(t.get(10, row, 1));
    uint8_t arity = 0;
    if (name == "get_Item") {
        arity = 1;
        if (!method.take({0x20, 1})) return nullptr;
        if (!writable) {
            uint32_t modifier = 0;
            if (!method.take({0x1f}) || !method.runtime("InAttribute", "System.Runtime.InteropServices", &modifier) ||
                scope != t.get(1, modifier & rid_mask, 0)) return nullptr;
        }
        if (!method.end({0x10, 0x13, 0, 8})) return nullptr;
    } else if (name == ".ctor") {
        arity = 1;
        if (!method.end({0x20, 1, 1, 0x10, 0x13, 0})) return nullptr;
    } else if (name == "get_Length") {
        if (!method.end({0x20, 0, 8})) return nullptr;
    } else if (name == "Slice") {
        arity = method.take({0x20, 1}) ? 1 : method.take({0x20, 2}) ? 2 : 0;
        uint32_t returned = 0;
        if (!arity || !method.take({0x15, 0x11}) || !method.type_ref(returned) || returned != type ||
            !method.take({1, 0x13, 0, 8}) || !(arity == 1 ? method.end() : method.end({8}))) return nullptr;
    } else if (name != "get_IsEmpty" || !method.end({0x20, 0, 2})) return nullptr;
    for (const auto& view : views) {
        if (view.writable() != writable || !closed_element(owner_sig, scope, view)) continue;
        // Never publish an element address without a storage projection.
        if (name == "get_Item" && view.reference == Type{}) return nullptr;
        if (name == ".ctor" && view.element_address() == Type{}) return nullptr;
        count = arity;
        assembly_ref = scope >> 2;
        return &view;
    }
    return nullptr;
}

const Method* linked_span_definition(const Module& core, uint32_t type, std::string_view name,
                                     uint32_t modifier, uint8_t count) {
    const bool writable = span_type(core, type, true);
    if (!linked_core_module(core) || (!writable && !span_type(core, type)) ||
        (name == "get_Item" && !writable) != (modifier != 0)) return nullptr;
    const auto& t = core.tables;
    const auto rid = type & rid_mask;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* result = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = core.image.methods.at(i - 1);
        LinkedSignature slots;
        if (method.name != name || method.parameter_count != count || !linked_span_signature(core, method, slots))
            continue;
        if (result || owner(core, method) != type) return nullptr;
        if (modifier) {
            Slots sig(core, t.blob(t.get(6, i, 4)));
            if (!sig.take({0x20, 1, 0x1f}) || sig.definition() != modifier) return nullptr;
        }
        result = &method;
    }
    return result;
}

namespace {
bool byte_consumer(const Module&, const Method&, LinkedSignature&, std::vector<Type>*);
}

#include "vm/typed/linked_casing.inc"

bool linked_span_signature(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.type == "System.Numerics.BitOperations" && linked_byte_reference_caller(module, method)) {
        slots = {{{Kind::I32}, {{Kind::I32}}, false}, 8, {9}};
        return true;
    }
    if (byte_consumer(module, method, slots, nullptr)) return true;
    if (casing_signature(module, method, slots)) return true;
    // DateToTicks selects one of two CoreLib RVA tables. Keep their
    // ReadOnlySpan<uint> identity and access through the existing span IL.
    if (method.type == "System.DateTime" && linked_core_module(module) &&
        top_level(module, owner(module, method), "System", "DateTime", 0x102101u, "ValueType") &&
        !method.calling_convention && !method.has_sections && method.il_size) {
        Slots sig(module, {method.signature_offset, method.signature_size});
        if (method.name == "DateToTicks" && method.flags == 0x91 && method.impl_flags == 0x100 &&
            method.parameter_count == 3 && method.local_count == 1 && sig.take({0, 3, 11, 8, 8, 8}) && sig.end()) {
            slots = {{{Kind::I64}, std::vector<Type>(3, {Kind::I32}), false}, 11, {8, 8, 8}};
            return true;
        }
        if ((method.name == "get_DaysToMonth365" || method.name == "get_DaysToMonth366") &&
            method.flags == 0x893 && !method.impl_flags && !method.parameter_count && !method.local_count &&
            sig.take({0, 0}) && span_slot(module, sig) && sig.end()) {
            slots = {{{Kind::LinkedU32Span}, {}, false}, 0x15, {}};
            return true;
        }
        return false;
    }
    if (method.name == "get_RoundPower10Single" || method.name == "get_RoundPower10Double") {
        const uint8_t element = method.name == "get_RoundPower10Single" ? 12 : 13;
        const auto name = element == 12 ? "MathF" : "Math";
        Slots sig(module, {method.signature_offset, method.signature_size});
        if (method.type != (element == 12 ? "System.MathF" : "System.Math") ||
            method.flags != 0x891 || method.impl_flags || method.parameter_count || method.calling_convention ||
            method.local_count || method.has_sections || !method.il_size || !linked_core_module(module) ||
            !top_level(module, owner(module, method), "System", name, 0x100181u, "Object") ||
            !sig.take({0, 0}) || !span_slot(module, sig, element) || !sig.end()) return false;
        slots = {{{Kind::LinkedU32Span, element}, {}, false}, 0x15, {}};
        return true;
    }
    if ((method.flags == 0x891u && (method.type == "System.Char" ||
                                   method.type == "System.Text.Rune" ||
                                   method.type == "System.Numerics.BitOperations" ||
                                   method.type == "System.Globalization.CharUnicodeInfo")) ||
        (method.flags == 0x896u && method.type == "System.HexConverter")) {
        LinkedByteTable table;
        if (!linked_byte_table(module, method, table)) return false;
        slots = {{linked_byte_span, {}, false}, 0x15, {}};
        return true;
    }
    if ((method.name != "get_Item" && method.name != "get_Length" && method.name != "get_IsEmpty" &&
         method.name != "get_UInt32Powers10" && method.name != "Slice" && method.name != ".ctor") ||
        !linked_core_module(module)) return false;
    const auto type = owner(module, method);
    if (!type) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    if (method.name == "Slice" || method.name == ".ctor") {
        const bool writable = method.type == "System.Span`1";
        if ((!writable && method.type != "System.ReadOnlySpan`1") || !span_type(module, type, writable) ||
            method.impl_flags != 0x100u || method.has_sections || method.local_count ||
            method.calling_convention != 0x20) return false;
        if (method.name == ".ctor" && method.parameter_count == 1) {
            if (method.flags != 0x1886u || !sig.take({0x20, 1, 1, 0x10, 0x13, 0}) || !sig.end())
                return false;
            slots = {{{}, {{Kind::LinkedU32Reference}}, true}, 1, {0x10}};
        } else if (method.name == ".ctor") {
            if (method.flags != 0x1883u || method.parameter_count != 2 ||
                !sig.take({0x20, 2, 1, 0x10, 0x13, 0, 8}) || !sig.end()) return false;
            slots = {{{}, {{Kind::LinkedU32Reference}, {Kind::I32}}, true}, 1, {0x10, 8}};
        } else {
            if (method.flags != 0x86u || (method.parameter_count != 1 && method.parameter_count != 2))
                return false;
            const auto count = static_cast<uint8_t>(method.parameter_count);
            if (!sig.take({0x20, count, 0x15, 0x11}) || sig.definition() != type ||
                !sig.take({1, 0x13, 0, 8}) || (count == 2 && !sig.take({8})) || !sig.end()) return false;
            slots = {{{Kind::LinkedU32Span}, std::vector<Type>(count, {Kind::I32}), true},
                     0x15, std::vector<uint8_t>(count, 8)};
        }
    } else if (method.name == "get_Length" || method.name == "get_IsEmpty") {
        const bool writable = method.type == "System.Span`1";
        const uint8_t tag = method.name == "get_Length" ? 8 : 2;
        if ((!writable && method.type != "System.ReadOnlySpan`1") || !span_type(module, type, writable) ||
            method.flags != 0x0886u || method.impl_flags || method.has_sections || method.local_count ||
            method.calling_convention != 0x20 || method.parameter_count ||
            !sig.take({0x20, 0, tag}) || !sig.end()) return false;
        slots = {{{Kind::I32}, {}, true}, tag, {}};
    } else if (method.name == "get_Item") {
        const bool writable = method.type == "System.Span`1";
        if ((!writable && method.type != "System.ReadOnlySpan`1") || !span_type(module, type, writable) ||
            method.flags != 0x0886u || method.impl_flags != 0x0100u || method.has_sections || method.local_count ||
            method.calling_convention != 0x20 || method.parameter_count != 1 || !sig.take({0x20, 1})) return false;
        if (!writable && (!sig.take({0x1f}) || !top_level(module, sig.definition(), "System.Runtime.InteropServices",
                                                        "InAttribute", 0x100101u, "Attribute"))) return false;
        if (!sig.take({0x10, 0x13, 0, 8}) || !sig.end()) return false;
        slots = {{{Kind::LinkedU32Reference}, {{Kind::I32}}, true}, 0x10, {8}};
    } else {
        if (!dec_calc(module, type) || method.type != "System.Decimal+DecCalc" ||
            method.flags != 0x0891u || method.impl_flags || method.calling_convention ||
            method.parameter_count || !sig.take({0, 0}) || !span_slot(module, sig) || !sig.end()) return false;
        slots = {{{Kind::LinkedU32Span}, {}, false}, 0x15, {}};
    }
    return true;
}

// Re-resolve the constructor in the Slice frame's own image. The declaring
// variable in both the parent TypeSpec and ref parameter must be !0.
const Method* linked_span_ctor(const LinkedFunction& caller, uint32_t member) {
    if (!caller.borrowed_span_slice() || !caller_shape(caller, {Kind::LinkedU32SpanAddress})) return nullptr;
    const auto& module = *caller.module;
    const auto type = span_parent(module, member, ElementType::Var, caller.borrow->writable());
    if (!type || type != caller.function.owner) return nullptr;
    const auto& t = module.tables;
    const auto row = member & rid_mask;
    if (t.string(t.get(10, row, 1)) != ".ctor") return nullptr;
    const auto* ctor = linked_span_definition(module, type, ".ctor", 0, 2);
    if (!ctor || !same_blob(module, t.blob(t.get(10, row, 2)),
                            t.blob(t.get(6, ctor->token & rid_mask, 4)))) return nullptr;
    return ctor;
}

bool valid_span_ctor(const LinkedFunction& body) {
    return body.borrowed_span_ctor() && caller_shape(body, {Kind::LinkedU32SpanAddress}) &&
           body.function.method->name == ".ctor" && body.function.locals.empty() &&
           body.function.method->type == (body.borrow->writable() ? "System.Span`1" : "System.ReadOnlySpan`1") &&
           !body.slots.readonly_parameters && !body.slots.out_parameters;
}

const LinkedSpanBorrow* linked_rune_span_borrow(Kind kind) {
    if (kind != Kind::ReadOnlyCharSpan && kind != Kind::ReadOnlyByteSpan &&
        kind != Kind::CharSpan && kind != Kind::ByteSpan) return nullptr;
    for (const auto& view : views)
        if (view.view == Type{kind}) return &view;
    return nullptr;
}

const Method* linked_span_method(const Module& module, uint32_t member_ref, uint32_t element,
                                 const LinkedSpanBorrow* borrow) {
    const auto& t = module.tables;
    const auto row = member_ref & rid_mask;
    if ((member_ref >> 24) != 10 || !row || row > t.count(10) ||
        !linked_core_module(module)) return nullptr;
    const auto name = t.string(t.get(10, row, 1));
    if (element && element != 5 && element != 12 && element != 13) return nullptr;
    if (borrow && (element || borrow != linked_rune_span_borrow(borrow->view.kind))) return nullptr;
    if (name != "get_Item" && !((element == 5 || borrow) && name == "get_Length") &&
        !(borrow && name == "get_IsEmpty") &&
        !(borrow && borrow->view == Type{Kind::ReadOnlyByteSpan} && name == "Slice")) return nullptr;
    const auto item = borrow ? (borrow->tag == 3 ? ElementType::Char : ElementType::U1) :
                     (element ? static_cast<ElementType>(element) : ElementType::U4);
    const auto type = span_parent(module, member_ref, item, borrow && borrow->writable());
    if (!type) return nullptr;
    const auto rid = type & rid_mask;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const auto signature = t.blob(t.get(10, row, 2));
    const Method* result = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = module.image.methods.at(i - 1);
        if (method.name != name || !same_blob(module, signature, t.blob(t.get(6, i, 4)))) continue;
        LinkedSignature slots;
        if (result || owner(module, method) != type || !linked_span_signature(module, method, slots) ||
            (name == "Slice" && method.parameter_count != 1)) return nullptr;
        result = &method;
    }
    return result;
}

namespace {

bool span_field(const Module& module, uint32_t declaring_type, const Instruction& ins,
                bool& length, bool method_variable = false) {
    const bool writable = !method_variable && span_type(module, declaring_type, true);
    const auto type = span_parent(module, ins.operand, method_variable ? ElementType::MethodVar : ElementType::Var,
                                  writable);
    if (!type || (!method_variable && type != declaring_type)) return false;
    const auto& t = module.tables;
    const auto row = ins.operand & rid_mask;
    const auto name = t.string(t.get(10, row, 1));
    length = name == "_length";
    const auto sig = t.blob(t.get(10, row, 2));
    Slots field(module, sig);
    const bool match = length ? field.take({6, 8}) : name == "_reference" && field.take({6, 0x10, 0x13, 0});
    if (!match || !field.end()) return false;
    const auto rid = type & rid_mask;
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    bool found = false;
    for (auto i = t.get(2, rid, 4); i < end; ++i) {
        if (t.string(t.get(4, i, 1)) != name) continue;
        const auto declared = module.owners.find(0x04000000u | i);
        if (found || declared == module.owners.end() || declared->second != type ||
            t.get(4, i, 0) != (length ? 0x21u : 0x23u) || !same_blob(module, sig, t.blob(t.get(4, i, 2)))) return false;
        found = true;
    }
    return found;
}

}  // namespace

#include "vm/typed/linked_byte_table.inc"
#include "vm/typed/linked_byte_consumers.inc"
#include "vm/typed/linked_external_bytes.inc"

// Only original CoreLib consumers of an immutable byte table may borrow
// its first element. The scalar UInt32 overload has no span local.
bool linked_byte_reference_caller(const Module& module, const Method& method) {
    if (method.type == "System.Globalization.CharUnicodeInfo") {
        LinkedSignature expected;
        return byte_consumer(module, method, expected);
    }
    if (method.name != "TrailingZeroCount" || method.flags != 0x96u || method.impl_flags != 0x100u ||
        method.parameter_count != 1 || method.calling_convention || method.has_sections || !method.il_size ||
        method.local_count || method.local_signature || !linked_core_module(module) ||
        !top_level(module, owner(module, method), "System.Numerics", "BitOperations", 0x100181u, "Object"))
        return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    return sig.take({0, 1, 8, 9}) && sig.end();
}

bool linked_span_field(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge) {
    bool length = false;
    const bool store = ins.op == 0x7d;
    if ((ins.op != 0x7b && !store) || !caller_shape(body, {Kind::LinkedU32SpanAddress}) ||
        !span_field(*body.module, body.function.owner, ins, length)) return false;
    if (store) {
        if (!valid_span_ctor(body)) return false;
    } else if (body.borrowed_span_ctor() ||
               (!length && body.function.method->name != "get_Item" && !body.borrowed_span_slice())) return false;
    LinkedEdge resolved;
    resolved.kind = store ? LinkedKind::StoreField : LinkedKind::LoadField;
    resolved.field = length ? LinkedField::SpanLength : LinkedField::SpanReference;
    const Type value{length ? Kind::I32 : Kind::LinkedU32Reference};
    if (store) resolved.signature = {{}, {{Kind::LinkedU32SpanAddress}, value}, false};
    else resolved.signature = {value, {{Kind::LinkedU32SpanAddress}}, false};
    edge = std::move(resolved);
    return true;
}

bool linked_span_data_request(const Module& source, uint32_t token, uint32_t& assembly, uint32_t& member) {
    const auto& t = source.tables;
    const auto spec = token & rid_mask;
    if (token >> 24 != 43 || !spec || spec > t.count(43) ||
        !Shape(source, t.blob(t.get(43, spec, 1))).end({0x0a, 1, 9})) return false;
    const auto coded = t.get(43, spec, 0);
    const auto row = coded >> 1;
    if (!(coded & 1u) || !row || row > t.count(10) || t.string(t.get(10, row, 1)) != "CreateSpan") return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1 ||
        !runtime_type(source, parent >> 3, "RuntimeHelpers", "System.Runtime.CompilerServices")) return false;
    Shape sig(source, t.blob(t.get(10, row, 2)));
    uint32_t type = 0, handle = 0;
    if (!sig.take({0x10, 1, 1, 0x15, 0x11}) || !sig.runtime("ReadOnlySpan`1", "System", &type) ||
        !sig.take({1, 0x1e, 0, 0x11}) || !sig.runtime("RuntimeFieldHandle", "System", &handle) ||
        !sig.end()) return false;
    const auto scope = t.get(1, parent >> 3, 0);
    if ((scope & 3u) != 2 || t.get(1, type & rid_mask, 0) != scope ||
        t.get(1, handle & rid_mask, 0) != scope) return false;
    assembly = scope >> 2;
    member = 0x0a000000u | row;
    return true;
}

namespace {

bool create_span_shape(const Module& module, const Method& method, uint32_t type, uint32_t handle) {
    const auto helpers = owner(module, method);
    if (method.name != "CreateSpan" || method.type != "System.Runtime.CompilerServices.RuntimeHelpers" ||
        method.flags != 0x0096u || method.calling_convention != 0x10 || method.impl_flags ||
        method.parameter_count != 1 ||
        !top_level(module, helpers, "System.Runtime.CompilerServices", "RuntimeHelpers", 0x100181u, "Object"))
        return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    if (!sig.take({0x10, 1, 1, 0x15, 0x11})) return false;
    const auto actual_type = sig.definition();
    if (!span_type(module, actual_type) || (type && type != actual_type) ||
        !sig.take({1, 0x1e, 0, 0x11})) return false;
    const auto actual_handle = sig.definition();
    return (!handle || handle == actual_handle) &&
           top_level(module, actual_handle, "System", "RuntimeFieldHandle", 0x100109u, "ValueType") && sig.end();
}

} // namespace

const Method* linked_span_data_definition(const Module& core, uint32_t helpers, uint32_t type, uint32_t handle) {
    if (!linked_core_module(core) || !type || !handle ||
        !named(core, helpers, "System.Runtime.CompilerServices", "RuntimeHelpers")) return nullptr;
    const auto rid = helpers & rid_mask;
    const auto& t = core.tables;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* result = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = core.image.methods.at(i - 1);
        if (method.name != "CreateSpan" || !create_span_shape(core, method, type, handle)) continue;
        if (result || owner(core, method) != helpers) return nullptr;
        result = &method;
    }
    return result;
}

bool linked_span_service(const LinkedFunction& caller, const Method& method,
                         const std::vector<uint8_t>& arguments, LinkedEdge& edge) {
    if (!caller.module || method.flags != 0x0096u || method.calling_convention != 0x10) return false;
    const auto& module = *caller.module;
    const auto type = owner(module, method);
    if (!type) return false;
    Slots sig(module, {method.signature_offset, method.signature_size});
    LinkedEdge resolved;
    constexpr std::string_view ns = "System.Runtime.CompilerServices";
    if (method.name == "CreateSpan" && method.type == "System.Runtime.CompilerServices.RuntimeHelpers") {
        const auto result = caller.function.signature.result;
        const auto tag = result.token;
        if (result.kind != Kind::LinkedU32Span || (tag && tag != 12 && tag != 13) ||
            arguments != std::vector<uint8_t>{0x0a, 1, static_cast<uint8_t>(tag ? tag : 9)} ||
            !caller_shape(caller, {}) || !create_span_shape(module, method, 0, 0)) return false;
        resolved.kind = LinkedKind::CreateSpan;
        resolved.signature = {result, {{Kind::FieldHandle, tag}}, false};
    } else if (method.name == "AsRef" && method.type == "System.Runtime.CompilerServices.Unsafe") {
        // The AsRef(in T) intrinsic has a PlatformNotSupportedException stub.
        // Accept only the declaring !0 in the readonly element constructor.
        if (!caller.borrowed_element_ctor() || caller.borrow->writable() || !valid_span_ctor(caller) ||
            !top_level(module, type, ns, "Unsafe", 0x100181u, "Object") ||
            method.impl_flags != 0x100u || method.parameter_count != 1 ||
            arguments != std::vector<uint8_t>{0x0a, 1, 0x13, 0} ||
            !sig.take({0x10, 1, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0}) || !sig.end()) return false;
        resolved.kind = LinkedKind::AsElementReference;
        resolved.signature = {{Kind::LinkedU32Reference}, {{Kind::LinkedU32Reference}}, false};
    } else if ((method.name == "As" || method.name == "Add") && caller.function.method &&
               caller.function.method->type == "System.Globalization.CharUnicodeInfo" &&
               top_level(module, type, ns, "Unsafe", 0x100181u, "Object")) {
        const auto& source = *caller.function.method;
        LinkedSignature expected;
        if ((source.name != "ToUpper" && source.name != "ToLower") || method.impl_flags != 0x100u ||
            !byte_consumer(module, source, expected) || !valid_linked_internal(caller)) return false;
        const uint8_t tag = expected.result == 3 ? 6 : 7;
        const Type word{Kind::LinkedU32Reference, tag};
        if (method.name == "As") {
            if (method.parameter_count != 1 || arguments != std::vector<uint8_t>{0x0a, 2, 5, tag} ||
                !sig.take({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0}) || !sig.end()) return false;
            resolved.kind = LinkedKind::ReinterpretBytes;
            resolved.signature = {word, {linked_byte_reference}, false};
        } else {
            if (method.parameter_count != 2 || arguments != std::vector<uint8_t>{0x0a, 1, tag} ||
                !sig.take({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}) || !sig.end()) return false;
            resolved.kind = LinkedKind::WordOffset;
            resolved.signature = {word, {word, {sizeof(void*) == 4 ? Kind::I32 : Kind::I64}}, false};
        }
    } else if (method.name == "Add" && method.type == "System.Runtime.CompilerServices.Unsafe") {
        const bool indexer = caller.string_data_reader();
        if (!top_level(module, type, ns, "Unsafe", 0x100181u, "Object") ||
            method.impl_flags != 0x100u || method.parameter_count != 2 ||
            (indexer ? (arguments != std::vector<uint8_t>{0x0a, 1, 3} || !valid_linked_internal(caller))
                     : (arguments != std::vector<uint8_t>{0x0a, 1, 0x13, 0} ||
                        !caller_shape(caller, {Kind::LinkedU32SpanAddress}))) ||
            !sig.take({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18}) || !sig.end()) return false;
        resolved.kind = LinkedKind::AddOffset;
        const Type reference = indexer ? linked_char_reference : Type{Kind::LinkedU32Reference};
        resolved.signature = {reference, {reference, {sizeof(void*) == 4 ? Kind::I32 : Kind::I64}}, false};
    } else if ((method.name == "AddByteOffset" || method.name == "ReadUnaligned") &&
               top_level(module, type, ns, "Unsafe", 0x100181u, "Object")) {
        if (method.impl_flags != 0x100u || !caller.function.method ||
            !linked_byte_reference_caller(module, *caller.function.method) || !valid_linked_internal(caller))
            return false;
        if (method.name == "AddByteOffset") {
            // The bit-table IL uses conv.i and the signed native overload.
            // The Unicode tables continue to require the unsigned overload.
            const uint8_t offset = caller.function.method->type == "System.Numerics.BitOperations" ? 0x18 : 0x19;
            if (method.parameter_count != 2 || arguments != std::vector<uint8_t>{0x0a, 1, 5} ||
                !sig.take({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, offset}) || !sig.end()) return false;
            resolved.kind = LinkedKind::ByteOffset;
            resolved.signature = {linked_byte_reference,
                {linked_byte_reference, {sizeof(void*) == 4 ? Kind::I32 : Kind::I64}}, false};
        } else {
            // The offset tables read UInt16, while the numeric values read
            // Double. Reject a different MethodSpec even at the same width.
            const auto& name = caller.function.method->name;
            const bool real = name == "GetNumericValueNoBoundsCheck";
            if (!real && name != "GetCategoryCasingTableOffsetNoBoundsChecks" &&
                name != "GetNumericGraphemeTableOffsetNoBoundsChecks") return false;
            const uint8_t tag = real ? 0x0d : 7;
            if (method.parameter_count != 1 || arguments != std::vector<uint8_t>{0x0a, 1, tag} ||
                !sig.take({0x10, 1, 1, 0x1e, 0, 0x10, 5}) || !sig.end()) return false;
            resolved.kind = real ? LinkedKind::ReadUnalignedR8 : LinkedKind::ReadUnalignedU2;
            resolved.signature = {{real ? Kind::F64 : Kind::I32}, {linked_byte_reference}, false};
        }
    } else {
        return false;
    }
    resolved.service = &method;
    edge = std::move(resolved);
    return true;
}

bool linked_span_locals(const Module& module, const Method& method, std::vector<Type>& locals) {
    LinkedSignature slots;
    if (byte_consumer(module, method, slots, &locals)) return true;
    if (linked_rune_table_local(method) && linked_rune_signature(module, method, slots)) {
        locals = {linked_byte_span};
        return true;
    }
    const bool date = method.type == "System.DateTime" && method.name == "DateToTicks" &&
        linked_span_signature(module, method, slots);
    if ((method.local_signature >> 24) != 17 || !method.local_count || method.local_count > 65535 ||
        !linked_core_module(module)) return false;
    const auto& t = module.tables;
    const auto row = method.local_signature & rid_mask;
    if (!row || row > t.count(17)) return false;
    Slots sig(module, t.blob(t.get(17, row, 0)));
    if (!sig.take({7}) || sig.number() != method.local_count) return false;
    // Calendar shifts keep year, month and day in three separate Int32
    // cells. Preserve unsigned table indices and the closed uint spans.
    if (method.type == "System.DateTime" && !method.calling_convention &&
        (method.name == "AddMonths" || method.name == "AddYears")) {
        const bool months = method.name == "AddMonths";
        if (method.flags != 0x91 || method.impl_flags || method.has_sections ||
            method.local_count != (months ? 10u : 9u) || !sig.take({8, 8, 8, 8})) return false;
        std::vector<Type> shape(4, Type{Kind::I32});
        const Type word{Kind::I32, 9}, index{Kind::I32}, table{Kind::LinkedU32Span};
        if (months) {
            if (!sig.take({8, 8, 8}) || !span_slot(module, sig) || !sig.take({9, 8})) return false;
            shape.insert(shape.end(), {index, index, index, table, word, index});
        } else {
            if (!sig.take({9, 8, 8}) || !span_slot(module, sig) || !span_slot(module, sig)) return false;
            shape.insert(shape.end(), {word, index, index, table, table});
        }
        if (!sig.end()) return false;
        locals = std::move(shape);
        return true;
    }
    if (method.name == "Round" && method.local_count == 2 &&
        (method.type == "System.Math" || method.type == "System.MathF")) {
        const uint8_t element = method.type == "System.MathF" ? 12 : 13;
        if (!sig.take({element}) || !span_slot(module, sig, element) || !sig.end()) return false;
        locals = {{element == 12 ? Kind::F32 : Kind::F64}, {Kind::LinkedU32Span, element}};
        return true;
    }
    if (!date && !dec_calc(module, owner(module, method))) return false;
    std::vector<Type> projected;
    bool has_span = false;
    for (uint32_t i = 0; i < method.local_count; ++i) {
        if (sig.take({8})) projected.push_back({Kind::I32});
        else if (sig.take({9})) projected.push_back({Kind::I32, 9});
        else if (sig.take({10}) || sig.take({11})) projected.push_back({Kind::I64});
        else if (span_slot(module, sig)) {
            projected.push_back({Kind::LinkedU32Span});
            has_span = true;
        } else {
            return false;
        }
    }
    if (!has_span || !sig.end()) return false;
    locals = std::move(projected);
    return true;
}

}  // namespace novaclr::vm::typed
