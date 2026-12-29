// Windows x64 .NET 10.0.14 physical-body checks. The public ABI never accepts
// a caller-supplied physical target. Use the matching runtime directory.
#include "vm/typed/linked_conversion.h"

#include "metadata/linked_generic.h"
#include "vm/typed/static_interface_target.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
namespace typed = vm::typed;
using metadata::Image;
using metadata::Method;
using typed::LinkedConversion;
using typed::LinkedTarget;

constexpr uint32_t entry = 0x060016b0, handle = 0x06000a81, equal = 0x06000b35;
constexpr uint32_t calls[] = {5, 15, 20};
constexpr uint32_t children[] = {handle, handle, equal};

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Trace {
    bool valid = true;
    unsigned enters = 0;
    unsigned edges = 0;
    unsigned polls = 0;
};

void entered(void* data, const Method& method, uint32_t depth) noexcept {
    auto& trace = *static_cast<Trace*>(data);
    const auto i = trace.enters++;
    trace.valid &= i < 4 && method.token == (i ? children[i - 1] : entry) &&
                   depth == (i ? 2u : 1u) && trace.edges == i;
}

void called(void* data, const Method& method, const ir::Instruction& ins, const Method& target) noexcept {
    auto& trace = *static_cast<Trace*>(data);
    const auto i = trace.edges++;
    trace.valid &= i < 3 && method.token == entry && ins.op == ir::Op::Call && ins.il_offset == calls[i] &&
                   ins.immediate == children[i] && target.token == children[i] && trace.polls == i + 1;
}

void poll(void* data, const Method& method, const ir::Instruction& ins, uint32_t depth) noexcept {
    auto& trace = *static_cast<Trace*>(data);
    const auto i = trace.polls++;
    trace.valid &= i < 3 && depth == 1 && method.token == entry && ins.il_offset == calls[i];
}

#ifdef NOVACLR_BCL_AUDIT
const uint8_t* expected_hash = nullptr;
unsigned events = 0;
bool observing = false;
extern "C" void priority_linked(const uint8_t* source, uint32_t caller, uint32_t il, uint32_t operand,
                                const uint8_t* target, uint32_t callee, const char* type, const char* name,
                                const char* event) {
    if (!observing) return;
    const auto i = events / 2;
    check(i < 3 && source == expected_hash && target == source && caller == entry && il == calls[i] &&
          operand == children[i] && callee == operand && std::string_view(type) == "System.Type" &&
          std::string_view(name) == (i == 2 ? "op_Equality" : "GetTypeFromHandle") &&
          std::string_view(event) == (events % 2 ? "return" : "enter"), "wrong audit event");
    ++events;
}
#endif

LinkedTarget target(const Image& image) {
    return {&image, &image.methods.at((entry & 0xffffff) - 1), {{}, {8}}};
}

template<class F>
void rejects(F action, int expected = 5) {
    try {
        action();
    } catch (const metadata::ParseError& e) {
        if (e.status != expected) throw;
        return;
    } catch (const ir::Error& e) {
        if (e.status != expected || !e.image) throw;
        return;
    }
    throw std::runtime_error("conversion accepted an invalid target");
}

Image load(const std::filesystem::path& file_name) {
    std::ifstream file(file_name, std::ios::binary);
    check(bool(file), "missing runtime assembly");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

LinkedTarget resolve(const typed::Module& core, const std::filesystem::path& runtime) {
    const auto linq = load(runtime / "System.Linq.dll");
    const auto facade = load(runtime / "System.Runtime.dll");
    const typed::Module source(linq);
    const metadata::PeView pe(facade.bytes);
    const metadata::Tables tables(pe);
    metadata::AssemblyCatalog catalog;
    catalog.add(source.pe, source.tables, &linq);
    catalog.add(pe, tables, &facade);
    catalog.add(core.pe, core.tables, &core.image);
    typed::Function sum;
    sum.method = &linq.methods.at(0x112);
    typed::decode(source, sum);
    metadata::TypeNode i4;
    i4.kind = metadata::ElementType::I4;
    for (const auto& ins : sum.code) {
        if (ins.il != 0xcb) continue;
        check(ins.op == 0x28 && ins.constraint == 0x1b000021 && ins.operand == 0x2b000013,
              "unexpected constrained Sum call");
        const auto closed = metadata::close_linked_method_spec(
            source.pe, source.tables, ins.operand, core.pe, core.tables, {}, {i4, i4}, &catalog);
        check(closed.method_token == 0x0600327c, "wrong forwarded declaration");
        const auto mapped = typed::static_interface_target(core, closed, i4.kind);
        const auto expected = target(core.image);
        check(mapped.image == expected.image && mapped.method == expected.method &&
              mapped.arguments == expected.arguments && !mapped.inherited, "wrong physical target");
        return mapped;
    }
    throw std::runtime_error("missing Sum call");
}

void verify(const typed::Module& core, const LinkedTarget& closed) {
    const auto& image = core.image;
    auto reject = [&](LinkedTarget bad) {
        rejects([&] { const LinkedConversion wrong(core, bad); });
    };
    auto bad = closed;
    bad.arguments.method.clear();
    reject(bad);
    bad.arguments.method = {9};
    reject(bad);
    bad.arguments.method = {8, 8};
    reject(bad);
    bad = closed;
    const auto& tables = core.tables;
    for (uint32_t row = 1; row <= tables.count(2); ++row) {
        if (tables.string(tables.get(2, row, 1)) == "DayOfWeek" &&
            tables.string(tables.get(2, row, 2)) == "System") {
            bad.arguments.enum_types.push_back({&image, 0x02000000u | row});
        }
    }
    check(bad.arguments.enum_types.size() == 1, "missing Int32-backed enum");
    reject(bad);
    bad = closed;
    bad.arguments.declaring = {8};
    reject(bad);
    bad = closed;
    bad.inherited = true;
    reject(bad);
    bad = closed;
    bad.method = &image.methods.at(0x16b0); // adjacent CreateSaturating
    reject(bad);
    bad.method = &image.methods.at(0x327b); // static interface declaration
    reject(bad);
    bad.method = &image.methods.at(0x2835); // UInt32.CreateChecked
    reject(bad);
    const auto copy = *closed.method;
    bad.method = &copy;
    reject(bad);
    bad = closed;
    bad.image = nullptr;
    reject(bad);

#ifdef NOVACLR_BCL_AUDIT
    expected_hash = image.sha256.data();
    observing = true;
#endif
    const LinkedConversion plan(core, closed);
    interp::Options options;
    options.budget = 24;
    options.max_depth = 2;
    Trace trace;
    options.user = &trace;
    options.on_enter = entered;
    options.on_call = called;
    options.on_safepoint = poll;
    for (int32_t input : {0, 1, -1, INT32_MIN, INT32_MAX, 123456789, -987654321}) {
        trace = {};
        const auto result = plan.execute(input, options);
        check(!result.status && result.steps == 24 && result.value == input && !result.method &&
              trace.valid && trace.enters == 4 && trace.edges == 3 && trace.polls == 3, "conversion trace");
        std::cout << input << '\t' << result.value << '\n';
#ifdef NOVACLR_BCL_AUDIT
        check(events == 6, "missing managed calls");
        events = 0;
#endif
    }
#ifdef NOVACLR_BCL_AUDIT
    observing = false;
#endif

    struct Step { uint32_t token, il; };
    constexpr std::array<Step, 24> path{{
        {entry, 0}, {entry, 5}, {handle, 0}, {handle, 2}, {handle, 7},
        {entry, 10}, {entry, 15}, {handle, 0}, {handle, 2}, {handle, 7},
        {entry, 20}, {equal, 0}, {equal, 1}, {equal, 2}, {equal, 4}, {equal, 5},
        {entry, 25}, {entry, 27}, {entry, 28}, {entry, 33}, {entry, 38}, {entry, 39},
        {entry, 72}, {entry, 73}
    }};
    for (size_t budget = 0; budget < path.size(); ++budget) {
        options.budget = budget;
        trace = {};
        const auto result = plan.execute(INT32_MIN, options);
        const auto step = path[budget];
        check(result.status == 7 && !result.value && result.steps == budget && trace.valid &&
              result.method == &image.methods.at((step.token & 0xffffff) - 1) &&
              result.il_offset == step.il && result.image == &image, "conversion budget provenance");
    }
    for (uint32_t depth : {0u, 1u}) {
        trace = {};
        options.max_depth = depth;
        const auto result = plan.execute(42, options);
        check(result.status == 7 && !result.value && result.steps == depth * 2 &&
              result.method == closed.method && result.il_offset == depth * 5 &&
              trace.valid && trace.enters == depth && !trace.edges && !trace.polls, "depth limit");
    }
    const auto recovery = plan.execute(42);
    check(!recovery.status && recovery.value == 42 && recovery.steps == 24, "recovery");
}

// Parse a new private image for every perturbation. These test-only variants
// bypass the dependency registry's artifact gate, never runtime verification.
void mutations(const typed::Module& core) {
    const auto& original = core.image;
    const auto& method = *target(original).method;
    auto bytes = original.bytes;
    const auto replace = [&](size_t offset, uint8_t replacement, int status) {
        const auto before = bytes.at(offset);
        check(before != replacement, "ineffective mutation");
        bytes[offset] = replacement;
        const auto changed = metadata::parse_image(bytes.data(), bytes.size());
        bytes[offset] = before;
        const typed::Module module(changed);
        const auto bind = [&] { return LinkedConversion(module, target(changed)); };
        if (status) {
            rejects(bind, status);
        } else {
            // Keep the same closed signature, replace ldarg.0 by ldc.i4.1.
            // A conversion shortcut would return the input instead.
            const auto result = bind().execute(-123);
            check(!result.status && result.value == 1 && result.steps == 24, "ignored original IL");
        }
    };
    // Require a reference type instead of the original numeric constraint.
    const auto& t = core.tables;
    check(t.get(42, 0x48c, 2) == ((entry & 0xffffff) << 1 | 1), "unexpected generic parameter");
    replace(t.offset(42, 0x48c, 1), 4, 5);
    replace(method.il_offset + 27, 0x17, 0);
    replace(method.il_offset + 25, 0x2d, 5); // brtrue.s reaches an unsupported conversion
    replace(method.il_offset + 26, 0x02, 3); // branch into an operand
    replace(method.il_offset + 27, 0x06, 3); // uninitialized local
    replace(method.il_offset + 38, 0x00, 3); // missing stloc.0
    replace(method.il_offset + 34, 0x6f, 5); // wrong unbox.any type
    replace(method.il_offset + 21, 0x36, 5); // wrong System.Type operator
    replace(original.methods.at((handle & 0xffffff) - 1).il_offset + 3, 0xf6, 5); // wrong field
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "expected System.Private.CoreLib.dll");
    const std::filesystem::path path(argv[1]);
    const auto image = load(path);
    const typed::Module module(image);
    verify(module, resolve(module, path.parent_path()));
    mutations(module);
    std::cout << "PASS Sum MethodSpec, 7 values, 11 target rejections, 24 budgets, 2 depth limits, recovery, "
                 "1 changed constraint and 8 IL mutations\n";
    return 0;
} catch (const metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << ": " << e.reason << '\n';
    return 1;
} catch (const ir::Error& e) {
    std::cerr << e.status << " at " << std::hex << e.token << " IL_" << e.il_offset << ": " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
