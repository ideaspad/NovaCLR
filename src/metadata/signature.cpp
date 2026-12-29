#include "metadata/signature.h"

#include "metadata/image.h"

#include <string_view>
#include <utility>

namespace novaclr::metadata {
namespace {

constexpr size_t max_text_bytes = 4096;
constexpr unsigned max_depth = 64;
constexpr uint8_t has_this = 0x20;
constexpr uint8_t explicit_this = 0x40;
constexpr uint8_t generic = 0x10;
constexpr uint8_t vararg = 0x05;

enum class Slot { Result, Parameter, Local };

// ECMA-335 II.23.2. Keep structural validation independent of the optional
// ABI spelling: even an unrepresentable signature must be consumed exactly.
class SignatureReader {
public:
    SignatureReader(const uint8_t* data, size_t size_bytes, size_t file_offset, SignatureContext context)
        : data_(data), size_(size_bytes), base_(file_offset), context_(context) {
        if (!data || size_ > SIZE_MAX - base_) {
            fail(0, "Invalid signature range");
        }
    }

    MethodSignature method(bool is_static) {
        const uint8_t flags = read();
        const uint8_t convention = flags & 0x0f;
        if ((flags & (0x80 | explicit_this)) || (convention != 0 && convention != vararg) ||
            ((flags & has_this) != 0) == is_static) {
            fail(0, "Invalid MethodDef calling convention");
        }
        if (flags & generic) {
            if (compressed() != context_.method_arity || !context_.method_arity) {
                fail(1, "MethodDef generic arity mismatch");
            }
        } else if (context_.method_arity) {
            fail(0, "Missing generic calling convention");
        }
        if (convention == vararg && (context_.type_arity || context_.method_arity)) {
            fail(0, "Generic vararg declaration");
        }
        const uint32_t count = parameters(0);
        finish();
        const bool supported = flags == 0 && !context_.type_arity && all_i32_ && representable_;
        return {std::move(text_), supported, flags, count};
    }

    LocalSignature locals() {
        if (read() != 0x07) {
            fail(0, "Expected local variable signature");
        }
        const uint32_t count = compressed();
        if (count == 0 || count > 0xfffe) {
            fail(1, "Invalid local variable count");
        }
        representable_ = false;
        for (uint32_t i = 0; i < count; ++i) {
            slot(Slot::Local, 0);
        }
        finish();
        return {count, all_i32_};
    }

private:
    [[noreturn]] void fail(size_t position, const char* reason) const {
        throw ParseError{3, base_ + position, reason};
    }

    void finish() const {
        if (pos_ != size_) {
            fail(pos_, "Trailing signature bytes");
        }
    }

    uint8_t read() {
        if (pos_ == size_) {
            fail(pos_, "Truncated signature");
        }
        return data_[pos_++];
    }

    bool take(uint8_t tag) {
        if (pos_ == size_ || data_[pos_] != tag) {
            return false;
        }
        ++pos_;
        return true;
    }

    // Array lower bounds rotate the sign bit to bit zero. The minimum
    // encoding width then depends on the signed value, not the payload.
    uint32_t compressed(bool signed_bound = false) {
        const size_t start = pos_;
        const uint32_t first = read();
        if (first < 0x80) {
            return first;
        }
        if (first >= 0xe0) {
            fail(start, "Invalid compressed integer prefix");
        }
        const bool wide = first >= 0xc0;
        uint32_t payload = first & (wide ? 0x1f : 0x3f);
        for (int i = 0; i < (wide ? 3 : 1); ++i) {
            payload = (payload << 8) | read();
        }
        if (signed_bound) {
            int32_t value = static_cast<int32_t>(payload >> 1);
            if (payload & 1) {
                value -= wide ? (1 << 28) : (1 << 13);
            }
            const int32_t limit = wide ? 8192 : 64;
            if (value >= -limit && value < limit) {
                fail(start, "Noncanonical array lower bound");
            }
        } else if (payload < (wide ? 0x4000u : 0x80u)) {
            fail(start, "Noncanonical compressed integer");
        }
        return payload;
    }

    void omit_text() {
        representable_ = false;
        text_.clear();
        all_i32_ = false;
    }

    void append(std::string_view part) {
        if (representable_) {
            if (part.size() > max_text_bytes - text_.size()) {
                representable_ = false;
                text_.clear();
                return;
            }
            text_ += part;
        }
    }

    // In .NET signatures CLASS, VALUETYPE and custom modifiers use only
    // TypeDef/TypeRef. Permitting TypeSpec here could admit recursive graphs.
    void type_token() {
        const size_t start = pos_;
        const uint32_t encoded = compressed();
        const uint32_t tag = encoded & 3;
        const uint32_t row = encoded >> 2;
        if (tag > 1 || row == 0 || row > (tag == 0 ? context_.type_defs : context_.type_refs)) {
            fail(start, "Invalid TypeDefOrRef in signature");
        }
    }

    void modifiers() {
        while (take(0x1f) || take(0x20)) {
            omit_text();
            type_token();
        }
    }

    uint32_t parameters(unsigned depth, bool allow_sentinel = false) {
        const uint32_t count = compressed();
        slot(Slot::Result, depth);
        append("(");
        for (uint32_t i = 0; i < count; ++i) {
            if (i) {
                append(",");
            }
            // As in the signature tree, only a nested vararg call site can
            // have an optional tail here. A MethodDef has fixed slots only.
            if (allow_sentinel && take(0x41)) {
                allow_sentinel = false;
            }
            slot(Slot::Parameter, depth);
        }
        append(")");
        return count;
    }

    void slot(Slot kind, unsigned depth) {
        modifiers();
        if (kind == Slot::Result && take(0x01)) {
            all_i32_ = false;
            append("void");
            return;
        }
        if (take(0x16)) {
            all_i32_ = false;
            append("typedref");
            return;
        }
        if (kind == Slot::Local) {
            if (take(0x45)) {
                all_i32_ = false;
            }
            // U4 has the same storage and I4 stack representation as I4.
            // Keep the ABI's return and parameter types strictly signed.
            if (take(0x09)) {
                return;
            }
        }
        const bool by_ref = take(0x10);
        type(depth);
        if (by_ref) {
            all_i32_ = false;
            append("&");
        }
    }

    void array_shape() {
        size_t start = pos_;
        const uint32_t rank = compressed();
        if (!rank) {
            fail(start, "Zero array rank");
        }
        for (int part = 0; part < 2; ++part) {
            start = pos_;
            const uint32_t count = compressed();
            if (count > rank) {
                fail(start, "Array shape exceeds rank");
            }
            for (uint32_t i = 0; i < count; ++i) {
                compressed(part == 1);
            }
        }
    }

    void generic_instance(unsigned depth) {
        if (!take(0x11) && !take(0x12)) {
            fail(pos_, "Expected generic class or value type");
        }
        type_token();
        const size_t start = pos_;
        const uint32_t count = compressed();
        if (!count) {
            fail(start, "Empty generic instantiation");
        }
        for (uint32_t i = 0; i < count; ++i) {
            type(depth);
        }
    }

    void function_pointer(unsigned depth) {
        const uint8_t flags = read();
        const uint8_t convention = flags & 0x0f;
        // C# unmanaged function pointers may use the extensible convention (9).
        if ((flags & (0x80 | generic)) || (convention > vararg && convention != 9) ||
            ((flags & explicit_this) && !(flags & has_this))) {
            fail(pos_ - 1, "Invalid function pointer convention");
        }
        parameters(depth, convention == vararg);
    }

    void type(unsigned depth) {
        if (depth >= max_depth) {
            throw ParseError{7, base_ + pos_, "Signature nesting limit exceeded"};
        }
        modifiers();
        const uint8_t tag = read();
        all_i32_ = all_i32_ && tag == 0x08;
        constexpr std::string_view primitives[] = {
            "bool", "char", "i8", "u8", "i16", "u16", "i32", "u32", "i64", "u64", "f32", "f64", "string"
        };
        if (tag >= 0x02 && tag <= 0x0e) {
            append(primitives[tag - 2]);
            return;
        }
        switch (tag) {
        case 0x0f: // PTR
            modifiers();
            if (take(0x01)) {
                append("void");
            } else if (take(0x16)) {
                // Pointer signatures in the runtime library can name TypedReference.
                // PTR already excluded this signature from scalar execution.
                append("typedref");
            } else {
                type(depth + 1);
            }
            append("*");
            return;
        case 0x18: append("nint"); return;
        case 0x19: append("nuint"); return;
        case 0x1c: append("object"); return;
        case 0x1d: // SZARRAY
            type(depth + 1);
            append("[]");
            return;
        case 0x11: // VALUETYPE
        case 0x12: // CLASS
            omit_text();
            type_token();
            return;
        case 0x13: // VAR
        case 0x1e: { // MVAR
            omit_text();
            const size_t start = pos_;
            if (compressed() >= (tag == 0x13 ? context_.type_arity : context_.method_arity)) {
                fail(start, "Generic parameter index out of range");
            }
            return;
        }
        case 0x14: // ARRAY
            omit_text();
            type(depth + 1);
            array_shape();
            return;
        case 0x15: // GENERICINST
            omit_text();
            generic_instance(depth + 1);
            return;
        case 0x1b: // FNPTR
            omit_text();
            function_pointer(depth + 1);
            return;
        default:
            fail(pos_ - 1, "Invalid signature element type");
        }
    }

    const uint8_t* data_;
    size_t size_;
    size_t base_;
    SignatureContext context_;
    size_t pos_ = 0;
    bool all_i32_ = true;
    bool representable_ = true;
    std::string text_;
};

}  // namespace

MethodSignature decode_method_signature(const uint8_t* data, size_t size_bytes, size_t file_offset,
                                        SignatureContext context, bool is_static) {
    return SignatureReader(data, size_bytes, file_offset, context).method(is_static);
}

LocalSignature decode_local_signature(const uint8_t* data, size_t size_bytes, size_t file_offset,
                                      SignatureContext context) {
    return SignatureReader(data, size_bytes, file_offset, context).locals();
}

}  // namespace novaclr::metadata
