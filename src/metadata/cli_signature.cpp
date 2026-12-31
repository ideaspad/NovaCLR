#include "cli_signature.h"

#include "cli_tables.h"

#include <algorithm>
#include <utility>

namespace novaclr::metadata {
namespace {

constexpr std::uint32_t max_type_depth = 64;
constexpr std::uint32_t max_signature_nodes = 131072;
constexpr std::uint32_t max_modifier_edges = 1u << 20;
constexpr std::uint32_t max_signature_bytes_per_image = 64u * 1024u * 1024u;
constexpr std::uint8_t has_this = 0x20;
constexpr std::uint8_t explicit_this = 0x40;
constexpr std::uint8_t generic_method = 0x10;
constexpr std::uint8_t vararg = 0x05;

enum class Position { Return, Parameter, Field, Local, Pointer, Array, Argument, Referent, Spec };

// A modifier, unlike a CLASS or VALUETYPE, may name a TypeSpec. Its
// expansion is the only signature edge that can recurse through the heap.
struct ModifierEdge {
    std::uint32_t source;
    std::uint32_t target;
    std::uint32_t file_offset;
};

// One grammar serves the load-time check, scalar eligibility and the owned
// signature tree used by binding. No address in the input escapes this reader.
class Reader {
public:
    Reader(Bytes blob, const CliTables* tables = nullptr, std::uint32_t base = unknown_offset,
           std::uint32_t token = 0, std::vector<ModifierEdge>* edges = nullptr)
        : blob_(blob), tables_(tables), base_(base), token_(token), edges_(edges) {}

    SignatureTree parse(SignatureKind kind) {
        if (!blob_.data || !blob_.size) {
            fail("Empty CLI signature", 0);
        }
        SignatureTree tree;
        tree.kind = kind;
        if (kind == SignatureKind::TypeSpec) {
            tree.return_type = type(Position::Spec, 1);
        } else {
            const auto header = take();
            tree.calling_convention = header;
            if (kind == SignatureKind::MemberRef && header == 0x06) {
                tree.kind = SignatureKind::Field;
            }
            if (kind == SignatureKind::StandAlone && header == 0x07) {
                tree.kind = SignatureKind::Local;
            }
            switch (tree.kind) {
            case SignatureKind::Field:
                require(header == 0x06, "Invalid field signature header", 0);
                tree.return_type = type(Position::Field, 1);
                break;
            case SignatureKind::Property:
                require(header == 0x08 || header == 0x28, "Invalid property signature header", 0);
                parameters(tree, count(false), 1, false, false);
                break;
            case SignatureKind::Local: {
                require(header == 0x07, "Invalid local signature header", 0);
                const auto length = count(true);
                require(length <= 0xfffe, "Invalid CLI local count", 1);
                sequence(tree.parameters, length, Position::Local, 1);
                break;
            }
            case SignatureKind::MethodSpec:
                require(header == 0x0a, "Invalid method instantiation header", 0);
                sequence(tree.type_arguments, count(true), Position::Argument, 1);
                break;
            case SignatureKind::MethodDef:
            case SignatureKind::MemberRef:
            case SignatureKind::StandAlone:
                method(tree, 1);
                break;
            default:
                fail("Invalid signature kind", 0);
            }
        }
        require(pos_ == blob_.size, "Trailing bytes in CLI signature", pos_);
        return tree;
    }

private:
    [[noreturn]] void fail(const char* reason, std::uint32_t at, Error code = Error::BadImage) const {
        const auto file_offset = base_ == unknown_offset ? unknown_offset : base_ + at;
        throw Failure{code, reason, file_offset, unknown_offset, token_};
    }

    void require(bool valid, const char* reason, std::uint32_t at) const {
        if (!valid) {
            fail(reason, at);
        }
    }

    bool next(std::uint8_t value) const {
        return pos_ < blob_.size && blob_.data[pos_] == value;
    }

    std::uint8_t take() {
        require(pos_ < blob_.size, "Truncated CLI signature", pos_);
        return blob_.data[pos_++];
    }

    // The high bits select 7, 14 or 29 payload bits. Signed array lower
    // bounds rotate the sign to bit zero before encoding, so minimal width
    // for these must be checked after sign extension.
    std::uint32_t compressed() {
        const auto first = take();
        if (first < 0x80) {
            return first;
        }
        require(first < 0xe0, "Reserved compressed integer prefix", pos_ - 1);
        const bool two = first < 0xc0;
        std::uint32_t value = first & (two ? 0x3fu : 0x1fu);
        for (int i = 0; i < (two ? 1 : 3); ++i) {
            value = (value << 8) | take();
        }
        return value;
    }

    std::uint32_t number() {
        const auto at = pos_;
        const auto value = compressed();
        const auto size = pos_ - at;
        require(size == 1 || (size == 2 ? value >= 128 : value >= 16384),
                "Noncanonical compressed unsigned integer", at);
        return value;
    }

    std::int32_t lower_bound() {
        const auto at = pos_;
        const auto value = compressed();
        const auto size = pos_ - at;
        const int shift = size == 1 ? 6 : size == 2 ? 13 : 28;
        const auto result = static_cast<std::int32_t>(value >> 1) - ((value & 1) ? (1 << shift) : 0);
        const int previous = size == 2 ? 64 : 8192;
        require(size == 1 || result < -previous || result >= previous,
                "Noncanonical compressed signed integer", at);
        return result;
    }

    std::uint32_t count(bool nonempty) {
        const auto at = pos_;
        const auto value = number();
        require(!nonempty || value, "Empty CLI signature sequence", at);
        if (value > 65535) {
            fail("CLI signature count limit", at, Error::LimitExceeded);
        }
        return value;
    }

    std::uint32_t type_token(bool modifier) {
        const auto at = pos_;
        const auto coded = number();
        const auto row = coded >> 2;
        const auto tag = coded & 3;
        require(tag < 2 || (modifier && tag == 2), "Invalid signature type tag", at);
        const std::uint32_t table = tag == 0 ? 2 : tag == 1 ? 1 : 27;
        require(row > 0 && row <= 0x00ffffff && (!tables_ || row <= tables_->rows(table)),
                "Invalid signature type row", at);
        if (tag == 2 && edges_ && token_ >> 24 == 27) {
            if (edges_->size() >= max_modifier_edges) {
                fail("CLI modifier dependency limit", at, Error::LimitExceeded);
            }
            edges_->push_back({token_ & 0x00ffffff, row, base_ + at});
        }
        return (table << 24) | row;
    }

    void node() {
        if (++nodes_ > max_signature_nodes) {
            fail("CLI signature node limit", pos_, Error::LimitExceeded);
        }
    }

    void array_shape(TypeSignature& result) {
        const auto at = pos_;
        result.rank = number();
        require(result.rank != 0, "Invalid zero array rank", at);
        if (result.rank > 32) {
            fail("CLI array rank limit", at, Error::LimitExceeded);
        }
        const auto size_at = pos_;
        const auto sizes = number();
        require(sizes <= result.rank, "Too many array sizes", size_at);
        for (std::uint32_t i = 0; i < sizes; ++i) {
            result.sizes.push_back(number());
        }
        const auto bound_at = pos_;
        const auto bounds = number();
        require(bounds <= result.rank, "Too many array lower bounds", bound_at);
        for (std::uint32_t i = 0; i < bounds; ++i) {
            result.lower_bounds.push_back(lower_bound());
        }
    }

    void sequence(std::vector<TypeSignature>& output, std::uint32_t length, Position where,
                  std::uint32_t depth) {
        for (std::uint32_t i = 0; i < length; ++i) {
            output.push_back(type(where, depth));
        }
    }

    TypeSignature type(Position where, std::uint32_t depth) {
        if (depth > max_type_depth) {
            fail("CLI signature nesting limit", pos_, Error::LimitExceeded);
        }
        node();
        TypeSignature result;
        // ECMA-335 II.23.2.6 allows CustomMod and Constraint (PINNED) in
        // either order on a local variable, with at most one PINNED.
        while (next(0x1f) || next(0x20) || (where == Position::Local && next(0x45))) {
            if (next(0x45)) {
                require(!result.pinned, "Duplicate pinned constraint", pos_);
                take();
                result.pinned = true;
            } else {
                node();
                const bool required = take() == 0x1f;
                result.modifiers.push_back({required, type_token(true)});
            }
        }
        const auto at = pos_;
        result.element = take();
        switch (result.element) {
        case 0x01:  // VOID
            require(where == Position::Return || where == Position::Pointer || where == Position::Spec,
                    "Void in non-return type", at);
            break;
        case 0x0f:  // PTR
            result.children.push_back(type(Position::Pointer, depth + 1));
            break;
        case 0x10:  // BYREF, including .NET ref fields
            require(where == Position::Field || where == Position::Local ||
                    where == Position::Parameter || where == Position::Return,
                    "Invalid managed reference position", at);
            result.children.push_back(type(Position::Referent, depth + 1));
            break;
        case 0x11:  // VALUETYPE
        case 0x12:  // CLASS
            result.token = type_token(false);
            break;
        case 0x13:  // VAR
        case 0x1e:  // MVAR
            result.index = number();
            if (result.element == 0x1e && method_arity_ != unknown_offset) {
                require(result.index < method_arity_, "Method type variable out of range", at);
            }
            break;
        case 0x14:  // ARRAY
        case 0x1d:  // SZARRAY
            result.children.push_back(type(Position::Array, depth + 1));
            if (result.element == 0x14) {
                array_shape(result);
            }
            break;
        case 0x15:  // GENERICINST
            result.generic_kind = take();
            require(result.generic_kind == 0x11 || result.generic_kind == 0x12,
                    "Invalid generic type kind", pos_ - 1);
            result.token = type_token(false);
            sequence(result.children, count(true), Position::Argument, depth + 1);
            break;
        case 0x16:  // TYPEDBYREF
            // The shipped CoreLib also uses TypedReference returns and a
            // private pointer-to-TypedReference import. Neither form grants
            // permission to store a typed reference outside an active frame.
            require(!result.pinned, "Typed reference cannot be pinned", at);
            require(where != Position::Array && where != Position::Field && where != Position::Argument,
                    "Invalid typed reference storage", at);
            break;
        case 0x1b: {  // FNPTR
            SignatureTree function;
            function.kind = SignatureKind::StandAlone;
            function.calling_convention = take();
            method(function, depth + 1);
            result.calling_convention = function.calling_convention;
            result.sentinel = function.sentinel;
            result.children.push_back(std::move(function.return_type));
            for (auto& parameter : function.parameters) {
                result.children.push_back(std::move(parameter));
            }
            break;
        }
        default:
            require((result.element >= 0x02 && result.element <= 0x0e) ||
                    result.element == 0x18 || result.element == 0x19 || result.element == 0x1c,
                    "Invalid CLI signature element", at);
        }
        return result;
    }

    void parameters(SignatureTree& tree, std::uint32_t length, std::uint32_t depth,
                    bool allow_void, bool allow_sentinel) {
        tree.return_type = type(allow_void ? Position::Return : Position::Parameter, depth);
        for (std::uint32_t i = 0; i < length; ++i) {
            if (next(0x41)) {
                require(allow_sentinel && tree.sentinel == unknown_offset, "Invalid vararg sentinel", pos_);
                tree.sentinel = i;
                take();
            }
            tree.parameters.push_back(type(Position::Parameter, depth));
        }
    }

    void method(SignatureTree& tree, std::uint32_t depth) {
        const auto header = tree.calling_convention;
        const auto at = pos_ - 1;
        const bool standalone = tree.kind == SignatureKind::StandAlone;
        const auto convention = header & 0x0f;
        require(!(header & 0x80) && (!(header & explicit_this) || (standalone && (header & has_this))),
                "Invalid CLI method flags", at);
        require(convention == 0 || convention == vararg ||
                (standalone && (convention <= 4 || convention == 9)),
                "Invalid CLI calling convention", at);
        if (header & generic_method) {
            require(!standalone && convention == 0, "Invalid generic calling convention", at);
            tree.generic_count = count(true);
        }
        if (!standalone) {
            method_arity_ = tree.generic_count;
        }
        const auto length = count(false);
        require(!(header & explicit_this) || length, "Missing explicit receiver", at);
        const bool allow_sentinel = tree.kind != SignatureKind::MethodDef &&
                                    (convention == vararg || convention == 1);
        parameters(tree, length, depth, true, allow_sentinel);
    }

    Bytes blob_;
    const CliTables* tables_;
    std::uint32_t base_;
    std::uint32_t token_;
    std::vector<ModifierEdge>* edges_;
    std::uint32_t pos_ = 0;
    std::uint32_t nodes_ = 0;
    std::uint32_t method_arity_ = unknown_offset;
};

// TypeSpec rows are visited in row order, so outgoing edges are contiguous.
// Cache longest tails as well as marking active rows. An already visited
// short suffix can still make a new prefix exceed the depth limit.
std::uint32_t check_modifiers(const std::vector<ModifierEdge>& edges, std::vector<std::uint8_t>& state,
                              std::uint32_t row, std::uint32_t depth) {
    constexpr std::uint8_t active = 0xff;
    if (state[row]) {
        return state[row];
    }
    state[row] = active;
    std::uint32_t longest = 1;
    auto it = std::lower_bound(edges.begin(), edges.end(), row,
        [](const ModifierEdge& edge, std::uint32_t source) { return edge.source < source; });
    for (; it != edges.end() && it->source == row; ++it) {
        if (state[it->target] == active) {
            throw Failure{Error::BadImage, "Cyclic TypeSpec modifier", it->file_offset,
                          unknown_offset, 0x1b000000u | row};
        }
        if (depth >= max_type_depth || state[it->target] > max_type_depth - depth) {
            throw Failure{Error::LimitExceeded, "CLI modifier nesting limit", it->file_offset,
                          unknown_offset, 0x1b000000u | row};
        }
        const auto tail = check_modifiers(edges, state, it->target, depth + 1);
        longest = std::max(longest, tail + 1);
    }
    state[row] = static_cast<std::uint8_t>(longest);
    return longest;
}

bool plain_i32(const TypeSignature& type) {
    return type.element == 0x08 && type.modifiers.empty() && !type.pinned;
}

struct SignatureColumn {
    std::uint32_t table;
    std::uint32_t column;
    SignatureKind kind;
};

constexpr SignatureColumn signature_columns[] = {
    {4, 2, SignatureKind::Field}, {6, 4, SignatureKind::MethodDef},
    {10, 2, SignatureKind::MemberRef}, {17, 0, SignatureKind::StandAlone},
    {23, 2, SignatureKind::Property}, {27, 0, SignatureKind::TypeSpec},
    {43, 1, SignatureKind::MethodSpec}
};

}  // namespace

SignatureTree parse_signature(Bytes blob, SignatureKind kind) {
    return Reader(blob).parse(kind);
}

MethodSignature method_signature(Bytes blob) {
    const auto tree = parse_signature(blob, SignatureKind::MethodDef);
    const bool i32 = tree.calling_convention == 0 && plain_i32(tree.return_type) &&
                     std::all_of(tree.parameters.begin(), tree.parameters.end(), plain_i32);
    return {static_cast<std::uint32_t>(tree.parameters.size()), i32};
}

std::uint32_t i32_locals(Bytes blob) {
    const auto tree = parse_signature(blob, SignatureKind::Local);
    if (!std::all_of(tree.parameters.begin(), tree.parameters.end(), plain_i32)) {
        throw Failure{Error::Unsupported, "Local type is outside the i32 subset"};
    }
    return static_cast<std::uint32_t>(tree.parameters.size());
}

void validate_signatures(const CliTables& tables, Bytes file) {
    // GenericParam.Owner uses TypeOrMethodDef, low bit set for methods.
    std::vector<std::uint32_t> arity(tables.rows(6) + 1);
    std::vector<std::uint32_t> reference_arity(tables.rows(10) + 1);
    for (std::uint32_t row = 1; row <= tables.rows(42); ++row) {
        const auto token = 0x2a000000u | row;
        const auto owner = tables.column(token, 2);
        if (owner & 1) {
            auto& next_index = arity[owner >> 1];
            if (tables.column(token, 0) != next_index) {
                throw Failure{Error::BadImage, "Invalid method generic parameter number",
                              tables.file_offset(token), unknown_offset, token};
            }
            ++next_index;
        }
    }
    auto remaining = max_signature_bytes_per_image;
    std::vector<ModifierEdge> edges;
    for (const auto& column : signature_columns) {
        for (std::uint32_t row = 1; row <= tables.rows(column.table); ++row) {
            const auto token = (column.table << 24) | row;
            const auto index = tables.column(token, column.column);
            const auto blob = tables.blob(index);
            const auto base = tables.blob_file_offset(index);
            if (!file.data || base > file.size || blob.size > file.size - base || !blob.size) {
                throw Failure{Error::BadImage, "Missing CLI signature",
                              tables.file_offset(token, column.column), unknown_offset, token};
            }
            if (blob.size > remaining) {
                throw Failure{Error::LimitExceeded, "Image signature work limit", base, unknown_offset, token};
            }
            remaining -= blob.size;
            const auto tree = Reader(blob, &tables, base, token, &edges).parse(column.kind);
            if (column.kind == SignatureKind::MethodDef) {
                const bool is_static = (tables.column(token, 2) & 0x10) != 0;
                if (is_static == ((tree.calling_convention & has_this) != 0)) {
                    throw Failure{Error::BadImage, "Method receiver disagrees with attributes",
                                  base, unknown_offset, token};
                }
                if (tree.generic_count != arity[row]) {
                    throw Failure{Error::BadImage, "Method generic arity disagrees with metadata",
                                  base + (tree.generic_count ? 1u : 0u), unknown_offset, token};
                }
            } else if (column.kind == SignatureKind::MemberRef) {
                reference_arity[row] = tree.generic_count;
            } else if (column.kind == SignatureKind::MethodSpec) {
                const auto owner = tables.column(token, 0);
                const auto expected = (owner & 1) ? reference_arity[owner >> 1] : arity[owner >> 1];
                if (tree.type_arguments.size() != expected) {
                    throw Failure{Error::BadImage, "Invalid method instantiation arity",
                                  base + 1, unknown_offset, token};
                }
            }
        }
    }
    if (!edges.empty()) {
        std::vector<std::uint8_t> state(tables.rows(27) + 1);
        for (const auto& edge : edges) {
            check_modifiers(edges, state, edge.source, 1);
        }
    }
}

}  // namespace novaclr::metadata
