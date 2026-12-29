#include "metadata/type_spec.h"

#include "metadata/image.h"

#include <algorithm>
#include <map>
#include <utility>

namespace novaclr::metadata {
namespace {

using Kind = ElementType;
constexpr unsigned max_depth = 64;
constexpr uint32_t max_nodes = 4096;
constexpr uint32_t max_dimensions = 4096;
constexpr uint32_t field_def_table = 0x04;
constexpr uint32_t method_def_table = 0x06;
constexpr uint32_t member_ref_table = 0x0a;
constexpr uint32_t standalone_table = 0x11;
constexpr uint32_t type_spec_table = 0x1b;
constexpr uint32_t method_spec_table = 0x2b;
constexpr uint32_t rid_mask = 0x00ffffff;
constexpr uint8_t generic = 0x10;
constexpr uint8_t has_this = 0x20;
constexpr uint8_t explicit_this = 0x40;
constexpr uint8_t vararg = 0x05;

enum class Position { Root, Field, Argument, Element, Pointee, Result, Parameter, Local, PinnedLocal };

[[noreturn]] void invalid(size_t offset, const char* reason) {
    throw ParseError{3, offset, reason};
}

// Fields, methods, locals and instantiations share one bounded type grammar.
// Their identities retain unbound variables and ordered modifiers even when
// there is no scalar ABI spelling.
class Reader {
public:
    Reader(const uint8_t* data, size_t size, size_t base, SignatureContext context)
        : data_(data), size_(size), base_(base), context_(context) {
        if (!data || size > SIZE_MAX - base) {
            invalid(base, "invalid specification range");
        }
    }

    TypeNode type(Position position = Position::Root, unsigned depth = 0) {
        const size_t start = offset();
        if (depth >= max_depth || nodes_ == max_nodes) {
            throw ParseError{7, start, "type specification complexity limit"};
        }
        ++nodes_;
        TypeNode node;
        node.file_offset = start;
        const uint8_t tag = read();
        node.kind = static_cast<Kind>(tag);
        if ((tag >= 0x02 && tag <= 0x0e) || node.kind == Kind::NativeInt ||
            node.kind == Kind::NativeUInt || node.kind == Kind::Object) {
            return node;
        }
        switch (node.kind) {
        case Kind::Void:
            if (position != Position::Result && position != Position::Pointee) {
                invalid(start, "void outside return or pointer type");
            }
            break;
        case Kind::TypedByRef:
            // A byref-like owner may declare a TypedReference field. Field
            // layout and ABI eligibility are independent of this grammar.
            if (position != Position::Result && position != Position::Parameter && position != Position::Local &&
                position != Position::Pointee && position != Position::Field) {
                invalid(start, "invalid typed reference position");
            }
            break;
        case Kind::Class:
        case Kind::ValueType:
            node.type_token = type_token();
            break;
        case Kind::Var:
        case Kind::MethodVar: {
            const size_t index = offset();
            node.variable = compressed();
            const uint32_t count = node.kind == Kind::Var ? context_.type_arity : context_.method_arity;
            if (node.variable >= count) {
                invalid(index, "generic variable outside caller scope");
            }
            break;
        }
        case Kind::RequiredModifier:
        case Kind::OptionalModifier:
            node.type_token = type_token();
            node.children.push_back(type(position, depth + 1));
            break;
        case Kind::Pointer:
            if (position == Position::Argument) {
                invalid(start, "pointer generic argument");
            }
            node.children.push_back(type(Position::Pointee, depth + 1));
            break;
        case Kind::Pinned:
            if (position != Position::Local) {
                invalid(start, "pinned outside local signature");
            }
            node.children.push_back(type(Position::PinnedLocal, depth + 1));
            break;
        case Kind::ByRef:
            if (position != Position::Root && position != Position::Field && position != Position::Parameter &&
                position != Position::Result && position != Position::Local && position != Position::PinnedLocal) {
                invalid(start, "invalid byref position");
            }
            node.children.push_back(type(Position::Element, depth + 1));
            break;
        case Kind::SzArray:
        case Kind::Array:
            node.children.push_back(type(Position::Element, depth + 1));
            if (node.kind == Kind::Array) {
                array_shape(node);
            }
            break;
        case Kind::GenericInst:
            if (!next(Kind::Class) && !next(Kind::ValueType)) {
                invalid(offset(), "expected class or value type in instantiation");
            }
            node.children.push_back(type(Position::Element, depth + 1));
            append_arguments(node.children, depth + 1);
            break;
        case Kind::FunctionPointer:
            if (position == Position::Argument) {
                invalid(start, "function pointer generic argument");
            }
            method(node, depth + 1, MethodSignatureKind::Standalone);
            break;
        default:
            invalid(start, "unknown specification element");
        }
        return node;
    }

    std::vector<TypeNode> arguments() {
        if (read() != 0x0a) {
            invalid(base_, "invalid MethodSpec header");
        }
        std::vector<TypeNode> result;
        append_arguments(result, 0);
        return result;
    }

    MethodSignatureTree signature(MethodSignatureKind kind, bool check_arity = false) {
        MethodSignatureTree tree{};
        tree.origin.signature = {base_, size_};
        tree.signature.kind = Kind::FunctionPointer;
        tree.signature.file_offset = base_;
        tree.generic_arity = method(tree.signature, 0, kind, check_arity);
        finish();
        return tree;
    }

    TypeNode field() {
        if (read() != 0x06) {
            invalid(base_, "expected field signature");
        }
        context_.method_arity = 0;
        auto result = type(Position::Field);
        finish();
        return result;
    }

    std::vector<TypeNode> locals() {
        if (read() != 0x07) {
            invalid(base_, "expected local signature");
        }
        const uint32_t count = compressed();
        if (!count || count > 0xfffe) {
            invalid(base_ + 1, "invalid local count");
        }
        std::vector<TypeNode> result;
        for (uint32_t i = 0; i < count; ++i) {
            result.push_back(type(Position::Local));
        }
        finish();
        return result;
    }

    void finish() const {
        if (position_ != size_) {
            invalid(offset(), "trailing specification bytes");
        }
    }

private:
    size_t offset() const { return base_ + position_; }

    uint8_t read() {
        if (position_ == size_) {
            invalid(offset(), "truncated specification");
        }
        return data_[position_++];
    }

    bool next(Kind kind) const {
        return position_ < size_ && data_[position_] == static_cast<uint8_t>(kind);
    }

    // CLI signed lower bounds put the sign bit at bit zero. Validate minimal
    // width against the rotated signed value rather than the unsigned payload.
    int32_t integer(bool is_signed) {
        const size_t start = offset();
        const uint32_t first = read();
        if (first >= 0xe0) {
            invalid(start, "reserved compressed integer prefix");
        }
        const int more = first < 0x80 ? 0 : (first < 0xc0 ? 1 : 3);
        uint32_t raw = first & (more == 0 ? 0x7fu : (more == 1 ? 0x3fu : 0x1fu));
        for (int i = 0; i < more; ++i) {
            raw = (raw << 8) | read();
        }
        if (!is_signed) {
            if ((more == 1 && raw < 128) || (more == 3 && raw < 16384)) {
                invalid(start, "overlong specification integer");
            }
            return static_cast<int32_t>(raw);
        }
        int32_t value = static_cast<int32_t>(raw >> 1);
        if (raw & 1) {
            value -= 1 << (more == 0 ? 6 : (more == 1 ? 13 : 28));
        }
        if ((more == 1 && value >= -64 && value < 64) ||
            (more == 3 && value >= -8192 && value < 8192)) {
            invalid(start, "overlong signed array bound");
        }
        return value;
    }

    uint32_t compressed() { return static_cast<uint32_t>(integer(false)); }

    uint32_t type_token() {
        const size_t start = offset();
        const uint32_t coded = compressed();
        const uint32_t row = coded >> 2;
        const uint32_t tag = coded & 3;
        // No TypeSpec indirection through CLASS, VALUETYPE or custom modifiers.
        if (tag > 1 || !row || row > rid_mask ||
            row > (tag == 0 ? context_.type_defs : context_.type_refs)) {
            invalid(start, "invalid TypeDefOrRef in specification");
        }
        return (tag == 0 ? 0x02000000u : 0x01000000u) | row;
    }

    void append_arguments(std::vector<TypeNode>& result, unsigned depth) {
        const size_t start = offset();
        const uint32_t count = compressed();
        if (!count || count > size_ - position_) {
            invalid(start, "invalid instantiation argument count");
        }
        if (count > max_nodes - nodes_) {
            throw ParseError{7, start, "instantiation node limit"};
        }
        for (uint32_t i = 0; i < count; ++i) {
            result.push_back(type(Position::Argument, depth));
        }
    }

    void array_shape(TypeNode& node) {
        const size_t start = offset();
        node.rank = compressed();
        if (!node.rank) {
            invalid(start, "zero array rank");
        }
        if (node.rank > max_dimensions - dimensions_) {
            throw ParseError{7, start, "array shape budget"};
        }
        dimensions_ += node.rank;
        const auto count = [&]() {
            const size_t at = offset();
            const uint32_t n = compressed();
            if (n > node.rank || n > size_ - position_) {
                invalid(at, "invalid array shape count");
            }
            return n;
        };
        for (uint32_t i = count(); i; --i) {
            node.sizes.push_back(compressed());
        }
        for (uint32_t i = count(); i; --i) {
            node.lower_bounds.push_back(integer(true));
        }
    }

    // An embedded function pointer or a calli signature inherits VAR and MVAR.
    // A method declaration carries its own MVAR count, including in pointers
    // nested inside its slots. Never synthesize a replacement blob header.
    uint32_t method(TypeNode& node, unsigned depth, MethodSignatureKind source,
                    bool check_arity = false) {
        const size_t start = offset();
        const uint8_t flags = read();
        const uint8_t kind = flags & 0x0f;
        uint32_t arity = 0;
        if (source == MethodSignatureKind::Standalone) {
            if ((flags & (0x80 | generic)) || ((flags & explicit_this) && !(flags & has_this)) ||
                (kind > vararg && kind != 9)) {
                invalid(start, "invalid function pointer calling convention");
            }
        } else {
            if ((source != MethodSignatureKind::Definition && source != MethodSignatureKind::Reference) ||
                (flags & (0x80 | explicit_this)) || (kind != 0 && kind != vararg) ||
                (kind == vararg && ((flags & generic) || context_.type_arity))) {
                invalid(start, "invalid method calling convention");
            }
            if (flags & generic) {
                arity = compressed();
                // GenericParam.Number is a zero-based, unsigned 16-bit value.
                if (!arity || arity > 0x10000u) {
                    invalid(start + 1, "invalid method generic arity");
                }
            }
            if (check_arity && context_.method_arity != arity) {
                invalid(start + (arity ? 1 : 0), "method generic arity mismatch");
            }
            context_.method_arity = arity;
        }
        node.calling_convention = flags;
        const uint32_t count = compressed();
        node.required_parameter_count = count;
        node.children.push_back(type(Position::Result, depth));
        for (uint32_t i = 0; i < count; ++i) {
            if (position_ < size_ && data_[position_] == 0x41) {
                if (kind != vararg || source == MethodSignatureKind::Definition ||
                    node.required_parameter_count != count) {
                    invalid(offset(), "invalid vararg sentinel");
                }
                ++position_;
                node.required_parameter_count = i;
            }
            node.children.push_back(type(Position::Parameter, depth));
        }
        return arity;
    }

    const uint8_t* data_;
    size_t size_;
    size_t base_;
    SignatureContext context_;
    size_t position_ = 0;
    uint32_t nodes_ = 0;
    uint32_t dimensions_ = 0;
};

SpecOrigin origin(const PeView& pe, const Tables& tables, uint32_t token, uint32_t table,
                  size_t signature_column) {
    const uint32_t row = token & rid_mask;
    if (!tables.belongs_to(pe) || (token >> 24) != table || !row || row > tables.count(table)) {
        invalid(0, "invalid specification token or module");
    }
    if (tables.count(0) != 1 || !tables.get(0, 1, 2)) {
        invalid(tables.count_offset(0), "missing module identity");
    }
    SpecOrigin result;
    const auto guid = tables.guid(tables.get(0, 1, 2));
    std::copy_n(pe.bytes().data() + guid.offset, result.mvid.size(), result.mvid.begin());
    result.token = token;
    result.signature = tables.blob(tables.get(table, row, signature_column));
    return result;
}

SignatureContext context(const Tables& tables, GenericScope scope) {
    return {tables.count(2), tables.count(1), scope.type_arity, scope.method_arity};
}

using ArityIndex = std::map<uint32_t, uint32_t>;

uint32_t indexed_arity(const ArityIndex& arities, uint32_t owner) {
    const auto entry = arities.find(owner);
    return entry == arities.end() ? 0 : entry->second;
}

void append_parameter(const Tables& tables, uint32_t row, uint32_t& arity) {
    if (tables.get(42, row, 0) != arity) {
        invalid(tables.offset(42, row, 0), "inconsistent GenericParam number");
    }
    ++arity;
}

uint32_t definition_owner(const Tables& tables, uint32_t row, size_t list_column) {
    // Tables has validated FieldList and MethodList. Empty owners may have
    // equal starts, so take the last one whose list starts at or before rid.
    uint32_t first = 1;
    uint32_t end = tables.count(2) + 1;
    while (first < end) {
        const uint32_t mid = first + (end - first) / 2;
        if (tables.get(2, mid, list_column) <= row) {
            first = mid + 1;
        } else {
            end = mid;
        }
    }
    return first - 1;
}

GenericScope definition_scope(const Tables& tables, uint32_t token, const ArityIndex* arities) {
    const uint32_t method = token & rid_mask;
    if (token >> 24 != method_def_table || !method || method > tables.count(method_def_table)) {
        invalid(0, "expected MethodDef token");
    }
    const uint32_t type_key = definition_owner(tables, method, 5) << 1;
    const uint32_t method_key = (method << 1) | 1;
    if (arities) {
        return {indexed_arity(*arities, type_key), indexed_arity(*arities, method_key)};
    }
    // A single lookup should not allocate an entire module's index.
    GenericScope result;
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        const uint32_t key = tables.get(42, row, 2);
        if (key == method_key) {
            append_parameter(tables, row, result.method_arity);
        } else if (key == type_key) {
            append_parameter(tables, row, result.type_arity);
        }
    }
    return result;
}

// Only local declarations own GenericParam rows in this module. Key by
// TypeOrMethodDef so all nested local arities can be checked in one scan.
class ArityChecks {
public:
    void add(const TypeNode& type) {
        if (type.kind == Kind::GenericInst) {
            const uint32_t token = type.children.front().type_token;
            if ((token >> 24) == 2) {
                const uint32_t row = token & rid_mask;
                const auto entry = expected_.emplace(row << 1, Expected{type.children.size() - 1,
                                                                        type.file_offset});
                if (entry.first->second.arity != type.children.size() - 1) {
                    invalid(type.file_offset, "conflicting type arities");
                }
            }
        }
        for (const auto& child : type.children) {
            add(child);
        }
    }

    void check(const Tables& tables, const ArityIndex* arities = nullptr) {
        if (expected_.empty()) {
            return;
        }
        if (!arities) {
            for (uint32_t row = 1; row <= tables.count(42); ++row) {
                const auto found = expected_.find(tables.get(42, row, 2));
                if (found != expected_.end()) {
                    append_parameter(tables, row, found->second.actual);
                }
            }
        }
        for (const auto& entry : expected_) {
            const auto count = arities ? indexed_arity(*arities, entry.first) : entry.second.actual;
            if (count != entry.second.arity) {
                invalid(entry.second.offset, "local generic arity mismatch");
            }
        }
    }

private:
    struct Expected {
        size_t arity;
        size_t offset;
        uint32_t actual = 0;
    };
    std::map<uint32_t, Expected> expected_;
};

TypeSpec read_type(const PeView& pe, const Tables& tables, uint32_t token, GenericScope scope,
                   const ArityIndex* arities) {
    const auto source = origin(pe, tables, token, type_spec_table, 0);
    const auto blob = source.signature;
    auto type = decode_type_spec(pe.bytes().data() + blob.offset, blob.size, blob.offset,
                                 context(tables, scope));
    ArityChecks checks;
    checks.add(type);
    checks.check(tables, arities);
    return {source, std::move(type)};
}

MethodSignatureTree read_signature(const PeView& pe, const Tables& tables, uint32_t token,
                                    GenericScope scope, const ArityIndex* arities) {
    const uint32_t table = token >> 24;
    const uint32_t rid = token & rid_mask;
    MethodSignatureKind kind;
    size_t column;
    switch (table) {
    case method_def_table: kind = MethodSignatureKind::Definition; column = 4; break;
    case member_ref_table: kind = MethodSignatureKind::Reference; column = 2; break;
    case standalone_table: kind = MethodSignatureKind::Standalone; column = 0; break;
    default: invalid(0, "expected method signature token");
    }
    const auto source = origin(pe, tables, token, table, column);
    const auto blob = source.signature;
    const auto* data = pe.bytes().data() + blob.offset;
    if (kind == MethodSignatureKind::Definition) {
        const bool is_static = (tables.get(table, rid, 2) & 0x10) != 0;
        if (((data[0] & has_this) != 0) == is_static) {
            invalid(blob.offset, "method Static flag disagrees with signature");
        }
        scope = definition_scope(tables, token, arities);
    }
    Reader reader(data, blob.size, blob.offset, context(tables, scope));
    auto result = reader.signature(kind, kind == MethodSignatureKind::Definition);
    result.origin = source;
    ArityChecks checks;
    checks.add(result.signature);
    checks.check(tables, arities);
    return result;
}

}  // namespace

MethodSignatureTree decode_method_signature_tree(const uint8_t* data, size_t size_bytes,
                                                 size_t file_offset, SignatureContext scope,
                                                 MethodSignatureKind kind) {
    return Reader(data, size_bytes, file_offset, scope).signature(kind);
}

std::vector<TypeNode> decode_local_signature_tree(const uint8_t* data, size_t size_bytes,
                                                 size_t file_offset, SignatureContext scope) {
    return Reader(data, size_bytes, file_offset, scope).locals();
}

TypeNode decode_field_signature_tree(const uint8_t* data, size_t size_bytes,
                                     size_t file_offset, SignatureContext scope) {
    return Reader(data, size_bytes, file_offset, scope).field();
}

MethodSignatureTree read_method_signature(const PeView& pe, const Tables& tables, uint32_t token,
                                          GenericScope scope) {
    return read_signature(pe, tables, token, scope, nullptr);
}

GenericScope method_definition_scope(const Tables& tables, uint32_t token) {
    return definition_scope(tables, token, nullptr);
}

MethodSignatureReader::MethodSignatureReader(const PeView& pe, const Tables& tables)
    : pe_(pe), tables_(tables) {
    if (!tables.belongs_to(pe)) {
        invalid(0, "method signature index belongs to another module");
    }
    for (uint32_t row = 1; row <= tables.count(42); ++row) {
        const uint32_t owner = tables.get(42, row, 2);
        if (arities_.size() >= 65536 && !arities_.count(owner)) {
            throw ParseError{7, tables.offset(42, row, 2), "generic owner index limit"};
        }
        append_parameter(tables, row, arities_[owner]);
    }
}

MethodSignatureTree MethodSignatureReader::read(uint32_t token, GenericScope scope) const {
    return read_signature(pe_, tables_, token, scope, &arities_);
}

FieldSignatureTree MethodSignatureReader::read_field(uint32_t token, GenericScope caller) const {
    const auto table = token >> 24;
    const auto rid = token & rid_mask;
    if (table != field_def_table && table != member_ref_table) {
        invalid(0, "expected FieldDef or field MemberRef");
    }
    const auto source = origin(pe_, tables_, token, table, 2);
    const auto blob = source.signature;
    const auto* data = pe_.bytes().data() + blob.offset;
    if (!blob.size || data[0] != 0x06) invalid(blob.offset, "expected field signature");
    uint32_t arity = 0;
    if (table == field_def_table) {
        arity = indexed_arity(arities_, definition_owner(tables_, rid, 4) << 1);
    } else {
        const auto parent = tables_.get(table, rid, 0);
        const auto row = parent >> 3;
        switch (parent & 7u) {
        case 0: arity = indexed_arity(arities_, row << 1); break;
        case 1: case 2: break; // TypeRef or ModuleRef, no constructed owner.
        case 4: {
            const auto spec = read_type(pe_, tables_, (type_spec_table << 24) | row, caller, &arities_);
            if (spec.type.kind == Kind::GenericInst) {
                arity = static_cast<uint32_t>(spec.type.children.size() - 1);
            }
            break;
        }
        default: invalid(tables_.offset(table, rid, 0), "invalid field MemberRef parent");
        }
    }
    auto type = decode_field_signature_tree(data, blob.size, blob.offset, context(tables_, {arity, 0}));
    ArityChecks checks;
    checks.add(type);
    checks.check(tables_, &arities_);
    return {source, std::move(type)};
}

GenericScope MethodSignatureReader::method_scope(uint32_t token) const {
    return definition_scope(tables_, token, &arities_);
}

uint32_t MethodSignatureReader::type_arity(uint32_t token) const {
    const uint32_t row = token & rid_mask;
    if (token >> 24 != 2 || !row || row > tables_.count(2)) {
        invalid(0, "expected TypeDef token");
    }
    return indexed_arity(arities_, row << 1);
}

TypeNode decode_type_spec(const uint8_t* data, size_t size_bytes, size_t file_offset,
                          SignatureContext context) {
    Reader reader(data, size_bytes, file_offset, context);
    TypeNode result = reader.type();
    reader.finish();
    return result;
}

std::vector<TypeNode> decode_method_spec(const uint8_t* data, size_t size_bytes, size_t file_offset,
                                         SignatureContext context) {
    Reader reader(data, size_bytes, file_offset, context);
    auto result = reader.arguments();
    reader.finish();
    return result;
}

TypeSpec read_type_spec(const PeView& pe, const Tables& tables, uint32_t token, GenericScope scope) {
    return read_type(pe, tables, token, scope, nullptr);
}

MethodSpec read_method_spec(const PeView& pe, const Tables& tables, uint32_t token, GenericScope scope) {
    const auto source = origin(pe, tables, token, method_spec_table, 1);
    const auto blob = source.signature;
    auto arguments = decode_method_spec(pe.bytes().data() + blob.offset, blob.size, blob.offset,
                                        context(tables, scope));
    const uint32_t coded = tables.get(method_spec_table, token & rid_mask, 0);
    const uint32_t rid = coded >> 1;
    const uint32_t table = (coded & 1) != 0 ? member_ref_table : method_def_table;
    const uint32_t target = (table << 24) | rid;
    // MethodDef checks its real local scope. The MemberRef owner may be
    // external, so defer VAR binding to the resolver and still check MVAR.
    const auto declaration = read_method_signature(pe, tables, target, {0x10000u, 0});
    if (declaration.generic_arity != arguments.size()) {
        invalid(declaration.origin.signature.offset + (declaration.generic_arity ? 1 : 0),
                "MethodSpec and declaration arity mismatch");
    }
    ArityChecks checks;
    for (const auto& argument : arguments) {
        checks.add(argument);
    }
    checks.check(tables);
    return {source, target, std::move(arguments)};
}

}  // namespace novaclr::metadata
