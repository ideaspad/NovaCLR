#include "interp/execute.h"

#include "interp/arithmetic.h"
#include "interp/intrinsic.h"
#include "interp/wide.h"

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
bool valid_activation(const ir::Program& program, const ir::Function& function) noexcept {
    if (!ir::is_valid_frame(function)) {
        return false;
    }
    const auto& root = program.functions.front();
    if (function.wide_signature() && (&function == &root ||
        (program.linked && (function.image == root.image || function.initializer != UINT32_MAX ||
                            function.module_initializer != UINT32_MAX)))) return false;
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
    return (&root != &function || !function.frame.returns_void()) &&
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

int32_t interpret(Frame& frame, const ir::Function& function, int32_t& high) noexcept {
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
            if (const auto status = frame.field(ins)) {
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
    const ir::Program& program;
    const Options& options;
    Result result;
    Entry bound_root = nullptr;
    const WideEntry* bound_helpers = nullptr;
    void (*on_interpret)(void*, uint32_t) noexcept = nullptr;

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
        const auto signature = function.wide_signature();
        if (function.frame.argument_count != 0) {
            std::copy_n(args, function.frame.argument_count, frame.regs);
            if (signature) {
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
                code = interpret(frame, function, high);
            }
            const auto status = frame.complete(code, output);
            // Both backends cross this boundary. A fault must not publish
            // either half of a result, even to a generated caller.
            if (!status && signature.wide(0))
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
        if (!program.linked || !callee.bootstrap || ins.dst != UINT32_MAX) {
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
        if (const auto signature = callee.wide_signature()) {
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
        return execution_.enter(ins.target, nullptr, ignored, this, &ins);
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
                              void (*on_interpret)(void*, uint32_t) noexcept = nullptr) noexcept {
    if (program.functions.empty() || !program.functions.front().method) {
        return {6, 0, nullptr, 0, "missing verified entry", 0};
    }
    const auto* method = program.functions.front().method;
    if (count != method->parameter_count || (count && !args)) {
        return {2, 0, method, 0, "invalid arguments", 0};
    }
    // A bad descendant must not be discovered after its caller has already
    // entered managed code. AOT and interpretation consume the same frames.
    for (size_t i = 0; i < program.functions.size(); ++i) {
        const auto& function = program.functions[i];
        if (!program.owns_frame(i) || !valid_activation(program, function) ||
            (helpers && helpers[i] && (!i || function.image == program.functions.front().image ||
                                       !function.integer_signature()))) {
            return {6, 0, function.method, 0, "inconsistent verified frame", 0,
                    nullptr, false, function.image};
        }
    }
    Execution execution{program, options, {}, bound_root, helpers, on_interpret};
    execution.enter(0, args, execution.result.value);
    return execution.result;
}

Result execute(const ir::Program& program, const int32_t* args, uint32_t count,
               const Options& options) noexcept {
    return execute_checked(program, args, count, options, nullptr);
}

Result WideDispatch::execute(const ir::Program& program, const int32_t* args, uint32_t count,
                             const Options& options, Entry root) noexcept {
    if (!program.linked || options.select)
        return {6, 0, nullptr, 0, "invalid wide bridge selection", 0};
    return execute_checked(program, args, count, options, root);
}

Result WideDispatch::execute(const ir::Program& program, const int32_t* args, uint32_t count,
                             const Options& options, Entry root, const std::vector<WideEntry>& helpers,
                             void (*on_interpret)(void*, uint32_t) noexcept) noexcept {
    if (!program.linked || options.select || helpers.size() != program.functions.size())
        return {6, 0, nullptr, 0, "invalid wide helper selection", 0};
    return execute_checked(program, args, count, options, root, helpers.data(), on_interpret);
}

}  // namespace novaclr::interp
