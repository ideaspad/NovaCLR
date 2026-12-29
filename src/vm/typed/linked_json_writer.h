#ifndef NOVACLR_VM_TYPED_LINKED_JSON_WRITER_H
#define NOVACLR_VM_TYPED_LINKED_JSON_WRITER_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

class Bytes;
class Chars;
class StringPool;
class Storage;
struct Module;

// Executes System.Text.Json.Utf8JsonWriter and JsonWriterOptions using
// verified original .NET 10.0.14 System.Text.Json.dll and System.Memory.dll
// (ArrayBufferWriter<byte>) IL. External runtime boundaries (Utf8Formatter,
// Utf8.FromUtf16, JavaScriptEncoder/TextEncoder, Stream, ArrayPool, GC arrays,
// neutral SR resources) are audited strictly as services.
class LinkedJsonWriter final {
public:
    static constexpr uint32_t handle_tag = 0x40000000u;

    static bool is_linked_handle(uint32_t bits) noexcept {
        return (bits & handle_tag) != 0 && (bits & ~handle_tag) != 0;
    }

    static bool candidate_ref(const Module& source, uint32_t token);

    struct OptionsData {
        int32_t max_depth = 0;
        int32_t options_mask = 0;
        uint32_t encoder = 0;
    };

    struct WriterState {
        uint32_t output = 0;
        uint32_t stream = 0;
        uint32_t array_buffer = 0;
        uint32_t memory_array = 0;
        uint32_t memory_offset = 0;
        uint32_t memory_length = 0;
        int32_t enclosing = 0;
        uint8_t comment_after = 0;
        int32_t token_type = 0;
        uint32_t bit_stack_array = 0;
        uint64_t bit_stack_bits = 0;
        int32_t bit_stack_depth = 0;
        uint8_t partial_data[3]{};
        uint8_t partial_len = 0;
        int32_t current_depth = 0;
        OptionsData options{};
        uint8_t indent_byte = 0;
        int32_t indent_length = 0;
        int32_t newline_length = 0;
        int32_t bytes_pending = 0;
        int64_t bytes_committed = 0;
        const LinkedJsonWriter* disposer = nullptr;
    };

    struct Store {
        std::vector<WriterState> writers;
        std::vector<OptionsData> options{OptionsData{}};
        bool cctor_done = false;
        std::u16string alternate_newline;
        std::vector<std::vector<uint32_t>> char_pool;

        bool owns(uint32_t bits) const noexcept {
            if (!is_linked_handle(bits)) return false;
            const auto id = bits & ~handle_tag;
            return id > 0 && id <= writers.size();
        }

        WriterState& get_writer(uint32_t bits) {
            const auto id = bits & ~handle_tag;
            return writers.at(id - 1);
        }

        const OptionsData& get_options(uint32_t id) const {
            return options.at(id);
        }

        uint32_t snapshot_options(const OptionsData& data) {
            if (options.size() >= 4096) throw ir::Error{7, 0, 0, "JSON writer options limit"};
            options.push_back(data);
            return static_cast<uint32_t>(options.size() - 1);
        }

        template<class Roots>
        void append_roots(Roots& roots) const {
            for (const auto& w : writers) {
                if (w.bit_stack_array) roots.push_back(w.bit_stack_array);
            }
        }
    };

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t source = 0;
    };

    struct Arg {
        uint64_t bits = 0;
        uint32_t index = 0;
        uint32_t count = 0;
    };

    struct Result {
        uint64_t bits = 0;
        uint32_t updated_options = 0;
        bool options_modified = false;
    };

    struct Host {
        StringPool& strings;
        Chars& chars;
        Bytes& bytes;
        Storage& storage;
        std::function<uint32_t()> empty_bytes;
        std::function<uint32_t()> new_buffer_owner;
        std::function<void(uint32_t, uint32_t&, uint32_t&)> read_buffer_owner;
        std::function<void(uint32_t, uint32_t, uint32_t)> write_buffer_owner;
        std::function<bool(uint32_t)> stream_can_write;
        std::function<void(uint32_t, uint32_t, uint32_t, uint32_t)> stream_write;
        std::function<void(uint32_t)> stream_flush;
        std::function<uint32_t()> default_js_encoder;
        std::function<int32_t(uint32_t, std::u16string_view)> encoder_find_first;
        std::function<int32_t(uint32_t, std::u16string_view, std::u16string&, int32_t&, int32_t&, bool)> encoder_encode;
        std::function<uint32_t(const Module&, uint32_t)> json_resource;
        std::function<void(const Image&, const Method&, const Instruction&,
                           const Image&, const Method&, const char*)> trace_il;
        std::function<void(const Method&, const Instruction&)> trace_op;
    };

    struct Context {
        const Module& json;
        const Module& core;
        const Module& memory;
        const Module& runtime;
        const Module& web;
    };

    LinkedJsonWriter(const Context& modules, uint32_t entry_method, Call call,
                     bool is_options, bool is_ctor, const LinkedJsonWriter* disposer);

    const Method& target() const;
    const Image& image() const;
    const Call& binding() const;
    bool is_options() const noexcept;
    bool is_ctor() const noexcept;
    size_t bytes() const;

    Result execute(Store& store, uint32_t receiver, const std::vector<Arg>& args,
                   Host& host, uint64_t& budget, uint32_t depth) const;

    // Validates that the caller MemberRef matches a supported Utf8JsonWriter or
    // JsonWriterOptions method and returns the typed Call shape + resolved target.
    static bool match_call(const Module& caller, uint32_t member_token,
                           const Module& json, Call& out_call,
                           uint32_t& out_method_def, bool& out_is_options, bool& out_is_ctor);

private:
    struct Graph;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
