#ifndef NOVACLR_VM_TYPED_LINKED_OS_H
#define NOVACLR_VM_TYPED_LINKED_OS_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

class StringPool;

// Executes System.OperatingSystem read-only platform predicates from pinned
// .NET 10.0.14 System.Private.CoreLib.dll IL with bind-time CFG verification
// and zero native downgrades when framework assemblies are loaded.
class LinkedOs final {
public:
    struct Event {
        const Method* caller = nullptr;
        uint32_t il = 0;
        uint32_t operand = 0;
        const Method* callee = nullptr;
        const char* stage = nullptr;
    };

    struct Outcome {
        int32_t status = 0;  // 0 = return, 6 = managed throw (ArgumentNullException)
        int32_t value = 0;
        const Method* fault_method = nullptr;
        uint32_t fault_il = 0;
        const char* reason = nullptr;
        std::u16string param_name;
    };

    LinkedOs(const Module& core, uint32_t method_token, uint32_t owner_token);

    const Image& image() const noexcept { return *bodies_[0].fn.origin; }
    const Method& target() const noexcept { return *bodies_[0].fn.method; }
    const Signature& signature() const noexcept { return bodies_[0].fn.signature; }
    bool takes_platform() const noexcept { return takes_platform_; }
    size_t bytes() const noexcept { return bytes_; }

    Outcome execute(const StringPool& strings, uint32_t platform_id, uint64_t& budget,
                    uint32_t depth, std::vector<Event>* trace) const;

private:
    enum class Tag : uint8_t { Void, I32, I64, IntPtr, String, CharRef, ByteRef, Exception };

    enum class Service : uint8_t {
        None,
        ArgNullCtor,
        Vector128Accelerated,
        UnsafeAddByteOffset,
        UnsafeAsCharToByte,
        UnsafeReadUnalignedU64,
        UnsafeReadUnalignedU32,
        NonAsciiFallback,
    };

    struct Body {
        Function fn;
        std::vector<Tag> params;
        std::vector<Tag> locals;
        Tag result = Tag::Void;
        bool const_i32_arg = false;
        size_t const_i32_index = 0;
        uint32_t const_i32_value = 0;
    };

    struct Edge {
        uint32_t body = UINT32_MAX;
        Service service = Service::None;
        const Method* service_method = nullptr;
    };

    std::vector<Body> bodies_;
    std::map<uint32_t, Edge> edges_;
    std::map<uint32_t, std::u16string> us_;
    uint32_t string_length_field_ = 0;
    uint32_t string_first_char_field_ = 0;
    uint32_t intptr_zero_field_ = 0;
    bool takes_platform_ = false;
    size_t bytes_ = 0;

    void verify_body(size_t body_index) const;
    struct Runner;
};

}  // namespace novaclr::vm::typed

#endif
