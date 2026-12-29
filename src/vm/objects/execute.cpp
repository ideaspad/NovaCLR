#include "vm/objects/execute.h"

#include "interp/arithmetic.h"
#include "interp/execute.h"
#include "ir/program.h"
#include "metadata/pe.h"
#include "metadata/tables.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <new>
#include <set>
#include <vector>

namespace novaclr::vm::objects {
namespace {

namespace net = bcl::net10;
constexpr uint32_t type_def = 2;
constexpr uint32_t method_def = 6;
constexpr uint32_t member_ref = 10;
constexpr uint32_t max_registers = 64;
constexpr uint32_t max_args = 8;
constexpr uint32_t first_temp = 2;  // r0/r1 hold incoming arguments, including this.
constexpr uint32_t i32 = 0;  // Other register types are nonzero TypeDef tokens.

enum class Op {
    Move, Constant, New, Base, Instance, Scalar, Load, Store, Return
};

// Straight-line, typed register IR. Calls read consecutive registers starting
// at reg and overwrite the first one on non-void return. token is module-local.
struct Instruction {
    Op op;
    uint32_t il_offset;
    uint32_t reg;
    uint32_t operand;
    uint32_t token;
};

struct Function {
    std::vector<Instruction> code;
    bool returns_i32 = false;
    bool ready = false;
};

struct Plan {
    std::map<uint32_t, Function> functions;
    std::map<uint32_t, net::TypeLayout> layouts;
    std::map<uint32_t, ir::Program> scalars;
};

class Verifier {
public:
    Verifier(const net::CoreLib& core, const metadata::Image& image, Plan& plan)
        : core_(core), image_(image), tables_(metadata::PeView(image.bytes)), plan_(plan) {}

    void verify(uint32_t entry_token);

private:
    const net::CoreLib& core_;
    const metadata::Image& image_;
    metadata::Tables tables_;
    Plan& plan_;
    std::set<uint32_t> initializers_;
    uint32_t current_ = 0;
    uint32_t il_ = 0;

    void require(bool ok, const char* reason, int32_t status = 3) const {
        if (!ok) {
            throw ir::Error{status, current_, il_, reason};
        }
    }

    const metadata::Method& method(uint32_t token) const {
        const uint32_t rid = token & 0xffffffu;
        require((token >> 24) == method_def && rid != 0 && rid <= image_.methods.size(),
                "invalid MethodDef");
        return image_.methods[rid - 1];
    }

    // MethodList is monotonic. Empty types can share the next type's first RID.
    uint32_t owner(uint32_t token) const {
        const uint32_t rid = token & 0xffffffu;
        uint32_t lo = 1;
        uint32_t hi = tables_.count(type_def) + 1;
        while (lo + 1 < hi) {
            const uint32_t mid = lo + (hi - lo) / 2;
            if (tables_.get(type_def, mid, 5) <= rid) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        return (type_def << 24) | lo;
    }

    void bind_class(uint32_t type) {
        auto slot = plan_.layouts.try_emplace(type);
        if (slot.second) {
            require(net::load_class(core_, image_, type, slot.first->second) == net::Error::None,
                    "unsupported class layout or initializer", 5);
        }
    }

    void bind_base(uint32_t token) const {
        const uint32_t rid = token & 0xffffffu;
        require(rid != 0 && rid <= tables_.count(member_ref), "invalid MemberRef");
        const uint32_t parent = tables_.get(member_ref, rid, 0);
        const auto signature = tables_.blob(tables_.get(member_ref, rid, 2));
        const auto& bytes = image_.bytes;
        require((parent & 7) == 1 && net::is_object_ref(tables_, parent >> 3, bytes) &&
                tables_.string(tables_.get(member_ref, rid, 1)) == ".ctor" &&
                signature.size == 3 && bytes[signature.offset] == 0x20 &&
                bytes[signature.offset + 1] == 0 && bytes[signature.offset + 2] == 1 &&
                core_.has_binding("System.Object", ".ctor", "200001"),
                "missing System.Object constructor binding", 5);
    }

    uint32_t field_offset(uint32_t type, uint32_t token) const {
        for (const auto& field : plan_.layouts.at(type).fields) {
            if (field.token == token) {
                require(field.signature_hex == "0608", "only i32 fields supported", 5);
                return field.offset_bytes;
            }
        }
        throw ir::Error{3, current_, il_, "field outside receiver type"};
    }

    void compile(const metadata::Method& fn, bool entry, uint32_t depth);
};

void Verifier::verify(uint32_t entry_token) {
    current_ = entry_token;
    const auto& entry = method(entry_token);
    require(entry.supported && entry.signature == "i32(i32)", "expected static i32(i32)", 5);
    for (const auto& candidate : image_.methods) {
        if (candidate.name == ".cctor") {
            initializers_.insert(owner(candidate.token));
        }
    }
    require(!initializers_.count(0x02000001u) && !initializers_.count(owner(entry_token)),
            "module or entry type initializer unsupported", 5);
    compile(entry, true, 1);
}

void Verifier::compile(const metadata::Method& fn, bool entry, uint32_t depth) {
    require(depth < interp::depth_limit, "object call depth limit", 7);
    auto slot = plan_.functions.try_emplace(fn.token);
    Function& out = slot.first->second;
    if (!slot.second) {
        require(out.ready, "recursive object calls unsupported", 5);
        return;
    }
    const uint32_t caller = current_;
    const uint32_t caller_il = il_;
    current_ = fn.token;
    il_ = 0;
    require(plan_.functions.size() <= 128 && fn.il_size <= 4096, "object verification limit", 7);
    require(fn.il_size && !fn.has_sections && !fn.local_count && !(fn.impl_flags & 0x27u),
            "unsupported object method body", 5);

    const uint32_t type = owner(fn.token);
    const bool constructor = fn.name == ".ctor";
    bool initialized = !constructor;
    if (entry) {
        out.returns_i32 = true;
    } else {
        bind_class(type);
        const uint8_t* sig = image_.bytes.data() + fn.signature_offset;
        require((fn.flags & 0x50u) == 0 && fn.calling_convention == 0x20 &&
                ((fn.signature_size == 3 && sig[1] == 0 && (sig[2] == 1 || sig[2] == 8)) ||
                 (fn.signature_size == 4 && sig[1] == 1 && sig[2] == 1 && sig[3] == 8)),
                "unsupported instance method", 5);
        out.returns_i32 = sig[2] == 8;
        if (constructor) {
            require(!out.returns_i32 && fn.parameter_count == 0 && (fn.flags & 0x1800) == 0x1800,
                    "invalid default constructor");
        }
    }

    std::array<uint32_t, max_registers> types{};
    types[0] = entry ? i32 : type;
    uint32_t top = first_temp;
    auto push = [&](uint32_t kind) {
        require(top - first_temp < fn.max_stack, "maxstack exceeded");
        require(top < max_registers, "object register limit", 7);
        types[top++] = kind;
    };
    auto pop = [&](uint32_t kind) {
        require(top > first_temp && types[top - 1] == kind, "incorrect operand type or stack height");
        --top;
    };
    auto emit = [&](Op op, uint32_t operand = 0, uint32_t token = 0) {
        out.code.push_back({op, il_, top, operand, token});
    };

    const metadata::ByteReader il(image_.bytes, {fn.il_offset, fn.il_size});
    uint32_t pc = 0;
    while (pc < fn.il_size) {
        il_ = pc;
        const uint8_t op = il.read8(fn.il_offset + pc++);
        if (!initialized) {
            require((top == first_temp && op == 0x02) || (top == first_temp + 1 && op == 0x28),
                    "use of uninitialized this");
        }
        if (op == 0x02 || op == 0x03 || op == 0x25) {  // ldarg.0/1, dup
            const uint32_t src = op == 0x25 ? top - 1 : op - 2u;
            require(op == 0x25 ? top > first_temp : src < fn.parameter_count + (entry ? 0u : 1u),
                    "invalid argument or dup");
            emit(Op::Move, src);
            push(types[src]);
        } else if (op >= 0x15 && op <= 0x1f) {
            uint32_t value = op - 0x16u;
            if (op == 0x1f) {
                require(pc < fn.il_size, "truncated ldc.i4.s");
                const uint32_t byte = il.read8(fn.il_offset + pc++);
                value = byte < 128 ? byte : byte | 0xffffff00u;
            }
            emit(Op::Constant, value);
            push(i32);
        } else if (op == 0x2a) {
            if (out.returns_i32) {
                pop(i32);
            }
            require(initialized && top == first_temp && pc == fn.il_size, "invalid return");
            emit(Op::Return);
            out.ready = true;
        } else {
            require(op == 0x73 || op == 0x6f || op == 0x28 || op == 0x7b || op == 0x7d,
                    "unsupported object opcode", 5);
            require(fn.il_size - pc >= 4, "truncated object token");
            const uint32_t token = il.read32(fn.il_offset + pc);
            pc += 4;
            if (op == 0x7b || op == 0x7d) {  // ldfld/stfld
                require(!entry, "direct field access outside declaring type", 5);
                if (op == 0x7d) {
                    pop(i32);
                }
                pop(type);
                emit(op == 0x7d ? Op::Store : Op::Load, field_offset(type, token), token);
                if (op == 0x7b) {
                    push(i32);
                }
            } else if (op == 0x28 && !initialized) {
                require((token >> 24) == member_ref, "expected base constructor");
                bind_base(token);
                pop(type);
                emit(Op::Base, 0, token);
                initialized = true;
            } else {
                const auto& target = method(token);
                const uint32_t declaring = owner(token);
                require(type == declaring || (target.flags & 7) == 6,
                        "unsupported cross-type method access", 5);
                if (op == 0x28) {
                    require(target.supported && target.parameter_count <= max_args,
                            "expected static scalar call", 5);
                    auto scalar = plan_.scalars.try_emplace(token);
                    if (scalar.second) {
                        require(plan_.scalars.size() <= 32, "scalar target limit", 7);
                        scalar.first->second = ir::compile(image_, target);
                        for (const auto& callee : scalar.first->second.functions) {
                            require(!initializers_.count(owner(callee.method->token)),
                                    "scalar type initializer unsupported", 5);
                        }
                    }
                    for (uint32_t i = 0; i < target.parameter_count; ++i) {
                        pop(i32);
                    }
                    emit(Op::Scalar, target.parameter_count, token);
                    push(i32);
                } else {
                    require((op == 0x73) == (target.name == ".ctor"), "invalid constructor call");
                    compile(target, false, depth + 1);
                    if (op == 0x73) {
                        emit(Op::New, declaring, token);
                        push(declaring);
                    } else {
                        if (target.parameter_count != 0) {
                            pop(i32);
                        }
                        pop(declaring);
                        emit(Op::Instance, target.parameter_count, token);
                        if (plan_.functions.at(token).returns_i32) {
                            push(i32);
                        }
                    }
                }
            }
        }
    }
    require(out.ready, "missing object return");
    current_ = caller;
    il_ = caller_il;
}

struct Execution {
    const Plan& plan;
    gc::Heap& heap;
    uint64_t budget;
    bool collect_at_calls;
    Result& result;

    int32_t run(uint32_t token, gc::Ref receiver, int32_t argument, uint32_t depth) {
        const auto& fn = plan.functions.at(token);
        if (depth >= interp::depth_limit) {
            throw ir::Error{7, token, 0, "object call depth limit"};
        }

        // A register holds either an integer or a reference. Clear consumed
        // receivers before another safepoint, and retain this for the frame.
        std::array<int32_t, max_registers> values{};
        std::array<gc::Ref, max_registers> refs{};
        gc::Frame frame(heap, max_registers, token, token);
        const auto root = [&](uint32_t reg, gc::Ref ref) {
            if (!frame.set(reg, ref)) {
                throw ir::Error{6, token, result.il_offset, "invalid frame root"};
            }
            refs[reg] = ref;
        };
        root(0, receiver);
        values[receiver ? 1 : 0] = argument;

        for (const auto& ins : fn.code) {
            result.token = token;
            result.il_offset = ins.il_offset;
            if (result.steps >= budget) {
                throw ir::Error{7, token, ins.il_offset, "instruction budget exhausted"};
            }
            ++result.steps;
            const uint32_t reg = ins.reg;
            const uint32_t arg = ins.operand;
            const auto safepoint = [&]() {
                if (collect_at_calls && !heap.collect()) {
                    throw ir::Error{6, token, ins.il_offset, "collection rejected"};
                }
            };
            switch (ins.op) {
            case Op::Move:
                values[reg] = values[arg];
                root(reg, refs[arg]);
                break;
            case Op::Constant:
                values[reg] = interp::signed_bits(arg);
                break;
            case Op::New: {
                const auto& layout = plan.layouts.at(arg);
                const auto object = heap.allocate(layout.size_bytes, layout.reference_offsets);
                if (!object) {
                    throw ir::Error{7, token, ins.il_offset, "object allocation failed"};
                }
                ++result.allocations;
                root(reg, object);
                safepoint();
                run(ins.token, object, 0, depth + 1);
                break;
            }
            case Op::Base:
                // Pinned System.Object::.ctor is a single ret. Binding and
                // receiver initialization order were checked before allocation.
                safepoint();
                if (refs[reg] != receiver || !heap.alive(receiver)) {
                    throw ir::Error{6, token, ins.il_offset, "invalid base receiver"};
                }
                ++result.base_calls;
                root(reg, 0);
                break;
            case Op::Instance:
                safepoint();
                if (!heap.alive(refs[reg])) {
                    throw ir::Error{6, token, ins.il_offset, "invalid callvirt receiver"};
                }
                values[reg] = run(ins.token, refs[reg], arg ? values[reg + 1] : 0, depth + 1);
                root(reg, 0);
                break;
            case Op::Scalar: {
                safepoint();
                ++result.scalar_calls;
                interp::Options options;
                options.budget = budget - result.steps;
                options.max_depth = interp::depth_limit - depth;
                const auto sub = interp::execute(plan.scalars.at(ins.token), values.data() + reg, arg, options);
                result.steps += sub.steps;
                if (sub.status != 0) {
                    throw ir::Error{sub.status, sub.method ? sub.method->token : ins.token,
                                    sub.il_offset, sub.reason};
                }
                values[reg] = sub.value;
                break;
            }
            case Op::Store:
                if (!heap.write_i32(refs[reg], arg, values[reg + 1])) {
                    throw ir::Error{6, token, ins.il_offset, "field write failed"};
                }
                ++result.stores;
                root(reg, 0);
                break;
            case Op::Load:
                if (!heap.read_i32(refs[reg], arg, values[reg])) {
                    throw ir::Error{6, token, ins.il_offset, "field read failed"};
                }
                ++result.loads;
                root(reg, 0);
                break;
            case Op::Return:
                return fn.returns_i32 ? values[reg] : 0;
            }
        }
        throw ir::Error{6, token, 0, "invalid object plan"};
    }
};

}  // namespace

Result execute(const net::CoreLib& core, gc::Heap& heap, const metadata::Image& image,
               uint32_t entry_token, int32_t argument, uint64_t budget, bool collect_at_calls) {
    Result result;
    result.token = entry_token;
    if (!core.active()) {
        result.status = 5;
        result.reason = "inactive CoreLib";
        return result;
    }
    try {
        Plan plan;
        Verifier(core, image, plan).verify(entry_token);
        Execution execution{plan, heap, budget, collect_at_calls, result};
        result.value = execution.run(entry_token, 0, argument, 1);
    } catch (const ir::Error& error) {
        result.status = error.status;
        result.token = error.token;
        result.il_offset = error.il_offset;
        result.reason = error.reason;
    } catch (const std::bad_alloc&) {
        result.status = 7;
        result.reason = "object allocation limit";
    }
    return result;
}

}  // namespace novaclr::vm::objects
