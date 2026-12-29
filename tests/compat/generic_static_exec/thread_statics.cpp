// Stream the same image through joined workers. No concurrent mutation of
// StaticState and no cross-thread use of the public owner-bound context.
#include "metadata/image.h"
#include "vm/typed/plan.h"
#include "novaclr.h"

#include <array>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

struct Step {
    std::string name;
    int32_t input;
    int32_t expected;
};

constexpr size_t workers = 96;
using Groups = std::array<std::vector<Step>, workers + 5>;
using Plans = std::map<std::string, typed::Plan>;

typed::Plan compile_case(const metadata::Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    if (metadata::resolve_method(image, "StaticCases", name, "i32(i32)", method))
        throw std::runtime_error(std::string("missing ") + name);
    return typed::compile(image, *method);
}

// A shared MemberRef is projected from !0 in the property getter and
// from !!0 in ReadStamp<T>. The paired fields have the same stack type.
void check_static_binding(const metadata::Image& image, const char* entry, std::string_view reader,
                          uint8_t tag, bool read_only) {
    const typed::Module module(image);
    auto plan = compile_case(image, entry);
    uint32_t first = 0;
    unsigned checks = 0;
    for (auto& method : plan.methods) {
        auto& function = method.second;
        if (function.method->name != reader) continue;
        for (auto& ins : function.code) {
            if (ins.op != 0x7e) continue;
            const auto refused = [&](const char* reason) {
                try {
                    typed::verify(module, plan, function);
                } catch (const ir::Error& error) {
                    if (error.status != 3) throw;
                    ++checks;
                    return;
                }
                throw std::runtime_error(reason);
            };
            const auto token = ins.operand;
            auto& field = plan.fields.at(token);
            if (field.read_only != read_only || field.storage_element != tag || !field.owner_instance)
                throw std::runtime_error("unexpected closed field shape");
            typed::verify(module, plan, function);
            if (first) {
                const auto& peer = plan.fields.at(first);
                if (peer.definition != field.definition || peer.owner_instance == field.owner_instance)
                    throw std::runtime_error("expected distinct closed owners");
                ins.operand = first;
                refused("accepted field of another closed owner");
                ins.operand = token;
                const auto& owner = plan.closed_owners.at(field.owner_instance);
                const auto& other = plan.closed_owners.at(peer.owner_instance);
                auto& init = plan.methods.at(owner.initializer);
                const auto original = init.declaring_arguments;
                init.declaring_arguments = plan.methods.at(other.initializer).declaring_arguments;
                refused("accepted initializer of another closed owner");
                init.declaring_arguments = original;
                field.storage_element = tag == 7 ? 8 : 7;
                refused("accepted wrong storage tag");
                field.storage_element = tag;
            } else {
                first = token;
            }
            field.read_only = !read_only;
            refused("accepted modified initonly flag");
            field.read_only = read_only;
            typed::verify(module, plan, function);
        }
    }
    if (checks != 5) throw std::runtime_error("missing closed static refusal");
}

void check_small_statics(const metadata::Image& image) {
    // Redirect a real stsfld outside .cctor to the initonly byte field,
    // then check that taking a narrow field address cannot grant Int32&.
    const auto plan = compile_case(image, "SeedBytes");
    const auto saved = compile_case(image, "SavedBytes");
    const auto store = plan.methods.at(plan.entry).method->il_offset;
    const auto load = saved.methods.at(saved.entry).method->il_offset;
    const auto& bytes = image.bytes;
    if (bytes.at(store + 2) != 0x80 || bytes.at(load) != 0x7e)
        throw std::runtime_error("unexpected byte field IL");
    const auto reject_image = [](const std::vector<uint8_t>& input, const char* name, int status, uint32_t il,
                                 std::string_view reason) {
        const auto invalid = metadata::parse_image(input.data(), input.size());
        try {
            (void)compile_case(invalid, name);
        } catch (const ir::Error& error) {
            if (error.status == status && error.il_offset == il && error.reason == reason) return;
            throw;
        }
        throw std::runtime_error("accepted invalid closed byte field access");
    };
    auto changed = bytes;
    for (size_t i = 0; i < 4; ++i) changed.at(store + 3 + i) = bytes.at(load + 1 + i);
    reject_image(changed, "SeedBytes", 3, 2, "store to readonly field");
    // Both .cctor specializations share the same MethodDef. Hardwiring the
    // byte owner leaves one valid store and one illegal store from sbyte.
    const auto& first = saved.methods.at(saved.entry).code.front();
    const auto owner = saved.fields.at(first.operand).owner_instance;
    const auto& init = saved.methods.at(saved.closed_owners.at(owner).initializer);
    const auto start = init.method->il_offset;
    if (bytes.at(start) != 0x7e || bytes.at(start + 5) != 0x80)
        throw std::runtime_error("unexpected initonly field IL");
    changed = bytes;
    for (size_t i = 0; i < 4; ++i) changed.at(start + 6 + i) = bytes.at(load + 1 + i);
    reject_image(changed, "SeedBytes", 3, 5, "store to readonly field");
    changed = bytes;
    changed.at(load) = 0x7f;
    if (changed.at(load + 5) != 0x20) throw std::runtime_error("missing byte scale");
    changed.at(load + 5) = 0x4a; // ldind.i4 cannot read a Byte&.
    for (size_t i = 6; i < 10; ++i) changed.at(load + i) = 0;
    reject_image(changed, "SavedBytes", 3, 5, "operand type mismatch");

    // Remove only the two explicit conversions. stsfld itself must still
    // truncate both I4 inputs and the signed load must extend from Int8.
    changed = bytes;
    if (changed.at(store + 1) != 0xd2 || changed.at(store + 8) != 0x67)
        throw std::runtime_error("missing byte conversions");
    changed.at(store + 1) = changed.at(store + 8) = 0;
    const auto direct = metadata::parse_image(changed.data(), changed.size());
    typed::StaticState state;
    const auto seed = compile_case(direct, "SeedBytes");
    const auto invoke = [&](const typed::Plan& entry, int32_t input) {
        return typed::execute(entry, &input, 1, 100000, 64, &state);
    };
    if (invoke(seed, 255) != 327722770 || invoke(seed, -128) != 327722770 ||
        invoke(compile_case(direct, "CurrentBytes"), 0) != -127872 ||
        invoke(compile_case(direct, "SavedBytes"), 0) != 254999)
        throw std::runtime_error("incorrect direct byte static storage");
}

// No public API changes the per-image slot budget. Fill the remaining keys
// without fabricating any additional field definitions or running 65k threads.
void check_limit(const Plans& plans) {
    typed::StaticState state;
    const auto invoke = [&](const char* name, int32_t value) {
        return typed::execute(plans.at(name), &value, 1, 100000, 64, &state);
    };
    if (invoke("LocalPlain", 21) != 21) throw std::runtime_error("missing initial thread value");
    for (uint32_t i = 0; state.closed_keys.size() < 65536; ++i)
        state.closed_keys.emplace(std::vector<uint64_t>{0, i}, 0xff000001u + i);
    bool refused = false;
    try {
        (void)invoke("LocalIntItem", 7);
    } catch (const ir::Error& error) {
        if (error.status != 7 || std::string_view(error.reason) != "closed static storage limit") throw;
        refused = true;
    }
    if (!refused) throw std::runtime_error("missing scalar slot limit");
    refused = false;
    try {
        (void)invoke("ReadLocalRefs", 0);
    } catch (const ir::Error& error) {
        if (error.status != 7 || std::string_view(error.reason) != "closed static storage limit") throw;
        refused = true;
    }
    if (!refused || state.closed_keys.size() != 65536 || invoke("LocalPlain", 1) != 22 ||
        invoke("LocalShared", 9) != 9) throw std::runtime_error("thread static limit or recovery");
}

template<class F>
void joined(F work) {
    std::exception_ptr failure;
    std::thread worker([&] {
        try { work(); } catch (...) { failure = std::current_exception(); }
    });
    worker.join();
    if (failure) std::rethrow_exception(failure);
}

// The internal state can be handed off with exclusive access. Public ABI v1
// must still reject the same operation even if the owner is waiting for us.
void check_public_owner(const std::vector<unsigned char>& bytes) {
    uint64_t context = 0;
    if (novaclr_create(NOVACLR_ABI_V1, &context) != 0 || !context)
        throw std::runtime_error("failed to create owner context");
    try {
        uint64_t assembly = 0, put = 0, get = 0;
        if (novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly) ||
            novaclr_resolve(context, assembly, "StaticCases", "PutLocal", "i32(i32)", &put) ||
            novaclr_resolve(context, assembly, "StaticCases", "GetLocal", "i32(i32)", &get))
            throw std::runtime_error("missing owner methods");
        const auto expect = [&](uint64_t method, int32_t x, int32_t value) {
            int32_t output = 0;
            if (novaclr_invoke_i32(context, method, &x, 1, &output) || output != value)
                throw std::runtime_error("owner field lost or inherited");
        };
        expect(get, 1, -1);
        expect(put, 1, 102);
        joined([&] {
            const int32_t args[] = {11, 2};
            constexpr int32_t sentinel = 0x34567812;
            int32_t results[] = {sentinel, sentinel};
            uint64_t method = UINT64_MAX;
            if (novaclr_resolve(context, assembly, "StaticCases", "GetLocal", "i32(i32)", &method) != 8 ||
                method != UINT64_MAX || novaclr_invoke_i32(context, put, args, 1, results) != 8 ||
                results[0] != sentinel || novaclr_invoke_i32_batch(context, put, args, 1, 2, results) != 8 ||
                results[0] != sentinel || results[1] != sentinel || novaclr_destroy(context) != 8)
                throw std::runtime_error("public owner check or output protection");
        });
        expect(get, 1, 102);
        expect(get, 0, -1);
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    if (novaclr_destroy(context) != 0) throw std::runtime_error("failed to release owner context");
}

// Threads are alive together, but execute on the image one at a time. Only
// the shared field transfers a reference. Each node pair forms a cycle.
void check_lifetimes(const metadata::Image& image, const char* path) {
    std::ifstream trace(path);
    if (!trace) throw std::runtime_error("missing lifetime trace");
    const auto collect = compile_case(image, "LocalBytes");
    Plans plans;
    typed::StaticState state;
    const auto invoke = [&](const typed::Plan& plan, int32_t x) {
        return typed::execute(plan, &x, 1, 100000, 64, &state);
    };
    const auto empty = invoke(collect, 0);
    const auto bytes = [&] { return invoke(collect, 0) - empty; };
    constexpr size_t counts[] = {5, 4, 4, 4, 4, 2, 4, 2, 4, 4};
    constexpr size_t keys[] = {3, 5, 7, 5, 3, 4, 3, 9, 15, 9};
    constexpr int32_t cycles[] = {2, 3, 4, 4, 2, 3, 0};
    int32_t unit = 0;
    const auto replay_phase = [&](unsigned phase) {
        for (size_t i = 0; i < counts[phase]; ++i) {
            unsigned group;
            Step row{};
            int32_t status;
            if (!(trace >> group >> row.name >> row.input >> row.expected >> status) || group != phase ||
                status != (phase == 5 && i == 1 ? 6 : 0))
                throw std::runtime_error("incomplete lifetime trace");
            if (!plans.count(row.name)) plans.emplace(row.name, compile_case(image, row.name.c_str()));
            try {
                const auto actual = invoke(plans.at(row.name), row.input);
                if (status || actual != row.expected)
                    throw std::runtime_error("unexpected lifetime result in " + row.name);
            } catch (const ir::Error& error) {
                if (status != 6 || error.status != status ||
                    std::string_view(error.reason) != "System.DivideByZeroException") throw;
            }
        }
        const auto live = bytes();
        if (!phase) unit = live / cycles[0];
        if (unit <= 0 || (phase < 7 && live != unit * cycles[phase]) || state.closed_keys.size() != keys[phase])
            throw std::runtime_error("lifetime phase=" + std::to_string(phase) +
                " live=" + std::to_string(live) + " keys=" + std::to_string(state.closed_keys.size()));
    };
    replay_phase(0);
    joined([&] {
        replay_phase(1);
        joined([&] { replay_phase(2); });
        replay_phase(3);
    });
    // The inner thread's unaliased cycle is gone. The outer one's exported
    // cycle survives until the main thread imports and eventually clears it.
    if (bytes() != 3 * unit) throw std::runtime_error("shared cycle lifetime after worker exit");
    replay_phase(4);
    joined([&] { replay_phase(5); });
    if (bytes() != 2 * unit) throw std::runtime_error("cycle retained after faulting worker exit");
    replay_phase(6);
    replay_phase(7);
    const auto main = bytes();
    joined([&] {
        replay_phase(8);
        if (bytes() <= main) throw std::runtime_error("missing worker array or delegate target");
    });
    if (main <= 0 || bytes() != main) throw std::runtime_error("retained worker array or delegate target");
    replay_phase(9);
    if (bytes() != 0) throw std::runtime_error("last indirect roots still live");
    trace >> std::ws;
    if (!trace.eof() || plans.size() != 7) throw std::runtime_error("unexpected lifetime rows");
}

// The innermost worker exits while two other threads are still alive.
// A single free slot must suffice again after the owner has exited.
void check_handoffs(const Plans& plans) {
    typed::StaticState state;
    const auto expect = [&](const char* name, int32_t delta, int32_t value) {
        if (typed::execute(plans.at(name), &delta, 1, 100000, 64, &state) != value)
            throw std::runtime_error(std::string("lost live thread value in ") + name);
    };
    expect("LocalPlain", 21, 21);
    joined([&] {
        expect("LocalPlain", 17, 17);
        joined([&] {
            expect("LocalLongItem", -19, -19);
            expect("LocalPlain", 9, 9);
        });
        expect("LocalPlain", 2, 19);
        if (state.closed_keys.size() != 2 || !state.wide_bits.empty())
            throw std::runtime_error("exited inner worker retained slots");
    });
    expect("LocalPlain", 1, 22);
    if (state.closed_keys.size() != 1 || state.integers.size() != 1)
        throw std::runtime_error("exited outer worker retained slots");
    // Preload a fresh key space, not one that has already recycled IDs.
    state = typed::StaticState{};
    expect("LocalPlain", 21, 21);
    for (uint32_t i = 0; state.closed_keys.size() < 65535; ++i)
        state.closed_keys.emplace(std::vector<uint64_t>{0, i}, 0xff000001u + i);
    joined([&] {
        expect("LocalLongItem", -11, -11);
        int32_t zero = 0;
        try {
            (void)typed::execute(plans.at("LocalIntItem"), &zero, 1, 100000, 64, &state);
        } catch (const ir::Error& error) {
            if (error.status != 7) throw;
            return;
        }
        throw std::runtime_error("expected full thread slot budget");
    });
    expect("LocalIntItem", 3, 3);
    expect("LocalPlain", 2, 23);
    if (state.closed_keys.size() != 65536 || !state.wide_bits.empty())
        throw std::runtime_error("failed to reuse the last thread slot");
}

// A worker can leave holes ahead of live shared keys. A scalar-only entry
// must use the image's recycled IDs even when it executes on a local heap.
void check_mixed_slots(const metadata::Image& image, const Plans& plans) {
    const auto word = compile_case(image, "Word");
    const auto write = compile_case(image, "WriteCell");
    const auto read = compile_case(image, "ReadCell");
    const auto collect = compile_case(image, "ClearRoots");
    const auto& local = plans.at("LocalPlain");
    typed::StaticState first, second;
    const auto expect = [](const typed::Plan& plan, typed::StaticState& state, int32_t x, int32_t value) {
        if (typed::execute(plan, &x, 1, 100000, 64, &state) != value)
            throw std::runtime_error("static value changed across image or collection");
    };
    expect(local, second, 31, 31);
    joined([&] {
        expect(local, first, 17, 17);
        expect(word, first, 0, 100);
        expect(local, second, 11, 11);
        expect(collect, second, 9, 9);
        expect(local, second, 0, 11);
    });
    expect(write, first, 53, 53);
    expect(read, first, 0, 53);
    expect(word, first, 0, 100);
    std::set<uint32_t> ids;
    for (const auto& slot : first.closed_keys)
        if (!ids.insert(slot.second).second) throw std::runtime_error("reused a live slot ID");
    expect(local, first, 21, 21);
    expect(collect, first, 1, 1);
    expect(local, first, 0, 21);
    expect(local, second, 0, 31);
}

// This measures the image heap after an explicit collection, not process
// memory. An array may still be reachable through a shared static alias.
void check_root_bytes(const metadata::Image& image, const Plans& plans) {
    const auto plan = compile_case(image, "LocalBytes");
    typed::StaticState state;
    const auto bytes = [&](int32_t action) {
        return typed::execute(plan, &action, 1, 100000, 64, &state);
    };
    const auto empty = bytes(0);
    joined([&] {
        const int32_t value = 8;
        if (typed::execute(plans.at("SetLocalRefs"), &value, 1, 100000, 64, &state) != value ||
            bytes(0) - empty <= 4 * value)
            throw std::runtime_error("missing object graph or closed field root");
    });
    if (bytes(0) != empty) throw std::runtime_error("exited worker retained an object graph");
    const auto main = bytes(64);
    if (main - empty < 256) throw std::runtime_error("missing charge for live array");
    constexpr int32_t length = 256 * 1024;
    for (int i = 0; i < 4; ++i) {
        joined([&] {
            const auto worker = bytes(length);
            if (worker - main < length * 4 || bytes(0) != worker)
                throw std::runtime_error("missing worker array during collection");
        });
        if (bytes(0) != main) throw std::runtime_error("exited worker retained a reference root");
    }
    int32_t shared = 0;
    joined([&] {
        shared = bytes(length);
        if (bytes(-2) != shared) throw std::runtime_error("double charge for shared array");
    });
    if (bytes(0) != shared || bytes(-3) != main || bytes(-1) != empty)
        throw std::runtime_error("incorrect shared or cleared root lifetime");

    // Collection reduces live bytes, but it does not replenish the image's
    // cumulative allocation budget. Use a fresh image to isolate that limit.
    state = typed::StaticState{};
    for (int i = 0; i < 16; ++i) {
        try {
            joined([&] { (void)bytes(length); });
        } catch (const ir::Error& error) {
            if (i == 0 || error.status != 7 ||
                std::string_view(error.reason) != "typed invocation storage budget exhausted") throw;
            if (bytes(0) != empty) throw std::runtime_error("worker root retained after storage refusal");
            return;
        }
        if (bytes(0) != empty) throw std::runtime_error("worker root retained between allocations");
    }
    throw std::runtime_error("lost image allocation limit");
}

void replay(const Plans& plans, const Groups& groups) {
    typed::StaticState state;
    const auto counts = [&]() {
        return std::array<size_t, 3>{state.closed_keys.size(), state.integers.size(), state.wide_bits.size()};
    };
    std::array<size_t, 3> initial{};
    for (size_t group = 0; group < groups.size(); ++group) {
        const auto invoke = [&]() {
            for (const auto& step : groups[group]) {
                const auto actual = typed::execute(plans.at(step.name), &step.input, 1, 100000, 64, &state);
                if (actual != step.expected) {
                    throw std::runtime_error("group=" + std::to_string(group) + " " + step.name +
                        " expected=" + std::to_string(step.expected) + " actual=" + std::to_string(actual));
                }
            }
        };
        if (group == 0 || group == 3 || group + 1 == groups.size()) invoke();
        else joined(invoke);
        if (group == 3) initial = counts();
        if (group > 3 && group + 1 < groups.size() && groups[group].size() != 10)
            throw std::runtime_error("incomplete worker trace");
    }
    if (counts() != initial) {
        throw std::runtime_error("slots grew from " + std::to_string(initial[0]) + " to " +
                                 std::to_string(state.closed_keys.size()) + " after worker exit");
    }
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc != 4) return 1;
    std::ifstream file(argv[1], std::ios::binary);
    std::ifstream trace(argv[2]);
    if (!file || !trace) return 1;
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
    Plans plans;
    Groups groups;
    unsigned group = 0;
    while (trace >> group) {
        Step row{};
        if (group >= groups.size() || !(trace >> row.name >> row.input >> row.expected)) return 1;
        if (!plans.count(row.name)) plans.emplace(row.name, compile_case(image, row.name.c_str()));
        groups[group].push_back(row);
    }
    if (!trace.eof() || plans.size() != 12 || groups[0].size() != 8 || groups[1].size() != 10 ||
        groups[2].size() != 8 || groups[3].size() != 10 || groups.back().size() != 7) return 1;
    replay(plans, groups);
    replay(plans, groups);
    check_static_binding(image, "Both", "get_Current", 8, false);
    check_static_binding(image, "SeedBytes", "ReadStamp", 7, true);
    check_small_statics(image);
    check_limit(plans);
    check_handoffs(plans);
    check_mixed_slots(image, plans);
    check_root_bytes(image, plans);
    check_lifetimes(image, argv[3]);
    check_public_owner(bytes);
    joined([&] { check_public_owner(bytes); });
    std::cout << "ThreadStatics methods=12 states=2 threads_per_state=99 rows_per_state=1003 budget_refusals=4\n";
    std::cout << "StaticReferences phases=10 rows=37 workers=4 faults=1 owners=2 wrong_thread_refusals=8\n";
} catch (const novaclr::ir::Error& e) {
    std::cerr << "ThreadStatics status=" << e.status << " " << e.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << "ThreadStatics metadata=" << e.status << " " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
