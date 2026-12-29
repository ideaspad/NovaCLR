// Differential Half conversions through the published scalar ABI v1.
// Metadata below is used to check identity and to prepare isolated altered
// images. The matrix uses the ABI. A separate probe checks internal budgets.
#include <novaclr.h>
#include "vm/managed_calls.h"
#include "vm/typed/module_index.h"
#include "vm/typed/linked_conversion_callsite.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr::metadata;
namespace typed = novaclr::vm::typed;
using Bytes = std::vector<uint8_t>;
constexpr uint32_t mask = 0xffffff;
constexpr int32_t sentinel = -9754217;

void check(bool ok, const char* reason) {
    if (!ok) {
        std::cerr << "check failed: " << reason << '\n';
        throw std::runtime_error(reason);
    }
}

Image load(const char* file) {
    std::ifstream input(file, std::ios::binary);
    check(input.good(), "missing PE");
    const Bytes data{std::istreambuf_iterator<char>(input), {}};
    return parse_image(data.data(), data.size());
}

template<class T>
T read(std::istream& stream) {
    T value;
    check(static_cast<bool>(stream.read(reinterpret_cast<char*>(&value), sizeof(value))), "short oracle");
    return value;
}

std::string diagnostic() {
    char message[2048]{};
    uint32_t size = 0;
    check(!novaclr_diagnostic(message, sizeof(message), &size), "diagnostic");
    return message;
}

struct Context {
    uint64_t id = 0, user = 0;
    Context() { check(!novaclr_create(NOVACLR_ABI_V1, &id) && id, "create"); }
    ~Context() { novaclr_destroy(id); }
    uint64_t add(const Bytes& bytes) const {
        uint64_t token = 0;
        check(!novaclr_load(id, bytes.data(), static_cast<uint32_t>(bytes.size()), &token) && token, "load");
        return token;
    }
    uint64_t resolve(const std::string& name) const {
        uint64_t method = 0;
        check(!novaclr_resolve(id, user, "HalfAbi", name.c_str(), "i32(i32)", &method) && method, "resolve");
        return method;
    }
    int32_t invoke(uint64_t method, int32_t x, int32_t status = 0) const {
        int32_t output = sentinel;
        const auto code = novaclr_invoke_i32(id, method, &x, 1, &output);
        if (code != status) {
            std::cerr << "input=" << x << " status=" << code << " expected=" << status
                      << " " << diagnostic() << '\n';
        }
        check(code == status && (!code || output == sentinel), "wrong status or failure publication");
        return output;
    }
};

struct Route {
    uint8_t tag, mode;
    uint32_t root, caller, operand, slot, target;
};

#ifdef NOVACLR_BCL_AUDIT
struct Audit {
    const Image* user = nullptr;
    const Image* core = nullptr;
    const Route* route = nullptr;
    struct Edge { uint32_t caller, il, token, callee; };
    std::array<Edge, 32> stack{};
    uint32_t depth = 0, entries = 0, throws = 0, unwinds = 0, returned = 0;
    uint32_t fields = 0, from_bits = 0, to_bits = 0, operators = 0, observations = 0;
    uint32_t services = 0;
} audit;

extern "C" void priority_trace(const char*, const char*, uint32_t, uint32_t, uint32_t, uint32_t) {}
extern "C" void priority_managed(const uint8_t*, uint32_t, uint32_t, uint32_t,
                                 const uint8_t*, uint32_t, const char*, const char*) {}
extern "C" void priority_linked(const uint8_t* from, uint32_t caller, uint32_t il, uint32_t operand,
                                const uint8_t* to, uint32_t callee, const char* type, const char* name,
                                const char* event) {
    if (!audit.route) return;
    const auto& route = *audit.route;
    const auto hash = audit.core->sha256.data();
    const std::string_view kind(event), owner(type), method(name);
    check(!std::memcmp(to, hash, 32), "wrong linked target digest");
    if (kind == "service") {
        const auto& source = audit.core->methods.at((caller & mask) - 1);
        const auto& target = audit.core->methods.at((callee & mask) - 1);
        check(route.tag == 12 && audit.depth == 1 && caller == audit.stack[0].callee &&
              !std::memcmp(from, hash, 32) && source.type == "System.BitConverter" &&
              source.name == "SingleToInt32Bits" && target.name == method && target.type == owner &&
              owner == "System.Runtime.CompilerServices.Unsafe" && method == "BitCast" &&
              operand >> 24 == 43 && il + 5 <= source.il_size && audit.core->bytes.at(source.il_offset + il) == 0x28 &&
              !std::memcmp(audit.core->bytes.data() + source.il_offset + il + 1, &operand, sizeof(operand)) &&
              audit.services == audit.observations, "unexpected reinterpretation service");
        ++audit.services;
        return;
    }
    if (kind == "throw") {
        check(audit.depth && !std::memcmp(from, hash, 32) && !operand && caller == callee &&
              callee == audit.stack[audit.depth - 1].callee && owner == "System.Half" &&
              method == "op_CheckedExplicit" &&
              il < audit.core->methods.at((callee & mask) - 1).il_size, "wrong throw site");
        ++audit.throws;
        return;
    }
    const bool enter = kind == "enter";
    if (enter) {
        check(audit.depth < audit.stack.size() && (!audit.depth || audit.stack[audit.depth - 1].callee == caller),
              "call nesting");
        audit.stack[audit.depth++] = {caller, il, operand, callee};
    }
    check(audit.depth, "orphan audit event");
    const auto edge = audit.stack[audit.depth - 1];
    check(edge.caller == caller && edge.il == il && edge.token == operand && edge.callee == callee, "return identity");
    if (audit.depth == 1 && route.tag == 12 && owner == "System.BitConverter" && method == "SingleToInt32Bits") {
        // The wrapper observes the returned Single through a second linked
        // MemberRef. It must follow the completed generic call on this row.
        const auto& source = audit.user->methods.at((caller & mask) - 1);
        const auto& target = audit.core->methods.at((callee & mask) - 1);
        check(!std::memcmp(from, audit.user->sha256.data(), 32) && source.type == "HalfAbi" &&
              source.name == audit.user->methods.at((route.root & mask) - 1).name &&
              target.type == owner && target.name == method && operand >> 24 == 10 &&
              il + 5 <= source.il_size && audit.user->bytes.at(source.il_offset + il) == 0x28 &&
              !std::memcmp(audit.user->bytes.data() + source.il_offset + il + 1, &operand, sizeof(operand)) &&
              audit.returned == audit.observations + 1 && (enter || kind == "return"), "Single observation");
        if (!enter) ++audit.observations;
    } else if (audit.depth == 1) {
        check(!std::memcmp(from, audit.user->sha256.data(), 32) && il == 1 && caller == route.caller &&
              operand == route.operand && callee == route.target && method.find("Create") == 0, "MethodSpec edge");
        if (enter) ++audit.entries;
        else if (kind == "return") ++audit.returned;
        else ++audit.unwinds;
    } else {
        check(!std::memcmp(from, hash, 32), "wrong nested digest");
        if (enter && owner == "System.BitConverter") {
            if (method == "HalfToInt16Bits") ++audit.fields;
            if (method == "UInt32BitsToSingle") ++audit.from_bits;
            if (method == "SingleToUInt32Bits") ++audit.to_bits;
        }
        if (enter && owner == "System.Half" && method == "op_Explicit") ++audit.operators;
    }
    if (!enter) {
        check(kind == "return" || kind == "unwind", "unexpected linked event");
        --audit.depth;
    }
}
#endif

struct Stats {
    uint32_t inputs = 0, overflow = 0, abi_inputs = 0;
    std::set<std::pair<uint8_t, uint8_t>> routes;
};

struct Outcome {
    uint8_t status;
    uint64_t bits;
};

void compare(std::istream& stream, const Context& ctx, const Image& app, const Image& core, Stats& stats) {
    const Route route{read<uint8_t>(stream), read<uint8_t>(stream), read<uint32_t>(stream),
                      read<uint32_t>(stream), read<uint32_t>(stream), read<uint32_t>(stream),
                      read<uint32_t>(stream)};
    check(stats.routes.emplace(route.tag, route.mode).second, "duplicate route");
    const auto& root = app.methods.at((route.root & mask) - 1);
    const auto& caller = app.methods.at((route.caller & mask) - 1);
    check(root.type == "HalfCalls" && caller.type == root.type && route.operand >> 24 == 43 &&
          caller.il_size == 13 && app.bytes.at(caller.il_offset + 1) == 0xfe &&
          app.bytes.at(caller.il_offset + 2) == 0x16 && app.bytes.at(caller.il_offset + 7) == 0x28 &&
          !std::memcmp(app.bytes.data() + caller.il_offset + 8, &route.operand, sizeof(route.operand)) &&
          core.methods.at((route.slot & mask) - 1).name == "Create" + caller.name, "source IL or slot");
    std::vector<Outcome> reference(65536);
    uint32_t errors = 0;
    for (auto& item : reference) {
        item = {read<uint8_t>(stream), read<uint64_t>(stream)};
        if (item.status) {
            check(item.status == 6 && !route.mode, "reference status");
            ++errors;
        }
    }
    const bool wide = route.tag == 10 || route.tag == 11 || route.tag == 24 || route.tag == 25;
    for (uint32_t word = 0; word <= unsigned(wide); ++word) {
        const auto name = root.name + (word ? "High" : "");
        const auto method = ctx.resolve(name);
#ifdef NOVACLR_BCL_AUDIT
        audit = {};
        audit.user = &app;
        audit.core = &core;
        audit.route = &route;
#endif
        // Typed plans live for exactly one ABI invocation. Each batch
        // shares a verified plan but every row receives a fresh budget.
        std::vector<int32_t> success, overflow;
        for (int32_t x = 0; x <= UINT16_MAX; ++x) {
            (reference[x].status ? overflow : success).push_back(x);
        }
        const auto batch = [&](uint64_t id, const std::vector<int32_t>& inputs, bool throws) {
            std::vector<int32_t> outputs(inputs.size(), sentinel);
            const auto code = novaclr_invoke_i32_batch(ctx.id, id, inputs.data(), 1,
                                                       uint32_t(inputs.size()), outputs.data());
            if (code) {
                std::cerr << name << " status=" << code << " " << diagnostic() << '\n';
                throw std::runtime_error("unexpected batch failure");
            }
            for (size_t i = 0; i < inputs.size(); ++i) {
                const auto x = inputs[i];
                const auto expected = throws ? 1u : uint32_t(reference[x].bits >> (32 * word));
                if (uint32_t(outputs[i]) != expected) {
                    std::cerr << name << " input=" << x << " actual=" << outputs[i]
                              << " expected=" << expected << '\n';
                    throw std::runtime_error("value or checked exception mismatch");
                }
                ++stats.abi_inputs;
            }
        };
        batch(method, success, false);
        if (errors) batch(ctx.resolve("Throws" + name), overflow, true);
#ifdef NOVACLR_BCL_AUDIT
        check(!audit.depth && audit.entries == 65536 && audit.throws == errors && audit.unwinds == errors &&
              audit.returned + errors == audit.entries && audit.fields == audit.entries &&
              audit.to_bits == audit.entries && audit.from_bits == audit.entries * 3 &&
              audit.operators >= audit.entries && audit.services == audit.observations &&
              audit.observations == (route.tag == 12 ? audit.entries : 0),
              "unexpected managed edges");
        audit.route = nullptr;
#endif
        if (errors) {
            // Independently check uncaught scalar propagation and publication.
            ctx.invoke(method, overflow.front(), 6);
            const auto error = diagnostic();
            if (error.find("System.OverflowException") == error.npos ||
                error.find("HalfConversions.dll!HalfCalls.Checked") == error.npos ||
                error.find("origin=0x06") == error.npos ||
                error.find("System.Private.CoreLib.dll!System.Half.op_CheckedExplicit") == error.npos) {
                std::cerr << error << '\n';
                throw std::runtime_error("lost overflow origin");
            }
        }
    }
    stats.inputs += 65536;
    stats.overflow += errors;
    std::cout << unsigned(route.tag) << ' ' << unsigned(route.mode) << ' ' << errors << ' '
              << route.target << ' ' << (wide ? 2 : 1) << std::endl;
}

void composition(const Context& ctx) {
    check(ctx.invoke(ctx.resolve("ViaType"), 0xbc00) == -1, "type closure");
    check(ctx.invoke(ctx.resolve("Repeated"), 0xc000) == -2, "repeated constraint");
    check(ctx.invoke(ctx.resolve("Mixed"), 0xc000) == -2, "distinct destination closures");
    check(ctx.invoke(ctx.resolve("ViaBytes"), 0x4000) == 2, "array source");
    const auto caught = ctx.resolve("Caught");
    check(ctx.invoke(caught, 0x7e00) == -301 && ctx.invoke(caught, 0x3c00) == 1, "catch and retry");
    const auto method = ctx.resolve("CheckedInt32");
    int32_t inputs[] = {0x4000, 0x7c00, 0x3c00};
    int32_t outputs[] = {9, 11, 13};
    check(novaclr_invoke_i32_batch(ctx.id, method, inputs, 1, 3, outputs) == 6 &&
          outputs[0] == 9 && outputs[1] == 11 && outputs[2] == 13, "batch failure publication");
    inputs[1] = 0xc000;
    check(!novaclr_invoke_i32_batch(ctx.id, method, inputs, 1, 3, inputs) &&
          inputs[0] == 2 && inputs[1] == -2 && inputs[2] == 1, "batch retry with overlap");
}

// This separate internal probe accounts for the user's straight-line IL
// plus the nested conversion. It contributes no rows to the ABI matrix.
void limits(const Image& user, const Image& runtime, const Image& core) {
    typed::ModuleIndex index;
    const auto compile = [&](std::string_view name) {
        for (const auto& method : user.methods) {
            if (method.type == "HalfAbi" && method.name == name)
                return index.compile(user, method, {&user, &runtime, &core});
        }
        throw std::runtime_error("missing budget method");
    };
    const auto mixed = compile("Mixed");
    check(mixed.linked_calls.size() == 2 && compile("Repeated").linked_calls.size() == 1,
          "lost projection identity or shared graph");
    const auto& first = *mixed.linked_calls.begin()->second;
    const auto& last = *mixed.linked_calls.rbegin()->second;
    check(first.root().slots.parameters == last.root().slots.parameters &&
          first.root().slots.result != last.root().slots.result &&
          mixed.calls.at(mixed.linked_calls.begin()->first).method ==
          mixed.calls.at(mixed.linked_calls.rbegin()->first).method, "collapsed destination types");
    const auto plan = compile("CheckedInt32");
    check(plan.linked_calls.size() == 1 && plan.methods.size() == 3, "wrong closure size");
    const auto& graph = *plan.linked_calls.begin()->second;
    const auto* conversion = graph.conversion();
    check(conversion && graph.scoped() && graph.conversion_constraint() >> 24 == 27 &&
          graph.root().function.origin == &core &&
          graph.root().function.signature.parameters.at(0) == typed::Type{typed::Kind::HalfBits},
          "missing named argument");
    uint64_t result = 0xbcbcbcbc;
    const int32_t input = 0x3c00;
    const auto type = ElementType::ValueType;
    const auto wrong = conversion->execute_bits(ElementType::U2, input, result);
    const auto wide = conversion->execute_bits(type, 0x10000, result);
    check(wrong.status == 2 && !wrong.steps && wide.status == 2 && !wide.steps && result == 0xbcbcbcbc,
          "erased or wide Half storage");
    novaclr::interp::Options options;
    uint32_t maximum = 0;
    options.user = &maximum;
    options.on_enter = [](void* p, const Method&, uint32_t depth) noexcept {
        auto& limit = *static_cast<uint32_t*>(p);
        if (depth > limit) limit = depth;
    };
    const auto nested = conversion->execute_bits(type, input, result, options);
    check(!nested.status && result == 1 && maximum >= 4, "missing operator body");
    auto total = nested.steps;
    for (const auto& fn : plan.methods) total += fn.second.code.size();
    // Bits has returned when the root and generic wrapper lend their budget
    // and the remaining depth to the CoreLib graph.
    const auto depth = maximum + 2;
    for (uint64_t budget = 0; budget < total; ++budget) {
        try {
            (void)typed::execute(plan, &input, 1, budget, depth);
            throw std::runtime_error("undercharged conversion");
        } catch (const novaclr::ir::Error& e) {
            check(e.status == 7, "wrong budget failure");
        }
    }
    try {
        (void)typed::execute(plan, &input, 1, total, depth - 1);
        throw std::runtime_error("undercharged depth");
    } catch (const novaclr::ir::Error& e) {
        check(e.status == 7 && e.image == &core && e.caller_image == &user, "lost depth origin");
    }
    check(typed::execute(plan, &input, 1, total, depth) == 1, "exact budget retry");
}

void controls(const Image& app, const Bytes& facade, const Image& core) {
    for (bool first : {false, true}) {
        Context ctx;
        ctx.user = ctx.add(app.bytes);
        ctx.add(first ? facade : core.bytes);
        const auto id = ctx.resolve("CheckedSingle");
        ctx.invoke(id, 0x3c00, 5);
        ctx.add(first ? core.bytes : facade);
        check(ctx.invoke(id, 0x3c00) == 0x3f800000, "dependency retry");
    }
    const auto altered = [&](const Bytes& user, const Bytes& runtime, const Bytes& image, int32_t status) {
        Context ctx;
        ctx.add(image);
        ctx.add(runtime);
        ctx.user = ctx.add(user);
        return ctx.invoke(ctx.resolve("CheckedSingle"), 0x3c00, status);
    };
    auto wrong_version = facade;
    const PeView pe(facade);
    const Tables tables(pe);
    wrong_version.at(tables.offset(32, 1, 1)) ^= 1;
    altered(app.bytes, wrong_version, core.bytes, 5);

    // Substitute an I4 for a Half at a local MethodSpec call. Equal bit
    // widths or an in-range payload must never suffice to authorize this.
    size_t call = 0, prefix = 0;
    for (const auto& method : app.methods) {
        if (method.type == "HalfAbi" && method.name == "CheckedSingle") call = method.il_offset + 1;
        if (method.type == "HalfCalls" && method.name == "Checked") prefix = method.il_offset + 1;
    }
    check(call && prefix && app.bytes.at(call) == 0x28 && app.bytes.at(call + 4) == 6 &&
          app.bytes.at(prefix) == 0xfe && app.bytes.at(prefix + 1) == 0x16, "missing user sites");
    auto user = app.bytes;
    std::fill_n(user.data() + call, 5, uint8_t{});
    altered(user, facade, core.bytes, 3);
    user = app.bytes;
    std::fill_n(user.data() + prefix, 6, uint8_t{});
    altered(user, facade, core.bytes, 5);

    // A private in-memory arithmetic change must affect a public result.
    // It never contributes to the oracle or to the exhaustive totals.
    const typed::Module module(core);
    const MethodSignatureReader reader(module.pe, module.tables);
    size_t shift = 0;
    for (const auto& method : core.methods) {
        if (method.type != "System.Half" || method.name != "op_Explicit" ||
            reader.read(method.token).signature.children.at(0).kind != ElementType::R4) continue;
        typed::Function fn;
        fn.method = &method;
        typed::decode(module, fn);
        for (const auto& ins : fn.code) {
            if (ins.op == 0x1f && ins.operand == 13) shift = method.il_offset + ins.il + 1;
        }
    }
    check(shift && core.bytes.at(shift) == 13, "missing arithmetic site");
    auto image = core.bytes;
    --image.at(shift);
    check(altered(app.bytes, facade, image, 0) != 0x3f800000, "modified Half IL had no effect");
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 5 && novaclr_abi_version() == NOVACLR_ABI_V1, "expected user, facade, CoreLib and reference");
    const auto app = load(argv[1]), runtime = load(argv[2]), core = load(argv[3]);
    controls(app, runtime.bytes, core);
    limits(app, runtime, core);
    Context ctx;
    ctx.user = ctx.add(app.bytes);
    ctx.add(runtime.bytes);
    ctx.add(core.bytes);
    composition(ctx);
    std::ifstream stream(argv[4], std::ios::binary);
    check(read<uint32_t>(stream) == 0x48414c46 && read<uint32_t>(stream) >> 24 == 2, "invalid oracle");
    Stats stats;
    while (stream.peek() != std::char_traits<char>::eof()) compare(stream, ctx, app, core, stats);
    check(stream.eof() && stats.routes.size() == 26 && stats.inputs == 26 * 65536 && stats.overflow &&
          stats.abi_inputs == 38 * 65536, "incomplete ABI matrix");
    std::cout << "PASS closures=" << stats.routes.size() << " inputs=" << stats.inputs
              << " overflow=" << stats.overflow << " abi_inputs=" << stats.abi_inputs
              << " controls=ok batch=ok catch=ok\n";
    return 0;
} catch (const ParseError& error) {
    std::cerr << "metadata at " << error.offset << ": " << error.reason << '\n';
    return 1;
} catch (const novaclr::ir::Error& error) {
    std::cerr << "IL at " << error.il_offset << ": " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
