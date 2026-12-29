#ifndef NOVACLR_VM_TYPED_LINKED_RECORD_H
#define NOVACLR_VM_TYPED_LINKED_RECORD_H

#include "vm/typed/numbers.h"

#include <array>
#include <functional>
#include <map>
#include <memory>

namespace novaclr::vm::typed {

class AppDomainState;

// A sealed reference record with an image-checked scalar layout. Each
// newobj owns one unpublished, zeroed payload until its constructor returns.
class LinkedRecord final {
public:
    LinkedRecord(const Module& core, uint32_t method, uint32_t owner, Type receiver);
    LinkedRecord(const Module& source, uint32_t member, const Module& core, uint32_t declaration,
                 Type receiver, const std::map<Kind, uint32_t>& implementations);

    bool interface_call() const { return !implementations_.empty(); }
    const std::map<uint32_t, uint32_t>& overrides() const { return overrides_; }
    const LinkedRecord* implementation(Kind kind) const {
        if (kind == Kind::StructArray || kind == Kind::SystemArray) kind = Kind::Array;
        const auto it = implementations_.find(kind);
        return it == implementations_.end() ? nullptr : it->second.get();
    }
    const Image& image() const { return *bodies_[0].origin; }
    const Method& target() const { return *bodies_[0].method; }
    const Signature& signature() const { return bodies_[0].signature; }
    bool constructs() const { return target().name == ".ctor"; }
    Type receiver() const { return receiver_; }
    size_t bytes() const { return bytes_; }

    // No user code or public ABI values cross this private constructor chain.
    struct Event {
        const Method* parent;
        const Instruction* site;
        const Method* child;
        const char* stage;
    };
    struct Trace {
        std::array<Event, 4> events{};
        size_t count = 0;
    };
    using Memberwise = std::function<Number()>;
    Number execute(AppDomainState& domain, uint32_t receiver, uint64_t& budget, uint32_t depth,
                   Trace* trace, const Memberwise& memberwise) const;

private:
    std::map<Kind, std::unique_ptr<LinkedRecord>> implementations_;
    std::map<uint32_t, uint32_t> overrides_;
    const Method* memberwise_ = nullptr;
    std::array<Function, 3> bodies_{};
    uint32_t first_field_ = 0;
    Type receiver_;
    size_t bytes_ = 0;
    struct Activation;
};

}  // namespace novaclr::vm::typed
#endif
