#include "metadata/image.h"
#include "metadata/type_spec.h"
#include "vm/typed/plan.h"

#include <array>
#include <condition_variable>
#include <cstdint>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

extern "C" void replay_vector_owners(const uint8_t* bytes, uint32_t size, const char* trace);

namespace {
using namespace novaclr;
using namespace novaclr::vm;

// One outstanding operation, completed before another thread may use the
// two states. A live parked worker retains its own thread-static roots.
class Worker {
public:
    Worker() : thread_([this] { serve(); }) {}
    ~Worker() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        changed_.notify_one();
        thread_.join();
    }

    template<class F>
    void run(F action) {
        std::packaged_task<void()> pending(std::move(action));
        auto done = pending.get_future();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            next_ = std::move(pending);
        }
        changed_.notify_one();
        done.get();
    }

private:
    void serve() {
        for (;;) {
            std::unique_lock<std::mutex> lock(mutex_);
            changed_.wait(lock, [this] { return stop_ || next_.valid(); });
            if (stop_) return;
            auto action = std::move(next_);
            lock.unlock();
            action();
        }
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    std::packaged_task<void()> next_;
    bool stop_ = false;
    std::thread thread_;
};

typed::Plan compile_case(const metadata::Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    if (metadata::resolve_method(image, "ThreadVectors", name, "i32(i32)", method))
        throw std::runtime_error(std::string("missing ") + name);
    return typed::compile(image, *method);
}

using Plans = std::map<std::string, typed::Plan>;

// Mutate copies of already bound plans. A stale projection or argument tag
// must fail re-verification even when the stack width would be identical.
void check_closed_shapes(const metadata::Image& image, const Plans& plans) {
    typed::Module module(image);
    const auto reject = [&](const char* method, std::string_view name, bool tag, std::string_view reason) {
        auto plan = plans.at(method);
        unsigned changes = 0;
        for (auto& entry : plan.fields) {
            auto& field = entry.second;
            if (!field.owner_instance) continue;
            const auto row = field.definition & 0xffffffu;
            if (module.tables.string(module.tables.get(4, row, 1)) != name) continue;
            if (tag) {
                auto& owner = plan.closed_owners.at(field.owner_instance).identity;
                owner.at(2) |= static_cast<uint32_t>(metadata::ElementType::U4);
            } else {
                field.type = {field.type.kind == typed::Kind::Array ? typed::Kind::ObjectArray : typed::Kind::Array};
            }
            ++changes;
        }
        if (changes != 1) throw std::runtime_error("unexpected number of projected fields");
        try {
            typed::verify(module, plan, plan.methods.at(plan.entry));
        } catch (const ir::Error& error) {
            if (error.status == 3 && error.reason == reason) return;
            throw;
        }
        throw std::runtime_error(std::string("accepted invalid static projection in ") + method);
    };
    reject("Words", "Items", false, "closed vector element mismatch");
    reject("Words", "Items", true, "closed vector element mismatch");
    reject("Export", "Shared", false, "closed vector element mismatch");
    reject("Imported", "Saved", false, "closed reference argument mismatch");
}

void check_mark_addresses(const metadata::Image& image, const Plans& plans) {
    const auto& set = plans.at("SetMark");
    const auto& frozen = plans.at("FrozenMark");
    const auto& entry = set.methods.at(set.entry);
    const auto store = entry.method->il_offset;
    const auto load = frozen.methods.at(frozen.entry).method->il_offset;
    const auto& bytes = image.bytes;
    if (bytes.at(store) != 0x7f || bytes.at(store + 5) != 0x7f || bytes.at(store + 11) != 0x28 ||
        bytes.at(load) != 0x7f || bytes.at(load + 5) != 0x7f)
        throw std::runtime_error("unexpected managed address IL");

    // Change only one ldsflda operand. Neither equal stack widths nor a
    // matching element on an initonly field permit these out arguments.
    const auto reject = [&](size_t destination, size_t source, std::string_view reason) {
        auto changed = bytes;
        for (size_t i = 1; i <= 4; ++i) changed.at(destination + i) = bytes.at(source + i);
        const auto invalid = metadata::parse_image(changed.data(), changed.size());
        try {
            (void)compile_case(invalid, "SetMark");
        } catch (const ir::Error& error) {
            if (error.status == 3 && error.token == entry.method->token && error.il_offset == 11 &&
                error.reason == reason) return;
            throw;
        }
        throw std::runtime_error("accepted invalid closed field borrow");
    };
    reject(store, store + 5, "operand type mismatch");
    reject(store + 5, store, "operand type mismatch");
    reject(store, load, "readonly managed reference argument");
    reject(store + 5, load + 5, "readonly managed reference argument");

    // Remove conv.u2 in ResetMark. The indirect store itself must truncate.
    auto changed = bytes;
    unsigned conversions = 0;
    for (const auto& method : set.methods) {
        const auto& function = method.second;
        if (function.method->name != "ResetMark") continue;
        for (const auto& ins : function.code) {
            if (ins.op != 0xd1) continue;
            changed.at(function.method->il_offset + ins.il) = 0;
            ++conversions;
        }
    }
    if (conversions != 1) throw std::runtime_error("unexpected Char conversion count");
    const auto narrowed = metadata::parse_image(changed.data(), changed.size());
    const auto plan = compile_case(narrowed, "SetMark");
    typed::StaticState state;
    int32_t input = -1;
    if (typed::execute(plan, &input, 1, 100000, 64, &state) != 131071)
        throw std::runtime_error("negative Char store");
    input = 65536;
    if (typed::execute(plan, &input, 1, 100000, 64, &state) != 0)
        throw std::runtime_error("overflowing Char store");
}

void check_narrow_borrows(const metadata::Image& image, const Plans& plans) {
    const auto reject = [&](const char* name, const std::vector<uint8_t>& bytes, std::string_view reason) {
        const auto invalid = metadata::parse_image(bytes.data(), bytes.size());
        try {
            (void)compile_case(invalid, name);
        } catch (const ir::Error& error) {
            if (error.status == 3 && error.reason == reason) return;
            throw;
        }
        throw std::runtime_error("accepted mismatched integer address");
    };

    // Replace either operand with the other signedness at the same width.
    for (const auto* name : {"BumpBytes", "PutWords"}) {
        const auto& plan = plans.at(name);
        const auto start = plan.methods.at(plan.entry).method->il_offset;
        const auto next = start + (std::string_view(name) == "BumpBytes" ? 6 : 5);
        if (image.bytes.at(start) != 0x7f || image.bytes.at(next) != 0x7f)
            throw std::runtime_error("unexpected integer address IL");
        for (const auto dest : {start, next}) {
            const auto source = dest == start ? next : start;
            auto changed = image.bytes;
            for (size_t i = 1; i <= 4; ++i) changed.at(dest + i) = image.bytes.at(source + i);
            reject(name, changed, "operand type mismatch");
        }
    }

    // Check the load opcode independently of the signature. Drop explicit
    // conversions in the valid copy and inspect storage before another load.
    const auto check = [&](const char* name, const char* reader, const char* writer, uint8_t tag,
                           int32_t unsigned_value, int32_t expected) {
        auto stripped = image.bytes;
        uint32_t conversions = 0;
        uint32_t loads = 0;
        for (const auto& method : plans.at(name).methods) {
            const auto& function = method.second;
            const auto offset = function.method->il_offset;
            for (const auto& ins : function.code) {
                if (function.method->name == reader && ins.op >= 0x46 && ins.op <= 0x49) {
                    const auto bit = 1u << (ins.op - 0x46);
                    if (loads & bit) continue;
                    auto changed = image.bytes;
                    changed.at(offset + ins.il) ^= 1;
                    reject(name, changed, "invalid narrow integer address");
                    loads |= bit;
                }
                if (function.method->name == writer &&
                    (ins.op == 0x67 || ins.op == 0x68 || ins.op == 0xd1 || ins.op == 0xd2)) {
                    stripped.at(offset + ins.il) = 0;
                    ++conversions;
                }
            }
        }
        if (conversions != 2 || loads != (tag == 4 ? 3u : 12u))
            throw std::runtime_error("unexpected narrow load or conversion");
        const auto narrowed = metadata::parse_image(stripped.data(), stripped.size());
        const auto plan = compile_case(narrowed, name);
        typed::StaticState state;
        int32_t input = 131071;
        if (typed::execute(plan, &input, 1, 100000, 64, &state) != expected)
            throw std::runtime_error("incorrect indirect read");
        unsigned slots = 0;
        for (const auto& entry : plan.fields) {
            const auto& field = entry.second;
            if (!field.owner_instance || field.read_only) continue;
            auto key = plan.closed_owners.at(field.owner_instance).identity;
            key.push_back(field.definition);
            const auto value = field.storage_element == tag ? -1 : unsigned_value;
            if (state.integers.at(state.closed_keys.at(key)) != value)
                throw std::runtime_error("incorrect narrow static storage");
            ++slots;
        }
        if (slots != 2) throw std::runtime_error("missing narrow static slots");
    };
    check("BumpBytes", "ShiftBytes", "ShiftBytes", 4, 255, -745);
    check("PutWords", "InspectWords", "ResetWords", 6, 65535, 55535);
}

struct Row {
    unsigned image;
    std::string name;
    int32_t input;
    int32_t expected;
    int32_t status;
};

using Trace = std::array<std::vector<Row>, 25>;

void replay(const Trace& trace, const Plans& plans) {
    std::array<typed::StaticState, 2> states;
    const auto invoke = [&](unsigned id, const char* name, int32_t x) {
        return typed::execute(plans.at(name), &x, 1, 100000, 64, &states.at(id));
    };
    if (plans.at("Shared").reference_statics || !plans.at("LiveBytes").reference_statics)
        throw std::runtime_error("expected separate scalar and collection entry plans");
    const auto live = [&](unsigned id) { return invoke(id, "LiveBytes", 0); };
    const auto counts = [&](unsigned id) {
        const auto& state = states.at(id);
        return std::array<size_t, 3>{state.closed_keys.size(), state.integers.size(), state.wide_bits.size()};
    };
    std::array<int32_t, 2> totals{};
    unsigned rows = 0, faults = 0;
    const auto step = [&](unsigned phase) {
        for (const auto& row : trace.at(phase)) {
            ++rows;
            try {
                const auto result = invoke(row.image, row.name.c_str(), row.input);
                if (row.status || result != row.expected)
                    throw std::runtime_error("phase " + std::to_string(phase) + " image " +
                        std::to_string(row.image) + " " + row.name + " expected " +
                        std::to_string(row.expected) + " got " + std::to_string(result));
                if (row.name == "Shared") totals.at(row.image) = result;
            } catch (const ir::Error& error) {
                if (row.status != 6 || error.status != 6 || row.name != "Fault" ||
                    std::string_view(error.reason) != "System.DivideByZeroException") throw;
                ++faults;
            }
        }
    };
    const auto expect_bytes = [&](unsigned phase, int32_t first, int32_t second) {
        const auto a = live(0);
        const auto b = live(1);
        if (a != first || b != second)
            throw std::runtime_error("phase " + std::to_string(phase) + " live bytes " +
                std::to_string(a) + "," + std::to_string(b) + " expected " +
                std::to_string(first) + "," + std::to_string(second));
    };
    expect_bytes(0, 0, 0);
    step(0);
    const auto base = live(0);
    if (base <= 0 || base != live(1) || counts(0) != counts(1))
        throw std::runtime_error("unbalanced initial image states");
    const auto initial = counts(0);
    int32_t graph = 0;
    {
        Worker first;
        first.run([&] { step(1); });
        graph = live(0) - base;
        if (graph <= 0 || graph >= base) throw std::runtime_error("missing vector graph or standalone array");
        step(2);
        expect_bytes(2, base + graph, base + graph);
        {
            Worker second;
            second.run([&] { step(3); });
            expect_bytes(3, base + 2 * graph, base + 2 * graph);
        }
        first.run([&] { step(4); });
        expect_bytes(4, base + graph, base + 2 * graph);
    }
    step(5);
    expect_bytes(5, base + graph, base);
    step(6);
    expect_bytes(6, base, base);
    for (unsigned phase = 7; phase < 23; ++phase) {
        {
            Worker worker;
            worker.run([&] { step(phase); });
            expect_bytes(phase, 2 * base, 2 * base);
        }
        // Reclaim with a plan that never accesses a reference itself. Only
        // after checking the key tables do we execute the standalone GC entry.
        for (unsigned i = 0; i < 2; ++i) {
            if (invoke(i, "Shared", 0) != totals[i] || counts(i) != initial)
                throw std::runtime_error("scalar re-entry retained exited worker slots");
        }
        expect_bytes(phase, base, base);
    }
    step(23);
    expect_bytes(23, 0, base);
    step(24);
    expect_bytes(24, 0, 0);
    if (rows != 368 || faults != 1) throw std::runtime_error("incomplete vector replay");
    std::cout << "VectorStatics images=2 phases=25 workers=18 rows=" << rows << " faults=" << faults << '\n';
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 3) return 1;
    std::ifstream input(argv[1], std::ios::binary);
    std::ifstream stream(argv[2]);
    if (!input || !stream) return 1;
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (bytes.empty() || bytes.size() > UINT32_MAX) return 1;
    replay_vector_owners(bytes.data(), static_cast<uint32_t>(bytes.size()), argv[2]);
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    Trace trace;
    Plans plans;
    plans.emplace("LiveBytes", compile_case(image, "LiveBytes"));
    unsigned phase;
    while (stream >> phase) {
        Row row{};
        if (phase >= trace.size() || !(stream >> row.image >> row.name >> row.input >> row.expected >> row.status) ||
            row.image >= 2 || (row.status != 0 && row.status != 6)) return 1;
        if (!plans.count(row.name)) plans.emplace(row.name, compile_case(image, row.name.c_str()));
        trace[phase].push_back(std::move(row));
    }
    if (!stream.eof() || plans.size() != 17) return 1;
    constexpr size_t first_counts[] = {56, 15, 5, 9, 7, 6, 2};
    for (unsigned i = 0; i < trace.size(); ++i) {
        const auto expected = i < 7 ? first_counts[i] : i < 23 ? 16u : i == 23 ? 8u : 4u;
        if (trace[i].size() != expected) throw std::runtime_error("unexpected vector phase size");
    }
    check_mark_addresses(image, plans);
    check_narrow_borrows(image, plans);
    replay(trace, plans);
    check_closed_shapes(image, plans);
    std::cout << "StaticVectorChecks mutated_plans=4 scalar_reentries=32 rejected_borrows=4 char_stores=2"
                 " narrow_rejects=8 narrow_stores=4\n";
} catch (const novaclr::ir::Error& error) {
    std::cerr << "status=" << error.status << " token=" << std::hex << error.token <<
        " IL=" << error.il_offset << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "metadata=" << error.status << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
