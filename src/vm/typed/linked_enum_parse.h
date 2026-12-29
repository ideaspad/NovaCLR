#ifndef NOVACLR_VM_TYPED_LINKED_ENUM_PARSE_H
#define NOVACLR_VM_TYPED_LINKED_ENUM_PARSE_H

#include "vm/typed/linked_manifest.h"
#include "vm/typed/linked_string_slice.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

class Chars;
class StringPool;

// Executes original .NET 10.0.14 System.Private.CoreLib IL for System.Enum
// parsing and inspection APIs across all eight integer underlying widths.
class LinkedEnumParse final {
public:
    enum class Entry : uint8_t {
        ParseGenericString,
        ParseGenericSpan,
        ParseGenericStringIgnore,
        ParseGenericSpanIgnore,
        TryParseGenericString,
        TryParseGenericSpan,
        TryParseGenericStringIgnore,
        TryParseGenericSpanIgnore,
        ParseTypeString,
        ParseTypeSpan,
        ParseTypeStringIgnore,
        ParseTypeSpanIgnore,
        TryParseTypeString,
        TryParseTypeSpan,
        TryParseTypeStringIgnore,
        TryParseTypeSpanIgnore,
        IsDefinedGeneric,
        IsDefinedType,
        GetNameGeneric,
        GetNameType,
        GetNamesGeneric,
        GetNamesType,
        GetValuesGeneric,
        GetValuesType,
        GetValuesUnderlyingGeneric,
        GetValuesUnderlyingType,
        GetUnderlyingType,
        HasFlag,
        Count
    };

    struct Request {
        Entry entry = Entry::Count;
        uint32_t enum_token = 0;   // caller TypeDef for generic TEnum overloads
        uint8_t storage_tag = 0;   // 4..11 for generic TEnum overloads
        Signature signature{};
        Type owner{};
    };

    static bool parse(const Module& source, uint32_t token, Request& request);

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        int32_t hresult = 0;
    };

    struct EnumMeta {
        uint32_t token = 0;
        uint8_t tag = 0;           // 4=I1, 5=U1, 6=I2, 7=U2, 8=I4, 9=U4, 10=I8, 11=U8
        bool flags = false;
        std::vector<uint64_t> values;
        std::vector<uint32_t> name_ids;
        std::u16string type_name;
    };

    struct BoxData {
        bool present = false;
        bool is_enum = false;
        bool is_string = false;
        uint32_t type_token = 0;   // caller TypeDef for enum, or Kind code for primitive
        uint8_t elem_tag = 0;      // 2..11 for primitive/enum payload
        uint64_t raw_bits = 0;
        uint32_t string_id = 0;
    };

    struct Input {
        Kind kind = Kind::Void;
        uint64_t bits = 0;
        uint32_t index = 0;
        uint32_t count = 0;
        bool is_out = false;
        std::u16string_view span_text{};
        BoxData box{};
    };

    struct Output {
        bool has_scalar = false;
        bool has_out_scalar = false;
        bool has_out_box = false;
        bool has_string = false;
        bool has_string_array = false;
        bool has_enum_array = false;
        bool has_runtime_type = false;
        uint64_t scalar_bits = 0;
        uint64_t out_scalar_bits = 0;
        BoxData out_box{};
        uint32_t string_id = 0;
        uint32_t string_array_id = 0;
        uint32_t array_enum_token = 0; // non-zero for GetValues (TEnum[]), zero for underlying[]
        uint8_t array_elem_tag = 0;    // 4..11
        std::vector<uint64_t> array_values;
        uint32_t runtime_type_id = 0;
    };

    // Per-context cache for CoreLib static initializers and weak RuntimeType
    // EnumInfo/BoxCache slots. clear_weak() mirrors GC collection of weak cache handles.
    struct Cache {
        struct State;
        std::shared_ptr<State> state;
        void clear_weak();
    };

    using Trace = LinkedManifest::Trace;
    using Resource = LinkedStringSlice::Resource;
    using EnumResolver = std::function<bool(uint32_t token, bool need_names, EnumMeta& out)>;
    using TypeNameResolver = std::function<std::u16string(uint32_t token)>;
    using HasFlagsResolver = std::function<bool(uint32_t token)>;

    LinkedEnumParse(const Module& core, uint32_t declaration, const Request& request);
    Entry entry() const;
    uint32_t enum_token() const;
    uint8_t storage_tag() const;
    const Method& target() const;
    const Image& image() const;
    const Signature& signature() const;
    const Type& owner() const;
    size_t bytes() const;

    Output execute(const std::vector<Input>& inputs, StringPool& strings, Chars& chars,
                   Cache& cache, uint64_t& budget, uint32_t depth,
                   const Trace& trace, const Resource& resource,
                   const EnumResolver& enum_resolver,
                   const TypeNameResolver& type_name_resolver,
                   const HasFlagsResolver& has_flags_resolver) const;

    struct Graph;

private:
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
