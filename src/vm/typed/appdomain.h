#ifndef NOVACLR_VM_TYPED_APPDOMAIN_H
#define NOVACLR_VM_TYPED_APPDOMAIN_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/assembly_context.h"
#include "vm/typed/numbers.h"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

class StringPool;

bool bind_appdomain(const BindingRequest& request, Call& result);
bool bind_os_platform_virtual(const Module& module, uint32_t token, uint32_t constraint, Call& result);
uint32_t domain_metadata_string(StringPool& strings, std::string_view text);

// These signatures can only raise a checked argument/framework exception
// or reject an operation requiring activation, probing or a host file.
constexpr uint32_t domain_boundary_tag = 0x40000000u;
constexpr uint32_t domain_platform_tag = 0x20000000u;
constexpr uint32_t domain_version_tag = 0x10000000u;
enum class VersionOperation : uint32_t { Parse, TryParse, TryFormat };
struct DomainFailure {
    const char* type;
    std::u16string_view parameter = {};
};
DomainFailure domain_failure(const Call& call, uint32_t first, const StringPool& strings);

// A single embedded domain lives in its image's heap. Keys use ordinal UTF-16
// equality, never process environment or runtime-host configuration values.
class AppDomainState final {
public:
    static uint32_t managed_thread_id();
    static uint32_t thread_yield();
    static void thread_sleep_zero();
    static constexpr uint32_t spin_batch_size = 256;
    static void thread_spin_batch(uint32_t iterations);
    AssemblyContexts contexts;
    uint32_t data_string(std::u16string_view key) const {
        const auto it = data_.find(key);
        return it != data_.end() && it->second.kind == Kind::String
            ? static_cast<uint32_t>(it->second.bits) : 0;
    }
    uint32_t describe(uint32_t receiver, StringPool& strings, const Image& image);
    Number platform(const Call& call, uint32_t receiver, const std::array<uint32_t, 5>& args,
                    Kind first_kind, StringPool& strings);
    uint32_t read_version(std::u16string_view text, bool attempt);
    bool version_handle(uint32_t id) const;
    bool system_handle(uint32_t id) const;
    uint32_t version_field_count(uint32_t id) const;
    std::u16string version_text(uint32_t id, uint32_t count) const;
    Number invoke(const Call& call, uint32_t receiver, Number first, Number second,
                  StringPool& strings, const Image& image, uint64_t allocated, uint64_t survived);
    void append_roots(std::vector<uint64_t>& roots) const;

private:
    friend class LinkedRecord;
    friend class LinkedVersion;
    const std::array<int32_t, 4>& version_fields(uint32_t id) const;
    struct SystemInfo {
        uint32_t platform;
        uint32_t version;
        uint32_t description = 0;
    };
    struct Framework {
        uint32_t identifier, version, profile, full_name = 0;
    };
    std::vector<Framework> frameworks_;
    uint32_t format_framework(uint32_t receiver, StringPool& strings);
    std::vector<std::array<int32_t, 4>> versions_;
    std::vector<SystemInfo> systems_;
    uint32_t current_system_ = 0;
    uint32_t os_description_ = 0;
    uint32_t newline_ = 0;
    std::array<uint32_t, 4> platform_names_{};
    uint32_t add_version(std::array<int32_t, 4> value);
    uint32_t format_version(uint32_t receiver, uint32_t count, StringPool& strings) const;
    uint32_t format_system(uint32_t receiver, StringPool& strings);
    std::map<std::u16string, Number, std::less<>> data_;
    size_t key_units_ = 0;
    uint32_t next_setup_ = 2;
    uint32_t next_permission_ = 0x40000000u;
    uint32_t principal_policy_ = 1; // PrincipalPolicy.NoPrincipal
    uint32_t friendly_name_ = 0;
    uint32_t framework_ = 0;
    bool framework_read_ = false;
};

}  // namespace novaclr::vm::typed

#endif
