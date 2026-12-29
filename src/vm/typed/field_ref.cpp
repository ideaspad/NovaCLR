#include "vm/typed/field_ref.h"

#include "metadata/type_spec.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/literal_catalog.h"
#include "vm/typed/storage.h"
#include "vm/typed/type_identity.h"

namespace novaclr::vm::typed {
namespace {

[[noreturn]] void managed(const char* name) {
    throw StorageError{6, name};
}

void charge(size_t& remaining, size_t count) {
    if (count > remaining) throw StorageError{7, "field reference budget"};
    remaining -= count;
}

// Metadata names are UTF-8. Compare ordinally, without replacing an isolated
// UTF-16 surrogate with a different character that could name a real field.
std::string metadata_name(std::u16string_view name) {
    std::string result;
    for (size_t i = 0; i < name.size(); ++i) {
        uint32_t c = name[i];
        if (c >= 0xd800 && c <= 0xdfff) {
            if (c >= 0xdc00 || ++i == name.size() || name[i] < 0xdc00 || name[i] > 0xdfff) return {};
            c = 0x10000 + ((c - 0xd800) << 10) + (name[i] - 0xdc00);
        }
        if (c < 0x80) {
            result.push_back(static_cast<char>(c));
            continue;
        }
        if (c < 0x800) {
            result.push_back(static_cast<char>(0xc0 | (c >> 6)));
        } else {
            if (c < 0x10000) {
                result.push_back(static_cast<char>(0xe0 | (c >> 12)));
            } else {
                result.push_back(static_cast<char>(0xf0 | (c >> 18)));
                result.push_back(static_cast<char>(0x80 | ((c >> 12) & 63)));
            }
            result.push_back(static_cast<char>(0x80 | ((c >> 6) & 63)));
        }
        result.push_back(static_cast<char>(0x80 | (c & 63)));
    }
    return result;
}

void charge_string(size_t& remaining, size_t units) {
    if (units > remaining / 2) throw metadata::ParseError{7, 0, "field string budget"};
    remaining -= units * 2;
}

bool reference_type(const metadata::TypeNode& type) {
    using Element = metadata::ElementType;
    switch (type.kind) {
    case Element::String: case Element::Object: case Element::Class:
    case Element::Array: case Element::SzArray: return true;
    case Element::GenericInst:
        return !type.children.empty() && type.children.front().kind == Element::Class;
    default: return false;
    }
}

// Constant.Type gives the underlying primitive, even when a field is
// declared as an enum. Preserve the primitive's exact box tag.
std::pair<Kind, uint64_t> constant_value(const Module& module, uint32_t field, uint32_t row,
                                         std::u16string* text, uint32_t& enum_type_token, size_t& remaining) {
    const auto& t = module.tables;
    const auto tag = t.get(11, row, 0);
    if ((tag < 2 || tag > 13) && tag != 0x0e && tag != 0x12) return {Kind::Void, 0};
    constexpr Kind kinds[]{Kind::Boolean, Kind::Character, Kind::I8, Kind::U8, Kind::I16,
                           Kind::U16, Kind::I32, Kind::U32, Kind::I64, Kind::U64, Kind::F32, Kind::F64};
    constexpr size_t widths[]{1, 2, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
    const auto blob = t.blob(t.get(11, row, 2));
    const auto signature = t.blob(t.get(4, field, 2));
    const auto* bytes = module.image.bytes.data();
    if (signature.size < 2 || bytes[signature.offset] != 6) {
        throw metadata::ParseError{3, blob.offset, "invalid field constant"};
    }
    const auto* sig = bytes + signature.offset;
    const auto* data = bytes + blob.offset;
    if (tag == 0x0e) {
        if (signature.size != 2 || sig[1] != tag || (blob.size & 1u)) {
            throw metadata::ParseError{3, blob.offset, "invalid string constant"};
        }
        // The Constant table holds UTF-16LE code units with no #US flag
        // byte. Preserve embedded NULs and unpaired surrogates verbatim.
        charge_string(remaining, blob.size / 2);
        if (text) {
            text->reserve(blob.size / 2);
            for (size_t i = 0; i < blob.size; i += 2) {
                text->push_back(static_cast<char16_t>(data[i] | (data[i + 1] << 8)));
            }
        }
        return {Kind::String, 0};
    }
    if (tag == 0x12) {
        const auto type = metadata::decode_type_spec(sig + 1, signature.size - 1, signature.offset + 1,
            {t.count(2), t.count(1), 0, 0});
        if (!reference_type(type) || blob.size != 4 || data[0] || data[1] || data[2] || data[3]) {
            throw metadata::ParseError{3, blob.offset, "invalid null constant"};
        }
        return {Kind::Null, 0};
    }
    if (blob.size != widths[tag - 2]) {
        throw metadata::ParseError{3, blob.offset, "invalid field constant size"};
    }
    if (sig[1] == 0x11) {
        const auto type = metadata::decode_type_spec(sig + 1, signature.size - 1, signature.offset + 1,
            {t.count(2), t.count(1), 0, 0});
        Kind underlying = Kind::I32;
        if ((type.type_token >> 24) == 1) {
            // A local const can have a framework enum declaration. Validate
            // even unnamed combinations against its actual underlying type.
            LiteralKind kind;
            if (!literal_enum_kind(module, type.type_token, kind)) return {Kind::Void, 0};
            underlying = literal_result(kind).kind;
        } else if (!enum_type(module, type.type_token)) {
            return {Kind::Void, 0};
        }
        if (kinds[tag - 2] != underlying) {
            throw metadata::ParseError{3, blob.offset, "enum constant type mismatch"};
        }
        enum_type_token = type.type_token;
    } else if (signature.size != 2 || sig[1] != tag) {
        throw metadata::ParseError{3, blob.offset, "field constant type mismatch"};
    }
    uint64_t bits = 0;
    for (size_t i = 0; i < blob.size; ++i) bits |= uint64_t{data[i]} << (i * 8);
    return {kinds[tag - 2], bits};
}

void prepare_constants(const Module& module, Plan& plan, size_t& remaining) {
    const auto& t = module.tables;
    for (uint32_t row = 1; row <= t.count(11); ++row) {
        const auto parent = t.get(11, row, 1);
        if (parent & 3u) continue; // Param and Property are not FieldDefs.
        const auto field = parent >> 2;
        const auto token = 0x04000000u | field;
        const auto owner = module.owners.find(token);
        if (owner == module.owners.end() || !plan.field_names.count({owner->second, token})) continue;
        const auto flags = t.get(4, field, 0);
        if (!(flags & 0x40u)) continue;
        if ((flags & 0x8030u) != 0x8010u || plan.field_constants.count(token)) {
            throw metadata::ParseError{3, t.offset(11, row, 1), "invalid literal declaration"};
        }
        std::u16string text;
        uint32_t enum_type_token = 0;
        const auto value = constant_value(module, field, row, &text, enum_type_token, remaining);
        plan.field_constants.emplace(token, value);
        if (enum_type_token) {
            plan.field_enum_types.emplace(token, enum_type_token);
            // A local literal may be the only use of its framework enum. In
            // that case no ldtoken registered the TypeRef for FieldInfo.
            // constant_value already checked the catalog identity and width.
            if ((enum_type_token >> 24) == 1u) {
                if (!plan.literal_type_names.count(enum_type_token)) {
                    plan.literal_type_names.emplace(enum_type_token, literal_type_identity(module, enum_type_token));
                }
                plan.enum_underlying.emplace(enum_type_token, value.first);
            }
        }
        if (value.first == Kind::String) plan.field_strings.emplace(token, std::move(text));
    }
    uint32_t next = 0xf9000000u; // disjoint from FieldDef tokens
    std::map<uint32_t, uint32_t> enum_tokens;
    for (const auto type : plan.literal_types) {
        const auto identity = literal_enum_identity(module, type);
        if (identity) enum_tokens.emplace(identity, type);
    }
    for (const auto type : plan.literal_types) {
        std::vector<LiteralField> fields;
        if (!literal_fields(module, type, fields)) {
            throw metadata::ParseError{3, 0, "invalid literal type"};
        }
        LiteralKind underlying;
        const bool is_enum = literal_enum_kind(module, type, underlying);
        for (const auto& field : fields) {
            if (field.name.size() + 64 > remaining) throw metadata::ParseError{7, 0, "public field budget"};
            remaining -= field.name.size() + 64;
            const auto token = ++next;
            // GetRawConstantValue boxes the exact underlying primitive. A
            // null literal still has a String signature for field resolution.
            const auto kind = field.kind == LiteralKind::Null ? Kind::Null : literal_result(field.kind).kind;
            if (kind == Kind::String) {
                charge_string(remaining, field.text.size());
                plan.field_strings.emplace(token, field.text);
            } else if (kind != Kind::Null && kind != Kind::I64 && kind != Kind::U64 &&
                       kind != Kind::F32 && kind != Kind::F64 && !boxable(kind)) {
                throw metadata::ParseError{5, 0, "unsupported literal kind"};
            }
            plan.field_names.emplace(std::make_pair(type, token), field.name);
            plan.field_constants.emplace(token, std::make_pair(kind, field.bits));
            plan.field_attributes.emplace(token, field.attributes);
            if (is_enum) plan.field_enum_types.emplace(token, type);
            if (field.enum_identity) {
                // No TypeRef is required for GetValue(null). Keep a distinct
                // catalog ID for equality if the IL does not name this enum.
                const auto ref = enum_tokens.find(field.enum_identity);
                if (ref == enum_tokens.end()) {
                    plan.literal_type_names.try_emplace(field.enum_identity, field.enum_name, true, true);
                }
                plan.field_enum_types.emplace(token, ref == enum_tokens.end() ? field.enum_identity : ref->second);
            }
        }
    }
}

}  // namespace

Kind primitive_literal_kind(const Module& module, uint32_t definition) {
    const auto& t = module.tables;
    const auto field = definition & 0xffffffu;
    if (definition >> 24 != 4 || !field || field > t.count(4) || t.get(4, field, 0) != 0x8056u)
        throw metadata::ParseError{3, 0, "invalid public literal declaration"};
    const auto sig = t.blob(t.get(4, field, 2));
    const auto* bytes = module.image.bytes.data() + sig.offset;
    if (sig.size != 2 || bytes[0] != 6 || bytes[1] < 2 || bytes[1] > 14)
        throw metadata::ParseError{5, sig.offset, "unsupported literal signature"};
    uint32_t match = 0;
    if (t.count(11) > (1u << 20)) throw metadata::ParseError{7, sig.offset, "literal table budget"};
    for (uint32_t row = 1; row <= t.count(11); ++row) {
        if (t.get(11, row, 1) != (field << 2)) continue;
        if (match) throw metadata::ParseError{3, t.offset(11, row, 1), "duplicate field constant"};
        match = row;
    }
    if (!match) throw metadata::ParseError{3, sig.offset, "missing field constant"};
    size_t remaining = 1u << 24;
    uint32_t enum_type = 0;
    const auto kind = constant_value(module, field, match, nullptr, enum_type, remaining).first;
    if (kind == Kind::Void || enum_type)
        throw metadata::ParseError{3, t.offset(11, match, 0), "invalid primitive field constant"};
    // A null string literal still has a String signature on the IL stack.
    return kind == Kind::Null ? Kind::String : kind;
}

bool bind_field_ref(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity) return false;
    auto shape = request.shape;
    if (request.runtime_owner("FieldInfo", "System.Reflection")) {
        using Detail = FieldDetail;
        const auto detail = [&](Detail op, Type output, std::initializer_list<Type> inputs) {
            result = {{output, inputs, true}, {Kind::FieldInfo}, request.token,
                      Builtin::FieldDetails, static_cast<uint32_t>(op)};
            return true;
        };
        if (shape.end({0x20, 0, 2})) {
            if (request.name == "get_IsLiteral") return detail(Detail::IsLiteral, {Kind::I32}, {});
            if (request.name == "get_IsStatic") return detail(Detail::IsStatic, {Kind::I32}, {});
            if (request.name == "get_IsInitOnly") return detail(Detail::IsInitOnly, {Kind::I32}, {});
        }
        if (request.name == "get_Attributes" && shape.take({0x20, 0, 0x11}) &&
            shape.runtime("FieldAttributes", "System.Reflection") && shape.end()) {
            return detail(Detail::Attributes, {Kind::I32}, {});
        }
        if (request.name == "GetValue" && shape.end({0x20, 1, 0x1c, 0x1c})) {
            return detail(Detail::GetValue, {Kind::Object}, {{Kind::Object}});
        }
    }
    if (request.name == "GetRawConstantValue" && request.runtime_owner("FieldInfo", "System.Reflection") &&
        shape.end({0x20, 0, 0x1c})) {
        result = {{{Kind::Object}, {}, true}, {Kind::FieldInfo}, request.token, Builtin::FieldRawConstant};
        return true;
    }
    if (request.name == "GetField" && request.runtime_owner("Type") &&
        shape.take({0x20, 1, 0x12}) && shape.runtime("FieldInfo", "System.Reflection") &&
        shape.end({0x0e})) {
        result = {{{Kind::FieldInfo}, {{Kind::String}}, true}, {Kind::RuntimeType},
                  request.token, Builtin::TypeGetField};
        return true;
    }
    if (request.name == "MakeTypedReference" && request.runtime_owner("TypedReference") &&
        shape.take({0, 2, 0x16, 0x1c, 0x1d, 0x12}) &&
        shape.runtime("FieldInfo", "System.Reflection") && shape.end()) {
        result = {{{Kind::TypedRef}, {{Kind::Object}, {Kind::FieldInfoArray}}, false}, {},
                  request.token, Builtin::MakeTypedReference};
        return true;
    }
    return false;
}

int32_t field_detail(const Plan& plan, uint32_t token, FieldDetail detail) {
    const auto field = plan.field_attributes.find(token);
    if (field == plan.field_attributes.end()) throw StorageError{3, "invalid field metadata"};
    return field_attributes(field->second, detail);
}

int32_t field_attributes(uint32_t flags, FieldDetail detail) {
    switch (detail) {
    case FieldDetail::IsLiteral: return (flags & 0x40u) != 0;
    case FieldDetail::IsStatic: return (flags & 0x10u) != 0;
    case FieldDetail::IsInitOnly: return (flags & 0x20u) != 0;
    case FieldDetail::Attributes: return static_cast<int32_t>(flags);
    default: throw StorageError{3, "invalid field attribute query"};
    }
}

void prepare_field_refs(const Module& module, Plan& plan) {
    // A field discovered by name need not be mentioned by any ldfld or stfld.
    // Build its slot before Storage freezes the layout of the first instance.
    size_t remaining = 4u << 20;
    for (const auto& entry : module.owners) {
        const auto token = entry.first;
        const auto owner = entry.second;
        if ((token >> 24) != 4) continue;
        const uint32_t row = token & 0xffffffu;
        // Reflection can expose non-public fields and fields on constructed
        // owners. Keep field_names public-only for TypedReference/FieldRefs,
        // while projecting non-public non-literal local slots for FieldInfo.
        const auto flags = module.tables.get(4, row, 0);
        if (module.classes.at(owner).generic || (flags & 7u) != 6u) {
            if (remaining < 64) throw metadata::ParseError{7, 0, "field attribute budget"};
            remaining -= 64;
            plan.field_attributes.emplace(token, flags);
            if (!module.classes.at(owner).generic && !(flags & 0x40u)) {
                try {
                    const auto field = module.field(token);
                    if (field.type.kind != Kind::Struct || module.classes.at(owner).value_type) {
                        plan.fields.emplace(token, field);
                    }
                } catch (const metadata::ParseError& error) {
                    if (error.status != 5) throw;
                }
            }
            continue;
        }
        const auto name = module.tables.string(module.tables.get(4, row, 1));
        if (name.size() + 64 > remaining) throw metadata::ParseError{7, 0, "public field budget"};
        remaining -= name.size() + 64;
        plan.field_names.emplace(std::make_pair(owner, token), name);
        plan.field_attributes.emplace(token, module.tables.get(4, row, 0));
        // Literals have no storage, and cannot be the target of a managed address.
        if (module.tables.get(4, row, 0) & 0x40u) continue;
        try {
            const auto field = module.field(token);
            if (field.type.kind == Kind::Struct && !module.classes.at(owner).value_type) continue;
            plan.fields.emplace(token, field);
        } catch (const metadata::ParseError& error) {
            if (error.status != 5) throw;
            // Keep the declaration visible, but reject unsupported address creation.
        }
    }
    prepare_constants(module, plan, remaining);
}

uint32_t FieldRefs::array(int32_t count) {
    if (count < 0) managed("System.OverflowException");
    charge(remaining_, static_cast<size_t>(count) + 8);
    arrays_.emplace_back(static_cast<size_t>(count), 0);
    return static_cast<uint32_t>(arrays_.size());
}

const std::vector<uint32_t>& FieldRefs::elements(uint32_t id) const {
    if (!id) managed("System.NullReferenceException");
    if (id > arrays_.size()) throw StorageError{3, "invalid field array"};
    return arrays_[id - 1];
}

int32_t FieldRefs::length(uint32_t id) const {
    return static_cast<int32_t>(elements(id).size());
}

uint32_t FieldRefs::get(uint32_t id, int32_t index) const {
    const auto& array = elements(id);
    if (static_cast<uint32_t>(index) >= array.size()) managed("System.IndexOutOfRangeException");
    return array[static_cast<size_t>(index)];
}

void FieldRefs::set(uint32_t id, int32_t index, uint32_t token) {
    const auto& array = elements(id);
    if (static_cast<uint32_t>(index) >= array.size()) managed("System.IndexOutOfRangeException");
    arrays_[id - 1][static_cast<size_t>(index)] = token;
}

uint32_t FieldRefs::lookup(const Plan& plan, uint32_t type, std::u16string_view name) {
    // Int32 has a canonical handle also produced by refanytype. Resolve
    // it back to the module's TypeRef only for a field-name lookup.
    if (type == static_cast<uint32_t>(Kind::I32)) {
        for (const auto token : plan.literal_types) {
            charge(work_, 1);
            if (plan.types.at(token) == Type{Kind::I32}) {
                type = token;
                break;
            }
        }
    }
    if (!plan.classes.count(type) && !plan.literal_types.count(type)) {
        throw StorageError{5, "unsupported field lookup type"};
    }
    charge(work_, name.size());
    const auto key = metadata_name(name);
    if (key.empty()) return 0;
    const auto original = type;
    while (plan.classes.count(type) || plan.literal_types.count(type)) {
        charge(work_, 1);
        uint32_t match = 0;
        auto it = plan.field_names.lower_bound({type, 0});
        for (; it != plan.field_names.end() && it->first.first == type; ++it) {
            charge(work_, 1 + it->second.size());
            if (it->second != key) continue;
            const auto token = it->first.second;
            if (plan.field_constants.count(token)) {
                if (type != original) continue;
            } else {
                const auto field = plan.fields.find(token);
                if (field == plan.fields.end()) throw StorageError{5, "unsupported reflected field type"};
                if (field->second.is_static && type != original) continue;
            }
            if (match) managed("System.Reflection.AmbiguousMatchException");
            match = token;
        }
        if (match || plan.literal_types.count(type)) return match;
        type = plan.classes.at(type).base;
    }
    return 0;
}

void FieldRefs::validate(const Plan& plan, uint32_t target, uint32_t id) {
    if (!id) managed("System.ArgumentNullException");
    const auto& path = elements(id);
    if (path.empty()) managed("System.ArgumentException");
    for (size_t i = 0; i < path.size(); ++i) {
        charge(work_, 1);
        const auto token = path[i];
        if (!token) managed("System.ArgumentException");
        if (plan.field_constants.count(token)) managed("System.ArgumentException");
        const auto slot = plan.fields.find(token);
        if (slot == plan.fields.end() || !plan.field_names.count({slot->second.owner, token}))
            throw StorageError{5, "reflected field has no public storage projection"};
        const auto& field = slot->second;
        if (field.is_static) managed("System.ArgumentException");
        while (target != field.owner) {
            charge(work_, 1);
            const auto owner = plan.classes.find(target);
            if (owner == plan.classes.end()) managed("System.MissingMemberException");
            target = owner->second.base;
        }
        if (i + 1 == path.size()) {
            if (field.type != Type{Kind::I32}) throw StorageError{5, "typed reference requires Int32 field"};
        } else {
            if (field.type.kind != Kind::Struct) managed("System.MissingMemberException");
            target = field.type.token;
        }
    }
}

}  // namespace novaclr::vm::typed
