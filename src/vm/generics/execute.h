#ifndef NOVACLR_VM_GENERICS_EXECUTE_H
#define NOVACLR_VM_GENERICS_EXECUTE_H

#include "gc/heap.h"
#include "metadata/image.h"
#include "vm/semantics/instances.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace novaclr::vm::generics {

enum class Type : uint8_t { I32 = 1, Object, I32Array };

struct Value {
    Type type = Type::I32;
    int32_t scalar = 0;
    gc::Ref reference = 0;
};

// A cached call belongs to its originating session, even for byte-identical
// modules. It carries no pointer and cannot revalidate an old instance.
struct Call {
    uint64_t session = 0;
    uint32_t method_spec = 0;
};

struct Result {
    int32_t status = 0;
    Value value{};  // Valid on success. The caller roots a returned reference before a safe point.
    const semantics::Instance* instance = nullptr;
    uint32_t method_token = 0;
    uint32_t il_offset = 0;
    const char* reason = nullptr;
    uint64_t steps = 0;
    Call call{};
};

// One immutable module and one exclusive heap for the entire session. Both
// outlive the session. Tokens and interned identities have no meaning outside it.
class Session {
public:
    Session(const metadata::Image& image, gc::Heap& heap);
    ~Session();
    Result invoke(uint32_t method_spec, const std::vector<Value>& arguments,
                  uint64_t budget = 1'000'000, bool stress = false);
    Result invoke_cached(Call call, const std::vector<Value>& arguments,
                         uint64_t budget = 1'000'000, bool stress = false);
    size_t instance_count() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace novaclr::vm::generics

#endif
