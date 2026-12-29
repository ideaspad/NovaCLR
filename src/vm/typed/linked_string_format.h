#ifndef NOVACLR_VM_TYPED_LINKED_STRING_FORMAT_H
#define NOVACLR_VM_TYPED_LINKED_STRING_FORMAT_H

#include "metadata/member_ref.h"
#include "vm/typed/linked_interpolation.h"
#include "vm/typed/linked_manifest.h"
#include "vm/typed/numbers.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace novaclr::vm::typed {

class Chars;
class StringPool;

// Executes original .NET 10.0.14 CoreLib IL for System.String.Format (all 15
// public overloads: 1/2/3-arg, object[], ReadOnlySpan<object>, IFormatProvider,
// and generic/array/span CompositeFormat overloads) and System.Text.CompositeFormat
// (Parse, Format, MinimumArgumentCount).
class LinkedStringFormat final {
public:
    struct Program;

    struct Segment {
        uint32_t literal = 0;
        int32_t arg_index = -1;
        int32_t alignment = 0;
        uint32_t format = 0;
    };

    struct CompositeObj {
        uint32_t format_str = 0;
        std::vector<Segment> segments;
        int32_t literal_length = 0;
        int32_t formatted_count = 0;
        int32_t args_required = 0;
    };

    enum class ObjKind : uint8_t {
        Null = 0,
        String,
        Bool,
        Char,
        I8,
        U8,
        I16,
        U16,
        I32,
        U32,
        I64,
        U64,
        OpaqueObj,
    };

    struct ObjVal {
        ObjKind kind = ObjKind::Null;
        uint64_t bits = 0;
    };

    struct Arg {
        Kind kind = Kind::Void;
        uint8_t elem_tag = 0; // concrete ECMA-335 element tag for generic TArg0..2
        uint64_t bits = 0;
        ObjVal obj{};
        std::vector<ObjVal> span_objs;
        bool is_null_array = false;
    };

    struct Result {
        Kind kind = Kind::Void;
        uint32_t bits = 0;
        bool has_composite = false;
        CompositeObj composite{};
    };

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t arity = 0;
        int32_t hresult = 0;
    };

    struct InterpHelpers {
        std::shared_ptr<const LinkedInterpolation> pool;
        // Indexed by ECMA-335 element tag: 8=Int32, 9=UInt32, 10=Int64, 11=UInt64.
        std::array<std::shared_ptr<const LinkedInterpolation>, 12> formatters{};
        std::array<std::shared_ptr<const LinkedInterpolation>, 12> text_formatters{};
    };

    static std::shared_ptr<const Program> prepare(const Module& core, InterpHelpers helpers);

    LinkedStringFormat(std::shared_ptr<const Program> program, uint32_t declaration,
                       Type receiver, Signature signature, std::array<uint8_t, 3> type_args = {});

    const Method& target() const;
    const Image& image() const;
    const Signature& signature() const { return signature_; }
    Type receiver() const { return receiver_; }
    const std::array<uint8_t, 3>& type_args() const { return type_args_; }
    size_t bytes() const;
    size_t program_bytes() const;

    using Resource = std::function<uint32_t(const Module&, uint32_t)>;
    Result execute(StringPool& strings, Chars& chars, LinkedInterpolation::NumberStatics& statics,
                   const std::map<uint32_t, CompositeObj>& composites,
                   const Arg& receiver, const std::vector<Arg>& args, uint64_t& budget,
                   uint32_t depth, const LinkedManifest::Trace& trace,
                   const Resource& resource) const;

private:
    struct Activation;
    std::shared_ptr<const Program> program_;
    uint32_t entry_ = 0;
    Type receiver_;
    Signature signature_;
    std::array<uint8_t, 3> type_args_{};
};

}  // namespace novaclr::vm::typed

#endif
