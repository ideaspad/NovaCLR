// ABI and internal observer for closed direct and constrained numeric MethodSpecs.
#include <novaclr.h>
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"
#include "vm/typed/linked_conversion.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
namespace typed = vm::typed;
using metadata::Image;
using Bytes = std::vector<uint8_t>;
constexpr int32_t sentinel = -973675;
void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

Bytes read_file(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(bool(input), "missing input file");
    return {std::istreambuf_iterator<char>(input), {}};
}

struct Context {
    uint64_t id = 0;
    Context() { check(!novaclr_create(NOVACLR_ABI_V1, &id) && id, "create"); }
    ~Context() { novaclr_destroy(id); }
    uint64_t load(const Bytes& bytes) const {
        uint64_t image = 0;
        check(!novaclr_load(id, bytes.data(), static_cast<uint32_t>(bytes.size()), &image) && image, "load");
        return image;
    }
    uint64_t resolve(uint64_t caller, const std::string& name) const {
        uint64_t method = 0;
        check(!novaclr_resolve(id, caller, "IntegerCalls", name.c_str(), "i32(i32)", &method) && method, "resolve");
        return method;
    }
    int32_t invoke(uint64_t method, int32_t x, int32_t status) const {
        int32_t result = sentinel;
        const auto actual = novaclr_invoke_i32(id, method, &x, 1, &result);
        if (actual != status) {
            char message[1024]{};
            uint32_t count = 0;
            novaclr_diagnostic(message, sizeof(message), &count);
            std::cerr << "input=" << x << " status=" << actual << " " << message << '\n';
        }
        check(actual == status && (!status || result == sentinel), "status or failure publication");
        return result;
    }
};

#ifdef NOVACLR_BCL_AUDIT
struct Audit {
    const Image* user = nullptr;
    const Image* core = nullptr;
    uint32_t method = 0, expected = 0;
    unsigned depth = 0, calls = 0, returns = 0, unwinds = 0, throws = 0;
    struct Edge { uint32_t caller, offset, token, callee; };
    std::array<Edge, 4> stack{};
    unsigned constrained = 0, forwards = 0;
} audit;

extern "C" void priority_trace(const char*, const char*, uint32_t, uint32_t, uint32_t, uint32_t) {}
extern "C" void priority_managed(const uint8_t*, uint32_t, uint32_t, uint32_t,
                                 const uint8_t*, uint32_t, const char*, const char*) {}
extern "C" void priority_linked(const uint8_t* from, uint32_t caller, uint32_t il, uint32_t operand,
                                const uint8_t* to, uint32_t callee, const char*, const char* name, const char* event) {
    if (!audit.user) return;
    const auto hash = audit.core->sha256.data();
    check(!std::memcmp(to, hash, 32), "target digest");
    const std::string_view kind(event);
    if (kind == "throw") {
        check(!std::memcmp(from, hash, 32) && caller == callee && !operand && audit.depth == 2 &&
              audit.stack[1].callee == callee, "overflow origin");
        ++audit.throws;
        return;
    }
    const bool enter = kind == "enter";
    if (enter) {
        check(audit.depth < audit.stack.size() && (!audit.depth || audit.stack[audit.depth - 1].callee == caller), "edge nesting");
        audit.stack[audit.depth++] = {caller, il, operand, callee};
    }
    check(audit.depth, "orphan event");
    const auto edge = audit.stack[audit.depth - 1];
    check(edge.caller == caller && edge.offset == il && edge.token == operand && edge.callee == callee,
          "wrong return edge");
    if (audit.depth == 1) {
        check(!std::memcmp(from, audit.user->sha256.data(), 32) && caller == audit.method &&
              operand >> 24 == 43 && callee >> 24 == 6 && std::string_view(name).find("Create") == 0,
              "lost MethodSpec identity");
        if (audit.expected) check(callee == audit.expected, "wrong interface implementation token");
        const auto& method = audit.user->methods.at((caller & 0xffffffu) - 1);
        size_t at = method.il_offset + il;
        check(il + 5 <= method.il_size, "not a user instruction");
        if (audit.user->bytes.at(at) == 0xfe) {
            check(il + 11 <= method.il_size && audit.user->bytes.at(at + 1) == 0x16 &&
                  audit.user->bytes.at(at + 5) == 27, "wrong constrained prefix");
            at += 6;
            if (enter) ++audit.constrained;
        }
        uint32_t raw = 0;
        check(audit.user->bytes.at(at) == 0x28, "not a user call");
        std::memcpy(&raw, audit.user->bytes.data() + at + 1, sizeof(raw));
        check(operand == raw, "substituted operand");
        if (enter) ++audit.calls;
        else if (kind == "return") ++audit.returns;
        else ++audit.unwinds;
    } else {
        check(!std::memcmp(from, hash, 32), "wrong nested digest");
        if (enter && audit.depth == 3 && std::string_view(name) == "TryConvertTo") {
            const auto& parent = audit.core->methods.at((caller & 0xffffffu) - 1);
            check(operand >> 24 == 43 && parent.name.find(".TryConvertTo") != std::string::npos,
                  "wrong conversion forwarding body");
            ++audit.forwards;
        }
    }
    if (!enter) {
        check(kind == "return" || kind == "unwind", "unexpected event");
        --audit.depth;
    }
}
#endif

void rows(const Image& user, const Bytes& facade, const Image& core, const char* oracle, bool reverse, bool matrix) {
    Context ctx;
    uint64_t owner = 0;
    if (reverse) {
        ctx.load(core.bytes);
        ctx.load(facade);
        owner = ctx.load(user.bytes);
    } else {
        owner = ctx.load(user.bytes);
        ctx.load(facade);
        ctx.load(core.bytes);
    }
    std::ifstream data(oracle);
    std::string name, expected;
    int32_t x = 0;
    unsigned count = 0, failures = 0;
    uint32_t token = 0;
    std::string prior;
    uint64_t method = 0;
    uint32_t selected = 0;
    std::map<std::string, std::set<int32_t>> cases;
    std::set<uint32_t> implementations;
    while (data >> name >> token >> x >> expected >> selected) {
        const bool generated = name.find("Case") == 0;
        check(generated == (selected != 0), "missing matrix implementation");
        if (generated) {
            check(matrix && (selected >> 24) == 6 && cases[name].insert(x).second, "bad matrix case");
            implementations.insert(selected);
        }
        if (name != prior) method = ctx.resolve(owner, name);
        prior = name;
        check(user.methods.at((token & 0xffffffu) - 1).name == name, "bad oracle method");
#ifdef NOVACLR_BCL_AUDIT
        audit = {};
        audit.user = &user;
        audit.core = &core;
        audit.method = token;
        audit.expected = selected;
        const bool constrained = generated || name.find("Generic") == 0;
        if (name == "ViaMethod" || name == "ViaType" || constrained) {
            const auto* inner = generated ? (name.at(4) == '0' ? "Check" : name.at(4) == '1' ? "Saturate" : "Truncate") :
                                name == "ViaMethod" ? "Closed" : name == "ViaType" ? "Apply" :
                                name == "GenericSlot" ? "Truncate" : name == "GenericRepeat" ? "Repeat" :
                                (name == "GenericSaturation" || name == "GenericMixed") ? "Saturate" : "Check";
            for (const auto& m : user.methods) {
                if (m.name == inner) audit.method = m.token;
            }
            check(audit.method != token, "missing generic caller");
        }
#endif
        const bool overflow = expected == "overflow";
        const auto actual = ctx.invoke(method, x, overflow ? 6 : 0);
        if (overflow) {
            ++failures;
            char diagnostic[2048]{};
            uint32_t size = 0;
            check(!novaclr_diagnostic(diagnostic, sizeof(diagnostic), &size), "no overflow diagnostic");
            const std::string_view text(diagnostic);
            check(text.find("System.OverflowException") != text.npos &&
                  text.find("IntegerCalls.dll!IntegerCalls.") != text.npos &&
                  text.find("origin=0x06") != text.npos && text.find("System.Private.CoreLib.dll!") != text.npos &&
                  text.find("TryConvert") != text.npos, "lost managed origin");
        } else {
            if (actual != std::stoi(expected)) {
                std::cerr << name << '(' << x << ") expected=" << expected << " actual=" << actual << '\n';
                throw std::runtime_error("unexpected managed result");
            }
        }
#ifdef NOVACLR_BCL_AUDIT
        const bool caught = (name == "Catch" || name == "CatchFloat" || name == "GenericCatch") && actual == -403;
        const bool two = name == "Both" || name == "ViaMethod" || name == "ViaType" ||
                         name == "GenericMixed" || name == "GenericRepeat";
        const unsigned calls = two ? 2 : name == "Chain" ? 3 : name == "ConvertUnsigned" ? 0 : 1;
        const auto destination = name.substr(name.rfind('_') + 1);
        const bool unsigned_result = destination == "byte" || destination == "char" || destination == "ushort" ||
                                     destination == "uint" || destination == "ulong" || destination == "nuint";
        const bool forwarded_pair = generated && name.at(4) != '0' && unsigned_result &&
            (name.find("_float_") != name.npos || name.find("_double_") != name.npos);
        const bool forward = forwarded_pair || name == "GenericSaturation" || name == "GenericMixed" || name == "GenericSlot" ||
                             name == "SaturatedFloat" || name == "TruncatedFloat" || name == "GenericRepeat";
        if (audit.depth || audit.calls != calls || audit.returns + audit.unwinds != calls ||
            audit.throws != unsigned(overflow || caught) || audit.unwinds != audit.throws ||
            audit.constrained != (constrained ? calls : 0) || audit.forwards != (forward ? calls : 0)) {
            std::cerr << name << '(' << x << ") edges=" << audit.calls << " forwards=" << audit.forwards
                      << " constrained=" << audit.constrained << '\n';
            throw std::runtime_error("audit route");
        }
        audit.user = nullptr;
#endif
        ++count;
    }
    check(data.eof() && count == (matrix ? 7518u : 420u) && (matrix ? failures > 34 : failures == 34),
          "incomplete oracle");
    if (matrix) {
        check(cases.size() == 507 && implementations.size() == 39, "incomplete closed target matrix");
        for (const auto& item : cases) check(item.second.size() == 14, "incomplete matrix row");
    }
    int32_t input[] = {1, 256, 2};
    int32_t output[] = {19, 23, 29};
    check(novaclr_invoke_i32_batch(ctx.id, ctx.resolve(owner, "Checked"), input, 1, 3, output) == 6 &&
          output[0] == 19 && output[1] == 23 && output[2] == 29, "batch partial publication");
    check(ctx.invoke(ctx.resolve(owner, "Checked"), 197, 0) == 197, "batch retry");
    std::cout << (reverse ? "dependencies-first " : "caller-first ") << count << " rows, "
              << failures << " overflows\n";
}

void invalid(const Image& user, const Bytes& facade, const Image& core) {
    // A loaded facade commits the call to a real forwarded definition.
    // Retry the same handle after completing the dependency set.
    for (bool facade_first : {true, false}) {
        Context ctx;
        const auto owner = ctx.load(user.bytes);
        ctx.load(facade_first ? facade : core.bytes);
        const auto method = ctx.resolve(owner, "Native");
        ctx.invoke(method, -257, 5);
        const auto generic = ctx.resolve(owner, "GenericSaturation");
        ctx.invoke(generic, 256, 5);
        ctx.load(facade_first ? core.bytes : facade);
        check(ctx.invoke(method, -257, 0) == -1, "dependency retry");
        check(ctx.invoke(generic, 256, 0) == 255, "constrained dependency retry");
    }
    // Same assembly name, incompatible version. Load the image successfully,
    // then force resolution to use the exact AssemblyRef from the caller.
    const metadata::PeView pe(facade);
    const metadata::Tables tables(pe);
    auto corrupt = facade;
    corrupt.at(tables.offset(32, 1, 1)) ^= 1;
    Context ctx;
    const auto owner = ctx.load(user.bytes);
    ctx.load(core.bytes);
    ctx.load(corrupt);
    ctx.invoke(ctx.resolve(owner, "Checked"), 19, 5);
    ctx.invoke(ctx.resolve(owner, "GenericSaturation"), 256, 5);
}

void internal(const Image& user, const Bytes& raw, const Image& core) {
    const auto facade = metadata::parse_image(raw.data(), raw.size());
    const std::vector<const Image*> dependencies{&core, &user, &facade};
    typed::ModuleIndex index;
    const auto plan_for = [&](std::string_view name) {
        for (const auto& method : user.methods) {
            if (method.name == name) return index.compile(user, method, dependencies);
        }
        throw std::runtime_error("unknown user method");
    };
    const auto both = plan_for("Both");
    check(both.linked_calls.size() == 2, "missing closed graph");
    const auto& left = *both.linked_calls.begin()->second;
    const auto& right = *both.linked_calls.rbegin()->second;
    check(left.conversion() && right.conversion() && left.root().function.origin == &core &&
          right.root().function.origin == &core && left.root().function.method == right.root().function.method &&
          left.root().arguments.method != right.root().arguments.method &&
          left.root().function.signature.parameters == right.root().function.signature.parameters,
          "lost signed/unsigned method instance identity");

    for (const auto name : {"ViaMethod", "ViaType"}) {
        const auto scoped = plan_for(name);
        check(scoped.linked_calls.size() == 2, "caller scope collapsed");
        const auto x = scoped.linked_calls.begin()->first;
        const auto y = scoped.linked_calls.rbegin()->first;
        const auto& a = *scoped.linked_calls.at(x);
        const auto& b = *scoped.linked_calls.at(y);
        check(a.scoped() && b.scoped() && a.conversion() && b.conversion() &&
              scoped.calls.at(x).method == scoped.calls.at(y).method &&
              a.root().function.method == b.root().function.method &&
              a.root().arguments.method != b.root().arguments.method, "projected MethodSpec identity");
    }
    const auto mixed = plan_for("GenericMixed");
    check(mixed.linked_calls.size() == 2, "constrained calls shared an instance");
    const auto& first = *mixed.linked_calls.begin()->second;
    const auto& last = *mixed.linked_calls.rbegin()->second;
    check(first.conversion() && last.conversion() && first.conversion_constraint() >> 24 == 27 &&
          first.conversion_constraint() == last.conversion_constraint() &&
          mixed.calls.at(mixed.linked_calls.begin()->first).method ==
              mixed.calls.at(mixed.linked_calls.rbegin()->first).method &&
          first.root().slots.parameters != last.root().slots.parameters &&
          first.root().slots.result != last.root().slots.result, "wrong constrained projection");
    // Repeated constrained calls share a closed graph while retaining the
    // two original call positions, prefix operands and instruction charges.
    auto repeated = plan_for("GenericRepeat");
    check(repeated.linked_calls.size() == 1, "duplicate constrained graph");
    const typed::Module caller_module(user);
    unsigned repeated_sites = 0;
    for (auto& item : repeated.methods) {
        auto& fn = item.second;
        if (fn.method->name != "Repeat") continue;
        typed::verify(caller_module, repeated, fn);
        for (auto& ins : fn.code) {
            if (!ins.constraint) continue;
            ++repeated_sites;
            const auto original = ins.constraint;
            ins.constraint = 0;
            try {
                typed::verify(caller_module, repeated, fn);
                throw std::runtime_error("accepted erased constraint");
            } catch (const ir::Error& e) {
                check(e.status == 3 && e.token == fn.method->token && e.il_offset == ins.il, "bad prefix rejection");
            }
            ins.constraint = original;
        }
        typed::verify(caller_module, repeated, fn);
    }
    check(repeated_sites == 2, "lost constrained call position");

    const auto saturated = plan_for("GenericSaturation");
    check(saturated.linked_calls.size() == 1 && saturated.methods.size() == 2, "unexpected saturation closure");
    const auto& root = *saturated.linked_calls.begin()->second;
    const auto* conversion = root.conversion();
    const auto type = metadata::ElementType::R8;
    uint64_t slot = 0;
    check(conversion && root.root().function.origin == &core, "missing constrained conversion");
    const auto nested_sat = conversion->execute_bits(type, 0x4070000000000000ull, slot);  // 256.0
    check(!nested_sat.status && slot == 255, "standalone saturation");
    auto charge = nested_sat.steps;
    for (const auto& fn : saturated.methods) charge += fn.second.code.size();  // Straight-line user IL.
    const int32_t high = 256;
    for (uint64_t budget = 0; budget < charge; ++budget) {
        try {
            (void)typed::execute(saturated, &high, 1, budget, 6);
            throw std::runtime_error("undercharged constrained conversion");
        } catch (const ir::Error& e) {
            check(e.status == 7, "constrained budget error");
        }
    }
    try {
        (void)typed::execute(saturated, &high, 1, charge, 5);
        throw std::runtime_error("missing forwarding depth");
    } catch (const ir::Error& e) {
        check(e.status == 7 && e.image == &core && e.caller_image == &user, "lost forwarding depth site");
    }
    check(typed::execute(saturated, &high, 1, charge, 6) == 255, "wrong exact forwarding budget");
    {
        // Observe a private helper mutation through the original user DLL.
        const auto target = typed::scalar_conversion_targets(*root.root().module, type, metadata::ElementType::U1,
                                                            typed::IntegerConversionMode::Saturating);
        const auto* helper = target.to_helper.method;
        check(helper && helper->il_size > 0x3f, "missing private saturation helper");
        const auto limit = helper->il_offset + 0x3a;
        auto changed = core.bytes;
        check(changed.at(limit) == 0x20 && changed.at(limit + 1) == 255, "unexpected saturation IL");
        changed.at(limit + 1) = 211;
        Context altered;
        altered.load(changed);
        altered.load(raw);
        const auto caller = altered.load(user.bytes);
        check(altered.invoke(altered.resolve(caller, "GenericSaturation"), high, 0) == 211,
              "ignored user-to-private-helper edge");
    }


    const auto plan = plan_for("Checked");
    check(plan.linked_calls.size() == 1, "wrong checked graph");
    const auto& graph = *plan.linked_calls.begin()->second;
    {
        const metadata::PeView pe(user.bytes);
        const metadata::Tables tables(pe);
        const auto token = plan.linked_calls.begin()->first;
        const auto spec = metadata::read_method_spec(pe, tables, token, {});
        const auto sig = tables.blob(tables.get(10, spec.method_token & 0xffffffu, 2));
        auto forged = user.bytes;
        check(sig.size == 6 && forged.at(sig.offset + 3) == 5, "unexpected Byte signature");
        forged.at(sig.offset + 3) = 4; // signedness changed with no stack-width change
        Context forged_context;
        forged_context.load(core.bytes);
        forged_context.load(raw);
        const auto foreign = forged_context.load(forged);
        forged_context.invoke(forged_context.resolve(foreign, "Checked"), 19, 5);
    }
    const auto* body = graph.conversion();
    check(body && &body->method() == graph.root().function.method, "missing checked graph");
    const int32_t input = 19;
    uint64_t output = 0;
    const auto nested = body->execute_bits(metadata::ElementType::I4, input, output);
    check(!nested.status && nested.steps > 0 && output == input, "failed standalone execution");
    // The caller charges each of ldarg.0, call and ret once.
    const auto total = nested.steps + 3;
    for (uint64_t budget = 0; budget < total; ++budget) {
        try {
            (void)typed::execute(plan, &input, 1, budget, 4);
            throw std::runtime_error("unmetered conversion instruction");
        } catch (const ir::Error& e) {
            check(e.status == 7, "wrong budget status");
            if (budget >= 2 && budget < total - 1)
                check(e.image == &core && e.caller_image == &user && e.caller_token == plan.entry &&
                      e.caller_il == 1, "lost instruction exhaustion site");
        }
    }
    check(typed::execute(plan, &input, 1, total, 4) == input, "double-charged conversion");
    try {
        (void)typed::execute(plan, &input, 1, total, 3);
        throw std::runtime_error("missing depth limit");
    } catch (const ir::Error& e) {
        check(e.status == 7, "wrong depth failure");
    }

    // Alter just the CLI checked conversion in a private copy. If any
    // earlier intrinsic handles the call, this edit cannot affect it.
    const auto fault = body->execute_bits(metadata::ElementType::I4, 256, output);
    check(fault.status == 6 && fault.image == &core && fault.method, "no conversion origin");
    auto edited = core.bytes;
    auto& opcode = edited.at(fault.method->il_offset + fault.il_offset);
    check(opcode == 0xb4, "expected conv.ovf.u1");
    opcode = 0xd2;
    Context ctx;
    ctx.load(edited);
    ctx.load(raw);
    const auto owner = ctx.load(user.bytes);
    check(ctx.invoke(ctx.resolve(owner, "Checked"), 256, 0) == 0, "ignored edited managed helper");
}

}  // namespace

int main(int argc, char** argv) {
    const bool matrix = argc == 6 && std::string_view(argv[5]) == "--matrix";
    if (!matrix && argc != 5) return 2;
    using namespace novaclr;
    try {
        const auto source = read_file(argv[1]);
        const auto platform = read_file(argv[2]);
        const auto facade = read_file(argv[3]);
        const auto user = metadata::parse_image(source.data(), source.size());
        const auto core = metadata::parse_image(platform.data(), platform.size());
        rows(user, facade, core, argv[4], false, matrix);
        rows(user, facade, core, argv[4], true, matrix);
        invalid(user, facade, core);
        internal(user, facade, core);
        std::cout << "PASS missing and wrong dependencies, recovery, batch, closure, budgets and edited IL\n";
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
