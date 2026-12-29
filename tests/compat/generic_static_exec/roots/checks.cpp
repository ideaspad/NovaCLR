#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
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
// a time. The parent retains a live slot while the worker runs.
template<class F>
void joined(F work) {
    std::exception_ptr failure;
    std::thread worker([&] {
        try { work(); } catch (...) { failure = std::current_exception(); }
    });
    worker.join();
    if (failure) std::rethrow_exception(failure);
}

void replay(const metadata::Image& store, const metadata::Image& guest, const char* path) {
    typed::ModuleIndex index;
    typed::StaticState caller, target;
    const auto generation = index.managed({&store, &guest});
    typed::StaticImages images{generation.get(), {{&store, &target}}};
    std::map<std::string, typed::Plan> plans;
    std::ifstream trace(path);
    const auto phase = [&](unsigned count) {
        while (count--) {
            std::string name;
            int32_t input, expected;
            unsigned client;
            if (!(trace >> client >> name >> input >> expected) || client != 1)
                throw std::runtime_error("incomplete worker trace");
            if (!plans.count(name)) {
                const auto& entry = method(guest, name.c_str());
                plans.emplace(name, index.compile(guest, entry, {&store, &guest}));
            }
            const auto value = typed::execute_with_images(plans.at(name), &input, 1, 10000, 32, caller, images);
            if (value != expected)
                throw std::runtime_error(name + " expected " + std::to_string(expected) +
                                         " got " + std::to_string(value));
        }
    };
    phase(3);
    joined([&] {
        phase(4);
        if (target.closed_keys.size() != 2) throw std::runtime_error("aliased live thread slots");
    });
    phase(5);
    if (target.closed_keys.size() != 1 || !caller.closed_keys.empty() || !(trace >> std::ws).eof())
        throw std::runtime_error("expired thread slot retained");

    std::weak_ptr<typed::ImageHeap> old_target = target.heap;
    target = {};
    if (!old_target.expired()) throw std::runtime_error("stale defining heap retained by a string alias");
    const int32_t x = 1;
    const auto invoke = [&](const char* name) {
        return typed::execute_with_images(plans.at(name), &x, 1, 10000, 32, caller, images);
    };
    if (invoke("CheckWeak") || invoke("ReadLocal") != -1)
        throw std::runtime_error("old image roots survived rebuilding the state");
}

void invalid(const metadata::Image& store, const metadata::Image& guest) {
    typed::ModuleIndex index;
    const auto& clear = method(guest, "StoreText");
    const auto& read = method(guest, "ReadFirst");
    // Replace the writable reference by an initonly MemberRef of the same
    // effective string type. Recompiling must reject the actual IL store.
    if (guest.bytes.at(clear.il_offset) != 0x14 || guest.bytes.at(clear.il_offset + 1) != 0x80 ||
        guest.bytes.at(read.il_offset) != 0x7e)
        throw std::runtime_error("unexpected static reference fixture IL");
    auto bytes = guest.bytes;
    for (size_t i = 1; i <= 4; ++i) bytes.at(clear.il_offset + 1 + i) = guest.bytes.at(read.il_offset + i);
    const auto corrupt = metadata::parse_image(bytes.data(), bytes.size());
    typed::ModuleIndex mutated;
    reject([&] { (void)mutated.compile(corrupt, method(corrupt, "StoreText"), {&store, &corrupt}); },
           3, "store to readonly field");

    const typed::Module module(guest);
    auto plan = index.compile(guest, clear, {&store, &guest});
    const auto verify = [&] { typed::verify(module, plan, plan.methods.at(plan.entry)); };
    if (plan.fields.size() != 1 || !plan.reference_statics) throw std::runtime_error("missing string root");
    plan.reference_statics = false;
    reject(verify, 3, "invalid imported static field access");
    plan.reference_statics = true;
    auto& field = plan.fields.begin()->second;
    const auto saved = field;
    field.storage_element = 8;
    reject(verify, 3, "closed static field disagrees with source IL");
    field = saved;
    field.type = {typed::Kind::I32};
    reject(verify, 3, "closed static field disagrees with source IL");
    field = saved;
    verify();

    typed::ModuleIndex other;
    const auto stale = other.managed({&store, &guest});
    typed::StaticState caller, target;
    typed::StaticImages images{stale.get(), {{&store, &target}}};
    const int32_t x = 5;
    const auto invoke = [&] { return typed::execute_with_images(plan, &x, 1, 10000, 32, caller, images); };
    reject(invoke, 3, "stale imported static owner");
    images.generation = plan.dependencies.get();
    images.states.at(&store) = &caller;
    reject(invoke, 3, "unbound imported static storage");
    if (target.heap || caller.heap || !target.closed_keys.empty() || !caller.closed_keys.empty())
        throw std::runtime_error("premature publication after failed binding");
    images.states.at(&store) = &target;
    if (invoke() != x || !target.heap || !caller.heap || target.closed_keys.size() != 1)
        throw std::runtime_error("failed recovery after a rejected binding");
}
}

int main(int argc, char** argv) try {
    if (argc != 4) return 2;
    const auto store = load(argv[1]), guest = load(argv[2]);
    invalid(store, guest);
    replay(store, guest, argv[3]);
    std::cout << "ReferenceRoots readonly=1 tags=1 kinds=1 roots=1 binding=2 recovery=1 threads=2 rows=12 rebuilt=1\n";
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
