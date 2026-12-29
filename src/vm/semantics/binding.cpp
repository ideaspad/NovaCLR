#include "vm/semantics/binding.h"

#include "bcl/net10/corelib.h"
#include "metadata/pe.h"

#include <initializer_list>
#include <string_view>
#include <utility>

namespace novaclr::vm::semantics {
namespace {

constexpr uint32_t type_ref = 1;
constexpr uint32_t type_def = 2;
constexpr uint32_t method_def = 6;
constexpr uint32_t member_ref = 10;
constexpr uint32_t type_spec = 27;
constexpr uint32_t generic_param = 42;
constexpr uint32_t rid_mask = 0x00ffffff;

// Match only the closed C04 shapes. TypeDefOrRefEncoded and counts are
// compressed integers, never fixed row IDs copied from a reference build.
class Shape {
public:
    Shape(const metadata::Image& image, const metadata::Tables& tables, metadata::FileRange range)
        : image_(image), tables_(tables), reader_(image.bytes, range),
          offset_(range.offset), end_(range.offset + range.size) {}

    bool done() const { return offset_ == end_; }

    bool match(std::initializer_list<uint8_t> tags) {
        for (uint8_t tag : tags) {
            if (reader_.read8(offset_) != tag) {
                return false;
            }
            ++offset_;
        }
        return true;
    }

    uint32_t number() {
        const size_t start = offset_;
        const uint32_t first = reader_.read8(offset_++);
        if (first < 0x80) {
            return first;
        }
        if (first >= 0xe0) {
            throw metadata::ParseError{3, start, "invalid binding signature prefix"};
        }
        const bool wide = first >= 0xc0;
        uint32_t result = first & (wide ? 0x1f : 0x3f);
        for (int i = 0; i < (wide ? 3 : 1); ++i) {
            result = (result << 8) | reader_.read8(offset_++);
        }
        if (result < (wide ? 0x4000u : 0x80u)) {
            throw metadata::ParseError{3, start, "noncanonical binding signature integer"};
        }
        return result;
    }

    bool runtime_type(std::string_view type_ns, std::string_view name) {
        const uint32_t coded = number();
        return (coded & 3) == 1 &&
               bcl::net10::is_runtime_ref(tables_, coded >> 2, image_.bytes, type_ns, name);
    }

    bool span() {
        // GENERICINST VALUETYPE [System.Runtime]System.ReadOnlySpan`1, arity 1.
        return match({0x15, 0x11}) && runtime_type("System", "ReadOnlySpan`1") && number() == 1;
    }

private:
    const metadata::Image& image_;
    const metadata::Tables& tables_;
    metadata::ByteReader reader_;
    size_t offset_;
    size_t end_;
};

// Equal MethodList starts are empty types. Use the last start <= method RID.
uint32_t declaring_type(const metadata::Tables& tables, uint32_t method_rid) {
    uint32_t lo = 1;
    uint32_t hi = tables.count(type_def) + 1;
    while (lo + 1 < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        if (tables.get(type_def, mid, 5) <= method_rid) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

}  // namespace

Bindings::Bindings(const metadata::Image& image)
    : image_(image), tables_(metadata::PeView(image.bytes)), excluded_types_(tables_.count(type_def) + 1) {
    // The C04 plan neither instantiates generic owners nor runs initializers.
    for (uint32_t row = 1; row <= tables_.count(generic_param); ++row) {
        const uint32_t owner = tables_.get(generic_param, row, 2);
        if ((owner & 1) == 0) {
            excluded_types_[owner >> 1] = true;
        }
    }
    for (const metadata::Method& method : image.methods) {
        if (method.name == ".cctor") {
            excluded_types_[declaring_type(tables_, method.token & rid_mask)] = true;
        }
    }
}

bool Bindings::bind_method(const metadata::Method& method, std::vector<Parameter>& parameters) const {
    const uint32_t rid = method.token & rid_mask;
    if ((method.token >> 24) != method_def || !rid || rid > image_.methods.size() ||
        &method != &image_.methods[rid - 1] || !(method.flags & 0x10) || method.calling_convention ||
        method.name == ".ctor" || method.name == ".cctor" || !method.il_size ||
        (method.impl_flags & 0x20) || excluded_types_[1] || excluded_types_[declaring_type(tables_, rid)]) {
        return false;
    }
    Shape signature(image_, tables_, {method.signature_offset, method.signature_size});
    if (!signature.match({0}) || signature.number() != method.parameter_count || !signature.match({0x08})) {
        return false;
    }
    std::vector<Parameter> result;
    for (uint32_t i = 0; i < method.parameter_count; ++i) {
        if (signature.match({0x08})) {
            result.push_back(Parameter::I32);
        } else if (signature.match({0x1d})) {
            if (!signature.match({0x08})) {
                return false;
            }
            result.push_back(Parameter::I32Array);
        } else if (signature.span() && signature.match({0x08})) {
            result.push_back(Parameter::ReadOnlyI32Span);
        } else {
            return false;
        }
    }
    if (!signature.done()) {
        return false;
    }
    parameters = std::move(result);
    return true;
}

bool Bindings::bind_intrinsic(uint32_t member_ref_token, Intrinsic& out) const {
    const uint32_t rid = member_ref_token & rid_mask;
    if ((member_ref_token >> 24) != member_ref || !rid || rid > tables_.count(member_ref)) {
        return false;
    }
    const uint32_t parent = tables_.get(member_ref, rid, 0);
    if ((parent & 7) != 4) {  // MemberRefParent must be a TypeSpec.
        return false;
    }
    Shape owner(image_, tables_, tables_.blob(tables_.get(type_spec, parent >> 3, 0)));
    if (!owner.span() || !owner.match({0x08}) || !owner.done()) {
        return false;
    }

    const std::string_view name = tables_.string(tables_.get(member_ref, rid, 1));
    Shape signature(image_, tables_, tables_.blob(tables_.get(member_ref, rid, 2)));
    // MemberRef still uses the owner's !0 variable even with a closed TypeSpec.
    if (name == "op_Implicit" && signature.match({0, 1}) && signature.span() &&
        signature.match({0x13, 0, 0x1d, 0x13, 0}) && signature.done()) {
        out = Intrinsic::ArrayToSpan;
        return true;
    }
    // instance !0& modreq(InAttribute) get_Item(int32)
    if (name == "get_Item" && signature.match({0x20, 1, 0x1f}) &&
        signature.runtime_type("System.Runtime.InteropServices", "InAttribute") &&
        signature.match({0x10, 0x13, 0, 0x08}) && signature.done()) {
        out = Intrinsic::SpanItem;
        return true;
    }
    return false;
}

bool Bindings::is_i32(uint32_t type_token) const {
    return (type_token >> 24) == type_ref &&
           bcl::net10::is_runtime_ref(tables_, type_token & rid_mask, image_.bytes, "System", "Int32");
}

}  // namespace novaclr::vm::semantics
