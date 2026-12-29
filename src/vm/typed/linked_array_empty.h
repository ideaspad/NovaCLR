#ifndef NOVACLR_VM_TYPED_LINKED_ARRAY_EMPTY_H
#define NOVACLR_VM_TYPED_LINKED_ARRAY_EMPTY_H

#include "metadata/type_spec.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/bind_extension.h"

#include <algorithm>
#include <vector>

namespace novaclr::vm::typed {

// The static load closes EmptyArray<!!0> in the caller of the initializer.
// Its store instead names EmptyArray<!0>. Both must resolve to the same
// initonly FieldDef. Retain each decoded body to execute and charge its IL.
class LinkedArrayEmpty final {
public:
    // Compare the exact CLI argument before reducing any integer type to
    // its evaluation-stack representation.
    struct Form {
        metadata::ElementType argument;
        Kind vector;
        Kind element;
        constexpr uint8_t tag() const { return static_cast<uint8_t>(argument); }
    };
    static constexpr Form forms[] = {
        {metadata::ElementType::Object, Kind::ObjectArray, Kind::Object},
        {metadata::ElementType::String, Kind::StringArray, Kind::String},
        {metadata::ElementType::Boolean, Kind::BooleanArray, Kind::Boolean},
        {metadata::ElementType::Char, Kind::CharArray, Kind::Character},
        {metadata::ElementType::I1, Kind::I8Array, Kind::I8},
        {metadata::ElementType::U1, Kind::ByteArray, Kind::U8},
        {metadata::ElementType::I2, Kind::I16Array, Kind::I16},
        {metadata::ElementType::U2, Kind::U16Array, Kind::U16},
        {metadata::ElementType::I4, Kind::Array, Kind::I32},
        {metadata::ElementType::U4, Kind::U32Array, Kind::U32},
        {metadata::ElementType::I8, Kind::LongArray, Kind::I64},
        {metadata::ElementType::U8, Kind::ULongArray, Kind::U64},
        {metadata::ElementType::R4, Kind::SingleArray, Kind::F32},
        {metadata::ElementType::R8, Kind::DoubleArray, Kind::F64},
    };
    static const Form* form(Kind kind) {
        for (const auto& item : forms) if (item.vector == kind) return &item;
        return nullptr;
    }
    static bool supported(Type type) { return !type.token && form(type.kind); }
    static const Function* scope(const Function& caller) {
        return caller.declaring_arguments.empty() && caller.method_arguments.empty() ? nullptr : &caller;
    }

    LinkedArrayEmpty(const Module& core, uint32_t token, uint32_t array, Kind result, uint32_t identity = 0,
                     const Image* element_image = nullptr, uint32_t definition = 0,
                     std::vector<uint32_t> views = {}, Type projection = {})
        : image_(core.image), result_{result, identity}, element_image_(element_image), definition_(definition),
          views_(std::move(views)), projection_(projection) {
        const auto named = named_vector_element(identity);
        require(named ? element_image && (definition >> 24) == 2 && (definition & 0xffffffu) > 1 &&
                        ((named >> 24) != 2 || named == definition) : !element_image && !definition);
        // Framework wrappers project a named empty array into an execution-local pool.
        // Its backing field still uses the resolved element definition.
        require(projection_ == Type{} || (named && result == Kind::ObjectArray &&
                (projection_.kind == Kind::DynamicHandle || projection_ == Type{Kind::UnicodeRangeArray})));
        const auto& t = core.tables;
        const auto& method = at(core, token);
        require((supported(result_) || typed_reference_vector(result_)) &&
                method.type == "System.Array" && method.name == "Empty" &&
                (method.flags & 0x457u) == 0x16u && method.calling_convention == 0x10 &&
                Shape(core, {method.signature_offset, method.signature_size}).end({0x10, 1, 0, 0x1d, 0x1e, 0}));
        read_body(core, method, {0x7e, 0x2a}, entry_);
        const auto owner = field_owner(core, entry_.code[0].operand, 0x1e);
        const auto row = owner & 0xffffffu;
        require((t.get(2, row, 0) & 0x1001a7u) == 0x100183u &&
                t.string(t.get(2, row, 1)) == "EmptyArray`1" && t.string(t.get(2, row, 2)).empty());
        bool nested = false;
        for (uint32_t i = 1; i <= t.count(41); ++i) {
            if (t.get(41, i, 0) != row) continue;
            require(!nested && (0x02000000u | t.get(41, i, 1)) == array);
            nested = true;
        }
        require(nested);
        uint32_t parameter = 0;
        for (uint32_t i = 1; i <= t.count(42); ++i) {
            if (t.get(42, i, 2) != (row << 1)) continue;
            require(!parameter && !t.get(42, i, 0) && !t.get(42, i, 1));
            parameter = i;
        }
        require(parameter != 0);
        for (uint32_t i = 1; i <= t.count(44); ++i) require(t.get(44, i, 0) != parameter);

        const auto field = t.get(2, row, 4);
        const auto ctor = t.get(2, row, 5);
        const auto after = [&](uint32_t column, uint32_t table) {
            return row < t.count(2) ? t.get(2, row + 1, column) : t.count(table) + 1;
        };
        require(field && ctor && after(4, 4) == field + 1 && after(5, 6) == ctor + 1 &&
                t.get(4, field, 0) == 0x33 && t.string(t.get(4, field, 1)) == "Value" &&
                Shape(core, t.blob(t.get(4, field, 2))).end({6, 0x1d, 0x13, 0}));
        const auto& init = at(core, 0x06000000u | ctor);
        require(init.name == ".cctor" && init.flags == 0x1891 &&
                Shape(core, {init.signature_offset, init.signature_size}).end({0, 0, 1}));
        read_body(core, init, {0x16, 0x8d, 0x80, 0x2a}, initializer_);
        const auto element = initializer_.code[1].operand;
        require((element >> 24) == 27 && (element & 0xffffffu) &&
                Shape(core, t.blob(t.get(27, element & 0xffffffu, 0))).end({0x13, 0}) &&
                field_owner(core, initializer_.code[2].operand, 0x13) == owner);
        field_ = 0x04000000u | field;
        owner_ = owner;
    }

    Call call(uint32_t token) const {
        return {{type(), {}, false}, {}, token, Builtin::LinkedArrayEmpty};
    }
    const Image& image() const { return image_; }
    const Image* element_image() const { return element_image_; }
    const std::vector<uint32_t>& views() const { return views_; }
    const Function& entry() const { return entry_; }
    const Function& initializer() const { return initializer_; }
    Kind result() const { return result_.kind; }
    Type type() const { return projection_ == Type{} ? result_ : projection_; }
    uint32_t storage_identity() const { return result_.token; }
    size_t bytes() const { return entry_.method->il_size + initializer_.method->il_size; }

    // Local closed owners begin with a 32-bit TypeDef. Linked owners use a
    // qualified first word, the real module digest and the closed argument.
    std::vector<uint64_t> field_key() const {
        std::vector<uint64_t> key{(uint64_t{1} << 32) | owner_};
        for (size_t i = 0; i < image_.sha256.size(); i += 8) {
            uint64_t word = 0;
            for (size_t j = i; j != i + 8; ++j) word = (word << 8) | image_.sha256[j];
            key.push_back(word);
        }
        // Two callers may use different TypeRef RIDs, or reference two
        // different facades, for one definition. Use its TypeDef in the
        // defining image's table and never the caller's TypeRef here.
        const auto element = static_cast<uint64_t>(form(result_.kind)->element) << 32;
        key.push_back(element | (definition_ ? definition_ : reference_element(result_.token)));
        key.push_back(field_);
        return key;
    }

private:
    static void require(bool valid) {
        if (!valid) throw metadata::ParseError{5, 0, "unsupported linked array initializer"};
    }

    static const Method& at(const Module& core, uint32_t token) {
        const auto rid = token & 0xffffffu;
        require((token >> 24) == 6 && rid && rid <= core.image.methods.size());
        const auto& method = core.image.methods.at(rid - 1);
        require(method.token == token);
        return method;
    }

    static uint32_t field_owner(const Module& core, uint32_t member, uint8_t variable) {
        const auto& t = core.tables;
        const auto row = member & 0xffffffu;
        require((member >> 24) == 10 && row && row <= t.count(10));
        const auto parent = t.get(10, row, 0);
        require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27) &&
                t.string(t.get(10, row, 1)) == "Value" &&
                Shape(core, t.blob(t.get(10, row, 2))).end({6, 0x1d, 0x13, 0}));
        uint32_t owner = 0;
        Shape shape(core, t.blob(t.get(27, parent >> 3, 0)));
        require(shape.take({0x15, 0x12}) && shape.type_def(owner) && shape.end({1, variable, 0}));
        return owner;
    }

    static void read_body(const Module& core, const Method& method,
                          std::initializer_list<uint32_t> instructions, Function& fn) {
        require(!method.impl_flags && method.il_size && method.il_size <= 64 && method.max_stack &&
                !method.parameter_count && !method.local_signature && !method.has_sections);
        fn.method = &method;
        decode(core, fn);
        require(fn.code.size() == instructions.size());
        auto expected = instructions.begin();
        for (const auto& ins : fn.code) {
            require(ins.op == *expected++ && !ins.tail && !ins.constraint &&
                    !ins.is_volatile && !ins.read_only && !ins.alignment);
        }
    }

    const Image& image_;
    Type result_;
    const Image* element_image_;
    uint32_t definition_;
    std::vector<uint32_t> views_;
    Type projection_;
    Function entry_, initializer_;
    uint32_t owner_ = 0;
    uint32_t field_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
