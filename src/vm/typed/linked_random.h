#ifndef NOVACLR_VM_TYPED_LINKED_RANDOM_H
#define NOVACLR_VM_TYPED_LINKED_RANDOM_H

#include "interp/execute.h"
#include "vm/typed/plan.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Deterministic seeded System.Random(int) executed through original CoreLib IL
// (Random -> CompatSeedImpl -> CompatPrng, Math.Abs, BitOperations, ThrowHelper,
// ArgumentOutOfRangeException, SR). Each Random instance owns its CompatPrng
// state keyed by its managed GC heap object ID.
class LinkedRandom final {
public:
    struct State {
        std::vector<int32_t> seed_array;
        int32_t inext = 0;
        int32_t inextp = 0;
        bool has_impl = false;
    };

    struct Event {
        const Method* caller = nullptr;
        uint32_t il = 0;
        uint32_t operand = 0;
        const Method* callee = nullptr;
        const char* stage = nullptr;
    };
    struct Trace {
        std::vector<Event> events;
    };

    struct ByteTarget {
        bool is_null = false;
        uint32_t length = 0;
        std::function<void(uint32_t, uint8_t)> write;
    };

    struct Outcome {
        interp::Result result{};
        uint64_t value = 0;
        std::u16string parameter;
        std::u16string message;
        std::u16string original;
        std::u16string actual_value;
        unsigned arity = 0;
    };

    struct Graph;
    static std::shared_ptr<const Graph> bind_graph(const Module& core);

    LinkedRandom(std::shared_ptr<const Graph> graph, uint32_t entry_method_token);

    const Image& image() const;
    const Method& target() const;
    const Signature& signature() const { return signature_; }
    bool constructs() const;
    bool takes_bytes() const { return takes_bytes_; }
    bool takes_span() const { return takes_span_; }
    size_t bytes() const;

    Outcome execute(State& state, const uint64_t* args, size_t arg_count,
                    const ByteTarget* buffer, const interp::Options& options,
                    Trace* trace = nullptr) const;

private:
    std::shared_ptr<const Graph> graph_;
    uint32_t entry_index_ = 0;
    Signature signature_;
    bool takes_bytes_ = false;
    bool takes_span_ = false;
};

}  // namespace novaclr::vm::typed
#endif
