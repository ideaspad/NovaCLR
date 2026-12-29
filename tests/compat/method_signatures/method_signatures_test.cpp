#include "metadata/type_spec.h"

#include "metadata/image.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

namespace meta = novaclr::metadata;
using Kind = meta::ElementType;
using Node = meta::TypeNode;
using Bytes = std::vector<uint8_t>;

void require(bool ok, const char* reason) {
    if (!ok) {
        throw std::runtime_error(reason);
    }
}

template<class T>
void numbers(const std::vector<T>& values) {
    const char* separator = "";
    for (const auto value : values) {
        std::cout << separator << value;
        separator = ",";
    }
}

// Match the type_spec oracle's ISignatureTypeProvider representation.
void display(const Node& node) {
    const auto tag = static_cast<unsigned>(node.kind);
    switch (node.kind) {
    case Kind::Class:
    case Kind::ValueType:
        std::cout << 't' << tag << ':' << node.type_token;
        return;
    case Kind::Var:
    case Kind::MethodVar:
        std::cout << (node.kind == Kind::Var ? "!" : "!!") << node.variable;
        return;
    case Kind::FunctionPointer:
        std::cout << "fn(" << static_cast<unsigned>(node.calling_convention)
                  << ';' << node.required_parameter_count << ';';
        break;
    case Kind::GenericInst: std::cout << "inst("; break;
    case Kind::Pinned: std::cout << "pinned("; break;
    case Kind::ByRef: std::cout << "byref("; break;
    case Kind::Pointer: std::cout << "ptr("; break;
    case Kind::SzArray: std::cout << "vector("; break;
    case Kind::Array: std::cout << "array("; break;
    case Kind::RequiredModifier:
    case Kind::OptionalModifier:
        std::cout << (node.kind == Kind::RequiredModifier ? "req" : "opt")
                  << "(t0:" << node.type_token << ';';
        break;
    default:
        require(node.children.empty(), "unexpected primitive children");
        std::cout << 'p' << tag;
        return;
    }
    display(node.children.at(0));
    if (node.kind == Kind::GenericInst || node.kind == Kind::FunctionPointer) {
        std::cout << ';';
        for (size_t i = 1; i < node.children.size(); ++i) {
            if (i > 1) {
                std::cout << ',';
            }
            display(node.children[i]);
        }
    } else {
        require(node.children.size() == 1, "unexpected unary type arity");
        if (node.kind == Kind::Array) {
            std::cout << ';' << node.rank << ';';
            numbers(node.sizes);
            std::cout << ';';
            numbers(node.lower_bounds);
        }
    }
    std::cout << ')';
}

void check_children(const Bytes& bytes, const Node& parent, size_t& position, size_t end) {
    for (const auto& child : parent.children) {
        require(child.file_offset > position && child.file_offset < end, "wrong type location");
        position = child.file_offset;
        require(bytes.at(position) == static_cast<uint8_t>(child.kind), "wrong type tag");
        check_children(bytes, child, position, end);
    }
}

// A table row need not have a unique caller. In the fixtures use the largest
// declared scope in this module, keeping type and method variables separate.
meta::GenericScope caller_bounds(const meta::Tables& tables) {
    meta::GenericScope result{};
    for (uint32_t i = 1; i <= tables.count(42); ++i) {
        auto& bound = (tables.get(42, i, 2) & 1u) ? result.method_arity : result.type_arity;
        bound = std::max(bound, tables.get(42, i, 0) + 1u);
    }
    return result;
}

meta::GenericScope scope_for(const meta::PeView& pe, const meta::Tables& tables,
                             uint32_t table, uint32_t row, meta::GenericScope caller) {
    if (table == 0x11 || table == 0x1b || table == 0x2b) return caller;
    if (table == 0x0a) {
        const uint32_t parent = tables.get(table, row, 0);
        if ((parent & 7) == 4) {  // MemberRefParent.TypeSpec
            const auto type = meta::read_type_spec(pe, tables, 0x1b000000 | (parent >> 3), caller);
            if (type.type.kind == Kind::GenericInst) {
                return {static_cast<uint32_t>(type.type.children.size() - 1), 0};
            }
        }
    }
    return {};
}

void check_field_syntax() {
    static constexpr size_t base = 37;
    const auto decode = [](const Bytes& bytes) {
        return meta::decode_field_signature_tree(bytes.data(), bytes.size(), base, {2, 1, 1, 1});
    };
    const auto reject = [&](const Bytes& bytes, size_t at, int32_t status = 3) {
        try {
            decode(bytes);
        } catch (const meta::ParseError& error) {
            if (error.status == status && error.offset == base + at && error.reason && *error.reason) return;
            throw;
        }
        throw std::runtime_error("malformed field signature accepted");
    };
    reject({}, 0);
    reject({0, 0, 8}, 0);
    reject({6}, 1);
    reject({6, 1}, 1); // void
    reject({6, 0x45, 8}, 1); // pinned local
    reject({6, 0x10, 0x10, 8}, 2);
    reject({6, 0x1e, 0}, 2); // No field MVAR, even within a generic caller.
    reject({6, 0x13, 1}, 2);
    reject({6, 0x1f, 9, 8}, 2);
    reject({6, 0x20, 5}, 3);
    reject({6, 0x1b, 0, 1, 1}, 5);
    reject({6, 8, 8}, 2);
    reject({6, 0x16, 8}, 2);
    reject({6, 0x10, 0x16}, 2); // ByRef element.
    reject({6, 0x1d, 0x20, 5, 0x16}, 4);
    reject({6, 0x14, 0x16, 1, 0, 0}, 2);
    reject({6, 0x15, 0x12, 5, 1, 0x16}, 5);
    reject({6, 0x0f, 0x10, 8}, 2);
    for (const Bytes& bytes : {Bytes{0x16}, Bytes{0x1f, 5, 0x16}}) {
        try {
            meta::decode_type_spec(bytes.data(), bytes.size(), base, {2, 1, 1, 1});
            throw std::runtime_error("TypedReference accepted as a TypeSpec root");
        } catch (const meta::ParseError& error) {
            require(error.status == 3 && error.offset == base + bytes.size() - 1,
                    "wrong TypedReference TypeSpec rejection");
        }
    }
    const auto typed = decode({6, 0x16});
    const auto modified = decode({6, 0x20, 5, 0x1f, 8, 0x16});
    const auto& required = modified.children.at(0);
    require(typed.kind == Kind::TypedByRef && typed.file_offset == base + 1 &&
            modified.kind == Kind::OptionalModifier && modified.type_token == 0x01000001u &&
            required.kind == Kind::RequiredModifier && required.type_token == 0x02000002u &&
            required.children.at(0).kind == Kind::TypedByRef && required.children.at(0).file_offset == base + 5,
            "lost TypedReference field or its modifiers");
    const auto pointer = decode({6, 0x0f, 0x16});
    require(pointer.kind == Kind::Pointer && pointer.children.at(0).kind == Kind::TypedByRef,
            "lost existing CoreLib TypedReference pointer");
    Bytes nested{6};
    for (unsigned i = 0; i < 63; ++i) nested.insert(nested.end(), {0x20, 5});
    nested.push_back(8);
    require(decode(nested).kind == Kind::OptionalModifier, "bounded field modifier chain");
    nested.insert(nested.begin() + 1, {0x20, 5});
    reject(nested, 129, 7);
    const auto result = decode({6, 0x1f, 5, 0x20, 8, 0x10, 0x13, 0});
    const auto& next = result.children.at(0);
    const auto& ref = next.children.at(0);
    require(result.kind == Kind::RequiredModifier && result.type_token == 0x01000001u &&
            next.kind == Kind::OptionalModifier && next.type_token == 0x02000002u &&
            ref.kind == Kind::ByRef && ref.children.at(0).kind == Kind::Var,
            "lost ordered field modifiers after rejection");
}

void export_rows(const Bytes& bytes, std::string_view mode, uint32_t& token) {
    const meta::PeView pe(bytes);
    const meta::Tables tables(pe);
    const meta::MethodSignatureReader reader(pe, tables);
    const auto bounds = mode == "catalog" ? meta::GenericScope{0x10000, 0x10000} : caller_bounds(tables);
    const auto guid = tables.guid(tables.get(0, 1, 2));
    require(guid.size == 16, "missing module identifier");
    constexpr char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < guid.size; ++i) {
        const uint8_t byte = bytes.at(guid.offset + i);
        std::cout << hex[byte >> 4] << hex[byte & 15];
    }
    constexpr std::array<uint32_t, 6> tables_to_visit{0x04, 0x06, 0x0a, 0x11, 0x1b, 0x2b};
    const auto count = [&](uint32_t table) {
        return mode == "definitions" && table > 0x06 ? 0u : tables.count(table);
    };
    for (const auto table : tables_to_visit) std::cout << ' ' << count(table);
    std::cout << '\n';
    for (const auto table : tables_to_visit) {
        const size_t column = table == 0x06 ? 4 : table == 0x04 || table == 0x0a ? 2 : table == 0x2b ? 1 : 0;
        for (uint32_t row = 1; row <= count(table); ++row) {
            token = (table << 24) | row;
            const auto blob = tables.blob(tables.get(table, row, column));
            const uint8_t convention = bytes.at(blob.offset);
            const auto check_origin = [&](const meta::SpecOrigin& origin) {
                require(std::equal(origin.mvid.begin(), origin.mvid.end(), bytes.data() + guid.offset),
                        "wrong source module");
                require(origin.token == token && origin.signature.offset == blob.offset &&
                        origin.signature.size == blob.size, "wrong source token or range");
            };
            const bool field = table == 0x04 || (table == 0x0a && convention == 6);
            const bool local = table == 0x11 && convention == 7;
            // A catalog row alone has no caller. Compare syntax with a bounded
            // variable scope. MethodDefs still derive both arities from metadata.
            // The field reader uses this scope only for an open TypeSpec parent.
            auto scope = mode == "catalog" || field ? bounds : scope_for(pe, tables, table, row, bounds);
            if ((field && table == 0x0a) || local) {
                try {
                    reader.read(token);
                    throw std::runtime_error("field or local signature accepted as a method");
                } catch (const meta::ParseError& error) {
                    require(error.status == 3 && error.offset == blob.offset && error.reason &&
                            *error.reason, "wrong non-method rejection");
                }
            }
            if (field) {
                const auto result = reader.read_field(token, scope);
                check_origin(result.origin);
                size_t position = result.type.file_offset;
                require(convention == 6 && position == blob.offset + 1 && position < blob.offset + blob.size &&
                        bytes.at(position) == static_cast<uint8_t>(result.type.kind), "wrong field signature");
                check_children(bytes, result.type, position, blob.offset + blob.size);
                std::cout << token << ' ' << blob.offset << ' ' << blob.size << " 0 field(";
                display(result.type);
                std::cout << ")\n";
                continue;
            }
            if (table == 0x1b) {
                const auto spec = meta::read_type_spec(pe, tables, token, scope);
                check_origin(spec.origin);
                require(spec.type.file_offset == blob.offset && static_cast<uint8_t>(spec.type.kind) == convention,
                        "wrong TypeSpec root");
                size_t position = blob.offset;
                check_children(bytes, spec.type, position, blob.offset + blob.size);
                std::cout << token << ' ' << blob.offset << ' ' << blob.size << " 0 ";
                display(spec.type);
                std::cout << '\n';
                continue;
            }
            if (table == 0x2b) {
                const auto spec = meta::read_method_spec(pe, tables, token, scope);
                check_origin(spec.origin);
                require(!spec.arguments.empty(), "empty MethodSpec");
                std::cout << token << ' ' << blob.offset << ' ' << blob.size << ' ' << spec.method_token << ' ';
                size_t position = blob.offset;
                for (size_t i = 0; i < spec.arguments.size(); ++i) {
                    if (i) std::cout << ',';
                    const auto& argument = spec.arguments[i];
                    require(argument.file_offset > position && argument.file_offset < blob.offset + blob.size,
                            "wrong argument location");
                    position = argument.file_offset;
                    require(bytes.at(position) == static_cast<uint8_t>(argument.kind), "wrong argument tag");
                    check_children(bytes, argument, position, blob.offset + blob.size);
                    display(argument);
                }
                std::cout << '\n';
                continue;
            }
            if (table == 0x0a && (convention & 0x0f) == 5) {
                scope = {};  // A vararg declaration cannot have a generic owner.
            }
            if (local) {
                const meta::SignatureContext context{
                    tables.count(2), tables.count(1), scope.type_arity, scope.method_arity};
                const auto locals = meta::decode_local_signature_tree(
                    bytes.data() + blob.offset, blob.size, blob.offset, context);
                size_t position = blob.offset;
                std::cout << token << ' ' << blob.offset << ' ' << blob.size << " 0 locals(";
                for (size_t i = 0; i < locals.size(); ++i) {
                    if (i) std::cout << ',';
                    const auto& variable = locals[i];
                    require(variable.file_offset > position && variable.file_offset < blob.offset + blob.size,
                            "wrong local location");
                    position = variable.file_offset;
                    require(bytes.at(position) == static_cast<uint8_t>(variable.kind), "wrong local tag");
                    check_children(bytes, variable, position, blob.offset + blob.size);
                    display(variable);
                }
                std::cout << ")\n";
                continue;
            }
            const auto result = reader.read(token, scope);
            check_origin(result.origin);
            require(result.signature.kind == Kind::FunctionPointer &&
                    result.signature.file_offset == blob.offset &&
                    result.signature.calling_convention == convention, "wrong signature header");
            size_t position = blob.offset;
            check_children(bytes, result.signature, position, blob.offset + blob.size);
            std::cout << token << ' ' << blob.offset << ' ' << blob.size << ' '
                      << result.generic_arity << ' ';
            display(result.signature);
            std::cout << '\n';
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    uint32_t token = 0;
    try {
        require(argc == 3, "usage: method_signatures_test DLL all|definitions|catalog");
        const std::string_view mode(argv[2]);
        require(mode == "all" || mode == "definitions" || mode == "catalog", "invalid mode");
        if (mode == "all") check_field_syntax();
        std::ifstream input(argv[1], std::ios::binary);
        require(input.is_open(), "assembly open failed");
        const Bytes bytes(std::istreambuf_iterator<char>(input), {});
        require(!input.bad() && !bytes.empty(), "assembly read failed");
        export_rows(bytes, mode, token);
        return std::cout.flush() ? 0 : 1;
    } catch (const meta::ParseError& error) {
        std::fprintf(stderr, "token 0x%08X status %d offset %zu: %s\n",
                     token, error.status, error.offset, error.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "token 0x%08X: %s\n", token, error.what());
    }
    return 1;
}
