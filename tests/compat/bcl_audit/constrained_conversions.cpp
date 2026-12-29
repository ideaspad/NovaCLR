// Compare scalar scopes derived from the caller's IL against the independent
// reflection map in constrained_conversions.py. The only invocation here
// executes the selected CoreLib IL, never the reflection driver.
#include "vm/typed/linked_conversion_callsite.h"

#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
namespace interp = novaclr::interp;
using typed::LinkedArguments;
using typed::LinkedConversionCallsite;
using typed::LinkedTarget;
using typed::Module;
using E = ElementType;
constexpr uint32_t rid_mask = 0xffffffu;
constexpr uint64_t sentinel = 0xa59be178fe13ce98ull;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class F>
void rejects(int expected, F fn) {
    try {
        fn();
    } catch (const ParseError& e) {
        if (e.status != expected) throw;
        return;
    }
    throw std::runtime_error("unexpected generic binding");
}

Image load(const char* filename) {
    std::ifstream in(filename, std::ios::binary);
    check(in.good(), "missing runtime or generated assembly");
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    return parse_image(bytes.data(), bytes.size());
}

const Method& definition(const Image& image, uint32_t token) {
    const auto& method = image.methods.at((token & rid_mask) - 1);
    check(method.token == token, "unexpected MethodDef");
    return method;
}

struct Inputs {
    const Module& source;
    const Module& core;
    const Image& facade;
    PeView view{facade.bytes};
    Tables tables{view};
    AssemblyCatalog graph{};

    Inputs(const Module& src, const Module& dest, const Image& runtime)
        : source(src), core(dest), facade(runtime) {
        graph.add(view, tables, &facade);
        graph.add(source.pe, source.tables, &source.image);
        graph.add_view(core.pe, core.tables);
    }
};

typed::Function decode_body(const Module& source, const Method& method) {
    typed::Function body;
    body.method = &method;
    body.origin = &source.image;
    body.owner = source.owners.at(method.token);
    typed::decode(source, body);
    return body;
}

std::string tags(const std::vector<uint8_t>& slots) {
    std::string result;
    for (auto slot : slots) {
        if (!result.empty()) result += ',';
        result += std::to_string(slot);
    }
    return result.empty() ? "-" : result;
}

struct Site {
    std::string name;
    uint32_t root, depth, caller;
    std::string declaring, method;
    uint32_t input, output, slot, target, count;
    struct Helper {
        uint32_t operand, method, argument;
    };
    Helper from, to, forwarded;
};

struct Trace {
    const Method* entry = nullptr;
    const Method* next = nullptr;
    bool valid = true;
    unsigned enters = 0;
    unsigned edges = 0;
    struct GenericCall {
        const Method* parent;
        const Method* target;
        uint32_t operand;
    };
    std::array<GenericCall, 3> generic{};
    size_t count = 0;
#ifdef NOVACLR_BCL_AUDIT
    struct Edge {
        const Method* caller;
        const Method* callee;
        uint32_t il, operand;
    };
    const uint8_t* hash = nullptr;
    std::array<Edge, interp::depth_limit> path{};
    Edge pending{};
    const Method* thrown = nullptr;
    uint32_t throw_il = 0;
    unsigned depth = 0;
    unsigned audited = 0;
#endif
};

#ifdef NOVACLR_BCL_AUDIT
// This probe is single threaded. Verify actual event nesting against the
// independently observed interpreter callbacks, including throw and unwind.
Trace* active_trace = nullptr;
extern "C" void priority_linked(const uint8_t* source, uint32_t caller, uint32_t il, uint32_t operand,
                                const uint8_t* target, uint32_t callee, const char* type, const char* name,
                                const char* event) {
    if (!active_trace) return;
    auto& trace = *active_trace;
    const std::string_view kind(event);
    check(source == trace.hash && target == source, "unexpected audit image");
    if (kind == "throw") {
        check(!trace.thrown && trace.depth && !operand && caller == callee, "wrong throw event");
        trace.thrown = trace.path.at(trace.depth - 1).callee;
        trace.throw_il = il;
        check(trace.thrown->token == callee && trace.thrown->name == name && trace.thrown->type == type,
              "wrong throwing method");
        return;
    }
    if (kind == "enter") {
        check(!trace.thrown && trace.pending.callee, "unexpected enter event");
        trace.path.at(trace.depth++) = trace.pending;
        trace.pending = {};
        ++trace.audited;
    } else {
        check(kind == (trace.thrown ? "unwind" : "return"), "wrong audit exit");
    }
    check(trace.depth, "extra audit exit");
    const auto& edge = trace.path.at(trace.depth - 1);
    check(edge.caller->token == caller && edge.callee->token == callee && edge.il == il &&
          edge.operand == operand && edge.callee->type == type && edge.callee->name == name,
          "wrong audited call edge");
    if (kind != "enter") --trace.depth;
}
#endif

void entered(void* user, const Method& method, uint32_t depth) noexcept {
    auto& trace = *static_cast<Trace*>(user);
    if (!trace.enters) trace.entry = &method;
    else trace.valid &= trace.next == &method;
    trace.next = nullptr;
    trace.valid &= depth >= 1 && (depth == 1) == (trace.enters == 0) && trace.edges == trace.enters;
    ++trace.enters;
}

void called(void* user, const Method& caller, const novaclr::ir::Instruction& call, const Method& callee) noexcept {
    auto& trace = *static_cast<Trace*>(user);
    trace.valid &= !trace.next && call.op == novaclr::ir::Op::Call &&
                   call.il_offset < caller.il_size && callee.il_size;
    trace.next = &callee;
    if (call.immediate >> 24 == 43) {
        if (trace.count < trace.generic.size())
            trace.generic[trace.count++] = {&caller, &callee, call.immediate};
        else
            trace.valid = false;
    }
#ifdef NOVACLR_BCL_AUDIT
    trace.pending = {&caller, &callee, call.il_offset, call.immediate};
#endif
    ++trace.edges;
}

struct Stats {
    std::set<uint32_t> roots, targets, slots;
    std::set<std::tuple<uint32_t, E, E>> closures;
    size_t cases = 0, overflows = 0, edges = 0, relays = 0;
    std::map<std::pair<uint32_t, uint32_t>, size_t> helpers;
    std::set<uint32_t> helper_bodies;
    size_t from = 0, to = 0, forwarded = 0;
};

// Bindings alone predict possible calls. Count a helper only after its
// actual call and frame have both been observed. These helper owners are
// nongeneric and every MethodDef here is in the same immutable CoreLib.
void record(const Image& image, const Trace& trace, const LinkedConversionCallsite& plan,
            const Site& site, Stats& stats) {
    for (size_t i = 0; i < trace.count; ++i) {
        const auto& edge = trace.generic[i];
        const Site::Helper* target = nullptr;
        if (edge.parent->token == site.target && edge.operand == site.from.operand) {
            target = &site.from;
            ++stats.from;
        } else if (edge.parent->token == site.target && edge.operand == site.to.operand) {
            target = &site.to;
            ++stats.to;
        } else if (edge.parent->token == site.to.method && edge.operand == site.forwarded.operand) {
            target = &site.forwarded;
            ++stats.forwarded;
        }
        const auto arg = static_cast<uint32_t>(target == &site.from ? plan.input() : plan.output());
        check(target && &definition(image, target->method) == edge.target &&
              &definition(image, edge.parent->token) == edge.parent && target->argument == arg,
              "unexpected executed MethodSpec");
        ++stats.helpers[{edge.target->token, arg}];
        stats.helper_bodies.insert(edge.target->token);
    }
}

void compare(const Inputs& env, const LinkedConversionCallsite& plan, std::istream& data,
             const Site& site, Stats& stats) {
    uint64_t output = sentinel;
    const auto bad = plan.execute_bits(E::Boolean, 0, output);
    check(bad.status == 2 && !bad.steps && output == sentinel, "wrong CLI input consumed");
    interp::Options options;
    options.budget = 1;
    const auto limit = plan.execute_bits(plan.input(), 0, output, options);
    check(limit.status == 7 && limit.steps == 1 && output == sentinel &&
          limit.image == &env.core.image && limit.method == &plan.method(), "wrong budget or failure location");
    options = {};
    options.on_enter = entered;
    options.on_call = called;
    check(site.count && site.count < 1000, "invalid vector count");
    for (uint32_t i = 0; i < site.count; ++i) {
        uint64_t value, expected;
        int status;
        check((data >> value >> status >> expected) && (!status || status == 6), "invalid reference result");
        Trace trace;
        options.user = &trace;
        output = sentinel;
#ifdef NOVACLR_BCL_AUDIT
        trace.hash = env.core.image.sha256.data();
        active_trace = &trace;
#endif
        const auto r = plan.execute_bits(plan.input(), value, output, options);
#ifdef NOVACLR_BCL_AUDIT
        active_trace = nullptr;
        check(!trace.depth && trace.audited == trace.edges && !trace.pending.callee &&
              (status ? trace.thrown == r.method && trace.throw_il == r.il_offset : !trace.thrown),
              "incomplete original IL audit");
#endif
        check(trace.valid && !trace.next && trace.entry == &plan.method() && trace.edges >= 3 &&
              trace.enters == trace.edges + 1 && r.steps, "wrong physical execution");
        check((trace.count == 0) == (plan.input() == plan.output()), "unexpected generic helper path");
        record(env.core.image, trace, plan, site, stats);
        if (r.status != status || output != (status ? sentinel : expected)) {
            std::cerr << site.name << " input=" << value << " expected=" << status << '/' << expected
                      << " actual=" << r.status << '/' << output << "\n";
            throw std::runtime_error("original IL differs from reference");
        }
        if (status) {
            check(r.reason && std::string_view(r.reason) == "System.OverflowException" &&
                  r.image == &env.core.image && r.method && r.il_offset < r.method->il_size &&
                  &definition(env.core.image, r.method->token) == r.method, "lost failure provenance");
            ++stats.overflows;
        }
        ++stats.cases;
        stats.edges += trace.edges;
        stats.targets.insert(trace.entry->token);
        stats.closures.emplace(trace.entry->token, plan.input(), plan.output());
    }
}

// Only the root token identifies a starting point. Expected type tags and
// all target tokens are read exclusively for comparison, never for binding.
void run(const Inputs& env, const Site& site, std::istream& data, Stats& stats) {
    const auto& source = env.source;
    LinkedTarget current{&source.image, &definition(source.image, site.root), {}};
    check(current.method->name == site.name && stats.roots.insert(site.root).second, "duplicate or wrong root");
    for (unsigned depth = 0; depth <= 8; ++depth) {
        const auto body = decode_body(source, *current.method);
        check(body.code.size() == 3 && body.code[0].op == 2 && body.code[1].op == 0x28 &&
              !body.code[1].tail && body.code[2].op == 0x2a, "unexpected forwarding IL");
        const auto& call = body.code[1];
        if (!call.constraint) {
            current = typed::local_scalar_spec(source, *current.method, call.operand, current.arguments);
            continue;
        }
        const LinkedConversionCallsite plan(source, *current.method, call.il, current.arguments, env.graph, env.core);
        const auto& slot = plan.declaration();
        check(depth && depth == site.depth && current.method->token == site.caller &&
              tags(current.arguments.declaring) == site.declaring && tags(current.arguments.method) == site.method &&
              slot.origin.token == call.operand && slot.origin.mvid == source.image.mvid &&
              slot.target_mvid == env.core.image.mvid && slot.method_token == site.slot &&
              plan.method().token == site.target && plan.bytes() >= plan.method().il_size &&
              static_cast<unsigned>(plan.input()) == site.input && static_cast<unsigned>(plan.output()) == site.output,
              "wrong closed conversion");
        const auto from = stats.from, to = stats.to, forwarded = stats.forwarded;
        compare(env, plan, data, site, stats);
        stats.slots.insert(slot.method_token);
        if (depth > 1) ++stats.relays;
        std::cout << site.name << '\t' << site.root << '\t' << depth << '\t' << current.method->token
                  << '\t' << tags(current.arguments.declaring) << '\t' << tags(current.arguments.method)
                  << '\t' << call.operand << '\t' << slot.method_token << '\t' << plan.method().token
                  << '\t' << site.input << '\t' << site.output << '\t' << site.count
                  << '\t' << stats.from - from << '\t' << stats.to - to << '\t' << stats.forwarded - forwarded << '\n';
        return;
    }
    throw std::runtime_error("forwarding chain too long");
}

const Method& named(const Image& image, std::string_view name) {
    const Method* result = nullptr;
    for (const auto& method : image.methods) {
        if (method.name != name) continue;
        check(!result, "ambiguous fixture method");
        result = &method;
    }
    check(result != nullptr, "fixture method not found");
    return *result;
}

void failures(const Inputs& env) {
    const auto& src = env.source;
    const auto& image = src.image;
    const auto& caller = named(image, "Checked");
    const auto ins = decode_body(src, caller).code.at(1);
    const auto& root = named(image, "Route_int_int_0");
    const auto local = decode_body(src, root).code.at(1).operand;
    const auto copy = caller;
    const LinkedArguments both{{}, {8, 8}};
    const auto bind = [&](const Method& method, uint32_t il, const LinkedArguments& args) {
        return LinkedConversionCallsite(src, method, il, args, env.graph, env.core);
    };
    rejects(3, [&] { bind(copy, ins.il, both); });
    rejects(3, [&] { bind(caller, ins.il + 1, both); });
    rejects(5, [&] { bind(caller, 0, both); });
    rejects(5, [&] { bind(caller, ins.il, {{8}, {8}}); });
    rejects(5, [&] { bind(caller, ins.il, {{}, {8, 2}}); });
    rejects(5, [&] { bind(caller, ins.il, {{}, {8, 8}, {{}, {&image, 0x02000001}}}); });
    rejects(5, [&] { bind(named(image, "Ignore"), ins.il, {{}, {8, 8, 2}}); });
    rejects(5, [&] { typed::local_scalar_spec(src, caller, ins.operand, both); });
    rejects(3, [&] { typed::local_scalar_spec(src, copy, local, both); });
    rejects(5, [&] { typed::local_scalar_spec(src, caller, local, {{}, {8, 2}}); });
    rejects(5, [&] { typed::local_scalar_spec(src, root, local, {{}, {8}}); });
    rejects(4, [&] { LinkedConversionCallsite(src, caller, ins.il, both, {}, env.core); });

    // Change only constrained. !!1 to !!0. They both close to Int32, so
    // testing only the projected storage types would accept this alteration.
    auto bytes = image.bytes;
    const auto other = decode_body(src, named(image, "Reversed")).code.at(1).constraint;
    check(other != ins.constraint && other >> 24 == 27, "missing alternate TypeSpec");
    for (size_t i = 0; i < 4; ++i)
        bytes.at(caller.il_offset + ins.il + 2 + i) = static_cast<uint8_t>(other >> (8 * i));
    const auto changed = parse_image(bytes.data(), bytes.size());
    const Module altered(changed);
    const Inputs next(altered, env.core, env.facade);
    rejects(3, [&] {
        LinkedConversionCallsite(altered, definition(changed, caller.token), ins.il, both, next.graph, env.core);
    });

    // Keep the original constrained. operand, supply Boolean in the root
    // MethodSpec instead. The local method's numeric bound must reject it.
    bytes = image.bytes;
    const auto spec = read_method_spec(src.pe, src.tables, local);
    check(spec.arguments.size() == 2 && spec.arguments.back().kind == E::I4, "wrong local arguments");
    bytes.at(spec.arguments.back().file_offset) = static_cast<uint8_t>(E::Boolean);
    const auto bad = parse_image(bytes.data(), bytes.size());
    const Module invalid(bad);
    rejects(5, [&] { typed::local_scalar_spec(invalid, definition(bad, root.token), local); });
    const auto original = typed::local_scalar_spec(src, root, local);
    check(original.method == &caller && original.arguments == both, "caller failed to recover");
    const auto good = bind(caller, ins.il, both);
    uint64_t output = sentinel;
    check(!good.execute_bits(E::I4, 123, output).status && output == 123, "failed to recover");
}

// The source of these eight MethodSpecs is the .NET implementation, not
// the generated oracle. Execute the selected CoreLib body only. No claim
// about entering the loops, selecting a vector path or computing a sum.
uint32_t sum_sites(const Inputs& env, std::istream& data) {
    const auto& src = env.source;
    const auto local = [&](const LinkedTarget& parent, uint32_t at) {
        const auto body = decode_body(src, *parent.method);
        for (const auto& ins : body.code) {
            if (ins.il != at) continue;
            check(ins.op == 0x28 && !ins.constraint && !ins.tail, "wrong Sum call");
            return typed::local_scalar_spec(src, *parent.method, ins.operand, parent.arguments);
        }
        throw std::runtime_error("missing Sum call");
    };
    std::set<uint32_t> seen;
    for (unsigned i = 0; i < 4; ++i) {
        std::string key, outer_scope, inner_scope;
        uint32_t root, outer_id, inner_id, source, destination, slot, target;
        uint64_t value, expected;
        check((data >> key >> root >> outer_id >> inner_id >> outer_scope >> inner_scope
                    >> source >> destination >> slot >> target >> value >> expected) &&
              key == "linq" && seen.insert(root).second, "invalid LINQ record");
        const auto& entry = definition(src.image, root);
        check(entry.type == "System.Linq.Enumerable" && entry.name == "Sum", "wrong LINQ entry");
        const auto outer = local({&src.image, &entry, {}}, 1);
        const auto inner = local(outer, 0x15);
        check(outer.method->token == outer_id && inner.method->token == inner_id &&
              tags(outer.arguments.method) == outer_scope && tags(inner.arguments.method) == inner_scope,
              "wrong Sum<TSource,TResult> context");
        const auto verify = [&](const LinkedTarget& caller, uint32_t at) {
            const LinkedConversionCallsite plan(src, *caller.method, at, caller.arguments, env.graph, env.core);
            check(static_cast<unsigned>(plan.input()) == source && static_cast<unsigned>(plan.output()) == destination &&
                  plan.declaration().method_token == slot && plan.method().token == target,
                  "wrong LINQ conversion target");
            Trace trace;
            interp::Options options;
            options.user = &trace;
            options.on_enter = entered;
            options.on_call = called;
            uint64_t output = sentinel;
            const auto r = plan.execute_bits(plan.input(), value, output, options);
            check(!r.status && output == expected && trace.valid && trace.entry == &plan.method() &&
                  trace.edges >= 3, "wrong LINQ conversion result");
        };
        verify(outer, 0x39);
        verify(inner, 0xcb);
    }
    const auto& decimal = definition(src.image, 0x06000111);
    rejects(5, [&] { local({&src.image, &decimal, {}}, 1); });
    return static_cast<uint32_t>(seen.size() * 2);
}
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 6, "expected Oracle, System.Runtime, CoreLib, System.Linq and oracle.tsv");
    const auto image = load(argv[1]), facade = load(argv[2]), core = load(argv[3]), linq = load(argv[4]);
    const Module source(image), target(core), queries(linq);
    const Inputs env(source, target, facade);
    std::ifstream data(argv[5]);
    check(data.good(), "missing oracle");
    Stats stats;
    std::string key;
    Site site;
    while ((data >> std::ws) && data.peek() == 's') {
        check((data >> key) && key == "site" &&
              (data >> site.name >> site.root >> site.depth >> site.caller >> site.declaring
               >> site.method >> site.input >> site.output >> site.slot >> site.target >> site.count
               >> site.from.operand >> site.from.method >> site.from.argument
               >> site.to.operand >> site.to.method >> site.to.argument
               >> site.forwarded.operand >> site.forwarded.method >> site.forwarded.argument), "bad site");
        try {
            run(env, site, data, stats);
        } catch (...) {
            std::cerr << "at " << site.name << "\n";
            throw;
        }
    }
    const auto sites = sum_sites(Inputs(queries, target, facade), data);
    data >> std::ws;
    check(data.eof() && stats.closures.size() == 507 && stats.slots.size() == 3 &&
          stats.targets.size() == 39 && stats.relays && stats.overflows && stats.from && stats.to &&
          stats.forwarded && stats.helpers.size() >= stats.helper_bodies.size(), "incomplete scalar matrix");
    failures(env);
    for (const auto& [key_pair, count] : stats.helpers)
        std::cout << "helper\t" << key_pair.first << '\t' << key_pair.second << '\t' << count << '\n';
    std::cout << "PASS sites=" << stats.roots.size() << " inputs=" << stats.cases
              << " closures=" << stats.closures.size() << " linq_sites=" << sites
              << " bodies=" << stats.targets.size()
              << " overflows=" << stats.overflows << " inner_edges=" << stats.edges
              << " relays=" << stats.relays << " helper_bodies=" << stats.helper_bodies.size()
              << " helper_closures=" << stats.helpers.size() << " from=" << stats.from
              << " to=" << stats.to << " forwarded=" << stats.forwarded << "\n";
    return 0;
} catch (const ParseError& e) {
    std::cerr << e.status << " at " << e.offset << " " << e.reason << "\n";
    return 1;
} catch (const novaclr::ir::Error& e) {
    std::cerr << e.status << " at " << std::hex << e.token << " IL_" << e.il_offset << " " << e.reason << "\n";
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
