#ifndef NOVACLR_AOT_REFS_FRAME_H
#define NOVACLR_AOT_REFS_FRAME_H

#include "maps.h"
#include "vm/semantics/execute.h"
#include "vm/semantics/span.h"

namespace novaclr::aot::refs {

struct Value {
    int32_t integer = 0;
    gc::Ref owner = 0;
    uint32_t length = 0;
    size_t offset = 0;
};

struct Report {
    sem::Result result;
    uint32_t entered = 0;
    uint32_t temporary_only = 0;
    uint32_t interior_only = 0;
    uint32_t max_depth = 0;
    uint32_t collections = 0;
};

struct State {
    gc::Heap& heap;
    Report& report;
    uint64_t budget;
    size_t remaining = sem::max_array_elements;
    uint32_t roots = 0;
    bool stress = false;
};

// Compiled entries own their registers and shadow frames. No native pointer
// to a managed array crosses a call or collection.
class Frame {
public:
    Frame(State& state, uint32_t token, const Value* args, uint32_t count, Frame* caller);
    ~Frame();
    std::array<Value, sem::max_registers> regs{};
    void step();
    Value allocate(int32_t length);
    void store(uint32_t reg);
    Value convert(Value array);
    Value item(uint32_t reg);
    Value load(Value item);

private:
    State& state_;
    const uint32_t token_;
    const std::vector<Point>& points_;
    gc::Frame roots_;
    size_t pc_ = 0;
    uint32_t registered_ = 0;
    void publish(const Point& point);
    [[noreturn]] void fail(int32_t status, const char* reason) const;
};

int32_t invoke_generated(State& state, const Value* args);
Report execute(const bcl::net10::CoreLib& core, gc::Heap& heap, const metadata::Image& image,
               const Package& package, const std::vector<int32_t>& args,
               uint64_t budget = 1000000, bool stress = false);

}  // namespace novaclr::aot::refs

#endif
