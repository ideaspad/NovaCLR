// Verify the local method boundary against the caller's real MethodDefs.
// No list operation is executed by this client. The two hosts execute them.
#include "vm/typed/plan.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class F>
void rejected(const char* label, F run) {
    try {
        run();
    } catch (const ir::Error& error) {
        check(error.status == 3 || error.status == 5, "wrong rejection status");
        std::cout << "reject " << label << " status=" << error.status << " " << error.reason << '\n';
        return;
    }
    throw std::runtime_error(label);
}

const Method& method(const Image& image, std::string_view name) {
    const auto it = std::find_if(image.methods.begin(), image.methods.end(), [&](const Method& candidate) {
        return candidate.name == name;
    });
    check(it != image.methods.end(), "missing caller method");
    return *it;
}

void validate(const Module& module, Plan& plan, const char* name, bool result) {
    const auto& def = method(module.image, name);
    const auto& original = plan.methods.at(def.token);
    check(original.method == &def && original.signature.instance, "wrong instance plan");
    if (result) {
        check(original.signature.result == Type{Kind::IntList}, "wrong list result");
    } else {
        check(original.signature.parameters == std::vector<Type>{{Kind::IntList}}, "wrong list input");
    }
    verify(module, plan, original);
    const auto entry = plan.entry;
    plan.entry = def.token;
    rejected("list signature at entry", [&] { verify(module, plan, original); });
    plan.entry = entry;
    auto altered = original;
    altered.signature.parameters.push_back({Kind::I32});
    rejected("extra argument", [&] { verify(module, plan, altered); });
    altered = original;
    altered.method_arguments.push_back({Kind::I32});
    rejected("method specialization", [&] { verify(module, plan, altered); });
    altered = original;
    altered.declaring_arguments.push_back({Kind::I32});
    rejected("owner specialization", [&] { verify(module, plan, altered); });
    altered = original;
    altered.owner = plan.methods.at(plan.entry).owner;
    rejected("unrelated owner", [&] { verify(module, plan, altered); });
    altered = original;
    altered.signature.instance = false;
    rejected("forged static receiver", [&] { verify(module, plan, altered); });
    altered = original;
    Method copy = def;
    altered.method = &copy;
    copy.flags |= 0x10u;
    rejected("conflicting static flag", [&] { verify(module, plan, altered); });
    copy = def;
    copy.calling_convention = 0;
    rejected("missing has-this", [&] { verify(module, plan, altered); });
    copy = def;
    rejected("foreign method object", [&] { verify(module, plan, altered); });
    const auto* image = plan.image;
    plan.image = nullptr;
    rejected("missing plan image", [&] { verify(module, plan, original); });
    plan.image = image;
    verify(module, plan, original);
}

void check_signatures(const Image& image) {
    const Module module(image);
    const auto pass = module.signature(method(image, "Pass").token);
    check(!pass.instance && pass.result == Type{Kind::IntList} &&
          pass.parameters == std::vector<Type>{{Kind::IntList}}, "static list pass-through");
    const auto update = module.signature(method(image, "ReplaceAndThrow").token);
    check(update.instance && update.result == Type{Kind::IntList} &&
          update.parameters == pass.parameters, "instance list pass-through");
    for (const auto* name : {"ByRef", "Wrong"}) {
        const auto token = method(image, name).token;
        try {
            (void)module.signature(token);
        } catch (const metadata::ParseError& error) {
            check(error.status == 5, "wrong metadata rejection");
            std::cout << "reject signature " << name << " status=" << error.status << '\n';
            continue;
        }
        throw std::runtime_error("unexpected signature projection");
    }
    std::cout << "PASS static and instance slots, by-reference and other element type refused\n";
}

void run(const Image& image) {
    Module module(image);
    auto plan = compile(image, method(image, "Property"));
    validate(module, plan, "get_Link", true);
    validate(module, plan, "set_Link", false);
    std::cout << "PASS local list input/result, 20 rejected plans and clean retries\n";
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 3, "expected two caller assemblies");
    std::ifstream source(argv[1], std::ios::binary);
    check(source.good(), "missing caller");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(source), {}};
    run(metadata::parse_image(bytes.data(), bytes.size()));
    std::ifstream other(argv[2], std::ios::binary);
    check(other.good(), "missing second caller");
    const std::vector<uint8_t> second{std::istreambuf_iterator<char>(other), {}};
    check_signatures(metadata::parse_image(second.data(), second.size()));
    return 0;
} catch (const ir::Error& error) {
    std::cerr << error.reason << '\n';
    return 1;
} catch (const metadata::ParseError& error) {
    std::cerr << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
