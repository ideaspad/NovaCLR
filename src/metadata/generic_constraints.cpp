#include "metadata/generic_constraints.h"

#include "metadata/numeric_interfaces.h"
#include "metadata/assembly_refs.h"
#include "metadata/method_identity.h"
#include "metadata/public_type_access.h"

#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace novaclr::metadata {
namespace {

constexpr uint32_t mask = 0x00ffffff;
constexpr uint32_t max_arguments = 64;
constexpr uint32_t max_substitution_nodes = 4096;
constexpr std::string_view runtime =
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
constexpr std::string_view corelib =
    "System.Private.CoreLib, Version=10.0.0.0, Culture=neutral, PublicKeyToken=7cec85d7bea7798e, Flags=0";

[[noreturn]] void invalid(size_t at, const char* why) { throw ParseError{3, at, why}; }
[[noreturn]] void unsupported(size_t at, const char* why) { throw ParseError{5, at, why}; }

// Keep primitive arguments distinct through constraint checking, including
// when an interface argument is itself a method or type variable.
std::string_view primitive_name(ElementType kind) {
    switch (kind) {
    case ElementType::Boolean: return "Boolean";
    case ElementType::Char: return "Char";
    case ElementType::I1: return "SByte";
    case ElementType::U1: return "Byte";
    case ElementType::I2: return "Int16";
    case ElementType::U2: return "UInt16";
    case ElementType::I4: return "Int32";
    case ElementType::U4: return "UInt32";
    case ElementType::I8: return "Int64";
    case ElementType::U8: return "UInt64";
    case ElementType::NativeInt: return "IntPtr";
    case ElementType::NativeUInt: return "UIntPtr";
    case ElementType::R4: return "Single";
    case ElementType::R8: return "Double";
    case ElementType::String: return "String";
    case ElementType::Object: return "Object";
    default: return {};
    }
}

bool unsigned_value(std::string_view name) {
    return name == "Char" || name == "Byte" || name == "UInt16" ||
           name == "UInt32" || name == "UInt64" || name == "UIntPtr";
}

// A local INumberBase call can close over these framework value TypeRefs.
// Linked validation still follows the actual TypeDef and InterfaceImpls.
bool named_number(std::string_view name) {
    return name == "Half" || name == "Int128" || name == "UInt128";
}

bool numeric_value(std::string_view name) {
    return unsigned_value(name) || name == "SByte" || name == "Int16" || name == "Int32" ||
           name == "Int64" || name == "IntPtr" || name == "Single" || name == "Double" || name == "Decimal";
}

unsigned numeric_arity(std::string_view name) {
    return name == "IUnsignedNumber`1" ? 1u : scalar_interface_arity(name);
}

bool collection_interface(std::string_view name) {
    return name == "IEnumerable" || name == "ICollection" || name == "IList" ||
           name == "IStructuralComparable" || name == "IStructuralEquatable";
}

bool vector_interface(std::string_view name) {
    return name == "IEnumerable`1" || name == "ICollection`1" || name == "IList`1" ||
           name == "IReadOnlyCollection`1" || name == "IReadOnlyList`1";
}

bool set_interface(std::string_view name) {
    return name == "ISet`1" || name == "IReadOnlySet`1";
}

constexpr std::string_view key_value_pair_name = "KeyValuePair`2";

unsigned tuple_arity(std::string_view name) {
    constexpr std::string_view prefix = "ValueTuple`";
    if (name.size() != prefix.size() + 1 || name.substr(0, prefix.size()) != prefix ||
        name.back() < '1' || name.back() > '8') return 0;
    return static_cast<unsigned>(name.back() - '0');
}

bool value_tuple(std::string_view name) {
    return name == "ValueTuple" || tuple_arity(name) != 0;
}

bool dictionary_interface(std::string_view name) {
    return name == "IDictionary`2" || name == "IReadOnlyDictionary`2";
}

bool comparer_interface(std::string_view name) {
    return name == "IComparer`1" || name == "IEqualityComparer`1";
}

// Symbolic System declarations used without a registered framework view.
// Their slots are inputs except for a possible final result. Keep closure
// checks and variance on nested declarations on the same rules.
struct SystemVariant {
    size_t arity = 0;
    bool has_result = false;
    bool is_delegate = false;

    int position(size_t index) const { return has_result && index + 1 == arity ? 1 : -1; }
};

SystemVariant system_variant(std::string_view name) {
    if (name == "IObserver`1" || name == "IProgress`1") return {1, false, false};
    if (name == "IObservable`1") return {1, true, false};
    if (name == "Converter`2") return {2, true, true};
    // In .NET 10 both sender and event arguments are input slots.
    if (name == "EventHandler`2") return {2, false, true};
    if (name == "Comparison`1" || name == "Predicate`1" || name == "EventHandler`1") return {1, false, true};
    if (name == "Action" || name == "EventHandler" || name == "AsyncCallback") return {0, false, true};

    const bool action = name.substr(0, 7) == "Action`";
    if (!action && name.substr(0, 5) != "Func`") return {};
    // Only canonical metadata names: Action`1..16 and Func`1..17.
    const auto suffix = name.substr(action ? 7 : 5);
    if (suffix.empty() || suffix.size() > 2 || suffix.front() == '0') return {};
    size_t arity = 0;
    for (const char digit : suffix) {
        if (digit < '0' || digit > '9') return {};
        arity = arity * 10 + static_cast<size_t>(digit - '0');
    }
    if (arity > (action ? 16u : 17u)) return {};
    return {arity, !action, true};
}

unsigned interface_arity(std::string_view name) {
    if (dictionary_interface(name)) return 2;
    if (vector_interface(name) || set_interface(name) || name == "IEnumerator`1" || comparer_interface(name)) return 1;
    return numeric_arity(name);
}

bool number_implements(std::string_view type, std::string_view iface) {
    if (iface == "ISignedNumber`1") return !unsigned_value(type);
    if (iface == "IUnsignedNumber`1") return unsigned_value(type);
    if (type == "Decimal") {
        if (floating_interface(iface)) return iface == "IFloatingPoint`1" || iface == "IFloatingPointConstants`1";
        if (iface == "IBinaryNumber`1" || iface == "IBitwiseOperators`3") return false;
    }
    return numeric_supports(iface, type == "Single" || type == "Double" || type == "Decimal");
}

// Signed and unsigned primitive arrays with the same reduced element type
// are assignment-compatible. Their closed type identities remain distinct.
std::string_view reduced_integer(std::string_view name) {
    if (name == "SByte" || name == "Byte") return "Int8";
    if (name == "Int16" || name == "UInt16") return "Int16";
    if (name == "Int32" || name == "UInt32") return "Int32";
    if (name == "Int64" || name == "UInt64") return "Int64";
    if (name == "IntPtr" || name == "UIntPtr") return "IntPtr";
    return {};
}

// Pointer types cannot instantiate a generic parameter directly. An array
// may contain them, including complete function signatures with byref slots.
enum class Slot { Argument, Element, Pointee, Result, Parameter };
enum class Part { None, Pointer, Function, UnmanagedFunction, ByRef, Void, TypedByRef };

bool modifier(ElementType kind) {
    return kind == ElementType::RequiredModifier || kind == ElementType::OptionalModifier;
}

Part signature_part(const TypeNode& node, Slot slot) {
    const auto at = node.file_offset;
    if (slot == Slot::Argument) unsupported(at, "unsupported generic argument expression");
    const auto count = node.children.size();
    if (node.type_token || node.rank || !node.sizes.empty() || !node.lower_bounds.empty() || node.variable) {
        invalid(at, "invalid embedded signature node");
    }
    if (node.kind != ElementType::FunctionPointer && (node.calling_convention || node.required_parameter_count)) {
        invalid(at, "unexpected embedded calling convention");
    }
    switch (node.kind) {
    case ElementType::Pointer:
        if (count != 1) invalid(at, "invalid pointer operand");
        return Part::Pointer;
    case ElementType::FunctionPointer: {
        const auto flags = node.calling_convention;
        const auto kind = flags & 15;
        if (count > max_substitution_nodes) throw ParseError{7, at, "function pointer slot limit"};
        if (!count || (flags & 0x90) || ((flags & 0x40) && !(flags & 0x20)) ||
            (kind > 5 && kind != 9) || node.required_parameter_count >= count ||
            (kind != 5 && node.required_parameter_count != count - 1)) {
            invalid(at, "invalid embedded function signature");
        }
        // The signature tree retains the exact flags and custom modifiers.
        // Runtime type equality distinguishes managed from unmanaged, but
        // merges unmanaged calling conventions with identical slot types.
        if (kind == 5 || (flags & 0x60)) unsupported(at, "unsupported function pointer array convention");
        return kind ? Part::UnmanagedFunction : Part::Function;
    }
    case ElementType::ByRef:
        if (count != 1 || (slot != Slot::Result && slot != Slot::Parameter)) {
            invalid(at, "invalid embedded byref");
        }
        return Part::ByRef;
    case ElementType::Void:
        if (count || (slot != Slot::Pointee && slot != Slot::Result)) invalid(at, "invalid embedded void");
        return Part::Void;
    case ElementType::TypedByRef:
        if (count || slot == Slot::Element) invalid(at, "invalid embedded typed reference");
        return Part::TypedByRef;
    default: unsupported(at, "unsupported embedded signature node");
    }
}

Slot operand(ElementType kind, size_t index) {
    if (kind == ElementType::GenericInst) return Slot::Argument;
    if (kind == ElementType::FunctionPointer) return index ? Slot::Parameter : Slot::Result;
    return kind == ElementType::Pointer ? Slot::Pointee : Slot::Element;
}

// Local identities never compare equal to framework names. The latter are
// canonicalized only after checking their complete resolution scope.
struct Identity {
    uint32_t local = 0;
    std::string_view system{};
    bool sz_array = false; // A vector is distinct from a rank-one MD array.
    size_t module = 0; // Zero is the selected target. Other IDs belong to this closure only.
    uint32_t rank = 0; // The element identity is the only argument of an array.
    uint32_t variable = 0; // One-based only in the independent declaration check.
    Part part = Part::None; // A signature component never denotes a boxed object.
    bool operator<(Identity rhs) const {
        return std::tie(module, local, system, sz_array, rank, variable, part) <
               std::tie(rhs.module, rhs.local, rhs.system, rhs.sz_array, rhs.rank, rhs.variable, rhs.part);
    }
    bool operator==(Identity rhs) const {
        return module == rhs.module && local == rhs.local && system == rhs.system &&
               sz_array == rhs.sz_array && rank == rhs.rank && variable == rhs.variable && part == rhs.part;
    }
};

// Intern closed expressions by complete identity, never by spelling or size.
// A repeated !0 in a constructed base reuses an ID instead of copying a tree.
using Id = uint32_t;
using Args = std::vector<Id>;
struct Shape {
    Identity type;
    Args arguments;
    bool operator<(const Shape& rhs) const {
        return std::tie(type, arguments) < std::tie(rhs.type, rhs.arguments);
    }
};

struct Context {
    const Args& types;
    const Args& methods;
    GenericScope scope() const {
        return {static_cast<uint32_t>(types.size()), static_cast<uint32_t>(methods.size())};
    }
};

uint32_t decode(uint32_t coded) {
    constexpr uint32_t tags[] = {0x02000000, 0x01000000, 0x1b000000};
    return tags[coded & 3] | (coded >> 2); // checked by Tables
}

uint32_t declaring_type(const Tables& tables, uint32_t method) {
    uint32_t first = 1, last = tables.count(2) + 1;
    while (first < last) {
        const uint32_t mid = first + (last - first) / 2;
        if (tables.get(2, mid, 5) <= method) first = mid + 1;
        else last = mid;
    }
    if (first <= 1) invalid(tables.offset(6, method, 0), "method without type");
    return first - 1;
}

// All modules share the closure graph and its budgets. Table rows and
// GenericParam numbers remain scoped to the module that declared them.
struct Module {
    const PeView& pe;
    const Tables& tables;
    size_t index;
    std::map<uint32_t, Args> parameters{};
    std::map<uint32_t, bool> standard_scopes{};
    std::map<uint32_t, bool> bound_standard{};
    bool defines_corelib = false;

    Identity local(uint32_t rid) const { return {rid, {}, false, index}; }
};

// The original declaration and all edges are checked in this validation.
// None of the borrowed views or intermediate type handles escape the call.
struct ClosedPath {
    const std::vector<generic_detail::GenericDefinition>& steps;
    const std::vector<std::vector<TypeNode>>& expressions;
    const std::vector<TypeNode>& original;
    const TypeNode& head;
    // Foreign catalog slots follow only whole-variable substitutions.
    // The original slots are kept separately until both checks succeed.
    const std::vector<size_t>* projected = nullptr;
};

// The cursor is used only for the projected declaring trees. Constraints
// and inheritance edges read later still use the module declaring the edge.
struct OriginCursor {
    const std::vector<NamedArgumentOrigin>* entries;
    const ClosedPath* path = nullptr;
    const generic_detail::GenericDefinition* owner = nullptr;
    uint32_t nodes = 0;
    size_t names = 0;
    bool source = false;
    bool target = false;

    bool in_target(const TypeNode& node) {
        owner = nullptr;
        const auto at = node.file_offset;
        if (nodes >= max_substitution_nodes) throw ParseError{7, at, "declaring origin limit"};
        const auto index = nodes++;
        if (node.kind != ElementType::Class && node.kind != ElementType::ValueType && !modifier(node.kind)) {
            if (node.type_token) invalid(at, "unexpected declaring argument token");
            return false;
        }
        if (names >= entries->size()) invalid(at, "missing declaring argument origin");
        const auto& entry = entries->at(names++);
        if (entry.node_index != index || entry.type_token != node.type_token || !node.type_token) {
            invalid(at, "mismatched declaring argument origin");
        }
        if (entry.module == ArgumentModule::Hierarchy) {
            if (!path || entry.step >= path->expressions.size()) invalid(at, "invalid declaring edge");
            owner = &path->steps[entry.step];
            target = true;
            return false;
        }
        if (entry.step) invalid(at, "unexpected declaring edge");
        if (entry.module == ArgumentModule::Target && !path) {
            target = true;
            return true;
        }
        if (entry.module != ArgumentModule::Source) invalid(at, "invalid declaring argument scope");
        source = true;
        return false;
    }
};

bool contains_name(const std::vector<TypeNode>& checked) {
    for (const auto& node : checked) {
        if (node.type_token || contains_name(node.children)) return true;
    }
    return false;
}

bool contains_variable(const std::vector<TypeNode>& nodes) {
    for (const auto& node : nodes) {
        if (node.kind == ElementType::Var || contains_variable(node.children)) return true;
    }
    return false;
}

struct DeclaredVariable {
    uint32_t flags;
    bool reference;
    Args bounds{};
};

class Checker {
public:
    Checker(const PeView& pe, const Tables& tables, const generic_detail::LinkedModules* linked = nullptr)
        : target_{pe, tables, 0}, linked_(linked) {
        if (linked && (!linked->tables.belongs_to(linked->pe) || !linked->resolve)) {
            invalid(0, "invalid generic source");
        }
    }

    void validate(uint32_t owner, const std::vector<TypeNode>& arguments,
                  const std::vector<TypeNode>* declaring = nullptr, const TypeNode* head = nullptr,
                  bool arguments_from_source = false,
                  const std::vector<NamedArgumentOrigin>* origins = nullptr,
                  const ClosedPath* path = nullptr,
                  const generic_detail::Forwarding* forwarding = nullptr) {
        const uint32_t table = owner >> 24, rid = owner & mask;
        if (!target_.tables.belongs_to(target_.pe) || (table != 2 && table != 6) ||
            (declaring && table != 6) || !rid || rid > target_.tables.count(table)) {
            invalid(0, "invalid generic owner or module");
        }
        const size_t at = target_.tables.offset(table, rid, 0);
        if (arguments.size() > max_arguments || (declaring && declaring->size() > max_arguments)) {
            throw ParseError{7, at, "generic argument limit"};
        }
        index_parameters(target_);
        if ((arguments_from_source || path) && !linked_) invalid(at, "generic argument scope mismatch");
        if (origins && (!arguments_from_source || !declaring || origins->empty())) {
            invalid(at, "invalid mixed declaring scope");
        }
        auto& input = arguments_from_source || path ? register_module(linked_->pe, linked_->tables) : target_;
        const auto key = (rid << 1) | (table == 6 ? 1u : 0u);
        const bool constructed_member = declaring && !declaring->empty();
        if ((arguments.empty() && !constructed_member && !head) ||
            target_.parameters[key].size() != arguments.size()) {
            invalid(at, "generic argument count mismatch");
        }
        if (forwarding && (!declaring || (origins && !path) ||
            forwarding->declaring.size() != (path ? path->original.size() : declaring->size()) ||
            (path && (!path->projected || path->projected->size() != declaring->size())) ||
            forwarding->method.size() != arguments.size()))
            invalid(at, "inconsistent forwarded generic scope");
        const auto argument_module = [&](const TypeNode& node, size_t index, bool method,
                                          bool original = false) -> Module& {
            if (!forwarding) return input;
            const auto& slots = path && !original ? *path->projected : forwarding->declaring;
            const auto scope = (method ? forwarding->method : slots)[index];
            if (scope == SIZE_MAX) return input;
            const auto& view = forwarding->catalog.open(scope);
            auto& origin = register_module(view.pe, view.tables);
            if (!linked_ && !node.children.empty() && !generic_detail::forwarded_record(node))
                retained_ = &forwarding->catalog;
            // Array wrappers contain no tokens. Resolve the entire original
            // element tree in its retained scope. close() below still checks
            // every named leaf, constructed head and generic constraint.
            if (node.kind == ElementType::Array || node.kind == ElementType::SzArray) return origin;
            if (record_shape::record_head(node)) {
                const auto ref = node.children.front().type_token & mask;
                const auto& tables = origin.tables;
                if (!ref || ref > tables.count(1) || !standard_reference(origin, ref))
                    invalid(node.file_offset, "invalid forwarded value reference");
                const auto name = tables.string(tables.get(1, ref, 1));
                const auto ns = tables.string(tables.get(1, ref, 2));
                const auto arity = ns == "System" ? tuple_arity(name) : 0;
                const auto pair = ns == "System.Collections.Generic" && name == key_value_pair_name;
                if (pair ? !record_shape::closed(node, record_shape::int_pair)
                         : !arity || arity != node.children.size() - 1)
                    invalid(node.file_offset, "invalid forwarded value definition");
            } else if (node.kind != ElementType::ValueType || node.type_token >> 24 != 2 || !node.children.empty()) {
                invalid(node.file_offset, "invalid forwarded value definition");
            }
            return origin;
        };
        Args actual;
        for (const auto& node : arguments)
            actual.push_back(close(argument_module(node, actual.size(), true), node, {empty_, empty_}));
        const uint32_t type = table == 2 ? rid : declaring_type(target_.tables, rid);
        if (head && (head->type_token != (0x02000000u | type) ||
                     (head->kind != ElementType::Class && head->kind != ElementType::ValueType) ||
                     (head->kind == ElementType::ValueType) != is_value({type}))) {
            invalid(head->file_offset, "invalid generic member declaring type");
        }
        if (table == 2) {
            intern(named(target_, owner), actual, at);
        } else {
            Args type_args;
            if (declaring) {
                OriginCursor cursor{origins, path};
                for (const auto& node : *declaring) {
                    auto& owner_module = argument_module(node, type_args.size(), false);
                    type_args.push_back(close(owner_module, node, {empty_, empty_}, origins ? &cursor : nullptr));
                }
                if (origins && (cursor.names != origins->size() || !cursor.target ||
                                (!path && !cursor.source && !contains_name(arguments)))) {
                    invalid(at, "inconsistent mixed declaring origins");
                }
            } else if (!target_.parameters[type << 1].empty()) {
                unsupported(at, "unbound declaring type arguments");
            }
            if (declaring) {
                const auto projected = intern({type}, type_args, at);
                if (path) {
                    Args original;
                    for (const auto& node : path->original) {
                        auto& original_module = argument_module(node, original.size(), false, true);
                        original.push_back(close(original_module, node, {empty_, empty_}));
                    }
                    check_path(*path, std::move(original), projected, at);
                }
            }
            check(target_, key, {type_args, actual});
        }
        check_terms();
    }

    generic_detail::InterfaceMatch match_interface(const TypeNode& implemented, const TypeNode& requested) {
        using Match = generic_detail::InterfaceMatch;
        if (!linked_ || !target_.tables.belongs_to(target_.pe)) invalid(0, "invalid interface module");
        index_parameters(target_);
        auto& caller = register_module(linked_->pe, linked_->tables);
        const auto contract = [&](Module& module, const TypeNode& node) {
            if (node.kind != ElementType::GenericInst || node.children.size() < 2 ||
                node.children.front().kind != ElementType::Class)
                invalid(node.file_offset, "expected constructed interface");
            const auto id = close(module, node, {empty_, empty_});
            const auto type = shape(id).type;
            if (!type.local || !is_interface(type)) invalid(node.file_offset, "invalid interface definition");
            return id;
        };
        const auto actual = contract(target_, implemented);
        const auto expected = contract(caller, requested);
        check_terms();
        if (actual == expected) return Match::Exact;
        if (shape(actual).type == shape(expected).type) {
            return variant(shape(actual), shape(expected), 0) ? Match::Variant : Match::None;
        }
        // Follow the checked InterfaceImpl expressions in each declaring
        // scope. A parent can reorder arguments or fix them to a named type.
        return assignable(actual, expected, 0) ? Match::Inherited : Match::None;
    }

private:
    void check_terms() {
        // Substitution may discover further constructed types, including
        // self-references. Each distinct closure is checked exactly once.
        for (Id id = 0; id < terms_.size(); ++id) {
            const auto& term = shape(id);
            if (!term.type.local) continue;
            if (!term.arguments.empty() && !checked_path_.count(id)) {
                check(scope(term.type), term.type.local << 1, {term.arguments, empty_});
            }
            std::set<Identity> ancestors;
            hierarchy(id, ancestors);
        }
        for (size_t i = 0; i < declarations_.size(); ++i) check_declaration(declarations_[i]);
    }

public:
    // Use a separate set of terms for open declarations. Two different
    // parameters remain distinct even when this caller supplied Int32 for
    // both. Only their declared bounds may establish assignability.
    void validate_forwarding(const generic_detail::Forwarding& forwarding, uint32_t target_method,
                             const ClosedPath* path = nullptr) {
        index_parameters(target_);
        auto& source = linked_ ? register_module(linked_->pe, linked_->tables) : target_;
        const auto rid = forwarding.caller_method & mask;
        if (forwarding.caller_method >> 24 != 6 || !rid || rid > source.tables.count(6))
            invalid(0, "invalid forwarding method");
        const auto types = declare(source, declaring_type(source.tables, rid));
        const auto methods = declare(source, rid, &types);
        const Context context{types, methods};
        Args owners;
        Args arguments;
        for (const auto& node : forwarding.open_declaring) owners.push_back(close(source, node, context));
        for (const auto& node : forwarding.open_method) arguments.push_back(close(source, node, context));
        const auto method = target_method & mask;
        // A dependency can strengthen the bounds on the referenced type,
        // an intermediate type, or the method itself. Reapply each base
        // expression to the caller's open variables before testing the next.
        if (path) {
            for (size_t i = 0; i < path->expressions.size(); ++i) {
                const auto& step = path->steps[i];
                auto& derived = register_module(step.pe, step.tables);
                if (!owners.empty()) check(derived, step.rid << 1, {owners, empty_});
                Args next;
                for (const auto& node : path->expressions[i]) {
                    next.push_back(close(derived, node, {owners, empty_}));
                }
                owners = std::move(next);
            }
        }
        if (!owners.empty()) check(target_, declaring_type(target_.tables, method) << 1, {owners, empty_});
        if (!arguments.empty()) check(target_, (method << 1) | 1u, {owners, arguments});
    }

    void validate_edges(const ClosedPath& path) {
        index_parameters(target_);
        for (size_t i = 0; i < path.expressions.size(); ++i) {
            const auto& edge = path.expressions[i];
            if (!contains_variable(edge)) continue;
            const auto& child = path.steps[i];
            const auto& base = path.steps[i + 1];
            auto& derived = register_module(child.pe, child.tables);
            auto& parent = register_module(base.pe, base.tables);
            const auto variables = declare(derived, child.rid);
            Args projected;
            for (const auto& node : edge) projected.push_back(close(derived, node, {variables, empty_}));
            check(parent, base.rid << 1, {projected, empty_});
        }
        // A nested argument introduced by a base can carry bounds of its own.
        for (Id id = 0; id < terms_.size(); ++id) {
            const auto& term = shape(id);
            if (term.type.local && !term.arguments.empty()) {
                check(scope(term.type), term.type.local << 1, {term.arguments, empty_});
            }
        }
    }

private:
    Module& scope(Identity type) { return type.module ? modules_.at(type.module - 1) : target_; }

    Args declare(Module& module, uint32_t rid, const Args* owner = nullptr) {
        const auto& tables = module.tables;
        const auto key = (rid << 1) | (owner ? 1u : 0u);
        const auto& parameters = module.parameters[key];
        const auto first = variables_.size();
        Args terms;
        for (const auto row : parameters) {
            const auto flags = tables.get(42, row, 1);
            variables_.push_back({flags, (flags & 4) != 0});
            Identity variable;
            variable.variable = static_cast<uint32_t>(variables_.size());
            terms.push_back(intern(variable, {}, tables.offset(42, row, 1)));
            if (flags & 32) byref_like_.insert(variable);
        }
        for (uint32_t row = 1; row <= tables.count(44); ++row) {
            spend();
            const auto parameter = tables.get(44, row, 0);
            if (tables.get(42, parameter, 2) != key) continue;
            auto& variable = variables_.at(first + tables.get(42, parameter, 0));
            uint64_t edges = 0;
            const Context context{owner ? *owner : terms, owner ? terms : empty_};
            const auto required = bound(module, decode(tables.get(44, row, 1)), context, &edges, variable.flags);
            variable.bounds.push_back(required);
            const auto type = shape(required).type;
            if (!type.variable && !is_interface(type) && !is_value(type) && type.system != "Object" &&
                type.system != "ValueType" && type.system != "Enum") variable.reference = true;
        }
        return terms;
    }

    void check_path(const ClosedPath& path, Args original, Id projected, size_t at) {
        const auto& start = path.steps.front();
        auto& first = register_module(start.pe, start.tables);
        const auto type = first.local(start.rid);
        if (path.head.type_token && ((path.head.kind != ElementType::ValueType &&
             path.head.kind != ElementType::Class) ||
             (path.head.kind == ElementType::ValueType) != is_value(type))) {
            invalid(path.head.file_offset, "invalid referenced generic type");
        }
        auto current = intern(type, std::move(original), at);
        for (size_t index = 0; index < path.steps.size(); ++index) {
            const auto& step = path.steps[index];
            const auto& node = shape(current);
            if (!node.type.local || node.type.local != step.rid || &scope(node.type).tables != &step.tables) {
                throw ParseError{4, at, "generic inheritance path mismatch"};
            }
            if (!node.arguments.empty() && checked_path_.insert(current).second) {
                check(scope(node.type), step.rid << 1, {node.arguments, empty_});
            }
            if (index == path.expressions.size()) break;
            // Follow the original Extends row independently of the projected
            // tokens, using this definition's closed type parameter context.
            if (is_interface(node.type)) unsupported(at, "interface as generic class base");
            const auto& bases = parents(current);
            if (bases.empty()) invalid(at, "missing generic class base");
            current = bases.front();
        }
        if (current != projected) invalid(at, "inconsistent generic base projection");
    }

    Module& register_module(const PeView& pe, const Tables& tables) {
        if (!tables.belongs_to(pe)) invalid(0, "mismatched generic dependency");
        if (&tables == &target_.tables) return target_;
        const auto entry = indices_.emplace(&tables, modules_.size());
        if (entry.second) {
            spend();
            // References into the deque stay valid while a parent or a
            // constraint introduces another module during traversal.
            modules_.push_back(Module{pe, tables, modules_.size() + 1});
            index_parameters(modules_.back());
        }
        return modules_.at(entry.first->second);
    }

    void index_parameters(Module& module) {
        const auto& tables = module.tables;
        module.defines_corelib = tables.count(32) == 1 &&
            tables.string(tables.get(32, 1, 7)) == "System.Private.CoreLib" && token_identity(module.pe, tables) == corelib;
        if (tables.count(42) > 65536) {
            throw ParseError{7, tables.count_offset(42), "generic parameter index limit"};
        }
        for (uint32_t row = 1; row <= tables.count(42); ++row) {
            spend();
            const auto key = tables.get(42, row, 2);
            auto& params = module.parameters[key];
            if (tables.get(42, row, 0) != params.size()) {
                invalid(tables.offset(42, row, 0), "inconsistent GenericParam order");
            }
            // The closure budget applies to the owner being instantiated.
            // An unrelated wide declaration is still valid metadata.
            params.push_back(row);
        }
    }

    void check(Module& module, uint32_t key, Context context) {
        const auto& tables = module.tables;
        const auto& parameters = module.parameters.at(key);
        const bool method = (key & 1) != 0;
        const auto& args = method ? context.methods : context.types;
        const auto arity = static_cast<uint32_t>(args.size());
        // A variable-to-variable constraint is an edge. Generic interface
        // constraints such as IComparable<T> do not create a dependency cycle.
        std::vector<uint64_t> edges(arity);
        for (uint32_t index = 0; index < arity; ++index) {
            const auto param = parameters[index];
            const auto flags = tables.get(42, param, 1);
            const auto offset = tables.offset(42, param, 1);
            if ((flags & ~0x3fu) || (flags & 3) == 3 || (method && (flags & 3)) ||
                (flags & 12) == 12) invalid(offset, "invalid GenericParam flags");
            if ((flags & 3) && !variant_type(module.local(key >> 1))) invalid(offset, "variant class parameter");
            const auto actual = shape(args[index]).type;
            // AllowByRefLike permits a ref struct in this parameter only.
            // It does not authorize boxing or storage in an array.
            if (!(flags & 0x20) && byref_like_.count(actual)) {
                unsupported(offset, "byref-like generic argument");
            }
            const bool value = is_value(actual);
            if (((flags & 4) && !reference_type(actual)) || ((flags & 8) && (!value || actual.system == "Nullable`1")) ||
                ((flags & 16) && !value && !constructible(actual))) {
                unsupported(offset, "generic special constraint failed");
            }
            std::set<uint32_t> seen;
            for (uint32_t row = 1; row <= tables.count(44); ++row) {
                spend();
                if (tables.get(44, row, 0) != param) continue;
                const size_t pos = tables.offset(44, row, 1);
                const uint32_t token = decode(tables.get(44, row, 1));
                if (!seen.insert(token).second) invalid(pos, "duplicate generic constraint");
                const Id required = bound(module, token, context, &edges[index], flags);
                if (!assignable(args[index], required, 0)) unsupported(pos, "generic type constraint failed");
            }
        }
        for (uint32_t k = 0; k < arity; ++k) {
            for (auto& row : edges) {
                if (row & (uint64_t{1} << k)) row |= edges[k];
            }
        }
        for (uint32_t i = 0; i < arity; ++i) {
            if (edges[i] & (uint64_t{1} << i)) {
                invalid(tables.offset(42, parameters[i], 0), "cyclic generic constraints");
            }
        }
    }

    void spend(uint32_t count = 1) {
        if (count > remaining_) throw ParseError{7, 0, "generic constraint traversal limit"};
        remaining_ -= count;
    }

    bool standard_reference(Module& module, uint32_t rid) {
        const auto& tables = module.tables;
        const auto scope = tables.get(1, rid, 0);
        if ((scope & 3) != 2) return false;
        const auto entry = module.standard_scopes.try_emplace(scope >> 2, false);
        if (entry.second) {
            const auto identity = token_reference_identity(module.pe, tables, scope >> 2);
            entry.first->second = generic_detail::standard_library(identity);
        }
        if (!entry.first->second) return false;
        if (linked_ && linked_->check_standard) {
            const auto bound = module.bound_standard.try_emplace(rid, false);
            if (bound.second) bound.first->second = linked_->check_standard(module.pe, tables, 0x01000000u | rid);
        }
        return true;
    }

    bool bound_standard(const Module& module, uint32_t rid) const {
        const auto loaded = module.bound_standard.find(rid);
        return loaded != module.bound_standard.end() && loaded->second;
    }

    bool standard_type(std::string_view ns, std::string_view name) const {
        if (ns == "System.Numerics") return numeric_interface_arity(name) || name == "IUnsignedNumber`1";
        if (ns == "System.Collections") return collection_interface(name) || name == "IEnumerator";
        if (ns == "System.Collections.Generic") return vector_interface(name) || name == "IEnumerator`1";
        if (ns != "System") return false;
        return name == "Object" || name == "Exception" || numeric_value(name) || name == "String" ||
               name == "Boolean" || parsing_interface(name) || name == "DateTime" || name == "Array" ||
               name == "ICloneable" || name == "ValueType" || name == "Enum" || name == "Delegate" ||
               name == "MulticastDelegate" || name == "Nullable`1" || name == "IComparable" ||
               name == "IComparable`1" || name == "IEquatable`1" || name == "IConvertible" ||
               name == "IFormattable" || name == "ISpanFormattable" ||
               name == "IUtf8SpanFormattable" || name == "IDisposable";
    }

    Identity definition(Module& module, uint32_t rid, size_t at) {
        const auto& tables = module.tables;
        if (rid <= 1 || rid > tables.count(2)) invalid(at, "invalid constraint definition");
        // In the real CoreLib, Object and the generic interface declarations
        // are TypeDefs in the same module as their implementations. Unify
        // only these verified definitions with the built-in CLI identities.
        if (module.defines_corelib && (tables.get(2, rid, 0) & 7) == 1) {
            const auto name = tables.string(tables.get(2, rid, 1));
            if (standard_type(tables.string(tables.get(2, rid, 2)), name)) return {0, name};
        }
        return module.local(rid);
    }

    Identity external_definition(Module& module, uint32_t token, size_t at) {
        // A local MethodDef can receive a forwarded array whose element
        // is a TypeRef in another image. Resolve against that exact scope,
        // preserving the ordinary single-module rules for framework types.
        if (!linked_ && retained_) {
            const auto origin = retained_->find(module.pe, module.tables);
            if (!origin) unsupported(at, "unregistered forwarded constraint scope");
            const auto ref = read_reference_path(module.tables, token);
            const auto resolved = retained_->resolve_scope(*origin, ref.assembly_ref, ref.type);
            const auto& view = retained_->open(resolved.module);
            if (!PublicTypeAccess(view.tables).visible(resolved.type_rid))
                unsupported(at, "non-public forwarded constraint");
            return register_module(view.pe, view.tables).local(resolved.type_rid);
        }
        if (!linked_) unsupported(at, "unresolved constraint assembly");
        const auto resolved = linked_->resolve(module.pe, module.tables, token, at);
        auto& owner = register_module(resolved.pe, resolved.tables);
        if (resolved.rid <= 1 || resolved.rid > owner.tables.count(2)) invalid(at, "invalid dependency definition");
        return owner.local(resolved.rid);
    }

    Identity named(Module& module, uint32_t token) {
        const auto& tables = module.tables;
        const uint32_t rid = token & mask;
        if (token >> 24 == 2) return definition(module, rid, 0);
        if (token >> 24 != 1) invalid(0, "invalid named constraint type");
        const auto at = tables.offset(1, rid, 0);
        if (standard_reference(module, rid)) {
            const auto name = tables.string(tables.get(1, rid, 1));
            const auto ns = tables.string(tables.get(1, rid, 2));
            if (standard_type(ns, name)) return {0, name};
            // The exact framework identity was checked above. Use the
            // existing single-image rules only for an unbound framework.
            // A registered definition still supplies its own flags and bases.
            if (!linked_ || (linked_->allow_unbound_interfaces && !bound_standard(module, rid))) {
                if (ns == "System.Collections.Generic" &&
                    (comparer_interface(name) || set_interface(name) ||
                     dictionary_interface(name) || name == key_value_pair_name)) return {0, name};
                // Keep each element's original module and token. Only the
                // unbound standard tuple declaration is shared across edges.
                if (ns == "System" && value_tuple(name)) return {0, name};
                if (ns == "System.Runtime.CompilerServices" && name == "ITuple") return {0, name};
            }
            if (!linked_ && ns == "System") {
                if (named_number(name)) return {0, name};
                if (name == "EventArgs" || name == "Progress`1") return {0, name};
                const auto signature = system_variant(name);
                if (signature.arity || signature.is_delegate) return {0, name};
            }
            if (!bound_standard(module, rid)) {
                unsupported(tables.offset(1, rid, 1), "unknown framework constraint type");
            }
        }
        const auto id = external_definition(module, token, at);
        return definition(scope(id), id.local, at);
    }

    void check_modifier(Module& module, const TypeNode& node) {
        // Modifiers keep their original tokens in the returned tree. They
        // do not add a type argument to the runtime function pointer.
        const auto token = node.type_token;
        const auto rid = token & mask;
        const auto table = token >> 24;
        if ((table != 1 && table != 2) || !rid || rid > module.tables.count(table)) {
            invalid(node.file_offset, "embedded modifier type outside module");
        }
        if (token >> 24 == 1 && standard_reference(module, rid)) {
            if (bound_standard(module, rid)) return; // checked by this context's resolver
            const auto& t = module.tables;
            const auto ns = t.string(t.get(1, rid, 2));
            const auto name = t.string(t.get(1, rid, 1));
            if (ns == "System.Runtime.InteropServices" && (name == "InAttribute" || name == "OutAttribute")) return;
            if (ns == "System.Runtime.CompilerServices" &&
                (name == "CallConvCdecl" || name == "CallConvStdcall" || name == "CallConvThiscall" ||
                 name == "CallConvFastcall" || name == "CallConvSuppressGCTransition" ||
                 name == "CallConvMemberFunction" || name == "RequiresLocationAttribute")) return;
            unsupported(node.file_offset, "unknown framework signature modifier");
        }
        named(module, token);
    }

    bool is_value(Identity id) {
        if (id.variable) return (variables_.at(id.variable - 1).flags & 8) != 0;
        if (!id.local) return numeric_value(id.system) || id.system == "Boolean" || named_number(id.system) ||
                              id.system == "DateTime" || id.system == "Nullable`1" ||
                              id.system == key_value_pair_name || value_tuple(id.system);
        auto& module = scope(id);
        const uint32_t base = module.tables.get(2, id.local, 3);
        if (!base || (base & 3) == 2) return false;
        const auto name = named(module, decode(base)).system;
        return name == "ValueType" || name == "Enum";
    }

    bool reference_type(Identity id) {
        return id.variable ? variables_.at(id.variable - 1).reference : id.part == Part::None && !is_value(id);
    }

    bool is_ref_struct(Identity id) {
        const auto& tables = scope(id).tables;
        const auto type = id.local;
        for (uint32_t row = 1; row <= tables.count(12); ++row) {
            spend();
            if (tables.get(12, row, 0) != ((type << 5) | 3u)) continue;
            const auto ctor = tables.get(12, row, 1);
            uint32_t table, owner;
            if ((ctor & 7) == 2) {
                table = 2;
                owner = declaring_type(tables, ctor >> 3);
            } else if ((ctor & 7) == 3) {
                const auto parent = tables.get(10, ctor >> 3, 0);
                if ((parent & 7) > 1) continue;
                table = (parent & 7) == 1 ? 1u : 2u;
                owner = parent >> 3;
            } else continue;
            if (tables.string(tables.get(table, owner, 1)) == "IsByRefLikeAttribute" &&
                tables.string(tables.get(table, owner, 2)) == "System.Runtime.CompilerServices") {
                return true;
            }
        }
        return false;
    }

    bool constructible(Identity id) {
        if (id.variable) return (variables_.at(id.variable - 1).flags & 16) != 0;
        if (!id.local) {
            return id.system == "Object" || id.system == "Exception" ||
                   id.system == "EventArgs" || id.system == "Progress`1";
        }
        const auto& module = scope(id);
        const auto& tables = module.tables;
        if (tables.get(2, id.local, 0) & 0xa0) return false; // abstract or interface
        const uint32_t end = id.local == tables.count(2) ? tables.count(6) + 1 :
                             tables.get(2, id.local + 1, 5);
        for (uint32_t row = tables.get(2, id.local, 5); row < end; ++row) {
            spend();
            if ((tables.get(6, row, 2) & 0x1817) != 0x1806 ||
                tables.string(tables.get(6, row, 3)) != ".ctor") continue;
            const auto sig = tables.blob(tables.get(6, row, 4));
            const auto* bytes = module.pe.bytes().data() + sig.offset;
            if (sig.size == 3 && bytes[0] == 0x20 && !bytes[1] && bytes[2] == 1) return true;
        }
        return false;
    }

    const Shape& shape(Id id) const { return *terms_.at(id); }

    bool is_interface(Identity id) {
        if (id.local) return (scope(id).tables.get(2, id.local, 0) & 0x20) != 0;
        const auto name = id.system;
        const auto signature = system_variant(name);
        if (signature.arity && !signature.is_delegate) return true;
        if (interface_arity(name) || collection_interface(name) || name == "ICloneable" ||
            name == "IEnumerator" || name == "ITuple") return true;
        return name == "IComparable" || name == "IComparable`1" || name == "IEquatable`1" ||
               name == "IConvertible" || name == "IFormattable" || name == "ISpanFormattable" ||
               name == "IUtf8SpanFormattable" || name == "IDisposable";
    }

    bool variant_type(Identity type) {
        if (is_interface(type)) return true;
        auto& module = scope(type);
        const auto base = module.tables.get(2, type.local, 3);
        return base && (base & 3) != 2 && named(module, decode(base)).system == "MulticastDelegate";
    }

    // +1 is an output position, -1 an input position, and 0 an invariant
    // position. Nesting composes these signs, including two reversals.
    int variance(const Module& module, uint32_t parameter) const {
        const auto& tables = module.tables;
        const auto flags = tables.get(42, parameter, 1) & 3;
        if (flags == 3) invalid(tables.offset(42, parameter, 1), "invalid variance flags");
        return flags == 2 ? -1 : static_cast<int>(flags);
    }

    void enqueue_declaration(Identity type) {
        if (declared_.insert(type).second) declarations_.push_back(type);
    }

    int nested_variance(Module& module, uint32_t token, size_t arity, size_t index, size_t at) {
        const auto rid = token & mask;
        const auto& tables = module.tables;
        if (token >> 24 != 1 || !standard_reference(module, rid) || bound_standard(module, rid)) {
            // A registered definition takes precedence over symbolic rules,
            // including a facade forwarded to a CoreLib TypeDef. Do not
            // replace a missing view with a guessed variance.
            const auto id = token >> 24 == 2 ? module.local(rid) : external_definition(module, token, at);
            auto& owner = scope(id);
            const auto& params = owner.parameters[id.local << 1];
            if (params.size() != arity) invalid(at, "invalid nested generic arity");
            enqueue_declaration(id);
            return variance(owner, params[index]);
        }
        const auto ns = tables.string(tables.get(1, rid, 2));
        const auto name = tables.string(tables.get(1, rid, 1));
        if (ns == "System") {
            const auto signature = system_variant(name);
            if (arity && signature.arity == arity) return signature.position(index);
            if (arity == 1 && name == "IComparable`1") return -1;
            if (arity && tuple_arity(name) == arity) return 0;
            if (arity == 1 && (name == "IEquatable`1" || name == "Nullable`1" || name == "Progress`1")) return 0;
        }
        if (ns == "System.Collections.Generic" && arity == 2 &&
            (dictionary_interface(name) || name == key_value_pair_name)) return 0;
        if (ns == "System.Collections.Generic" && arity == 1) {
            if (name == "IEnumerable`1" || name == "IEnumerator`1" ||
                name == "IReadOnlyCollection`1" || name == "IReadOnlyList`1") return 1;
            if (comparer_interface(name)) return -1;
            if (name == "IList`1" || name == "ICollection`1" || set_interface(name)) return 0;
        }
        unsupported(at, "unknown nested generic declaration");
    }

    bool uses_variant(const Module& module, const TypeNode& node, const Args& params) {
        spend();
        if (node.kind == ElementType::Var) return variance(module, params.at(node.variable)) != 0;
        for (const auto& child : node.children) {
            if (uses_variant(module, child, params)) return true;
        }
        return false;
    }

    void position(Module& module, const TypeNode& node, const Args& params, int sign) {
        spend();
        if (node.kind == ElementType::Var) {
            const int declared = variance(module, params.at(node.variable));
            if (declared && declared != sign) invalid(node.file_offset, "illegal variant parameter position");
            return;
        }
        if (node.kind == ElementType::GenericInst) {
            const uint32_t token = node.children.front().type_token;
            const size_t arity = node.children.size() - 1;
            for (size_t i = 0; i < arity; ++i) {
                const auto& child = node.children[i + 1];
                if (!uses_variant(module, child, params)) continue;
                const int nested = nested_variance(module, token, arity, i, node.file_offset);
                position(module, child, params, sign * nested);
            }
            return;
        }
        // Array elements and custom modifiers preserve the outer position.
        // A managed reference or pointer exposes both reads and writes.
        if (node.kind == ElementType::ByRef || node.kind == ElementType::Pointer ||
            node.kind == ElementType::FunctionPointer) sign = 0;
        for (const auto& child : node.children) position(module, child, params, sign);
    }

    void specification_position(Module& module, uint32_t coded, const Args& params, uint32_t arity, int sign) {
        const auto& tables = module.tables;
        if ((coded & 3) != 2) return;
        spend(tables.count(42) + 1);
        const GenericScope scope{static_cast<uint32_t>(params.size()), arity};
        const auto spec = read_type_spec(module.pe, tables, decode(coded), scope);
        position(module, spec.type, params, sign);
    }

    TypeNode method_slots(const Module& module, uint32_t method, SignatureContext scope) {
        const auto& tables = module.tables;
        const auto sig = tables.blob(tables.get(6, method, 4));
        if (sig.size > 65536) throw ParseError{7, sig.offset, "variance signature limit"};
        spend(static_cast<uint32_t>(sig.size));
        return generic_detail::slots(module.pe, sig, scope, (tables.get(6, method, 2) & 0x10) != 0);
    }

    void check_declaration(Identity id) {
        auto& module = scope(id);
        const auto& tables = module.tables;
        const auto type = id.local;
        const auto& params = module.parameters.at(type << 1);
        bool has_variance = false;
        for (uint32_t parameter : params) {
            if (variance(module, parameter)) has_variance = true;
        }
        if (!has_variance) return;
        if (!variant_type(id)) invalid(tables.offset(2, type, 0), "variance on ordinary class");
        for (uint32_t row = 1; row <= tables.count(9); ++row) {
            spend();
            if (tables.get(9, row, 0) == type) {
                specification_position(module, tables.get(9, row, 1), params, 0, 1);
            }
        }
        const auto end = type == tables.count(2) ? tables.count(6) + 1 : tables.get(2, type + 1, 5);
        for (uint32_t method = tables.get(2, type, 5); method < end; ++method) {
            spend();
            // Virtual slots include static abstract interface declarations.
            // Ordinary static helpers do not participate in variance.
            if (!(tables.get(6, method, 2) & 0x40)) continue;
            const auto key = (method << 1) | 1;
            const auto found = module.parameters.find(key);
            const auto arity = found == module.parameters.end() ? 0u : static_cast<uint32_t>(found->second.size());
            const auto slots = method_slots(module, method, {tables.count(2), tables.count(1),
                                                            static_cast<uint32_t>(params.size()), arity});
            for (size_t i = 0; i < slots.children.size(); ++i) {
                position(module, slots.children[i], params, i == 0 ? 1 : -1);
            }
            if (!arity) continue;
            for (uint32_t row = 1; row <= tables.count(44); ++row) {
                spend();
                if (tables.get(42, tables.get(44, row, 0), 2) == key) {
                    specification_position(module, tables.get(44, row, 1), params, arity, -1);
                }
            }
        }
    }

    // In .NET 10 every slot of these standard declarations carries
    // AllowByRefLike. Only single-image checks use this symbolic rule.
    // Arrays and unrecognized declarations have no such permission.
    bool allows_byref_like(std::string_view name) const {
        if (linked_) return false;
        return name == "IComparable`1" || name == "IEquatable`1" ||
               name == "IEnumerable`1" || name == "IEnumerator`1" ||
               comparer_interface(name) || system_variant(name).is_delegate;
    }

    Id intern(Identity type, Args arguments, size_t at) {
        spend();
        size_t arity;
        if (type.local) {
            arity = scope(type).parameters[type.local << 1].size();
        } else if (type.system == key_value_pair_name) {
            arity = 2;
        } else if (type.rank || type.system == "IComparable`1" || type.system == "IEquatable`1" ||
                   type.system == "Nullable`1" || type.system == "Progress`1") {
            arity = 1;
        } else {
            arity = system_variant(type.system).arity;
            if (!arity) arity = tuple_arity(type.system);
            if (!arity) arity = interface_arity(type.system);
        }
        if (type.part == Part::None && arguments.size() != arity) invalid(at, "unbound or mismatched type arity");
        // Local definitions use their own GenericParam flags in check().
        // An outer slot never grants permission to the inner declaration.
        if (!type.local && type.part == Part::None && !byref_like_.empty()) {
            for (const auto argument : arguments) {
                if (byref_like_.count(shape(argument).type) && !allows_byref_like(type.system)) {
                    unsupported(at, "byref-like nested argument");
                }
            }
        }
        // Both T in Nullable<T> and TRest in the eight-slot ValueTuple
        // have a non-nullable value constraint. Closure does not execute
        // the tuple constructor or impose its additional runtime checks.
        if (type.system == "Nullable`1" || type.system == "ValueTuple`8") {
            const auto argument = shape(arguments.back()).type;
            if (!is_value(argument) || argument.system == "Nullable`1") {
                unsupported(at, type.system == "Nullable`1" ? "Nullable requires a non-nullable value type" :
                            "ValueTuple rest requires a non-nullable value type");
            }
        }
        const auto id = static_cast<Id>(terms_.size());
        const auto entry = index_.emplace(Shape{type, std::move(arguments)}, id);
        if (!entry.second) return entry.first->second;
        if (id >= 4096) throw ParseError{7, at, "closed generic type limit"};
        terms_.push_back(&entry.first->first);
        if (type.local && arity) enqueue_declaration(type);
        if (type.local && is_value(type) && is_ref_struct(type)) byref_like_.insert(type);
        return id;
    }

    Identity expression(Module& module, const TypeNode& node, OriginCursor* origins, Slot slot) {
        const auto at = node.file_offset;
        bool in_target = origins && origins->in_target(node);
        if (const auto name = primitive_name(node.kind); !name.empty()) {
            if (node.type_token || !node.children.empty()) invalid(at, "invalid primitive argument");
            return {0, name};
        }
        switch (node.kind) {
        case ElementType::Array:
        case ElementType::SzArray: {
            const auto vector = node.kind == ElementType::SzArray;
            const uint32_t rank = vector ? 1u : node.rank;
            if (node.children.size() != 1 || !rank || (vector && node.rank) ||
                node.lower_bounds.size() > node.rank || node.sizes.size() > node.rank) {
                invalid(at, "invalid generic array shape");
            }
            if (rank > 32) unsupported(at, "generic array rank limit");
            return {0, {}, vector, 0, rank};
        }
        case ElementType::Class:
        case ElementType::ValueType:
        case ElementType::GenericInst: {
            const bool instance = node.kind == ElementType::GenericInst;
            if (instance && node.children.size() < 2) invalid(at, "missing constructed arguments");
            const auto& head = instance ? node.children.front() : node;
            if (!head.children.empty()) invalid(head.file_offset, "invalid named argument leaf");
            if (instance && origins) in_target = origins->in_target(head);
            auto& owner = origins && origins->owner ?
                register_module(origins->owner->pe, origins->owner->tables) : (in_target ? target_ : module);
            const auto type = named(owner, head.type_token);
            if ((head.kind != ElementType::Class && head.kind != ElementType::ValueType) ||
                (head.kind == ElementType::ValueType) != is_value(type)) {
                invalid(at, "generic argument kind mismatch");
            }
            if (node.children.size() > max_arguments + 1) throw ParseError{7, at, "generic arity limit"};
            return type;
        }
        case ElementType::RequiredModifier:
        case ElementType::OptionalModifier: {
            if (slot == Slot::Argument) unsupported(at, "unsupported generic argument modifier");
            if (!node.type_token || node.children.size() != 1) invalid(at, "invalid embedded modifier");
            spend();
            auto& owner = origins && origins->owner ?
                register_module(origins->owner->pe, origins->owner->tables) : (in_target ? target_ : module);
            check_modifier(owner, node);
            return {};
        }
        default: {
            Identity type;
            type.part = signature_part(node, slot);
            return type;
        }
        }
    }

    // Visit names in preorder, then intern complete shapes in postorder.
    // Keep the 64-level budget independent of the native or Wasm stack.
    Id close(Module& module, const TypeNode& root, Context context, OriginCursor* origins = nullptr) {
        struct Frame {
            const TypeNode* node;
            Slot slot;
            Identity type{};
            Args arguments{};
            size_t next = 0;
        };
        std::vector<Frame> frames;
        frames.push_back({&root, Slot::Argument});
        Id result = 0;
        while (!frames.empty()) {
            auto& frame = frames.back();
            const auto& node = *frame.node;
            const auto at = node.file_offset;
            if (!frame.next) {
                if (node.kind == ElementType::Var || node.kind == ElementType::MethodVar) {
                    if (origins) origins->in_target(node);
                    if (node.type_token || !node.children.empty()) invalid(at, "invalid generic variable");
                    const auto& args = node.kind == ElementType::Var ? context.types : context.methods;
                    if (node.variable >= args.size()) unsupported(at, "unbound generic variable");
                    result = args[node.variable];
                    frames.pop_back();
                    continue;
                }
                frame.type = expression(module, node, origins, frame.slot);
                // expression() already consumed the GenericInst head.
                if (node.kind == ElementType::GenericInst) frame.next = 1;
            } else if (!modifier(node.kind)) {
                frame.arguments.push_back(result);
            }
            if (frame.next < node.children.size()) {
                const auto index = frame.next++;
                const auto& child = node.children[index];
                if (frames.size() >= 64) throw ParseError{7, child.file_offset, "generic expression depth"};
                const auto slot = modifier(node.kind) ? frame.slot : operand(node.kind, index);
                frames.push_back({&child, slot});
                continue;
            }
            // Modifiers are validated above and retain the operand's identity.
            if (!modifier(node.kind)) result = intern(frame.type, std::move(frame.arguments), at);
            frames.pop_back();
        }
        return result;
    }

    Id bound(Module& module, uint32_t token, Context context, uint64_t* edges = nullptr, uint32_t flags = 0) {
        const auto& tables = module.tables;
        if (token >> 24 != 27) return intern(named(module, token), {}, 0);
        spend(tables.count(42) + 1);
        const auto spec = read_type_spec(module.pe, tables, token, context.scope());
        const auto& node = spec.type;
        // C# marks the struct constraint for unmanaged with a modreq on
        // System.ValueType. At run time MakeGenericMethod checks the normal
        // non-nullable value constraint, not whether every field is unmanaged.
        if (edges && (flags & 8) && node.kind == ElementType::RequiredModifier && node.children.size() == 1) {
            const auto table = node.type_token >> 24;
            const auto rid = node.type_token & mask;
            const auto& child = node.children.front();
            // The framework itself uses a local TypeDef for UnmanagedType.
            // An identically named definition in a consumer is not a marker.
            const bool framework = (table == 1 && standard_reference(module, rid)) ||
                (table == 2 && module.defines_corelib && (tables.get(2, rid, 0) & 7u) == 1);
            if (framework && tables.string(tables.get(table, rid, 2)) == "System.Runtime.InteropServices" &&
                tables.string(tables.get(table, rid, 1)) == "UnmanagedType" && child.kind == ElementType::Class &&
                named(module, child.type_token).system == "ValueType") return close(module, child, context);
        }
        if (node.kind == ElementType::SzArray || node.kind == ElementType::Array)
            unsupported(node.file_offset, "array as explicit type bound");
        if (node.kind == ElementType::Var || node.kind == ElementType::MethodVar) {
            if (!edges) invalid(node.file_offset, "variable as inheritance target");
            if (node.kind == ElementType::MethodVar || context.methods.empty()) {
                *edges |= uint64_t{1} << node.variable;
            }
        }
        return close(module, node, context);
    }

    const Args& parents(Id id) {
        const auto cached = parents_.find(id);
        if (cached != parents_.end()) return cached->second;
        const auto& term = shape(id);
        const auto type = term.type.local;
        auto& module = scope(term.type);
        const auto& tables = module.tables;
        const Context context{term.arguments, empty_};
        Args result;
        const auto base = tables.get(2, type, 3);
        const size_t at = tables.offset(2, type, 3);
        if (is_interface(term.type) != (base == 0)) invalid(at, "invalid class or interface base");
        if (base) {
            const Id parent = bound(module, decode(base), context);
            const auto target = shape(parent).type;
            if (is_interface(target) ||
                (target.local && (scope(target).tables.get(2, target.local, 0) & 0x100)) ||
                target.rank || is_value(target) || target.system == "String" || target.system == "Array" ||
                system_variant(target.system).is_delegate) {
                invalid(at, "invalid generic base class");
            }
            result.push_back(parent);
        }
        for (uint32_t row = 1; row <= tables.count(9); ++row) {
            spend();
            if (tables.get(9, row, 0) != type) continue;
            const auto iface = bound(module, decode(tables.get(9, row, 1)), context);
            if (!is_interface(shape(iface).type)) {
                invalid(tables.offset(9, row, 1), "non-interface in InterfaceImpl");
            }
            result.push_back(iface);
        }
        return parents_.emplace(id, std::move(result)).first->second;
    }

    void hierarchy(Id id, std::set<Identity>& path) {
        spend();
        const auto type = shape(id).type;
        if (!type.local) return;
        const auto at = scope(type).tables.offset(2, type.local, 3);
        if (path.size() >= 64) throw ParseError{7, at, "constraint depth"};
        if (!path.insert(type).second) invalid(at, "cyclic inheritance");
        if (checked_.insert(id).second) {
            for (const Id parent : parents(id)) hierarchy(parent, path);
        }
        path.erase(type);
    }

    bool variant(const Shape& source, const Shape& target, unsigned depth) {
        const auto owner = source.type.local;
        if (!owner || !(source.type == target.type) || source.arguments.empty() ||
            !variant_type(source.type)) return false;
        const auto& module = scope(source.type);
        const auto& params = module.parameters.at(owner << 1);
        for (size_t i = 0; i < params.size(); ++i) {
            const Id a = source.arguments[i], b = target.arguments[i];
            if (a == b) continue;
            if (!reference_type(shape(a).type) || !reference_type(shape(b).type)) return false;
            // Covariance compares source to target. Contravariance reverses
            // that relation. An invariant parameter requires an exact match.
            const auto variance = module.tables.get(42, params[i], 1) & 3;
            if (variance == 0 || variance == 3) return false;
            if (!assignable(variance == 1 ? a : b, variance == 1 ? b : a, depth + 1)) return false;
        }
        return true;
    }

    std::string_view reduced_element(Identity type) {
        if (!type.local) return reduced_integer(type.system);
        auto& module = scope(type);
        const auto& tables = module.tables;
        const auto base = tables.get(2, type.local, 3);
        if (!base || (base & 3) == 2 || named(module, decode(base)).system != "Enum") return {};
        // Only an enum's instance field supplies its underlying primitive.
        // Do not reduce arbitrary single-field structs or ordinary arguments.
        const auto end = type.local == tables.count(2) ? tables.count(4) + 1 : tables.get(2, type.local + 1, 4);
        std::string_view underlying;
        for (uint32_t row = tables.get(2, type.local, 4); row < end; ++row) {
            spend();
            if (tables.get(4, row, 0) & 0x10) continue;
            const auto sig = tables.blob(tables.get(4, row, 2));
            const auto* bytes = module.pe.bytes().data() + sig.offset;
            if (!underlying.empty() || sig.size != 2 || bytes[0] != 0x06 ||
                tables.string(tables.get(4, row, 1)) != "value__") invalid(sig.offset, "invalid enum field");
            underlying = reduced_integer(primitive_name(static_cast<ElementType>(bytes[1])));
            if (underlying.empty()) unsupported(sig.offset, "unsupported enum underlying type");
        }
        if (underlying.empty()) invalid(tables.offset(2, type.local, 4), "missing enum field");
        return underlying;
    }

    bool array_element(Id from, Id to, unsigned depth) {
        if (from == to) return true;
        const auto a = shape(from).type;
        const auto b = shape(to).type;
        if (reference_type(a) && reference_type(b)) return assignable(from, to, depth + 1);
        const auto reduced = reduced_element(a);
        return !reduced.empty() && reduced == reduced_element(b);
    }

    bool reference_conversion(Id from, Id to, unsigned depth) {
        if (from == to) return true;
        return reference_type(shape(from).type) && reference_type(shape(to).type) && assignable(from, to, depth + 1);
    }

    // A primitive such as System.Int32 has one canonical CLI identity.
    // Its private CoreLib interfaces still refer to the physical TypeDef.
    // Prove an exact self instantiation from that definition's actual
    // InterfaceImpls without widening the set of built-in interfaces.
    bool primitive_self_interface(Id from, Id to) {
        const auto& target = shape(to);
        if (!target.type.local || target.arguments.size() != 1 || target.arguments.front() != from ||
            !is_interface(target.type)) return false;
        auto& module = scope(target.type);
        if (!module.defines_corelib) return false;
        const auto& tables = module.tables;
        const auto name = shape(from).type.system;
        uint32_t found = 0;
        for (uint32_t rid = 2; rid <= tables.count(2); ++rid) {
            spend();
            if ((tables.get(2, rid, 0) & 7u) != 1 || tables.string(tables.get(2, rid, 1)) != name ||
                tables.string(tables.get(2, rid, 2)) != "System") continue;
            if (found) invalid(tables.offset(2, rid, 1), "ambiguous primitive definition");
            found = rid;
        }
        if (!found || !(tables.get(2, found, 0) & 0x100)) return false;
        const auto base = tables.get(2, found, 3);
        if (!base || (base & 3u) == 2 || named(module, decode(base)).system != "ValueType") return false;
        // intern validates the definition's arity against the empty argument list.
        const auto physical = intern(module.local(found), {}, tables.offset(2, found, 1));
        for (const auto parent : parents(physical)) if (parent == to) return true;
        return false;
    }

    bool matches(Id from, Id to, unsigned depth) {
        const auto& source = shape(from);
        const auto& target = shape(to);
        const auto expected = target.type.system;
        if (from == to || expected == "Object" || (expected == "ValueType" && is_value(source.type))) {
            return true;
        }
        if (source.type.variable) {
            for (const auto required : variables_.at(source.type.variable - 1).bounds) {
                if (assignable(required, to, depth + 1)) return true;
            }
            return false;
        }
        if (target.type.variable) return false;
        if (!source.type.local) {
            const auto name = source.type.system;
            if (source.type.rank || name == "Array") {
                if (expected == "Array" || expected == "ICloneable" || collection_interface(expected)) return true;
                // A vector can satisfy a rank-one general array bound. The
                // reverse is invalid, and the two identities stay distinct
                // when used as invariant type arguments.
                const bool vector_to_general = source.type.sz_array && target.type.rank == 1 && !target.type.sz_array;
                if (vector_to_general || (source.type.rank && source.type == target.type) ||
                    (source.type.sz_array && vector_interface(expected))) {
                    return array_element(source.arguments.front(), target.arguments.front(), depth);
                }
                return false;
            }
            if (name == "Delegate" || name == "MulticastDelegate") {
                return expected == "ICloneable" || (name == "MulticastDelegate" && expected == "Delegate");
            }
            const auto signature = system_variant(name);
            if (signature.is_delegate && (expected == "Delegate" || expected == "MulticastDelegate" ||
                                           expected == "ICloneable")) return true;
            if (name == expected && signature.arity) {
                for (size_t i = 0; i < signature.arity; ++i) {
                    const Id a = source.arguments[i], b = target.arguments[i];
                    const bool output = signature.position(i) > 0;
                    if (!reference_conversion(output ? a : b, output ? b : a, depth)) return false;
                }
                return true;
            }
            // Progress<T> is invariant. Its implemented interface IProgress<T>
            // reverses the conversion even when T is itself a delegate.
            if ((name == "Progress`1" && expected == "IProgress`1") ||
                (expected == name && (name == "IComparable`1" || comparer_interface(name)))) {
                return reference_conversion(target.arguments.front(), source.arguments.front(), depth);
            }
            if (name == "IList" || name == "ICollection") {
                return expected == "IEnumerable" || (name == "IList" && expected == "ICollection");
            }
            // IEnumerator<out T> is covariant, but neither enumerator
            // interface is implemented by a vector or by IEnumerable<T>.
            if (name == "IEnumerator`1") {
                if (expected == "IEnumerator" || expected == "IDisposable") return true;
                return expected == name && reference_conversion(source.arguments.front(), target.arguments.front(), depth);
            }
            if (dictionary_interface(name)) {
                if (expected == "IEnumerable") return true;
                const auto collection = name == "IDictionary`2" ? "ICollection`1" : "IReadOnlyCollection`1";
                if (expected != "IEnumerable`1" && expected != collection) return false;
                // Both dictionary interfaces are invariant. Their inherited
                // collection element is a value type, so even a covariant
                // view requires the exact ordered pair of closed identities.
                const auto& element = shape(target.arguments.front());
                return element.type.system == key_value_pair_name && element.arguments == source.arguments;
            }
            // Both set interfaces are invariant. Only their inherited
            // enumerable and read-only collection views can widen T.
            if (vector_interface(name) || set_interface(name)) {
                if (expected == "IEnumerable") return true;
                if (!vector_interface(expected)) return false;
                const auto a = source.arguments.front(), b = target.arguments.front();
                if (expected == "IEnumerable`1" ||
                    (expected == "IReadOnlyList`1" && name == expected) ||
                    (expected == "IReadOnlyCollection`1" &&
                     (name == expected || name == "IReadOnlyList`1" || name == "IReadOnlySet`1"))) {
                    return reference_conversion(a, b, depth);
                }
                // IList<T> and ICollection<T> are invariant. The CLR array
                // conversion above is specific to actual vector instances.
                return (name == "IList`1" || name == "ISet`1") && expected == "ICollection`1" && a == b;
            }
            if (value_tuple(name)) {
                // The generic interfaces use the entire closed tuple as
                // their argument, including nesting and the exact rest slot.
                if (expected == "IComparable`1" || expected == "IEquatable`1") return target.arguments.front() == from;
                return expected == "ITuple" || expected == "IComparable" ||
                       expected == "IStructuralComparable" || expected == "IStructuralEquatable";
            }
            if (name == "Enum") {
                return expected == "ValueType" || expected == "IConvertible" || expected == "IComparable" ||
                       expected == "IFormattable" || expected == "ISpanFormattable";
            }
            if (name == "String" && (expected == "IEnumerable" || expected == "ICloneable" ||
                (expected == "IEnumerable`1" && shape(target.arguments.front()).type.system == "Char"))) return true;
            if (named_number(name) && expected == "INumberBase`1")
                return target.arguments.size() == 1 && target.arguments.front() == from;
            if (numeric_value(name) && target.type.local) return primitive_self_interface(from, to);
            const bool wide_order = (name == "Int128" || name == "UInt128") &&
                (expected == "INumber`1" || expected == "IUnaryPlusOperators`2" || numeric_comparison(expected));
            if ((numeric_value(name) || wide_order) && numeric_arity(expected)) {
                if (!number_implements(name, expected)) return false;
                for (size_t i = 0; i < target.arguments.size(); ++i) {
                    if (i == 2 && numeric_comparison(expected)) {
                        if (shape(target.arguments[i]).type.system != "Boolean") return false;
                    } else if (i == 1 && expected == "IShiftOperators`3") {
                        if (shape(target.arguments[i]).type.system != "Int32") return false;
                    } else if (target.arguments[i] != from) return false;
                }
                return true;
            }
            const bool formatted = numeric_value(name) || name == "DateTime";
            if (!formatted && name != "String" && name != "Boolean") return false;
            if (expected == "IComparable`1" || expected == "IEquatable`1" ||
                expected == "IParsable`1" || expected == "ISpanParsable`1") return target.arguments[0] == from;
            return expected == "IComparable" || (expected == "IConvertible" && name != "IntPtr" && name != "UIntPtr") ||
                   (formatted && (expected == "IFormattable" || expected == "ISpanFormattable" ||
                                  expected == "IUtf8SpanFormattable"));
        }
        if (variant(source, target, depth)) return true;
        for (const auto parent : parents(from)) {
            if (assignable(parent, to, depth + 1)) return true;
        }
        return false;
    }

    bool assignable(Id from, Id to, unsigned depth) {
        spend();
        if (depth >= 64) throw ParseError{7, 0, "generic comparison depth"};
        const auto key = std::make_pair(from, to);
        const auto known = comparisons_.find(key);
        if (known != comparisons_.end()) return known->second;
        if (!comparing_.insert(key).second) invalid(0, "recursive generic comparison");
        const bool pass = matches(from, to, depth);
        comparing_.erase(key);
        if (comparisons_.size() >= 65536) throw ParseError{7, 0, "generic comparison limit"};
        comparisons_.emplace(key, pass);
        return pass;
    }

    Module target_;
    std::vector<DeclaredVariable> variables_;
    const generic_detail::LinkedModules* linked_;
    const AssemblyCatalog* retained_ = nullptr;
    std::map<const Tables*, size_t> indices_;
    std::deque<Module> modules_;
    const Args empty_{};
    std::set<Identity> declared_;
    std::set<Identity> byref_like_;
    std::vector<Identity> declarations_;
    std::map<Shape, Id> index_;
    std::vector<const Shape*> terms_; // pointers into stable map keys
    std::map<Id, Args> parents_;
    std::set<Id> checked_;
    std::set<Id> checked_path_;
    std::map<std::pair<Id, Id>, bool> comparisons_;
    std::set<std::pair<Id, Id>> comparing_;
    uint32_t remaining_ = 1u << 20;
};

// Copy only supported type expressions. A substituted variable may itself be
// a large closed tree, so charge every emitted node, even on repeated uses.
// During a single substitution the previous trees are immutable. The
// temporary lookup lets a duplicated or reordered VAR copy all its leaf
// scopes. No node address appears in the returned closure.
struct EdgeOrigins {
    size_t step;
    std::map<const TypeNode*, NamedArgumentOrigin> entries{};
    void index(const std::vector<TypeNode>& nodes, OriginCursor& cursor) {
        for (const auto& node : nodes) {
            const auto before = cursor.names;
            cursor.in_target(node);
            if (before != cursor.names) entries.emplace(&node, cursor.entries->at(before));
            index(node.children, cursor);
        }
    }
};

class Substitution {
public:
    Substitution(const std::vector<TypeNode>& types, const std::vector<TypeNode>& methods,
                 std::vector<NamedArgumentOrigin>* origins = nullptr, const EdgeOrigins* edge = nullptr)
        : types_(types), methods_(methods), origins_(origins), edge_(edge) {}

    TypeNode apply(const TypeNode& node, unsigned depth = 0, bool substitute = true, Slot slot = Slot::Argument) {
        const auto at = node.file_offset;
        if (depth >= 64 || !remaining_) throw ParseError{7, at, "MethodSpec substitution limit"};
        if (node.kind == ElementType::Var || node.kind == ElementType::MethodVar) {
            if (!substitute) unsupported(at, "open caller argument");
            const auto& source = node.kind == ElementType::Var ? types_ : methods_;
            if (node.variable >= source.size()) invalid(at, "unbound call argument");
            // The caller's argument must itself be legal even when this use
            // site happens to be inside a pointer or array.
            return apply(source[node.variable], depth, false);
        }
        const auto index = max_substitution_nodes - remaining_--;
        TypeNode result;
        result.kind = node.kind;
        result.file_offset = at;
        result.type_token = node.type_token;
        if (!primitive_name(node.kind).empty()) {
            if (node.type_token || !node.children.empty()) invalid(at, "invalid primitive MethodSpec argument");
            return result;
        }
        switch (node.kind) {
        case ElementType::Array:
        case ElementType::SzArray:
            if (node.children.size() != 1 || node.lower_bounds.size() > node.rank ||
                node.sizes.size() > node.rank || (node.kind == ElementType::SzArray) != (node.rank == 0)) {
                invalid(at, "invalid MethodSpec array shape");
            }
            if (node.rank > 32) unsupported(at, "MethodSpec array rank limit");
            result.rank = node.rank;
            result.sizes = node.sizes;
            result.lower_bounds = node.lower_bounds;
            result.children.push_back(apply(node.children.front(), depth + 1, substitute, Slot::Element));
            break;
        case ElementType::GenericInst:
            if (node.children.size() < 2) invalid(at, "missing generic arguments");
            if (node.children.size() > max_arguments + 1) throw ParseError{7, at, "constructed arity limit"};
            for (const auto& child : node.children) {
                result.children.push_back(apply(child, depth + 1, substitute));
            }
            break;
        case ElementType::Class:
        case ElementType::ValueType:
        case ElementType::RequiredModifier:
        case ElementType::OptionalModifier:
            if (modifier(node.kind) && slot == Slot::Argument) unsupported(at, "unsupported MethodSpec modifier");
            if (!node.type_token || node.children.size() != (modifier(node.kind) ? 1u : 0u)) {
                invalid(at, "invalid named MethodSpec node");
            }
            if (origins_) {
                NamedArgumentOrigin origin{index, node.type_token, ArgumentModule::Source};
                if (substitute) {
                    origin.module = edge_ ? ArgumentModule::Hierarchy : ArgumentModule::Target;
                    if (edge_) origin.step = edge_->step;
                } else if (edge_ && edge_->step) {
                    const auto entry = edge_->entries.find(&node);
                    if (entry == edge_->entries.end()) invalid(at, "unscoped projected type");
                    origin = entry->second;
                    origin.node_index = index;
                }
                origins_->push_back(origin);
            }
            if (modifier(node.kind)) {
                result.children.push_back(apply(node.children.front(), depth + 1, substitute, slot));
            }
            break;
        default:
            signature_part(node, slot);
            result.calling_convention = node.calling_convention;
            result.required_parameter_count = node.required_parameter_count;
            for (size_t i = 0; i < node.children.size(); ++i) {
                result.children.push_back(apply(node.children[i], depth + 1, substitute, operand(node.kind, i)));
            }
            break;
        }
        return result;
    }

private:
    const std::vector<TypeNode>& types_;
    const std::vector<TypeNode>& methods_;
    std::vector<NamedArgumentOrigin>* origins_;
    const EdgeOrigins* edge_;
    uint32_t remaining_ = max_substitution_nodes;
};

uint32_t lookup_method(const PeView& pe, const Tables& tables, uint32_t member, uint32_t owner) {
    const auto name = tables.string(tables.get(10, member, 1));
    const auto signature = tables.blob(tables.get(10, member, 2));
    const auto end = owner == tables.count(2) ? tables.count(6) + 1 : tables.get(2, owner + 1, 5);
    uint32_t match = 0;
    size_t budget = 16 * 1024 * 1024;
    for (uint32_t row = tables.get(2, owner, 5); row < end; ++row) {
        const auto candidate = tables.string(tables.get(6, row, 3));
        if (candidate.size() >= budget) throw ParseError{7, signature.offset, "member name budget"};
        budget -= candidate.size() + 1;
        if (candidate != name) continue;
        const auto blob = tables.blob(tables.get(6, row, 4));
        if (blob.size != signature.size) continue;
        if (blob.size > budget) throw ParseError{7, signature.offset, "member signature budget"};
        budget -= blob.size;
        if (std::memcmp(pe.bytes().data() + blob.offset, pe.bytes().data() + signature.offset, blob.size)) {
            continue;
        }
        if (match) throw ParseError{4, signature.offset, "ambiguous generic member"};
        match = row;
    }
    if (!match) throw ParseError{4, signature.offset, "generic member not found"};
    return match;
}

}  // namespace

void validate_generic_constraints(const PeView& pe, const Tables& tables, uint32_t owner,
                                  const std::vector<TypeNode>& arguments) {
    Checker(pe, tables).validate(owner, arguments);
}

void validate_generic_method_constraints(const PeView& pe, const Tables& tables, uint32_t method,
                                         const std::vector<TypeNode>& declaring_arguments,
                                         const std::vector<TypeNode>& method_arguments) {
    Checker(pe, tables).validate(method, method_arguments, &declaring_arguments);
}

namespace generic_detail {
InterfaceMatch match_interface(const PeView& pe, const Tables& tables, const TypeNode& implemented,
                               const LinkedModules& linked, const TypeNode& requested) {
    return Checker(pe, tables, &linked).match_interface(implemented, requested);
}

bool standard_library(std::string_view identity) noexcept {
    return identity == runtime || identity == corelib;
}

TypeNode slots(const PeView& pe, FileRange sig, SignatureContext scope, bool is_static) {
    if (sig.size > 65536 || scope.method_arity > max_arguments) {
        throw ParseError{7, sig.offset, "generic signature limit"};
    }
    ByteReader(pe.bytes()).require(sig.offset, sig.size, "invalid generic signature range");
    const auto* start = pe.bytes().data() + sig.offset;
    auto decoded = decode_method_signature_tree(start, sig.size, sig.offset, scope, MethodSignatureKind::Definition);
    if (decoded.generic_arity != scope.method_arity ||
        ((decoded.signature.calling_convention & 0x20) != 0) == is_static) {
        invalid(sig.offset, "generic declaration signature mismatch");
    }
    return std::move(decoded.signature);
}

PendingCall prepare(const PeView& pe, const Tables& tables, uint32_t token,
                    const std::vector<TypeNode>& caller_types,
                    const std::vector<TypeNode>& caller_methods, bool linked) {
    return prepare_forwarded(pe, tables, token, caller_types, caller_methods, linked, nullptr);
}

PendingCall prepare_forwarded(const PeView& pe, const Tables& tables, uint32_t token,
                              const std::vector<TypeNode>& caller_types,
                              const std::vector<TypeNode>& caller_methods, bool linked, Forwarding* forwarding) {
    if (!tables.belongs_to(pe)) invalid(0, "mismatched generic source");
    if (caller_types.size() > max_arguments || caller_methods.size() > max_arguments) {
        throw ParseError{7, 0, "generic caller arity limit"};
    }
    const GenericScope caller{static_cast<uint32_t>(caller_types.size()),
                              static_cast<uint32_t>(caller_methods.size())};
    PendingCall pending{};
    auto& result = pending.call;
    Substitution substitution(caller_types, caller_methods);
    if (forwarding) {
        if (forwarding->caller.size() != caller_types.size() + caller_methods.size())
            invalid(0, "wrong forwarded argument count");
        forwarding->open_declaring.clear();
        forwarding->open_method.clear();
        forwarding->declaring.clear();
        forwarding->method.clear();
    }
    // Use the open operand to follow !n and !!n through each permutation.
    // Equal TypeDef RIDs from different modules must never be used as keys.
    const auto append = [&](const TypeNode& node, bool method) {
        auto value = substitution.apply(node);
        if (forwarding) {
            size_t scope = SIZE_MAX;
            const auto* base = &node;
            while ((base->kind == ElementType::Array || base->kind == ElementType::SzArray) &&
                   base->children.size() == 1) base = &base->children.front();
            if (base->kind == ElementType::Var || base->kind == ElementType::MethodVar) {
                const size_t offset = base->kind == ElementType::Var ? 0 : caller_types.size();
                scope = forwarding->caller.at(offset + base->variable);
            }
            // Only token-free wrappers may be built around a foreign
            // variable. A new named head may belong to another module.
            const bool array = value.kind == ElementType::Array || value.kind == ElementType::SzArray;
            if (!value.children.empty() && !(array && (scope != SIZE_MAX || !contains_name(value.children))) &&
                !(scope != SIZE_MAX && record_shape::record_head(value)))
                unsupported(node.file_offset, "nested forwarded generic argument");
            (method ? forwarding->open_method : forwarding->open_declaring).push_back(node);
            (method ? forwarding->method : forwarding->declaring).push_back(scope);
        }
        (method ? result.arguments : result.declaring_arguments).push_back(std::move(value));
    };
    if (token >> 24 == 10) {
        const auto row = token & mask;
        const auto tag = tables.get(10, row, 0) & 7;
        if (tag != 4 && !(linked && tag == 1)) {
            unsupported(tables.offset(10, row, 0), "expected TypeSpec member parent");
        }
        result.origin.token = result.method_token = token;
        result.origin.signature = tables.blob(tables.get(10, row, 2));
        if (tables.count(0) != 1 || !tables.get(0, 1, 2)) invalid(0, "missing module identity");
        const auto guid = tables.guid(tables.get(0, 1, 2));
        std::memcpy(result.origin.mvid.data(), pe.bytes().data() + guid.offset, result.origin.mvid.size());
    } else {
        const auto spec = read_method_spec(pe, tables, token, caller);
        if (spec.arguments.size() > max_arguments) throw ParseError{7, spec.origin.signature.offset, "call arity"};
        result.method_token = spec.method_token;
        result.origin = spec.origin;
        for (const auto& node : spec.arguments) append(node, true);
    }
    const uint32_t method = result.method_token & mask;
    if (result.method_token >> 24 == 6) {
        result.declaring_type = 0x02000000u | declaring_type(tables, method);
        return pending;
    }
    const auto parent = tables.get(10, method, 0);
    if ((parent & 7) == 4) {
        const auto type = read_type_spec(pe, tables, 0x1b000000u | (parent >> 3), caller);
        const auto& node = type.type;
        if (node.kind != ElementType::GenericInst) unsupported(node.file_offset, "expected constructed type");
        if (node.children.size() > max_arguments + 1) throw ParseError{7, node.file_offset, "declaring arity"};
        pending.head = node.children.front();
        result.declaring_type = pending.head.type_token;
        for (size_t i = 1; i < node.children.size(); ++i) {
            append(node.children[i], false);
        }
    } else if ((parent & 7) <= 1) {
        result.declaring_type = ((parent & 7) ? 0x01000000u : 0x02000000u) | (parent >> 3);
    } else {
        unsupported(tables.offset(10, method, 0), "unsupported generic member parent");
    }
    return pending;
}

void validate_reference(const PeView& pe, const Tables& tables, const PendingCall& pending,
                        const LinkedModules& linked) {
    const auto& result = pending.call;
    Checker(pe, tables, &linked).validate(pending.head.type_token, result.declaring_arguments, nullptr,
                                          &pending.head, result.arguments_from_source);
}

std::vector<TypeNode> substitute_declaring(const std::vector<TypeNode>& arguments,
                                          const std::vector<TypeNode>& expressions,
                                          std::vector<NamedArgumentOrigin>* origins) {
    if (expressions.size() > max_arguments) throw ParseError{7, 0, "inherited generic arity limit"};
    const std::vector<TypeNode> empty;
    Substitution substitution(arguments, empty, origins);
    std::vector<TypeNode> result;
    for (const auto& node : expressions) result.push_back(substitution.apply(node));
    return result;
}

static void validate_method(const PeView& pe, const Tables& tables, const PendingCall& pending,
                            const LinkedModules* linked, const ClosedPath* path,
                            const Forwarding* forwarding = nullptr) {
    const auto& result = pending.call;
    const auto method = result.method_token & mask;
    const auto sig = tables.blob(tables.get(6, method, 4));
    const SignatureContext context{tables.count(2), tables.count(1),
        static_cast<uint32_t>(result.declaring_arguments.size()), static_cast<uint32_t>(result.arguments.size())};
    decode_method_signature(pe.bytes().data() + sig.offset, sig.size, sig.offset, context,
                            (tables.get(6, method, 2) & 0x10) != 0);
    Checker(pe, tables, linked).validate(result.method_token, result.arguments, &result.declaring_arguments,
                                         pending.head.type_token ? &pending.head : nullptr,
                                         result.arguments_from_source,
                                         result.declaring_origins.empty() ? nullptr : &result.declaring_origins,
                                         path, forwarding);
}

void validate_forwarded(const PeView& pe, const Tables& tables, const PendingCall& pending,
                        const LinkedModules* linked, const Forwarding& forwarding) {
    validate_method(pe, tables, pending, linked, nullptr, &forwarding);
    // A dependency may have strengthened its constraints after the caller
    // was compiled. Equal actual arguments cannot validate unrelated !0/!!0.
    Checker(pe, tables, linked).validate_forwarding(forwarding, pending.call.method_token);
}

void validate_target(const PeView& pe, const Tables& tables, const PendingCall& pending,
                     const LinkedModules* linked) {
    validate_method(pe, tables, pending, linked, nullptr);
}

static bool has_non_scalar(const std::vector<TypeNode>& arguments) {
    for (const auto& node : arguments) {
        const auto kind = node.kind;
        if (!((kind >= ElementType::Boolean && kind <= ElementType::R8) ||
              kind == ElementType::NativeInt || kind == ElementType::NativeUInt) ||
            node.type_token || !node.children.empty()) return true;
    }
    return false;
}

void project_hierarchy(PendingCall& pending, const LinkedModules& linked,
                       const std::vector<GenericDefinition>& path,
                       const std::vector<std::vector<TypeNode>>& expressions, Forwarding* forwarding) {
    auto& call = pending.call;
    const auto at = call.origin.signature.offset;
    if (path.empty() || path.size() != expressions.size() + 1 || path.size() != call.hierarchy.size()) {
        invalid(at, "incomplete generic path");
    }
    if (path.size() > 64) throw ParseError{7, at, "generic path limit"};
    const auto initial = call.declaring_arguments;
    const auto head = pending.head;
    std::vector<size_t> projected;
    if (forwarding) {
        if (forwarding->declaring.size() != initial.size()) invalid(at, "wrong forwarded owner count");
        projected = forwarding->declaring;
    }
    const ClosedPath checked{path, expressions, initial, head, forwarding ? &projected : nullptr};
    call.hierarchy_has_non_scalar = has_non_scalar(initial) || has_non_scalar(call.arguments);
    const std::vector<TypeNode> empty;
    for (size_t i = 0; i < expressions.size(); ++i) {
        const auto& edge = expressions[i];
        if (edge.size() > max_arguments) throw ParseError{7, at, "generic base arity limit"};
        EdgeOrigins prior{i};
        if (i) {
            OriginCursor cursor{&call.declaring_origins, &checked};
            prior.index(call.declaring_arguments, cursor);
            if (cursor.names != call.declaring_origins.size()) invalid(at, "unused base origins");
        }
        std::vector<NamedArgumentOrigin> origins;
        Substitution substitution(call.declaring_arguments, empty, &origins, &prior);
        std::vector<TypeNode> next;
        std::vector<size_t> scopes;
        for (const auto& node : edge) {
            next.push_back(substitution.apply(node));
            if (!forwarding) continue;
            // A new constant belongs to the edge recorded in origins. A
            // copied !n instead retains the catalog key of its caller slot.
            // A nested variable needs more than one scope per argument.
            if (contains_variable(node.children)) {
                unsupported(node.file_offset, "nested forwarded base argument");
            }
            scopes.push_back(node.kind == ElementType::Var ? projected.at(node.variable) : SIZE_MAX);
        }
        if (forwarding) projected = std::move(scopes);
        call.hierarchy_has_non_scalar |= has_non_scalar(next);
        call.declaring_arguments = std::move(next);
        call.declaring_origins = std::move(origins);
    }
    bool introduced = false;
    for (const auto& item : call.declaring_origins) {
        if (item.module == ArgumentModule::Hierarchy) introduced = true;
    }
    if (!introduced) call.declaring_origins.clear();
    call.arguments_from_source = contains_name(call.declaring_arguments) || contains_name(call.arguments);
    if (!expressions.empty()) {
        pending.head.kind = ElementType::Class;
        pending.head.file_offset = at;
        pending.head.type_token = call.declaring_type;
    }
    validate_method(path.back().pe, path.back().tables, pending, &linked, &checked, forwarding);
    for (const auto& edge : expressions) {
        if (contains_variable(edge)) {
            Checker(path.back().pe, path.back().tables, &linked).validate_edges(checked);
            break;
        }
    }
    if (forwarding) {
        Checker(path.back().pe, path.back().tables, &linked)
            .validate_forwarding(*forwarding, call.method_token, &checked);
        forwarding->declaring = std::move(projected);
    }
}
}  // namespace generic_detail

ClosedMethodSpec close_method_spec(const PeView& pe, const Tables& tables, uint32_t method_spec_token,
                                   const std::vector<TypeNode>& caller_type_arguments,
                                   const std::vector<TypeNode>& caller_method_arguments) {
    auto pending = generic_detail::prepare(pe, tables, method_spec_token,
                                           caller_type_arguments, caller_method_arguments);
    return generic_detail::close_local(pe, tables, std::move(pending), nullptr);
}

namespace generic_detail {

static ClosedMethodSpec close_bound(const PeView& pe, const Tables& tables, PendingCall pending,
                                    const Forwarding* forwarding, const LinkedModules* imports) {
    auto& result = pending.call;
    if (result.declaring_type >> 24 != 2) unsupported(result.origin.signature.offset, "nonlocal generic member");
    result.referenced_type = result.declaring_type;
    if (result.method_token >> 24 == 10) {
        result.method_token = 0x06000000u | lookup_method(pe, tables, result.method_token & mask,
                                                         result.declaring_type & mask);
    }
    if (forwarding) validate_forwarded(pe, tables, pending, nullptr, *forwarding);
    else validate_target(pe, tables, pending, imports);
    return std::move(result);
}

ClosedMethodSpec close_local(const PeView& pe, const Tables& tables, PendingCall pending,
                             const Forwarding* forwarding) {
    return close_bound(pe, tables, std::move(pending), forwarding, nullptr);
}

ClosedMethodSpec close_local_with_imports(const PeView& pe, const Tables& tables,
                                          PendingCall pending, const LinkedModules& imports) {
    return close_bound(pe, tables, std::move(pending), nullptr, &imports);
}

}  // namespace generic_detail

}  // namespace novaclr::metadata
