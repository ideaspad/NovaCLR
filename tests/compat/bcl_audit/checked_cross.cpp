// .NET 10.0.14 x64, checked, saturating and truncating scalar conversions.
// The independent oracle determines the physical entry, result bits and
// exception category. Native execution receives only a CLI tag and input.
#include "vm/typed/linked_conversion.h"
#include "vm/typed/static_interface_target.h"

#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace {
using namespace novaclr;
namespace typed = vm::typed;
using E = metadata::ElementType;
using Mode = typed::IntegerConversionMode;
using typed::LinkedIntegerConversion;
using typed::ScalarConversionTargets;
constexpr uint64_t sentinel = 0xdecafbad99887766ull;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Trace {
    const ScalarConversionTargets* targets;
    unsigned entries = 0;
    unsigned edges = 0;
    unsigned polls = 0;
    unsigned from = 0;
    unsigned to = 0;
    unsigned getter = 0;
    unsigned forwarded = 0;
    bool valid = true;
};

void entered(void* state, const metadata::Method& method, uint32_t depth) noexcept {
    auto& t = *static_cast<Trace*>(state);
    const auto& targets = *t.targets;
    t.valid &= t.entries == t.edges;
    if (!t.entries++) t.valid &= depth == 1 && &method == targets.entry.method;
    else if (&method == targets.from.method) t.valid &= depth == 2 && ++t.from == 1 && !t.to;
    else if (&method == targets.to.method) t.valid &= depth == 2 && ++t.to == 1 && t.from == 1;
    else if (&method == targets.to_helper.method) t.valid &= depth == 3 && ++t.forwarded == 1 && t.to == 1;
    else if (method.type == "System.IntPtr") {
        t.valid &= t.to && depth == 3 && method.name == "get_MaxValue" && ++t.getter <= 2;
    } else t.valid &= method.type == "System.Type" && depth == (t.forwarded ? 4u : t.from ? 3u : 2u);
}

void poll(void* state, const metadata::Method& method, const ir::Instruction& ins, uint32_t depth) noexcept {
    auto& t = *static_cast<Trace*>(state);
    t.valid &= depth == (&method == t.targets->entry.method ? 1u : &method == t.targets->to_helper.method ? 3u : 2u) &&
               ins.op == ir::Op::Call && t.polls++ == t.edges;
}

void called(void* state, const metadata::Method& parent, const ir::Instruction& ins,
            const metadata::Method& child) noexcept {
    auto& t = *static_cast<Trace*>(state);
    const auto& targets = *t.targets;
    t.valid &= ++t.edges == t.polls;
    if (&child == targets.from.method || &child == targets.to.method) {
        const auto expected = &child == targets.from.method ? targets.from_operand : targets.to_operand;
        t.valid &= &parent == targets.entry.method && ins.immediate == expected;
    } else if (&child == targets.to_helper.method) {
        t.valid &= &parent == targets.to.method && ins.immediate == targets.to_helper_operand;
    } else if (child.type == "System.IntPtr") {
        t.valid &= ins.immediate == child.token && &parent == targets.to.method && child.name == "get_MaxValue";
    } else {
        t.valid &= ins.immediate == child.token && child.type == "System.Type" &&
                   (child.name == "op_Equality" || child.name == "GetTypeFromHandle");
    }
}

#ifdef NOVACLR_BCL_AUDIT
struct Audit {
    struct Edge {
        uint32_t caller = 0, il = 0, operand = 0, child = 0;
    };
    const metadata::Image* image = nullptr;
    std::array<Edge, 3> stack{};
    uint32_t depth = 0, enters = 0, returns = 0;
    uint32_t origin = 0, offset = 0, unwinds = 0;
} audit;

extern "C" void priority_linked(const uint8_t* source, uint32_t caller, uint32_t il, uint32_t operand,
                                const uint8_t* target, uint32_t callee, const char*, const char*, const char* name) {
    if (!audit.image) return;
    const std::string_view event(name);
    check(source == audit.image->sha256.data() && source == target, "audit module");
    if (event == "enter") {
        check(audit.depth < audit.stack.size() && (!audit.depth || audit.stack[audit.depth - 1].child == caller), "audit enter");
        audit.stack[audit.depth++] = {caller, il, operand, callee};
        ++audit.enters;
    } else if (event == "throw") {
        check(!audit.origin && !operand && caller == callee && audit.depth == 1 &&
              audit.stack[0].child == caller, "audit throw");
        audit.origin = caller;
        audit.offset = il;
    } else {
        check(audit.depth && (event == "return" || event == "unwind"), "audit event");
        const auto& edge = audit.stack[--audit.depth];
        check(edge.caller == caller && edge.il == il && edge.operand == operand && edge.child == callee,
              "audit edge mismatch");
        if (event == "unwind") {
            check(audit.origin == callee, "unwind without overflow");
            ++audit.unwinds;
        } else {
            ++audit.returns;
        }
    }
}
#endif

struct Counts {
    unsigned pairs = 0, values = 0, overflows = 0, first = 0, fallback = 0, same = 0, limits = 0;
    unsigned forwarded = 0;
};

template<class Plan>
void verify(const typed::Module& core, E source, E destination, Mode mode,
            std::istream& data, Counts& counts, unsigned samples) {
    const bool same = source == destination;
    const auto targets = typed::scalar_conversion_targets(core, source, destination, mode);
    const auto plan = mode == Mode::Checked ? Plan(core, source, destination)
                                            : Plan(core, source, destination, mode);
    check(&plan.method() == targets.entry.method &&
          plan.bytes() > plan.method().il_size + targets.from.method->il_size + targets.to.method->il_size,
          "wrong bound entry");
    interp::Options options;
    Trace trace{&targets};
    options.user = &trace;
    options.on_enter = entered;
    options.on_safepoint = poll;
    options.on_call = called;
    options.max_depth = same ? 1 : 2;
    uint64_t out = sentinel;
    const auto mismatch = plan.execute_bits(same ? E::Boolean : destination, 123, out, options);
    check(mismatch.status == 2 && !mismatch.steps && !trace.entries && out == sentinel, "wrong input tag");
    const auto depth = plan.execute_bits(source, 123, out, options);
    check(depth.status == 7 && depth.method == (same ? targets.entry.method : targets.from.method) && out == sentinel, "depth limit");
    options.max_depth = targets.to_helper.method ? 4u : 3u;
    bool overflow_seen = false;
    uint64_t previous = 0;
    unsigned route = 0;
    const bool calls_limit = mode == Mode::Saturating && destination == E::NativeInt &&
                             (source == E::U8 || source == E::NativeUInt);
    for (unsigned n = 0; n < samples; ++n) {
        unsigned src = 0, dst = 0, token = 0;
        uint64_t raw = 0;
        std::string expected;
        check(bool(data >> std::dec >> src >> dst >> std::hex >> token >> raw >> expected), "missing row");
        check(src == static_cast<unsigned>(source) && dst == static_cast<unsigned>(destination) &&
              token == plan.method().token && (n ? raw > previous : !raw), "oracle row identity");
        previous = raw;
        trace = {&targets};
#ifdef NOVACLR_BCL_AUDIT
        audit = {};
        audit.image = &core.image;
#endif
        out = sentinel;
        const auto result = plan.execute_bits(source, raw, out, options);
        check(trace.valid && trace.entries == trace.edges + 1 && trace.from == unsigned(!same) &&
              trace.to <= trace.from && bool(trace.getter) == calls_limit &&
              trace.forwarded == unsigned(trace.to && targets.to_helper.method),
              "wrong managed route");
        counts.limits += trace.getter;
        counts.forwarded += trace.forwarded;
        if (!n) route = trace.to;
        check(trace.to == route, "payload affected type selection");
        const bool overflow = expected == "overflow";
        if (overflow) {
            const auto* origin = trace.to ? targets.to.method : targets.from.method;
            check(result.status == 6 && result.reason && std::string_view(result.reason) == "System.OverflowException" &&
                  result.image == &core.image && result.method == origin && result.il_offset < origin->il_size &&
                  out == sentinel, "lost overflow or published output");
            const auto op = core.image.bytes.at(origin->il_offset + result.il_offset);
            check((op >= 0x82 && op <= 0x8b) || (op >= 0xb3 && op <= 0xba) ||
                  op == 0xd4 || op == 0xd5, "wrong overflow source");
            ++counts.overflows;
        } else {
            if (expected.size() != 16 || result.status || result.method || out != std::stoull(expected, nullptr, 16)) {
                std::cerr << std::hex << "raw=" << raw << " expected=" << expected << " actual=" << out
                          << std::dec << " status=" << result.status << '\n';
                throw std::runtime_error("wrong conversion result");
            }
            ++counts.values;
        }
#ifdef NOVACLR_BCL_AUDIT
        check(!audit.depth && audit.enters == trace.edges && audit.returns + audit.unwinds == audit.enters &&
              audit.unwinds == unsigned(overflow) &&
              (!overflow || (audit.origin == result.method->token && audit.offset == result.il_offset)),
              "audit result mismatch");
        audit.image = nullptr;
#endif
        if (!n || (overflow && !overflow_seen)) {
            options.budget = result.steps - 1;
            trace = {&targets};
            out = sentinel;
            const auto limit = plan.execute_bits(source, raw, out, options);
            check(limit.status == 7 && limit.steps == options.budget && out == sentinel &&
                  limit.image == &core.image && limit.method == (overflow ? result.method : &plan.method()) &&
                  (overflow ? limit.il_offset == result.il_offset : limit.il_offset + 1 == plan.method().il_size),
                  "shared instruction limit");
            options.budget = 1000000;
            overflow_seen |= overflow;
        }
    }
    ++counts.pairs;
    if (same) ++counts.same;
    else if (route) ++counts.fallback;
    else ++counts.first;
    out = sentinel;
    trace = {&targets};
    const auto recovered = plan.execute_bits(source, 0, out, options);
    check(!recovered.status && !out && trace.valid && trace.to == route, "stale state");
}

void mutations(const typed::Module& core) {
    for (const auto source : {E::R4, E::Boolean, E::I4}) {
        try {
            const LinkedIntegerConversion invalid(core, source, E::I4);
            throw std::runtime_error("accepted invalid conversion");
        } catch (const metadata::ParseError& e) {
            check(e.status == 5, "bad source rejection");
        }
    }
    // Locate a checked instruction by the exception it raised. Mutate a
    // private copy, leaving the original plan and oracle image unchanged.
    const auto edit = [&](E source, E dest, uint64_t raw, bool fallback, uint8_t before, uint8_t after,
                          uint64_t expected) {
        const auto targets = typed::checked_conversion_targets(core, source, dest);
        const LinkedIntegerConversion plan(core, source, dest);
        uint64_t output = sentinel;
        const auto failure = plan.execute_bits(source, raw, output);
        check(failure.status == 6 && output == sentinel &&
              failure.method == (fallback ? targets.to.method : targets.from.method), "mutation origin");
        auto bytes = core.image.bytes;
        const auto at = failure.method->il_offset + failure.il_offset;
        check(bytes.at(at) == before, "mutation opcode");
        bytes.at(at) = after;
        {
            const auto edited = metadata::parse_image(bytes.data(), bytes.size());
            const typed::Module changed(edited);
            const LinkedIntegerConversion altered(changed, source, dest);
            check(!altered.execute_bits(source, raw, output).status && output == expected, "ignored edited IL");
        }
        if (fallback) return;
        bytes.at(at) = before;
        check(bytes.at(at + 1) == 0x54, "expected stind.i4");
        bytes.at(at + 1) = 0x53;  // stind.i2, incompatible with Int32&
        const auto broken = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module corrupt(broken);
        try {
            const LinkedIntegerConversion invalid(corrupt, source, dest);
            throw std::runtime_error("accepted wrong indirect store");
        } catch (const ir::Error& e) {
            check(e.status == 3 && e.image == &broken && e.token == failure.method->token &&
                  e.il_offset == failure.il_offset + 1, "lost store rejection location");
        }
        // Returning the original Int64 input from an Int32 entry must fail
        // before the outer result can be truncated to the declared width.
        bytes.at(at + 1) = 0x54;
        const auto& entry = plan.method();
        const auto tail = entry.il_offset + entry.il_size - 2;
        check(bytes.at(tail) == 0x06 && bytes.at(tail + 1) == 0x2a, "expected ldloc.0 ret");
        bytes.at(tail) = 0x02;
        const auto mismatch = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module wrong_width(mismatch);
        try {
            const LinkedIntegerConversion invalid(wrong_width, source, dest);
            throw std::runtime_error("accepted wrong return width");
        } catch (const ir::Error& e) {
            check(e.status == 3 && e.image == &mismatch && e.token == entry.token &&
                  e.il_offset + 1 == entry.il_size, "lost return rejection location");
        }
    };
    edit(E::I8, E::I4, 0x80000000, false, 0xb7, 0xb8, 0x80000000);
    edit(E::I4, E::U1, 0xffffffff, true, 0xb4, 0xb3, 0xff);
}

void floating_mutations(const typed::Module& core) {
    const auto targets = typed::scalar_conversion_targets(core, E::R8, E::U1, Mode::Saturating);
    const auto* bridge = targets.to.method;
    const auto* helper = targets.to_helper.method;
    check(bridge && helper && bridge != helper && bridge->il_size == 8 && helper->il_size > 0x3f &&
          core.image.bytes.at(bridge->il_offset + 2) == 0x28, "unexpected forwarding IL");
    const typed::LinkedScalarConversion plan(core, E::R8, E::U1, Mode::Saturating);
    uint64_t value = sentinel;
    constexpr uint64_t raw = 0x4070000000000000ull;  // 256.0
    const auto original = plan.execute_bits(E::R8, raw, value);
    check(!original.status && value == 255 && original.steps < 1024, "unexpected upper clamp");
    interp::Options options;
    options.max_depth = 3;
    value = sentinel;
    const auto depth = plan.execute_bits(E::R8, raw, value, options);
    check(depth.status == 7 && depth.method == helper && value == sentinel, "missing forwarding depth");
    options.max_depth = 4;
    unsigned charged = 0;
    for (options.budget = 0; options.budget < original.steps; ++options.budget) {
        const auto error = plan.execute_bits(E::R8, raw, value, options);
        check(error.status == 7 && error.steps == options.budget && value == sentinel &&
              error.image == &core.image, "floating instruction budget");
        if (error.method == bridge) ++charged;
    }
    check(charged == 4 && !plan.execute_bits(E::R8, raw, value, options).status && value == 255,
          "forwarding instructions not independently charged");

    // Modify only the private helper. The public entry and explicit
    // forwarding method must observe this change through both modes.
    auto bytes = core.image.bytes;
    const auto limit = helper->il_offset + 0x3a;
    check(bytes.at(limit) == 0x20 && bytes.at(limit + 1) == 255, "unexpected upper clamp IL");
    bytes.at(limit + 1) = 211;
    {
        const auto image = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module changed(image);
        for (const auto mode : {Mode::Saturating, Mode::Truncating}) {
            const typed::LinkedScalarConversion altered(changed, E::R8, E::U1, mode);
            value = sentinel;
            check(!altered.execute_bits(E::R8, raw, value).status && value == 211, "ignored floating helper IL");
        }
    }
    bytes.at(limit + 1) = 255;
    // The called helper is a MethodSpec. The MethodDef token of its own
    // forwarding wrapper is invalid here, even though the signature fits.
    for (unsigned n = 0; n < 4; ++n)
        bytes.at(bridge->il_offset + 3 + n) = static_cast<uint8_t>(bridge->token >> (n * 8));
    const auto invalid = metadata::parse_image(bytes.data(), bytes.size());
    const typed::Module broken(invalid);
    try {
        const typed::LinkedScalarConversion bad(broken, E::R8, E::U1, Mode::Saturating);
        throw std::runtime_error("accepted malformed forwarding edge");
    } catch (const metadata::ParseError& error) {
        check(error.status == 5 && error.offset == bridge->il_offset + 2, "wrong forwarding rejection");
    }
}

void mode_mutations(const typed::Module& core) {
    const auto sat = Mode::Saturating;
    const auto trunc = Mode::Truncating;
    try {
        const LinkedIntegerConversion invalid(core, E::I4, E::U1, static_cast<Mode>(255));
        throw std::runtime_error("accepted unsupported mode");
    } catch (const metadata::ParseError& e) {
        check(e.status == 5, "unsupported mode rejection");
    }
    const auto test = [&](const auto& bytes, E source, E dest, Mode mode, uint64_t input, uint64_t expected) {
        const auto image = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module changed(image);
        const LinkedIntegerConversion plan(changed, source, dest, mode);
        uint64_t out = sentinel;
        check(!plan.execute_bits(source, input, out).status && out == expected, "edited instruction ignored");
    };
    // The following offsets are fixtures in the pinned test image only.
    // Use the resolved helper so a change to an uncalled body cannot pass.
    const auto alter = [&](E dest, Mode mode, unsigned il, uint8_t before, uint8_t after) {
        const auto targets = typed::integer_conversion_targets(core, E::I4, dest, mode);
        auto bytes = core.image.bytes;
        const auto at = targets.to.method->il_offset + il;
        check(il < targets.to.method->il_size && bytes.at(at) == before, "unexpected helper IL");
        bytes.at(at) = after;
        return bytes;
    };
    // Change bge.s to ble.s, and conv.u2 to conv.u1.
    test(alter(E::U1, sat, 0x21, 0x2f, 0x31), E::I4, E::U1, sat, 1, 255);
    test(alter(E::Char, trunc, 0x4d, 0xd1, 0xd2), E::I4, E::Char, trunc, 0x1234, 0x34);
    // Reject malformed IL on the high arm even though zero takes the low arm.
    const auto bad = alter(E::U1, sat, 0x2e, 0x20, 0x22);
    const auto image = metadata::parse_image(bad.data(), bad.size());
    const typed::Module broken(image);
    try {
        const LinkedIntegerConversion invalid(broken, E::I4, E::U1, sat);
        throw std::runtime_error("missed invalid branch during binding");
    } catch (const ir::Error& e) {
        const auto targets = typed::integer_conversion_targets(broken, E::I4, E::U1, sat);
        check(e.status == 5 && e.image == &image && e.token == targets.to.method->token &&
              e.il_offset == 0x2e, "lost invalid arm location");
    }
    for (const auto& method : core.image.methods) {
        if (method.type != "System.IntPtr" || method.name != "get_MaxValue") continue;
        // Cut the same budget at every instruction of a path entering
        // get_MaxValue twice, including both visits to the first instruction.
        const LinkedIntegerConversion plan(core, E::U8, E::NativeInt, sat);
        uint64_t out = sentinel;
        const auto full = plan.execute_bits(E::U8, UINT64_MAX, out);
        check(!full.status && full.steps < 1024, "invalid getter path");
        unsigned visits = 0;
        interp::Options options;
        for (options.budget = 0; options.budget < full.steps; ++options.budget) {
            out = sentinel;
            const auto limit = plan.execute_bits(E::U8, UINT64_MAX, out, options);
            check(limit.status == 7 && limit.steps == options.budget && limit.image == &core.image &&
                  out == sentinel, "getter budget or publication");
            if (limit.method == &method && !limit.il_offset) ++visits;
        }
        check(visits == 2, "uncharged getter call");
        auto bytes = core.image.bytes;
        check(method.il_size >= 9 && bytes.at(method.il_offset) == 0x21, "unexpected getter IL");
        for (unsigned i = 0; i < 8; ++i) bytes.at(method.il_offset + 1 + i) = i ? 0 : 31;
        test(bytes, E::U8, E::NativeInt, sat, 33, 31);
        return;
    }
    throw std::runtime_error("missing limit getter");
}
}  // namespace

int main(int argc, char** argv) {
    const bool modes = argc == 4 && std::string_view(argv[3]) == "--modes";
    const bool floating = argc == 4 && std::string_view(argv[3]) == "--floating";
    if (!floating && !modes && argc != 3) return 2;
    using namespace novaclr;
    try {
        std::ifstream file(argv[1], std::ios::binary);
        std::ifstream data(argv[2]);
        check(file && data, "missing input");
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
        const auto image = metadata::parse_image(bytes.data(), bytes.size());
        const typed::Module core(image);
        constexpr unsigned tags[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 24, 25, 12, 13};
        Counts counts;
        const auto run = [&](Mode mode) {
            for (auto source : tags) {
                for (auto dest : tags) {
                    if (floating != (source == 12 || source == 13 || dest == 12 || dest == 13)) continue;
                    if (!floating && mode == Mode::Checked && source == dest) continue;
                    try {
                        const auto src = static_cast<E>(source);
                        const auto dst = static_cast<E>(dest);
                        if (floating) verify<typed::LinkedScalarConversion>(core, src, dst, mode, data, counts, 774);
                        else verify<LinkedIntegerConversion>(core, src, dst, mode, data, counts, 318);
                    } catch (...) {
                        std::cerr << "mode=" << static_cast<unsigned>(mode) << " source=" << source
                                  << " destination=" << dest << " row=" << counts.values + counts.overflows + 1 << '\n';
                        throw;
                    }
                }
            }
        };
        if (floating) {
            run(Mode::Checked);
            run(Mode::Saturating);
            run(Mode::Truncating);
            floating_mutations(core);
            check(counts.pairs == 144 && counts.same == 6 && counts.first && counts.fallback && counts.forwarded &&
                  counts.values == 107004 && counts.overflows == 4452, "incomplete floating coverage");
            std::cout << "From=" << counts.first << " To=" << counts.fallback << " Same=" << counts.same
                      << " TryConvertTo forwards=" << counts.forwarded << '\n';
        } else if (modes) {
            run(Mode::Saturating);
            run(Mode::Truncating);
            check(counts.pairs == 242 && counts.same == 22 && counts.first && counts.fallback &&
                  counts.limits > 636 && counts.values == 76956 && !counts.overflows, "incomplete mode coverage");
            mode_mutations(core);
            std::cout << "From=" << counts.first << " To=" << counts.fallback << " Same=" << counts.same
                      << " IntPtr.get_MaxValue=" << counts.limits << '\n';
        } else {
            run(Mode::Checked);
            check(counts.pairs == 110 && counts.first && counts.fallback && counts.values == 30010 &&
                  counts.overflows == 4970, "incomplete checked coverage");
            mutations(core);
            std::cout << "TryConvertFromChecked=" << counts.first << " TryConvertToChecked=" << counts.fallback << '\n';
        }
        check((data >> std::ws).eof(), "unexpected extra cases");
        std::cout << "PASS " << counts.pairs << " closures, " << counts.values << " values, "
                  << counts.overflows << " overflows\n";
        return 0;
    } catch (const metadata::ParseError& e) {
        std::cerr << e.status << ' ' << e.reason << '\n';
    } catch (const ir::Error& e) {
        std::cerr << e.status << ' ' << std::hex << e.token << '+' << e.il_offset << ' ' << e.reason << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
    }
    return 1;
}
