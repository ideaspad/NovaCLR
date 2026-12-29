#ifndef NOVACLR_VM_TYPED_TIME_VALUE_H
#define NOVACLR_VM_TYPED_TIME_VALUE_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

enum class TimeValueOp : uint32_t {
    ProcessorTime, Ticks, TotalMilliseconds, TotalSeconds,
    Switch, SetSwitch, HasValue, Value, Default, Fallback, TryGetSwitch,
    FirstIntervalOperation = 128
};

bool bind_time_value(const BindingRequest& request, Call& result);
bool bind_time_field(const Module& module, uint32_t token, Call& result);
bool bind_constrained_time(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool bind_linked_constrained_time(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool time_constructor(const Call& call);
class StringPool;
struct TimeArgumentError { const char* type; const char16_t* parameter; };
struct IntervalText {
    std::u16string_view input;
    std::u16string_view format;
};
bool interval_try_format(const Call& call);
std::u16string interval_output(Number value, std::u16string_view format);
bool interval_utf8_input(std::u16string_view input, std::u16string_view format, Number& result);
std::vector<uint8_t> interval_utf8(std::u16string_view characters);
Number interval_value(const Call& call, Number receiver, const std::vector<Number>& args,
                      StringPool& strings, Number& parsed, IntervalText views);
// Shared projection for the same immutable field, whether a caller
// refers to it by MemberRef or a CoreLib body reads the local FieldDef.
inline constexpr Number interval_maximum{Kind::TimeSpan, INT64_MAX};
Number interval_field(const Call& call);
uint64_t processor_time_ticks();

// An image owns its switches. A named switch takes precedence over a
// parseable string stored under the same key in the domain data table.
class DomainSwitches {
public:
    void set(std::u16string_view key, bool value);
    std::optional<bool> find(std::u16string_view key) const;
    static std::optional<bool> parse(std::u16string_view text);

private:
    std::map<std::u16string, bool, std::less<>> switches_;
    size_t units_ = 0;
};

}  // namespace novaclr::vm::typed
#endif
