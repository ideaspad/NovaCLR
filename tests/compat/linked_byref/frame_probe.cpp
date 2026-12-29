#include "metadata/image.h"
#include "vm/managed_calls.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/module_index.h"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

namespace typed = novaclr::vm::typed;
namespace frame = novaclr::ir::stack;
namespace metadata = novaclr::metadata;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

metadata::Image load_image(const char* path, std::string_view name) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    check(!file.bad() && !bytes.empty(), "cannot read fixture");
    auto image = metadata::parse_image(bytes.data(), bytes.size());
    check(image.assembly_name == name, "unexpected fixture assembly");
    return image;
}

struct Counts {
    size_t entries = 0;
    size_t linked = 0;
    size_t refs = 0;
    size_t inputs = 0;
    size_t outputs = 0;
    size_t instructions = 0;
    size_t transfers = 0;
    size_t frame_roots = 0;
    size_t external_roots = 0;
};

// Check the C# parameter declarations independently of the decoded slot tags.
void check_parameters(const typed::LinkedFunction& body, Counts& counts) {
    const auto& fn = body.function;
    const auto& args = fn.signature.parameters;
    const auto name = fn.method->name;
    const bool mixed = name == "Mixed";
    const bool edit = mixed || name == "Edit" || name == "Unsigned" || name == "Wide";
    const uint32_t readonly = edit ? 4u : (name == "Observe" || name == "Location") ? 2u : 0u;
    const uint32_t out = edit ? 2u : 0u;
    check(body.slots.readonly_parameters == readonly && body.slots.out_parameters == out, "wrong in/out masks");
    const size_t expected = name == "Owned" ? 1u : mixed ? 4u : edit ? 3u : 2u;
    check(args.size() == expected, "wrong linked arity");
    for (size_t i = 0; i < args.size(); ++i) {
        const bool scalar = name == "Owned" || (i == 1 && (name == "Step" || name == "Fault" || name == "Raise"));
        if (scalar) {
            check(args[i] == typed::Type{typed::Kind::I32}, "expected scalar argument");
            continue;
        }
        if (mixed) {
            check(body.slots.result == 11 &&
                  args[i] == typed::Type{typed::Kind::NativeAddress, i % 2 ? 11u : 10u},
                  "wrong mixed borrowed element");
        } else if (name == "Wide") {
            check((body.slots.result == 10 || body.slots.result == 11) &&
                  args[i] == typed::Type{typed::Kind::NativeAddress, body.slots.result},
                  "wrong wide borrowed element");
        } else {
            check(args[i] == typed::Type{typed::Kind::ByRef, name == "Unsigned" ? 9u : 0u},
                  "wrong borrowed element");
        }
        const uint32_t mask = uint32_t{1} << i;
        if (readonly & mask) ++counts.inputs;
        else if (out & mask) ++counts.outputs;
        else ++counts.refs;
    }
}

void check_map(const typed::Function& fn, const metadata::Image& image, const typed::LinkedFunction* body,
               Counts& counts) {
    check(fn.frame_map && fn.frame_map->belongs_to(image, fn, body), "missing or foreign frame map");
    const auto& map = *fn.frame_map;
    const auto& layout = map.layout;
    check(layout.valid() && layout.argument_count == fn.signature.parameters.size(), "bad frame layout");
    check(fn.signature.result.kind != typed::Kind::ByRef, "borrow escaped by return");
    if (body) {
        check_parameters(*body, counts);
        ++counts.linked;
    } else {
        ++counts.entries;
    }
    // A caller's array element may outlive the call. Its callee receives only
    // a frame-scoped borrow, even when the underlying array stays on the heap.
    const auto name = fn.method->name;
    const bool external = name == "Element" || name == "OutElement" || (!body && name == "Observe");
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto* point = map.point(pc);
        check(point && point->slots.size() >= layout.stack_begin() &&
              point->slots.size() <= layout.register_count(), "missing or invalid instruction map");
        ++counts.instructions;
        for (size_t i = 0; i < point->slots.size(); ++i) {
            const auto& value = point->slots[i];
            const auto& slot = value.slot;
            const bool parameter = i < layout.argument_count;
            if (parameter) check(value.type == fn.signature.parameters[i], "changed parameter type");
            check(slot.valid(), "invalid frame slot");
            const bool wide = value.type.kind == typed::Kind::NativeAddress;
            if (!wide && value.type.kind != typed::Kind::ByRef) continue;
            const bool u4 = name == "Unsigned" || name == "UnsignedAlias";
            if (wide) {
                check(name == "Mixed" || name == "MixedAlias" ||
                      name == "Wide" || name == "WideSigned" || name == "WideUnsigned",
                      "unexpected wide address");
            } else {
                check(value.type == typed::Type{typed::Kind::ByRef, u4 ? 9u : 0u}, "wrong address tag");
            }
            check(slot.initialized &&
                  slot.kind == frame::Kind::ByRef && slot.root == frame::Root::Interior,
                  "borrow missing its interior root");
            // Search passes a heap element inside the try and the address of
            // its own Int32 local to the observer inside the filter.
            const bool element = name == "Search" && pc >= fn.handlers.at(0).begin && pc < fn.handlers.at(0).end;
            const auto lifetime = external || element ? frame::Lifetime::External : frame::Lifetime::Frame;
            check(slot.lifetime == lifetime, "wrong borrow lifetime");
            if (lifetime == frame::Lifetime::External) ++counts.external_roots;
            else ++counts.frame_roots;
            if (parameter) {
                check((body && i < 32) || (name == "Observe" && i == 2), "unexpected reference argument");
                const bool readonly = body && (body->slots.readonly_parameters & (uint32_t{1} << i));
                check(slot.access == (readonly ? frame::Access::ReadOnly : frame::Access::Writable),
                      "changed reference access");
            }
        }
    }
}

uint32_t check_transfer(const typed::Function& caller, const typed::LinkedFunction& target, Counts& counts,
                        uint32_t member = 0) {
    const auto& args = target.function.signature.parameters;
    const auto& map = *caller.frame_map;
    const auto base = map.layout.stack_begin();
    uint32_t found = UINT32_MAX;
    for (uint32_t pc = 0; pc < caller.code.size(); ++pc) {
        const auto& ins = caller.code[pc];
        if (ins.op != 0x28 || (member && member != ins.operand)) continue;
        const auto& slots = map.point(pc)->slots;
        check(found == UINT32_MAX && slots.size() == base + args.size(), "unexpected call operands");
        found = pc;
        for (size_t i = 0; i < args.size(); ++i) {
            const auto& operand = slots[base + i];
            // The wide stack address has no token. The verifier retains the
            // element separately, and each parameter declaration has its tag.
            const bool wide = args[i].kind == typed::Kind::NativeAddress;
            const auto expected = wide ? typed::Type{typed::Kind::NativeAddress} : args[i];
            check(operand.type == expected, "caller and callee disagree on operand type");
            if (!wide && args[i].kind != typed::Kind::ByRef) continue;
            // Forwarding an in parameter keeps the read-only restriction.
            // A fresh local address may instead be narrowed on callee entry.
            if (i < map.layout.argument_count && caller.signature.parameters[i] == args[i]) {
                check(operand.slot.access == slots[i].slot.access, "changed access when forwarding");
            }
            ++counts.transfers;
        }
    }
    check(found != UINT32_MAX, "missing linked call instruction");
    return found;
}

const typed::Function& check_linked(const typed::LinkedFunction& root, const metadata::Image& middle,
                                    const metadata::Image& leaf, bool direct, Counts& counts) {
    const auto* target = &root;
    if (!direct) {
        check(root.function.origin == &middle && root.edges.size() == 1, "missing middle frame");
        check_map(root.function, middle, &root, counts);
        const auto& edge = root.edges.begin()->second;
        check(edge.kind == typed::LinkedKind::Call && edge.target, "missing forwarded call");
        target = edge.target;
        check_transfer(root.function, *target, counts);
    }
    check(target->function.origin == &leaf && target->edges.empty(), "wrong leaf frame");
    check_map(target->function, leaf, target, counts);
    return target->function;
}

void check_finally(const typed::Function& fn) {
    check(fn.method->name == "Raise" && fn.handlers.size() == 1, "missing borrowed-address cleanup");
    const auto& region = fn.handlers.front();
    check(!region.catch_type && !region.fault && region.filter == UINT32_MAX &&
          region.begin < region.end && region.handler < region.handler_end &&
          fn.code.at(region.handler_end - 1).op == 0xdc, "expected finally with endfinally");
    // The zero input takes leave. All other inputs reach the same finally
    // during exception unwind, after the caller's filter has run.
    const auto& leave = fn.code.at(region.end - 1);
    check((leave.op == 0xdd || leave.op == 0xde) && leave.target == region.handler_end &&
          leave.target < fn.code.size(), "missing normal continuation after finally");
    bool divides = false;
    for (uint32_t pc = region.begin; pc < region.end; ++pc) {
        if (fn.code[pc].op == 0x5b) divides = true;
    }
    check(divides, "missing exceptional path into finally");
    size_t loads = 0;
    size_t stores = 0;
    for (uint32_t pc = region.handler; pc < region.handler_end; ++pc) {
        const auto& slots = fn.frame_map->point(pc)->slots;
        const auto base = fn.frame_map->layout.stack_begin();
        if (pc == region.handler || pc + 1 == region.handler_end)
            check(slots.size() == base, "nonempty stack at finally boundary");
        const auto op = fn.code[pc].op;
        if (op != 0x4a && op != 0x54) continue;
        check(slots.size() == base + 2, "unexpected finally operands");
        const auto& pointer = slots[base + (op == 0x4a ? 1u : 0u)].slot;
        check(pointer.root == frame::Root::Interior && pointer.lifetime == frame::Lifetime::Frame &&
              pointer.access == frame::Access::Writable, "lost borrowed address in finally");
        if (op == 0x4a) ++loads;
        else ++stores;
    }
    check(loads == 1 && stores == 1, "missing read or write in finally");
}

const typed::Function& local_method(const typed::Plan& plan, std::string_view name) {
    for (const auto& pair : plan.methods) {
        if (pair.second.method->name == name) return pair.second;
    }
    throw std::runtime_error("missing local filter method");
}

uint32_t collection(const typed::Plan& plan, const typed::Function& fn) {
    for (uint32_t pc = 0; pc < fn.code.size(); ++pc) {
        const auto& ins = fn.code[pc];
        if (ins.op != 0x28) continue;
        const auto target = plan.calls.find(ins.operand);
        if (target != plan.calls.end() && target->second.builtin == typed::Builtin::GCCollect) return pc;
    }
    throw std::runtime_error("missing collection");
}

void check_filter(const typed::Plan& plan, const metadata::Image& middle, const metadata::Image& leaf) {
    Counts counts;
    for (const auto& item : plan.methods) check_map(item.second, *plan.image, nullptr, counts);
    const auto& search = local_method(plan, "Search");
    const auto& observe = local_method(plan, "Observe");
    const auto& caller = plan.methods.at(plan.entry);
    check(search.handlers.size() == 2 && plan.linked_calls.size() == 1, "wrong filter graph");
    const auto& region = search.handlers.front();
    check(region.filter < region.handler && search.handlers.back().catch_type, "missing filter fallback");
    const auto& graph = *plan.linked_calls.begin();
    const auto& root = graph.second->root();
    const auto transfer = check_transfer(search, root, counts, graph.first);
    check(transfer >= region.begin && transfer < region.end && root.function.method->name == "Raise",
          "linked call outside filter's protected range");
    const auto* resume = search.frame_map->point(transfer + 1);
    check(resume && resume->slots.size() == search.frame_map->layout.stack_begin() + 1 &&
          resume->slots.back().type == typed::Type{typed::Kind::I32} &&
          resume->slots.back().slot.root == frame::Root::None,
          "normal continuation retained the borrowed address");
    const auto& raise = check_linked(root, middle, leaf, false, counts);
    check_finally(raise);

    bool observed = false;
    for (uint32_t pc = region.filter; pc < region.handler; ++pc) {
        const auto& ins = search.code[pc];
        if (ins.op == 0x28 && ins.operand == observe.method->token) {
            const auto& args = search.frame_map->point(pc)->slots;
            check(args.size() == search.frame_map->layout.stack_begin() + 3 &&
                  args.back().slot.root == frame::Root::Interior &&
                  args.back().slot.lifetime == frame::Lifetime::Frame, "missing filter output address");
            observed = true;
        }
    }
    check(observed && collection(plan, observe) == 0, "expected GC first in filter observer");
    const auto& before = observe.frame_map->point(0)->slots;
    check(before.at(0).slot.root == frame::Root::Object && before.at(2).type == typed::Type{typed::Kind::ByRef},
          "missing witness or output address during collection");
    const auto gc = collection(plan, caller);
    bool returned = false;
    for (uint32_t pc = 0; pc < gc; ++pc) {
        const auto& ins = caller.code[pc];
        if (ins.op == 0x28 && ins.operand == search.method->token) returned = true;
    }
    check(returned, "expected second collection after Search returned");
    const auto& after = caller.frame_map->point(gc)->slots;
    check(after.size() == caller.frame_map->layout.stack_begin(), "unexpected operand after unwind");
    for (const auto& item : after) check(item.slot.root != frame::Root::Interior, "borrow survived unwind");
    check(counts.entries == 4 && counts.linked == 2 && counts.transfers == 2 && counts.refs == 2,
          "incomplete filter coverage");
    std::cerr << "FilterRoot local_maps=" << counts.entries << " linked_maps=" << counts.linked
              << " transfers=" << counts.transfers << " instruction_points=" << counts.instructions
              << " frame_interiors=" << counts.frame_roots << " external_interiors=" << counts.external_roots
              << " finally_points=" << raise.handlers.front().handler_end - raise.handlers.front().handler << '\n';
}

void inspect(const metadata::Image& first, const metadata::Image& middle, const metadata::Image& leaf,
             const std::vector<int32_t>& inputs) {
    typed::ModuleIndex index;
    const std::vector<const metadata::Image*> images{&first, &middle, &leaf};
    Counts counts;
    for (const std::string_view name : {"Direct", "Argument", "Local", "Aliased", "ReadOnlyAlias",
                                       "Element", "OutElement", "Nested", "Caught", "Uncaught", "LocationAlias",
                                       "UnsignedAlias", "WideSigned", "WideUnsigned", "MixedAlias"}) {
        const metadata::Method* entry = nullptr;
        check(metadata::resolve_method(first, "Borrow.Entry", name, "i32(i32)", entry) == 0 && entry,
              "missing Borrow.Entry method");
        const auto plan = index.compile(first, *entry, images);
        check(plan.linked_calls.size() == 1, "expected one linked graph");
        const auto& caller = plan.methods.at(plan.entry);
        check_map(caller, first, nullptr, counts);
        const auto& root = plan.linked_calls.begin()->second->root();
        if (name == "WideSigned" || name == "WideUnsigned")
            check(root.slots.result == (name == "WideSigned" ? 10 : 11), "wrong wide overload");
        check_transfer(caller, root, counts, plan.linked_calls.begin()->first);
        check_linked(root, middle, leaf, name == "Direct", counts);
        std::cout << name;
        for (const int32_t n : inputs) {
            try {
                const auto value = typed::execute(plan, &n, 1, 100000, 64);
                std::cout << ' ' << value;
            } catch (const novaclr::ir::Error& error) {
                if (name != "Uncaught" || n != INT32_MAX || error.status != 6 || !error.reason ||
                    std::string_view{error.reason} != "System.OverflowException" ||
                    error.image != &leaf || error.token != 0x06000005 || error.il_offset != 9 ||
                    error.caller_image != &first || error.caller_token != entry->token || error.caller_il != 6) throw;
                std::cout << " OverflowException";
            }
        }
        std::cout << '\n';
    }
    std::cerr << "entry_maps=" << counts.entries << " linked_maps=" << counts.linked
              << " ref=" << counts.refs << " in=" << counts.inputs << " out=" << counts.outputs
              << " transfers=" << counts.transfers << " instruction_points=" << counts.instructions
              << " frame_interiors=" << counts.frame_roots
              << " external_interiors=" << counts.external_roots << '\n';
    check(counts.entries == 15 && counts.linked == 29 && counts.refs == 32 &&
          counts.inputs == 19 && counts.outputs == 13 && counts.transfers == 64 &&
          counts.frame_roots && counts.external_roots,
          "incomplete linked reference coverage");
    const metadata::Method* filter = nullptr;
    check(metadata::resolve_method(first, "Borrow.Entry", "FilterRoot", "i32(i32)", filter) == 0 && filter,
          "missing FilterRoot entry");
    const auto plan = index.compile(first, *filter, images);
    check_filter(plan, middle, leaf);
    std::cout << "FilterRoot";
    for (const int32_t n : inputs) std::cout << ' ' << typed::execute(plan, &n, 1, 100000, 64);
    std::cout << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc > 4, "expected Entry, Middle, Leaf and oracle inputs");
        std::vector<int32_t> inputs;
        for (int i = 4; i < argc; ++i) {
            const std::string_view text(argv[i]);
            int32_t value = 0;
            const auto end = text.data() + text.size();
            const auto parsed = std::from_chars(text.data(), end, value);
            check(parsed.ec == std::errc{} && parsed.ptr == end, "invalid Int32 input");
            inputs.push_back(value);
        }
        inspect(load_image(argv[1], "ByrefEntry"), load_image(argv[2], "ByrefMiddle"),
                load_image(argv[3], "ByrefLeaf"), inputs);
        return 0;
    } catch (const metadata::ParseError& error) {
        std::cerr << "metadata status " << error.status << " offset " << error.offset << ' ' << error.reason << '\n';
    } catch (const novaclr::ir::Error& error) {
        std::cerr << "typed status " << error.status << " method " << std::hex << error.token
                  << " IL_" << error.il_offset << ' ' << error.reason << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
