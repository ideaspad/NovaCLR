#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

#include <cstdint>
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

metadata::Image load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

const metadata::Method& method(const metadata::Image& image, const char* name) {
    const metadata::Method* result = nullptr;
    if (metadata::resolve_method(image, "Guest", name, "i32(i32)", result))
        throw std::runtime_error("missing Guest method");
    return *result;
}

template<class Action>
void reject(Action action, int status, std::string_view reason = {}) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && (reason.empty() || error.reason == reason)) return;
        throw;
    }
    throw std::runtime_error("accepted incorrect imported static binding");
}

// ABI v1 stays owner-bound. Hand the internal image states to one thread at
// a time, including a nested worker while its parent still owns live slots.
template<class F>
void joined(F work) {
    std::exception_ptr failure;
    std::thread worker([&] {
        try { work(); } catch (...) { failure = std::current_exception(); }
    });
    worker.join();
    if (failure) std::rethrow_exception(failure);
}

void threads(const metadata::Image& store, const metadata::Image& guest, const char* path) {
    typed::ModuleIndex index;
    typed::StaticState caller, target;
    const auto generation = index.managed({&store, &guest});
    typed::StaticImages bindings{generation.get(), {{&store, &target}}};
    std::map<const metadata::Method*, typed::Plan> plans;
    std::ifstream trace(path);
    constexpr size_t counts[] = {5, 7, 10, 5, 7, 6, 19, 30, 20, 18, 28};
    constexpr size_t slots[] = {1, 4, 10, 6, 5, 10, 5, 11, 17, 11, 11};
    constexpr size_t wide[] = {0, 0, 0, 0, 0, 0, 4, 12, 16, 12, 12};
    std::set<uint32_t> owners;
    const auto replay = [&](size_t phase) {
        for (size_t i = 0; i < counts[phase]; ++i) {
            unsigned client;
            std::string name;
            int32_t input, expected;
            if (!(trace >> client >> name >> input >> expected) || client > 1)
                throw std::runtime_error("incomplete thread trace");
            const auto& image = client ? guest : store;
            const metadata::Method* entry = nullptr;
            if (metadata::resolve_method(image, client ? "Guest" : "Shared.Home", name.c_str(), "i32(i32)", entry))
                throw std::runtime_error("missing thread method " + name);
            if (!plans.count(entry)) plans.emplace(entry, index.compile(image, *entry, {&store, &guest}));
            const auto& plan = plans.at(entry);
            const auto value = client ? typed::execute_with_images(plan, &input, 1, 10000, 32, caller, bindings)
                                      : typed::execute(plan, &input, 1, 10000, 32, &target);
            if (value != expected)
                throw std::runtime_error(name + " expected " + std::to_string(expected) + " got " +
                                         std::to_string(value));
        }

        size_t locals = 0;
        std::set<uint32_t> ids;
        for (const auto& key : target.closed_keys) {
            if (!ids.insert(key.second).second) throw std::runtime_error("aliased imported slot IDs");
            const auto thread = static_cast<uint32_t>(key.first.back() >> 32);
            if (thread) {
                ++locals;
                owners.insert(thread);
            }
        }
        if (target.wide_bits.size() != wide[phase] || !caller.wide_bits.empty())
            throw std::runtime_error("wrong wide slot count at phase " + std::to_string(phase));
        for (const auto& value : target.wide_bits)
            if (!ids.count(value.first) || target.integers.count(value.first))
                throw std::runtime_error("orphaned or aliased wide slot");
        if (locals != slots[phase] || !caller.closed_keys.empty() || !caller.integers.empty())
            throw std::runtime_error("thread slot ownership at phase " + std::to_string(phase) +
                                     " slots " + std::to_string(locals));
    };

    replay(0);
    joined([&] {
        replay(1);
        joined([&] { replay(2); });
        replay(3);
    });
    replay(4);
    joined([&] { replay(5); });
    replay(6);
    joined([&] {
        replay(7);
        joined([&] { replay(8); });
        replay(9);
    });
    replay(10);
    if (!(trace >> std::ws).eof() || owners.size() != 6 || target.initializers.size() != 11 ||
        target.failures.size() != 1)
        throw std::runtime_error("wrong owner or shared initialization lifetime");

    // A new registration of identical bytes must not inherit the old heap.
    const auto copy = metadata::parse_image(store.bytes.data(), store.bytes.size());
    typed::ModuleIndex next;
    const auto read = next.compile(guest, method(guest, "ThreadValue"), {&copy, &guest});
    typed::StaticImages wrong{read.dependencies.get(), {{&copy, &target}}};
    const int32_t zero = 0;
    reject([&] { (void)typed::execute_with_images(read, &zero, 1, 10000, 32, caller, wrong); },
           3, "mismatched imported static image");

    // An ordinary readonly field can be the first trigger of a .cctor which
    // owns thread slots, even when its caller has no ThreadStatic operand.
    typed::StaticState fresh;
    bindings.states.at(&store) = &fresh;
    const auto& initial = plans.at(&method(guest, "InitialSlots"));
    if (typed::execute_with_images(initial, &zero, 1, 10000, 32, caller, bindings) != 0)
        throw std::runtime_error("ordinary read inherited another context's initializer");
    size_t created = 0;
    for (const auto& key : fresh.closed_keys)
        if (key.first.back() >> 32) ++created;
    if (!fresh.heap || created != 2 || fresh.initializers.size() != 2)
        throw std::runtime_error("initializer-only thread slots were not retained");
}

void run(const metadata::Image& store, const metadata::Image& guest) {
    const auto& bump = method(guest, "BumpBytes");
    const auto& frozen = method(guest, "Frozen");
    const typed::Module definition(store);
    const auto& tables = definition.tables;
    unsigned markers = 0;
    for (uint32_t i = 1; i <= tables.count(10); ++i) {
        const auto parent = tables.get(10, i, 0);
        if ((parent & 7u) != 1u || tables.string(tables.get(1, parent >> 3, 1)) != "ThreadStaticAttribute")
            continue;
        auto bytes = store.bytes;
        const auto sig = tables.blob(tables.get(10, i, 2));
        bytes.at(sig.offset) = 0; // Forged static constructor signature.
        const auto changed = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex malformed;
        reject([&] { (void)malformed.compile(guest, method(guest, "ThreadValue"), {&changed, &guest}); },
               3, "invalid ThreadStatic constructor");
        ++markers;
    }
    if (markers != 1) throw std::runtime_error("missing ThreadStatic metadata check");
    const auto start = bump.il_offset;
    if (guest.bytes.at(start) != 0x7f || guest.bytes.at(start + 5) != 0x7f || guest.bytes.at(frozen.il_offset) != 0x7f)
        throw std::runtime_error("unexpected imported field IL");
    const auto replace = [&](size_t destination, size_t source, std::string_view reason,
                             const char* target = "BumpBytes") {
        auto bytes = guest.bytes;
        for (size_t i = 1; i <= 4; ++i) bytes.at(destination + i) = guest.bytes.at(source + i);
        const auto changed = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex index;
        reject([&] { (void)index.compile(changed, method(changed, target), {&store, &changed}); }, 3, reason);
    };
    replace(start, start + 5, "operand type mismatch");
    replace(start + 5, start, "operand type mismatch");
    replace(start, frozen.il_offset, "readonly managed reference argument");
    const auto edit = method(guest, "EditNumbers").il_offset;
    const auto set = method(guest, "SetNumbers").il_offset + 1;
    const auto initial = method(guest, "Initials").il_offset + 1;
    if (guest.bytes.at(edit) != 0x7f || guest.bytes.at(edit + 5) != 0x7f ||
        guest.bytes.at(set) != 0x80 || guest.bytes.at(initial) != 0x7e)
        throw std::runtime_error("unexpected wide static IL");
    replace(edit, edit + 5, "managed reference storage mismatch", "EditNumbers");
    replace(edit + 5, edit, "managed reference storage mismatch", "EditNumbers");
    replace(set, initial, "store to readonly field", "SetNumbers");

    const typed::Module module(guest);
    auto bytes = guest.bytes;
    unsigned references = 0;
    for (uint32_t i = 1; i <= module.tables.count(35); ++i) {
        if (module.tables.string(module.tables.get(35, i, 6)) != store.assembly_name) continue;
        ++bytes.at(module.tables.offset(35, i, 0));
        ++references;
    }
    if (references != 1) throw std::runtime_error("unexpected assembly references");
    const auto changed = metadata::parse_image(bytes.data(), bytes.size());
    typed::ModuleIndex index;
    reject([&] { (void)index.compile(changed, method(changed, "BumpBytes"), {&store, &changed}); }, 4);

    auto values = index.compile(guest, method(guest, "Values"), {&store, &guest});
    std::set<uint8_t> tags;
    for (auto& item : values.fields) {
        auto& field = item.second;
        const auto tag = field.storage_element;
        tags.insert(tag);
        // Changing only signedness or another equal-width storage tag must
        // still disagree with the original MemberRef on the defining image.
        field.storage_element = tag == 12 ? 8 : tag == 13 ? 10 : static_cast<uint8_t>(tag ^ 1u);
        reject([&] { typed::verify(module, values, values.methods.at(values.entry)); }, 3,
               "closed static field disagrees with source IL");
        field.storage_element = tag;
        const auto type = field.type;
        field.type = type.kind == typed::Kind::I32 ? typed::Type{typed::Kind::I64} : typed::Type{typed::Kind::I32};
        reject([&] { typed::verify(module, values, values.methods.at(values.entry)); }, 3,
               "closed static field disagrees with source IL");
        field.type = type;
    }
    if (tags != std::set<uint8_t>{8, 9, 10, 11, 12, 13}) throw std::runtime_error("wrong CLR scalar tags");

    const auto plan = index.compile(guest, bump, {&store, &guest});
    typed::ModuleIndex other;
    const auto new_generation = other.managed({&store, &guest});
    typed::StaticState local, remote;
    typed::StaticImages images{new_generation.get(), {{&store, &remote}}};
    const int32_t x = 255;
    const auto step = [&] { return typed::execute_with_images(plan, &x, 1, 10000, 32, local, images); };
    reject(step, 3, "stale imported static owner");
    images.generation = plan.dependencies.get();
    images.states.at(&store) = &local;
    reject(step, 3, "unbound imported static storage");
    images.states.at(&store) = &remote;
    auto rebound = plan;
    rebound.dependencies = new_generation;
    reject([&] { typed::verify(module, rebound, rebound.methods.at(rebound.entry)); }, 3);
    if (!remote.integers.empty() || !local.integers.empty() || step() != -745 || !local.integers.empty())
        throw std::runtime_error("incorrect state after failed imported static binding");

    const auto init = index.compile(guest, method(guest, "AddFirst"), {&store, &guest});
    auto corrupt = init;
    if (corrupt.closed_owners.size() != 1 || !corrupt.closed_owners.begin()->second.initializer)
        throw std::runtime_error("missing imported initializer");
    corrupt.closed_owners.begin()->second.initializer = 0;
    reject([&] { typed::verify(module, corrupt, corrupt.methods.at(corrupt.entry)); }, 3,
           "closed static owner disagrees with source IL");

    typed::StaticState caller, target;
    typed::StaticImages bound{init.dependencies.get(), {{&store, &target}}};
    const auto access = [&](uint64_t budget, uint32_t depth) {
        return typed::execute_with_images(init, &x, 1, budget, depth, caller, bound);
    };
    reject([&] { (void)access(10000, 1); }, 7, "call depth limit");
    reject([&] { (void)access(1, 32); }, 7, "typed instruction budget");
    if (!target.initializers.empty() || !target.failures.empty() || !target.integers.empty())
        throw std::runtime_error("limit poisoned imported initializer");

    // With a zero divisor the defining image must cache the managed failure.
    const auto fault = [&] { (void)access(10000, 32); };
    reject(fault, 6, "System.TypeInitializationException");
    if (target.initializers.size() != 1 || target.failures.size() != 1 ||
        target.initializers.begin()->second != typed::StaticState::Phase::Failed)
        throw std::runtime_error("missing imported initialization failure");
    const auto written = target.integers;
    reject(fault, 6, "System.TypeInitializationException");
    if (target.integers != written || !caller.initializers.empty() || !caller.integers.empty())
        throw std::runtime_error("retried or misplaced imported initialization");

    const metadata::Method* setup = nullptr;
    if (metadata::resolve_method(store, "Shared.Home", "Configure", "i32(i32)", setup))
        throw std::runtime_error("missing Configure method");
    const auto configure = index.compile(store, *setup, {&store, &guest});
    typed::StaticState fresh;
    bound.states.at(&store) = &fresh;
    if (typed::execute(configure, &x, 1, 10000, 32, &fresh) != 0 || access(10000, 32) != -1 ||
        fresh.initializers.size() != 1 || fresh.initializers.begin()->second != typed::StaticState::Phase::Complete)
        throw std::runtime_error("imported initialization leaked into another context");
}
}

int main(int argc, char** argv) try {
    if (argc != 4) return 2;
    const auto store = load(argv[1]), guest = load(argv[2]);
    run(store, guest);
    threads(store, guest, argv[3]);
    std::cout << "StaticImports signedness=4 readonly=2 tags=6 kinds=6 version=1 generation=2 storage=1 recovery=1 "
                 "binding=1 limits=2 cached=2 threads=6 rows=155 phases=11\n";
} catch (const novaclr::ir::Error& error) {
    std::cerr << "status=" << error.status << " IL=" << error.il_offset << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "metadata=" << error.status << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
