#ifndef NOVACLR_VM_COLLECTIONS_COLLECTIONS_H
#define NOVACLR_VM_COLLECTIONS_COLLECTIONS_H

#include "gc/heap.h"
#include "metadata/image.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace novaclr::vm::collections {

// Bound only to a hash-checked implementation. Validate the extra MethodDefs
// before allowing collection intrinsics in this internal VM subset.
class Profile {
public:
    explicit Profile(const std::vector<uint8_t>& implementation);
    bool active() const { return active_; }

private:
    bool active_ = false;
};

struct Result {
    int32_t status = 0;
    int32_t value = 0;
    const char* reason = nullptr;
    uint32_t il_offset = 0;
    uint32_t steps = 0;
    uint32_t allocations = 0;  // GC objects, including backing storage
    uint32_t payload_bytes = 0;
    uint32_t additions = 0;
    uint32_t char_reads = 0;
};

// Verified i32(i32) program. Constructor throws ir::Error/metadata::ParseError.
// The image is borrowed during compilation. The exclusive heap must outlive
// this site and owns its lazily materialized per-site string literals.
class Site {
public:
    Site(const Profile& profile, const metadata::Image& image, uint32_t method, gc::Heap& heap);
    ~Site();
    Site(const Site&) = delete;
    Site& operator=(const Site&) = delete;
    Result invoke(int32_t argument, uint32_t budget = 100000);

private:
    struct Program;
    std::unique_ptr<Program> program_;
};

}  // namespace novaclr::vm::collections
#endif
