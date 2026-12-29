#ifndef NOVACLR_VM_TYPED_LINKED_GUID_H
#define NOVACLR_VM_TYPED_LINKED_GUID_H

#include "metadata/member_ref.h"
#include "vm/typed/plan.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Exact 16-byte .NET little-endian System.Guid layout (_a, _b, _c, _d.._k).
using GuidBytes = std::array<uint8_t, 16>;

struct GuidRequest {
    Signature signature;
    std::string_view name;
    bool is_ctor = false;
    bool constrained = false;

    static GuidRequest constrained_object(std::string_view member) {
        if (member == "GetHashCode") return {{{Kind::I32}, {}, true}, member, false, true};
        return {{{Kind::I32}, {{Kind::Object}}, true}, member, false, true};
    }
};

// Borrowed byte array or span window valid only during one LinkedGuid invocation.
struct GuidBuffer {
    uint32_t id = 0;
    uint32_t length = 0;
    bool writable = false;
    std::function<uint8_t(uint32_t)> read;
    std::function<void(uint32_t, uint8_t)> write;
};

struct GuidObject {
    bool is_null = true;
    bool is_guid = false;
    GuidBytes guid{};
};

// VM host services invoked by verified CoreLib IL (allocation, SR resources,
// exception construction/throwing, and out-parameter writeback).
struct GuidHost {
    std::function<GuidBuffer(int32_t)> alloc_bytes;
    std::function<uint32_t(const Module&, const Method&, uint32_t, const std::u16string&)> resource;
    std::function<uint32_t(const std::u16string&)> intern;
    std::function<uint32_t(uint32_t, uint32_t)> format;
    std::function<uint32_t(const Method&, uint32_t, const char*, uint32_t, uint32_t, bool)> make_exception;
    std::function<void(const Method&, uint32_t, uint32_t)> raise;
    std::function<void(int32_t)> write_out_int;
};

struct GuidValueResult {
    Kind kind = Kind::Void;
    uint32_t scalar = 0;
    GuidBytes guid{};
};

// Public System.Guid candidates eligible for original .NET 10.0.14 CoreLib IL.
bool linked_guid_candidate(const metadata::MemberIdentity& ref);
bool linked_guid_request(const Module& source, uint32_t token, GuidRequest& request);

class LinkedGuid final {
public:
    using Audit = void (*)(const Image&, const Method&, const Instruction&, const Method&, const char*);

    LinkedGuid(const Module& core, const Method& method, const GuidRequest& request);
    const GuidRequest& request() const;
    const Function& root() const;
    bool is_ctor() const;
    size_t bytes() const;
    size_t frame_bytes() const;
    GuidValueResult invoke(GuidBytes& self, const std::vector<uint32_t>& scalars,
                           const std::vector<GuidBytes>& guids,
                           const std::vector<GuidBuffer>& buffers,
                           const GuidObject& object,
                           uint64_t& budget, uint32_t depth,
                           Audit audit, const GuidHost& host) const;

private:
    struct Graph;
    struct Run;
    std::shared_ptr<const Graph> graph_;
};

}  // namespace novaclr::vm::typed

#endif
