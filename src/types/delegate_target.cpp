#include "delegate_target.h"

#include "assignability.h"
#include "layout_table.h"
#include "relation_index.h"

#include <algorithm>

namespace novaclr::types {
namespace {

constexpr std::uint32_t row_mask = 0x00ffffff;
constexpr std::uint32_t static_method = 0x10;
constexpr std::uint32_t virtual_method = 0x40;
constexpr std::uint32_t abstract_method = 0x400;

[[noreturn]] void reject(Error code, const char* reason, Definition source) {
    throw Failure{code, reason, unknown_offset, unknown_offset, source.token, 0, source.image};
}

void validate_runtime_member(const metadata::MethodInfo& info, Definition source, bool constructor) {
    // C# emits public hidebysig, plus specialname/rtspecialname on the
    // constructor and virtual newslot on the runtime invocation methods.
    const auto expected = constructor ? 0x1886u : 0x01c6u;
    const auto signature = metadata::parse_signature(info.signature, metadata::SignatureKind::MethodDef);
    if (info.rva || info.impl_flags != 3 || info.flags != expected ||
        signature.calling_convention != 0x20 || signature.generic_count != 0) {
        reject(Error::BadImage, "Invalid delegate runtime method", source);
    }
}

bool reference_type(InstantiationTable& table, TypeId type) {
    const auto& value = table.type(type);
    if (value.open_definition) return false;
    switch (value.element) {
    case 0: return !table.is_value_type(type);
    case 0x0e: case 0x1c: case 0x1d: return true;
    default: return false;
    }
}

bool passable(InstantiationTable& table, TypeId from, TypeId to) {
    // Reference parameters are contravariant, results covariant. No
    // implicit boxing, numeric widening or byref adaptation takes place.
    return from == to || (reference_type(table, from) && reference_type(table, to) &&
                          compatible(table, from, to));
}

}  // namespace

bool is_delegate_type(InstantiationTable& table, TypeId owner) {
    if (!owner || !table.scope().core_library()) {
        return false;
    }
    const auto& type = table.type(owner);
    return !type.element && type.definition.token &&
           table.base_type(owner) == table.core_type("MulticastDelegate");
}

DelegateShape delegate_shape(InstantiationTable& table, TypeId owner) {
    const auto def = table.type(owner).definition;
    if (!is_delegate_type(table, owner)) {
        reject(Error::BadImage, "Expected an authenticated delegate base", def);
    }
    validate_constraints(table, owner);
    const auto& image = table.scope().image(def.image);
    const auto& tables = image.tables();
    const auto row = def.token & row_mask;
    const auto flags = tables.column(def.token, 0);
    if (!(flags & 0x100) || (flags & (0x18 | 0x20 | 0x80))) {
        reject(Error::BadImage, "Expected a sealed concrete auto-layout delegate", def);
    }
    const auto reject_metadata = [&](std::uint32_t token) {
        reject(Error::Unsupported, "Additional delegate mappings are unsupported", {def.image, token});
    };
    table.relations(def.image).interfaces.visit(row, reject_metadata);
    table.relations(def.image).implementations.visit(row, reject_metadata);
    const bool last = row == tables.rows(2);
    const auto end_fields = last ? tables.rows(4) + 1 : tables.column(def.token + 1, 4);
    if (tables.column(def.token, 4) != end_fields) {
        reject(Error::Unsupported, "Additional delegate storage is unsupported", def);
    }

    DelegateShape result{owner, 0, 0};
    bool begin = false, end = false;
    const auto limit = last ? tables.rows(6) + 1 : tables.column(def.token + 1, 5);
    for (auto i = tables.column(def.token, 5); i < limit; ++i) {
        const auto token = 0x06000000u | i;
        const auto info = image.method(token);
        const Definition source{def.image, token};
        validate_runtime_member(info, source, info.name == ".ctor");
        if (info.name == ".ctor" && !result.constructor) {
            result.constructor = table.declared_method(owner, token);
            const auto& ctor = table.method(result.constructor);
            if (ctor.result != table.primitive(1) || ctor.parameters.size() != 2 ||
                ctor.parameters[0] != table.primitive(0x1c) || ctor.parameters[1] != table.primitive(0x18)) {
                reject(Error::BadImage, "Invalid delegate constructor signature", source);
            }
        } else if (info.name == "Invoke" && !result.invoke) {
            result.invoke = table.declared_method(owner, token);
        } else if (info.name == "BeginInvoke" && !begin) {
            begin = true;
        } else if (info.name == "EndInvoke" && !end) {
            end = true;
        } else {
            reject(Error::BadImage, "Unexpected or duplicate delegate member", source);
        }
    }
    // The optional asynchronous pair grants no permission to invoke it.
    if (!result.constructor || !result.invoke || begin != end) {
        reject(Error::BadImage, "Incomplete delegate metadata", def);
    }
    return result;
}

bool is_delegate_storage_owner(InstantiationTable& table, TypeId owner) {
    const auto core = table.scope().core_library();
    if (!owner || !core || table.type(owner).definition.image != *core) {
        return false;
    }
    return owner == table.core_type("Delegate") || owner == table.core_type("MulticastDelegate");
}

bool reads_invocation_storage(InstantiationTable& table, LayoutTable& layouts,
                              MethodId caller, FieldId field) {
    if (!layouts.belongs_to(table) || !table.scope().core_library()) return false;
    const auto& source = table.method(caller);
    const auto& member = table.field(field);
    const auto core = *table.scope().core_library();
    if (source.definition.image != core || member.definition.image != core ||
        source.owner != member.owner || member.owner != table.core_type("MulticastDelegate") ||
        member.flags != 1 || !table.scope().is_framework(core)) {
        return false;
    }
    const auto fields = table.instance_fields(member.owner);
    if (std::find(fields.begin(), fields.end(), field) == fields.end()) return false;
    const auto& rows = table.scope().image(core).tables();
    const auto name = rows.string(rows.column(member.definition.token, 1));
    const auto signature = rows.blob(rows.column(member.definition.token, 2));
    const bool list = name == "_invocationList";
    const auto element = static_cast<std::uint8_t>(list ? 0x1c : 0x18);
    if ((!list && name != "_invocationCount") || signature.size != 2 ||
        signature.data[0] != 6 || signature.data[1] != element || member.value != table.primitive(element)) {
        return false;
    }
    // This is an inherited slot on an abstract base. field_offset verifies
    // its membership without granting allocation of the base itself.
    const auto& storage = layouts.storage(member.value);
    const auto offset = layouts.field_offset(field);
    const auto width = storage.target().pointer_bytes;
    if (!width || offset % width || storage.size_bytes() != width) return false;
    const auto& roots = storage.reference_offsets();
    return list ? storage.kind() == StorageKind::Reference && roots.size() == 1 && roots.front() == 0
                : storage.kind() == StorageKind::NativeInt && roots.empty();
}

DelegateLayout delegate_layout(InstantiationTable& table, LayoutTable& layouts, TypeId owner) {
    if (!layouts.belongs_to(table)) {
        throw Failure{Error::BadArgument, "Foreign delegate layout table"};
    }
    const auto shape = delegate_shape(table, owner);
    const auto base = table.core_type("Delegate");
    const auto def = table.type(base).definition;
    if (table.base_type(table.base_type(owner)) != base) {
        reject(Error::BadImage, "Invalid delegate storage inheritance", def);
    }
    const auto& tables = table.scope().image(def.image).tables();
    FieldId receiver = 0, method = 0, auxiliary = 0;
    for (const auto id : table.instance_fields(base)) {
        const auto& field = table.field(id);
        const auto name = tables.string(tables.column(field.definition.token, 1));
        if (name == "_target" && field.value == table.primitive(0x1c) && !receiver) {
            receiver = id;
        } else if (name == "_methodPtr" && field.value == table.primitive(0x18) && !method) {
            method = id;
        } else if (name == "_methodPtrAux" && field.value == table.primitive(0x18) && !auxiliary) {
            auxiliary = id;
        } else if (name == "_target" || name == "_methodPtr" || name == "_methodPtrAux") {
            reject(Error::BadImage, "Unexpected delegate field", field.definition);
        }
    }
    FieldId list = 0, count = 0;
    for (const auto id : table.instance_fields(table.base_type(owner))) {
        const auto& field = table.field(id);
        const auto name = tables.string(tables.column(field.definition.token, 1));
        if (name == "_invocationList" && field.value == table.primitive(0x1c) && !list) {
            list = id;
        } else if (name == "_invocationCount" && field.value == table.primitive(0x18) && !count) {
            count = id;
        } else if (name == "_invocationList" || name == "_invocationCount") {
            reject(Error::BadImage, "Unexpected invocation list field", field.definition);
        }
    }
    if (!receiver || !method || !auxiliary || !list || !count) {
        reject(Error::Unsupported, "Missing delegate storage", def);
    }
    const auto& layout = layouts.object_data(owner);
    const auto receiver_offset = layouts.field_offset(receiver);
    const auto method_offset = layouts.field_offset(method);
    const auto auxiliary_offset = layouts.field_offset(auxiliary);
    const auto list_offset = layouts.field_offset(list);
    const auto count_offset = layouts.field_offset(count);
    const auto width = layout.target().pointer_bytes;
    const auto& roots = layout.reference_offsets();
    const auto numeric_slot = [&](auto start) {
        return start % width == 0 && start <= layout.size_bytes() && layout.size_bytes() - start >= width &&
               std::none_of(roots.begin(), roots.end(), [&](auto offset) {
                   return offset < start + width && start < offset + width;
               });
    };
    if (width < sizeof(MethodId) || !numeric_slot(method_offset) || !numeric_slot(auxiliary_offset) ||
        !numeric_slot(count_offset) || method_offset == count_offset ||
        method_offset == auxiliary_offset || auxiliary_offset == count_offset ||
        receiver_offset == list_offset ||
        !std::binary_search(roots.begin(), roots.end(), receiver_offset) ||
        !std::binary_search(roots.begin(), roots.end(), list_offset)) {
        reject(Error::Unsupported, "Invalid delegate storage layout", def);
    }
    return {shape, receiver_offset, method_offset, auxiliary_offset, list_offset, count_offset};
}

void validate_delegate_layout(InstantiationTable& table, LayoutTable& layouts, TypeId owner) {
    delegate_layout(table, layouts, owner);
}

DelegateBinding delegate_binding(InstantiationTable& table, const DelegateShape& shape,
                                 MethodId declaration, TypeId receiver, bool virtual_lookup) {
    const auto& invoke = table.method(shape.invoke);
    const auto& target = table.method(declaration);
    if (invoke.owner != shape.owner || table.method(shape.constructor).owner != shape.owner) {
        reject(Error::BadImage, "Inconsistent delegate identity", invoke.definition);
    }
    validate_method_constraints(table, declaration);
    const auto def = target.definition;
    const auto info = table.scope().image(def.image).method(def.token);
    if (info.name == ".ctor" || info.name == ".cctor" ||
        (virtual_lookup && !(target.flags & virtual_method)) ||
        (!virtual_lookup && (target.flags & abstract_method))) {
        reject(Error::BadImage, "Invalid delegate method load", def);
    }
    std::size_t parameter = 0, argument = 0;
    DelegateBinding kind;
    if (target.flags & static_method) {
        if (virtual_lookup) reject(Error::BadImage, "Static delegate requires direct load", def);
        if (target.parameters.size() == invoke.parameters.size() + 1) {
            const auto first = target.parameters.front();
            if (!reference_type(table, first)) {
                reject(receiver ? Error::Unsupported : Error::BadImage, "Expected a bound reference", def);
            }
            if (receiver && !passable(table, receiver, first)) {
                reject(Error::Unsupported, "Incompatible bound first argument", def);
            }
            kind = DelegateBinding::ClosedStatic;
            ++parameter;
        } else {
            if (receiver) reject(Error::Unsupported, "Unexpected static receiver", def);
            kind = DelegateBinding::OpenStatic;
        }
    } else if (!receiver && !virtual_lookup && invoke.parameters.size() == target.parameters.size() + 1) {
        // Open virtual calls require selection at Invoke, not a captured slot.
        if ((target.flags & virtual_method) || !reference_type(table, target.owner) ||
            !passable(table, invoke.parameters.front(), target.owner)) {
            reject(Error::Unsupported, "Unsupported open instance receiver", def);
        }
        kind = DelegateBinding::OpenInstance;
        ++argument;
    } else {
        if (!receiver || !reference_type(table, target.owner) || !passable(table, receiver, target.owner)) {
            reject(Error::Unsupported, "Expected a compatible closed reference receiver", def);
        }
        kind = DelegateBinding::ClosedInstance;
    }
    if (target.parameters.size() - parameter != invoke.parameters.size() - argument) {
        reject(Error::BadImage, "Delegate target parameter count mismatch", def);
    }
    for (; parameter < target.parameters.size(); ++parameter, ++argument) {
        if (!passable(table, invoke.parameters[argument], target.parameters[parameter])) {
            reject(Error::Unsupported, "Incompatible delegate argument", def);
        }
    }
    if ((target.read_only_index && !invoke.read_only_index) || !passable(table, target.result, invoke.result)) {
        reject(Error::Unsupported, "Incompatible delegate result", def);
    }
    return kind;
}

void validate_delegate_target(InstantiationTable& table, const DelegateShape& shape,
                              MethodId declaration, TypeId receiver, bool virtual_lookup) {
    (void)delegate_binding(table, shape, declaration, receiver, virtual_lookup);
}

}  // namespace novaclr::types
