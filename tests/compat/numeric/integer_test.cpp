#include "bcl/net10/integer.h"

#ifdef NOVACLR_NUMERIC_CORELIB
#include "metadata/member_ref.h"
#include "vm/managed_calls.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <vector>
#endif

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

namespace {

using novaclr::bcl::IntegerOp;
using novaclr::bcl::integer_call;

constexpr int32_t sentinel = 0x13579bdf;
constexpr size_t managed_count = 6;
constexpr size_t operation_count = 17;

void check(IntegerOp op, int32_t x, int32_t y, int32_t z, int32_t expected,
           std::string_view error = "-") {
    const int32_t args[]{x, y, z};
    int32_t out = sentinel;
    const char* reason = integer_call(op, args, out);
    if (error != (reason ? reason : "-") || out != (error == "-" ? expected : sentinel)) {
        std::cerr << "op=" << static_cast<uint32_t>(op) << " args=" << x << ',' << y << ',' << z
                  << " expected=" << expected << ' ' << error << " actual=" << out << ' '
                  << (reason ? reason : "-") << '\n';
        std::exit(1);
    }
}

void check_boundaries() {
    using Op = IntegerOp;
    for (uint32_t retired = 1; retired <= managed_count; ++retired) {
        check(static_cast<Op>(retired), INT32_MIN, INT32_MAX, 0, 0, "System.NotSupportedException");
    }
    check(Op::LeadingZeroCount, 0, 0, 0, 32);
    check(Op::TrailingZeroCount, 0, 0, 0, 32);
    check(Op::TrailingZeroCount, INT32_MIN, 0, 0, 31);
    check(Op::PopCount, -1, 0, 0, 32);
    check(Op::RotateLeft, 1, -1, 0, INT32_MIN);
    check(Op::RotateRight, 1, 33, 0, INT32_MIN);
    check(Op::RotateLeft, -7, INT32_MIN, 0, -7);
    check(Op::RotateRight, INT32_MIN, 32, 0, INT32_MIN);
    check(Op::Log2, 0, 0, 0, 0);
    check(Op::Log2, -1, 0, 0, 0, "System.ArgumentOutOfRangeException");
    check(Op::IsPow2, INT32_MIN, 0, 0, 0);
    check(Op::IsPow2, 0, 0, 0, 0);
    check(Op::IsPow2, 1 << 30, 0, 0, 1);
    check(Op::UnsignedLog2, INT32_MIN, 0, 0, 31);
    check(Op::UnsignedIsPow2, INT32_MIN, 0, 0, 1);
    check(Op::RoundUpToPowerOf2, 0, 0, 0, 0);
    check(Op::RoundUpToPowerOf2, INT32_MAX, 0, 0, INT32_MIN);
    check(Op::RoundUpToPowerOf2, INT32_MIN, 0, 0, INT32_MIN);
    check(Op::RoundUpToPowerOf2, INT32_MIN + 1, 0, 0, 0);
    check(Op::ReverseEndianness, 0x12345678, 0, 0, 0x78563412);
    check(Op::ReverseEndianness, 128, 0, 0, INT32_MIN);
    check(static_cast<Op>(0), 0, 0, 0, 0, "System.NotSupportedException");
    int32_t out = sentinel;
    if (!integer_call(Op::PopCount, nullptr, out) || out != sentinel) {
        std::exit(1);
    }
    int32_t alias[]{5, 3};
    if (integer_call(Op::RotateLeft, alias, alias[1]) || alias[1] != 40) {
        std::exit(1);
    }
}

#ifdef NOVACLR_NUMERIC_CORELIB
using namespace novaclr;

metadata::Image read_image(const char* path, std::string_view name) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    auto image = metadata::parse_image(bytes.data(), bytes.size());
    if (image.assembly_name != name) {
        std::cerr << "Expected assembly " << name << " at " << path << '\n';
        std::exit(1);
    }
    return image;
}

// The SDK remains the sole oracle. Resolve the C# callers through their
// System.Runtime facade, keeping all three images alive for every plan.
struct Managed {
    metadata::Image caller, runtime, core;
    std::array<vm::typed::Plan, managed_count> plans;
    std::array<const vm::typed::Function*, managed_count> helpers{};

    Managed(const char* client_path, const char* facade_path, const char* core_path)
        : caller(read_image(client_path, "Reference")),
          runtime(read_image(facade_path, "System.Runtime")),
          core(read_image(core_path, "System.Private.CoreLib")) {
        vm::typed::ModuleIndex index;
        const char* names[]{"Abs", "Sign", "Max", "Min", "Clamp", "CopySign"};
        const char* signatures[]{"i32(i32)", "i32(i32)", "i32(i32,i32)", "i32(i32,i32)",
                                 "i32(i32,i32,i32)", "i32(i32,i32)"};
        for (size_t i = 0; i < plans.size(); ++i) {
            const metadata::Method* method = nullptr;
            if (metadata::resolve_method(caller, "Int32Calls", names[i], signatures[i], method)) {
                std::cerr << "Missing Int32Calls." << names[i] << '\n';
                std::exit(1);
            }
            auto& plan = plans[i];
            plan = index.compile(caller, *method, {&caller, &runtime, &core});
            if (plan.entry != method->token || !original(plan, names[i], helpers[i])) {
                std::cerr << "Expected managed CoreLib call to Int32." << names[i] << '\n';
                std::exit(1);
            }
        }
    }

    const vm::typed::LinkedFunction* math(const vm::typed::LinkedFunction& from,
                                          std::string_view name) const {
        for (const auto& item : from.edges) {
            const auto& edge = item.second;
            if (edge.kind != vm::typed::LinkedKind::Call || !edge.target) continue;
            const auto& fn = edge.target->function;
            if (fn.origin == &core && fn.method->type == "System.Math" && fn.method->name == name) {
                return edge.target;
            }
        }
        return nullptr;
    }

    bool original(const vm::typed::Plan& plan, std::string_view name,
                  const vm::typed::Function*& helper) const {
        if (plan.image != &caller || !plan.dependencies || plan.calls.size() != 1) return false;
        const auto& entry = plan.methods.at(plan.entry);
        const auto& call = *plan.calls.begin();
        const auto member = call.second.method;
        metadata::MemberIdentity ref;
        if (call.second.builtin != vm::typed::Builtin::None || member != call.first ||
            metadata::read_member_identity(caller, member, ref) ||
            ref.type != "System.Int32" || ref.name != name) return false;
        // Each non-generic Int32Calls wrapper contains one direct MemberRef.
        // Use its verified caller scope and reject another registry, image
        // or token even when the same three assemblies are loaded.
        if (std::count_if(entry.code.begin(), entry.code.end(), [&](const auto& ins) {
                return ins.op == 0x28 && ins.operand == call.first;
            }) != 1) return false;
        const vm::ManagedCalls other({&caller, &runtime, &core});
        const auto bound = [&](const auto& graph, const auto&... scope) {
            const auto* owner = plan.dependencies.get();
            return graph.matches(owner, caller, member, scope...) &&
                   !graph.matches(&other, caller, member, scope...) &&
                   !graph.matches(owner, runtime, member, scope...) &&
                   !graph.matches(owner, caller, plan.entry, scope...);
        };
        if (name == "Abs" || name == "Clamp" || name == "CopySign") {
            const auto linked = plan.linked_calls.find(call.first);
            if (linked == plan.linked_calls.end() || plan.external.count(call.first) ||
                !linked->second || !bound(*linked->second, entry)) return false;
            const auto& root = linked->second->root();
            if (root.function.origin != &core || root.function.method->type != ref.type ||
                root.function.method->name != name) return false;
            const auto* body = name == "CopySign" ? &root : math(root, name);
            const auto* thrower = name == "Clamp" ? "ThrowMinMaxException" : "ThrowNegateTwosCompOverflow";
            const auto* target = body ? math(*body, thrower) : nullptr;
            if (!target) return false;
            helper = &target->function;
            return true;
        }
        const auto external = plan.external.find(call.first);
        if (external == plan.external.end() || plan.linked_calls.count(call.first) ||
            !external->second || !bound(*external->second)) return false;
        const auto& functions = external->second->program().functions;
        return functions.size() == 2 && functions.front().image == &core &&
               functions.front().method->type == "System.Int32" && functions.front().method->name == name &&
               functions.back().image == &core && functions.back().method->type == "System.Math" &&
               functions.back().method->name == name;
    }

    bool matches(uint32_t op, const int32_t* args, int32_t expected, std::string_view error) const {
        const auto& plan = plans.at(op - 1);
        const auto count = plan.methods.at(plan.entry).method->parameter_count;
        try {
            const auto actual = vm::typed::execute(plan, args, count, 1000, 64);
            if (error == "-" && actual == expected) return true;
            std::cerr << "actual value=" << actual << ' ';
        } catch (const ir::Error& fault) {
            const auto* helper = helpers.at(op - 1);
            if (fault.status == 6 && fault.reason && error != "-" && fault.reason == error &&
                fault.image == &core && helper && helper->method->token == fault.token) {
                for (const auto& ins : helper->code) {
                    if (ins.op == 0x7a && ins.il == fault.il_offset) return true;
                }
            }
            std::cerr << "status=" << fault.status << " actual=" << fault.reason
                      << " token=" << fault.token << " IL=" << fault.il_offset << ' ';
        }
        return false;
    }
};
#endif

void compare_vectors(char* argv[]) {
#ifdef NOVACLR_NUMERIC_CORELIB
    const Managed managed(argv[2], argv[3], argv[4]);
    size_t managed_rows = 0;
    size_t managed_throws = 0;
#endif
    std::ifstream input(argv[1]);
    constexpr size_t cases = (16 * 16 * 2 + 4096) * operation_count;
    size_t native_rows = 0;
    for (size_t i = 0; i < cases; ++i) {
        uint32_t op;
        int32_t x, y, z, expected;
        std::string error;
        if (!(input >> op >> x >> y >> z >> expected >> error) || op != 1 + i % operation_count) {
            std::cerr << "Malformed or truncated reference at row " << i + 1 << '\n';
            std::exit(1);
        }
        if (op <= managed_count) {
#ifdef NOVACLR_NUMERIC_CORELIB
            const int32_t args[]{x, y, z};
            if (!managed.matches(op, args, expected, error)) {
                std::cerr << "CoreLib mismatch at row " << i + 1 << " op=" << op << " args="
                          << x << ',' << y << ',' << z << " expected=" << expected << ' ' << error << '\n';
                std::exit(1);
            }
            ++managed_rows;
            if (error != "-") ++managed_throws;
#endif
        } else {
            check(static_cast<IntegerOp>(op), x, y, z, expected, error);
            ++native_rows;
        }
    }
    input >> std::ws;
    if (!input.eof() || input.bad()) {
        std::exit(1);
    }
#ifdef NOVACLR_NUMERIC_CORELIB
    std::cout << "Managed CoreLib rows " << managed_rows << '\n';
    std::cout << "Verified CoreLib throws " << managed_throws << '\n';
    std::cout << "Compared " << managed_rows + native_rows << " .NET 10 integer results and exceptions\n";
#else
    std::cout << "Compared " << native_rows << " native rows. Run linked replay for CoreLib rows.\n";
#endif
}

}  // namespace

int main(int argc, char** argv) {
    check_boundaries();
#ifdef NOVACLR_NUMERIC_CORELIB
    if (argc != 1 && argc != 5) return 2;
    try {
        if (argc == 5) compare_vectors(argv);
    } catch (const novaclr::ir::Error& error) {
        std::cerr << "status=" << error.status << " token=" << error.token
                  << " IL=" << error.il_offset << ' ' << error.reason << '\n';
        return 1;
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << "metadata offset=" << error.offset << ' ' << error.reason << '\n';
        return 1;
    }
#else
    if (argc > 2) return 2;
    if (argc == 2) compare_vectors(argv);
#endif
    std::cout << "TASK-016 integer checks OK\n";
    return 0;
}
