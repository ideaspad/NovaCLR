#ifndef NOVACLR_VM_TYPED_LINKED_DTO_FORMAT_H
#define NOVACLR_VM_TYPED_LINKED_DTO_FORMAT_H

#include "vm/typed/date_value.h"
#include "vm/typed/plan.h"
#include "vm/typed/strings.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm { class ManagedCalls; }

namespace novaclr::vm::typed {

// Original .NET 10.0.14 CoreLib IL execution for System.DateTimeOffset formatting
// (ToString overloads including constrained Object.ToString and Char/UTF-8 TryFormat).
// All state stays invocation-local; no mutable execution state is cached on
// the compiled graph.
class LinkedDtoFormat final {
public:
    using Observer = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);

    // Invocation-local lazy static caches initialized by executing original
    // CoreLib DateTimeFormat::.cctor.
    struct Statics {
        bool dtf_init = false;
        uint32_t invariant_info = 0;
        std::vector<uint32_t> invariant_abbr_months;
        std::vector<uint32_t> invariant_abbr_days;
        std::vector<uint32_t> fixed_number_formats;
        std::vector<uint32_t> small_number_cache;
        // Cached UTF-8 designator/separator byte arrays keyed by (dtfi handle, string pool id).
        std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>> date_sep_utf8;
        std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>> time_sep_utf8;
        std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>> am_utf8;
        std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>> pm_utf8;
        // Cached neutral SR resources per key for this invocation.
        std::map<std::u16string, uint32_t> resources;
    };

    struct ManagedThrow {
        const char* type = nullptr;
        uint32_t message = 0;
        uint32_t method_token = 0;
        uint32_t il = 0;
    };

    struct FormatInput {
        uint64_t date_data = 0;         // DateTimeOffset::_dateTime._dateData (UTC ticks, Kind=0)
        int32_t offset_minutes = 0;     // DateTimeOffset::_offsetMinutes (signed Int16 range)
        uint32_t format_string = 0;     // StringPool id for ToString(string[, provider])
        uint32_t provider_handle = 0;   // DateFormatInfo or InvariantCulture handle (0 if null)
        bool provider_is_info = false;  // true => DateFormatInfo, false => CultureInfo (or null)
        bool has_format_arg = false;
        bool has_provider_arg = false;
        bool is_try_format = false;
        bool is_utf8 = false;
        std::u16string_view format_span{}; // ReadOnlySpan<char> for TryFormat
        uint32_t dest_length = 0;          // destination Span<char>/Span<byte> length
        std::vector<uint8_t> dest_bytes;   // caller destination buffer (in/out)
    };

    struct FormatOutput {
        uint32_t string_id = 0;      // StringPool id for ToString*
        bool success = false;        // bool return for TryFormat
        uint32_t written = 0;        // out int charsWritten/bytesWritten
        bool threw = false;
        ManagedThrow thrown{};
    };

    static bool candidate(const Call& binding);
    const Method& entry() const { return entry_; }
    const Image& image() const { return image_; }
    size_t bytes() const { return bytes_; }
    bool is_try_format() const { return entry_.token == 0x060011b0u || entry_.token == 0x060011b1u; }
    bool is_utf8() const { return entry_.token == 0x060011b1u; }

    FormatOutput invoke(FormatInput& input, StringPool& strings, DateFormatValues& formats,
                        CalendarValues& calendars, Statics& statics, uint64_t& fuel,
                        uint32_t depth, Observer observe) const;

private:
    friend class novaclr::vm::ManagedCalls;
    struct Runner;

    LinkedDtoFormat(const Module& core, const Method& entry, const Call& binding);
    void prepare(const Module& core, const Method& target);

    const Image& image_;
    const Method& entry_;
    std::map<uint32_t, Function> methods_;
    std::map<uint32_t, std::u16string> literals_;
    std::map<uint32_t, std::vector<uint8_t>> rva_tables_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
