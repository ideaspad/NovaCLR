#ifndef NOVACLR_VM_TYPED_LINKED_STRING_READER_H
#define NOVACLR_VM_TYPED_LINKED_STRING_READER_H

#include "interp/execute.h"
#include "vm/typed/char_span.h"
#include "vm/typed/io_reader.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/strings.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace novaclr::vm::typed {

// Original .NET 10 CoreLib System.IO.StringReader / System.IO.TextReader
// verification and execution.
class LinkedStringReader final {
public:
    struct CoreGraph;

    enum class EntryKind : uint8_t {
        Ctor,
        SrClose,
        TrClose,
        Dispose,
        Peek,
        ReadChar,
        ReadBuffer,
        ReadBlockBuffer,
        ReadSpan,
        ReadBlockSpan,
        ReadToEnd,
        ReadLine
    };

    struct Fault {
        const char* reason = nullptr;
        std::u16string parameter;
        std::u16string message;
        int32_t actual = 0;
        bool has_actual = false;
        uint32_t hresult = 0;
        uint8_t arity = 0;
    };

    static std::shared_ptr<const CoreGraph> build_graph(const Module& core);

    LinkedStringReader(std::shared_ptr<const CoreGraph> graph, EntryKind kind,
                       Type owner, Signature signature, uint32_t legacy_op);

    const Image& image() const;
    const Method& target() const;
    const Signature& signature() const { return signature_; }
    Type owner() const { return owner_; }
    uint32_t legacy_op() const { return legacy_op_; }
    EntryKind kind() const { return kind_; }
    bool is_ctor() const { return kind_ == EntryKind::Ctor; }
    size_t bytes() const;

    [[nodiscard]] interp::Result execute(io_record::Readers& readers, StringPool& strings, Chars& chars,
                                         uint32_t receiver, uint32_t arg0, int32_t arg1, int32_t arg2,
                                         uint32_t span_index, uint32_t span_count,
                                         const interp::Options& options,
                                         LinkedListItem::Trace* trace, Fault* fault,
                                         uint32_t* out_string = nullptr) const;

private:
    std::shared_ptr<const CoreGraph> graph_;
    EntryKind kind_;
    Type owner_;
    Signature signature_;
    uint32_t legacy_op_;
};

}  // namespace novaclr::vm::typed

#endif
