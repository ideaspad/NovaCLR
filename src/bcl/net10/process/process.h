#ifndef NOVACLR_BCL_NET10_PROCESS_PROCESS_H
#define NOVACLR_BCL_NET10_PROCESS_PROCESS_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace novaclr::bcl::net10 {

struct ProcessInfo {
    uint32_t id;
    bool process64;
    bool os64;
    uint32_t page_size;
    std::wstring_view newline;
};

ProcessInfo current_process() noexcept;
uint64_t tick_count64() noexcept;

enum class ProcessFailure { ArgumentNull, Argument, OutsideScope, Platform };
struct ProcessError {
    ProcessFailure reason;
};

// Only for a disposable Windows process. The launcher sets up an isolated
// environment and passes an exclusive prefix. The scope is a name filter,
// not a transaction: mutations remain process-wide until the child exits.
class ProcessEnvironment {
public:
    explicit ProcessEnvironment(std::wstring prefix);
    using Text = std::optional<std::wstring_view>;
    std::optional<std::wstring> get(Text name) const;
    void set(Text name, Text value) const;

private:
    std::wstring checked_name(Text name, bool setting) const;
    std::wstring prefix_;
};

}  // namespace novaclr::bcl::net10

#endif
