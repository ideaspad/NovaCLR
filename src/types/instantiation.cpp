#include "instantiation.h"

#include "metadata/cli_signature.h"
#include "relation_index.h"
#include "signature_modifiers.h"

#include <algorithm>
#include <array>
#include <deque>
#include <exception>
#include <map>
#include <tuple>
#include <utility>

namespace novaclr::types {
namespace {

using metadata::CliTables;
using metadata::SignatureKind;
using metadata::TypeSignature;
using Id = std::uint32_t;
using Arguments = std::vector<TypeId>;
constexpr Id row_mask = 0x00ffffff;
constexpr Id type_def = 0x02000000;
constexpr Id field_def = 0x04000000;
constexpr Id method_def = 0x06000000;
constexpr Id member_ref = 0x0a000000;
constexpr Id type_spec = 0x1b000000;
constexpr Id method_spec = 0x2b000000;
constexpr Id max_arity = 64;
constexpr Id max_directory = 1u << 20;

// The scope authenticates the complete CoreLib image. Only exact definitions
// from that image may be aliases of built-in signature elements.
struct Primitive {
    std::uint8_t element;
    const char* name;
};

constexpr Primitive primitives[] = {
    {0x01, "Void"}, {0x02, "Boolean"}, {0x03, "Char"}, {0x04, "SByte"},
    {0x05, "Byte"}, {0x06, "Int16"}, {0x07, "UInt16"}, {0x08, "Int32"},
    {0x09, "UInt32"}, {0x0a, "Int64"}, {0x0b, "UInt64"}, {0x0c, "Single"},
    {0x0d, "Double"}, {0x0e, "String"}, {0x18, "IntPtr"}, {0x19, "UIntPtr"},
    {0x1c, "Object"}, {0x16, "TypedReference"}
};

[[noreturn]] void reject(Error error, const char* reason, Id token) {
    throw Failure{error, reason, unknown_offset, unknown_offset, token};
}

struct Context {
    TypeId owner;
    const Arguments& method_arguments;
};

struct Member {
    TypeId owner;
    Id token;
};

void check_vararg(const metadata::SignatureTree& signature, Id token) {
    const auto i32 = [](const TypeSignature& type) {
        return type.element == 8 && type.modifiers.empty() && !type.pinned;
    };
    if (signature.parameters.size() > 1024) {
        reject(Error::LimitExceeded, "Vararg parameter limit exceeded", token);
    }
    if (signature.calling_convention != 5 || !i32(signature.return_type) ||
        !std::all_of(signature.parameters.begin(), signature.parameters.end(), i32)) {
        reject(Error::Unsupported, "Expected a static Int32 vararg signature", token);
    }
}

// II.22.25 MemberRefParent.MethodDef is the same-module vararg call site.
// A zero-optional call may also directly name its MethodDef.
Id check_vararg_site(const metadata::CliImage& image, Id token, Id definition) {
    const auto info = image.method(definition);
    const auto declared = metadata::parse_signature(info.signature, SignatureKind::MethodDef);
    check_vararg(declared, definition);
    if (token == definition) return 0;
    const auto& rows = image.tables();
    if ((token & ~row_mask) != member_ref ||
        rows.column(token, 0) != (((definition & row_mask) << 3) | 3u) ||
        rows.string(rows.column(token, 1)) != info.name) {
        reject(Error::ResolutionFailed, "Wrong vararg declaration", token);
    }
    const auto site = metadata::parse_signature(rows.blob(rows.column(token, 2)), SignatureKind::MemberRef);
    check_vararg(site, token);
    const auto fixed = site.sentinel == unknown_offset ? site.parameters.size() : site.sentinel;
    if (fixed != declared.parameters.size() || fixed > site.parameters.size()) {
        reject(Error::BadImage, "Vararg sentinel disagrees with the fixed signature", token);
    }
    return static_cast<Id>(site.parameters.size() - fixed);
}

struct Range {
    Id first;
    Id end;
};

Range members(const CliTables& tables, Id owner, bool field) {
    const auto column = field ? 4u : 5u;
    const auto start = tables.column(owner, column);
    const auto end = (owner & row_mask) == tables.rows(2)
        ? tables.rows(field ? 4 : 6) + 1 : tables.column(owner + 1, column);
    if (!start || start > end || end > tables.rows(field ? 4 : 6) + 1) {
        reject(Error::BadImage, "Invalid member list bounds", owner);
    }
    return {start, end};
}

Id parent_token(Id coded, Id member) {
    const auto row = coded >> 3;
    switch (coded & 7) {
    case 0: return type_def | row;
    case 1: return 0x01000000 | row;
    case 4: return type_spec | row;
    default: reject(Error::Unsupported, "Unsupported MemberRef parent", member);
    }
}

struct Parameters {
    Id count = 0;
    bool constrained = false;
};

struct Directory {
    std::map<Id, Parameters> generics;
    std::vector<Id> field_owners;
    bool has_constraint_resolver;

    Directory(const CliTables& tables, bool supports_constraints)
        : has_constraint_resolver(supports_constraints) {
        if (tables.rows(4) > max_directory || tables.rows(42) > max_directory ||
            tables.rows(44) > max_directory) {
            throw Failure{Error::LimitExceeded, "Instance directory limit exceeded"};
        }
        field_owners.resize(tables.rows(4) + 1);
        for (Id row = 1; row <= tables.rows(2); ++row) {
            const auto owner = type_def | row;
            const auto range = members(tables, owner, true);
            if (row == 1 && range.first != 1) {
                reject(Error::BadImage, "Field has no declaring type", owner);
            }
            for (auto i = range.first; i < range.end; ++i) {
                field_owners[i] = owner;
            }
        }
        for (Id row = 1; row <= tables.rows(42); ++row) {
            const auto token = 0x2a000000 | row;
            auto& item = generics[tables.column(token, 2)];
            if (tables.column(token, 0) != item.count) {
                reject(Error::BadImage, "Invalid generic parameter ordinal", token);
            }
            ++item.count;
            item.constrained |= tables.column(token, 1) != 0;
        }
        for (Id row = 1; row <= tables.rows(44); ++row) {
            const auto owner = tables.column(0x2c000000 | row, 0);
            generics.at(tables.column(0x2a000000 | owner, 2)).constrained = true;
        }
    }

    Parameters parameters(Id token) const {
        const auto coded = ((token & row_mask) << 1) | ((token >> 24) == 6 ? 1u : 0u);
        const auto found = generics.find(coded);
        return found == generics.end() ? Parameters{} : found->second;
    }

    void check(Id token, std::size_t arity) const {
        const auto expected = parameters(token);
        if (expected.count != arity) {
            reject(Error::BadImage, "Generic arity mismatch", token);
        }
        // Without a framework R2 only admits unconstrained instances. In
        // framework mode, identities precede recursive constraint checks.
        if (expected.constrained && !has_constraint_resolver) {
            reject(Error::Unsupported, "Generic parameter requires constraint validation", token);
        }
    }
};

// Keep ID lookup stable while callers recursively close other declarations.
// Commit the mapping only together with a complete record.
template<class Record>
struct Pool {
    using Key = std::tuple<Id, Id, Id, Arguments>;
    using Index = std::map<Key, Id>;
    Index index;
    std::deque<std::pair<Record, typename Index::iterator>> records;

    void rollback(std::size_t count) noexcept {
        while (records.size() > count) {
            index.erase(records.back().second);
            records.pop_back();
        }
    }

    const Record& get(Id id) const {
        if (!id || id > records.size()) {
            throw Failure{Error::BadArgument, "Invalid instance id"};
        }
        return records[id - 1].first;
    }

    Id find(const Key& key) const {
        const auto found = index.find(key);
        return found == index.end() ? 0 : found->second;
    }

    Id add(Key key, Record record, Id& available) {
        if (!available) {
            reject(Error::LimitExceeded, "Closed instance limit exceeded", record.definition.token);
        }
        const auto id = static_cast<Id>(records.size()) + 1;
        const auto inserted = index.emplace(std::move(key), id);
        if (!inserted.second) {
            return inserted.first->second;
        }
        try {
            records.emplace_back(std::move(record), inserted.first);
        } catch (...) {
            index.erase(inserted.first);
            throw;
        }
        --available;
        return id;
    }
};

}  // namespace

struct InstantiationTable::State {
    const BindingScope& scope;
    Id available;
    const Id max_depth;
    std::map<Id, Directory> directories;
    std::map<Id, RelationIndex> relations;
    // Only immutable metadata tokens survive a failed binding or a formal
    // proof rollback. Closed IDs must always be looked up in the live pool.
    std::map<std::pair<Id, Id>, Id> initializer_tokens;
    Pool<TypeInstance> types;
    Pool<MethodInstance> methods;
    Pool<FieldInstance> fields;
    std::array<Definition, 0x1d> leaves{};
    std::map<Id, std::uint8_t> elements;
    Definition value_type{};
    Definition enum_type{};

    State(const BindingScope& bindings, Id limit, Id depth)
        : scope(bindings), available(limit), max_depth(depth) {
        if (scope.core_library()) {
            for (const auto& primitive : primitives) {
                const auto def = system_type(primitive.name);
                leaves[primitive.element] = def;
                if (!elements.emplace(def.token, primitive.element).second) {
                    reject(Error::BadImage, "Duplicate CoreLib primitive", def.token);
                }
            }
            value_type = system_type("ValueType");
            enum_type = system_type("Enum");
        }
    }

    Definition system_type(std::string_view name) const {
        const auto core = scope.core_library();
        if (!core) {
            throw Failure{Error::ResolutionFailed, "Missing authenticated CoreLib"};
        }
        const auto definition = scope.find_type(*core, "System", name);
        if (definition.image != *core) {
            reject(Error::ResolutionFailed, "Expected a local CoreLib declaration", definition.token);
        }
        return definition;
    }

    // Do not recursively close a generic base merely to decide the signature
    // kind. Value types have a direct non-constructed ValueType or Enum base.
    bool nominal_value(Definition definition) const {
        if (!scope.core_library()) {
            reject(Error::ResolutionFailed, "Value type needs CoreLib", definition.token);
        }
        if (definition == enum_type || definition == value_type) {
            return false;
        }
        const auto& tables = scope.image(definition.image).tables();
        const auto coded = tables.column(definition.token, 3);
        if (!coded || (coded & 3) == 2) {
            return false;
        }
        const auto tag = (coded & 3) ? 0x01000000u : type_def;
        const auto base = scope.type(definition.image, tag | (coded >> 2));
        return base == value_type || base == enum_type;
    }

    // Closing a single call can first intern a type argument and only then
    // exhaust the method quota. Restore all three pools on a rejected bind.
    struct Checkpoint {
        State& state;
        const int exceptions = std::uncaught_exceptions();
        const Id remaining = state.available;
        const std::size_t type_count = state.types.records.size();
        const std::size_t method_count = state.methods.records.size();
        const std::size_t field_count = state.fields.records.size();

        ~Checkpoint() {
            if (std::uncaught_exceptions() > exceptions) {
                state.fields.rollback(field_count);
                state.methods.rollback(method_count);
                state.types.rollback(type_count);
                state.available = remaining;
            }
        }
    };

    const Directory& directory(Id image) {
        return directories.try_emplace(image, scope.image(image).tables(),
                                       scope.core_library().has_value()).first->second;
    }

    Definition owner_definition(TypeId owner) const {
        if (types.get(owner).open_definition) {
            reject(Error::Unsupported, "Open type cannot own a closed member", types.get(owner).definition.token);
        }
        const auto definition = types.get(owner).definition;
        if (!definition.token) {
            throw Failure{Error::Unsupported, "Structural type has no bound declaration"};
        }
        return definition;
    }

    TypeId intern(Definition definition, std::uint8_t element, Arguments args) {
        if (definition.token && definition.image == scope.core_library()) {
            const auto found = elements.find(definition.token);
            if (found != elements.end()) {
                element = found->second;
            }
        } else if (!definition.token && element < leaves.size() && leaves[element].token) {
            definition = leaves[element];
        }
        Pool<TypeInstance>::Key key{definition.image, definition.token, element, args};
        if (const auto id = types.find(key)) {
            return id;
        }
        Id depth = 1;
        for (const auto arg : args) {
            if (types.get(arg).open_definition) {
                reject(Error::Unsupported, "Open type cannot form a closed argument", types.get(arg).definition.token);
            }
            depth = std::max(depth, types.get(arg).depth + 1);
        }
        if (depth > max_depth) {
            reject(Error::LimitExceeded, "Closed type depth exceeded", definition.token);
        }
        if (definition.token) {
            directory(definition.image).check(definition.token, args.size());
        }
        return types.add(std::move(key), {definition, element, std::move(args), depth}, available);
    }

    TypeId nominal(Definition definition, TypeId current = 0) {
        if (current && types.get(current).definition == definition) {
            return current;
        }
        return intern(definition, 0, {});
    }

    Arguments generic_arguments(const std::vector<TypeSignature>& signatures, Context context, Id token) {
        if (signatures.size() > max_arity) {
            reject(Error::LimitExceeded, "Generic argument limit exceeded", token);
        }
        Arguments result;
        for (const auto& signature : signatures) {
            if (signature.element == 0x0f || signature.element == 0x10 ||
                signature.element == 0x16 || signature.element == 0x1b) {
                reject(Error::BadImage, "Invalid generic argument kind", token);
            }
            const auto value = substitute(signature, context, token);
            if (types.get(value).element == 0x16 || types.get(value).element == 0x1b) {
                reject(Error::BadImage, "Invalid closed generic argument kind", token);
            }
            result.push_back(value);
        }
        return result;
    }

    TypeId substitute(const TypeSignature& signature, Context context, Id token,
                      ModifierContext where = ModifierContext::Nested,
                      bool allow_modifiers = true, bool* read_only_return = nullptr) {
        if (signature.pinned || (!signature.modifiers.empty() &&
            (!allow_modifiers ||
             !check_executable_modifiers(scope, owner_definition(context.owner).image, signature,
                                         where, read_only_return)))) {
            reject(Error::Unsupported, "Modified signature requires additional validation", token);
        }
        const auto element = signature.element;
        if (element == 0x13 || element == 0x1e) {
            const auto& args = element == 0x13
                ? types.get(context.owner).arguments : context.method_arguments;
            if (signature.index >= args.size()) {
                reject(Error::BadImage, "Unbound generic parameter", token);
            }
            return args[signature.index];
        }
        if (element == 0x11 || element == 0x12 || element == 0x15) {
            const auto source = owner_definition(context.owner).image;
            const auto definition = scope.type(source, signature.token);
            const auto kind = element == 0x15 ? signature.generic_kind : element;
            if (scope.core_library() && nominal_value(definition) != (kind == 0x11)) {
                reject(Error::BadImage, "Class and value type signature mismatch", token);
            }
            return intern(definition, 0, generic_arguments(signature.children, context, token));
        }
        if (element == 0x1d || element == 0x10 || element == 0x0f) {
            const auto child = substitute(signature.children.front(), context, token,
                                          ModifierContext::Nested, allow_modifiers);
            if (element == 0x1d && types.get(child).element == 0x16) {
                reject(Error::BadImage, "Typed reference array element", token);
            }
            return intern({}, element, {child});
        }
        if (element == 0x1b) {
            if (signature.calling_convention || signature.generic_count ||
                signature.sentinel != unknown_offset || signature.children.empty()) {
                reject(Error::Unsupported, "Indirect calls require the default static managed convention", token);
            }
            const auto* parts = signature.children.data();
            return function_pointer_type(context, token, parts[0], parts + 1, signature.children.size() - 1);
        }
        if ((element >= 1 && element <= 0x0e) || element == 0x16 || element == 0x18 ||
            element == 0x19 || element == 0x1c) {
            return intern({}, element, {});
        }
        reject(Error::Unsupported, "Unsupported closed signature type", token);
    }

    TypeId intern_function_pointer(TypeId result, const std::vector<TypeId>& parameters, Id token) {
        if (parameters.size() > 1024) {
            reject(Error::LimitExceeded, "Indirect parameter limit exceeded", token);
        }
        const auto check_operand = [&](TypeId id, bool allow_void) {
            if (!allow_void && types.get(id).element == 0x01) {
                reject(Error::BadImage, "Void parameter in indirect signature", token);
            }
            for (;;) {
                const auto& info = types.get(id);
                if (info.element == 0x0f || info.element == 0x16) {
                    reject(Error::Unsupported, "Native or typed reference in indirect signature", token);
                }
                if (info.element != 0x10 && info.element != 0x1d) {
                    return;
                }
                id = info.arguments.front();
            }
        };
        check_operand(result, true);
        for (const auto parameter : parameters) {
            check_operand(parameter, false);
        }
        Arguments args;
        args.reserve(1 + parameters.size());
        args.push_back(result);
        args.insert(args.end(), parameters.begin(), parameters.end());
        return intern({}, 0x1b, std::move(args));
    }

    TypeId function_pointer_type(Context context, Id token, const TypeSignature& result,
                                 const TypeSignature* parameters, std::size_t count) {
        const auto sig = indirect(context, token, result, parameters, count);
        return intern_function_pointer(sig.result, sig.parameters, token);
    }

    IndirectSignature indirect(Context context, Id token, const TypeSignature& result,
                               const TypeSignature* parameters, std::size_t count) {
        if (count > 1024) {
            reject(Error::LimitExceeded, "Indirect parameter limit exceeded", token);
        }
        IndirectSignature signature{substitute(result, context, token, ModifierContext::Nested, false), {}};
        signature.parameters.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            signature.parameters.push_back(substitute(parameters[i], context, token,
                                                      ModifierContext::Nested, false));
        }
        return signature;
    }

    TypeId resolve_type(Context context, Id token) {
        const auto image = owner_definition(context.owner).image;
        if ((token & ~row_mask) != type_spec) {
            return nominal(scope.type(image, token), context.owner);
        }
        const auto& tables = scope.image(image).tables();
        const auto tree = metadata::parse_signature(tables.blob(tables.column(token, 0)),
                                                    SignatureKind::TypeSpec);
        try {
            return substitute(tree.return_type, context, token);
        } catch (Failure& failure) {
            // A constraint may belong to another image than the method being
            // prepared. Keep a more specific nested failure or IL site intact.
            if (failure.image_index == unknown_offset && failure.token == token &&
                failure.il_offset == unknown_offset) {
                failure.image_index = image;
            }
            throw;
        }
    }

    Member resolve_member(Context context, Id token, bool field) {
        const auto source = owner_definition(context.owner).image;
        const auto& from = scope.image(source).tables();
        const auto tag = field ? field_def : method_def;
        if ((token & ~row_mask) == tag) {
            const auto row = token & row_mask;
            if (!row || row > from.rows(tag >> 24)) {
                reject(Error::BadImage, "Invalid member definition", token);
            }
            const auto declaring = field ? directory(source).field_owners[row]
                                         : scope.image(source).method(token).owner;
            return {nominal({source, declaring}, context.owner), token};
        }
        if ((token & ~row_mask) != member_ref) {
            reject(Error::BadImage, "Expected a member token", token);
        }
        const auto parent = from.column(token, 0);
        if (!field && (parent & 7u) == 3) {
            const auto def = method_def | (parent >> 3);
            check_vararg_site(scope.image(source), token, def);
            return resolve_member(context, def, false);
        }
        const auto owner = resolve_type(context, parent_token(parent, token));
        return {owner, scope.find_declaration(source, token, owner_definition(owner), field)};
    }

    MethodId close_method(Member member, Arguments args) {
        const auto owner = owner_definition(member.owner);
        Pool<MethodInstance>::Key key{owner.image, member.token, member.owner, args};
        if (const auto id = methods.find(key)) {
            return id;
        }
        const auto info = scope.image(owner.image).method(member.token);
        if (owner.token != info.owner) {
            reject(Error::ResolutionFailed, "Method declaring type mismatch", member.token);
        }
        directory(owner.image).check(member.token, args.size());
        const auto signature = metadata::parse_signature(info.signature, SignatureKind::MethodDef);
        const bool vararg = signature.calling_convention == 5;
        if (vararg) {
            check_vararg(signature, member.token);
            if (!types.get(member.owner).arguments.empty()) {
                reject(Error::Unsupported, "Generic vararg owner", member.token);
            }
        } else if ((signature.calling_convention & 0x0f) != 0) {
            reject(Error::Unsupported, "Unsupported method calling convention", member.token);
        }
        if (((info.flags & 0x10) != 0) == ((signature.calling_convention & 0x20) != 0)) {
            reject(Error::BadImage, "Method receiver and static flag disagree", member.token);
        }
        if (signature.parameters.size() > 1024) {
            reject(Error::LimitExceeded, "Method parameter limit exceeded", member.token);
        }
        const Context context{member.owner, args};
        // Bind declarations before projecting storage. Only audited CoreLib
        // markers are projected here; raw modifiers remain in BindingScope
        // and same_modifiers for overload, override, and calli checks.
        bool read_only = false;
        const auto result = substitute(signature.return_type, context, member.token,
                                       ModifierContext::Return, true, &read_only);
        Arguments parameters;
        parameters.reserve(signature.parameters.size());
        for (const auto& parameter : signature.parameters) {
            parameters.push_back(substitute(parameter, context, member.token,
                                            ModifierContext::Parameter, true));
        }
        return methods.add(std::move(key), {{owner.image, member.token}, member.owner, std::move(args),
                                            result, std::move(parameters), info.flags, read_only, vararg}, available);
    }

    MethodId resolve_method(Context context, Id token) {
        if ((token & ~row_mask) != method_spec) {
            return close_method(resolve_member(context, token, false), {});
        }
        const auto& tables = scope.image(owner_definition(context.owner).image).tables();
        const auto coded = tables.column(token, 0);
        const auto target = ((coded & 1) ? member_ref : method_def) | (coded >> 1);
        const auto member = resolve_member(context, target, false);
        const auto signature = metadata::parse_signature(tables.blob(tables.column(token, 1)),
                                                         SignatureKind::MethodSpec);
        // MethodSpec arguments are expressions in the caller, unlike the
        // definition signature which is evaluated in the callee.
        return close_method(member, generic_arguments(signature.type_arguments, context, token));
    }

    FieldId close_field(Member member) {
        const auto owner = owner_definition(member.owner);
        Pool<FieldInstance>::Key key{owner.image, member.token, member.owner, {}};
        if (const auto id = fields.find(key)) {
            return id;
        }
        const auto& tables = scope.image(owner.image).tables();
        const auto signature = metadata::parse_signature(tables.blob(tables.column(member.token, 2)),
                                                         SignatureKind::Field);
        const auto value = substitute(signature.return_type, {member.owner, {}}, member.token,
                                      ModifierContext::Field, true);
        const auto flags = tables.column(member.token, 0);
        return fields.add(std::move(key), {{owner.image, member.token}, member.owner, value, flags},
                          available);
    }
};

InstantiationTable::InstantiationTable(const BindingScope& scope, Id limit, Id max_depth)
    : state_(std::make_unique<State>(scope, limit, max_depth)) {}

InstantiationTable::~InstantiationTable() = default;

MethodId InstantiationTable::entry_values(Definition definition) {
    scope().image(definition.image).check_values_entry(definition.token);
    return entry(definition);
}

InstantiationTable::FormalSlot::FormalSlot(InstantiationTable& table, TypeId owner, Id token)
    : state(*table.state_), remaining(state.available), type_count(state.types.records.size()),
      method_count(state.methods.records.size()), field_count(state.fields.records.size()) {
    const State::Checkpoint checkpoint{state};
    const auto image = state.owner_definition(owner).image;
    const auto count = state.directory(image).parameters(token).count;
    if (!count || count > max_arity) {
        reject(count ? Error::LimitExceeded : Error::BadImage, "Invalid static witness arity", token);
    }
    // MVAR is not interned by normal signature substitution. Give each
    // ordinal a distinct structural key for this lookup only. Thus repeated
    // !!0 stays identical, but no concrete class or !!1 can stand in for it.
    Arguments formals;
    for (Id i = 0; i < count; ++i) {
        formals.push_back(state.intern({i, 0}, 0x1e, {}));
    }
    declaration = state.close_method({owner, token}, std::move(formals));
}

InstantiationTable::FormalSlot::~FormalSlot() {
    state.fields.rollback(field_count);
    state.methods.rollback(method_count);
    state.types.rollback(type_count);
    state.available = remaining;
}

MethodId InstantiationTable::entry(Definition definition) {
    const State::Checkpoint checkpoint{*state_};
    const auto declaring = scope().image(definition.image).method(definition.token).owner;
    const auto owner = state_->nominal({definition.image, declaring});
    return state_->close_method({owner, definition.token}, {});
}

SymbolicCall InstantiationTable::symbolic_call(Definition caller, Id token) {
    const auto& image = scope().image(caller.image);
    const auto& tables = image.tables();
    const auto source = image.method(caller.token).owner;
    SymbolicCall result{};
    if ((token & ~row_mask) == method_spec) {
        const auto coded = tables.column(token, 0);
        result.method_arguments = metadata::parse_signature(
            tables.blob(tables.column(token, 1)), SignatureKind::MethodSpec).type_arguments;
        token = ((coded & 1) ? member_ref : method_def) | (coded >> 1);
    }
    Definition owner{};
    if ((token & ~row_mask) == member_ref && (tables.column(token, 0) & 7u) == 3) {
        const auto def = method_def | (tables.column(token, 0) >> 3);
        check_vararg_site(image, token, def);
        token = def;
    }
    if ((token & ~row_mask) == method_def) {
        owner = {caller.image, image.method(token).owner};
        result.definition = {caller.image, token};
    } else if ((token & ~row_mask) == member_ref) {
        auto parent = parent_token(tables.column(token, 0), token);
        if ((parent & ~row_mask) == type_spec) {
            auto signature = metadata::parse_signature(tables.blob(tables.column(parent, 0)),
                                                        SignatureKind::TypeSpec);
            if (!signature.return_type.token || !signature.return_type.modifiers.empty()) {
                reject(Error::Unsupported, "Symbolic call requires a nominal parent", token);
            }
            parent = signature.return_type.token;
            result.owner_arguments = std::move(signature.return_type.children);
        }
        owner = scope().type(caller.image, parent);
        result.definition = {owner.image, scope().find_declaration(caller.image, token, owner, false)};
    } else {
        reject(Error::BadImage, "Expected method in symbolic call", token);
    }
    const auto& directory = state_->directory(owner.image);
    const auto count = directory.parameters(owner.token).count;
    if (count > max_arity || result.method_arguments.size() > max_arity) {
        reject(Error::LimitExceeded, "Symbolic call argument limit exceeded", token);
    }
    if (result.owner_arguments.empty() && owner == Definition{caller.image, source}) {
        // A direct call within the same generic type inherits its environment.
        for (Id i = 0; i < count; ++i) {
            metadata::TypeSignature variable;
            variable.element = 0x13;
            variable.index = i;
            result.owner_arguments.push_back(std::move(variable));
        }
    }
    directory.check(owner.token, result.owner_arguments.size());
    directory.check(result.definition.token, result.method_arguments.size());
    return result;
}

MethodId InstantiationTable::bind_method(MethodId caller, Id token) {
    const State::Checkpoint checkpoint{*state_};
    const auto& source = method(caller);
    return state_->resolve_method({source.owner, source.arguments}, token);
}

Id InstantiationTable::vararg_count(MethodId caller, Id token, MethodId target) const {
    const auto& callee = method(target);
    const auto source = method(caller).definition.image;
    if (!callee.vararg || source != callee.definition.image) {
        reject(Error::Unsupported, "Expected a local static vararg declaration", token);
    }
    return check_vararg_site(scope().image(source), token, callee.definition.token);
}

FieldId InstantiationTable::bind_field(MethodId caller, Id token) {
    const State::Checkpoint checkpoint{*state_};
    const auto& source = method(caller);
    return state_->close_field(state_->resolve_member({source.owner, source.arguments}, token, true));
}

TypeId InstantiationTable::bind_type(MethodId caller, Id token) {
    const State::Checkpoint checkpoint{*state_};
    const auto& source = method(caller);
    return state_->resolve_type({source.owner, source.arguments}, token);
}

TypeId InstantiationTable::bind_type_definition(Definition definition) {
    if (!definition.token || (definition.token >> 24) != 2u) {
        throw Failure{Error::BadImage, "Expected a TypeDef definition"};
    }
    const State::Checkpoint checkpoint{*state_};
    if (!state_->directory(definition.image).parameters(definition.token).count) {
        return state_->nominal(definition);
    }
    // ldtoken on a generic TypeDef/TypeRef denotes the definition itself,
    // even in its own instantiated body. Only a TypeSpec closes arguments.
    // The key is outside the byte-sized CLI element domain so ordinary
    // binding can never find this record in place of an arity check.
    constexpr Id definition_key = 0x100;
    Pool<TypeInstance>::Key key{definition.image, definition.token, definition_key, {}};
    if (const auto existing = state_->types.find(key)) {
        return existing;
    }
    return state_->types.add(std::move(key), {definition, 0, {}, 1, true}, state_->available);
}

TypeId InstantiationTable::bind_type_token(MethodId caller, Id token) {
    if ((token >> 24) != 1 && (token >> 24) != 2) {
        return bind_type(caller, token);
    }
    const auto definition = scope().type(method(caller).definition.image, token);
    return bind_type_definition(definition);
}

TypeId InstantiationTable::construct_unary(TypeId prototype, TypeId argument) {
    const State::Checkpoint checkpoint{*state_};
    const auto& base = type(prototype);
    const auto& arg = type(argument);
    if (!base.definition.token || (!base.open_definition && base.arguments.size() != 1) ||
        arg.open_definition || !arg.definition.token || arg.element == 1 || arg.element == 0x16) {
        throw Failure{Error::Unsupported, "Expected nominal generic definition and closed argument"};
    }
    return state_->intern(base.definition, 0, {argument});
}

TypeId InstantiationTable::bind_type_in(TypeId owner, Id token) {
    const State::Checkpoint checkpoint{*state_};
    return state_->resolve_type({owner, {}}, token);
}

MethodId InstantiationTable::bind_method_in(TypeId owner, Id token) {
    const State::Checkpoint checkpoint{*state_};
    return state_->resolve_method({owner, {}}, token);
}

MethodId InstantiationTable::bind_method_impl(TypeId owner, Id token, MethodId declaration) {
    const State::Checkpoint checkpoint{*state_};
    const auto& args = method(declaration).arguments;
    const auto member = state_->resolve_member({owner, {}}, token, false);
    return state_->close_method(member, args);
}

MethodId InstantiationTable::declared_method(TypeId owner, Id token) {
    const State::Checkpoint checkpoint{*state_};
    return state_->close_method({owner, token}, {});
}

MethodId InstantiationTable::instantiate_method(TypeId owner, Id token,
                                                const std::vector<TypeId>& arguments) {
    const State::Checkpoint checkpoint{*state_};
    if (arguments.size() > max_arity) {
        reject(Error::LimitExceeded, "Generic argument limit exceeded", token);
    }
    const auto owner_def = state_->owner_definition(owner);
    const auto row = token & row_mask;
    if ((token & ~row_mask) != method_def || !row ||
        row > scope().image(owner_def.image).tables().rows(6)) {
        reject(Error::BadImage, "Invalid member definition", token);
    }
    for (const TypeId arg : arguments) {
        const auto& info = type(arg);
        if (info.open_definition) {
            reject(Error::Unsupported, "Open type cannot form a closed argument", token);
        }
        if (info.element == 0x01 || info.element == 0x0f || info.element == 0x10 ||
            info.element == 0x13 || info.element == 0x16 || info.element == 0x1b ||
            info.element == 0x1e) {
            reject(Error::BadImage, "Invalid generic argument kind", token);
        }
    }
    return state_->close_method({owner, token}, arguments);
}

TypeId InstantiationTable::module_type(Id image) {
    // The global module type is the first TypeDef in every CLI module.
    const auto& tables = scope().image(image).tables();
    constexpr Id token = type_def | 1;
    if (tables.string(tables.column(token, 1)) != "<Module>" ||
        !tables.string(tables.column(token, 2)).empty() || tables.column(token, 3)) {
        reject(Error::BadImage, "Invalid module type", token);
    }
    return state_->nominal({image, token});
}

std::vector<FieldId> InstantiationTable::static_fields(TypeId owner) {
    const State::Checkpoint checkpoint{*state_};
    const auto definition = state_->owner_definition(owner);
    const auto& tables = scope().image(definition.image).tables();
    const auto range = members(tables, definition.token, true);
    std::vector<FieldId> result;
    for (auto row = range.first; row < range.end; ++row) {
        const auto token = field_def | row;
        if ((tables.column(token, 0) & 0x50) == 0x10) {
            result.push_back(state_->close_field({owner, token}));
        }
    }
    return result;
}

std::vector<FieldId> InstantiationTable::instance_fields(TypeId owner) {
    const State::Checkpoint checkpoint{*state_};
    const auto definition = state_->owner_definition(owner);
    const auto& tables = scope().image(definition.image).tables();
    const auto range = members(tables, definition.token, true);
    std::vector<FieldId> result;
    for (auto row = range.first; row < range.end; ++row) {
        const auto token = field_def | row;
        if (!(tables.column(token, 0) & 0x10)) {
            result.push_back(state_->close_field({owner, token}));
        }
    }
    return result;
}

IndirectSignature InstantiationTable::indirect_signature(MethodId caller, Id token) {
    const State::Checkpoint checkpoint{*state_};
    const auto& source = method(caller);
    const auto& tables = scope().image(source.definition.image).tables();
    if ((token >> 24) != 17 || !(token & row_mask) || (token & row_mask) > tables.rows(17)) {
        reject(Error::BadImage, "Expected a StandAloneSig token", token);
    }
    const auto signature = metadata::parse_signature(tables.blob(tables.column(token, 0)),
                                                     SignatureKind::StandAlone);
    if (signature.kind != SignatureKind::StandAlone) {
        reject(Error::BadImage, "Local signature used as a call site", token);
    }
    if (signature.calling_convention || signature.generic_count || signature.sentinel != unknown_offset) {
        reject(Error::Unsupported, "Indirect calls require the default static managed convention", token);
    }
    return state_->indirect({source.owner, source.arguments}, token, signature.return_type,
                            signature.parameters.data(), signature.parameters.size());
}

TypeId InstantiationTable::function_pointer(TypeId result, const std::vector<TypeId>& parameters) {
    const State::Checkpoint checkpoint{*state_};
    return state_->intern_function_pointer(result, parameters, 0);
}

TypeId InstantiationTable::indirect_signature_type(MethodId caller, Id token) {
    const State::Checkpoint checkpoint{*state_};
    const auto sig = indirect_signature(caller, token);
    return state_->intern_function_pointer(sig.result, sig.parameters, token);
}

std::vector<TypeId> InstantiationTable::locals(MethodId id) {
    const State::Checkpoint checkpoint{*state_};
    std::map<Id, IndirectSignature> functions;
    const auto result = close_locals(id, LocalUse::Execution, &functions);
    if (!functions.empty()) {
        reject(Error::Unsupported, "Function local requires managed indirect verification",
               method(id).definition.token);
    }
    return result;
}

std::vector<TypeId> InstantiationTable::executable_locals(MethodId id) {
    const State::Checkpoint checkpoint{*state_};
    return close_locals(id, LocalUse::Execution, nullptr);
}

std::vector<TypeId> InstantiationTable::locals(MethodId id,
                                                std::map<Id, IndirectSignature>& functions) {
    const State::Checkpoint checkpoint{*state_};
    return close_locals(id, LocalUse::Execution, &functions);
}

std::uint32_t InstantiationTable::write_local_count(MethodId id) {
    const State::Checkpoint checkpoint{*state_};
    std::map<Id, IndirectSignature> functions;
    const auto result = close_locals(id, LocalUse::WriteAnalysis, &functions);
    if (!functions.empty()) {
        reject(Error::Unsupported, "Function local requires managed indirect verification",
               method(id).definition.token);
    }
    return static_cast<Id>(result.size());
}

std::vector<TypeId> InstantiationTable::close_locals(MethodId id, LocalUse use,
                                                    std::map<Id, IndirectSignature>* functions) {
    const auto& source = method(id);
    const auto& image = scope().image(source.definition.image);
    const auto token = image.body(source.definition.token).local_signature;
    if (functions) {
        functions->clear();
    }
    if (!token) {
        return {};
    }
    const auto& tables = image.tables();
    const auto signature = metadata::parse_signature(tables.blob(tables.column(token, 0)),
                                                     SignatureKind::Local);
    const Context context{source.owner, source.arguments};
    std::vector<TypeId> result;
    result.reserve(signature.parameters.size());
    std::map<Id, IndirectSignature> pending;
    for (const auto& local : signature.parameters) {
        if (use == LocalUse::WriteAnalysis && local.pinned && local.modifiers.empty() &&
            local.element == 0x10 && local.children.size() == 1) {
            // Validate the closed referent, including all nested modifiers.
            // No execution descriptor for this pinned position can escape.
            const auto referent = state_->substitute(local.children.front(), context, token);
            const auto element = type(referent).element;
            if ((element >= 2 && element <= 0x0d) || element == 0x18 || element == 0x19) {
                result.push_back(0);
                continue;
            }
        }
        if (local.element != 0x1b) {
            result.push_back(state_->substitute(local, context, token));
            continue;
        }
        if (local.pinned || !local.modifiers.empty() || local.calling_convention ||
            local.generic_count || local.sentinel != unknown_offset || local.children.empty()) {
            reject(Error::Unsupported, "Expected an unmodified static managed function local", token);
        }
        const auto* parts = local.children.data();
        if (functions) {
            pending.emplace(static_cast<Id>(result.size()),
                            state_->indirect(context, token, parts[0], parts + 1, local.children.size() - 1));
            result.push_back(0);
        } else {
            result.push_back(state_->function_pointer_type(context, token, parts[0], parts + 1,
                                                           local.children.size() - 1));
        }
    }
    if (functions) {
        functions->swap(pending);
    }
    return result;
}

TypeId InstantiationTable::primitive(std::uint8_t element) {
    for (const auto& primitive : primitives) {
        if (primitive.element == element) {
            return state_->intern({}, element, {});
        }
    }
    throw Failure{Error::BadArgument, "Expected primitive element"};
}

// Only for GenericParamConstraint. This marker grants no layout or raw
// memory access rights and never changes member signature identity.
bool InstantiationTable::unmanaged_constraint(Id image, Id attr, const TypeSignature& type) const {
    const auto core = scope().core_library();
    if (!core || (attr & 0x1c) != 0x18 || type.element != 0x12 || type.pinned ||
        type.modifiers.size() != 1 || !type.modifiers.front().required ||
        (type.modifiers.front().token >> 24) == 27) {
        return false;
    }
    const auto marker = scope().type(image, type.modifiers.front().token);
    return scope().type(image, type.token) == state_->value_type && marker.image == *core &&
           marker == scope().find_type(*core, "System.Runtime.InteropServices", "UnmanagedType");
}

TypeId InstantiationTable::core_type(std::string_view name) {
    return state_->nominal(state_->system_type(name));
}

TypeId InstantiationTable::byref(TypeId element) {
    const auto kind = type(element).element;
    if (kind == 0x01 || kind == 0x10) {
        throw Failure{Error::BadImage, "Invalid managed reference type"};
    }
    return state_->intern({}, 0x10, {element});
}

TypeId InstantiationTable::szarray(TypeId element) {
    const auto kind = type(element).element;
    if (kind == 0x01 || kind == 0x10 || kind == 0x16) {
        throw Failure{Error::BadImage, "Invalid array element type"};
    }
    return state_->intern({}, 0x1d, {element});
}

TypeId InstantiationTable::base_type(TypeId owner) {
    if (type(owner).element == 0x1d) {
        return core_type("Array");
    }
    const auto definition = state_->owner_definition(owner);
    const auto& tables = scope().image(definition.image).tables();
    const auto coded = tables.column(definition.token, 3);
    if (!coded) {
        return 0;
    }
    constexpr Id tags[] = {type_def, 0x01000000, type_spec};
    if ((coded & 3) == 3) {
        reject(Error::BadImage, "Invalid base type token", definition.token);
    }
    return bind_type_in(owner, tags[coded & 3] | (coded >> 2));
}

bool InstantiationTable::requires_instance_init(MethodId id) const {
    const auto& body = method(id);
    if (body.flags & 0x10) return false;

    // The implementing class may override an interface default. Only the
    // actual body owner determines which closed type can be initialized.
    const auto owner = state_->owner_definition(body.owner);
    const auto& rows = scope().image(owner.image).tables();
    if ((rows.column(owner.token, 0) & 0x20) || is_value_type(body.owner)) {
        return true;
    }
    return (body.flags & 0x1800) == 0x1800 && type(body.result).element == 0x01 &&
           rows.string(rows.column(body.definition.token, 3)) == ".ctor";
}

bool InstantiationTable::is_value_type(TypeId id) const {
    const auto& info = type(id);
    if (info.element) {
        return info.element <= 0x0d || info.element == 0x16 || info.element == 0x18 || info.element == 0x19;
    }
    return state_->nominal_value(info.definition);
}

TypeId InstantiationTable::this_type(TypeId owner) {
    const auto element = type(owner).element;
    if (element == 0x01 || element == 0x0f || element == 0x10 || element == 0x1b) {
        throw Failure{Error::BadImage, "Invalid method receiver"};
    }
    return is_value_type(owner) ? byref(owner) : owner;
}

namespace {

Id initializer_token(const CliTables& tables, Definition definition) {
    const auto range = members(tables, definition.token, false);
    Id selected = 0;
    for (auto row = range.first; row < range.end; ++row) {
        const auto token = method_def | row;
        if (tables.string(tables.column(token, 3)) != ".cctor") {
            continue;
        }
        if (selected || (tables.column(token, 2) & 0x1810) != 0x1810) {
            reject(Error::BadImage, "Invalid type initializer declaration", token);
        }
        selected = token;
    }
    return selected;
}

}  // namespace

MethodId InstantiationTable::initializer(TypeId owner) {
    const State::Checkpoint checkpoint{*state_};
    const auto definition = state_->owner_definition(owner);
    const auto key = std::make_pair(definition.image, definition.token);
    auto& tokens = state_->initializer_tokens;
    auto found = tokens.find(key);
    if (found == tokens.end()) {
        const auto& rows = scope().image(definition.image).tables();
        found = tokens.emplace(key, initializer_token(rows, definition)).first;
    }
    const auto selected = found->second;
    if (!selected) {
        return 0;
    }
    const auto result = declared_method(owner, selected);
    const auto& info = method(result);
    if (!info.parameters.empty() || type(info.result).element != 1) {
        reject(Error::BadImage, "Invalid type initializer signature", selected);
    }
    return result;
}

bool InstantiationTable::valid_initializer(TypeId owner, TypeId module, MethodId id, bool before) const {
    const auto& state = *state_;
    if (!owner || owner > state.types.records.size()) return false;
    const auto& closed = type(owner);
    const auto def = closed.definition;
    if (!def.token || closed.open_definition) return false;
    const auto found = state.initializer_tokens.find({def.image, def.token});
    if (found == state.initializer_tokens.end()) return false;

    const auto global = state.types.find({def.image, type_def | 1, 0, {}});
    if (!global || module != (owner == global ? 0 : global)) return false;
    const auto& rows = scope().image(def.image).tables();
    if (before != (owner != global && (rows.column(def.token, 0) & 0x100000u))) return false;
    if (!found->second) return id == 0;
    if (!id || id != state.methods.find({def.image, found->second, owner, {}})) return false;
    const auto& info = method(id);
    return info.parameters.empty() && type(info.result).element == 1;
}

const TypeInstance& InstantiationTable::type(TypeId id) const {
    return state_->types.get(id);
}

const MethodInstance& InstantiationTable::method(MethodId id) const {
    return state_->methods.get(id);
}

const FieldInstance& InstantiationTable::field(FieldId id) const {
    return state_->fields.get(id);
}

const RelationIndex& InstantiationTable::relations(Id image) {
    return state_->relations.try_emplace(image, scope().image(image).tables()).first->second;
}

const RelationIndex* InstantiationTable::relations_if_present(Id image) const {
    const auto& index = state_->relations;
    const auto found = index.find(image);
    return found == index.end() ? nullptr : &found->second;
}

const BindingScope& InstantiationTable::scope() const {
    return state_->scope;
}

void GenericDependencies::charge() {
    if (!remaining_) {
        throw Failure{Error::LimitExceeded, "Generic inheritance proof budget exceeded"};
    }
    --remaining_;
}

void GenericDependencies::connect(Formal source, Formal target, bool grows) {
    charge();
    if (!graph_[source].emplace(target, grows).second) {
        return;
    }
    // Only a cycle containing a strict embedding produces infinitely
    // many distinct instances. A permutation alone has finite order.
    std::vector<Edge> pending{{target, grows}};
    std::set<Edge> seen;
    while (!pending.empty()) {
        const auto next = pending.back();
        pending.pop_back();
        if (next.first == source && next.second) {
            throw Failure{Error::BadImage, "Expanding generic inheritance",
                          unknown_offset, unknown_offset, std::get<1>(source), 0, std::get<0>(source)};
        }
        if (!seen.insert(next).second) {
            continue;
        }
        const auto found = graph_.find(next.first);
        if (found != graph_.end()) {
            for (const auto& edge : found->second) {
                charge();
                pending.emplace_back(edge.first, next.second || edge.second);
            }
        }
    }
}

void GenericDependencies::inspect(const BindingScope& scope, Definition source,
                                  const TypeSignature& type, std::vector<Formal>& slots, bool direct) {
    charge();
    if (type.element == 0x13) {
        // In I<Node<T>>, T flows unchanged to Node's argument but is
        // embedded for I. In I<Node<T[]>>, both edges grow.
        const Formal from{source.image, source.token, type.index};
        for (std::size_t i = 0; i < slots.size(); ++i) {
            connect(from, slots[i], !direct || i + 1 < slots.size());
        }
    } else if (type.element == 0x15) {
        const auto owner = scope.type(source.image, type.token);
        for (Id i = 0; i < type.children.size(); ++i) {
            slots.emplace_back(owner.image, owner.token, i);
            inspect(scope, source, type.children[i], slots, true);
            slots.pop_back();
        }
    } else {
        // Structural constructors including SZARRAY introduce an embedding.
        for (const auto& child : type.children) {
            inspect(scope, source, child, slots, false);
        }
    }
}

void GenericDependencies::record(InstantiationTable& table, TypeId type) {
    const auto& instance = table.type(type);
    const auto source = instance.definition;
    if (instance.arguments.empty() || !source.token || !checked_.emplace(source.image, source.token).second) {
        return;
    }
    // Resolve the original declaration expressions. Closing them over a
    // concrete instance erases the distinction between T and a constant.
    const auto& rows = table.scope().image(source.image).tables();
    const auto inspect_parent = [&](Id coded) {
        charge();
        if ((coded & 3u) == 2u) {
            const auto token = type_spec | (coded >> 2);
            const auto signature = metadata::parse_signature(rows.blob(rows.column(token, 0)),
                                                             SignatureKind::TypeSpec);
            std::vector<Formal> slots;
            inspect(table.scope(), source, signature.return_type, slots, false);
        }
    };
    inspect_parent(rows.column(source.token, 3));
    table.relations(source.image).interfaces.visit(source.token & row_mask, [&](Id token) {
        inspect_parent(rows.column(token, 1));
    });
}

}  // namespace novaclr::types
