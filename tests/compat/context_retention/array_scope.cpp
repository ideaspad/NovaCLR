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

std::vector<uint8_t> read_image(const char* path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input);
    std::vector<uint8_t> data{std::istreambuf_iterator<char>(input), {}};
    CHECK(!data.empty() && data.size() <= UINT32_MAX);
    return data;
}

void check_projection(const char* app, const char* facade, const char* core) {
    namespace typed = novaclr::vm::typed;
    using typed::Kind;
    const auto parse = [](const char* path) {
        const auto bytes = read_image(path);
        return novaclr::metadata::parse_image(bytes.data(), bytes.size());
    };
    const auto image = parse(app), runtime = parse(facade), framework = parse(core);
    const auto entry = std::find_if(image.methods.begin(), image.methods.end(), [](const auto& method) {
        return method.type == "ArrayScope" && method.name == "Repeat";
    });
    CHECK(entry != image.methods.end());
    typed::ModuleIndex index;
    auto plan = index.compile(image, *entry, {&image, &runtime, &framework});
    const typed::Module module(image);
    const auto source = [&](Kind kind) -> const typed::Function& {
        for (const auto& item : plan.methods) {
            const auto& fn = item.second;
            if (fn.method->name == "Source" && fn.signature.result.kind == kind) return fn;
        }
        throw std::runtime_error("missing specialized array factory caller");
    };
    const auto& first = source(Kind::LongArray);
    const auto& second = source(Kind::ULongArray);
    CHECK(first.method == second.method && first.method_arguments != second.method_arguments);
    const auto one = first.code.front().operand;
    const auto two = second.code.front().operand;
    const auto token = plan.calls.at(one).method;
    CHECK(one != two && token == plan.calls.at(two).method && (token >> 24) == 43);
    const auto* a = plan.dependencies->array_empty(image, token, &first);
    const auto* b = plan.dependencies->array_empty(image, token, &second);
    CHECK(a && b && a->field_key() != b->field_key() && !plan.dependencies->array_empty(image, token));

    // A shared MethodSpec and matching stack widths cannot authorize a
    // substituted call or a changed operation in the same cached plan.
    auto& call = plan.calls.at(one);
    const auto original = call;
    const auto reject = [&] {
        try {
            typed::verify(module, plan, first);
        } catch (const novaclr::ir::Error& error) {
            CHECK(error.status == 3 && error.token == first.method->token &&
                  error.il_offset == first.code.front().il);
            call = original;
            return;
        }
        throw std::runtime_error("accepted a mismatched array projection");
    };
    call = plan.calls.at(two);
    reject();
    call.builtin = typed::Builtin::ArrayEmpty;
    reject();
    typed::verify(module, plan, first);
    typed::verify(module, plan, second);

    const auto compile = [&](std::string_view name) {
        const auto found = std::find_if(image.methods.begin(), image.methods.end(), [&](const auto& method) {
            return method.type == "ArrayScope" && method.name == name;
        });
        CHECK(found != image.methods.end());
        return index.compile(image, *found, {&image, &runtime, &framework});
    };
    auto local = compile("MarkerLength");
    const auto closed = compile("BoxLength");
    const auto binding = [&](const typed::Plan& target) {
        CHECK(target.calls.size() == 1);
        return target.dependencies->array_empty(image, target.calls.begin()->first);
    };
    const auto* marker = binding(local);
    const auto* box = binding(closed);
    CHECK(marker && box && marker->result() == Kind::ObjectArray && box->result() == marker->result());
    CHECK(marker->type().token && box->type().token && marker->field_key() != box->field_key());
    const auto& body = local.methods.at(local.entry);
    auto& projected = local.calls.begin()->second.signature.result;
    const auto refuse = [&](typed::Type changed) {
        projected = changed;
        try {
            typed::verify(module, local, body);
        } catch (const novaclr::ir::Error& error) {
            CHECK(error.status == 3 && error.token == body.method->token &&
                  error.il_offset == body.code.front().il);
            projected = marker->type();
            return;
        }
        throw std::runtime_error("lost named element identity");
    };
    refuse(box->type());
    refuse({Kind::ObjectArray});
    typed::verify(module, local, body);

    // Abort just after stsfld. A retry still needs the .cctor frame.
    typed::StaticState state;
    const int32_t arg = 37;
    const auto attempt = [&](uint32_t budget, uint32_t depth, bool success) {
        try {
            const auto value = typed::execute(local, &arg, 1, budget, depth, &state);
            CHECK(success && value == arg);
        } catch (const novaclr::ir::Error& error) {
            CHECK(!success && error.status == 7);
            if (budget == 5) {
                CHECK(error.token == marker->initializer().method->token);
                CHECK(error.il_offset == marker->initializer().code.back().il);
            }
        }
    };
    attempt(5, 3, false);
    attempt(64, 2, false);
    attempt(64, 3, true);
    attempt(64, 2, true);
    std::cout << "Verified named element tokens, interrupted initialization and retry\n";
}

uint64_t load(uint64_t context, const char* path) {
    const auto data = read_image(path);
    uint64_t assembly = 0;
    CHECK(!novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &assembly));
    return assembly;
}

void run(uint64_t context, uint64_t assembly, const char* type, const char* name,
         uint32_t depth, int32_t expected_status, int32_t expected_mask = 0) {
    uint64_t method = 0;
    CHECK(!novaclr_resolve(context, assembly, type, name, "i32(i32)", &method));
    novaclr::interp::Options options;
    options.max_depth = depth;
    const int32_t input = 93;
    int32_t output = -12345;
    const auto status = novaclr::host::invoke(context, method, &input, 1, &output, options);
    std::cout << type << '.' << name << " depth " << depth << " status " << status
              << " output " << output << '\n';
    if (status || status != expected_status) {
        char detail[1024]{};
        uint32_t required = 0;
        novaclr_diagnostic(detail, sizeof detail, &required);
        if (status != expected_status) std::cerr << detail << '\n';
        const std::string_view text(detail);
        if (status == 5) CHECK(text.find("private result is not a shared static array") != text.npos);
        if (status == 7) CHECK(text.find("array initializer call depth") != text.npos);
    }
    CHECK(status == expected_status);
    CHECK(output == (status ? -12345 : (input ^ expected_mask)));
}
} // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 5);
    check_projection(argv[1], argv[3], argv[4]);
    for (int generation = 0; generation < 2; ++generation) {
        uint64_t context = 0;
        CHECK(!novaclr_create(NOVACLR_ABI_V1, &context));
        load(context, argv[3]);
        load(context, argv[4]);
        const auto caller = load(context, argv[1]);
        run(context, caller, "ArrayScope", "MarkerLength", 2, 7);
        run(context, caller, "ArrayScope", "MarkerLength", 3, 0);
        run(context, caller, "ArrayScope", "MarkerLength", 2, 0);
        run(context, caller, "ArrayScope", "BoxLength", 2, 7);
        run(context, caller, "ArrayScope", "BoxLength", 3, 0);
        run(context, caller, "ArrayScope", "BoxLength", 2, 0);
        run(context, caller, "ArrayScope", "Longs", 2, 7);
        run(context, caller, "ArrayScope", "Longs", 3, 0);
        run(context, caller, "ArrayScope", "Numbers", 2, 7);
        run(context, caller, "ArrayScope", "Numbers", 3, 0);
        run(context, caller, "ArrayScope", "Objects", 2, 7);
        run(context, caller, "ArrayScope", "Objects", 3, 0);
        const auto peer = load(context, argv[2]);
        run(context, peer, "ArrayPeer", "MarkerLength", 2, 7);
        run(context, peer, "ArrayPeer", "MarkerLength", 3, 0);
        run(context, peer, "ArrayPeer", "MarkerLength", 2, 0);
        run(context, peer, "ArrayPeer", "BoxLength", 2, 7);
        run(context, peer, "ArrayPeer", "BoxLength", 3, 0);
        run(context, peer, "ArrayPeer", "BoxLength", 2, 0);
        run(context, peer, "ArrayPeer", "Longs", 2, 0);
        run(context, peer, "ArrayPeer", "Numbers", 2, 0);
        run(context, peer, "ArrayPeer", "Bytes", 2, 7);
        run(context, peer, "ArrayPeer", "Bytes", 3, 0);
        run(context, caller, "ArrayScope", "Bytes", 2, 0);
        run(context, peer, "ArrayPeer", "Objects", 2, 0);
        run(context, peer, "ArrayPeer", "Texts", 2, 7);
        run(context, peer, "ArrayPeer", "Texts", 3, 0);
        run(context, caller, "ArrayScope", "Texts", 2, 0);
        run(context, caller, "ArrayScope", "Named", 64, 0, 15);
        run(context, caller, "ArrayScope", "Closed", 64, 0, 15);
        run(context, caller, "ArrayScope", "Nested", 64, 0, 15);
        run(context, caller, "ArrayScope", "Interface", 64, 0, 15);
        run(context, caller, "ArrayScope", "NamedFault", 64, 0, 15);
        run(context, caller, "ArrayScope", "ReferenceArgs", 64, 0, 15);
        run(context, caller, "ArrayScope", "NamedPeer", 64, 0, 15);
        run(context, caller, "ArrayScope", "NamedReload", 64, 0, 15);
        run(context, caller, "ArrayScope", "RejectNamed", 64, 5);
        run(context, caller, "ArrayScope", "MarkerLength", 2, 0);
        run(context, caller, "ArrayScope", "Wides", 64, 0, 15);
        run(context, caller, "ArrayScope", "Narrows", 64, 0, 15);
        run(context, caller, "ArrayScope", "Medium", 64, 0, 15);
        run(context, caller, "ArrayScope", "Repeat", 64, 0, 15);
        run(context, caller, "ArrayScope", "Owners", 64, 0, 15);
        run(context, caller, "ArrayScope", "Vectors", 64, 0, 15);
        run(context, caller, "ArrayScope", "Forwarded", 64, 0, 15);
        run(context, caller, "ArrayScope", "WidePeer", 64, 0, 15);
        run(context, caller, "ArrayScope", "RejectLongs", 64, 5);
        run(context, caller, "ArrayScope", "Numeric", 64, 0, 15);
        run(context, caller, "ArrayScope", "Bounds", 64, 0, 15);
        run(context, caller, "ArrayScope", "RejectBytes", 64, 5);
        run(context, caller, "ArrayScope", "RejectInts", 64, 5);
        run(context, peer, "ArrayPeer", "Bytes", 2, 0);
        run(context, caller, "ArrayScope", "Cross", 64, 0, 15);
        run(context, caller, "ArrayScope", "Isolated", 64, 0, 15);
        run(context, caller, "ArrayScope", "Reload", 64, 0, 15);
        run(context, caller, "ArrayScope", "RejectText", 64, 5);
        run(context, caller, "ArrayScope", "Reject", 64, 5);
        run(context, caller, "ArrayScope", "Objects", 2, 0);
        CHECK(!novaclr_destroy(context));
    }
    std::cout << "Verified shared arrays and fresh host generations\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
