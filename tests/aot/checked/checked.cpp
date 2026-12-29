#include "aot/bridge.h"
#include "metadata/tables.h"
#include "metadata/type_spec.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace novaclr;

struct TracePlan : aot::Plan {
    using Plan::Plan;
    std::array<uint32_t, 6> visits{};
    size_t count = 0;
    size_t wide_backedges = 0;
};

// A C# cast alone would hide a missing truncation at stloc. Replace only
// the initial checked cast with nop in a private PE copy, leaving the original
// assembly and all call/branch offsets intact. Never execute stale AOT code.
bool check_store(const metadata::Image& image, const char* name, uint8_t cast, int32_t expected) {
    const metadata::Method* method = nullptr;
    if (metadata::resolve_method(image, "Arithmetic", name, "i32(i32,i32)", method)) return false;
    // The single-image extension must not run linkage hooks before rejecting
    // these locals in a linked graph, whose frame contract stays unchanged.
    bool touched = false;
    ir::Linker linker{};
    linker.user = &touched;
    linker.resolve = [](void*, const metadata::Image&, uint32_t, const metadata::MemberIdentity&,
                        const metadata::Image*&, const metadata::Method*&) -> int32_t { return 5; };
    linker.module_initializer = [](void* user, const metadata::Image&) -> const metadata::Method* {
        *static_cast<bool*>(user) = true;
        return nullptr;
    };
    try {
        ir::compile_linked(image, *method, linker, ir::Optimization::None);
        return false;
    } catch (const ir::Error& error) {
        if (touched || error.status != 5 || error.token != method->token || error.il_offset) return false;
    }
    auto bytes = image.bytes;
    const size_t pos = method->il_offset;
    if (method->il_size < 3 || bytes[pos] != 0x02 || bytes[pos + 1] != cast ||
        bytes[pos + 2] != 0x0a) return false;  // ldarg.0, conv.ovf.*, stloc.0
    bytes[pos + 1] = 0x00;
    const auto changed = metadata::parse_image(bytes.data(), bytes.size());
    if (metadata::resolve_method(changed, "Arithmetic", name, "i32(i32,i32)", method)) return false;
    const int32_t args[] = {0x18080, 0};
    for (auto mode : {ir::Optimization::None, ir::Optimization::CopyPropagation,
                      ir::Optimization::RedundantConstants}) {
        const auto program = ir::compile(changed, *method, mode);
        aot::Plan stale(changed, program, aot::generated());
        if (stale.slots().front().reason != aot::Reason::Incompatible) return false;
        const auto result = interp::execute(program, args, 2);
        if (result.status || result.value != expected) return false;
    }
    return true;
}

bool rejects_locals(const metadata::Image& image, const char* name) {
    const metadata::Method* method = nullptr;
    if (metadata::resolve_method(image, "Arithmetic", name, "i32(i32,i32)", method)) return false;
    try {
        ir::compile(image, *method);
    } catch (const ir::Error& e) {
        return e.status == 5 && e.token == method->token && e.il_offset == 0;
    }
    return false;
}

bool check_wide_local(const metadata::Image& image) {
    const metadata::Method* method = nullptr;
    if (metadata::resolve_method(image, "Arithmetic", "WideLocal", "i32(i32,i32)", method)) return false;
    for (auto mode : {ir::Optimization::None, ir::Optimization::CopyPropagation,
                      ir::Optimization::RedundantConstants}) {
        const auto program = ir::compile(image, *method, mode);
        const int32_t valid[] = {-7, 3};
        const int32_t overflow[] = {INT32_MAX, 1};
        const auto value = interp::execute(program, valid, 2);
        const auto error = interp::execute(program, overflow, 2);
        if (!program.functions.front().high_words() || value.status || value.value != 2 ||
            error.status != 6 || error.method != method || !error.reason ||
            std::string(error.reason) != "System.OverflowException") return false;
    }
    // Explicit linked frames still require ordinary I4 locals.
    ir::Linker linker;
    linker.resolve = [](void*, const metadata::Image&, uint32_t, const metadata::MemberIdentity&,
                        const metadata::Image*&, const metadata::Method*&) -> int32_t { return 5; };
    try {
        (void)ir::compile_linked(image, *method, linker);
    } catch (const ir::Error& e) {
        return e.status == 5 && e.token == method->token && e.il_offset == 0;
    }
    return false;
}

bool rejects_signature(const metadata::Image& image, const char* name, bool linked) {
    const metadata::Method* method = nullptr;
    if (metadata::resolve_method(image, "Arithmetic", name, "i32(i32,i32)", method)) return false;
    ir::Linker linker{};
    linker.resolve = [](void*, const metadata::Image&, uint32_t, const metadata::MemberIdentity&,
                        const metadata::Image*&, const metadata::Method*&) -> int32_t { return 5; };
    try {
        if (linked) ir::compile_linked(image, *method, linker);
        else ir::compile(image, *method);
    } catch (const ir::Error& e) {
        return e.status == 5 && e.token == method->token && e.il_offset != 0 &&
               std::string(e.reason) == "unsupported call signature";
    }
    return false;
}

bool same_result(const interp::Result& a, const interp::Result& b) {
    return a.status == b.status && a.value == b.value && a.method == b.method &&
           a.il_offset == b.il_offset && a.steps == b.steps && a.image == b.image &&
           (!a.status || (a.reason && b.reason && std::string(a.reason) == b.reason));
}

// A copied, complete I8 must carry its high word too. Missing the copy
// would leave the subtraction with a nonzero high word at conv.ovf.i4.
bool check_wide_frame() {
    metadata::Image image;
    image.bytes = {0x21, 0, 0, 0, 0, 1, 0, 0, 0, 0x25, 0x59, 0xb7, 0x2a};
    auto& method = image.methods.emplace_back();
    method.token = 0x06000001;
    method.max_stack = 2;
    method.il_size = image.bytes.size();
    method.init_locals = true;
    method.supported = true;
    for (auto mode : {ir::Optimization::None, ir::Optimization::CopyPropagation,
                      ir::Optimization::RedundantConstants}) {
        for (uint32_t locals : {0u, 65532u, 65533u}) {
            method.local_count = locals;
            const auto program = ir::compile(image, method, mode);
            const auto& fn = program.functions.front();
            if (fn.high_words() != 2 || fn.frame.register_count() != locals + 2) return false;
            const auto result = interp::execute(program, nullptr, 0);
            // The two physical high words count towards the 65536-word cap.
            if (locals == 65533) {
                if (result.status != 7 || result.steps != 0 || result.method != &method) return false;
            } else if (result.status || result.value || result.steps != 5) {
                return false;
            }
        }
    }
    return true;
}

// Exercise the real module's resolution scope, not a pre-decoded name.
// All mutations are private copies. The selected method still has its
// original metadata token and the sizeof still begins at IL+4.
bool check_size_binding(const metadata::Image& image) {
    const metadata::Method* root = nullptr;
    if (metadata::resolve_method(image, "Arithmetic", "ObserveNativeOr33", "i32(i32,i32)", root)) return false;
    const auto program = ir::compile(image, *root);
    auto wrong = aot::generated();
    if (!aot::compatible(wrong, image)) return false;
    wrong.pointer_bits = sizeof(void*) == 4 ? 64u : 32u;
    const aot::Plan stale(image, program, wrong);
    for (const auto& slot : stale.slots()) {
        if (slot.entry || slot.reason != aot::Reason::Incompatible) return false;
    }
    const auto& helper = program.functions.at(1);
    const auto& size = helper.code.at(3);
    if (helper.method->name != "NativeOr33" || size.op != ir::Op::NativeSize ||
        size.il_offset != 4 || size.immediate >> 24 != 1 ||
        size.target != static_cast<uint32_t>(metadata::ElementType::NativeUInt)) return false;
    const auto& method = *helper.method;
    const auto start = method.il_offset;
    const auto operand = start + size.il_offset + 2;
    const auto rejects = [&](size_t offset, unsigned width, uint32_t value, int32_t status) {
        auto bytes = image.bytes;
        for (unsigned i = 0; i < width; ++i) {
            bytes.at(offset + i) = static_cast<uint8_t>(value >> (8 * i));
        }
        const auto changed = metadata::parse_image(bytes.data(), bytes.size());
        try {
            ir::compile(changed, changed.methods.at((root->token & 0xffffffu) - 1));
        } catch (const ir::Error& e) {
            return e.status == status && e.token == method.token && e.il_offset == size.il_offset;
        }
        return false;
    };
    const metadata::PeView pe(image.bytes);
    const metadata::Tables tables(pe);
    const auto rid = size.immediate & 0xffffffu;
    const auto assembly = tables.get(1, rid, 0) >> 2;
    const auto key = tables.blob(tables.get(35, assembly, 5));
    if (!rejects(operand, 4, 0x01ffffff, 3) ||           // TypeRef out of bounds.
        !rejects(operand, 4, 0x02000002, 5) ||           // A local definition.
        !rejects(tables.offset(1, rid, 0), 2, 4, 5) ||   // Module scope.
        !rejects(tables.offset(1, rid, 2), 2, 0, 5) ||   // No namespace.
        key.size != 8 || !rejects(key.offset, 1, image.bytes[key.offset] ^ 1u, 5) ||
        !rejects(tables.offset(35, assembly, 0), 2, 9, 5)) return false;  // Wrong version.

    // Reuse the same stack register for 1, sizeof(UIntPtr), 1. The last
    // constant must survive redundant-constant elimination.
    auto bytes = image.bytes;
    std::fill_n(bytes.data() + start, method.il_size, uint8_t{0});
    bytes[start] = 0x17;
    bytes[start + 1] = 0x26;
    std::copy_n(image.bytes.data() + start + size.il_offset, 6, bytes.data() + start + 2);
    bytes[start + 8] = 0x26;
    bytes[start + 9] = 0x17;
    bytes[start + method.il_size - 1] = 0x2a;
    const auto changed = metadata::parse_image(bytes.data(), bytes.size());
    const int32_t args[] = {0, 0};
    for (auto mode : {ir::Optimization::None, ir::Optimization::CopyPropagation,
                      ir::Optimization::RedundantConstants}) {
        const auto alias = ir::compile(changed, changed.methods.at((root->token & 0xffffffu) - 1), mode);
        const auto result = interp::execute(alias, args, 2);
        if (result.status || result.value != 1 || result.steps != method.il_size - 5 + 4) return false;
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    if (bytes.empty()) return 2;
    const auto image = metadata::parse_image(bytes.data(), bytes.size());
    if (!check_store(image, "LoopSByte", 0xb3, -128) ||
        !check_store(image, "LoopByte", 0xb4, 128) ||
        !check_store(image, "LoopInt16", 0xb5, -32640) ||
        !check_store(image, "LoopUInt16", 0xb6, 32896)) return 10;
    if (!check_wide_local(image) || !rejects_locals(image, "FloatLocal")) return 11;
    if (!rejects_signature(image, "BadUnsignedWide", false) ||
        !rejects_signature(image, "CallUnsignedFlag", true) ||
        !rejects_signature(image, "CallUnsignedChain", true) ||
        !rejects_signature(image, "BadBoolWide", false) || !rejects_signature(image, "BadWide", false) ||
        !rejects_signature(image, "CallI1", true) || !rejects_signature(image, "CallBool", true) ||
        !rejects_signature(image, "CallChar", true)) return 12;
    if (!check_wide_frame()) return 24;
    if (!check_size_binding(image)) return 27;
    unsigned rejected = 0;
    std::vector<uint32_t> helpers;
    for (const auto& row : image.methods) {
        if (row.name == "WideUnsigned" || row.name == "UnsignedGeneric" || row.name == "UnsignedRef" ||
            row.name == "BoolWide" || row.name == "CharRef" || row.name == "GenericBool" ||
            row.name == "WideArg" || row.name == "RefArg" ||
            row.name == "GenericArg" || row.name == "OpenArg") {
            if (row.supported || row.narrow_scalar) return 13;
            ++rejected;
        }
        if (row.narrow_scalar && row.type == "Arithmetic") {
            const metadata::Method* result = nullptr;
            if (row.supported || metadata::resolve_method(image, row.type, row.name, row.signature, result)
                                     != 5 || result) return 14;
            helpers.push_back(row.token);
        }
    }
    if (rejected != 10 || helpers.size() != 138) return 15;
    unsigned unsigned_signatures = 0;
    unsigned wide_operations = 0;
    unsigned wide_constants = 0;
    unsigned wide_branches = 0;
    unsigned signed_sizes = 0;
    unsigned unsigned_sizes = 0;
    for (const auto& entry : aot::generated().methods) {
        const auto& definition = image.methods.at((entry.token & 0xffffffu) - 1);
        if (definition.narrow_scalar) {
            // Both a changed high word and a changed operand width invalidate
            // the compiled entry, even when all low words still match.
            const auto program = ir::compile(image, definition);
            const auto& fn = program.functions.front();
            for (size_t i = 0; i < entry.code.size(); ++i) {
                const auto op = entry.code[i].op;
                if (op == ir::Op::NativeSize) {
                    const auto& size = entry.code[i];
                    if (ir::has_wide_operands(size) || size.immediate >> 24 != 1) return 28;
                    if (size.target == static_cast<uint32_t>(metadata::ElementType::NativeInt)) {
                        ++signed_sizes;
                    } else if (size.target == static_cast<uint32_t>(metadata::ElementType::NativeUInt)) {
                        ++unsigned_sizes;
                    } else {
                        return 29;
                    }
                    auto stale = entry;
                    stale.code[i].immediate ^= 1;
                    if (!aot::matches(entry, fn) || aot::matches(stale, fn)) return 30;
                    stale.code[i] = size;
                    stale.code[i].target ^= 1;
                    if (aot::matches(stale, fn)) return 31;
                    continue;
                }
                if (op != ir::Op::WideConst && !ir::has_wide_operands(entry.code[i])) continue;
                auto stale = entry;
                if (op == ir::Op::WideConst) {
                    stale.code[i].target ^= 1;
                    ++wide_constants;
                } else {
                    stale.code[i].immediate ^= 1u << 16;
                    if (op >= ir::Op::BrFalse && op <= ir::Op::BltUn) ++wide_branches;
                    else ++wide_operations;
                }
                if (!aot::matches(entry, fn) || aot::matches(stale, fn)) return 20;
            }
            // I4 and U4 share physical storage, but stale signed declarations
            // may not be substituted, even with an otherwise identical body.
            const auto pos = entry.signature.find("u32");
            if (pos != std::string::npos) {
                auto stale = entry;
                stale.signature.replace(pos, 3, "i32");
                if (!aot::matches(entry, fn) || aot::matches(stale, fn)) return 18;
                ++unsigned_signatures;
            }
            continue;
        }
        const metadata::Method* method = nullptr;
        if (metadata::resolve_method(image, "Arithmetic", entry.name, "i32(i32,i32)", method)
                || method->token != entry.token) return 3;
        const auto program = ir::compile(image, *method);
        const auto copies = ir::compile(image, *method, ir::Optimization::CopyPropagation);
        const auto constants = ir::compile(image, *method, ir::Optimization::RedundantConstants);
        TracePlan plan(image, program, aot::generated());
        TracePlan bounded(image, program, aot::generated());
        for (const auto& slot : plan.slots()) {
            if (slot.reason != aot::Reason::Compiled) return 4;
        }
        plan.on_aot = [](aot::Trace* trace, uint32_t token) noexcept {
            auto& plan = *static_cast<TracePlan*>(trace);
            if (plan.count < plan.visits.size()) plan.visits[plan.count] = token;
            ++plan.count;
        };
        TracePlan caller(image, program, aot::generated(), helpers);
        TracePlan children(image, program, aot::generated(), {entry.token});
        caller.on_aot = children.on_aot = plan.on_aot;
        bool narrow_calls = false;
        for (const auto& fn : program.functions) {
            narrow_calls |= fn.method->narrow_scalar;
        }
        const bool observe_size = entry.name.rfind("Observe", 0) == 0;
        std::ifstream inputs(observe_size ? "size-pairs.txt" : "pairs.txt");
        int32_t args[2];
        while (inputs >> args[0] >> args[1]) {
            plan.count = 0;
            bounded.wide_backedges = plan.wide_backedges = 0;
            auto plain = bounded.options();
            plain.select = nullptr;
            auto selected = plan.options();
            plain.on_safepoint = selected.on_safepoint = [](
                void* user, const metadata::Method&, const ir::Instruction& ins, uint32_t) noexcept {
                if (ir::has_wide_operands(ins)) {
                    ++static_cast<TracePlan*>(static_cast<aot::Trace*>(user))->wide_backedges;
                }
            };
            const auto i = interp::execute(program, args, 2, plain);
            const auto a = interp::execute(program, args, 2, selected);
            if (bounded.wide_backedges != plan.wide_backedges) return 25;
            if (entry.name == "ComposeLoopWide" &&
                (i.status || i.value < 1 || plan.wide_backedges != static_cast<size_t>(i.value - 1))) return 26;
            if (!same_result(i, a) || i.steps == 0) return 5;
            if (!same_result(i, interp::execute(copies, args, 2)) ||
                !same_result(i, interp::execute(constants, args, 2))) return 21;
            // Exhaust the budget before each original IL instruction,
            // including wide conversions and the first throwing operation.
            if (entry.name.rfind("Compose", 0) == 0 || observe_size) {
                for (uint64_t limit = 0; limit < i.steps; ++limit) {
                    interp::Options interpreted;
                    auto compiled = bounded.options();
                    interpreted.budget = compiled.budget = limit;
                    const auto stop = interp::execute(program, args, 2, interpreted);
                    if (stop.status != 7 || stop.steps != limit || !stop.method ||
                        !same_result(stop, interp::execute(program, args, 2, compiled))) return 22;
                    if (observe_size) {
                        caller.count = children.count = 0;
                        auto parent = caller.options();
                        auto child = children.options();
                        parent.budget = child.budget = limit;
                        if (!same_result(stop, interp::execute(program, args, 2, parent)) ||
                            !same_result(stop, interp::execute(program, args, 2, child)) ||
                            caller.count > 1 || children.count > 1) return 32;
                    }
                }
            }
            if (narrow_calls) {
                caller.count = children.count = 0;
                const auto c = interp::execute(program, args, 2, caller.options());
                const auto h = interp::execute(program, args, 2, children.options());
                if (!same_result(i, c) || !same_result(i, h) || caller.count != 1 ||
                    caller.visits[0] != entry.token || children.count + 1 != plan.count ||
                    plan.count > plan.visits.size()) return 16;
                for (size_t n = 0; n < children.count; ++n) {
                    if (children.visits[n] != plan.visits[n + 1]) return 17;
                }
            }
            std::printf("%08X %s %d %d ", entry.token, entry.name.c_str(), args[0], args[1]);
            if (!a.status) {
                if (i.value != a.value) return 6;
                std::printf("%d", a.value);
            } else {
                if (a.status != 6 || !a.method || !a.reason || !i.reason ||
                    std::string(a.reason) != i.reason) return 7;
                std::printf("%s@%s", a.reason, a.method->name.c_str());
            }
            if (plan.count == 0 || plan.count > plan.visits.size()) return 9;
            for (size_t n = 0; n < plan.count; ++n) {
                std::printf("%c%08X", n ? ',' : ' ', plan.visits[n]);
            }
            std::printf(" %llu %u\n", static_cast<unsigned long long>(a.steps), a.il_offset);
            if (observe_size && i.status) {
                // Reuse the same routes after an exception. A retry is an
                // explicit new invocation and each method must run once.
                const int32_t zero[] = {0, 0};
                const auto recovered = interp::execute(program, zero, 2);
                if (recovered.status) return 34;
                for (auto* route : {&plan, &caller, &children}) {
                    const size_t visits = route == &plan ? 2 : 1;
                    route->count = 0;
                    if (!same_result(i, interp::execute(program, args, 2, route->options())) ||
                        route->count != visits) return 35;
                    route->count = 0;
                    if (!same_result(recovered, interp::execute(program, zero, 2, route->options())) ||
                        route->count != visits) return 36;
                }
            }
        }
        if (!inputs.eof()) return 8;
    }
    if (signed_sizes != 7 || unsigned_sizes != 8) return 33;
    if (!wide_operations || !wide_constants || !wide_branches) return 23;
    if (unsigned_signatures != 92) return 19;
}
