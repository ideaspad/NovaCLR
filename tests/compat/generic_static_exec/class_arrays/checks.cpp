#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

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

void readonly(const metadata::Image& store, const metadata::Image& guest, const char* writer,
              size_t store_at, uint8_t store_op, const char* reader, size_t load_at, uint8_t load_op) {
    const auto& write = method(guest, writer);
    const auto& read = method(guest, reader);
    if (guest.bytes.at(write.il_offset + store_at) != store_op ||
        guest.bytes.at(read.il_offset + load_at) != load_op)
        throw std::runtime_error("unexpected class graph fixture IL");
    auto bytes = guest.bytes;
    for (size_t i = 1; i <= 4; ++i)
        bytes.at(write.il_offset + store_at + i) = guest.bytes.at(read.il_offset + load_at + i);
    const auto corrupt = metadata::parse_image(bytes.data(), bytes.size());
    typed::ModuleIndex index;
    reject([&] { (void)index.compile(corrupt, method(corrupt, writer), {&store, &corrupt}); },
           3, "store to readonly field");
}

void invalid(const metadata::Image& store, const metadata::Image& guest) {
    typed::ModuleIndex index;
    auto plan = index.compile(guest, method(guest, "Inspect"), {&store, &guest});
    typed::StaticState caller, target;
    typed::StaticImages images{plan.dependencies.get(), {{&store, &target}}};
    const int32_t x = 7;
    const auto probe = [&] { return typed::execute_with_images(plan, &x, 1, 10000, 32, caller, images); };
    bool tested = false;
    for (auto& item : plan.fields) {
        auto& field = item.second;
        if (field.is_static || field.type.kind != typed::Kind::ObjectArray ||
            !field.type.token || field.owner >> 24 != 1) continue;
        const auto saved = field;
        field.type.token = 0;
        reject(probe, 3, "invalid static class vector projection");
        field = saved;
        field.read_only = !field.read_only;
        reject(probe, 3, "invalid static class field projection");
        field = saved;
        tested = true;
        break;
    }
    if (!tested || target.heap || caller.heap || !target.closed_keys.empty() || !caller.closed_keys.empty())
        throw std::runtime_error("incomplete graph admission checks");
    if (probe() != -1) throw std::runtime_error("failed graph recovery");
    const auto invoke = [&](const char* name) {
        const auto entry = index.compile(guest, method(guest, name), {&store, &guest});
        return typed::execute_with_images(entry, &x, 1, 10000, 32, caller, images);
    };
    if (invoke("Make") < 0 || invoke("Watch") != 11 || invoke("Alive") != 11)
        throw std::runtime_error("weak observer lost a live node or vector");
    const auto before = invoke("Read");
    reject([&] { (void)invoke("WrongType"); }, 6, "System.ArrayTypeMismatchException");
    if (invoke("Read") != before)
        throw std::runtime_error("failed covariant store changed an element");
    std::weak_ptr<typed::ImageHeap> old_target = target.heap;
    target = {};
    if (!old_target.expired() || invoke("Alive") || probe() != -1)
        throw std::runtime_error("stale class graph after rebuilding image state");
}
}

int main(int argc, char** argv) try {
    if (argc != 3) return 2;
    const auto store = load(argv[1]), guest = load(argv[2]);
    readonly(store, guest, "ClearMirror", 6, 0x7d, "FirstLength", 5, 0x7b);
    invalid(store, guest);
    std::cout << "ClassArrays readonly=1 projection=2 recovery=1 rebuilt=1 mismatch=1\n";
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
