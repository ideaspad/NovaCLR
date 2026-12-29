// Differential execution of the original Microsoft INumberBase conversion
// bodies. The managed process writes only PE metadata and expected results.
#include "vm/typed/linked_conversion_callsite.h"

#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
namespace interp = novaclr::interp;
namespace ir = novaclr::ir;
using E = ElementType;
using Mode = typed::IntegerConversionMode;
using typed::Module;
constexpr uint32_t mask = 0x00ffffff;
constexpr uint64_t sentinel = 0xa21978ef561cfd34ull;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Image load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    check(input.good(), "missing PE");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), {}};
    return parse_image(bytes.data(), bytes.size());
}

template<class T>
T read(std::istream& stream) {
    T value;
    check(static_cast<bool>(stream.read(reinterpret_cast<char*>(&value), sizeof(value))), "short oracle");
    return value;
}

template<class F>
void rejects(F operation, std::string_view reason = {}) {
    try {
        operation();
    } catch (const ParseError& e) {
        if (e.status < 3 || e.status > 5 || (!reason.empty() && reason != e.reason)) throw;
        return;
    } catch (const ir::Error& e) {
        if ((e.status != 3 && e.status != 5) || (!reason.empty() && reason != e.reason)) throw;
        return;
    }
    throw std::runtime_error("unexpected accepted binding");
}

struct Calls {
    const uint8_t* hash;
    const Method* entry = nullptr;
    const Method* next = nullptr;
    bool valid = true;
    unsigned entered = 0, edges = 0, generic = 0, maximum = 0, polls = 0;
    unsigned half = 0, fields = 0, from_bits = 0, to_bits = 0, bitcasts = 0;
#ifdef NOVACLR_BCL_AUDIT
    std::array<const Method*, interp::depth_limit> stack{};
    uint32_t depth = 0, audited = 0;
    const Method* thrown = nullptr;
    uint32_t location = 0;
#endif
};

#ifdef NOVACLR_BCL_AUDIT
Calls* active = nullptr;
extern "C" void priority_linked(const uint8_t* source, uint32_t caller, uint32_t il, uint32_t operand,
                                const uint8_t* target, uint32_t callee, const char* type, const char* name,
                                const char* event) {
    if (!active) return;
    auto& calls = *active;
    const std::string_view kind(event);
    check(source == calls.hash && target == source && calls.depth < calls.stack.size(), "wrong trace scope");
    if (kind == "enter") {
        check(calls.next && !calls.thrown && operand, "bad audit call");
        calls.stack.at(calls.depth++) = calls.next;
        ++calls.audited;
    }
    check(calls.depth, "audit underflow");
    const auto* method = calls.stack.at(calls.depth - 1);
    check(callee == method->token && method->type == type && method->name == name, "audit identity");
    if (kind == "throw") {
        check(!calls.thrown && !operand && caller == callee, "wrong throw");
        calls.thrown = method;
        calls.location = il;
    } else {
        check(caller == (calls.depth == 1 ? calls.entry : calls.stack.at(calls.depth - 2))->token,
              "audit caller");
        if (kind != "enter") {
            check(kind == (calls.thrown ? "unwind" : "return"), "wrong audit return");
            --calls.depth;
        }
    }
}
#endif

void enter(void* user, const Method& method, uint32_t depth) noexcept {
    auto& trace = *static_cast<Calls*>(user);
    if (!trace.entered) trace.entry = &method;
    else trace.valid &= trace.next == &method;
    trace.next = nullptr;
    trace.valid &= (depth == 1) == (trace.entered == 0) && trace.edges == trace.entered;
    if (depth > trace.maximum) trace.maximum = depth;
    if (method.type == "System.Half" && method.name == "op_Explicit") ++trace.half;
    if (method.type == "System.BitConverter") {
        if (method.name == "HalfToInt16Bits") ++trace.fields;
        if (method.name == "UInt32BitsToSingle") ++trace.from_bits;
        if (method.name == "SingleToUInt32Bits") ++trace.to_bits;
    }
    ++trace.entered;
}

void call(void* user, const Method& caller, const ir::Instruction& ins, const Method& callee) noexcept {
    auto& trace = *static_cast<Calls*>(user);
    trace.valid &= !trace.next && ins.op == ir::Op::Call && ins.il_offset < caller.il_size && callee.il_size;
    trace.next = &callee;
    if (ins.immediate >> 24 == 43) ++trace.generic;
    ++trace.edges;
}

void poll(void* user, const Method& caller, const ir::Instruction& ins, uint32_t depth) noexcept {
    auto& trace = *static_cast<Calls*>(user);
    trace.valid &= depth && depth <= trace.maximum && ins.il_offset < caller.il_size;
    if (ins.op == ir::Op::Intrinsic) {
        trace.valid &= ins.target >> 24 == 43 && ins.immediate == static_cast<uint32_t>(typed::LinkedKind::BitCast) &&
                       caller.type == "System.BitConverter";
        ++trace.bitcasts;
    }
    ++trace.polls;
}

struct Stats {
    size_t inputs = 0, overflow = 0, calls = 0, generic = 0, bits = 0;
    std::set<std::pair<uint8_t, uint8_t>> routes;
};

// Deliberately altered in-memory copies are separate negative controls.
// No changed PE contributes an expected value or a coverage count.
void mutations(const Module& core, const TypeNode& half) {
    const auto& image = core.image;
    const MethodSignatureReader reader(core.pe, core.tables);
    size_t shift = 0, field = 0, bitcast = 0, modifier = 0;
    uint32_t reversed = 0;
    for (const auto& method : image.methods) {
        const bool op = method.type == "System.Half" && method.name == "op_Explicit" &&
                        reader.read(method.token).signature.children.at(0).kind == E::R4;
        if (!op && (method.type != "System.BitConverter" || (method.name != "HalfToInt16Bits" &&
            method.name != "UInt32BitsToSingle" && method.name != "SingleToUInt32Bits"))) continue;
        typed::Function fn;
        fn.method = &method;
        typed::decode(core, fn);
        for (const auto& ins : fn.code) {
            const auto offset = method.il_offset + ins.il + 1;
            if (op && ins.op == 0x1f && ins.operand == 13) shift = offset;
            if (method.name == "HalfToInt16Bits" && ins.op == 0x7b) field = offset;
            if (method.name == "UInt32BitsToSingle" && ins.op == 0x28) bitcast = offset;
            if (method.name == "SingleToUInt32Bits" && ins.op == 0x28) reversed = ins.operand;
        }
    }
    const auto& t = core.tables;
    for (uint32_t i = 1; i <= t.count(27); ++i) {
        const auto blob = t.blob(t.get(27, i, 0));
        if (!blob.size || image.bytes.at(blob.offset) != static_cast<uint8_t>(E::RequiredModifier)) continue;
        const auto spec = read_type_spec(core.pe, t, 0x1b000000u | i, {64, 64});
        const auto token = spec.type.type_token;
        if (token >> 24 == 2 && t.string(t.get(2, token & mask, 1)) == "UnmanagedType") modifier = blob.offset;
    }
    check(shift && field && bitcast && reversed && modifier, "missing original IL mutation site");
    const auto probe = [&](const std::vector<uint8_t>& bytes) {
        const auto changed = parse_image(bytes.data(), bytes.size());
        const Module module(changed);
        const typed::LinkedHalfConversion plan(module, half, E::R4, Mode::Checked);
        uint64_t value = sentinel;
        const auto result = plan.execute_bits(0x3c00, value);
        check(!result.status, "unexpected mutated operator failure");
        return value;
    };
    auto bytes = image.bytes;
    --bytes.at(shift);
    check(probe(bytes) != 0x3f800000, "original arithmetic IL was bypassed");
    bytes = image.bytes;
    std::memcpy(bytes.data() + bitcast, &reversed, sizeof(reversed));
    rejects([&] { probe(bytes); }, "wrong conversion BitCast");
    bytes = image.bytes;
    bytes.at(field) ^= 1;
    rejects([&] { probe(bytes); }, "wrong conversion value field");
    bytes = image.bytes;
    bytes.at(modifier) = static_cast<uint8_t>(E::OptionalModifier);
    rejects([&] { probe(bytes); }, "unsupported generic argument modifier");
}

void negatives(const Module& source, const Module& core, const AssemblyCatalog& catalog, uint32_t token) {
    TypeNode half;
    half.kind = E::ValueType;
    half.type_token = token;
    for (auto other : {E::ValueType, E::U2}) {
        rejects([&] { typed::LinkedScalarConversion plan(core, E::ValueType, other); });
    }
    for (uint32_t invalid : {0u, token | 0x01000000u, 0x02ffffffu}) {
        auto wrong = half;
        wrong.type_token = invalid;
        rejects([&] { typed::LinkedHalfConversion plan(core, wrong, E::R4, Mode::Checked); });
    }
    auto wrong = half;
    wrong.kind = E::U2;
    rejects([&] { typed::LinkedHalfConversion plan(core, wrong, E::R4, Mode::Checked); });
    wrong = half;
    wrong.children.push_back(half);
    rejects([&] { typed::LinkedHalfConversion plan(core, wrong, E::I4, Mode::Checked); });
    unsigned cases = 0;
    for (const auto& method : source.image.methods) {
        if (method.name != "Checked" && method.name != "OtherValue" && method.name != "OtherScalar") continue;
        typed::Function body;
        body.method = &method;
        typed::decode(source, body);
        const auto il = body.code.at(1).il;
        const typed::LinkedArguments args{{}, {12}};
        if (method.name == "Checked") {
            rejects([&] { typed::LinkedConversionCallsite site(source, method, il, args, catalog, core); });
            rejects([&] { typed::LinkedHalfConversionCallsite site(source, method, il + 1, args, catalog, core); });
            rejects([&] { typed::LinkedHalfConversionCallsite site(source, method, il, {}, catalog, core); });
            AssemblyCatalog incomplete;
            incomplete.add(source.pe, source.tables, &source.image);
            incomplete.add_view(core.pe, core.tables);
            rejects([&] { typed::LinkedHalfConversionCallsite site(source, method, il, args, incomplete, core); });
        } else {
            rejects([&] { typed::LinkedHalfConversionCallsite site(source, method, il, args, catalog, core); });
        }
        ++cases;
    }
    check(cases == 3, "missing negative source cases");
    mutations(core, half);
}

void limits(const typed::LinkedHalfConversion& plan, const Image& image, uint32_t depth, uint64_t steps) {
    uint64_t value = sentinel;
    interp::Options options;
    options.budget = steps - 1;
    auto result = plan.execute_bits(0, value, options);
    check(result.status == 7 && result.steps == options.budget && value == sentinel &&
          result.image == &image && result.method == &plan.method(), "wrong budget failure");
    options = {};
    options.max_depth = depth - 1;
    result = plan.execute_bits(0, value, options);
    check(result.status == 7 && result.steps && result.steps < steps && result.image == &image &&
          value == sentinel, "wrong depth failure");
    options = {};
    options.budget = steps;
    result = plan.execute_bits(0, value, options);
    check(!result.status && !value && result.steps == steps, "failed plan reuse");
}

void compare(std::istream& stream, const Module& source, const Module& core, const AssemblyCatalog& catalog,
             uint32_t half, Stats& stats) {
    const auto tag = read<uint8_t>(stream), mode = read<uint8_t>(stream);
    check(stats.routes.emplace(tag, mode).second, "duplicate case");
    const auto root = read<uint32_t>(stream);
    const auto caller = read<uint32_t>(stream), operand = read<uint32_t>(stream);
    const auto slot = read<uint32_t>(stream), physical = read<uint32_t>(stream);
    typed::Function outer;
    outer.method = &source.image.methods.at((root & mask) - 1);
    typed::decode(source, outer);
    check(outer.method->token == root && outer.code.size() == 3 && outer.code[1].op == 0x28 &&
          outer.code[1].operand >> 24 == 43, "wrong outer MethodSpec");
    const auto closed = typed::local_scalar_spec(source, *outer.method, outer.code[1].operand, {});
    const auto& method = *closed.method;
    check(method.token == caller && closed.arguments.declaring.empty() && closed.arguments.method.size() == 1 &&
          closed.arguments.method.front() == tag, "wrong caller owner or destination");
    typed::Function body;
    body.method = &method;
    typed::decode(source, body);
    check(body.code.size() == 3 && body.code[1].op == 0x28 && body.code[1].operand == operand,
          "wrong constrained instruction");
    const typed::LinkedHalfConversionCallsite site(source, method, body.code[1].il, closed.arguments, catalog, core);
    const auto& declaration = site.declaration();
    const auto& plan = site.conversion();
    check(declaration.method_token == slot && plan.method().token == physical && plan.bytes() > plan.method().il_size &&
          declaration.origin.token == operand && declaration.origin.mvid == source.image.mvid &&
          declaration.target_mvid == core.image.mvid && !declaration.arguments_from_source &&
          declaration.arguments.front().kind == E::ValueType && declaration.arguments.front().type_token == half &&
          declaration.declaring_arguments.front().kind == static_cast<E>(tag), "wrong closed interface");
    const bool second = tag == 3 || tag == 5 || tag == 7 || tag == 9 || tag == 11 || tag == 25;
    const unsigned generic = second ? (mode ? 3u : 2u) : 1u;
    size_t exceptions = 0;
    interp::Options options;
    options.on_call = call;
    options.on_enter = enter;
    options.on_safepoint = poll;
    for (unsigned input = 0; input <= UINT16_MAX; ++input) {
        const auto expected = read<uint8_t>(stream);
        const auto bits = read<uint64_t>(stream);
        Calls trace{core.image.sha256.data()};
        options.user = &trace;
        uint64_t value = sentinel;
#ifdef NOVACLR_BCL_AUDIT
        active = &trace;
#endif
        const auto result = plan.execute_bits(static_cast<uint16_t>(input), value, options);
#ifdef NOVACLR_BCL_AUDIT
        active = nullptr;
        check(!trace.depth && trace.audited == trace.edges &&
              (expected ? trace.thrown == result.method && trace.location == result.il_offset : !trace.thrown),
              "incomplete original IL audit");
#endif
        if (result.status != expected || value != (expected ? sentinel : bits)) {
            std::cerr << "tag=" << unsigned(tag) << " mode=" << unsigned(mode) << " input=" << input
                      << " expected=" << unsigned(expected) << "/" << bits << " actual="
                      << result.status << "/" << value << "\n";
            throw std::runtime_error("Half comparison");
        }
        check(trace.valid && !trace.next && trace.entered == trace.edges + 1 && trace.entry == &plan.method() &&
              trace.generic == generic && trace.half && trace.fields == 1 && trace.from_bits == 3 &&
              trace.to_bits == 1 && trace.maximum >= 4 && result.steps && trace.bitcasts == 4 &&
              trace.polls == trace.edges + trace.bitcasts,
              "wrong managed conversion path");
        if (expected) {
            check(expected == 6 && !mode && result.method && result.image == &core.image &&
                  result.method->type == "System.Half" && result.method->name == "op_CheckedExplicit" &&
                  result.il_offset < result.method->il_size && result.reason &&
                  std::string_view(result.reason) == "System.OverflowException",
                  "lost checked conversion location");
            const auto opcode = core.image.bytes.at(result.method->il_offset + result.il_offset);
            check((opcode >= 0xb3 && opcode <= 0xba) || opcode == 0xd4 || opcode == 0xd5, "wrong overflow opcode");
            ++exceptions;
        }
        if (!input) limits(plan, core.image, trace.maximum, result.steps);
        ++stats.inputs;
        stats.calls += trace.edges;
        stats.generic += trace.generic;
        stats.bits += trace.bitcasts;
    }
    stats.overflow += exceptions;
    std::cout << unsigned(tag) << ' ' << unsigned(mode) << ' ' << exceptions << ' ' << physical << ' '
              << generic << '\n';
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 5, "expected caller, System.Runtime, CoreLib and oracle");
    const auto app = load(argv[1]), runtime = load(argv[2]), image = load(argv[3]);
    const Module source(app), core(image);
    const PeView pe(runtime.bytes);
    const Tables tables(pe);
    AssemblyCatalog catalog;
    catalog.add(pe, tables, &runtime);
    catalog.add(source.pe, source.tables, &app);
    catalog.add_view(core.pe, core.tables);
    std::ifstream stream(argv[4], std::ios::binary);
    check(read<uint32_t>(stream) == 0x48414c46, "invalid oracle");
    const auto half = read<uint32_t>(stream);
    negatives(source, core, catalog, half);
    Stats stats;
    while (stream.peek() != std::char_traits<char>::eof()) compare(stream, source, core, catalog, half, stats);
    check(stream.eof() && stats.routes.size() == 26 && stats.inputs == stats.routes.size() * 65536 &&
          stats.overflow, "incomplete matrix");
    std::cout << "PASS closures=" << stats.routes.size() << " inputs=" << stats.inputs
              << " overflow=" << stats.overflow << " calls=" << stats.calls << " generic=" << stats.generic
              << " bitcasts=" << stats.bits << '\n';
    return 0;
} catch (const ParseError& e) {
    std::cerr << "metadata " << e.status << " at " << e.offset << " " << e.reason << '\n';
    return 1;
} catch (const ir::Error& e) {
    std::cerr << "IL " << e.status << " at " << std::hex << e.token << "+" << e.il_offset << " " << e.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
