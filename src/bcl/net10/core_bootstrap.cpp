#include "core_bootstrap.h"

#include "metadata/cli_signature.h"

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>

namespace novaclr::bcl {
namespace {

using U32 = std::uint32_t;
using types::InstantiationTable;
using types::TypeId;

struct Declaration {
    std::string_view name;
    CoreType parent;
    std::uint8_t element;
    U32 implicit_hresult;
};

// These are declaration dependencies in the signed-off implementation pack,
// not token assignments. The HResults are the constants of the corresponding
// framework exception constructors. A zero grants no implicit throw service.
constexpr Declaration declarations[] = {
    {"Object", CoreType::Count, 0x1c, 0},
    {"ValueType", CoreType::Object, 0, 0},
    {"Enum", CoreType::ValueType, 0, 0},
    {"Array", CoreType::Object, 0, 0},
    {"Int32", CoreType::ValueType, 0x08, 0},
    {"IntPtr", CoreType::ValueType, 0x18, 0},
    {"String", CoreType::Object, 0x0e, 0},
    {"Exception", CoreType::Object, 0, 0},
    {"SystemException", CoreType::Exception, 0, 0},
    {"ArithmeticException", CoreType::SystemException, 0, 0},
    {"OverflowException", CoreType::ArithmeticException, 0, 0x80131516},
    {"DivideByZeroException", CoreType::ArithmeticException, 0, 0x80020012},
    {"NullReferenceException", CoreType::SystemException, 0, 0x80004003},
    {"IndexOutOfRangeException", CoreType::SystemException, 0, 0x80131508},
    {"ArrayTypeMismatchException", CoreType::SystemException, 0, 0x80131503},
    {"InvalidCastException", CoreType::SystemException, 0, 0x80004002},
    {"TypeInitializationException", CoreType::SystemException, 0, 0},
    {"Threading.SynchronizationLockException", CoreType::SystemException, 0, 0x80131518},
};
static_assert(std::size(declarations) == static_cast<unsigned>(CoreType::Count));

[[noreturn]] void mismatch(const char* reason, U32 token) {
    throw Failure{Error::Unsupported, reason, unknown_offset, unknown_offset, token};
}

types::FieldId require_field(InstantiationTable& instances, TypeId owner, std::string_view name,
                             std::uint8_t element, U32 flags, TypeId nominal = 0) {
    const auto definition = instances.type(owner).definition;
    const auto& tables = instances.scope().image(definition.image).tables();
    const auto fields = (flags & 0x10) ? instances.static_fields(owner) : instances.instance_fields(owner);
    types::FieldId match = 0;
    for (const auto id : fields) {
        const auto& field = instances.field(id);
        const auto token = field.definition.token;
        if (tables.string(tables.column(token, 1)) != name) continue;
        const auto signature = metadata::parse_signature(tables.blob(tables.column(token, 2)),
                                                         metadata::SignatureKind::Field);
        const auto& value = signature.return_type;
        const auto expected = nominal ? nominal : instances.primitive(element);
        if (match || field.owner != owner || field.definition.image != definition.image ||
            field.flags != flags || field.value != expected || value.element != element ||
            !value.modifiers.empty() || (nominal && value.token != instances.type(nominal).definition.token)) {
            mismatch("CoreLib field protocol mismatch", token);
        }
        match = id;
    }
    if (!match) mismatch("Required CoreLib field missing", definition.token);
    return match;
}

types::MethodId require_object_ctor(InstantiationTable& instances, TypeId object) {
    const auto definition = instances.type(object).definition;
    const auto& image = instances.scope().image(definition.image);
    const auto& tables = image.tables();
    const auto first = tables.column(definition.token, 5);
    const auto last = (definition.token & 0x00ffffff) == tables.rows(2) ?
        tables.rows(6) + 1 : tables.column(definition.token + 1, 5);
    types::MethodId selected = 0;
    for (U32 row = first; row < last; ++row) {
        const auto token = 0x06000000u | row;
        const auto method = image.method(token);
        if (method.name != ".ctor" || method.parameter_count != 0) continue;
        const auto sig = method.signature;
        if (selected || method.owner != definition.token || method.flags != 0x1886 ||
            (method.impl_flags & 7) || !method.rva || sig.size != 3 ||
            sig.data[0] != 0x20 || sig.data[1] != 0 || sig.data[2] != 1) {
            mismatch("Invalid Object constructor declaration", token);
        }
        // No intrinsic replacement: the ordinary verifier still owns the IL.
        const auto body = image.body(token);
        if (body.has_eh || body.local_signature || body.il.size != 1 || body.il.data[0] != 0x2a) {
            mismatch("Unexpected Object constructor body", token);
        }
        selected = instances.declared_method(object, token);
    }
    if (!selected) mismatch("Missing Object constructor", definition.token);
    return selected;
}

}  // namespace

CoreBootstrap::CoreBootstrap(InstantiationTable& instances) {
    const auto& scope = instances.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        throw Failure{Error::ResolutionFailed, "CoreLib requires an authenticated framework image"};
    }
    const auto& image = scope.image(*core);
    const auto& tables = image.tables();
    if (image.assembly_name() != "System.Private.CoreLib" || image.is_reference_assembly()) {
        throw Failure{Error::ResolutionFailed, "Expected CoreLib implementation image"};
    }
    // No module initializer is required to activate this package. Never infer
    // that a user module or other accepted package has the same property.
    if (instances.initializer(instances.module_type(*core))) {
        mismatch("CoreLib requires module initialization before activation", 0x02000001);
    }
    for (U32 i = 0; i < types_.size(); ++i) {
        const auto& entry = declarations[i];
        TypeId id;
        const auto dot = entry.name.rfind('.');
        if (dot == std::string_view::npos) {
            id = instances.core_type(entry.name);
        } else {
            const auto ns = std::string("System.") + std::string(entry.name.substr(0, dot));
            const auto def = scope.find_type(*core, ns, entry.name.substr(dot + 1));
            if (def.image != *core) mismatch("Unexpected framework type redirect", def.token);
            id = instances.bind_type_in(instances.module_type(*core), def.token);
        }
        const auto& info = instances.type(id);
        const auto token = info.definition.token;
        const auto parent = entry.parent == CoreType::Count ? 0 : type(entry.parent);
        if (info.definition.image != *core || !info.arguments.empty() || info.element != entry.element ||
            (entry.element && instances.primitive(entry.element) != id) ||
            instances.base_type(id) != parent || (tables.column(token, 0) & 0x27) != 1) {
            mismatch("Unexpected CoreLib type declaration", token);
        }
        // BeforeFieldInit permits delaying Enum's initializer here. This plan
        // reads no static field. Normal static field accesses still require it.
        if (instances.initializer(id) && !(tables.column(token, 0) & 0x00100000)) {
            mismatch("CoreLib activation needs a precise type initializer", token);
        }
        types_[i] = id;
    }
    require_field(instances, type(CoreType::Int32), "m_value", 0x08, 0x21);
    require_field(instances, type(CoreType::IntPtr), "_value", 0x18, 0x21);
    require_field(instances, type(CoreType::String), "_stringLength", 0x08, 0xa1);
    require_field(instances, type(CoreType::String), "_firstChar", 0x03, 0x81);
    empty_string_ = require_field(instances, type(CoreType::String), "Empty", 0x0e, 0x36);
    hresult_ = require_field(instances, type(CoreType::Exception), "_HResult", 0x08, 0x01);
    xcode_ = require_field(instances, type(CoreType::Exception), "_xcode", 0x08, 0x21);
    type_name_ = require_field(instances, type(CoreType::TypeInitializationException),
                               "_typeName", 0x0e, 0x21);
    inner_exception_ = require_field(instances, type(CoreType::Exception), "_innerException",
                                     0x12, 0x21, type(CoreType::Exception));
    constructor_ = require_object_ctor(instances, type(CoreType::Object));
}

RuntimeTypeIdentity CoreBootstrap::runtime_identity(InstantiationTable& instances) {
    const auto& scope = instances.scope();
    const auto core = scope.core_library();
    if (!core || !scope.is_framework(*core)) {
        throw Failure{Error::ResolutionFailed, "Runtime types require an authenticated implementation"};
    }
    const auto& rows = scope.image(*core).tables();
    const auto reflection_type = [&](std::string_view name) {
        const auto def = scope.find_type(*core, "System.Reflection", name);
        if (def.image != *core) mismatch("Unexpected reflection type redirect", def.token);
        return instances.bind_type_in(instances.module_type(*core), def.token);
    };
    const auto runtime = instances.core_type("RuntimeType");
    const auto handle = instances.core_type("RuntimeTypeHandle");
    const auto assembly = reflection_type("RuntimeAssembly");
    const auto check = [&](TypeId id, TypeId parent, bool value) {
        const auto& type = instances.type(id);
        const auto def = type.definition;
        if (def.image != *core || !type.arguments.empty() || !def.token ||
            (rows.column(def.token, 0) & 0x120) != 0x100 ||
            instances.base_type(id) != parent || instances.is_value_type(id) != value) {
            mismatch("Unexpected runtime identity type", def.token);
        }
    };
    check(runtime, reflection_type("TypeInfo"), false);
    check(handle, instances.core_type("ValueType"), true);
    check(assembly, reflection_type("Assembly"), false);
    if (instances.instance_fields(handle).size() != 1) {
        mismatch("Unexpected RuntimeTypeHandle field count", instances.type(handle).definition.token);
    }
    return {
        runtime, handle, assembly,
        require_field(instances, handle, "m_type", 0x12, 3, runtime),
        require_field(instances, runtime, "m_keepalive", 0x1c, 0x21),
        require_field(instances, runtime, "m_cache", 0x18, 1),
        require_field(instances, runtime, "m_handle", 0x18, 3),
        require_field(instances, assembly, "m_assembly", 0x18, 1)
    };
}

RuntimeTypeCacheIdentity CoreBootstrap::runtime_type_cache_identity(InstantiationTable& instances) {
    const auto identity = runtime_identity(instances);
    const auto& scope = instances.scope();
    const auto core = *scope.core_library();
    const auto& rows = scope.image(core).tables();
    const auto runtime_def = instances.type(identity.runtime).definition;
    U32 cache_token = 0;
    for (U32 row = 1; row <= rows.rows(41); ++row) {
        const auto nested_row = 0x29000000u | row;
        const auto enclosing = 0x02000000u | rows.column(nested_row, 1);
        if (enclosing != runtime_def.token) continue;
        const auto nested = 0x02000000u | rows.column(nested_row, 0);
        if (rows.string(rows.column(nested, 1)) != "RuntimeTypeCache") continue;
        if (cache_token || !rows.string(rows.column(nested, 2)).empty()) {
            mismatch("Unexpected RuntimeTypeCache declaration", nested);
        }
        cache_token = nested;
    }
    if (!cache_token) {
        mismatch("Missing RuntimeTypeCache declaration", runtime_def.token);
    }
    const auto cache = instances.bind_type_in(instances.module_type(core), cache_token);
    const auto& cache_info = instances.type(cache);
    if (cache_info.definition.image != core || !cache_info.arguments.empty() ||
        (rows.column(cache_token, 0) & 0x120u) != 0x100u ||
        instances.base_type(cache) != instances.primitive(0x1c) ||
        instances.is_value_type(cache) || instances.initializer(cache)) {
        mismatch("Unexpected RuntimeTypeCache identity", cache_token);
    }
    const auto intptr = instances.primitive(0x18);
    if (instances.initializer(intptr)) {
        mismatch("IntPtr requires unexpected static initialization",
                 instances.type(intptr).definition.token);
    }
    return {
        cache,
        require_field(instances, cache, "m_runtimeType", 0x12, 0x21, identity.runtime),
        require_field(instances, cache, "m_name", 0x0e, 1),
        require_field(instances, cache, "m_fullName", 0x0e, 1),
        require_field(instances, cache, "m_toString", 0x0e, 1),
        require_field(instances, cache, "m_namespace", 0x0e, 1),
        require_field(instances, cache, "m_isGlobal", 0x02, 0x21),
        require_field(instances, intptr, "Zero", 0x18, 0x36)
    };
}

types::TypeId CoreBootstrap::type(CoreType kind) const {
    const auto index = static_cast<unsigned>(kind);
    if (index >= types_.size() || !types_[index]) {
        throw Failure{Error::BadArgument, "Invalid bootstrap type"};
    }
    return types_[index];
}

StringField CoreBootstrap::string_field(const InstantiationTable& instances, types::FieldId id) {
    const auto& field = instances.field(id);
    const auto& owner = instances.type(field.owner);
    const auto& value = instances.type(field.value);
    const auto& scope = instances.scope();
    const auto core = scope.core_library();
    if (!core || owner.element != 0x0e || !owner.definition.token || !value.definition.token ||
        owner.definition.image != *core || field.definition.image != *core || value.definition.image != *core) {
        return StringField::None;
    }
    const auto& tables = scope.image(*core).tables();
    const auto token = field.definition.token;
    const auto signature = tables.blob(tables.column(token, 2));
    if (signature.size != 2 || signature.data[0] != 0x06 || signature.data[1] != value.element) {
        return StringField::None;
    }
    const auto name = tables.string(tables.column(token, 1));
    if (field.flags == 0xa1 && value.element == 0x08 && name == "_stringLength") {
        return StringField::Length;
    }
    if (field.flags == 0x81 && value.element == 0x03 && name == "_firstChar") {
        return StringField::FirstChar;
    }
    return StringField::None;
}

bool CoreBootstrap::is_string_index(const InstantiationTable& instances, types::MethodId caller,
                                    types::FieldId field, U32 offset) {
    if (offset != 15 || string_field(instances, field) != StringField::FirstChar) return false;
    const auto& method = instances.method(caller);
    const auto& first = instances.field(field);
    const auto& scope = instances.scope();
    const auto image_id = method.definition.image;
    if (method.owner != first.owner || image_id != scope.core_library() || !method.arguments.empty()) {
        return false;
    }
    const auto& image = scope.image(image_id);
    const auto& tables = image.tables();
    const auto same = [](Bytes bytes, std::initializer_list<std::uint8_t> expected) {
        return bytes.size == expected.size() && std::equal(expected.begin(), expected.end(), bytes.data);
    };
    const auto getter = image.method(method.definition.token);
    if (getter.name != "get_Chars" || getter.flags != 0x886 || getter.impl_flags ||
        !same(getter.signature, {0x20, 1, 3, 8})) return false;

    // Use-site proof for the locked CoreLib body, not an executable shortcut.
    // No other entry, branch, store or handoff can observe the borrow.
    // ldarg.1 / ldarg.0 / ldfld / blt.un.s / call ThrowHelper / ldarg.0 /
    // ldflda / ldarg.1 / conv.u / call Unsafe.Add<char> / ldind.u2 / ret.
    const auto body = image.body(getter.token);
    const auto p = body.il.data;
    if (body.has_eh || body.local_signature || body.il.size != 29 ||
        !same({p, 3}, {3, 2, 0x7b}) || !same({p + 7, 3}, {0x37, 5, 0x28}) ||
        !same({p + 14, 2}, {2, 0x7c}) || !same({p + 20, 3}, {3, 0xe0, 0x28}) ||
        !same({p + 27, 2}, {0x49, 0x2a})) return false;
    const auto operand = [p](U32 pos) {
        return U32{p[pos]} | (U32{p[pos + 1]} << 8) | (U32{p[pos + 2]} << 16) |
               (U32{p[pos + 3]} << 24);
    };
    const auto length = operand(3);
    const auto spec = operand(23);
    if (operand(16) != first.definition.token || (length >> 24) != 4 || (spec >> 24) != 43 ||
        tables.string(tables.column(length, 1)) != "_stringLength" ||
        !same(tables.blob(tables.column(length, 2)), {6, 8}) ||
        !same(tables.blob(tables.column(spec, 1)), {0x0a, 1, 3})) return false;
    const auto owner = getter.owner;
    const auto rid = length & 0x00ffffff;
    if (rid < tables.column(owner, 4) || rid >= tables.column(owner + 1, 4)) return false;
    const auto helper = image.method(operand(10));
    if (helper.name != "ThrowIndexOutOfRangeException" ||
        helper.owner != scope.find_type(image_id, "System", "ThrowHelper").token ||
        !same(helper.signature, {0, 0, 1})) return false;
    const auto target = tables.column(spec, 0);
    if (target & 1) return false;
    const auto add = image.method(0x06000000 | (target >> 1));
    return add.name == "Add" &&
           add.owner == scope.find_type(image_id, "System.Runtime.CompilerServices", "Unsafe").token &&
           same(add.signature, {0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18});
}

bool CoreBootstrap::is_empty_string_field(const InstantiationTable& instances, types::FieldId id) {
    const auto& field = instances.field(id);
    if (field.flags != 0x36 || field.owner != field.value) return false;
    const auto& owner = instances.type(field.owner);
    const auto& scope = instances.scope();
    if (owner.element != 0x0e || !owner.definition.token ||
        owner.definition.image != scope.core_library() || field.definition.image != owner.definition.image) {
        return false;
    }
    // The instantiation table assigns ELEMENT_TYPE_STRING only to the one
    // authenticated definition. The bootstrap verified uniqueness and shape.
    const auto& tables = scope.image(owner.definition.image).tables();
    const auto token = field.definition.token;
    const auto signature = tables.blob(tables.column(token, 2));
    return tables.string(tables.column(token, 1)) == "Empty" &&
           signature.size == 2 && signature.data[0] == 0x06 && signature.data[1] == 0x0e;
}

InitializationFailureSeed CoreBootstrap::initialization_failure() const {
    // The locked implementation writes _typeName and 0x80131534 in its
    // internal three-argument .ctor. The base Exception initializes _xcode
    // and holds the original exception. No localized message is fabricated.
    return {type(CoreType::TypeInitializationException),
            {hresult_, xcode_, 0x80131534, 0xe0434352}, type_name_, inner_exception_};
}

TypeId CoreBootstrap::implicit_exception_type(std::string_view name) const {
    for (U32 i = 0; i < types_.size(); ++i) {
        if (declarations[i].implicit_hresult && declarations[i].name == name) return types_[i];
    }
    throw Failure{Error::Unsupported, "Unknown implicit exception service"};
}

ExceptionSeed CoreBootstrap::exception(TypeId type) const {
    for (U32 i = 0; i < types_.size(); ++i) {
        const auto hresult = declarations[i].implicit_hresult;
        if (types_[i] == type && hresult) {
            // System.Exception::.ctor initializes _xcode to this CLR code.
            // Do not synthesize a localized message or invoke managed code.
            return {hresult_, xcode_, hresult, 0xe0434352};
        }
    }
    throw Failure{Error::Unsupported, "No implicit exception service for this type"};
}

}  // namespace novaclr::bcl
