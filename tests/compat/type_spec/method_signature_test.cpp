#include "metadata/type_spec.h"

#include "metadata/image.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

namespace meta = novaclr::metadata;
using Kind = meta::ElementType;
using Form = meta::MethodSignatureKind;
using Bytes = std::vector<uint8_t>;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

constexpr size_t base = 0x1789;
constexpr meta::SignatureContext scope{3, 2, 2, 3};
constexpr meta::SignatureContext plain{3, 2, 0, 0};

meta::MethodSignatureTree decode(const Bytes& data, Form form = Form::Definition,
                                 meta::SignatureContext context = plain) {
    return meta::decode_method_signature_tree(data.data(), data.size(), base, context, form);
}

std::vector<meta::TypeNode> locals(const Bytes& data) {
    return meta::decode_local_signature_tree(data.data(), data.size(), base, scope);
}

template<class Action>
void rejected(Action action, size_t expected, int32_t status = 3) {
    try {
        action();
    } catch (const meta::ParseError& error) {
        if (error.offset != expected || error.status != status) {
            std::fprintf(stderr, "expected %d at %zu, got %d at %zu (%s)\n",
                         status, expected, error.status, error.offset, error.reason);
            std::exit(1);
        }
        CHECK(error.reason && *error.reason);
        return;
    }
    CHECK(false);
}

void bad(const Bytes& data, size_t relative, Form form = Form::Definition, int32_t status = 3) {
    rejected([&] { decode(data, form); }, base + relative, status);
}

void check_slots() {
    // ECMA-335 II.23.2. The declaration has 128 method parameters in its
    // generic scope, independent of the three in the supplied caller scope.
    Bytes data{0x30, 0x80, 0x80, 3,
               0x1f, 5, 0x10, 0x1e, 127,
               0x15, 0x12, 4, 2, 0x13, 1, 0x1d, 0x1e, 0,
               0x1b, 9, 1, 0x20, 9, 1, 0x0f, 0x16,
               0x14, 8, 2, 1, 9, 2, 0x7f, 0x80, 1};
    const auto tree = decode(data, Form::Definition, scope);
    CHECK(tree.origin.token == 0 && tree.origin.signature.offset == base);
    CHECK(tree.origin.signature.size == data.size() && tree.generic_arity == 128);
    CHECK(tree.signature.kind == Kind::FunctionPointer && tree.signature.file_offset == base);
    CHECK(tree.signature.calling_convention == 0x30 && tree.signature.required_parameter_count == 3);
    for (size_t length = 0; length < data.size(); ++length) {
        try {
            meta::decode_method_signature_tree(data.data(), length, base, scope, Form::Reference);
            CHECK(false);
        } catch (const meta::ParseError& error) {
            CHECK(error.status == 3 && error.offset >= base && error.offset <= base + length);
        }
    }
    // Neither the source bytes nor the caller's temporary scope own the result.
    Bytes{}.swap(data);
    const auto& slots = tree.signature.children;
    CHECK(slots.size() == 4 && slots[0].file_offset == base + 4);
    CHECK(slots[0].kind == Kind::RequiredModifier && slots[0].type_token == 0x01000001);
    CHECK(slots[0].children.at(0).kind == Kind::ByRef);
    const auto& result = slots[0].children[0].children.at(0);
    CHECK(result.kind == Kind::MethodVar && result.variable == 127 && result.file_offset == base + 7);
    CHECK(slots[1].kind == Kind::GenericInst && slots[1].children.size() == 3);
    CHECK(slots[1].children[0].type_token == 0x02000001);
    CHECK(slots[1].children[1].kind == Kind::Var && slots[1].children[1].variable == 1);
    CHECK(slots[1].children[2].kind == Kind::SzArray);
    CHECK(slots[1].children[2].children.at(0).kind == Kind::MethodVar);
    CHECK(slots[2].kind == Kind::FunctionPointer && slots[2].calling_convention == 9);
    CHECK(slots[2].children.size() == 2 && slots[2].required_parameter_count == 1);
    CHECK(slots[2].children[0].kind == Kind::OptionalModifier && slots[2].children[0].type_token == 0x01000002);
    CHECK(slots[2].children[0].children.at(0).kind == Kind::Void);
    CHECK(slots[2].children[1].kind == Kind::Pointer);
    CHECK(slots[2].children[1].children.at(0).kind == Kind::TypedByRef);
    CHECK(slots[3].kind == Kind::Array && slots[3].file_offset == base + 26 && slots[3].rank == 2);
    CHECK(slots[3].sizes == std::vector<uint32_t>{9});
    CHECK(slots[3].lower_bounds == std::vector<int32_t>({-1, -8192}));
}

void check_calling_conventions() {
    const auto fixed = decode({5, 1, 8, 8});
    CHECK(fixed.signature.required_parameter_count == 1);
    const Bytes optional{5, 3, 8, 8, 0x41, 0x0a, 0x0e};
    for (const auto form : {Form::Reference, Form::Standalone}) {
        const auto tree = decode(optional, form);
        CHECK(tree.signature.required_parameter_count == 1 && tree.signature.children.size() == 4);
        CHECK(tree.signature.children[2].kind == Kind::I8 && tree.signature.children[2].file_offset == base + 5);
        CHECK(decode({5, 1, 1, 0x41, 8}, form).signature.required_parameter_count == 0);
        bad({5, 1, 1, 8, 0x41}, 4, form);
        bad({5, 2, 1, 0x41, 8, 0x41, 8}, 5, form);
        bad({0, 1, 1, 0x41, 8}, 3, form);
    }
    bad(optional, 4);
    bad({0x15, 1, 0, 1}, 0);
    bad({0x06, 8}, 0, Form::Reference);
    bad({0x07, 1, 8}, 0, Form::Standalone);
    bad({0x10, 1, 0, 1}, 0, Form::Standalone);
    bad({0x60, 1, 8, 8}, 0);
    bad({0x40, 1, 8, 8}, 0, Form::Standalone);
    bad({0x80, 1, 8, 8}, 0, Form::Reference);
    bad({0x0a, 1, 8, 8}, 0, Form::Standalone);
    const auto call = decode({0x60, 2, 0x18, 0x13, 1, 0x1e, 2}, Form::Standalone, scope);
    CHECK(call.generic_arity == 0 && call.signature.calling_convention == 0x60);
    CHECK(call.signature.children.at(0).kind == Kind::NativeInt);
    CHECK(call.signature.children.at(2).variable == 2);
    // A nested function pointer has no generic header of its own.
    const auto nested = decode({0x10, 1, 0, 0x1b, 0, 1, 0x1e, 0, 0x1e, 0}, Form::Reference);
    CHECK(nested.signature.children.at(0).children.at(1).kind == Kind::MethodVar);
    rejected([&] { decode({0, 0, 0x1e, 0}, Form::Reference, scope); }, base + 3);
    rejected([&] { decode({5, 0, 1}, Form::Definition, scope); }, base);
}

void check_locals() {
    const auto slots = locals({7, 6, 0x18, 0x19, 0x45, 0x10, 0x18, 0x16, 0x13, 1, 0x1e, 2});
    CHECK(slots.size() == 6 && slots[0].kind == Kind::NativeInt && slots[1].kind == Kind::NativeUInt);
    CHECK(slots[2].kind == Kind::Pinned && slots[2].file_offset == base + 4);
    CHECK(slots[2].children.at(0).kind == Kind::ByRef);
    CHECK(slots[2].children[0].children.at(0).kind == Kind::NativeInt);
    CHECK(slots[3].kind == Kind::TypedByRef && slots[4].variable == 1 && slots[5].variable == 2);
    rejected([] { locals({0, 0, 1}); }, base);
    rejected([] { locals({7, 0}); }, base + 1);
    rejected([] { locals({7, 1, 0x45, 0x45, 8}); }, base + 3);
    rejected([] { locals({7, 1, 0x10, 0x45, 8}); }, base + 3);
    rejected([] { locals({7, 1, 1}); }, base + 2);
    rejected([] { locals({7, 1, 8, 8}); }, base + 3);
    bad({0, 1, 1, 0x45, 8}, 3);
    const uint8_t pinned[]{0x45, 8};
    rejected([&] { meta::decode_type_spec(pinned, sizeof pinned, base, scope); }, base);
}

void check_limits() {
    bad({}, 0);
    bad({0, 0, 1, 1}, 3);
    bad({0x10, 0, 0, 8}, 1);
    bad({0x10, 0x80, 1, 0, 8}, 1);
    bad({0x10, 0xc0, 1, 0, 1, 0, 8}, 1);
    bad({0x10, 1, 0, 0x1e, 1}, 4);
    bad({0, 0, 0x13, 0}, 3);
    bad({0, 1, 1, 1}, 3);
    bad({0, 0, 0x10, 0x10, 8}, 3);
    bad({0, 0, 0x20, 6, 1}, 3);
    bad({0, 0, 0x12, 16}, 3);
    bad({0, 0, 0x1b, 0x10, 1, 0, 1}, 3);
    bad({0, 1, 0x14, 8, 0x90, 0, 0, 0, 0x14, 8, 1, 0, 0}, 10, Form::Definition, 7);
    const uint8_t one = 0;
    rejected([&] { meta::decode_method_signature_tree(&one, 1, SIZE_MAX, plain, Form::Reference); },
             SIZE_MAX);
    Bytes deep{0, 0};
    deep.insert(deep.end(), 63, 0x1d);
    deep.push_back(8);
    CHECK(decode(deep).signature.children.at(0).kind == Kind::SzArray);
    deep.insert(deep.begin() + 2, 0x1d);
    bad(deep, 66, Form::Definition, 7);
    Bytes wide{0, 0x8f, 0xff};
    wide.insert(wide.end(), 4096, 8);
    CHECK(decode(wide).signature.children.size() == 4096);
    wide[1] = 0x90;
    wide[2] = 0;
    wide.push_back(8);
    bad(wide, 4099, Form::Definition, 7);
    // A failed read cannot poison the next declaration.
    CHECK(decode({0, 0, 1}).signature.children.at(0).kind == Kind::Void);
}

}  // namespace

int main() {
    check_slots();
    check_calling_conventions();
    check_locals();
    check_limits();
    std::puts("TASK-025 method slots, calling conventions, local trees, limits and offsets passed");
    return 0;
}
