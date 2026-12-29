#ifndef NOVACLR_VM_TYPED_LINKED_PATH_H
#define NOVACLR_VM_TYPED_LINKED_PATH_H

#include "vm/typed/linked_interpolation.h"
#include "vm/typed/linked_manifest.h"
#include "vm/typed/linked_string_slice.h"
#include "vm/typed/plan.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace novaclr::vm::typed {

class Chars;
class StringPool;

// Executes original .NET 10.0.14 System.Private.CoreLib IL for pure
// System.IO.Path string and span operations.
class LinkedPath final {
public:
    enum class Entry : uint8_t {
        ChangeExtension,
        GetDirectoryNameString, GetDirectoryNameSpan,
        GetExtensionString, GetExtensionSpan,
        GetFileNameString, GetFileNameSpan,
        GetFileNameWithoutExtensionString, GetFileNameWithoutExtensionSpan,
        IsPathFullyQualifiedString, IsPathFullyQualifiedSpan,
        HasExtensionString, HasExtensionSpan,
        Combine2, Combine3, Combine4, CombineArray, CombineSpan,
        JoinSpan2, JoinSpan3, JoinSpan4,
        JoinString2, JoinString3, JoinString4, JoinArray, JoinSpan,
        TryJoin2, TryJoin3,
        TrimEndingDirectorySeparatorString, TrimEndingDirectorySeparatorSpan,
        EndsInDirectorySeparatorSpan, EndsInDirectorySeparatorString,
        IsPathRootedString, IsPathRootedSpan,
        GetPathRootString, GetPathRootSpan,
        Count
    };

    struct Request {
        Entry entry = Entry::Count;
        Signature signature{};
    };

    static bool parse(const Module& source, uint32_t token, Request& request);

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        int32_t hresult = 0;
    };

    struct Input {
        Kind kind = Kind::Void;
        uint32_t id = 0;
        uint32_t index = 0;
        uint32_t count = 0;
    };

    struct Output {
        uint32_t value = 0;
        uint32_t offset = 0;
        uint32_t count = 0;
        bool empty_span = false;
        uint32_t chars_written = 0;
    };

    using Trace = LinkedManifest::Trace;
    using Resource = LinkedStringSlice::Resource;

    LinkedPath(const Module& core, uint32_t declaration, const Request& request);
    Entry entry() const;
    const Method& target() const;
    const Image& image() const;
    const Signature& signature() const;
    size_t bytes() const;

    Output execute(const std::vector<Input>& inputs, StringPool& strings, Chars& chars,
                   LinkedInterpolation::NumberStatics& pool_statics,
                   uint64_t& budget, uint32_t depth, const Trace& trace,
                   const Resource& resource) const;

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
