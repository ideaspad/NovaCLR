#include "aot/bridge.h"
#include "metadata/type_spec.h"
#include "vm/managed_calls.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using metadata::Image;
using metadata::Method;
using Images = std::vector<const Image*>;

void check(bool value, int line) {
    if (value) return;
    std::fprintf(stderr, "integer graph check failed at %d\n", line);
    std::exit(1);
}
#define CHECK(expr) check((expr), __LINE__)

Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>{input}, {}};
    return metadata::parse_image(bytes.data(), bytes.size());
}

struct Row {
    int32_t args[2];
    std::array<std::string, 5> expected;
};

const Method& entry(const Image& app, const char* name) {
    const Method* target = nullptr;
    CHECK(!metadata::resolve_method(app, "Root", name, "i32(i32,i32)", target));
    return *target;
}

void compare(const interp::Result& a, const interp::Result& b) {
    CHECK(a.status == b.status && a.steps == b.steps && a.value == b.value);
    CHECK(a.image == b.image && a.method == b.method && a.il_offset == b.il_offset);
    if (a.status) CHECK(!a.value && a.reason && b.reason && std::string(a.reason) == b.reason);
}

void rejected(const aot::WideRun& run, int32_t status) {
    CHECK(run.result.status == status && !run.result.value && !run.result.steps);
    CHECK(!run.counts.generated_roots && !run.counts.interpreted_roots &&
          !run.counts.generated_helpers && !run.counts.interpreted_helpers);
}

const auto& package() {
    return aot::generated_integer_graph();
}

size_t index_of(const ir::Program& graph, const Method& method) {
    for (size_t i = 0; i < graph.functions.size(); ++i)
        if (graph.functions[i].method == &method) return i;
    CHECK(false);
    return 0;
}

bool selected(const ir::Function& fn, const std::string& mode) {
    if (mode == "none" || mode == "bool-none" || mode == "switch-none" || mode == "checked-none") return false;
    const auto& owner = fn.image->assembly_name;
    const auto& name = fn.method->name;
    if (mode == "checked-mixed") {
        if (owner == "Left") return name == "Mix" || name == "Ratio" || name == "Width";
        if (owner == "Right") return name == "Map";
        if (owner == "Common") return name == "Pick" || name == "Width";
        CHECK(owner == "Tail");
        return name == "Shift" || name == "Divide";
    }
    if (mode == "switch-mixed") {
        if (owner == "Left") return name == "Mix" || name == "Ratio";
        if (owner == "Right") return name == "Map";
        if (owner == "Common") return name == "Pick" || name == "Mix";
        CHECK(owner == "Tail");
        return name == "Shift" || name == "Divide";
    }
    if (mode == "bool-mixed") {
        if (owner == "Left") return name == "Check" || name == "Measure";
        if (owner == "Right") return name == "Match" || name == "Ratio";
        if (owner == "Common") return name == "Invert" || name == "Test" || name == "Quotient";
        CHECK(owner == "Tail");
        return name == "Before" || name == "Move" || name == "Add";
    }
    if (mode != "partial") return true;
    if (owner == "Left") return name == "Enter";
    if (owner == "Right") return name == "Step" || name == "Pass";
    if (owner == "Common") return name == "Pivot" || name == "Fold";
    CHECK(owner == "Tail");
    return name == "Roll";
}

// Count entries independently in the interpreter, then compare with the
// actual prologue and interpreter-branch counts of a single table call.
struct Reference {
    const ir::Program& graph;
    const std::string& mode;
    unsigned generated = 0, interpreted = 0;
    std::vector<const Method*> order{};

    interp::Result run(const Row& row, uint64_t budget, uint32_t depth) {
        generated = interpreted = 0;
        order.clear();
        interp::Options options;
        options.budget = budget;
        options.max_depth = depth;
        options.user = this;
        options.on_enter = [](void* user, const Method& method, uint32_t level) noexcept {
            if (level == 1) return;
            auto& self = *static_cast<Reference*>(user);
            self.order.push_back(&method);
            const auto& fn = self.graph.functions[index_of(self.graph, method)];
            if (selected(fn, self.mode)) ++self.generated;
            else ++self.interpreted;
        };
        return interp::execute(graph, row.args, 2, options);
    }
};

// Observe the exact loaded MethodDef immediately before each generated
// prologue. Matching only aggregate counts could hide two swapped choices.
struct Observed : aot::MixedWidePlan {
    const ir::Program& graph;
    const std::string& mode;
    const ir::Function* pending = nullptr;
    unsigned i8_total = 0, i8_generated = 0;
    const Reference* reference = nullptr;
    unsigned entered = 0, helpers = 0;

    Observed(const vm::WideBridge& bridge, const std::string& profile)
        : MixedWidePlan(bridge, package()), graph(bridge.program()), mode(profile) {
        on_helper_aot = [](aot::MixedWidePlan* plan, uint32_t token) noexcept {
            auto& self = *static_cast<Observed*>(plan);
            CHECK(self.pending && self.pending->method->token == token);
            if (self.pending->frame.result.kind == ir::stack::Kind::I64) ++self.i8_generated;
            self.pending = nullptr;
            ++self.entered;
        };
    }

    void verify(const Row& row, const interp::Result& expected, const Reference& ref) {
        reference = &ref;
        entered = helpers = 0;
        interp::Options options;
        options.on_enter = [](void* user, const Method& method, uint32_t depth) noexcept {
            auto& self = *static_cast<Observed*>(static_cast<aot::Trace*>(user));
            CHECK(!self.pending);
            if (depth == 1) return;
            const auto& trace = *self.reference;
            CHECK(self.helpers < trace.order.size() && trace.order[self.helpers] == &method);
            ++self.helpers;
            const auto& fn = self.graph.functions[index_of(self.graph, method)];
            if (fn.frame.result.kind == ir::stack::Kind::I64) ++self.i8_total;
            if (selected(fn, self.mode)) self.pending = &fn;
        };
        compare(execute(row.args, 2, options), expected);
        CHECK(!pending && entered == ref.generated && helpers == ref.order.size());
        reference = nullptr;
    }
};

void check_graph(const vm::WideBridge& body, const Images& deps, const Row& warm) {
    const auto& graph = body.program();
    const auto& app = *graph.functions.front().image;
    const auto& root = *graph.functions.front().method;
    const auto expected = interp::execute(graph, warm.args, 2);
    CHECK(!expected.status);
    const auto decline = [&](const auto& altered) {
        aot::MixedWideTable table({aot::MixedWidePlan(body, altered)});
        const auto run = table.execute(app, root, deps, warm.args, 2);
        compare(run.result, expected);
        CHECK(!run.counts.generated_roots && !run.counts.generated_helpers);
        CHECK(run.counts.interpreted_roots == 1 && run.counts.interpreted_helpers);
    };
    decline(package().group);
    auto altered = package();
    CHECK(altered.group.caller.target == aot::target_name());
    CHECK(altered.group.caller.pointer_bits == sizeof(void*) * 8);
    altered.group.caller.pointer_bits = sizeof(void*) == 4 ? 64 : 32;
    decline(altered);
    altered = package();
    altered.group.caller.target = sizeof(void*) == 4 ? "x64-windows" : "wasm32-emscripten";
    decline(altered);
    altered = package();
    altered.group.version = aot::wide_chain_version;
    decline(altered);
    decline(aot::WideChainPackage{altered.group, altered.edges});
    altered = package();
    altered.group.dependencies.back()[0] ^= 1;
    decline(altered);
    altered = package();
    std::swap(altered.edges[0], altered.edges[1]);
    decline(altered);
    altered = package();
    altered.edges[0].pop_back();
    decline(altered);
    altered = package();
    CHECK(altered.edges[0].front().source == 0);
    ++altered.edges[0].front().member;
    decline(altered);
    altered = package();
    ++altered.edges[0].back().target.token;
    decline(altered);
    altered = package();
    ++altered.edges[0].back().pc;
    decline(altered);
    altered = package();
    altered.edges[0].back().target.dependency = UINT32_MAX;
    decline(altered);
    altered = package();
    ++altered.group.bindings[0][0].token;
    decline(altered);

    const aot::MixedWidePlan plan(body, package());
    aot::MixedWideTable table({plan}), repeated({plan, plan});
    rejected(repeated.execute(app, root, deps, warm.args, 2), 4);
    rejected(table.execute(app, root, deps, nullptr, 2), 2);
    rejected(table.execute(app, root, deps, warm.args, 1), 2);
    rejected(table.execute(app, root, deps, warm.args, 2, 100, 0), 7);
    auto wrong = deps;
    wrong[1] = wrong[0];
    rejected(table.execute(app, root, wrong, warm.args, 2), 4);
    const auto other_load = *deps.back();
    wrong = deps;
    wrong.back() = &other_load;
    rejected(table.execute(app, root, wrong, warm.args, 2), 4);
    wrong = deps;
    wrong.pop_back();
    rejected(table.execute(app, root, wrong, warm.args, 2), 4);

    const auto original = table.execute(app, root, deps, warm.args, 2);
    aot::MixedWideTable inverted({aot::MixedWidePlan(body, package(), true)});
    const auto forced = inverted.execute(app, root, deps, warm.args, 2);
    compare(forced.result, expected);
    CHECK(!forced.counts.generated_roots && forced.counts.interpreted_roots == 1);
    CHECK(forced.counts.generated_helpers == original.counts.generated_helpers);
    CHECK(forced.counts.interpreted_helpers == original.counts.interpreted_helpers);
    if (root.name != "Plain") return;
    // Left.Step and Right.Step have the same MethodDef and signature.
    // Masking one must leave the other generated even for an interpreted root.
    const auto* first = graph.functions[1].method;
    const auto* second = graph.functions[2].method;
    CHECK(first->token == second->token && first != second);
    aot::MixedWideTable masked({aot::MixedWidePlan(body, package(), true, {first})});
    const auto run = masked.execute(app, root, deps, warm.args, 2);
    compare(run.result, expected);
    CHECK(!run.counts.generated_roots && run.counts.interpreted_roots == 1);
    CHECK(run.counts.generated_helpers == 1 && run.counts.interpreted_helpers == 1);

    altered = package();
    auto& item = altered.group.helpers.front();
    CHECK(item.method.body.name == "Step" && item.dependency == 0);
    const auto& other = altered.group.helpers[1];
    CHECK(other.method.body.name == "Step" && other.dependency == 1);
    item.code = other.code;
    item.method.entry = &item.code->method;
    const auto one_stale = [&](const auto& pkg) {
        const aot::MixedWidePlan stale(body, pkg);
        CHECK(stale.helper_reason(1) == aot::Reason::Incompatible);
        CHECK(stale.helper_reason(2) == aot::Reason::Compiled);
        aot::MixedWideTable local({stale});
        const auto result = local.execute(app, root, deps, warm.args, 2);
        compare(result.result, expected);
        CHECK(result.counts.generated_roots == 1 && result.counts.generated_helpers == 1);
        CHECK(result.counts.interpreted_helpers == 1 && !result.counts.interpreted_roots);
    };
    one_stale(altered);
    altered = package();
    altered.group.helpers.front().method.signature[0] ^= 2;
    one_stale(altered);
    altered = package();
    ++altered.group.helpers.front().method.high_words;
    one_stale(altered);
}

void fault_site(const Row& row, const interp::Result& fault, size_t index, const Image& app, const Images& deps) {
    const auto x = row.args[0], y = row.args[1];
    CHECK(fault.status == 6 && !fault.value && fault.image && fault.method);
    CHECK(fault.reason && "System." + row.expected[index] == fault.reason);
    // Match the first failing operation independently of NovaCLR's dispatcher.
    if (index == 0) {
        CHECK(fault.method->name == "Step");
        CHECK(fault.image == deps[(y == 0 || (x == INT32_MIN && y == -1)) ? 0 : 1]);
    } else if (index == 1) {
        const bool first = y == 0 || (x == INT32_MIN && y == -1);
        CHECK(fault.method->name == (first ? "Step" : "Twist"));
        CHECK(fault.image == deps[first ? 0 : 1]);
    } else if (index == 4 && x == INT32_MAX) {
        CHECK(fault.image == &app && fault.method->name == "Last");
    } else if ((index == 2 || index == 3) && x == INT32_MAX) {
        CHECK(fault.image == deps[2] && fault.method->name == "Pivot");
    } else if (y == 1 || (y == 0 && index == 4 && x == INT32_MIN)) {
        CHECK(fault.image == deps[3] && fault.method->name == "Roll");
    } else if (y == 0 || (x == INT32_MIN && y == -1)) {
        CHECK(fault.image == deps[3] && fault.method->name == "Ratio");
    } else if (y == 2 || (index == 3 && y == 3)) {
        CHECK(fault.image == deps[index == 2 || y == 3 ? 0 : 1] && fault.method->name == "Step");
    } else {
        CHECK(false);
    }
}

void shared_frames(const std::vector<vm::WideBridge>& graphs, const Image& common) {
    const Method* pivot = nullptr;
    std::array<size_t, 3> slots{};
    for (size_t i = 0; i < graphs.size(); ++i) {
        const auto& graph = graphs[i].program();
        unsigned matches = 0, incoming = 0;
        for (const auto& fn : graph.functions) {
            if (fn.image == &common && fn.method->name == "Pivot") {
                if (!pivot) pivot = fn.method;
                CHECK(pivot == fn.method);
                ++matches;
            }
            for (const auto& call : fn.code) {
                if (call.op != ir::Op::Call) continue;
                const auto& callee = graph.functions.at(call.target);
                if (callee.image == &common && callee.method->name == "Pivot") ++incoming;
            }
        }
        CHECK(matches == 1 && incoming == 2);
        slots[i] = index_of(graph, *pivot);
    }
    CHECK(slots.front() != slots.back());
}

void predicates(const std::vector<vm::WideBridge>& graphs, const Images& deps) {
    using metadata::ElementType;
    CHECK(graphs.size() == 5);
    unsigned checks = 0, shared = 0, narrow_locals = 0, unsigned_comparisons = 0;
    for (const auto& fn : graphs[0].program().functions) {
        if (fn.method->name == "Check") {
            CHECK(fn.image == deps[0] || fn.image == deps[1]);
            CHECK(fn.method->narrow_scalar && !fn.wide_signature());
            const auto sig = fn.integer_signature();
            CHECK(sig && sig.parameter_count == 2 && sig.slots[0] == static_cast<uint8_t>(ElementType::Boolean));
            ++checks;
        }
        if (fn.image == deps[2] && fn.method->name == "Test") ++shared;
    }
    CHECK(checks == 2 && shared == 1);
    for (const auto& fn : graphs[1].program().functions) {
        if (fn.method->name != "Before") continue;
        CHECK(fn.image == deps[3] && fn.wide_signature().wide(1) && fn.wide_signature().wide(2));
        for (const auto& ins : fn.code)
            if (ins.op == ir::Op::CltUn && ir::has_wide_operands(ins)) ++unsigned_comparisons;
    }
    CHECK(unsigned_comparisons == 1);
    for (const auto& fn : graphs[2].program().functions) {
        if (fn.image != deps[2] || fn.method->name != "Branch") continue;
        CHECK(fn.method->supported && !fn.method->locals_i32);
        for (const auto& ins : fn.code)
            if (ins.op == ir::Op::Convert && ins.immediate == 0xd2 &&
                ins.dst >= fn.frame.argument_count && ins.dst < fn.frame.stack_begin()) ++narrow_locals;
    }
    CHECK(narrow_locals && !graphs[4].program().functions.front().switches.empty());
}

void switch_routes(const std::vector<vm::WideBridge>& graphs, const Images& deps, bool native) {
    using metadata::ElementType;
    CHECK(graphs.size() == 5);
    const auto table = [](const ir::Function& fn) {
        CHECK(fn.switches.size() == 1 && fn.switches[0].size() == 5);
        const auto& targets = fn.switches[0];
        CHECK(targets[0] == targets[3] && targets[0] != targets[1]);
        unsigned calls = 0;
        for (const auto& ins : fn.code)
            if (ins.op == ir::Op::Call) ++calls;
        CHECK(calls == 5);
    };
    const auto& narrow = graphs[0].program();
    const auto& wide = graphs[1].program();
    table(wide.functions.front());
    unsigned stores = 0, picks = 0, mixes = 0;
    for (const auto& ins : wide.functions.front().code)
        if (ins.op == ir::Op::StoreWideLocal) ++stores;
    CHECK(stores >= 5);
    for (const auto& fn : narrow.functions) {
        if (fn.image != deps[2]) continue;
        CHECK(fn.method->name == "Pick" && fn.method->narrow_scalar == !native);
        const auto sig = fn.integer_signature();
        const auto type = native ? ElementType::NativeUInt : ElementType::U4;
        CHECK(sig && sig.parameter_count == 3 && sig.slots[0] == static_cast<uint8_t>(type));
        CHECK(sig.slots[1] == sig.slots[0] && sig.slots[3] == static_cast<uint8_t>(ElementType::Boolean));
        table(fn);
        ++picks;
    }
    for (const auto& fn : wide.functions) {
        if (fn.image != deps[2]) continue;
        CHECK(fn.method->name == "Mix");
        const auto sig = fn.wide_signature();
        CHECK(sig && sig.parameter_count == 3 && sig.wide(0) && sig.wide(2));
        const auto type = native ? ElementType::NativeInt : ElementType::U4;
        CHECK(sig.slots[1] == static_cast<uint8_t>(type));
        if (native) {
            CHECK(sig.pair(0) == ir::Extension::PairNative && sig.pair(1) == ir::Extension::PairNative);
            CHECK(sig.pair(2) == ir::Extension::Pair64 && sig.pair(3) == ir::Extension::None);
            CHECK(fn.frame.result.kind == ir::stack::Kind::NativeInt && ir::is_valid_frame(fn));
            auto changed = fn;
            changed.frame.result.kind = ir::stack::Kind::I64;
            CHECK(!ir::is_valid_frame(changed));
        }
        CHECK(sig.slots[3] == static_cast<uint8_t>(ElementType::Boolean));
        table(fn);
        ++mixes;
    }
    CHECK(picks == 1 && mixes == 1);
}

// Change one verified conversion to its I8 counterpart, then parse a
// fresh image and graph. Equal physical widths must not permit a different
// stack type at a call, return, native local or branch join.
void invalid_native_widths(const std::vector<vm::WideBridge>& graphs, const Images& deps) {
    using ir::Op;
    const auto reject = [&](size_t root, const ir::Function& fn, const ir::Instruction& use,
                            const char* reason) {
        auto bytes = fn.image->bytes;
        const auto* producer = &use;
        while (producer != fn.code.data()) {
            --producer;
            if (producer->op != Op::Convert) continue;
            auto& opcode = bytes.at(fn.method->il_offset + producer->il_offset);
            CHECK(opcode == 0xd3 || opcode == 0xe0);
            opcode = opcode == 0xd3 ? 0x6a : 0x6e;
            break;
        }
        CHECK(producer->op == Op::Convert);
        const auto changed = metadata::parse_image(bytes.data(), bytes.size());
        const auto& caller = graphs[root].program().functions.front();
        const auto& app = caller.image == fn.image ? changed : *caller.image;
        auto inputs = deps;
        for (auto& input : inputs)
            if (input == fn.image) input = &changed;
        auto loads = inputs;
        loads.push_back(&app);
        vm::ManagedCalls calls(loads);
        try {
            (void)calls.compile_integer_graph(app, entry(app, caller.method->name.c_str()), inputs);
            CHECK(false);
        } catch (const ir::Error& error) {
            CHECK(error.status == 5 && error.image == &changed && error.token == fn.method->token);
            CHECK(error.il_offset == use.il_offset && error.reason && std::string(error.reason) == reason);
        }
    };
    const auto& wide = graphs[1].program().functions.front();
    const auto call = std::find_if(wide.code.begin(), wide.code.end(),
        [](const auto& ins) { return ins.op == Op::Call; });
    CHECK(call != wide.code.end());
    reject(1, wide, *call, "incompatible wide call argument");

    const auto& local = graphs[2].program().functions.front();
    const auto neg = std::find_if(local.code.begin(), local.code.end(),
        [](const auto& ins) { return ins.op == Op::Neg; });
    CHECK(neg != local.code.end() && ir::has_wide_operands(*neg));
    reject(2, local, *neg, "incompatible wide stack at join");

    unsigned checks = 0;
    for (const auto& fn : graphs[1].program().functions) {
        if (fn.image != deps[2]) continue;
        for (const auto& ins : fn.code) {
            if (ins.op != Op::StoreWideLocal || ins.dst != 0) continue;
            reject(1, fn, ins, "expected native integer for native local");
            ++checks;
        }
    }
    for (const auto& fn : graphs[3].program().functions) {
        if (fn.image != deps[3]) continue;
        CHECK(fn.method->name == "Divide" && fn.code.back().op == Op::Ret);
        reject(3, fn, fn.code.back(), "expected native integer return value");
        ++checks;
    }
    CHECK(checks == 2);
}

// Each normal invocation reaches this helper exactly once. Corrupting a
// signature and explicitly selecting interpretation must move the same call,
// including when the helper faults after a nested call or returns a high bit.
void narrow_fallback(const vm::WideBridge& body, const Images& deps, const std::vector<Row>& rows,
                     const aot::MixedWidePlan& incompatible, size_t target) {
    const auto& graph = body.program();
    const auto& app = *graph.functions.front().image;
    const auto& root = *graph.functions.front().method;
    const auto* method = graph.functions.at(target).method;
    aot::MixedWidePlan normal(body, package()), forced(body, package(), false, {method});
    CHECK(normal.helper_reason(target) == aot::Reason::Compiled);
    CHECK(forced.helper_reason(target) == aot::Reason::InterpreterRequested);
    aot::MixedWideTable compiled({normal}), stale({incompatible}), masked({forced});
    unsigned faults = 0;
    for (const auto& row : rows) {
        const auto expected = interp::execute(graph, row.args, 2);
        const auto invoke = [&](auto& table) {
            const auto call = table.execute(app, root, deps, row.args, 2);
            compare(call.result, expected);
            CHECK(call.counts.generated_roots == 1 && !call.counts.interpreted_roots);
            return call.counts;
        };
        const auto initial = invoke(compiled);
        for (const auto& changed : {invoke(stale), invoke(masked)}) {
            CHECK(initial.generated_helpers == changed.generated_helpers + 1);
            CHECK(initial.interpreted_helpers + 1 == changed.interpreted_helpers);
        }
        if (expected.status) ++faults;
    }
    CHECK(faults && faults < rows.size());
}

void check_manifest(const std::vector<vm::WideBridge>& graphs, const Images& deps, const std::vector<Row>& rows,
                    const std::string& mode, bool switches, bool native, bool unsigned_graph, bool short_char) {
    const auto& warm = rows.at(5);
    using metadata::ElementType;
    if (mode == "bool-none" || mode == "switch-none" || mode == "checked-none") return;
    // A stale signature or jump table invalidates exactly the selected helper.
    const auto corrupt = [&](size_t root, const char* name, const auto& edit) {
        const auto& body = graphs[root];
        auto altered = package();
        const auto found = std::find_if(altered.group.helpers.begin(), altered.group.helpers.end(),
            [&](const auto& helper) { return helper.method.body.name == name; });
        CHECK(found != altered.group.helpers.end());
        edit(found->method);
        aot::MixedWidePlan plan(body, altered);
        CHECK(plan.root().entry);
        const auto& graph = body.program();
        unsigned stale = 0;
        size_t target = 0;
        for (size_t i = 1; i < graph.functions.size(); ++i) {
            const auto& fn = graph.functions[i];
            if (plan.helper_reason(i) == aot::Reason::Incompatible) {
                CHECK(fn.method->name == name);
                target = i;
                ++stale;
            } else {
                CHECK(plan.helper_reason(i) == (selected(fn, mode) ? aot::Reason::Compiled : aot::Reason::Missing));
            }
        }
        CHECK(stale == 1);
        compare(plan.execute(warm.args, 2), interp::execute(graph, warm.args, 2));
        if (unsigned_graph || short_char) narrow_fallback(body, deps, rows, plan, target);
    };
    const auto change = [](size_t slot, ElementType from, ElementType to) {
        return [=](aot::WideMethod& helper) {
            auto& tag = helper.signature.at(slot);
            CHECK(tag == static_cast<uint8_t>(from));
            tag = static_cast<uint8_t>(to);
        };
    };
    if (short_char) {
        // Int16 sign-extends (0x68) while Char and UInt16 share 0xd1.
        // Exact signature tags must still distinguish all narrow types.
        corrupt(0, "Pick", change(0, ElementType::I2, ElementType::U2));
        corrupt(0, "Pick", change(1, ElementType::I2, ElementType::Char));
        corrupt(1, "Shift", change(0, ElementType::I2, ElementType::I1));
        corrupt(1, "Shift", change(2, ElementType::Char, ElementType::U2));
        corrupt(4, "Width", change(0, ElementType::Char, ElementType::U1));
        corrupt(4, "Width", change(2, ElementType::I2, ElementType::Boolean));
    } else if (unsigned_graph) {
        // A Boolean or Char may have the same register conversion, but
        // must never satisfy a byte or ushort signature during binding.
        corrupt(0, "Pick", change(0, ElementType::U1, ElementType::Boolean));
        corrupt(0, "Pick", change(1, ElementType::U1, ElementType::I1));
        corrupt(1, "Shift", change(0, ElementType::U2, ElementType::Char));
        corrupt(1, "Shift", change(2, ElementType::U1, ElementType::U2));
    } else if (mode == "checked-all" || mode == "checked-mixed") {
        corrupt(0, "Pick", change(0, ElementType::I1, ElementType::Boolean));
        corrupt(0, "Pick", change(1, ElementType::I1, ElementType::U1));
        corrupt(1, "Shift", change(0, ElementType::I1, ElementType::U1));
        corrupt(1, "Shift", change(2, ElementType::I1, ElementType::Boolean));
    } else if (switches) {
        if (native) {
            corrupt(0, "Pick", change(0, ElementType::NativeUInt, ElementType::U8));
            corrupt(0, "Pick", change(1, ElementType::NativeUInt, ElementType::NativeInt));
            corrupt(1, "Shift", change(0, ElementType::I8, ElementType::NativeInt));
            corrupt(1, "Shift", change(1, ElementType::NativeInt, ElementType::I8));
            corrupt(1, "Shift", change(2, ElementType::I8, ElementType::NativeInt));
        } else {
            corrupt(0, "Pick", change(0, ElementType::U4, ElementType::I4));
            corrupt(1, "Shift", change(1, ElementType::U4, ElementType::Boolean));
        }
        corrupt(0, "Pick", change(3, ElementType::Boolean, ElementType::U4));
        corrupt(0, "Pick", [](aot::WideMethod& helper) {
            auto& targets = helper.body.switches.at(0);
            targets.at(3) = targets.at(1);
        });
    } else {
        corrupt(0, "Check", change(0, ElementType::Boolean, ElementType::U1));
        corrupt(1, "Move", change(2, ElementType::Boolean, ElementType::I4));
    }
}

void check_i8_selection(const vm::WideBridge& body, const Images& deps, const Row& warm) {
    const auto& graph = body.program();
    const auto& app = *graph.functions.front().image;
    const auto& root = *graph.functions.front().method;
    const auto found = std::find_if(graph.functions.begin(), graph.functions.end(),
        [&](const auto& fn) { return fn.image == deps[3] && fn.method->name == "Shift"; });
    CHECK(found != graph.functions.end() && found->frame.result.kind == ir::stack::Kind::I64);
    const auto index = index_of(graph, *found->method);
    aot::MixedWidePlan normal(body, package()), masked(body, package(), false, {found->method});
    CHECK(normal.helper_reason(index) == aot::Reason::Compiled);
    CHECK(masked.helper_reason(index) == aot::Reason::InterpreterRequested);
    const auto expected = interp::execute(graph, warm.args, 2);
    const auto invoke = [&](const auto& plan) {
        aot::MixedWideTable table({plan});
        const auto run = table.execute(app, root, deps, warm.args, 2);
        compare(run.result, expected);
        CHECK(run.counts.generated_roots == 1 && !run.counts.interpreted_roots);
        return run.counts;
    };
    const auto both = invoke(normal);
    const auto without_shift = invoke(masked);
    CHECK(both.generated_helpers == without_shift.generated_helpers + 2);
    CHECK(both.interpreted_helpers + 2 == without_shift.interpreted_helpers);
}

void checked_storage(const std::vector<vm::WideBridge>& graphs, const Images& deps,
                     bool unsigned_graph, bool short_char) {
    using ir::Op;
    using metadata::ElementType;
    const auto pair = [&](size_t root, size_t owner, ElementType result, ElementType tag,
                          uint32_t ret_op, uint32_t load_op) {
        unsigned checked_returns = 0;
        for (const auto& fn : graphs[root].program().functions) {
            if (fn.image != deps[owner]) continue;
            const auto sig = fn.wide_signature();
            CHECK(sig && sig.parameter_count == 2 && sig.wide(1));
            CHECK(sig.slots[0] == static_cast<uint8_t>(result) && sig.slots[2] == static_cast<uint8_t>(tag));
            CHECK(fn.frame.result.kind == ir::stack::Kind::I32);
            CHECK(fn.code.back().op == Op::Ret && fn.code.back().immediate == ret_op);
            CHECK(std::any_of(fn.code.begin(), fn.code.end(), [&](const auto& ins) {
                return ins.op == Op::Convert && ins.a == 1 && ins.immediate == load_op;
            }));
            ++checked_returns;
        }
        CHECK(checked_returns == 1);
    };
    const auto& local = graphs[2].program().functions.front();
    const auto stored = [&](uint32_t op) {
        return std::any_of(local.code.begin(), local.code.end(), [&](const auto& ins) {
            return ins.op == Op::Convert && ins.immediate == op &&
                   ins.dst >= local.frame.argument_count && ins.dst < local.frame.stack_begin();
        });
    };
    if (short_char) {
        pair(1, 3, ElementType::I2, ElementType::Char, 0x68, 0xd1);
        pair(4, 2, ElementType::Char, ElementType::I2, 0xd1, 0x68);
        CHECK(stored(0x68) && stored(0xd1));
    } else if (unsigned_graph) {
        pair(1, 3, ElementType::U2, ElementType::U1, 0xd1, 0xd2);
        pair(4, 2, ElementType::U1, ElementType::U2, 0xd2, 0xd1);
        CHECK(stored(0xd1) && stored(0xd2));
    } else {
        pair(1, 3, ElementType::I1, ElementType::I1, 0x67, 0x67);
        CHECK(stored(0x67));
    }
}

void checked_fault(const std::string& expected, const interp::Result& actual) {
    CHECK(actual.status == 6 && !actual.value && actual.image && actual.method && actual.reason);
    CHECK(actual.il_offset < actual.method->il_size);
    const auto opcode = actual.image->bytes.at(actual.method->il_offset + actual.il_offset);
    const auto kind = expected.substr(0, expected.find('@'));
    CHECK("System." + kind == actual.reason);
    // The managed oracle identifies the emitting assembly, MethodDef and
    // the unique throwing instruction in that method's original IL bytes.
    CHECK(expected == kind + "@" + actual.image->assembly_name + "@" + std::to_string(actual.method->token) +
                      "@" + std::to_string(actual.il_offset) + "@" + std::to_string(opcode));
}

void run(const Image& app, Images deps, const std::vector<Row>& rows, const std::string& profile) {
    const bool native = profile == "native-all" || profile == "native-mixed" || profile == "native-none";
    const bool unsigned_graph = profile == "unsigned-all" || profile == "unsigned-mixed" || profile == "unsigned-none";
    const bool short_char = profile == "shortchar-all" || profile == "shortchar-mixed" || profile == "shortchar-none";
    // The unsigned and short/char fixtures use the same per-method selections as the signed fixture.
    const auto mode = native ? "switch-" + profile.substr(7) :
                      unsigned_graph ? "checked-" + profile.substr(9) :
                      short_char ? "checked-" + profile.substr(10) : profile;
    const bool checked = mode == "checked-all" || mode == "checked-mixed" || mode == "checked-none";
    const bool direct = mode == "direct";
    const bool boolean = mode == "bool-all" || mode == "bool-mixed" || mode == "bool-none";
    const bool switches = mode == "switch-all" || mode == "switch-mixed" || mode == "switch-none";
    CHECK(checked || switches || boolean || direct || mode == "shared" || mode == "partial" || mode == "none");
    CHECK(deps[0]->mvid != deps[1]->mvid);
    auto loads = deps;
    loads.push_back(&app);
    vm::ManagedCalls calls(loads);
    if (direct) deps.resize(2);
    auto reverse = deps;
    std::reverse(reverse.begin(), reverse.end());
    using Names = std::array<const char*, 5>;
    const bool five = boolean || switches || checked;
    const auto names = five ? Names{"Route", "Wide", "Local", "Guard", "Choose"}
                            : Names{"Plain", "Mixed", "First", "Second", "Last"};
    std::vector<vm::WideBridge> graphs;
    std::vector<aot::MixedWidePlan> plans;
    graphs.reserve(names.size());
    const size_t first = direct || five ? 0 : 2;
    const size_t end = direct ? 2 : names.size();
    for (size_t n = first; n < end; ++n) {
        graphs.push_back(calls.compile_integer_graph(app, entry(app, names[n]), reverse));
        const auto& graph = graphs.back().program();
        plans.emplace_back(graphs.back(), package());
        CHECK(plans.back().root().entry);
        for (size_t i = 1; i < graph.functions.size(); ++i) {
            const auto& fn = graph.functions[i];
            const auto reason = selected(fn, mode) ? aot::Reason::Compiled : aot::Reason::Missing;
            CHECK(plans.back().helper_reason(i) == reason);
        }
    }
    const auto& warm = rows.at(5);
    if (boolean) predicates(graphs, deps);
    else if (switches) switch_routes(graphs, deps, native);
    else if (checked) checked_storage(graphs, deps, unsigned_graph, short_char);
    else if (!direct) shared_frames(graphs, *deps[2]);
    if (five) check_manifest(graphs, deps, rows, mode, switches, native, unsigned_graph, short_char);
    if (profile == "native-mixed") invalid_native_widths(graphs, deps);
    if (native && profile != "native-none") check_i8_selection(graphs[1], deps, warm);
    CHECK(warm.args[0] == 17 && warm.args[1] == 4);
    check_graph(graphs.front(), deps, warm);
    aot::MixedWideTable table(std::move(plans));
    unsigned roots = 0, fast = 0, slow = 0, budgets = 0, depths = 0, overflow = 0, divide = 0;
    std::array<unsigned, 5> faults{};
    unsigned generated_faults = 0;
    unsigned i8_total = 0, i8_generated = 0;
    for (size_t i = 0; i < graphs.size(); ++i) {
        const auto& graph = graphs[i].program();
        const auto& method = *graph.functions.front().method;
        Reference ref{graph, mode};
        Observed observed(graphs[i], mode);
        for (const auto& row : rows) {
            const auto replay = [&](const Row& input, uint64_t budget, uint32_t depth) {
                const auto expected = ref.run(input, budget, depth);
                const auto result = table.execute(app, method, deps, input.args, 2, budget, depth);
                compare(result.result, expected);
                CHECK(result.counts.generated_roots == 1 && !result.counts.interpreted_roots);
                CHECK(result.counts.generated_helpers == ref.generated &&
                      result.counts.interpreted_helpers == ref.interpreted);
                return expected;
            };
            const auto actual = replay(row, 1000, interp::depth_limit);
            observed.verify(row, actual, ref);
            // Guard skips both the comparison and the failing division.
            if (five && i == 3 && row.args[1] == 0 && row.args[0] >= 0)
                CHECK(!actual.status && actual.value == -1 && !ref.generated && !ref.interpreted);
            ++roots;
            fast += ref.generated;
            slow += ref.interpreted;
            const auto& value = row.expected[first + i];
            const auto kind = checked ? value.substr(0, value.find('@')) : value;
            if (kind == "OverflowException" || kind == "DivideByZeroException") {
                if (checked) {
                    checked_fault(value, actual);
                    if (actual.image == &app || selected(graph.functions[index_of(graph, *actual.method)], mode))
                        ++generated_faults;
                } else if (switches) {
                    CHECK(i == 3 && actual.status == 6 && actual.image == deps[3] && actual.reason);
                    CHECK(actual.method && actual.method->name == "Divide" && "System." + value == actual.reason);
                } else if (boolean) {
                    CHECK(actual.status == 6 && actual.image == deps[3] && actual.method && actual.reason);
                    CHECK("System." + value == actual.reason);
                    if (value == "OverflowException") CHECK(i == 1 && actual.method->name == "Move");
                    else CHECK((i == 3 || i == 4) && actual.method->name == "DividesAbove");
                } else {
                    fault_site(row, actual, first + i, app, deps);
                }
                const auto owner = std::find(loads.begin(), loads.end(), actual.image);
                CHECK(owner != loads.end());
                ++faults[static_cast<size_t>(owner - loads.begin())];
                if (kind == "OverflowException") ++overflow;
                else ++divide;
                const auto retry = replay(warm, 1000, interp::depth_limit);
                CHECK(!retry.status && retry.value == std::stoi(warm.expected[first + i]));
            } else {
                CHECK(!actual.status && actual.value == std::stoi(value));
            }
            CHECK(actual.steps && actual.steps < 1000);
            for (uint64_t limit = 0; limit <= actual.steps; ++limit) {
                const auto stopped = replay(row, limit, interp::depth_limit);
                if (limit < actual.steps) CHECK(stopped.status == 7);
                ++budgets;
            }
            for (uint32_t depth = 1; depth <= 6; ++depth) {
                (void)replay(row, 1000, depth);
                ++depths;
            }
        }
        i8_total += observed.i8_total;
        i8_generated += observed.i8_generated;
    }
    if (native) {
        // Both Wide and Local call the I8-returning Shift twice per input.
        // Count generated prologues separately from ordinary frame entries.
        CHECK(i8_total == 252 && i8_generated == (profile == "native-none" ? 0u : 252u));
        std::printf("Native switch %s, %u-bit, I8 helpers %u generated and %u interpreted\n",
                    profile.c_str(), static_cast<unsigned>(sizeof(void*) * 8), i8_generated, i8_total - i8_generated);
    }
    if (short_char) {
        // On a 32-bit machine, 27 conversions in Tail.Pack fail before
        // Common.Width executes its own checked Char conversion. Nineteen of
        // those would have failed later on x64, changing only the fault site.
        const bool wasm32 = sizeof(void*) == 4;
        const std::array<unsigned, 5> expected{8, 14, wasm32 ? 25u : 44u, wasm32 ? 109u : 82u, 20};
        CHECK(roots == 315 && overflow == (wasm32 ? 173u : 165u) && divide == 3 && faults == expected);
        const unsigned baseline = mode == "checked-all" ? overflow + divide :
                                  mode == "checked-none" ? 20 : wasm32 ? 100 : 119;
        CHECK(generated_faults == baseline);
        std::printf("Short/Char conversions %s, %u generated faults, %u interpreted faults\n",
                    profile.c_str(), generated_faults, overflow + divide - generated_faults);
    } else if (unsigned_graph) {
        // On a 32-bit machine, 18 conversions in Tail.Pack fail before
        // Common.Width executes its own checked byte conversion. Ten of
        // those would have failed later on x64, changing only the fault site.
        const bool wasm32 = sizeof(void*) == 4;
        const std::array<unsigned, 5> expected{22, 34, wasm32 ? 32u : 42u, wasm32 ? 95u : 77u, 9};
        CHECK(roots == 315 && overflow == (wasm32 ? 190u : 182u) && divide == 2 && faults == expected);
        const unsigned baseline = mode == "checked-all" ? overflow + divide :
                                  mode == "checked-none" ? 9 : wasm32 ? 113 : 123;
        CHECK(generated_faults == baseline);
        std::printf("Unsigned conversions %s, %u generated faults, %u interpreted faults\n",
                    profile.c_str(), generated_faults, overflow + divide - generated_faults);
    } else if (checked) {
        const unsigned extra = sizeof(void*) == 4 ? 36 : 0;
        const std::array<unsigned, 5> expected{6, 12, 18 + extra, 87, 19};
        CHECK(roots == 315 && overflow == 140 + extra && divide == 2 && faults == expected);
        // Local faults in the generated root also count with no generated helpers.
        const unsigned baseline = mode == "checked-all" ? 142 + extra : mode == "checked-none" ? 19 : 90 + extra;
        CHECK(generated_faults == baseline);
        std::printf("Checked conversions %s, %u generated faults, %u interpreted faults\n",
                    mode.c_str(), generated_faults, overflow + divide - generated_faults);
    } else if (switches) {
        // The same checked UInt64 to native conversion overflows on nine
        // additional inputs when executed on the 32-bit target.
        const unsigned expected_overflow = native && sizeof(void*) == 4 ? 10 : 1;
        CHECK(roots == 315 && overflow == expected_overflow && divide == 2 && faults[3] == overflow + divide);
    } else if (boolean) {
        CHECK(roots == 315 && overflow == 10 && divide == 3 && faults[3] == 13);
    } else {
        CHECK(overflow && divide && faults[0] && faults[1]);
        if (!direct) CHECK(faults[2] && faults[3] && faults[4]);
    }
    std::printf("Integer graph %s: %u roots, %u/%u generated/interpreted helpers, %u overflow, %u divide, "
                "Left/Right/Common/Tail/Root faults %u/%u/%u/%u/%u, %u recovered, %u budgets, %u depths\n",
                profile.c_str(), roots, fast, slow, overflow, divide, faults[0], faults[1], faults[2], faults[3],
                faults[4], overflow + divide, budgets, depths);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 8);
    std::ifstream input(argv[6]);
    std::vector<Row> rows;
    Row row{};
    while (input >> row.args[0] >> row.args[1]) {
        for (auto& value : row.expected) CHECK(bool(input >> value));
        rows.push_back(row);
    }
    CHECK(input.eof() && rows.size() == 63);
    const auto left = load(argv[2]), right = load(argv[3]), common = load(argv[4]), tail = load(argv[5]);
    run(load(argv[1]), {&left, &right, &common, &tail}, rows, argv[7]);
    return 0;
}
