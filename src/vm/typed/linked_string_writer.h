#ifndef NOVACLR_VM_TYPED_LINKED_STRING_WRITER_H
#define NOVACLR_VM_TYPED_LINKED_STRING_WRITER_H

#include "interp/execute.h"
#include "vm/typed/builder.h"
#include "vm/typed/char_span.h"
#include "vm/typed/io_writer.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/strings.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace novaclr::vm::typed {

// Original .NET 10 CoreLib System.IO.StringWriter / System.IO.TextWriter
// verification and execution.
class LinkedStringWriter final {
public:
    struct CoreGraph;

    enum class EntryKind : uint8_t {
        CtorDefault,
        CtorProvider,
        CtorBuilder,
        CtorBuilderProvider,
        Close,
        Dispose,
        Flush,
        GetStringBuilder,
        ToString,
        GetNewLine,
        SetNewLine,
        GetFormatProvider,
        WriteChar,
        WriteCharArray,
        WriteCharRange,
        WriteSpan,
        WriteString,
        WriteBuilder,
        WriteLineEmpty,
        WriteLineChar,
        WriteLineCharArray,
        WriteLineCharRange,
        WriteLineSpan,
        WriteLineString,
        WriteLineBuilder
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

    // Per-execution runtime state for TextWriter static and instance fields
    // that do not live in Writers::State (preserving Writers binary layout).
    struct Runtime {
        bool cctor_done = false;
        bool cctor_running = false;
        uint32_t s_core_new_line_arr = 0;
        uint32_t null_writer = 0;
        struct Extra {
            uint32_t nl_str_synced = 0;
            uint32_t nl_arr = 0;
            uint32_t provider = 0;
        };
        std::map<uint32_t, Extra> extras;
    };

    static std::shared_ptr<const CoreGraph> build_graph(const Module& core);

    LinkedStringWriter(std::shared_ptr<const CoreGraph> graph, EntryKind kind,
                       Type owner, Signature signature, uint32_t legacy_op);

    const Image& image() const;
    const Method& target() const;
    const Signature& signature() const { return signature_; }
    Type owner() const { return owner_; }
    uint32_t legacy_op() const { return legacy_op_; }
    EntryKind kind() const { return kind_; }
    bool is_ctor() const {
        return kind_ == EntryKind::CtorDefault || kind_ == EntryKind::CtorProvider ||
               kind_ == EntryKind::CtorBuilder || kind_ == EntryKind::CtorBuilderProvider;
    }
    size_t bytes() const;

    [[nodiscard]] interp::Result execute(io_record::Writers& writers, Builders& builders,
                                         StringPool& strings, Chars& chars, Runtime& runtime,
                                         uint32_t receiver, uint32_t arg0, int32_t arg1, int32_t arg2,
                                         uint32_t span_index, uint32_t span_count,
                                         const interp::Options& options,
                                         LinkedListItem::Trace* trace, Fault* fault,
                                         uint32_t* out_handle = nullptr) const;

private:
    std::shared_ptr<const CoreGraph> graph_;
    EntryKind kind_;
    Type owner_;
    Signature signature_;
    uint32_t legacy_op_;
};

}  // namespace novaclr::vm::typed

#endif
