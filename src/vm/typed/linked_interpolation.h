#ifndef NOVACLR_VM_TYPED_LINKED_INTERPOLATION_H
#define NOVACLR_VM_TYPED_LINKED_INTERPOLATION_H

#include "vm/typed/interpolated.h"
#include "vm/typed/strings.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

class Chars;

// A handler can refer to a caller-owned initial buffer. The initial buffer
// stays rooted for this invocation. No span or execution state is cached.
class LinkedInterpolation final {
    struct PoolState;
public:
    using Observer = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);

    struct Output {
        uint32_t text = 0;
        uint32_t offset = 0;
        uint32_t length = 0;
        bool cleared = false;
    };

    static bool candidate(const Call& binding);
    const Method& entry() const { return entry_; }
    const Image& image() const { return image_; }
    size_t bytes() const { return bytes_; }
    // Number's private pattern arrays belong to this execution and contain
    // only StringPool handles. No mutable state is attached to the graph.
    struct NumberStatics {
        explicit NumberStatics(Chars& heap) : characters(heap) {}
        Chars& characters;
        // Thread-local slots of the closed SharedArrayPool<Char> in the
        // verified CoreLib. No pool or leased buffer crosses invocations.
        std::shared_ptr<PoolState> pool;
        std::vector<uint32_t> thread_buckets;
        std::map<uint32_t, uint32_t> live;
        uint32_t last_ticket = 0;
        std::array<std::vector<uint32_t>, 6> arrays;
        bool initialized = false;
    };
    // Only the descriptor and the current append's writes cross the graph
    // boundary. The caller retains the destination and applies those writes
    // even when a later alignment check returns false.
    struct Writer {
        uint32_t capacity = 0;
        uint32_t position = 0;
        uint32_t provider = 0;
        uint32_t literal_length = 0;
        uint32_t formatted_count = 0;
        uint64_t value = 0;
        uint32_t format = 0;
        uint32_t argument_provider = 0;
        uint32_t argument_count = 0;
        // The source view is invocation-local. With overlapping spans the
        // view covers the shared region and the offsets are relative to it.
        std::u16string_view source;
        uint32_t source_start = 0;
        uint32_t source_count = 0;
        uint32_t destination_start = 0;
        bool shared = false;
        int32_t alignment = 0;
        uint32_t out = 0;
        bool success = false;
        std::u16string fragment;
    };
    bool writing() const { return writing_; }
    bool write(Writer& writer, StringPool& strings, NumberStatics& statics,
               uint64_t& fuel, uint32_t depth, Observer observe) const;
    // A nonzero ticket belongs to one live rented array. The reserved
    // empty descriptor forces a cleared handler to grow on the next append.
    static constexpr uint32_t empty_buffer = UINT32_MAX;
    struct Buffer {
        uint32_t owner, start, ticket;
        std::u16string_view source{};
    };
    // ValueStringBuilder uses the same closed ArrayPool<Char> methods and
    // checked lease as the interpolated handler. Only its three fields differ.
    using BuilderObserver = std::function<void(const Image&, const Method&, const Instruction&,
                                               const Method&, const char*)>;
    explicit LinkedInterpolation(const Module& core);
    LinkedInterpolation(const Module& core, const Method& formatter);
    void builder_buffer(const Method& target, uint32_t capacity, Buffer& buffer, StringPool& strings,
                        NumberStatics& statics, uint64_t& fuel, uint32_t depth, BuilderObserver observe) const;
    const Method& pool_shared_target() const;
    const Method& pool_rent_target() const;
    const Method& pool_return_target() const;
    void pool_get_shared(StringPool& strings, NumberStatics& statics, uint64_t& fuel, uint32_t depth,
                         BuilderObserver observe) const;
    uint32_t pool_rent_chars(uint32_t min_length, uint32_t& ticket, StringPool& strings, NumberStatics& statics,
                             uint64_t& fuel, uint32_t depth, BuilderObserver observe) const;
    void pool_return_chars(uint32_t ticket, StringPool& strings, NumberStatics& statics, uint64_t& fuel,
                           uint32_t depth, BuilderObserver observe) const;
    struct EnumValue {
        bool is_null = false;
        bool is_enum = false;
        uint32_t owner = 0;
        uint8_t storage = 0;
        uint64_t bits = 0;
    };
    struct EnumResult {
        uint32_t text = 0;
        const char* exception = nullptr;
        uint32_t message = 0;
        uint32_t parameter = 0;
        uint32_t hresult = 0;
        uint32_t method = 0;
        uint32_t il = 0;
    };
    using EnumNameIntern = std::function<uint32_t(uint32_t, const std::u16string&)>;
    EnumResult enum_text(const Module& caller, uint32_t owner, uint8_t storage, uint64_t bits,
                         uint32_t format, bool has_format, uint32_t provider, bool has_provider,
                         StringPool& strings, NumberStatics& statics, uint64_t& fuel,
                         uint32_t depth, Observer observe, const EnumNameIntern& intern) const;
    EnumResult enum_format(const Module& caller, uint32_t enum_type_token, bool enum_type_is_caller,
                           bool enum_type_null, const EnumValue& value, uint32_t format,
                           StringPool& strings, NumberStatics& statics, uint64_t& fuel,
                           uint32_t depth, Observer observe, const EnumNameIntern& intern) const;
    bool numeric() const { return numeric_; }
    uint32_t integer_text(uint64_t bits, uint32_t format, uint32_t provider, StringPool& strings,
                          NumberStatics& statics, uint64_t& fuel, uint32_t depth, Observer observe) const;
    bool try_format(uint64_t bits, uint32_t provider, uint32_t capacity, const Buffer& buffer, uint32_t& count,
                    StringPool& strings, NumberStatics& statics, uint64_t& fuel, uint32_t depth, Observer observe) const;
    bool try_format_observed(uint64_t bits, uint32_t provider, uint32_t capacity, const Buffer& buffer, uint32_t& count,
                             StringPool& strings, NumberStatics& statics, uint64_t& fuel, uint32_t depth,
                             BuilderObserver observe) const;
    void construct(uint32_t literal_length, uint32_t formatted_count, uint32_t provider, uint32_t capacity,
                   Buffer& buffer, StringPool& strings, NumberStatics& statics, uint64_t& fuel,
                   uint32_t depth, Observer observe) const;
    std::u16string append(uint64_t value, uint32_t format, int32_t alignment, uint32_t provider,
                          uint32_t written, uint32_t available, Buffer& buffer, StringPool& strings,
                          NumberStatics& statics, uint64_t& fuel, uint32_t depth, Observer observe) const;
    Output invoke(std::u16string_view buffer, uint32_t position, uint32_t ticket, StringPool& strings,
                  NumberStatics& statics, uint64_t& fuel, uint32_t depth, Observer observe) const;

private:
    friend class novaclr::vm::ManagedCalls;
    struct Run;
    struct NumericRun;
    void pool_call(const Method& target, uint32_t ticket, StringPool& strings, NumberStatics& statics,
                   uint64_t& fuel, uint32_t depth, Observer observe) const;
    static const Method& integer_target(const Module& core, const Method& selected, const Call& binding,
                                        bool constrained);
    void prepare_numeric(const Module& core, const Method& target);
    LinkedInterpolation(const Module& core, const Method& entry, const Call& binding);
    void prepare(const Module& core, const Method& target);
    const Image& image_;
    const Method& entry_;
    std::map<uint32_t, Function> methods_;
    bool numeric_ = false;
    bool writing_ = false;
    std::map<uint32_t, std::u16string> literals_;
    std::map<uint32_t, std::vector<uint8_t>> initializers_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed
#endif
