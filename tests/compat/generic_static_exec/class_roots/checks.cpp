#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"
#include "vm/typed/instance_imports.h"

#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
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

void lifetime(const metadata::Image& store, const metadata::Image& guest) {
    typed::ModuleIndex index;
    typed::StaticState caller, target;
    const auto generation = index.managed({&store, &guest});
    typed::StaticImages images{generation.get(), {{&store, &target}}};
    const int32_t x = 1;
    const auto invoke = [&](const char* name) {
        const auto plan = index.compile(guest, method(guest, name), {&store, &guest});
        return typed::execute_with_images(plan, &x, 1, 10000, 32, caller, images);
    };
    if (invoke("Make") != 1001 || invoke("Alive") != 1)
        throw std::runtime_error("lost live class reference");
    std::weak_ptr<typed::ImageHeap> old_target = target.heap;
    target = {};
    if (!old_target.expired()) throw std::runtime_error("stale defining heap retained by a class alias");
    if (invoke("Alive") || invoke("Inspect") != -1)
        throw std::runtime_error("old class roots survived rebuilding the state");
    if (invoke("Make") != 1001 || invoke("Alive") != 1)
        throw std::runtime_error("new static class projection lost");
    std::weak_ptr<typed::ImageHeap> old_caller = caller.heap;
    caller = {};
    if (!old_caller.expired() || invoke("Aliases") != 1001)
        throw std::runtime_error("rebuilt caller reused a stale projection");
}

void invalid(const metadata::Image& store, const metadata::Image& guest) {
    typed::ModuleIndex index;
    const auto& clear = method(guest, "RejectStore");
    const auto& read = method(guest, "ReadFrozen");
    // Replace the writable reference by an initonly MemberRef of the same
    // effective class type. Recompiling must reject the actual IL store.
    if (guest.bytes.at(clear.il_offset) != 0x14 || guest.bytes.at(clear.il_offset + 1) != 0x80 ||
        guest.bytes.at(read.il_offset) != 0x7e)
        throw std::runtime_error("unexpected static reference fixture IL");
    auto bytes = guest.bytes;
    for (size_t i = 1; i <= 4; ++i) bytes.at(clear.il_offset + 1 + i) = guest.bytes.at(read.il_offset + i);
    const auto corrupt = metadata::parse_image(bytes.data(), bytes.size());
    typed::ModuleIndex mutated;
    reject([&] { (void)mutated.compile(corrupt, method(corrupt, "RejectStore"), {&store, &corrupt}); },
           3, "store to readonly field");

    const typed::Module module(guest);
    auto plan = index.compile(guest, clear, {&store, &guest});
    const typed::InstanceImports projected(module, *plan.dependencies);
    const auto verify = [&] { typed::verify(projected.module(), plan, plan.methods.at(plan.entry)); };
    if (plan.fields.size() < 2 || !plan.reference_statics) throw std::runtime_error("missing class root");
    plan.reference_statics = false;
    reject(verify, 3, "invalid imported static field access");
    plan.reference_statics = true;
    const auto find_field = [&](bool is_static) -> typed::Field& {
        for (auto& item : plan.fields)
            if (item.second.is_static == is_static) return item.second;
        throw std::runtime_error("missing projected class member");
    };
    auto& field = find_field(true);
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
    auto& member = find_field(false);
    const auto original = member.definition;
    member.definition ^= 1;
    reject(invoke, 3, "invalid static class field projection");
    member.definition = original;
    if (target.heap || caller.heap || !target.closed_keys.empty() || !caller.closed_keys.empty())
        throw std::runtime_error("premature publication after invalid class member");
    if (invoke() != x || !target.heap || !caller.heap || target.closed_keys.size() != 1)
        throw std::runtime_error("failed recovery after a rejected binding");
}
}

int main(int argc, char** argv) try {
    if (argc != 3) return 2;
    const auto store = load(argv[1]), guest = load(argv[2]);
    invalid(store, guest);
    lifetime(store, guest);
    std::cout << "StaticClass readonly=1 tags=1 kinds=1 roots=1 binding=2 member=1 recovery=1 rebuilt=2\n";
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
