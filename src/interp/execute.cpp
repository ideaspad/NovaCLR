#include "interp/execute.h"

#include "interp/arithmetic.h"
#include "interp/intrinsic.h"
#include "interp/wide.h"
#include "metadata/type_spec.h"

#include <algorithm>
#include <memory>
#include <new>
#include <string_view>

namespace novaclr::interp {

namespace {

using ir::Op;

// Keep small methods allocation-free. Together with the hard recursion limit
// this bounds live register storage even for large verified local signatures.
constexpr uint32_t max_registers = 65'536;

// A method can belong to another live copy of the same DLL. Only the
// linker can introduce another image or an implicit initializer frame.
bool is_paired_element(uint8_t element_type) noexcept {
    using metadata::ElementType;
    switch (static_cast<ElementType>(element_type)) {
    case ElementType::I8: case ElementType::U8:
    case ElementType::NativeInt: case ElementType::NativeUInt:
    case ElementType::R8:
        return true;
    default:
        return false;
    }
}

uint32_t narrow_static_opcode(uint8_t element_type) noexcept {
    using metadata::ElementType;
    switch (static_cast<ElementType>(element_type)) {
    case ElementType::I1: return 0x67;
    case ElementType::Boolean: case ElementType::U1: return 0xd2;
    case ElementType::I2: return 0x68;
    case ElementType::Char: case ElementType::U2: return 0xd1;
    default: return 0;
    }
}

bool valid_static_layout(const ir::Program& program, const ir::StaticLayout& layout) noexcept {
    if (layout.function_type.size() != program.functions.size() ||
        layout.function_module_type.size() != program.functions.size()) {
        return false;
    }
    for (const auto& t : layout.types) {
        if (!t.image || (t.type_token >> 24) != 2 || !(t.type_token & 0xffffffu)) {
            return false;
        }
        if (t.cctor_function != UINT32_MAX) {
            if (t.cctor_function >= program.functions.size()) return false;
            const auto& init = program.functions[t.cctor_function];
            if (init.image != t.image || !init.initializer_body || !init.method ||
                init.method->name != ".cctor") {
                return false;
            }
        }
        if (t.module_cctor_type != UINT32_MAX) {
            if (t.module_cctor_type >= layout.types.size()) return false;
            const auto& mod = layout.types[t.module_cctor_type];
            if (mod.image != t.image || mod.type_token != 0x02000001u ||
                mod.cctor_function == UINT32_MAX || mod.before_field_init) {
                return false;
            }
        }
    }
    for (const auto& f : layout.fields) {
        if (f.type_index >= layout.types.size() || (f.field_token >> 24) != 4 || !(f.field_token & 0xffffffu)) {
            return false;
        }
        const auto& owner = layout.types[f.type_index];
        const uint32_t width = is_paired_element(f.element_type) ? 2u : 1u;
        if (f.word_offset > owner.word_count || width > owner.word_count - f.word_offset) {
            return false;
        }
    }
    for (size_t i = 0; i < program.functions.size(); ++i) {
        const auto& fn = program.functions[i];
        const auto ti = layout.function_type[i];
        const auto mi = layout.function_module_type[i];
        if (fn.initializer != UINT32_MAX) {
            if (ti >= layout.types.size() || layout.types[ti].cctor_function != fn.initializer ||
                layout.types[ti].image != fn.image) {
                return false;
            }
        }
        if (fn.module_initializer != UINT32_MAX) {
            if (mi >= layout.types.size() || layout.types[mi].cctor_function != fn.module_initializer ||
                layout.types[mi].image != fn.image || layout.types[mi].type_token != 0x02000001u) {
                return false;
            }
        }
        if (fn.initializer_body) {
            if (ti >= layout.types.size() || layout.types[ti].cctor_function != i) {
                return false;
            }
        }
    }
    return true;
}

bool valid_byref_layout(const ir::Program& program, const ir::ByRefLayout& layout) noexcept {
    if (layout.functions.size() != program.functions.size()) {
        return false;
    }
    for (size_t i = 0; i < program.functions.size(); ++i) {
        const auto& fn = program.functions[i];
        const auto& sig = layout.functions[i];
        if (fn.initializer_body || fn.bootstrap) {
            if (sig.slots.size() != 1 ||
                sig.slots[0].element_type != static_cast<uint8_t>(metadata::ElementType::Void) ||
                sig.slots[0].byref || sig.slots[0].read_only || sig.slots[0].out_param) {
                return false;
            }
            continue;
        }
        const auto parsed = fn.byref_signature();
        if (parsed.slots.empty() || sig.slots.size() != parsed.slots.size() ||
            sig.slots.size() != 1u + fn.frame.argument_count) {
            return false;
        }
        if (sig.slots[0].byref || sig.slots[0].read_only || sig.slots[0].out_param ||
            sig.slots[0].element_type != parsed.slots[0].element_type) {
            return false;
        }
        for (size_t s = 1; s < sig.slots.size(); ++s) {
            const auto& slot = sig.slots[s];
            if (slot.element_type != parsed.slots[s].element_type || slot.byref != parsed.slots[s].byref ||
                (slot.read_only && slot.out_param) ||
                ((slot.read_only || slot.out_param) && !slot.byref)) {
                return false;
            }
        }
        if (fn.frame.result.kind != sig.result_kind()) {
            return false;
        }
    }
    return true;
}

bool valid_activation(const ir::Program& program, const ir::Function& function,
                      bool has_static, bool has_byref) noexcept {
    if (!ir::is_valid_frame(function)) {
        return false;
    }
    const auto& root = program.functions.front();
    if (function.wide_signature() && (&function == &root ||
        (program.linked && !has_static && (function.image == root.image || function.initializer != UINT32_MAX ||
                                           function.module_initializer != UINT32_MAX)))) return false;
    if (!has_byref && !function.initializer_body && !function.bootstrap &&
        !function.method->supported && !function.method->narrow_scalar && !function.generic_arity &&
        !function.wide_signature()) {
        return false;
    }
    if (!program.linked) {
        return function.image == root.image && !function.frame.returns_void() &&
               function.initializer == UINT32_MAX && function.module_initializer == UINT32_MAX;
    }
    // The caller activates a .cctor. Its body reuses the running cell
    // and must never start another implicit initialization on entry.
    if (function.initializer_body) {
        return &root != &function && function.method->name == ".cctor" &&
               function.initializer == UINT32_MAX && function.module_initializer == UINT32_MAX;
    }
    const auto valid_initializer = [&](uint32_t index, std::string_view owner) {
        if (index == UINT32_MAX) {
            return true;
        }
        if (index >= program.functions.size()) {
            return false;
        }
        const auto& init = program.functions[index];
        return init.image == function.image && init.initializer_body && init.method &&
               init.method->type == owner && init.method->name == ".cctor";
    };
    return (&root != &function || (!function.frame.returns_void() && function.method->supported)) &&
           valid_initializer(function.initializer, function.method->type) &&
           valid_initializer(function.module_initializer, "<Module>");
}

// The table and code indices were verified when lowering the method. Treat
// negative selectors as unsigned so they take the same default path.
uint32_t switch_target(const ir::Function& function, const ir::Instruction& ins,
                       uint32_t selector, uint32_t pc) noexcept {
    const auto& table = function.switches[ins.target];
    return selector < table.size() ? table[selector] : pc + 1;
}

int32_t interpret(Frame& frame, const ir::Function& function, int32_t& high, bool use_static) noexcept {
    int32_t* const r = frame.regs;
    uint32_t pc = 0;
    while (pc < function.code.size()) {
        const auto& ins = function.code[pc];
        if (!frame.step(ins.il_offset)) {
            return 7;
        }
        // Load only operands used by this opcode. For calls, b is a count.
        const auto a = ins.a;
        const auto b = ins.b;
        const auto d = ins.dst;
        const auto ua = [&] { return static_cast<uint32_t>(r[a]); };
        const auto ub = [&] { return static_cast<uint32_t>(r[b]); };
        bool branch = false;
        uint32_t target = ins.target;
        if (ir::has_wide_operands(ins)) {
            if (ins.op >= Op::BrFalse && ins.op <= Op::BltUn) {
                branch = wide_test(r, function.frame.stack_capacity, ins.op, ins.immediate, a, b);
            } else if (const auto status = wide_integer(frame, function.frame.stack_capacity,
                                                        ins.op, ins.immediate, a, b, d)) {
                return status;
            }
        } else switch (ins.op) {
        case Op::Nop: break;
        case Op::Const: r[d] = signed_bits(ins.immediate); break;
        case Op::NativeSize: r[d] = static_cast<int32_t>(sizeof(void*)); break;
        case Op::WideConst:
            r[d] = signed_bits(ins.immediate);
            r[d + function.frame.stack_capacity] = signed_bits(ins.target);
            break;
        case Op::LoadWideLocal:
            r[d] = r[a];
            r[d + function.frame.stack_capacity] = r[b];
            break;
        case Op::StoreWideLocal:
            r[b] = local_high_word(r, function.frame.stack_capacity, a, static_cast<ir::Extension>(ins.immediate));
            r[d] = r[a];
            break;
        case Op::Move: r[d] = r[a]; break;
        case Op::Add: r[d] = signed_bits(ua() + ub()); break;
        case Op::Sub: r[d] = signed_bits(ua() - ub()); break;
        case Op::Mul: r[d] = signed_bits(ua() * ub()); break;
        case Op::Checked:
            if (const auto status = checked(frame, ins.immediate, r[a], r[b], r[d])) {
                return status;
            }
            break;
        case Op::Convert:
            if (const auto status = convert(frame, ins.immediate, r[a], r[d])) {
                return status;
            }
            break;
        case Op::Div:
        case Op::DivUn:
        case Op::Rem:
        case Op::RemUn:
            if (const auto status = divide(frame, ins.op, r[a], r[b], r[d])) {
                return status;
            }
            break;
        case Op::And: r[d] = signed_bits(ua() & ub()); break;
        case Op::Or: r[d] = signed_bits(ua() | ub()); break;
        case Op::Xor: r[d] = signed_bits(ua() ^ ub()); break;
        case Op::Shl: r[d] = signed_bits(ua() << (ub() & 31u)); break;
        case Op::Shr: r[d] = shift_right(r[a], ub()); break;
        case Op::ShrUn: r[d] = signed_bits(ua() >> (ub() & 31u)); break;
        case Op::Neg: r[d] = signed_bits(0u - ua()); break;
        case Op::Not: r[d] = signed_bits(~ua()); break;
        case Op::Ceq: r[d] = r[a] == r[b]; break;
        case Op::Cgt: r[d] = r[a] > r[b]; break;
        case Op::CgtUn: r[d] = ua() > ub(); break;
        case Op::Clt: r[d] = r[a] < r[b]; break;
        case Op::CltUn: r[d] = ua() < ub(); break;
        case Op::Br: branch = true; break;
        case Op::BrTrue: branch = r[a] != 0; break;
        case Op::BrFalse: branch = r[a] == 0; break;
        case Op::Beq: branch = r[a] == r[b]; break;
        case Op::BneUn: branch = r[a] != r[b]; break;
        case Op::Bge: branch = r[a] >= r[b]; break;
        case Op::Bgt: branch = r[a] > r[b]; break;
        case Op::Ble: branch = r[a] <= r[b]; break;
        case Op::Blt: branch = r[a] < r[b]; break;
        case Op::BgeUn: branch = ua() >= ub(); break;
        case Op::BgtUn: branch = ua() > ub(); break;
        case Op::BleUn: branch = ua() <= ub(); break;
        case Op::BltUn: branch = ua() < ub(); break;
        case Op::Switch:
            target = switch_target(function, ins, ua(), pc);
            branch = true;
            break;
        case Op::Intrinsic:
            if (const auto status = frame.intrinsic(pc)) {
                return status;
            }
            break;
        case Op::Call:
            if (const auto status = frame.call(pc)) {
                return status;
            }
            break;
        case Op::LoadStatic:
        case Op::StoreStatic:
            if (const auto status = use_static ? frame.static_field(pc) : frame.field(ins)) {
                return status;
            }
            break;
        case Op::LoadLocalAddr:
            if (const auto status = frame.addr_local(pc)) {
                return status;
            }
            break;
        case Op::LoadStaticAddr:
            if (const auto status = frame.addr_static(pc)) {
                return status;
            }
            break;
        case Op::LoadIndirect:
            if (const auto status = frame.load_ind(pc)) {
                return status;
            }
            break;
        case Op::StoreIndirect:
            if (const auto status = frame.store_ind(pc)) {
                return status;
            }
            break;
        case Op::Ret:
            if (ins.immediate) return convert(frame, ins.immediate, r[a], frame.value);
            if (!function.frame.returns_void()) {
                frame.value = r[a];
                if (function.returns_pair())
                    high = r[a + function.frame.stack_capacity];
            }
            return 0;
        default:
            return frame.fail(6, "unknown verified IR opcode");
        }
        if (branch && target <= pc) {
            if (const auto status = frame.backedge(pc)) {
                return status;
            }
        }
        pc = branch ? target : pc + 1;
    }
    return frame.fail(6, "verified method fell through");
}

}  // namespace

struct Execution {
    static constexpr size_t max_byref_cells = 65'536;
    struct ByRefCell {
        enum class Kind : uint8_t { Dead, FrameSlot, StaticField };
        Kind kind = Kind::Dead;
        uint8_t element_type = 0;
        bool read_only = false;
        uint32_t owner_frame_id = 0;
        int32_t* frame_regs = nullptr;
        uint32_t low_reg = 0;
        uint32_t high_reg = UINT32_MAX;
        uint32_t static_type_index = UINT32_MAX;
        uint32_t static_word_offset = 0;
    };

    const ir::Program& program;
    const Options& options;
    Result result;
    Entry bound_root = nullptr;
    const WideEntry* bound_helpers = nullptr;
    void (*on_interpret)(void*, uint32_t) noexcept = nullptr;
    const ir::StaticLayout* static_layout = nullptr;
    StaticStore* static_store = nullptr;
    const ir::ByRefLayout* byref_layout = nullptr;
    std::vector<ByRefCell> byref_cells;
    uint32_t next_frame_id = 0;
    uint32_t active_frame_id = 0;

    int32_t alloc_byref_cell(const ByRefCell& cell) noexcept {
        for (size_t i = byref_cells.size(); i > 0; --i) {
            const auto& existing = byref_cells[i - 1];
            if (existing.owner_frame_id != cell.owner_frame_id) break;
            if (existing.kind == cell.kind && existing.element_type == cell.element_type &&
                existing.read_only == cell.read_only && existing.frame_regs == cell.frame_regs &&
                existing.low_reg == cell.low_reg && existing.high_reg == cell.high_reg &&
                existing.static_type_index == cell.static_type_index &&
                existing.static_word_offset == cell.static_word_offset) {
                return static_cast<int32_t>(i);
            }
        }
        if (byref_cells.size() >= max_byref_cells) return 0;
        try {
            byref_cells.push_back(cell);
        } catch (...) {
            return 0;
        }
        return static_cast<int32_t>(byref_cells.size());
    }

    int32_t initialize_static(Frame& frame, uint32_t type_index, bool at_entry) noexcept {
        if (!static_layout || !static_store || type_index >= static_layout->types.size()) {
            return frame.fail(5, "missing static initialization state");
        }
        const auto& desc = static_layout->types[type_index];
        auto* cell = static_store->cell(desc);
        if (!cell) {
            return frame.fail(5, "inconsistent static initialization state");
        }
        if (desc.cctor_function == UINT32_MAX) {
            return 0;
        }
        if (at_entry && cell->before_field_init) {
            return 0;
        }
        const auto& function = program.functions[desc.cctor_function];
        using Phase = Initialization::Phase;
        if (&function == &frame.function_) {
            return cell->phase == Phase::Running ? 0 : frame.fail(5, "direct initializer invocation");
        }
        if (cell->phase == Phase::Ready || cell->phase == Phase::Running) {
            return 0;
        }
        if (cell->phase == Phase::Failed) {
            const auto steps = result.steps;
            result = cell->failure;
            result.steps = steps;
            result.cached = true;
            return result.status;
        }
        cell->phase = Phase::Running;
        int32_t ignored = 0;
        const auto status = enter(desc.cctor_function, nullptr, ignored, &frame);
        if (!status) {
            cell->phase = Phase::Ready;
        } else if (status == 6) {
            result.initializer = function.method;
            cell->failure = result;
            cell->phase = Phase::Failed;
        } else {
            std::fill(cell->fields.begin(), cell->fields.end(), 0);
            cell->phase = Phase::Cold;
        }
        return status;
    }

    int32_t initialize(Frame& frame, uint32_t index, bool at_entry) noexcept {
        const auto& function = program.functions[index];
        auto* cell = program.linked && options.initialization ?
            options.initialization(options.user, function) : nullptr;
        if (!cell) {
            return frame.fail(5, "missing linked initializer state");
        }
        if (at_entry && cell->before_field_init) {
            return 0;
        }
        frame.initialization_ = cell;
        using Phase = Initialization::Phase;
        if (&function == &frame.function_) {
            return cell->phase == Phase::Running ? 0 : frame.fail(5, "direct initializer invocation");
        }
        // The context is single-owner. A recursive access on this stack
        // observes initialized slots and the zero values of pending slots.
        if (cell->phase == Phase::Ready || cell->phase == Phase::Running) {
            return 0;
        }
        if (cell->phase == Phase::Failed) {
            const auto steps = result.steps;
            result = cell->failure;
            result.steps = steps;
            result.cached = true;
            return result.status;
        }
        cell->phase = Phase::Running;
        int32_t ignored = 0;
        const auto status = enter(index, nullptr, ignored, &frame);
        if (!status) {
            cell->phase = Phase::Ready;
        } else if (status == 6) {
            // Each failing boundary gets its own wrapper. Preserve the
            // original throwing method and IL offset as the inner cause.
            result.initializer = function.method;
            cell->failure = result;
            cell->phase = Phase::Failed;
        } else {
            // Resource stops are not managed failures.
            std::fill(cell->fields.begin(), cell->fields.end(), 0);
            cell->phase = Phase::Cold;
        }
        return status;
    }

    void observe_call(const Frame& caller, const ir::Instruction& call,
                      const ir::Function& callee) const noexcept {
        if (options.on_safepoint) {
            options.on_safepoint(options.user, *caller.function_.method, call, caller.depth_);
        }
        if (options.on_call) {
            options.on_call(options.user, *caller.function_.method, call, *callee.method);
        }
    }

    int32_t enter(uint32_t index, const int32_t* args, int32_t& output,
                  Frame* caller = nullptr, const ir::Instruction* call = nullptr) noexcept {
        const auto& function = program.functions[index];
        const uint32_t depth = caller ? caller->depth_ + 1 : 1;
        // High words occupy the verified suffix of this activation only.
        // Include the suffix in the same allocation and hard limit.
        const uint32_t count = function.frame.register_count() + function.high_words();
        if (count > max_registers || depth > options.max_depth || depth > depth_limit) {
            const char* reason = count > max_registers ? "register limit" : "call depth limit";
            if (caller) {
                return caller->fail(7, reason);
            }
            result = {7, 0, function.method, 0, reason, 0, nullptr, false, function.image};
            return 7;
        }

        int32_t small[Frame::inline_registers]{};
        std::unique_ptr<int32_t[]> large;
        if (count > Frame::inline_registers) {
            large.reset(new (std::nothrow) int32_t[count]{});
            if (!large) {
                result = {7, 0, function.method, 0, "frame allocation failed", result.steps,
                          nullptr, false, function.image};
                return 7;
            }
        }
        Frame frame(*this, function, large ? large.get() : small, depth);
        const uint32_t prev_frame_id = active_frame_id;
        const uint32_t this_frame_id = byref_layout ? ++next_frame_id : 0u;
        const size_t saved_cell_count = byref_cells.size();
        active_frame_id = this_frame_id;
        struct FrameScopeGuard {
            Execution& exec;
            uint32_t prev;
            uint32_t mine;
            size_t saved;
            ~FrameScopeGuard() noexcept {
                if (mine) {
                    for (size_t i = saved; i < exec.byref_cells.size(); ++i) {
                        exec.byref_cells[i].kind = ByRefCell::Kind::Dead;
                        exec.byref_cells[i].frame_regs = nullptr;
                    }
                    exec.byref_cells.resize(saved);
                }
                exec.active_frame_id = prev;
            }
        } frame_scope_guard{*this, prev_frame_id, this_frame_id, saved_cell_count};

        const auto signature = function.wide_signature();
        if (function.frame.argument_count != 0) {
            std::copy_n(args, function.frame.argument_count, frame.regs);
            if (byref_layout) {
                const auto& bsig = byref_layout->functions[index];
                const auto base = count - function.frame.argument_count;
                const bool has_arg_highs = function.high_words() >= function.frame.argument_count &&
                    (static_cast<bool>(signature) || bsig.has_byref() || bsig.returns_void());
                for (uint32_t i = 0; i < function.frame.argument_count; ++i) {
                    const auto& pslot = bsig.slots[i + 1];
                    if (pslot.byref) {
                        const int32_t handle = args[i];
                        if (handle == 0) continue;
                        if (handle < 0 || static_cast<size_t>(handle) > byref_cells.size()) {
                            return frame.fail(6, "invalid byref call argument");
                        }
                        const auto src = byref_cells[static_cast<size_t>(handle - 1)];
                        if (src.kind == ByRefCell::Kind::Dead || src.element_type != pslot.element_type) {
                            return frame.fail(6, "byref argument type mismatch");
                        }
                        if (!pslot.read_only && src.read_only) {
                            return frame.fail(5, "cannot pass readonly byref to writable parameter");
                        }
                        if (pslot.read_only && !src.read_only) {
                            auto derived = src;
                            derived.read_only = true;
                            derived.owner_frame_id = this_frame_id;
                            const int32_t derived_handle = alloc_byref_cell(derived);
                            if (!derived_handle) return frame.fail(7, "byref cell limit");
                            frame.regs[i] = derived_handle;
                        }
                    } else if (bsig.wide(i + 1)) {
                        if (!has_arg_highs || !caller) {
                            return frame.fail(6, "missing paired argument storage");
                        }
                        frame.regs[base + i] = args[i + caller->function_.frame.stack_capacity];
                    }
                }
            } else if (signature) {
                // The callee owns both words, including across starg and
                // nested calls. Never read an I4 argument's unused high slot.
                const auto base = count - function.frame.argument_count;
                for (uint32_t i = 0; i < function.frame.argument_count; ++i) {
                    if (signature.wide(i + 1))
                        frame.regs[base + i] = args[i + caller->function_.frame.stack_capacity];
                }
            }
        }
        try {
            // A single-image package has no authority over another module's
            // MethodDef rows, including equal row numbers in the same graph.
            const Entry entry = !program.linked && options.select
                ? options.select(options.user, program, index) : (!caller ? bound_root : nullptr);
            if (entry && signature) return frame.fail(6, "wide helper requires interpretation");
            if (call) {
                observe_call(*caller, *call, function);
            }
            if (static_layout) {
                if (function.module_initializer != UINT32_MAX) {
                    if (const auto status = initialize_static(frame, static_layout->function_module_type[index], true)) {
                        return status;
                    }
                }
                if (function.initializer_body || function.initializer != UINT32_MAX) {
                    if (const auto status = initialize_static(frame, static_layout->function_type[index],
                                                              !function.initializer_body)) {
                        return status;
                    }
                }
            } else {
                if (function.module_initializer != UINT32_MAX) {
                    if (const auto status = initialize(frame, function.module_initializer, true)) {
                        return status;
                    }
                    frame.initialization_ = nullptr;
                }
                if (function.initializer_body || function.initializer != UINT32_MAX) {
                    if (const auto status = initialize(frame, function.initializer_body ? index : function.initializer,
                                                       !function.initializer_body)) {
                        return status;
                    }
                }
            }
            if (options.on_enter) {
                options.on_enter(options.user, *function.method, depth);
            }
            int32_t high = 0;
            const auto helper = bound_helpers ? bound_helpers[index] : nullptr;
            int32_t code;
            if (helper) code = helper(frame, high);
            else if (entry) code = entry(frame);
            else {
                if (on_interpret) on_interpret(options.user, depth);
                code = interpret(frame, function, high, static_layout != nullptr);
            }
            const auto status = frame.complete(code, output);
            // Both backends cross this boundary. A fault must not publish
            // either half of a result, even to a generated caller.
            const bool ret_wide = byref_layout ? byref_layout->functions[index].wide(0) : signature.wide(0);
            if (!status && ret_wide)
                caller->regs[call->dst + caller->function_.frame.stack_capacity] = high;
#ifdef NOVACLR_BCL_AUDIT
            if (status == 0 && call && program.linked) {
                const auto& source = caller->function_;
                priority_managed(source.image->sha256.data(), source.method->token, call->il_offset,
                                 call->immediate, function.image->sha256.data(), function.method->token,
                                 function.method->type.c_str(), function.method->name.c_str());
            }
#endif
            return status;
        } catch (const std::bad_alloc&) {
            return frame.fail(7, "backend allocation failed");
        } catch (...) {
            return frame.fail(6, "unexpected backend exception");
        }
    }
};

Frame::Frame(Execution& execution, const ir::Function& function, int32_t* registers,
             uint32_t depth) noexcept
    : regs(registers), user(execution.options.user), execution_(execution),
      function_(function), depth_(depth) {}

bool Frame::step(uint32_t il_offset) noexcept {
    il_offset_ = il_offset;
    auto& result = execution_.result;
    if (result.steps >= execution_.options.budget) {
        fail(7, "instruction budget exhausted");
        return false;
    }
    ++result.steps;
    return true;
}

// A recorded failure takes precedence even if a backend returns zero.
// Never expose the value or let a direct caller continue after that failure.
int32_t Frame::complete(int32_t status, int32_t& output) noexcept {
    if (status != 0) {
        return fail(status, "backend execution failed");
    }
    const auto recorded = execution_.result.status;
    if (recorded == 0) {
        output = value;
    }
    return recorded;
}

int32_t Frame::check_call(uint32_t pc, CallSite& site) noexcept {
    if (pc >= function_.code.size()) {
        return fail(6, "invalid backend call site");
    }
    const auto& ins = function_.code[pc];
    const auto& program = execution_.program;
    if (ins.op != Op::Call || ins.il_offset != il_offset_ || ins.target >= program.functions.size()) {
        return fail(6, "backend call site mismatch");
    }
    const auto& callee = program.functions[ins.target];
    if (ins.b != callee.frame.argument_count) {
        return fail(6, "backend call argument count mismatch");
    }
    if (callee.frame.returns_void()) {
        if (execution_.byref_layout) {
            if (!program.linked || ins.dst != UINT32_MAX) {
                return fail(6, "backend void call mismatch");
            }
            if (!callee.bootstrap) {
                const auto count = function_.frame.register_count();
                if (ins.a < function_.frame.stack_begin() || ins.a > count || ins.b > count - ins.a) {
                    return fail(6, "backend call register mismatch");
                }
                const auto& bsig = execution_.byref_layout->functions[ins.target];
                const auto first = ins.a - function_.frame.stack_begin();
                for (uint32_t i = 1; i <= ins.b; ++i) {
                    if (bsig.wide(i) && first + (i - 1) >= function_.high_words())
                        return fail(6, "backend wide call register mismatch");
                }
            }
        } else if (!program.linked || !callee.bootstrap || ins.dst != UINT32_MAX) {
            return fail(6, "backend void call mismatch");
        }
    } else {
        // A scalar call consumes consecutive evaluation slots and replaces them
        // with its result at the same base, including for a zero-argument call.
        const auto count = function_.frame.register_count();
        if (ins.a < function_.frame.stack_begin() || ins.a >= count ||
            ins.b > count - ins.a || ins.dst != ins.a) {
            return fail(6, "backend call register mismatch");
        }
        if (!program.linked && ins.immediate != callee.method->token)
            return fail(6, "backend call target mismatch");
        if (execution_.byref_layout) {
            const auto& bsig = execution_.byref_layout->functions[ins.target];
            const auto first = ins.a - function_.frame.stack_begin();
            if (bsig.wide(0) && first >= function_.high_words())
                return fail(6, "backend wide call register mismatch");
            for (uint32_t i = 1; i <= ins.b; ++i) {
                if (bsig.wide(i) && first + (i - 1) >= function_.high_words())
                    return fail(6, "backend wide call register mismatch");
            }
        } else if (const auto signature = callee.wide_signature()) {
            const auto first = ins.a - function_.frame.stack_begin();
            for (uint32_t i = 0; i <= ins.b; ++i) {
                if (signature.wide(i) && first + (i ? i - 1 : 0) >= function_.high_words())
                    return fail(6, "backend wide call register mismatch");
            }
        }
    }
    site = {&ins, &callee};
    return 0;
}

int32_t Frame::call(uint32_t pc) noexcept {
    CallSite site{};
    if (const auto status = check_call(pc, site)) {
        return status;
    }
    const auto& ins = *site.instruction;
    if (site.callee->frame.returns_void()) {
        int32_t ignored = 0;
        return execution_.enter(ins.target, ins.b ? regs + ins.a : nullptr, ignored, this, &ins);
    }
    return execution_.enter(ins.target, regs + ins.a, regs[ins.dst], this, &ins);
}

int32_t Frame::prepare_direct(uint32_t pc, Entry compiled, int32_t (&storage)[inline_registers],
                              CallSite& site) {
    if (const auto status = check_call(pc, site)) {
        return status;
    }
    const auto& ins = *site.instruction;
    const auto& callee = *site.callee;
    const auto& options = execution_.options;
    const auto& program = execution_.program;
    // Only a single-image graph is eligible. In particular no .cctor or
    // linked state can be bypassed by an embedded machine-code edge.
    if (program.linked || callee.wide_signature() || !compiled || !options.select) {
        return fail(6, "invalid direct call");
    }
    if (depth_ >= options.max_depth || depth_ >= depth_limit) {
        return fail(7, "call depth limit");
    }
    if (callee.frame.register_count() + callee.high_words() > inline_registers) {
        return fail(7, "direct register limit");
    }
    if (options.select(user, program, ins.target) != compiled) {
        return fail(6, "direct call target mismatch");
    }
    std::copy_n(regs + ins.a, ins.b, storage);
    execution_.observe_call(*this, ins, callee);
    if (options.on_enter) {
        options.on_enter(user, *callee.method, depth_ + 1);
    }
    return 0;
}

int32_t Frame::field(const ir::Instruction& ins) noexcept {
    if (!initialization_ && function_.initializer != UINT32_MAX) {
        if (const auto status = execution_.initialize(*this, function_.initializer, false)) {
            return status;
        }
    }
    if (!initialization_ || ins.target >= initialization_->fields.size()) {
        return fail(5, "missing linked static field");
    }
    auto& slot = initialization_->fields[ins.target];
    if (ins.op == ir::Op::LoadStatic) {
        regs[ins.dst] = slot;
    } else if (ins.op == ir::Op::StoreStatic && function_.initializer_body) {
        slot = regs[ins.a];
    } else {
        return fail(5, "invalid linked static store");
    }
    return 0;
}

int32_t Frame::static_field(uint32_t pc) noexcept {
    const auto* layout = execution_.static_layout;
    auto* store = execution_.static_store;
    if (!layout || !store) {
        return fail(5, "missing static field state");
    }
    if (pc >= function_.code.size()) {
        return fail(6, "invalid backend static field site");
    }
    const auto& ins = function_.code[pc];
    if ((ins.op != Op::LoadStatic && ins.op != Op::StoreStatic) ||
        ins.il_offset != il_offset_ || ins.target >= layout->fields.size()) {
        return fail(6, "backend static field site mismatch");
    }
    const auto& field = layout->fields[ins.target];
    const auto& desc = layout->types[field.type_index];
    if (desc.module_cctor_type != UINT32_MAX) {
        if (const auto status = execution_.initialize_static(*this, desc.module_cctor_type, false)) {
            return status;
        }
    }
    if (desc.cctor_function != UINT32_MAX) {
        if (const auto status = execution_.initialize_static(*this, field.type_index, false)) {
            return status;
        }
    }
    auto* cell = store->cell(desc);
    const bool wide = is_paired_element(field.element_type);
    if (!cell || field.word_offset >= cell->fields.size() ||
        (wide && field.word_offset + 1 >= cell->fields.size())) {
        return fail(5, "missing static field storage");
    }
    if (ins.op == Op::LoadStatic) {
        if (ins.dst >= function_.frame.register_count() ||
            (wide && (ins.dst < function_.frame.stack_begin() ||
                      ins.dst - function_.frame.stack_begin() >= function_.high_words()))) {
            return fail(6, "invalid static load register");
        }
        regs[ins.dst] = cell->fields[field.word_offset];
        if (wide) {
            regs[ins.dst + function_.frame.stack_capacity] = cell->fields[field.word_offset + 1];
        }
    } else {
        if (ins.a >= function_.frame.register_count()) {
            return fail(6, "invalid static store register");
        }
        if (field.init_only &&
            (!function_.initializer_body || desc.cctor_function >= execution_.program.functions.size() ||
             &execution_.program.functions[desc.cctor_function] != &function_)) {
            return fail(5, "invalid static readonly store");
        }
        if (wide) {
            const auto hi = local_high_word(regs, function_.frame.stack_capacity, ins.a,
                                            static_cast<ir::Extension>(ins.b));
            cell->fields[field.word_offset] = regs[ins.a];
            cell->fields[field.word_offset + 1] = hi;
        } else if (const auto narrow = narrow_static_opcode(field.element_type)) {
            int32_t normalized = 0;
            if (const auto status = convert(*this, narrow, regs[ins.a], normalized)) {
                return status;
            }
            cell->fields[field.word_offset] = normalized;
        } else {
            cell->fields[field.word_offset] = regs[ins.a];
        }
    }
    return 0;
}

int32_t Frame::addr_local(uint32_t pc) noexcept {
    if (!execution_.byref_layout) {
        return fail(5, "missing byref state");
    }
    if (pc >= function_.code.size()) {
        return fail(6, "invalid backend byref local address site");
    }
    const auto& ins = function_.code[pc];
    if (ins.op != Op::LoadLocalAddr || ins.il_offset != il_offset_ ||
        ins.a >= function_.frame.stack_begin() || ins.dst >= function_.frame.register_count()) {
        return fail(6, "backend byref local address mismatch");
    }
    const auto elem = static_cast<uint8_t>(ins.target);
    const bool wide = is_paired_element(elem);
    const uint32_t reg_count = function_.frame.register_count();
    const uint32_t total_regs = reg_count + function_.high_words();
    if (wide) {
        if (ins.b < reg_count || ins.b >= total_regs) {
            return fail(6, "invalid byref paired high register");
        }
    } else if (ins.b != UINT32_MAX) {
        return fail(6, "invalid byref narrow high register");
    }
    if (ins.a < function_.frame.argument_count) {
        if (const auto narrow = narrow_static_opcode(elem)) {
            int32_t normalized = 0;
            if (const auto status = convert(*this, narrow, regs[ins.a], normalized)) {
                return status;
            }
            regs[ins.a] = normalized;
        }
    }
    const Execution::ByRefCell cell{
        Execution::ByRefCell::Kind::FrameSlot, elem, false, execution_.active_frame_id,
        regs, ins.a, ins.b, UINT32_MAX, 0
    };
    const int32_t handle = execution_.alloc_byref_cell(cell);
    if (!handle) {
        return fail(7, "byref cell limit");
    }
    regs[ins.dst] = handle;
    return 0;
}

int32_t Frame::addr_static(uint32_t pc) noexcept {
    const auto* layout = execution_.static_layout;
    auto* store = execution_.static_store;
    if (!execution_.byref_layout || !layout || !store) {
        return fail(5, "missing byref static field state");
    }
    if (pc >= function_.code.size()) {
        return fail(6, "invalid backend byref static address site");
    }
    const auto& ins = function_.code[pc];
    if (ins.op != Op::LoadStaticAddr || ins.il_offset != il_offset_ ||
        ins.target >= layout->fields.size() || ins.dst >= function_.frame.register_count()) {
        return fail(6, "backend byref static address mismatch");
    }
    const auto& field = layout->fields[ins.target];
    const auto& desc = layout->types[field.type_index];
    if (desc.module_cctor_type != UINT32_MAX) {
        if (const auto status = execution_.initialize_static(*this, desc.module_cctor_type, false)) {
            return status;
        }
    }
    if (desc.cctor_function != UINT32_MAX) {
        if (const auto status = execution_.initialize_static(*this, field.type_index, false)) {
            return status;
        }
    }
    auto* state = store->cell(desc);
    const bool wide = is_paired_element(field.element_type);
    if (!state || field.word_offset >= state->fields.size() ||
        (wide && field.word_offset + 1 >= state->fields.size())) {
        return fail(5, "missing static field storage");
    }
    const bool in_own_cctor = function_.initializer_body &&
        desc.cctor_function < execution_.program.functions.size() &&
        &execution_.program.functions[desc.cctor_function] == &function_;
    const bool read_only = (field.init_only && !in_own_cctor) || ins.b != 0;
    const Execution::ByRefCell cell{
        Execution::ByRefCell::Kind::StaticField, field.element_type, read_only,
        execution_.active_frame_id, nullptr, 0, UINT32_MAX, field.type_index, field.word_offset
    };
    const int32_t handle = execution_.alloc_byref_cell(cell);
    if (!handle) {
        return fail(7, "byref cell limit");
    }
    regs[ins.dst] = handle;
    return 0;
}

int32_t Frame::load_ind(uint32_t pc) noexcept {
    if (!execution_.byref_layout) {
        return fail(5, "missing byref state");
    }
    if (pc >= function_.code.size()) {
        return fail(6, "invalid backend load indirect site");
    }
    const auto& ins = function_.code[pc];
    if (ins.op != Op::LoadIndirect || ins.il_offset != il_offset_ ||
        ins.a >= function_.frame.register_count() || ins.dst >= function_.frame.register_count()) {
        return fail(6, "backend load indirect mismatch");
    }
    const int32_t handle = regs[ins.a];
    if (handle == 0) {
        return fail(6, "System.NullReferenceException");
    }
    if (handle < 0 || static_cast<size_t>(handle) > execution_.byref_cells.size()) {
        return fail(6, "invalid managed reference handle");
    }
    const auto& cell = execution_.byref_cells[static_cast<size_t>(handle - 1)];
    if (cell.kind == Execution::ByRefCell::Kind::Dead) {
        return fail(6, "dangling managed reference");
    }
    if (cell.element_type != static_cast<uint8_t>(ins.target)) {
        return fail(6, "managed reference element type mismatch");
    }
    const bool wide = is_paired_element(cell.element_type);
    int32_t low = 0;
    int32_t high = 0;
    if (cell.kind == Execution::ByRefCell::Kind::FrameSlot) {
        if (!cell.frame_regs || (wide && cell.high_reg == UINT32_MAX)) {
            return fail(6, "corrupt managed reference frame cell");
        }
        low = cell.frame_regs[cell.low_reg];
        if (wide) high = cell.frame_regs[cell.high_reg];
    } else {
        const auto* layout = execution_.static_layout;
        auto* store = execution_.static_store;
        if (!layout || !store || cell.static_type_index >= layout->types.size()) {
            return fail(5, "missing byref static storage");
        }
        auto* state = store->cell(layout->types[cell.static_type_index]);
        if (!state || cell.static_word_offset >= state->fields.size() ||
            (wide && cell.static_word_offset + 1 >= state->fields.size())) {
            return fail(5, "missing byref static storage");
        }
        low = state->fields[cell.static_word_offset];
        if (wide) high = state->fields[cell.static_word_offset + 1];
    }
    using metadata::ElementType;
    const auto elem = static_cast<ElementType>(cell.element_type);
    switch (ins.immediate) {
    case 0x46:
        if (elem != ElementType::I1) return fail(6, "ldind element mismatch");
        return convert(*this, 0x67, low, regs[ins.dst]);
    case 0x47:
        if (elem != ElementType::U1 && elem != ElementType::Boolean) return fail(6, "ldind element mismatch");
        return convert(*this, 0xd2, low, regs[ins.dst]);
    case 0x48:
        if (elem != ElementType::I2) return fail(6, "ldind element mismatch");
        return convert(*this, 0x68, low, regs[ins.dst]);
    case 0x49:
        if (elem != ElementType::U2 && elem != ElementType::Char) return fail(6, "ldind element mismatch");
        return convert(*this, 0xd1, low, regs[ins.dst]);
    case 0x4a: case 0x4b:
        if (elem != ElementType::I4 && elem != ElementType::U4) return fail(6, "ldind element mismatch");
        regs[ins.dst] = low;
        return 0;
    case 0x4e:
        if (elem != ElementType::R4) return fail(6, "ldind element mismatch");
        regs[ins.dst] = low;
        return 0;
    case 0x4c: case 0x4d: case 0x4f: {
        const bool ok = (ins.immediate == 0x4c && (elem == ElementType::I8 || elem == ElementType::U8)) ||
            (ins.immediate == 0x4d && (elem == ElementType::NativeInt || elem == ElementType::NativeUInt)) ||
            (ins.immediate == 0x4f && elem == ElementType::R8);
        if (!ok) return fail(6, "ldind element mismatch");
        if (ins.dst < function_.frame.stack_begin() ||
            ins.dst - function_.frame.stack_begin() >= function_.high_words()) {
            return fail(6, "invalid ldind paired register");
        }
        regs[ins.dst] = low;
        regs[ins.dst + function_.frame.stack_capacity] =
            (ins.immediate == 0x4d && sizeof(void*) == 4) ? 0 : high;
        return 0;
    }
    default:
        return fail(6, "invalid ldind opcode");
    }
}

int32_t Frame::store_ind(uint32_t pc) noexcept {
    if (!execution_.byref_layout) {
        return fail(5, "missing byref state");
    }
    if (pc >= function_.code.size()) {
        return fail(6, "invalid backend store indirect site");
    }
    const auto& ins = function_.code[pc];
    if (ins.op != Op::StoreIndirect || ins.il_offset != il_offset_ ||
        ins.a >= function_.frame.register_count() || ins.b >= function_.frame.register_count()) {
        return fail(6, "backend store indirect mismatch");
    }
    const int32_t handle = regs[ins.a];
    if (handle == 0) {
        return fail(6, "System.NullReferenceException");
    }
    if (handle < 0 || static_cast<size_t>(handle) > execution_.byref_cells.size()) {
        return fail(6, "invalid managed reference handle");
    }
    const auto& cell = execution_.byref_cells[static_cast<size_t>(handle - 1)];
    if (cell.kind == Execution::ByRefCell::Kind::Dead) {
        return fail(6, "dangling managed reference");
    }
    if (cell.read_only) {
        return fail(5, "invalid store through readonly byref");
    }
    if (cell.element_type != static_cast<uint8_t>(ins.target)) {
        return fail(6, "managed reference element type mismatch");
    }
    const bool wide = is_paired_element(cell.element_type);
    int32_t* dst_low = nullptr;
    int32_t* dst_high = nullptr;
    if (cell.kind == Execution::ByRefCell::Kind::FrameSlot) {
        if (!cell.frame_regs || (wide && cell.high_reg == UINT32_MAX)) {
            return fail(6, "corrupt managed reference frame cell");
        }
        dst_low = &cell.frame_regs[cell.low_reg];
        if (wide) dst_high = &cell.frame_regs[cell.high_reg];
    } else {
        const auto* layout = execution_.static_layout;
        auto* store = execution_.static_store;
        if (!layout || !store || cell.static_type_index >= layout->types.size()) {
            return fail(5, "missing byref static storage");
        }
        auto* state = store->cell(layout->types[cell.static_type_index]);
        if (!state || cell.static_word_offset >= state->fields.size() ||
            (wide && cell.static_word_offset + 1 >= state->fields.size())) {
            return fail(5, "missing byref static storage");
        }
        dst_low = &state->fields[cell.static_word_offset];
        if (wide) dst_high = &state->fields[cell.static_word_offset + 1];
    }
    using metadata::ElementType;
    const auto elem = static_cast<ElementType>(cell.element_type);
    switch (ins.immediate) {
    case 0x52: {
        if (elem != ElementType::I1 && elem != ElementType::U1 && elem != ElementType::Boolean)
            return fail(6, "stind element mismatch");
        int32_t normalized = 0;
        if (const auto status = convert(*this, narrow_static_opcode(cell.element_type), regs[ins.b], normalized)) {
            return status;
        }
        *dst_low = normalized;
        return 0;
    }
    case 0x53: {
        if (elem != ElementType::I2 && elem != ElementType::U2 && elem != ElementType::Char)
            return fail(6, "stind element mismatch");
        int32_t normalized = 0;
        if (const auto status = convert(*this, narrow_static_opcode(cell.element_type), regs[ins.b], normalized)) {
            return status;
        }
        *dst_low = normalized;
        return 0;
    }
    case 0x54:
        if (elem != ElementType::I4 && elem != ElementType::U4) return fail(6, "stind element mismatch");
        *dst_low = regs[ins.b];
        return 0;
    case 0x56:
        if (elem != ElementType::R4) return fail(6, "stind element mismatch");
        *dst_low = regs[ins.b];
        return 0;
    case 0x55: case 0x57: case 0xdf: {
        const bool ok = (ins.immediate == 0x55 && (elem == ElementType::I8 || elem == ElementType::U8)) ||
            (ins.immediate == 0xdf && (elem == ElementType::NativeInt || elem == ElementType::NativeUInt)) ||
            (ins.immediate == 0x57 && elem == ElementType::R8);
        if (!ok || !dst_high) return fail(6, "stind element mismatch");
        const auto hi = local_high_word(regs, function_.frame.stack_capacity, ins.b,
                                        static_cast<ir::Extension>(ins.dst));
        *dst_low = regs[ins.b];
        *dst_high = hi;
        return 0;
    }
    default:
        return fail(6, "invalid stind opcode");
    }
}

int32_t Frame::intrinsic(uint32_t pc) noexcept {
    if (pc >= function_.code.size()) {
        return fail(6, "invalid backend intrinsic site");
    }
    const auto& ins = function_.code[pc];
    if (ins.op != Op::Intrinsic || ins.il_offset != il_offset_) {
        return fail(6, "backend intrinsic site mismatch");
    }
    if (const auto poll = execution_.options.on_safepoint) {
        poll(user, *function_.method, ins, depth_);
    }
    int32_t output = 0;
    if (const auto* reason = ir::run_intrinsic(ins.immediate, regs + ins.a, output)) {
        return fail(6, reason);
    }
    regs[ins.dst] = output;
    return 0;
}

int32_t Frame::backedge(uint32_t pc) noexcept {
    const auto poll = execution_.options.on_safepoint;
    if (!poll) {
        return 0;
    }
    if (pc >= function_.code.size()) {
        return fail(6, "invalid backend backedge site");
    }
    const auto& ins = function_.code[pc];
    const bool taken_switch = ins.op == Op::Switch &&
        switch_target(function_, ins, static_cast<uint32_t>(regs[ins.a]), pc) <= pc;
    const bool direct = ins.op >= Op::Br && ins.op <= Op::BltUn && ins.target <= pc;
    if ((!taken_switch && !direct) || ins.il_offset != il_offset_) {
        return fail(6, "backend backedge site mismatch");
    }
    poll(user, *function_.method, ins, depth_);
    return 0;
}

int32_t Frame::fail(int32_t status, const char* static_reason) noexcept {
    auto& result = execution_.result;
    if (result.status == 0) {
        result = {status, 0, function_.method, il_offset_, static_reason, result.steps,
                  nullptr, false, function_.image};
    }
    return result.status;
}

static Result execute_checked(const ir::Program& program, const int32_t* args, uint32_t count,
                              const Options& options, Entry bound_root, const WideEntry* helpers = nullptr,
                              void (*on_interpret)(void*, uint32_t) noexcept = nullptr,
                              const ir::StaticLayout* static_layout = nullptr,
                              StaticStore* static_store = nullptr,
                              const ir::ByRefLayout* byref_layout = nullptr) noexcept {
    if (program.functions.empty() || !program.functions.front().method) {
        return {6, 0, nullptr, 0, "missing verified entry", 0};
    }
    const auto* method = program.functions.front().method;
    if (count != method->parameter_count || (count && !args)) {
        return {2, 0, method, 0, "invalid arguments", 0};
    }
    if ((static_layout != nullptr) != (static_store != nullptr)) {
        return {5, 0, method, 0, "missing static store", 0, nullptr, false, program.functions.front().image};
    }
    if (byref_layout && !static_layout) {
        return {5, 0, method, 0, "missing static layout for byref", 0, nullptr, false,
                program.functions.front().image};
    }
    if (static_layout && (!program.linked || !valid_static_layout(program, *static_layout))) {
        return {6, 0, method, 0, "inconsistent static layout", 0, nullptr, false, program.functions.front().image};
    }
    if (byref_layout && (!program.linked || !valid_byref_layout(program, *byref_layout))) {
        return {6, 0, method, 0, "inconsistent byref layout", 0, nullptr, false, program.functions.front().image};
    }
    // A bad descendant must not be discovered after its caller has already
    // entered managed code. AOT and interpretation consume the same frames.
    for (size_t i = 0; i < program.functions.size(); ++i) {
        const auto& function = program.functions[i];
        const bool helper_ok = function.integer_signature() ||
            (static_layout && (function.initializer_body || function.bootstrap)) ||
            (byref_layout && !byref_layout->functions[i].slots.empty());
        if (!program.owns_frame(i) ||
            !valid_activation(program, function, static_layout != nullptr, byref_layout != nullptr) ||
            (helpers && helpers[i] && (!i || function.image == program.functions.front().image || !helper_ok))) {
            return {6, 0, function.method, 0, "inconsistent verified frame", 0,
                    nullptr, false, function.image};
        }
    }
    Execution execution{program, options, {}, bound_root, helpers, on_interpret,
                        static_layout, static_store, byref_layout, {}, 0, 0};
    execution.enter(0, args, execution.result.value);
    return execution.result;
}

Result execute(const ir::Program& program, const int32_t* args, uint32_t count,
               const Options& options) noexcept {
    return execute_checked(program, args, count, options, nullptr);
}

Result execute(const ir::Program& program, const ir::StaticLayout& layout, StaticStore& store,
               const int32_t* args, uint32_t count, const Options& options) noexcept {
    if (!program.linked || options.select) {
        return {6, 0, nullptr, 0, "invalid static graph execution", 0};
    }
    return execute_checked(program, args, count, options, nullptr, nullptr, nullptr, &layout, &store);
}

Result execute(const ir::Program& program, const ir::StaticLayout& static_layout,
               const ir::ByRefLayout& byref_layout, StaticStore& store,
               const int32_t* args, uint32_t count, const Options& options) noexcept {
    if (!program.linked || options.select) {
        return {6, 0, nullptr, 0, "invalid byref graph execution", 0};
    }
    return execute_checked(program, args, count, options, nullptr, nullptr, nullptr,
                           &static_layout, &store, &byref_layout);
}

Result WideDispatch::execute(const ir::Program& program, const int32_t* args, uint32_t count,
                             const Options& options, Entry root) noexcept {
    if (!program.linked || options.select)
        return {6, 0, nullptr, 0, "invalid wide bridge selection", 0};
    return execute_checked(program, args, count, options, root);
}

Result WideDispatch::execute(const ir::Program& program, const int32_t* args, uint32_t count,
                             const Options& options, Entry root, const std::vector<WideEntry>& helpers,
                             void (*on_interpret)(void*, uint32_t) noexcept,
                             const ir::StaticLayout* layout, StaticStore* store,
                             const ir::ByRefLayout* byref_layout) noexcept {
    if (!program.linked || options.select || helpers.size() != program.functions.size())
        return {6, 0, nullptr, 0, "invalid wide helper selection", 0};
    return execute_checked(program, args, count, options, root, helpers.data(), on_interpret,
                           layout, store, byref_layout);
}

}  // namespace novaclr::interp
