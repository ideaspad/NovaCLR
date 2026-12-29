#include "novaclr.h"
#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

void require(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

std::vector<uint8_t> read(const char* file) {
    std::ifstream input(file, std::ios::binary);
    require(input.good(), "missing test input");
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

metadata::Image load(const char* file) {
    const auto bytes = read(file);
    return metadata::parse_image(bytes.data(), bytes.size());
}

const metadata::Method& method(const metadata::Image& image, const char* name) {
    const metadata::Method* result = nullptr;
    require(!metadata::resolve_method(image, "Guest", name, "i32(i32)", result), "missing Guest entry");
    return *result;
}

template<class Action>
void reject(Action action, int status, std::string_view reason) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && error.reason == reason) return;
        throw;
    }
    throw std::runtime_error("incorrectly accepted invalid imported owner");
}

void guard_checks(const metadata::Image& store, const metadata::Image& guest) {
    const typed::Module module(guest);
    typed::ModuleIndex index;
    const auto compile = [&](const char* name) {
        return index.compile(guest, method(guest, name), {&store, &guest});
    };
    const auto plan = compile("Read");
    require(plan.closed_owners.size() == 1 && plan.fields.size() == 1, "unexpected binding count");
    const auto& descriptor = plan.closed_owners.begin()->second;
    const auto& field = plan.fields.begin()->second;
    require(descriptor.initializer && descriptor.defining_image == &store &&
            descriptor.identity == std::vector<uint64_t>{field.owner}, "bad ordinary class binding");
    auto wrong = plan;
    wrong.closed_owners.begin()->second.identity.push_back(static_cast<uint64_t>(typed::Kind::I32) << 32);
    reject([&] { typed::verify(module, wrong, wrong.methods.at(wrong.entry)); },
           3, "closed static owner disagrees with source IL");
    reject([&] { (void)typed::compile_imported_initializer(plan, wrong.closed_owners.begin()->second); },
           3, "imported initializer definition mismatch");
    auto band = compile("Closed");
    require(band.closed_owners.size() == 1 && band.closed_owners.begin()->second.identity.size() == 2,
            "missing Band<int> binding");
    band.closed_owners.begin()->second.identity.pop_back();
    reject([&] { (void)typed::compile_imported_initializer(band, band.closed_owners.begin()->second); },
           3, "imported initializer definition mismatch");

    // Replace the writable operand, keeping the same stack type.
    auto bytes = guest.bytes;
    const auto source = method(guest, "Initial").il_offset;
    const auto target = method(guest, "Writes").il_offset + 2;
    require(bytes.at(source) == 0x7e && bytes.at(target) == 0x80, "unexpected field IL");
    for (size_t i = 1; i <= 4; ++i) bytes.at(target + i) = bytes.at(source + i);
    const auto rejected = metadata::parse_image(bytes.data(), bytes.size());
    typed::ModuleIndex malformed;
    reject([&] { (void)malformed.compile(rejected, method(rejected, "Writes"), {&store, &rejected}); },
           3, "store to readonly field");

    typed::StaticState caller, defining;
    typed::StaticImages binding{plan.dependencies.get(), {{&store, &defining}}};
    const int32_t x = 0;
    const auto enter = [&](const typed::Plan& current, uint64_t budget, uint32_t depth) {
        return typed::execute_with_images(current, &x, 1, budget, depth, caller, binding);
    };
    binding.generation = nullptr;
    reject([&] { (void)enter(plan, 10000, 32); }, 3, "stale imported static owner");
    binding.generation = plan.dependencies.get();
    reject([&] { (void)enter(plan, 10000, 1); }, 7, "call depth limit");
    reject([&] { (void)enter(plan, 1, 32); }, 7, "typed instruction budget");
    require(defining.integers.empty() && defining.initializers.empty() && defining.failures.empty(),
            "early refusal changed field or guard");
    require(enter(plan, 10000, 32) == 17 && enter(plan, 10000, 32) == 17 &&
            defining.initializers.size() == 2 &&
            defining.initializers.at(field.owner) == typed::StaticState::Phase::Complete &&
            defining.integers.at(field.definition) == 17 && caller.initializers.empty() && caller.integers.empty(),
            "incorrect recovery or duplicate slot");
    const auto failure = compile("Uncaught");
    const auto owner = failure.fields.begin()->second.owner;
    const auto fault = [&] { (void)enter(failure, 10000, 32); };
    reject(fault, 6, "System.TypeInitializationException");
    const auto written = defining.integers;
    const auto saved = defining.failures.at(owner);
    reject(fault, 6, "System.TypeInitializationException");
    require(defining.integers == written && defining.failures.at(owner) == saved &&
            defining.initializers.at(owner) == typed::StaticState::Phase::Failed && caller.failures.empty(),
            "managed failure retried or stored in the caller");
}

void replay(const char* const* files, const char* trace, int first, uint64_t& stale) {
    uint64_t context = 0;
    require(novaclr_create(NOVACLR_ABI_V1, &context) == 0, "create");
    uint64_t images[2]{};
    for (int i = 0; i < 2; ++i) {
        const auto index = i ^ first;
        const auto bytes = read(files[index]);
        require(novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &images[index]) == 0, "load");
    }
    if (stale) {
        int32_t arg = 1, result = 111111;
        require(novaclr_invoke_i32(context, stale, &arg, 1, &result) == 2 && result == 111111, "stale handle");
    }
    std::ifstream input(trace);
    int image = 0;
    std::string name;
    int32_t x = 0, expected = 0, status = 0;
    unsigned count = 0;
    while (input >> image >> name >> x >> status >> expected) {
        require(image == 0 || image == 1, "trace image");
        const auto* type = image ? "Guest" : "Shared.LocalAccess";
        require(novaclr_resolve(context, images[image], type, name.c_str(), "i32(i32)", &stale) == 0, "resolve");
        int32_t result = 111111;
        const auto code = novaclr_invoke_i32(context, stale, &x, 1, &result);
        if (code != status || result != expected) {
            char description[1024]{};
            uint32_t needed = 0;
            (void)novaclr_diagnostic(description, sizeof(description), &needed);
            std::cerr << type << "." << name << "(" << x << ") expected=" << expected << " actual=" << result
                      << " expected status=" << status << " actual status=" << code << " " << description << "\n";
            throw std::runtime_error("different initializer state");
        }
        ++count;
    }
    require(input.eof() && count == 43, "incomplete rows");
    require(novaclr_destroy(context) == 0, "destroy");
}
}  // namespace

int main(int argc, char** argv) try {
    require(argc == 5, "expected GuardStore.dll GuardGuest.dll imported.txt local.txt");
    uint64_t stale = 0;
    for (int mode = 0; mode != 2; ++mode)
        for (int first = 0; first != 2; ++first) replay(argv + 1, argv[3 + mode], first, stale);
    guard_checks(load(argv[1]), load(argv[2]));
    std::cout << "InitializerGuards contexts=4 rows=172 stale=3 arity=3 readonly=1 generation=1 "
                 "limits=2 recovery=1 cached=2\n";
    return 0;
} catch (const novaclr::ir::Error& error) {
    std::cerr << "status=" << error.status << " IL=" << error.il_offset << " " << error.reason << "\n";
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "metadata=" << error.status << " " << error.reason << "\n";
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << "\n";
    return 1;
}
