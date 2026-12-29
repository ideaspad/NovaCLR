#include "metadata/signature.h"

#include "metadata/image.h"

#include <cstdio>
#include <vector>

namespace {

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s failed at line %d: %s\n", __func__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

using novaclr::metadata::MethodSignature;
using novaclr::metadata::LocalSignature;
using novaclr::metadata::SignatureContext;
using novaclr::metadata::ParseError;
using novaclr::metadata::decode_local_signature;
using novaclr::metadata::decode_method_signature;
using Blob = std::vector<uint8_t>;

constexpr size_t file_offset = 0x451;
constexpr SignatureContext scope{2, 3, 0, 0};

MethodSignature method(const Blob& bytes, SignatureContext context = scope, bool is_static = true) {
    return decode_method_signature(bytes.data(), bytes.size(), file_offset, context, is_static);
}

LocalSignature locals(const Blob& bytes, SignatureContext context = scope) {
    return decode_local_signature(bytes.data(), bytes.size(), file_offset, context);
}

bool rejected(const Blob& bytes, size_t position, bool local = false, int32_t status = 3) {
    try {
        if (local) {
            locals(bytes);
        } else {
            method(bytes);
        }
    } catch (const ParseError& error) {
        CHECK(error.status == status);
        CHECK(error.offset == file_offset + position);
        CHECK(error.reason && *error.reason);
        return true;
    }
    return false;
}

// Probe.Clamp from the independent read in TASK-003. Other payloads below
// are hand-encoded from ECMA-335 II.23.2 (MethodDefSig and LocalVarSig).
bool test_scalar_and_unsupported_declarations() {
    const Blob clamp{0, 2, 8, 8, 8};
    const MethodSignature signature = method(clamp);
    CHECK(signature.supported && signature.parameter_count == 2);
    CHECK(signature.text == "i32(i32,i32)" && signature.calling_convention == 0);
    CHECK(method({0, 0, 8}).text == "i32()");
    for (size_t i = 0; i < clamp.size(); ++i) {
        CHECK(rejected(Blob(clamp.data(), clamp.data() + i), i));
    }
    CHECK(rejected({0, 0, 8, 8}, 3));
    CHECK(rejected({0x20, 0, 8}, 0));
    CHECK(rejected({0x80, 0, 8}, 0));
    CHECK(rejected({0x01, 0, 8}, 0));
    CHECK(rejected({0x05, 1, 8, 0x41, 8}, 3));
    CHECK(rejected({0, 1, 8, 1}, 3));
    CHECK(rejected({0, 1, 8, 0x10, 1}, 4));
    CHECK(rejected({0, 1, 8, 0x45, 8}, 3));
    CHECK(!method({0x20, 0, 8}, scope, false).supported);
    CHECK(!method({5, 0, 8}).supported);
    CHECK(!method({0, 1, 8, 9}).supported);
    CHECK(!method({0, 0, 9}).supported);
    CHECK(method({0, 2, 1, 0x10, 8, 0x0f, 1}).text == "void(i32&,void*)");
    const auto pointer = method({0, 1, 1, 0x0f, 0x16});
    CHECK(pointer.text == "void(typedref*)" && !pointer.supported);
    CHECK(rejected({0, 1, 1, 0x0f}, 4));
    CHECK(rejected({0, 1, 1, 0x1d, 0x16}, 4));
    const MethodSignature array = method({0, 1, 8, 0x1d, 8});
    CHECK(!array.supported && array.text == "i32(i32[])");
    CHECK(method({0, 0, 0x1f, 5, 8}).text.empty());
    CHECK(rejected({0, 0, 0x1f, 6, 8}, 3));
    return true;
}

bool test_nested_and_generic_signatures() {
    CHECK(!method({0, 1, 8, 0x15, 0x11, 5, 1, 8}).supported);
    CHECK(rejected({0, 0, 0x15, 0x12, 4, 0}, 5));
    CHECK(rejected({0, 0, 0x15, 0x12, 4, 1, 0x12, 12}, 7));
    CHECK(rejected({0, 0, 0x12, 0}, 3));
    CHECK(rejected({0, 0, 0x11, 17}, 3));
    CHECK(rejected({0, 0, 0x12, 6}, 3));
    CHECK(rejected({0, 0, 0x13, 0}, 3));
    CHECK(rejected({0, 0, 0x1e, 0}, 3));
    CHECK(rejected({0x10, 1, 0, 8}, 1));
    CHECK(!method({0x10, 1, 0, 8}, {2, 3, 0, 1}).supported);
    CHECK(!method({0x10, 1, 1, 0x13, 0, 0x1e, 0}, {2, 3, 1, 1}).supported);
    CHECK(!method({0, 0, 8}, {2, 3, 1, 0}).supported);
    CHECK(!method({0, 0, 0x1b, 9, 1, 8, 8}).supported);
    CHECK(!method({0, 0, 0x1b, 0, 1, 0x01, 0x10, 0x20, 5, 8}).supported);
    CHECK(rejected({0, 0, 0x1b, 0x06, 0, 8}, 3));
    CHECK(rejected({0, 0, 0x1b, 0, 1, 8, 0x1d}, 7));
    Blob deep{0, 0};
    deep.insert(deep.end(), 65, 0x1d);
    deep.push_back(8);
    CHECK(rejected(deep, 66, false, 7));
    Blob nested{0, 0};
    for (unsigned i = 0; i < 63; ++i) {
        nested.insert(nested.end(), {0x1b, 0, 0});
    }
    nested.push_back(8);
    CHECK(!method(nested).supported);
    return true;
}

bool test_vararg_function_pointers() {
    // .NET 10 SignatureDecoder reads this as two parameters. The first is
    // fn(5;1;p1;p8,opt(t0:16777217;p10)), the second is an ordinary I4.
    const Blob nested{0, 2, 8, 0x1b, 5, 2, 1, 8, 0x41, 0x20, 5, 0x0a, 8};
    const auto signature = method(nested);
    CHECK(signature.calling_convention == 0 && signature.parameter_count == 2);
    CHECK(!signature.supported && signature.text.empty());
    for (size_t n = 0; n < nested.size(); ++n) {
        CHECK(rejected(Blob(nested.data(), nested.data() + n), n));
    }
    CHECK(!method({0, 0, 0x1b, 5, 1, 1, 0x41, 8}).supported);
    CHECK(!method({0, 0, 0x1b, 5, 2, 1, 0x1b, 5, 1, 1, 0x41, 8, 0x41, 8}).supported);
    const auto slots = locals({7, 2, 0x1b, 5, 2, 1, 8, 0x41, 0x0a, 8});
    CHECK(slots.count == 2 && !slots.all_i32);

    // A sentinel belongs only to its own vararg parameter list.
    CHECK(rejected({0, 0, 0x1b, 0, 1, 1, 0x41, 8}, 6));
    CHECK(rejected({0, 0, 0x1b, 5, 2, 1, 0x41, 8, 0x41, 8}, 8));
    CHECK(rejected({0, 0, 0x1b, 5, 1, 1, 8, 0x41}, 7));
    CHECK(rejected({0, 0, 0x1b, 5, 1, 1, 0x20, 5, 0x41, 8}, 8));
    CHECK(rejected({5, 1, 0x1b, 5, 1, 1, 0x41, 8, 0x41, 8}, 8));
    CHECK(rejected({7, 1, 0x1b, 5, 1, 1, 0x41, 0x20, 6, 8}, 8, true));
    return true;
}

bool test_compressed_integers_and_arrays() {
    CHECK(rejected({0, 0xe0}, 1));
    CHECK(rejected({0, 0x80}, 2));
    CHECK(rejected({0, 0x80, 1, 8, 8}, 1));
    CHECK(rejected({0, 0xc0, 0, 0, 0, 8}, 1));
    CHECK(rejected({0, 0xdf, 0xff, 0xff, 0xff, 8}, 6));
    Blob many{0, 0x80, 0x80, 8};
    many.insert(many.end(), 128, 8);
    CHECK(method(many).parameter_count == 128 && method(many).supported);
    Blob large{0, 0xc0, 0, 0x40, 0, 8};
    large.insert(large.end(), 16384, 8);
    CHECK(!method(large).supported && method(large).text.empty());
    large.back() = 0;
    CHECK(rejected(large, large.size() - 1));
    // ARRAY bounds are signed: -8192 requires two bytes even with payload 1.
    CHECK(!method({0, 0, 0x14, 8, 1, 0, 1, 0x80, 1}).supported);
    CHECK(!method({0, 0, 0x14, 8, 2, 0, 2, 0xbf, 0x7f, 0xc0, 0, 0x40, 0}).supported);
    CHECK(rejected({0, 0, 0x14, 8, 0, 0, 0}, 4));
    CHECK(rejected({0, 0, 0x14, 8, 1, 2}, 5));
    CHECK(rejected({0, 0, 0x14, 8, 1, 0, 2}, 6));
    CHECK(rejected({0, 0, 0x14, 8, 1, 0, 1, 0x80, 2}, 7));
    return true;
}

bool test_locals_require_valid_types() {
    const LocalSignature two = locals({7, 2, 8, 8});
    CHECK(two.count == 2 && two.all_i32);
    CHECK(locals({7, 2, 9, 8}).all_i32);
    CHECK(!locals({7, 2, 9, 0x0a}).all_i32);
    CHECK(!locals({7, 1, 0x45, 9}).all_i32);
    CHECK(!locals({7, 1, 0x45, 0x10, 8}).all_i32);
    CHECK(!locals({7, 1, 0x20, 5, 8}).all_i32);
    CHECK(!locals({7, 1, 0x1e, 0}, {2, 3, 0, 1}).all_i32);
    CHECK(rejected({6, 1, 8}, 0, true));
    CHECK(rejected({7, 0}, 1, true));
    CHECK(rejected({7, 0xc0, 0, 0xff, 0xff}, 1, true));
    CHECK(rejected({7, 1, 1}, 2, true));
    CHECK(rejected({7, 1, 8, 8}, 3, true));
    CHECK(rejected({7, 2, 8, 0x45}, 4, true));
    CHECK(rejected({7, 1, 0x10, 0x10, 8}, 3, true));
    return true;
}

}  // namespace

int main() {
    try {
        if (!test_scalar_and_unsupported_declarations() || !test_nested_and_generic_signatures() ||
            !test_vararg_function_pointers() || !test_compressed_integers_and_arrays() ||
            !test_locals_require_valid_types()) {
            return 1;
        }
    } catch (const ParseError& error) {
        std::fprintf(stderr, "Unexpected error %d at %zu: %s\n", error.status, error.offset, error.reason);
        return 1;
    }
    std::puts("TASK-003 signature tests OK");
    return 0;
}
