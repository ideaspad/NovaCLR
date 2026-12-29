// .NET 10.0.14 x64. ConversionOracle.cs.in supplies independent CLR results
// and physical interface mappings. Only the storage input reaches execute_bits.
#include "vm/typed/linked_conversion.h"
#include "vm/typed/static_interface_target.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
namespace typed = vm::typed;
using E = metadata::ElementType;
using typed::LinkedConversion;
using typed::LinkedTarget;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

LinkedTarget resolve(const typed::Module& core, E tag) {
    metadata::ClosedMethodSpec slot{};
    slot.target_mvid = core.image.mvid;
    slot.target_assembly = core.image.assembly_identity;
    slot.method_token = 0x0600327c;
    slot.referenced_type = slot.declaring_type = core.owners.at(slot.method_token);
    metadata::TypeNode actual;
    actual.kind = tag;
    slot.declaring_arguments.push_back(actual);
    slot.arguments.push_back(actual);
    return typed::static_interface_target(core, slot, tag);
}

void reject(const typed::Module& core, const LinkedTarget& target) {
    try {
        const LinkedConversion invalid(core, target);
    } catch (const metadata::ParseError& e) {
        if (e.status == 5) return;
        throw;
    }
    throw std::runtime_error("accepted an incompatible closure or local");
}

struct Trace {
    const metadata::Method* root;
    uint32_t entries = 0;
    uint32_t calls = 0;
    bool valid = true;
};

void entered(void* state, const metadata::Method& method, uint32_t depth) noexcept {
    auto& trace = *static_cast<Trace*>(state);
    const auto n = trace.entries++;
    trace.valid &= trace.calls == n && (n ? (depth == 2 && method.type == "System.Type") :
                                           (depth == 1 && &method == trace.root));
}

void called(void* state, const metadata::Method& method, const ir::Instruction& ins,
            const metadata::Method& child) noexcept {
    auto& trace = *static_cast<Trace*>(state);
    constexpr uint32_t offsets[] = {5, 15, 20};
    const auto n = trace.calls++;
    trace.valid &= n < 3 && &method == trace.root && ins.op == ir::Op::Call &&
                   ins.il_offset == offsets[n] && ins.immediate == child.token &&
                   child.name == (n == 2 ? "op_Equality" : "GetTypeFromHandle");
}

#ifdef NOVACLR_BCL_AUDIT
const metadata::Image* observed = nullptr;
uint32_t root_token = 0;
uint32_t events = 0;

extern "C" void priority_linked(const uint8_t* source, uint32_t caller, uint32_t il, uint32_t operand,
                                const uint8_t* target, uint32_t callee, const char* type, const char* name,
                                const char* event) {
    if (!observed) return;
    constexpr uint32_t offsets[] = {5, 15, 20};
    const auto n = events / 2;
    check(n < 3 && source == observed->sha256.data() && source == target && caller == root_token &&
          il == offsets[n] && operand == callee && std::string_view(type) == "System.Type" &&
          std::string_view(name) == (n == 2 ? "op_Equality" : "GetTypeFromHandle") &&
          std::string_view(event) == (events % 2 ? "return" : "enter"), "incorrect managed audit");
    ++events;
}
#endif

struct Case {
    E tag, other;
    unsigned sequential;
};

void verify(const typed::Module& core, Case test, std::istream& rows) {
    const auto mapped = resolve(core, test.tag);
    check(mapped.arguments.declaring.empty() == (test.tag != E::Char), "incorrect declaring scope");
    auto bad = mapped;
    bad.arguments.method = {static_cast<uint8_t>(test.other)};
    reject(core, bad);
    bad = mapped;
    if (bad.arguments.declaring.empty()) bad.arguments.declaring = bad.arguments.method;
    else bad.arguments.declaring.clear();
    reject(core, bad);
    const LinkedConversion plan(core, mapped);
    interp::Options options;
    options.max_depth = 2;
    options.budget = 24;
    Trace trace{mapped.method};
    options.on_enter = entered;
    options.on_call = called;
    options.user = &trace;
    constexpr uint64_t sentinel = 0xdecafbad99887766ull;
    uint64_t output = sentinel;
    const auto mismatch = plan.execute_bits(test.other, 1, output, options);
    check(mismatch.status == 2 && !mismatch.steps && !trace.entries && output == sentinel, "wrong argument tag");
    if (test.tag != E::I4) {
        const auto narrow = plan.execute(-1, options);
        check(narrow.status == 2 && !narrow.steps && !trace.entries, "accepted Int32 shortcut");
    }
    options.budget = 23;
    const auto limited = plan.execute_bits(test.tag, UINT64_MAX, output, options);
    check(limited.status == 7 && limited.steps == 23 && limited.method == mapped.method &&
          limited.image == &core.image && limited.il_offset + 1 == mapped.method->il_size &&
          output == sentinel, "published partial output or lost provenance");
    options.budget = 24;
#ifdef NOVACLR_BCL_AUDIT
    observed = &core.image;
    root_token = mapped.method->token;
#endif
    const unsigned count = test.sequential + 16;
    for (unsigned n = 0; n < count; ++n) {
        unsigned tag, token;
        uint64_t raw, expected;
        check(bool(rows >> std::dec >> tag >> std::hex >> token >> raw >> expected), "missing oracle row");
        check(tag == static_cast<unsigned>(test.tag) && token == mapped.method->token &&
              (n >= test.sequential || raw == n), "oracle type, MethodDef or input mismatch");
        trace = {mapped.method};
        output = sentinel;
        const auto result = plan.execute_bits(test.tag, raw, output, options);
        check(!result.status && result.steps == 24 && trace.valid && trace.calls == 3 && trace.entries == 4,
              "incorrect conversion path");
        if (output != expected) {
            std::cerr << "tag=" << tag << " input=" << raw << " expected=" << expected << " got=" << output << '\n';
            throw std::runtime_error("conversion mismatch");
        }
#ifdef NOVACLR_BCL_AUDIT
        check(events == 6, "missing managed audit");
        events = 0;
#endif
    }
#ifdef NOVACLR_BCL_AUDIT
    observed = nullptr;
#endif
    std::cout << "PASS " << static_cast<unsigned>(test.tag) << " " << mapped.method->type << " "
              << std::hex << mapped.method->token << std::dec << " rows=" << count << '\n';
}

// Swap the fat header's local signature for a same-stack-width storage type.
// The ordinary parser can read both. Only exact closed storage may be executed.
void wrong_local(const typed::Module& core, E source, E replacement) {
    const auto& method = *resolve(core, source).method;
    const auto& other = *resolve(core, replacement).method;
    check(method.local_signature && other.local_signature && method.local_signature != other.local_signature &&
          method.il_offset >= method.body_offset + 12, "ineffective local control");
    auto bytes = core.image.bytes;
    for (unsigned n = 0; n < 4; ++n) {
        bytes.at(method.body_offset + 8 + n) = static_cast<uint8_t>(other.local_signature >> (8 * n));
    }
    const auto changed = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module next(changed);
    reject(next, resolve(next, source));
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3 && sizeof(void*) == 8, "expected CoreLib.dll and ConversionOracle.tsv on x64");
    std::ifstream file(argv[1], std::ios::binary);
    std::ifstream rows(argv[2]);
    check(file && rows, "cannot read input");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module core(image);
    constexpr std::array<Case, 11> cases{{
        {E::Char, E::U2, 65536}, {E::I1, E::U1, 256}, {E::U1, E::I1, 256},
        {E::I2, E::U2, 65536}, {E::U2, E::Char, 65536}, {E::I4, E::U4, 256}, {E::U4, E::I4, 256},
        {E::I8, E::NativeInt, 256}, {E::U8, E::NativeUInt, 256},
        {E::NativeInt, E::I8, 256}, {E::NativeUInt, E::U8, 256}
    }};
    for (const auto& test : cases) verify(core, test, rows);
    rows >> std::ws;
    check(rows.eof(), "extra oracle data");
    wrong_local(core, E::Char, E::U2);
    wrong_local(core, E::I1, E::U1);
    wrong_local(core, E::I8, E::U8);
    wrong_local(core, E::NativeUInt, E::U8);
    std::cout << "PASS 11 closures, 198832 CLR results, 4 wrong local types\n";
    return 0;
} catch (const novaclr::metadata::ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << '\n';
    return 1;
} catch (const novaclr::ir::Error& e) {
    std::cerr << e.status << " at " << std::hex << e.token << " IL_" << e.il_offset << " " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
