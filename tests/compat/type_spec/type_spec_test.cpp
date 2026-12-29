#include "metadata/type_spec.h"

#include "metadata/image.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

namespace {

namespace meta = novaclr::metadata;
using Kind = meta::ElementType;
using Bytes = std::vector<uint8_t>;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

template<class F>
void reject(F read, size_t offset, int32_t status = 3) {
    try {
        read();
    } catch (const meta::ParseError& error) {
        CHECK(error.status == status && error.offset == offset && error.reason && *error.reason);
        return;
    }
    CHECK(false);
}

template<class T>
std::string numbers(const std::vector<T>& list) {
    std::string text;
    for (const auto value : list) {
        if (!text.empty()) {
            text += ',';
        }
        text += std::to_string(value);
    }
    return text;
}

std::string show(const meta::TypeNode& node);

std::string join(const std::vector<meta::TypeNode>& nodes, size_t start = 0) {
    std::string text;
    for (size_t i = start; i < nodes.size(); ++i) {
        if (i > start) {
            text += ',';
        }
        text += show(nodes[i]);
    }
    return text;
}

std::string show(const meta::TypeNode& node) {
    const auto child = [&] { return show(node.children.at(0)); };
    const auto tag = std::to_string(static_cast<uint8_t>(node.kind));
    switch (node.kind) {
    case Kind::Class:
    case Kind::ValueType:
        return "t" + tag + ":" + std::to_string(node.type_token);
    case Kind::Pointer: return "ptr(" + child() + ")";
    case Kind::ByRef: return "byref(" + child() + ")";
    case Kind::SzArray: return "vector(" + child() + ")";
    case Kind::Var: return "!" + std::to_string(node.variable);
    case Kind::MethodVar: return "!!" + std::to_string(node.variable);
    case Kind::Array:
        return "array(" + child() + ";" + std::to_string(node.rank) + ";" +
               numbers(node.sizes) + ";" + numbers(node.lower_bounds) + ")";
    case Kind::GenericInst: return "inst(" + child() + ";" + join(node.children, 1) + ")";
    case Kind::FunctionPointer:
        return "fn(" + std::to_string(node.calling_convention) + ";" +
               std::to_string(node.required_parameter_count) + ";" + child() + ";" +
               join(node.children, 1) + ")";
    case Kind::RequiredModifier:
    case Kind::OptionalModifier:
        return std::string(node.kind == Kind::RequiredModifier ? "req" : "opt") +
               "(t0:" + std::to_string(node.type_token) + ";" + child() + ")";
    default: return "p" + tag;
    }
}

constexpr size_t base = 0x845;
constexpr meta::SignatureContext context{3, 2, 1, 2};

meta::TypeNode decode(const Bytes& bytes) {
    return meta::decode_type_spec(bytes.data(), bytes.size(), base, context);
}

void test_limits() {
    const auto bad = [](const Bytes& bytes, size_t relative, int32_t status = 3) {
        reject([&] { decode(bytes); }, base + relative, status);
    };
    bad({}, 0);
    bad({8, 8}, 1);
    bad({0x11, 0}, 1);
    bad({0x12, 0x10}, 1);
    bad({0x12, 0x06}, 1);
    bad({0x1f, 0x07, 8}, 1);
    bad({0x13, 1}, 1);
    bad({0x1e, 2}, 1);
    bad({0x13, 0xe0}, 1);
    bad({0x13, 0x80, 0}, 1);
    bad({0x13, 0xc0, 0, 0, 0}, 1);
    bad({0x10, 0x10, 8}, 1);
    bad({0x1d, 0x10, 8}, 1);
    bad({0x1d, 1}, 1);
    bad({0x15, 0x11, 4, 0}, 3);
    bad({0x15, 0x11, 4, 1, 0x0f, 8}, 4);
    bad({0x14, 8, 0, 0, 0}, 2);
    bad({0x14, 8, 1, 2, 0, 0}, 3);
    bad({0x14, 8, 1, 0, 1, 0x80, 0}, 5);
    bad({0x14, 8, 0x90, 1}, 2, 7);
    bad({0x1b, 0x40, 0, 1}, 1);
    bad({0x1b, 0, 1, 1, 0x41, 8}, 4);
    bad({0x1b, 5, 2, 1, 0x41, 8, 0x41, 8}, 6);
    CHECK(show(decode({0x1b, 5, 2, 1, 8, 0x41, 0x0a})) == "fn(5;1;p1;p8,p10)");
    CHECK(show(decode({0x10, 0x20, 5, 8})) == "byref(opt(t0:16777217;p8))");
    CHECK(show(decode({0x14, 8, 3, 2, 2, 0x80, 0x80, 3, 0x7f, 0x80, 1, 0xc0, 0, 0x40, 0}))
          == "array(p8;3;2,128;-1,-8192,8192)");
    Bytes nested(63, 0x1d);
    nested.push_back(8);
    CHECK(decode(nested).kind == Kind::SzArray);
    nested.insert(nested.begin(), 0x1d);
    bad(nested, 64, 7);

    const auto method = [](const Bytes& bytes) {
        return meta::decode_method_spec(bytes.data(), bytes.size(), base, context);
    };
    reject([&] { method({0, 1, 8}); }, base);
    reject([&] { method({0x0a, 0}); }, base + 1);
    reject([&] { method({0x0a, 1, 0x10, 8}); }, base + 2);
    reject([&] { method({0x0a, 1, 8, 8}); }, base + 3);
    Bytes wide{0x0a, 0x90, 0};
    wide.insert(wide.end(), 4096, 8);
    CHECK(method(wide).size() == 4096);
    wide[2] = 1;
    wide.push_back(8);
    reject([&] { method(wide); }, base + 1, 7);
}

std::string format_mvid(const meta::SpecOrigin& source) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const uint8_t byte : source.mvid) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

void test_oracle(const Bytes& bytes, std::ifstream& reference) {
    const meta::PeView pe(bytes);
    const meta::Tables tables(pe);
    constexpr meta::GenericScope scope{1, 1};
    std::string mvid;
    uint32_t types = 0;
    uint32_t methods = 0;
    CHECK(reference >> mvid >> types >> methods);
    CHECK(types == tables.count(27) && methods == tables.count(43));
    CHECK(types >= 10 && methods >= 5);
    uint32_t token = 0;
    uint32_t target = 0;
    std::string expected;
    uint32_t checked = 0;
    while (reference >> token >> target >> expected) {
        meta::SpecOrigin source;
        std::string actual;
        if (target) {
            const auto spec = meta::read_method_spec(pe, tables, token, scope);
            source = spec.origin;
            CHECK(spec.method_token == target);
            actual = join(spec.arguments);
        } else {
            const auto spec = meta::read_type_spec(pe, tables, token, scope);
            source = spec.origin;
            CHECK(spec.type.file_offset == source.signature.offset);
            actual = show(spec.type);
        }
        CHECK(source.token == token && format_mvid(source) == mvid);
        if (actual != expected) {
            std::fprintf(stderr, "token %08X: expected %s, got %s\n", token, expected.c_str(), actual.c_str());
            std::exit(1);
        }
        Bytes changed = bytes;
        changed.at(source.signature.offset) = 0xff;
        const meta::PeView corrupt(changed);
        const meta::Tables damaged(corrupt);
        reject([&] {
            if (target) {
                meta::read_method_spec(corrupt, damaged, token, scope);
            } else {
                meta::read_type_spec(corrupt, damaged, token, scope);
            }
        }, source.signature.offset);
        ++checked;
    }
    CHECK(reference.eof() && checked == types + methods);
    // Redirect a valid generic type to the nongeneric local Use class. Leave
    // the signature grammar and all metadata table indexes structurally valid.
    uint32_t nongeneric = 0;
    for (uint32_t i = 1; i <= tables.count(2); ++i) {
        if (tables.string(tables.get(2, i, 1)) == "Use") {
            nongeneric = i;
        }
    }
    CHECK(nongeneric && nongeneric < 32);
    bool type_arity_checked = false;
    for (uint32_t i = 1; i <= types; ++i) {
        const auto original = meta::read_type_spec(pe, tables, 0x1b000000 | i, scope);
        if (original.type.kind == Kind::GenericInst) {
            Bytes changed = bytes;
            const size_t at = original.type.children[0].file_offset + 1;
            CHECK(changed.at(at) < 0x80);
            changed[at] = static_cast<uint8_t>(nongeneric << 2);
            const meta::PeView wrong(changed);
            const meta::Tables wrong_tables(wrong);
            reject([&] { meta::read_type_spec(wrong, wrong_tables, original.origin.token, scope); },
                   original.type.file_offset);
            type_arity_checked = true;
            break;
        }
    }
    CHECK(type_arity_checked);
    // Mismatch the generic arity in the referenced MethodDef or MemberRef,
    // without changing the MethodSpec argument blob.
    for (uint32_t i = 1; i <= methods; ++i) {
        const auto original = meta::read_method_spec(pe, tables, 0x2b000000 | i, scope);
        const auto table = original.method_token >> 24;
        const auto rid = original.method_token & 0xffffff;
        const auto signature = tables.blob(tables.get(table, rid, table == 6 ? 4 : 2));
        Bytes changed = bytes;
        changed.at(signature.offset + 1) = 0;
        const meta::PeView wrong(changed);
        const meta::Tables wrong_tables(wrong);
        reject([&] { meta::read_method_spec(wrong, wrong_tables, original.origin.token, scope); },
               signature.offset + 1);
    }
    const Bytes copy = bytes;
    reject([&] { meta::read_type_spec(meta::PeView(copy), tables, 0x1b000001, scope); }, 0);
    reject([&] { meta::read_type_spec(pe, tables, 0x1b000000, scope); }, 0);
    reject([&] { meta::read_method_spec(pe, tables, 0x1b000001, scope); }, 0);
    reject([&] { meta::read_method_spec(pe, tables, 0x2bffffff, scope); }, 0);
    CHECK(meta::read_type_spec(pe, tables, 0x1b000001, scope).origin.token == 0x1b000001);
    std::printf("TASK-025 metadata only: %u TypeSpec, %u MethodSpec, %u damaged rows and "
                "%u arity errors rejected\n", types, methods, checked, methods + 1);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    try {
        test_limits();
        std::ifstream input(argv[1], std::ios::binary);
        std::ifstream reference(argv[2]);
        CHECK(input && reference);
        const Bytes bytes{std::istreambuf_iterator<char>(input), {}};
        test_oracle(bytes, reference);
    } catch (const meta::ParseError& error) {
        std::fprintf(stderr, "unexpected status %d at %zu: %s\n", error.status, error.offset, error.reason);
        return 1;
    }
    return 0;
}
