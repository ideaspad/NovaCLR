#ifndef NOVACLR_VM_TYPED_LINKED_STOPWATCH_H
#define NOVACLR_VM_TYPED_LINKED_STOPWATCH_H

#include "vm/typed/numbers.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::vm::typed {

// Image-owned static fields of System.Diagnostics.Stopwatch, populated solely
// by executing CoreLib's original Stopwatch..cctor IL once per image heap.
struct StopwatchStatics {
    bool initialized = false;
    int64_t frequency = 0;
    bool is_high_resolution = false;
    double tick_frequency = 0.0;
};

// Image-checked System.Diagnostics.Stopwatch IL graph bound against pinned
// .NET 10.0.14 System.Private.CoreLib.dll. All Stopwatch static and instance
// logic executes decoded CoreLib IL; only Interop+Kernel32::QueryPerformance*
// P/Invoke targets cross the controlled OS timer service boundary.
class LinkedStopwatch final {
public:
    LinkedStopwatch(const Module& core, uint32_t target_token, uint32_t owner_token, bool is_field);

    bool is_field() const { return is_field_; }
    bool constructs() const { return !is_field_ && target().name == ".ctor"; }
    bool instance() const { return !is_field_ && !constructs() && signature_.instance; }
    uint32_t field_token() const { return field_token_; }
    const Image& image() const { return *core_image_; }
    const Method& target() const { return *bodies_.at(entry_index_).fn.method; }
    const Method& cctor() const { return *bodies_.at(cctor_index_).fn.method; }
    const Signature& signature() const { return signature_; }
    Type receiver() const { return instance() || constructs() ? Type{Kind::Stopwatch} : Type{}; }
    size_t bytes() const { return bytes_; }

    struct Event {
        const Method* parent;
        const Instruction* site;
        const Method* child;
        const char* stage;
    };
    struct Trace {
        std::array<Event, 32> events{};
        size_t count = 0;
    };

    Number execute(Storage& storage, StopwatchStatics& statics, uint32_t receiver,
                   const std::array<Number, 2>& args, size_t arg_count, uint64_t& budget,
                   uint32_t depth, Trace* trace) const;
    Number read_field(StopwatchStatics& statics, uint64_t& budget, uint32_t depth,
                      Trace* trace, bool& ran_cctor) const;

private:
    enum class BodyKind : uint8_t {
        Cctor,
        GetFrequency,
        GetTimestamp,
        GetElapsedTime1,
        GetElapsedTime2,
        Ctor,
        StartNew,
        Start,
        Stop,
        Reset,
        Restart,
        GetIsRunning,
        GetElapsedTicks,
        GetElapsedTimeSpanTicks,
        GetElapsed,
        GetElapsedMilliseconds,
        ObjectCtor,
        TimeSpanCtor,
    };
    struct Body {
        Function fn;
        BodyKind kind = BodyKind::Cctor;
        bool has_i64_local = false;
    };
    const Image* core_image_ = nullptr;
    std::vector<Body> bodies_;
    std::map<uint32_t, size_t> by_token_;
    size_t entry_index_ = 0;
    size_t cctor_index_ = 0;
    Signature signature_;
    bool is_field_ = false;
    uint32_t field_token_ = 0;
    uint32_t field_elapsed_ = 0;
    uint32_t field_start_ = 0;
    uint32_t field_running_ = 0;
    uint32_t field_frequency_ = 0;
    uint32_t field_high_res_ = 0;
    uint32_t field_tick_freq_ = 0;
    uint32_t field_timespan_ticks_ = 0;
    const Method* qpc_method_ = nullptr;
    const Method* qpf_method_ = nullptr;
    size_t bytes_ = 0;
    struct Activation;
};

}  // namespace novaclr::vm::typed
#endif
