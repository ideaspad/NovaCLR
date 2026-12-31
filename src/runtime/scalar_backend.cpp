#include "scalar_backend.h"

#include "base/kernel.h"
#include "interp/slot_machine.h"
#include "prepare/scalar.h"

#include <chrono>
#include <memory>
#include <utility>

namespace novaclr::runtime {
namespace {

// Keep timing out of the default path. Include the failed stage's elapsed
// time when a diagnostic run ends in rejection.
template<class Operation>
auto measure(ScalarMetrics* metrics, std::uint64_t ScalarMetrics::* field, Operation operation) {
    if (metrics == nullptr || !metrics->measure_time) {
        return operation();
    }
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const auto finish = [&]() {
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start);
        metrics->*field += static_cast<std::uint64_t>(elapsed.count());
    };
    try {
        auto result = operation();
        finish();
        return result;
    } catch (...) {
        finish();
        throw;
    }
}

template<class T>
std::uint64_t payload(const std::vector<T>& items) noexcept {
    return items.size() * sizeof(T);
}

}  // namespace

ScalarProgram prepare_scalar(const metadata::CliImage& image, std::uint32_t token,
                             ScalarMetrics* metrics) {
    if (metrics != nullptr) {
        ++metrics->preparations;
    }
    try {
        const auto checked = measure(metrics, &ScalarMetrics::verify_ns, [&]() {
            return prepare::verify_scalar(image, token);
        });
        auto code = measure(metrics, &ScalarMetrics::encode_ns, [&]() {
            return interp::encode(checked);
        });
        if (metrics != nullptr) {
            metrics->ir_bytes = payload(checked.instructions) + payload(checked.blocks);
            metrics->blocks = checked.blocks.size();
            metrics->code_bytes = payload(code.units);
            metrics->side_table_bytes = payload(code.il_offsets) + payload(code.constants);
        }
        return {token, checked.argument_count, std::move(code)};
    } catch (Failure& failure) {
        if (failure.token == 0) {
            failure.token = token;
        }
        throw;
    }
}

std::uint64_t retained_bytes(const ScalarProgram& program) noexcept {
    const auto& code = program.code;
    return code.units.capacity() * sizeof(std::uint64_t)
         + (code.constants.capacity() + code.il_offsets.capacity()) * sizeof(std::uint32_t);
}

std::int32_t invoke_scalar(const ScalarProgram& program, const std::int32_t* args,
                           std::uint32_t count, std::uint64_t budget, ScalarMetrics* metrics) {
    interp::Execution state{budget};
    if (metrics != nullptr) {
        ++metrics->invocations;
        state.trace = metrics->trace;
        state.user = metrics->user;
    }
    try {
        const auto result = measure(metrics, &ScalarMetrics::execute_ns, [&]() {
            // R1 frames contain only 32-bit words. Avoid a heap allocation for
            // small frames without scaling native stack use with the input.
            constexpr std::uint32_t inline_slots = 128;
            std::uint32_t local[inline_slots];
            std::unique_ptr<std::uint32_t[]> extra;
            if (program.code.slot_count > inline_slots) {
                extra.reset(new std::uint32_t[program.code.slot_count]);
            }
            return interp::execute(program.code, args, count, extra ? extra.get() : local, state);
        });
        if (metrics != nullptr) {
            metrics->instructions += state.executed;
        }
        return result;
    } catch (Failure& failure) {
        if (metrics != nullptr) {
            metrics->instructions += state.executed;
        }
        failure.token = program.token;
        failure.steps = state.executed;
        throw;
    }
}

}  // namespace novaclr::runtime
