#ifndef NOVACLR_VM_TYPED_BIND_EXTENSION_H
#define NOVACLR_VM_TYPED_BIND_EXTENSION_H

#include "bcl/net10/corelib.h"
#include "metadata/assembly_refs.h"
#include "vm/typed/plan.h"

#include <initializer_list>
#include <string_view>

namespace novaclr::vm::typed {

inline bool runtime_type(const Module& module, uint32_t rid, std::string_view name,
                         std::string_view ns = "System") {
    return bcl::net10::is_runtime_ref(module.tables, rid, module.image.bytes, ns, name);
}

// Non-System.Runtime facades must agree on the complete assembly identity.
// This matches a top-level TypeRef only. A nested type needs a separate
// enclosing TypeRef check rather than a flattened namespace.
inline bool assembly_type_ref(const Module& module, uint32_t rid, std::string_view name,
                              std::string_view ns, std::string_view assembly_identity) {
    const auto& t = module.tables;
    if (!rid || rid > t.count(1) || t.string(t.get(1, rid, 1)) != name ||
        t.string(t.get(1, rid, 2)) != ns) return false;
    const auto scope = t.get(1, rid, 0);
    return (scope & 3u) == 2 && (scope >> 2) && (scope >> 2) <= t.count(35) &&
           metadata::read_assembly_ref(module.pe, t, scope >> 2) == assembly_identity;
}

inline bool generic_caller(const Module& module, uint32_t caller) {
    const uint32_t rid = caller & 0x00ffffff;
    return caller >> 24 == 6 && rid && rid <= module.image.methods.size() &&
           (module.image.methods[rid - 1].calling_convention & 0x10) != 0;
}

// The raw MemberRef signature retains signedness, modifiers and the distinction
// between !0 and !!0. Those cannot be recovered from normalized stack types.
class Shape {
public:
    Shape(const Module& module, metadata::FileRange blob)
        : module_(module), bytes_(module.image.bytes.data() + blob.offset), left_(blob.size) {}

    size_t remaining() const { return left_; }
    const Module& module() const { return module_; }

    // Only consume a successful probe of this same signature.
    void commit(const Shape& next) {
        if (&module_ == &next.module_ && next.left_ <= left_ &&
            next.bytes_ == bytes_ + (left_ - next.left_)) {
            bytes_ = next.bytes_;
            left_ = next.left_;
        }
    }

    bool take(std::initializer_list<uint8_t> tags) {
        // Failed probes may be followed by another overload at this position.
        if (tags.size() > left_) return false;
        auto cursor = bytes_;
        for (const auto tag : tags) {
            if (*cursor++ != tag) return false;
        }
        bytes_ = cursor;
        left_ -= tags.size();
        return true;
    }

    // Full matches may be tried against multiple overloads at the same cursor.
    bool end(std::initializer_list<uint8_t> tags = {}) const {
        auto copy = *this;
        return copy.take(tags) && copy.left_ == 0;
    }

    // Consume one concrete local G<A> without requiring a separate
    // TypeSpec row for it. A failed probe leaves this cursor unchanged.
    Type closed_local_reference();

    bool type_ref(uint32_t& token) { return named_type(1, token); }
    bool type_def(uint32_t& token) { return named_type(2, token); }

    bool runtime(std::string_view name, std::string_view ns = "System", uint32_t* token = nullptr) {
        uint32_t ref = 0;
        auto cursor = *this;
        if (!cursor.type_ref(ref) || !runtime_type(module_, ref & 0xffffff, name, ns)) return false;
        bytes_ = cursor.bytes_;
        left_ = cursor.left_;
        if (token) *token = ref;
        return true;
    }

private:
    // Match a canonical TypeDefOrRefEncoded, including its exact table tag.
    bool named_type(uint32_t table, uint32_t& token) {
        if (!left_ || *bytes_ >= 0xe0) {
            return false;
        }
        const size_t width = *bytes_ < 0x80 ? 1 : (*bytes_ < 0xc0 ? 2 : 4);
        if (width > left_) {
            return false;
        }
        uint32_t coded = *bytes_ & (width == 1 ? 0x7fu : (width == 2 ? 0x3fu : 0x1fu));
        for (size_t i = 1; i < width; ++i) {
            coded = (coded << 8) | bytes_[i];
        }
        if ((width == 2 && coded < 0x80) || (width == 4 && coded < 0x4000) ||
            (coded & 3u) != (table == 1 ? 1u : 0u) || !(coded >> 2) ||
            (coded >> 2) > module_.tables.count(table)) {
            return false;
        }
        bytes_ += width;
        left_ -= width;
        token = (table << 24) | (coded >> 2);
        return true;
    }

    const Module& module_;
    const uint8_t* bytes_;
    size_t left_;
};

// One checked MemberRef row, with its original MemberRefParent coded index.
// Ordinary numeric projections require Int32. Dispatch other substitutions
// only to binders checking their exact kind, including any comparer argument.
// Each extension copies shape before consuming it, returning false on a miss.
struct BindingRequest {
    const Module& module;
    uint32_t token;
    uint32_t caller;
    uint32_t parent;
    std::string_view name;
    Shape shape;
    bool instantiated;
    bool int_context;
    uint32_t method_arity = 0;
    uint8_t method_argument_tag = 0; // ECMA element tag, zero if not instantiated
    // TypeDef for a local value type, or the original MethodSpec when a
    // closed generic argument needs inspection by its specialized binder.
    uint32_t method_argument_token = 0;
    bool int_comparer = false; // final argument is the closed IComparer<Int32> interface
    bool forwarding_exception = false; // verified call to the protected base deserialization constructor

    bool runtime_owner(std::string_view type_name, std::string_view ns = "System") const {
        return (parent & 7u) == 1 && runtime_type(module, parent >> 3, type_name, ns);
    }
};

}  // namespace novaclr::vm::typed

#endif
