// Controlled physical MethodDef test only. This does not resolve a generic interface call in NovaCLR.
#include "host/invoke.h"
#include "novaclr.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace novaclr;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Entry {
    const metadata::Method* method = nullptr;
    unsigned count = 0;
    uint32_t depth = 0;
};

void entered(void* user, const metadata::Method& method, uint32_t depth) noexcept {
    auto& entry = *static_cast<Entry*>(user);
    entry.method = &method;
    ++entry.count;
    entry.depth = depth;
}

void check_overflow(const std::string& name, bool batch) {
    char buffer[512]{};
    uint32_t size = 0;
    const std::string expected = std::string("invoke: ") + (batch ? "row=1 " : "") +
        "0x0600167F IL_0002: System.OverflowException [System.Private.CoreLib.dll!System.Int32." + name + "]";
    require(!novaclr_diagnostic(buffer, sizeof(buffer), &size) && size == expected.size() + 1 &&
            expected == buffer, "overflow diagnostic");
}

void probe(uint64_t context, uint64_t assembly, bool checked) {
    const auto token = checked ? 0x0600167fu : 0x0600167eu;
    const char* op = checked ? "op_CheckedAddition" : "op_Addition";
    const std::string name = std::string("System.Numerics.IAdditionOperators<System.Int32,System.Int32,System.Int32>.") + op;
    uint64_t handle = 99;
    auto resolve = [&](const char* key, const char* signature) {
        return novaclr_resolve(context, assembly, "System.Int32", key, signature, &handle);
    };
    require(resolve(op, "i32(i32,i32)") == 4 && handle == 99, "accepted unqualified operator");
    require(resolve(name.c_str(), "i32(i32)") == 4 && handle == 99, "accepted wrong arity");
    require(resolve(name.c_str(), "i32(i32,i32)") == 0 && handle && handle != 99, "operator resolution");
    Entry trace;
    interp::Options options;
    options.user = &trace;
    options.on_enter = entered;
    constexpr int32_t sentinel = 0x13579bdf;
    int32_t args[]{1, 2};
    int32_t value = sentinel;
    require(novaclr_invoke_i32(context, handle, args, 1, &value) == 2 && value == sentinel,
            "ABI arity or output");
    require(host::invoke(context, handle, args, 1, &value, options) == 2 &&
            value == sentinel && !trace.count, "invalid entry");
    // Inspect the exact program published by the public ABI after a normal invocation.
    require(!novaclr_invoke_i32(context, handle, args, 2, &value) && value == 3, "ABI first entry");
    const auto* cached = host::cached_program(handle);
    require(cached && cached->functions.size() == 1 && cached->functions.front().image, "missing ABI graph");
    const auto& graph = *cached;
    const auto& image = *graph.functions.front().image;
    require(image.assembly_name == "System.Private.CoreLib", "wrong assembly");
    const auto& method = image.methods.at((token & 0xffffff) - 1);
    require(method.token == token && method.type == "System.Int32" && method.name == name &&
            method.signature == "i32(i32,i32)" && (method.flags & 0x17) == 0x11 &&
            method.supported && !method.has_sections, "wrong physical method");
    const std::vector<uint8_t> il{2, 3, static_cast<uint8_t>(checked ? 0xd6 : 0x58), 0x2a};
    require(method.il_size == il.size() && method.il_offset <= image.bytes.size() &&
            il.size() <= image.bytes.size() - method.il_offset &&
            std::equal(il.begin(), il.end(), image.bytes.data() + method.il_offset),
            "unexpected CoreLib IL");

    require(graph.owns_frame(0) && !graph.linked, "unexpected graph");
    const auto& fn = graph.functions.front();
    require(fn.method == &method && fn.image == &image && ir::is_valid_frame(fn) && fn.code.size() == 4,
            "wrong IR owner");
    require(fn.code[0].op == ir::Op::Move && fn.code[1].op == ir::Op::Move &&
            fn.code[2].op == (checked ? ir::Op::Checked : ir::Op::Add) &&
            (!checked || fn.code[2].immediate == 0xd6) && fn.code[3].op == ir::Op::Ret, "wrong lowering");
    for (uint32_t i = 0; i < 4; ++i) require(fn.code[i].il_offset == i, "wrong IL offsets");

    options.budget = 2;
    const auto exhausted = interp::execute(graph, args, 2, options);
    require(exhausted.status == 7 && exhausted.il_offset == 2 && exhausted.steps == 2 &&
            exhausted.method == &method && exhausted.image == &image, "budget boundary");
    options.budget = 4;
    constexpr int32_t samples[] = {0, 1, -1, 2, -2, INT32_MAX, INT32_MIN, INT32_MAX - 1,
                                   INT32_MIN + 1, 1073741824, -1073741824, 123456789, -987654321};
    unsigned exceptions = 0;
    for (auto x : samples) {
        for (auto y : samples) {
            args[0] = x;
            args[1] = y;
            trace = {};
            int32_t observed = sentinel;
            const auto traced = host::invoke(context, handle, args, 2, &observed, options);
            require(trace.count == 1 && trace.method == &method && trace.depth == 1, "wrong execution entry");
            const auto result = interp::execute(graph, args, 2);
            value = sentinel;
            const auto status = novaclr_invoke_i32(context, handle, args, 2, &value);
            require(status == traced && observed == value && status == result.status &&
                    host::cached_program(handle) == cached, "ABI execution mismatch");
            std::cout << (checked ? "0600167F" : "0600167E") << '\t' << x << '\t' << y << '\t';
            if (!status) {
                require(result.steps == 4 && result.value == value, "wrong value or steps");
                std::cout << value;
            } else {
                require(checked && status == 6 && value == sentinel && result.steps == 3 &&
                        result.il_offset == 2 && result.method == &method && result.image == &image &&
                        result.reason && std::string(result.reason) == "System.OverflowException", "wrong overflow");
                std::cout << result.reason;
                check_overflow(name, false);
                ++exceptions;
            }
            std::cout << '\n';
        }
    }
    require(exceptions == (checked ? 37u : 0u), "unexpected exception count");
    const int32_t batch[]{1, 2, INT32_MAX, 1};
    int32_t outputs[]{sentinel, sentinel};
    const auto status = novaclr_invoke_i32_batch(context, handle, batch, 2, 2, outputs);
    if (checked) {
        require(status == 6 && outputs[0] == sentinel && outputs[1] == sentinel, "overflow published rows");
        check_overflow(name, true);
    } else {
        require(!status && outputs[0] == 3 && outputs[1] == INT32_MIN, "unchecked batch");
    }
    require(novaclr_invoke_i32(context, handle, batch, 2, &value) == 0 && value == 3, "handle recovery");
}
}  // namespace

int main(int argc, char** argv) try {
    require(argc == 2, "need System.Private.CoreLib.dll");
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    require(!bytes.empty() && bytes.size() <= UINT32_MAX, "CoreLib input");
    uint64_t context = 0, assembly = 0;
    require(!novaclr_create(NOVACLR_ABI_V1, &context), "create");
    struct Cleanup {
        uint64_t context;
        ~Cleanup() {
            if (context) novaclr_destroy(context);
        }
    } cleanup{context};
    require(!novaclr_load(context, bytes.data(), static_cast<uint32_t>(bytes.size()), &assembly), "load");
    std::vector<uint8_t>().swap(bytes);
    probe(context, assembly, false);
    probe(context, assembly, true);
    require(!novaclr_destroy(context), "destroy");
    cleanup.context = 0;
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.reason << '\n';
    return 1;
} catch (const novaclr::ir::Error& e) {
    std::cerr << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
