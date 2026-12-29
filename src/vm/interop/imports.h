#ifndef NOVACLR_VM_INTEROP_IMPORTS_H
#define NOVACLR_VM_INTEROP_IMPORTS_H

#include "metadata/pe.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace novaclr::vm::interop {

enum class Convention : uint16_t { Platform = 0x0100, Cdecl = 0x0200 };
using Target = std::variant<int32_t (*)(), int32_t (*)(int32_t), int32_t (*)(int32_t, int32_t)>;

struct Site {
    uint32_t caller = 0;
    uint32_t il_offset = 0;
};

struct Error {
    int32_t status;
    uint32_t method;
    size_t file_offset;
    Site site;
    const char* reason;
};

struct Declaration {
    uint32_t token;
    std::string name;
    std::string module;
    std::string entry;
    uint16_t flags;
    std::vector<uint8_t> signature;
    size_t map_offset;
    size_t unsupported_offset = 0;
    const char* unsupported = nullptr;
};

// One owner thread, one trusted image. Permit only process-lifetime functions.
// The table copies declarations, never loads a library and never exposes targets.
class Imports final {
public:
    explicit Imports(const metadata::PeView& image);
    Imports(const Imports&) = delete;
    Imports& operator=(const Imports&) = delete;

    const std::map<uint32_t, Declaration>& declarations() const noexcept { return declarations_; }
    void permit(uint32_t method, std::string_view module, std::string_view entry,
                Convention convention, Target target);
    void seal();
    void invoke(uint32_t method, const int32_t* args, uint32_t count,
                int32_t& result, Site site = {});
    void close();

private:
    enum class State { Configuring, Ready, Calling, Closed };
    void check_owner(uint32_t method, Site site) const;
    const Declaration& resolve(uint32_t method, Site site) const;

    std::shared_ptr<const int> owner_;
    State state_ = State::Configuring;
    std::map<uint32_t, Declaration> declarations_;
    std::map<uint32_t, Target> targets_;
};

}  // namespace novaclr::vm::interop

#endif
