#ifndef NOVACLR_VM_TYPED_LINKED_ENVIRONMENT_H
#define NOVACLR_VM_TYPED_LINKED_ENVIRONMENT_H

#include "vm/typed/numbers.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Image-owned static fields of System.Environment populated solely by executing
// CoreLib's original System.Environment IL (.cctor, get_ProcessId, get_SystemPageSize).
struct EnvironmentStatics {
    bool cctor_initialized = false;
    int32_t processor_count = 0;
    int32_t process_id = 0;
    int32_t system_page_size = 0;
};

// Image-checked read-only System.Environment IL graph bound against pinned
// .NET 10.0.14 System.Private.CoreLib.dll. All Environment property logic
// executes decoded CoreLib IL; only the genuine Win32 P/Invokes and QCall
// (Environment_GetProcessorCount, GetTickCount64, GetCurrentProcessId,
// GetSystemInfo) cross the controlled OS/VM service boundary.
class LinkedEnvironment final {
public:
    LinkedEnvironment(const Module& core, uint32_t target_token, uint32_t owner_token);

    const Image& image() const { return *core_image_; }
    const Method& target() const { return *bodies_.at(entry_index_).fn.method; }
    const Signature& signature() const { return signature_; }
    size_t bytes() const { return bytes_; }

    struct Event {
        const Method* parent;
        const Instruction* site;
        const Method* child;
        const char* stage;
    };
    struct Trace {
        std::array<Event, 16> events{};
        size_t count = 0;
    };

    using InternString = std::function<uint32_t(std::u16string_view)>;

    Number execute(EnvironmentStatics& statics, uint64_t& budget, uint32_t depth,
                   Trace* trace, const InternString& intern) const;

private:
    enum class BodyKind : uint8_t {
        Cctor,
        GetProcessorCountProp,
        GetHasShutdownStarted,
        GetProcessIdProp,
        GetProcessIdHelper,
        GetIs64BitProcess,
        GetIs64BitOperatingSystem,
        GetNewLine,
        GetSystemPageSizeProp,
        GetSystemPageSizeHelper,
        GetTickCount,
        GetTickCount64,
    };
    enum class LocalKind : uint8_t {
        None,
        I32,
        SystemInfo,
    };
    struct Body {
        Function fn;
        BodyKind kind = BodyKind::Cctor;
        LocalKind local = LocalKind::None;
    };

    const Image* core_image_ = nullptr;
    std::vector<Body> bodies_;
    std::map<uint32_t, size_t> by_token_;
    std::map<uint32_t, std::u16string> user_strings_;
    size_t entry_index_ = 0;
    size_t cctor_index_ = 0;
    Signature signature_;
    uint32_t field_processor_count_ = 0;
    uint32_t field_process_id_ = 0;
    uint32_t field_page_size_ = 0;
    uint32_t field_sysinfo_page_size_ = 0;
    const Method* svc_processor_count_ = nullptr;
    const Method* svc_tick_count64_ = nullptr;
    const Method* svc_process_id_ = nullptr;
    const Method* svc_system_info_ = nullptr;
    size_t bytes_ = 0;
    struct Activation;
};

}  // namespace novaclr::vm::typed
#endif
