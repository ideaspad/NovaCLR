#include "host/invoke.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/module_index.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (0)

std::vector<uint8_t> bytes(const char* path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file);
    std::vector<uint8_t> data{std::istreambuf_iterator<char>(file), {}};
    CHECK(!data.empty() && data.size() <= UINT32_MAX);
    return data;
}

uint64_t load(uint64_t context, const char* path) {
    const auto data = bytes(path);
    uint64_t assembly = 0;
    CHECK(!novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &assembly));
    return assembly;
}

uint64_t method(uint64_t context, uint64_t assembly, const char* type, const char* name) {
    uint64_t handle = 0;
    CHECK(!novaclr_resolve(context, assembly, type, name, "i32(i32)", &handle));
    return handle;
}

void invoke(uint64_t context, uint64_t handle, uint32_t depth, int32_t expected, int32_t mask = 0,
            std::string_view reason = {}) {
    novaclr::interp::Options options;
    options.max_depth = depth;
    const int32_t input = 91;
    int32_t output = -12345;
    const auto status = novaclr::host::invoke(context, handle, &input, 1, &output, options);
    std::cout << "depth " << depth << " status " << status << " output " << output << '\n';
    if (expected != status || status == 7 || !reason.empty()) {
        char detail[1024]{};
        uint32_t required = 0;
        novaclr_diagnostic(detail, sizeof detail, &required);
        if (expected != status || std::string_view(detail).find(reason) == std::string_view::npos)
            std::cerr << detail << '\n';
        CHECK(std::string_view(detail).find(reason) != std::string_view::npos);
        if (status == 7) CHECK(std::string_view(detail).find("array initializer call depth") != std::string_view::npos);
    }
    CHECK(status == expected);
    CHECK(output == (expected ? -12345 : (input ^ mask)));
}

void projections(char** argv) {
    namespace typed = novaclr::vm::typed;
    const auto parse = [](const char* path) {
        const auto data = bytes(path);
        return novaclr::metadata::parse_image(data.data(), data.size());
    };
    const auto redirect = parse(argv[1]), direct = parse(argv[2]), bridge = parse(argv[3]);
    const auto owner = parse(argv[4]), runtime = parse(argv[5]), core = parse(argv[6]);
    const typed::Module facade(bridge);
    CHECK(facade.tables.count(39) == 3 && facade.tables.count(2) == 1);
    const std::vector<const typed::Image*> images{&redirect, &direct, &bridge, &owner, &runtime, &core};
    typed::ModuleIndex index;
    const auto compile = [&](const auto& image, std::string_view name) {
        const auto target = std::find_if(image.methods.begin(), image.methods.end(),
            [&](const auto& item) { return item.name == name; });
        CHECK(target != image.methods.end());
        return index.compile(image, *target, images);
    };
    auto forwarded = compile(redirect, "Warm");
    const auto immediate = compile(direct, "Warm");
    const auto local = compile(owner, "Warm");
    const auto other = compile(redirect, "OtherWarm");
    const auto factory = [&](const auto& plan) {
        CHECK(plan.calls.size() == 1);
        const auto* result = plan.dependencies->array_empty(*plan.image, plan.calls.begin()->first);
        CHECK(result && result->element_image() == &owner && &result->image() == &core);
        return result;
    };
    const auto* a = factory(forwarded);
    const auto* b = factory(immediate);
    const auto* c = factory(local);
    const auto* d = factory(other);
    CHECK(a->field_key() == b->field_key() && a->field_key() == c->field_key() && a->field_key() != d->field_key());
    CHECK(a->type() != c->type() && a->type() != d->type());
    const auto source = [&](const auto& image, const auto* graph) {
        typed::Module module(image);
        const auto token = typed::reference_element(graph->type().token);
        CHECK((token >> 24) == 1);
        const auto scope = module.tables.get(1, token & 0xffffffu, 0);
        CHECK((scope & 3u) == 2);
        return module.tables.string(module.tables.get(35, scope >> 2, 6));
    };
    CHECK(source(redirect, a) == "Bridge" && source(direct, b) == "Owner");

    const typed::Module module(redirect);
    const auto& body = forwarded.methods.at(forwarded.entry);
    auto& result = forwarded.calls.begin()->second.signature.result;
    for (const auto type : {d->type(), c->type(), typed::Type{typed::Kind::ObjectArray}}) {
        result = type;
        bool rejected = false;
        try {
            typed::verify(module, forwarded, body);
        } catch (const novaclr::ir::Error& e) {
            CHECK(e.status == 3 && e.token == body.method->token);
            rejected = true;
        }
        CHECK(rejected);
    }
    result = a->type();
    typed::verify(module, forwarded, body);

    typed::StaticState left, right;
    left.arrays = right.arrays = typed::create_array_statics();
    const auto attempt = [](const auto& plan, auto& state, uint32_t budget, uint32_t depth, bool success) {
        const int32_t input = -7;
        try {
            const auto value = typed::execute(plan, &input, 1, budget, depth, &state);
            CHECK(success && value == input);
        } catch (const novaclr::ir::Error& error) {
            CHECK(!success && error.status == 7);
        }
    };
    // The IL loads its input before calling Empty. Exhaust the budget just
    // after the .cctor stores. Another image must still run initialization.
    attempt(forwarded, left, 5, 3, false);
    attempt(immediate, right, 64, 2, false);
    attempt(immediate, right, 64, 3, true);
    attempt(forwarded, left, 64, 2, true);
    std::cout << "Verified real forwarder, common definition, exact projection and initialization retry\n";
}
}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 9);
    projections(argv);
    uint64_t stale = 0;
    for (uint32_t generation = 0; generation < 2; ++generation) {
        uint64_t context = 0;
        CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
        load(context, argv[5]);
        load(context, argv[6]);
        const auto redirect = load(context, argv[1]);
        const auto cold = method(context, redirect, "Redirect", "Warm");
        if (stale) invoke(context, stale, 64, 2);
        stale = cold;
        invoke(context, cold, 64, 5);
        load(context, argv[3]);
        invoke(context, cold, 64, 5);
        const auto owner = load(context, argv[4]);
        const auto local = method(context, owner, "Contracts.Provider", "Warm");
        invoke(context, cold, 2, 7);
        invoke(context, generation ? local : cold, 3, 0);
        invoke(context, generation ? cold : local, 2, 0);
        const auto direct = load(context, argv[2]);
        invoke(context, method(context, direct, "Direct", "Warm"), 2, 0);
        invoke(context, method(context, direct, "Direct", "OtherWarm"), 2, 7);
        invoke(context, method(context, direct, "Direct", "OtherWarm"), 3, 0);
        invoke(context, method(context, redirect, "Redirect", "OtherWarm"), 2, 0);
        invoke(context, method(context, owner, "Contracts.Provider", "FlagWarm"), 2, 7);
        invoke(context, method(context, owner, "Contracts.Provider", "FlagWarm"), 3, 0);
        invoke(context, method(context, redirect, "Redirect", "FlagWarm"), 2, 0);
        const auto hold = method(context, redirect, "Redirect", "Hold");
        invoke(context, hold, 64, 0, 7);
        for (const auto name : {"Distinct", "Bounds", "Generic"}) {
            invoke(context, method(context, redirect, "Redirect", name), 64, 0, 15);
            invoke(context, method(context, direct, "Direct", name), 64, 0, 15);
        }
        invoke(context, hold, 64, 0, 15);
        const auto driver = load(context, argv[7]);
        invoke(context, method(context, driver, "Loader", "Reload"), 64, 0, 15);
        invoke(context, method(context, driver, "Loader", "Reject"), 64, 5, 0,
               "private result is not a shared static array");
        invoke(context, hold, 64, 0, 15);
        const auto alias = load(context, argv[8]);
        invoke(context, method(context, alias, "Alias", generation ? "Shared" : "Reversed"), 64, 0, 15);
        invoke(context, method(context, alias, "Alias", generation ? "Reversed" : "Shared"), 64, 0, 15);
        CHECK(!novaclr_destroy(context));
    }
    std::cout << "Verified forwarded array identity across calls, registrations and generations\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
