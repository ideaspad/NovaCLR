#ifndef NOVACLR_AOT_VERIFIED_BATCH_H
#define NOVACLR_AOT_VERIFIED_BATCH_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::aot {

// Win-x64 scalar protocol v1. Arguments and result are i32 bit patterns.
// Status: 0 returned, 1 bad arguments, 2 instruction budget exhausted.
using ScalarEntry = std::uint32_t (*)(const std::uint32_t* args, std::uint32_t count,
    std::uint64_t budget, std::uint32_t* result, std::uint64_t* steps,
    std::uint32_t* il_offset) noexcept;
using Digest = std::array<std::uint8_t, 32>;

struct ScalarKey {
    Digest image; // SHA-256 of the full DLL, supplied by the trusted host.
    std::uint32_t token;
};

bool operator<(const ScalarKey& a, const ScalarKey& b) noexcept;

struct ScalarBinding {
    ScalarKey key;
    std::uint32_t arity;
    std::uint32_t symbol; // Generated symbol ordinal, never a method identity.
    std::vector<ScalarKey> dependencies; // Sorted unique hard links in this batch.
};

constexpr std::uint32_t win_x64 = 1;
constexpr std::uint32_t scalar_protocol = 1;

struct BatchHeader {
    Digest capabilities; // SHA-256 of the target capability semantics.
    std::uint32_t target = win_x64;
    std::uint32_t protocol = scalar_protocol;
};

struct LinkedScalar {
    ScalarBinding binding;
    ScalarEntry entry;
};

// A single owner seals a batch before any lookup by executing threads.
// Checked bindings come independently from verified static non-generic i32
// methods with no GC roots or EH. The trusted static linker supplies the
// generated symbol-to-function association. No address is read from a file.
class VerifiedBatch final {
public:
    VerifiedBatch() = default;
    VerifiedBatch(const VerifiedBatch&) = delete;
    VerifiedBatch& operator=(const VerifiedBatch&) = delete;

    // Inputs are borrowed only until return. Code stays linked for the
    // lifetime of the host. A failed attempt publishes no new entries.
    void publish(const BatchHeader& expected, const std::vector<ScalarBinding>& checked,
        const BatchHeader& emitted, const std::vector<LinkedScalar>& linked);
    ScalarEntry find(const ScalarKey& key) const noexcept;
    std::size_t size() const noexcept { return entries_.size(); }

private:
    std::map<ScalarKey, ScalarEntry> entries_;
};

}  // namespace novaclr::aot

#endif
