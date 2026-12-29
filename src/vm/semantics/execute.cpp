#include "execute.h"

#include "vm/semantics/binding.h"
#include "vm/semantics/plan.h"
#include "vm/semantics/span.h"
#include "interp/arithmetic.h"
#include "metadata/pe.h"

#include <array>
#include <cstddef>
#include <map>
#include <new>
#include <optional>
#include <set>
#include <string_view>

namespace novaclr::vm::semantics {
namespace {

using bcl::net10::CoreLib;

struct ManagedFailure {
    Fault kind;
    uint32_t token;
    uint32_t il_offset;
};

const char* fault_name(Fault fault) {
    switch (fault) {
    case Fault::Bounds: return "System.IndexOutOfRangeException";
    case Fault::Overflow: return "System.OverflowException";
    case Fault::Null: return "System.NullReferenceException";
    }
    return "unknown exception";
}

class Verifier {
public:
    Verifier(const CoreLib& core, const metadata::Image& image, Plan& plan, bool has_fields)
        : core_(core), image_(image), plan_(plan), bindings_(image), has_fields_(has_fields) {}

    const Function& compile(uint32_t token, uint32_t depth = 1);

private:
    const CoreLib& core_;
    const metadata::Image& image_;
    Plan& plan_;
    Bindings bindings_;
    bool has_fields_;

    bool static_i32(uint32_t method_token, uint32_t field_token) const {
        const auto& tables = bindings_.tables();
        const auto field = field_token & 0xffffffu;
        if (field_token >> 24 != 4 || !field || field > tables.count(4)) {
            return false;
        }
        // Only same-type fields. bind_method already excluded initializers.
        uint32_t lo = 1;
        uint32_t hi = tables.count(2) + 1;
        while (lo + 1 < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (tables.get(2, mid, 5) <= (method_token & 0xffffffu)) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        if (field < tables.get(2, lo, 4) || (lo < tables.count(2) && field >= tables.get(2, lo + 1, 4))) {
            return false;
        }
        const auto flags = tables.get(4, field, 0);
        const auto signature = tables.blob(tables.get(4, field, 2));
        return (flags & ~7u) == 0x10 && signature.size == 2 &&
               image_.bytes[signature.offset] == 6 && image_.bytes[signature.offset + 1] == 8;
    }

    void bind_regions(const metadata::Method& fn, Function& result) const {
        const std::size_t end = fn.body_offset + fn.body_size;
        const std::size_t start = (fn.il_offset + fn.il_size + 3) & ~std::size_t{3};
        if (start >= end || end > image_.bytes.size()) {
            throw ir::Error{3, fn.token, 0, "invalid EH section"};
        }
        const auto status = result.regions.decode(image_.bytes.data() + start, end - start,
                                                   static_cast<uint32_t>(fn.il_size));
        if (status != RegionStatus::Ok) {
            throw ir::Error{status == RegionStatus::Unsupported ? 5 : 3, fn.token, 0, "invalid EH clauses"};
        }
        for (const auto& clause : result.regions.clauses()) {
            for (const auto& other : result.regions.clauses()) {
                if (other.handler.contains(clause.guarded.begin)) {
                    throw ir::Error{5, fn.token, clause.guarded.begin, "try in handler"};
                }
            }
            const uint32_t token = clause.catch_token;
            if (!token) {
                continue;
            }
            for (const auto kind : {Fault::Bounds, Fault::Overflow, Fault::Null}) {
                const auto name = std::string_view(fault_name(kind)).substr(7);
                if (token >> 24 == 1 && bcl::net10::is_runtime_ref(
                        bindings_.tables(), token & 0xffffffu, image_.bytes, "System", name)) {
                    result.catch_types.emplace(token, kind);
                }
            }
            if (!result.catch_types.count(token)) {
                throw ir::Error{5, fn.token, clause.handler.begin, "unsupported catch type"};
            }
        }
    }

    const metadata::Method& method(uint32_t token) const {
        const auto row = token & 0xffffffu;
        if (token >> 24 != 6 || !row || row > image_.methods.size()) {
            throw ir::Error{3, token, 0, "invalid MethodDef"};
        }
        return image_.methods[row - 1];
    }
};

const Function& Verifier::compile(uint32_t token, uint32_t depth) {
    const auto& fn = method(token);
    uint32_t offset = 0;
    const auto require = [&](bool ok, const char* message, int32_t status = 3) {
        if (!ok) {
            throw ir::Error{status, token, offset, message};
        }
    };
    require(depth <= interp::depth_limit, "call depth limit", 7);
    const auto slot = plan_.try_emplace(token);
    auto& result = slot.first->second;
    if (!slot.second) {
        require(!result.code.empty() && result.code.back().op == Op::Return,
                "recursive call", 5);
        return result;
    }
    require(plan_.size() <= 128 && fn.parameter_count <= max_arguments && fn.il_size <= 4096,
            "verification limit", 7);
    require(fn.il_size && !(fn.impl_flags & 0x27u) &&
            (!fn.local_signature || (fn.locals_i32 && fn.init_locals && fn.local_count <= max_arguments)),
            "unsupported method body", 5);
    std::vector<Parameter> signature;
    require(bindings_.bind_method(fn, signature) && signature.size() == fn.parameter_count,
            "incompatible method signature or type", 5);
    if (fn.has_sections) {
        bind_regions(fn, result);
    }
    for (const auto parameter : signature) {
        switch (parameter) {
        case Parameter::I32: result.arguments.push_back(Kind::Int); break;
        case Parameter::I32Array: result.arguments.push_back(Kind::Array); break;
        case Parameter::ReadOnlyI32Span: result.arguments.push_back(Kind::Span); break;
        }
    }
    const metadata::ByteReader il(image_.bytes, {fn.il_offset, fn.il_size});
    std::array<Kind, max_registers> types{};
    uint32_t top = fn.parameter_count;
    const auto push = [&](Kind type) {
        require(top - fn.parameter_count < fn.max_stack, "maxstack exceeded");
        require(top < max_registers, "register limit", 7);
        types[top++] = type;
    };
    const auto pop = [&](Kind type) {
        require(top > fn.parameter_count && types[top - 1] == type, "operand type or height");
        --top;
    };
    const auto emit = [&](Op op, uint32_t operand = 0) {
        result.code.push_back({op, offset, top, operand});
    };

    uint32_t pc = 0;
    const auto byte = [&]() {
        require(pc < fn.il_size, "truncated operand");
        return il.read8(fn.il_offset + pc++);
    };
    const auto word = [&]() {
        require(fn.il_size - pc >= 4, "truncated token or integer");
        const auto value = il.read32(fn.il_offset + pc);
        pc += 4;
        return value;
    };
    std::set<uint32_t> resumes;
    bool terminated = false;
    while (pc < fn.il_size) {
        offset = pc;
        const auto op = byte();
        const Clause* handler = nullptr;
        bool guarded = false;
        if (fn.has_sections) {
            result.targets.emplace(offset, result.code.size());
            for (const auto& region : result.regions.clauses()) {
                if (region.handler.contains(offset)) {
                    handler = &region;
                }
                if (region.guarded.begin == offset || region.guarded.end == offset ||
                    region.handler.end == offset) {
                    require(top == fn.parameter_count, "nonempty EH boundary");
                }
                guarded |= region.guarded.contains(offset);
            }
        }
        if (handler && handler->handler.begin == offset) {
            require(terminated && top == fn.parameter_count, "fallthrough into handler");
            if (handler->catch_token) {
                require(op == 0x26, "catch must discard its exception", 5);
                push(Kind::Exception);
            }
        } else if (terminated) {
            require(resumes.count(offset) != 0, "unreachable block");
        }
        if (resumes.count(offset)) {
            require(!handler && !guarded && top == fn.parameter_count, "invalid leave target");
        }
        terminated = false;
        if ((op >= 2 && op <= 5) || op == 0x0e || op == 0x0f) {
            const uint32_t index = op <= 5 ? op - 2u : byte();
            require(index < fn.parameter_count, "invalid argument");
            const auto kind = result.arguments[index];
            // Read-only receiver only. No starg, mutable method, escape or
            // write through ldarga is admitted, so its value remains stable.
            require(op != 0x0f || kind == Kind::Span, "unsupported ldarga", 5);
            emit(Op::Move, index);
            push(op == 0x0f ? Kind::SpanAddress : kind);
        } else if (op >= 6 && op <= 0x0d) {
            const uint32_t local = (op - 6u) % 4;
            require(local < fn.local_count, "invalid local");
            if (op < 0x0a) {
                emit(Op::LoadLocal, local);
                push(Kind::Int);
            } else {
                pop(Kind::Int);
                emit(Op::StoreLocal, local);
            }
        } else if (op == 0x14) {
            emit(Op::Null);
            push(Kind::Array);
        } else if (op >= 0x15 && op <= 0x20) {
            uint32_t value = op - 0x16u;
            if (op == 0x1f) {
                value = byte();
                if (value >= 128) {
                    value |= 0xffffff00u;
                }
            } else if (op == 0x20) {
                value = word();
            }
            emit(Op::Constant, value);
            push(Kind::Int);
        } else if (op == 0x25) {
            require(top > fn.parameter_count, "dup on empty stack");
            emit(Op::Move, top - 1);
            push(types[top - 1]);
        } else if (op == 0x26) {
            pop(Kind::Exception);
            emit(Op::Pop);
        } else if (op == 0x58 || op == 0x5a) {
            pop(Kind::Int);
            pop(Kind::Int);
            emit(op == 0x58 ? Op::Add : Op::Multiply);
            push(Kind::Int);
        } else if (op == 0x7e || op == 0x80) {
            const auto field = word();
            require(has_fields_ && static_i32(token, field), "missing or unsupported static field", 5);
            if (op == 0x7e) {
                emit(Op::LoadStatic, field);
                push(Kind::Int);
            } else {
                pop(Kind::Int);
                emit(Op::StoreStatic, field);
            }
        } else if (op == 0x8d) {
            require(bindings_.is_i32(word()), "unsupported array element", 5);
            pop(Kind::Int);
            emit(Op::NewArray);
            push(Kind::Array);
        } else if (op == 0x9e) {
            pop(Kind::Int);
            pop(Kind::Int);
            pop(Kind::Array);
            emit(Op::Store);
        } else if (op == 0x28) {
            const auto target = word();
            if (target >> 24 == 6) {
                const auto& callee = method(target);
                require(fn.type == callee.type || (callee.flags & 7) == 6,
                        "unsupported member access", 5);
                const auto& args = compile(target, depth + 1).arguments;
                for (auto it = args.rbegin(); it != args.rend(); ++it) {
                    pop(*it);
                }
                emit(Op::Call, target);
                push(Kind::Int);
            } else {
                Intrinsic intrinsic{};
                require(bindings_.bind_intrinsic(target, intrinsic), "unbound span member", 5);
                if (intrinsic == Intrinsic::ArrayToSpan) {
                    require(core_.has_span_conversion(), "missing CoreLib conversion", 5);
                    pop(Kind::Array);
                    emit(Op::Convert);
                    push(Kind::Span);
                } else {
                    require(intrinsic == Intrinsic::SpanItem && core_.has_span_indexer(),
                            "missing CoreLib indexer", 5);
                    pop(Kind::Int);
                    pop(Kind::SpanAddress);
                    emit(Op::Item);
                    push(Kind::Element);
                }
            }
        } else if (op == 0x4a) {
            pop(Kind::Element);
            emit(Op::Load);
            push(Kind::Int);
        } else if (op == 0xdd || op == 0xde) {
            const uint32_t delta = op == 0xde ? byte() : word();
            require((guarded || handler) && (!handler || handler->catch_token) &&
                    top == fn.parameter_count, "invalid leave");
            require((op != 0xde || delta < 128) && delta < fn.il_size - pc,
                    "expected forward leave");
            const auto target = pc + delta;
            resumes.insert(target);
            emit(Op::Leave, target);
            terminated = true;
        } else if (op == 0xdc) {
            require(handler && !handler->catch_token && handler->handler.end == pc &&
                    top == fn.parameter_count, "invalid endfinally");
            emit(Op::EndFinally);
            terminated = true;
        } else if (op == 0x2a) {
            pop(Kind::Int);
            require(!handler && !guarded && top == fn.parameter_count && pc == fn.il_size,
                    "invalid return");
            const auto aligned = [&](uint32_t pos) { return result.targets.count(pos) != 0; };
            for (const auto& clause : result.regions.clauses()) {
                require(aligned(clause.guarded.begin) && aligned(clause.guarded.end) &&
                        aligned(clause.handler.begin) && aligned(clause.handler.end),
                        "EH boundary inside instruction");
            }
            for (const auto resume : resumes) {
                require(aligned(resume), "leave inside instruction");
            }
            emit(Op::Return);
            return result;
        } else {
            throw ir::Error{5, token, offset, "unsupported array operation"};
        }
        if (handler && handler->handler.end == pc) {
            require(terminated, "handler fallthrough");
        }
        for (const auto& clause : result.regions.clauses()) {
            if (clause.guarded.end == pc) {
                require(terminated, "try fallthrough");
            }
        }
    }
    throw ir::Error{3, token, offset, "missing return"};
}

struct Value {
    int32_t integer = 0;
    gc::Ref owner = 0;
    uint32_t length = 0;
    std::size_t offset = 0;
};

struct Execution {
    const Plan& plan;
    gc::Heap& heap;
    Result& result;
    uint64_t budget;
    bool stress;
    StaticFields* fields;
    std::size_t remaining_elements = max_array_elements;

    int32_t run(uint32_t token, const Value* args, uint32_t depth) {
        if (depth > interp::depth_limit) {
            throw ir::Error{7, token, 0, "call depth limit"};
        }
        const auto& fn = plan.at(token);
        std::array<Value, max_registers> regs{};
        gc::Frame frame(heap, max_registers, token, token);
        const auto check = [&](bool ok, const char* why) {
            if (!ok) {
                throw ir::Error{6, token, result.il_offset, why};
            }
        };
        const auto write = [&](uint32_t reg, Value value) {
            check(frame.set(reg, value.owner), "invalid array root");
            regs[reg] = value;
        };
        const auto collect = [&]() {
            if (stress) {
                check(heap.collect(), "collection refused");
            }
        };
        for (uint32_t i = 0; i < fn.arguments.size(); ++i) {
            write(i, args[i]);
        }
        std::array<int32_t, max_arguments> locals{};
        std::optional<Unwind> transfer;
        std::optional<ManagedFailure> pending;
        bool advance = false;
        std::size_t pc = 0;
        while (pc < fn.code.size()) {
            if (advance) {
                Step step{};
                check(transfer && transfer->next(step), "invalid handler continuation");
                advance = false;
                if (step.action == Action::Propagate) {
                    throw pending.value();
                }
                pc = fn.targets.at(step.il_offset);
                if (step.action == Action::Finally) {
                    ++result.finally_entries;
                } else {
                    if (step.action == Action::Catch) {
                        gc::Ref exception = 0;
                        check(transfer->exception(exception), "lost exception");
                        write(static_cast<uint32_t>(fn.arguments.size()), {0, exception});
                        ++result.catch_entries;
                    }
                    transfer.reset();
                    pending.reset();
                }
                collect();
            }
            const auto& ins = fn.code[pc++];
            result.token = token;
            result.il_offset = ins.il_offset;
            if (result.steps >= budget) {
                throw ir::Error{7, token, ins.il_offset, "instruction budget exhausted"};
            }
            ++result.steps;
            const auto r = ins.reg;
            const auto arg = ins.operand;
            const auto value = regs[r];
            try {
                switch (ins.op) {
                case Op::Move:
                    write(r, regs[arg]);
                    break;
                case Op::Constant:
                    write(r, {arg <= INT32_MAX ? static_cast<int32_t>(arg)
                                               : -1 - static_cast<int32_t>(~arg)});
                    break;
                case Op::Null:
                    write(r, {});
                    break;
                case Op::NewArray: {
                    if (value.integer < 0) {
                        throw ManagedFailure{Fault::Overflow, token, ins.il_offset};
                    }
                    const auto length = static_cast<std::size_t>(value.integer);
                    if (length > remaining_elements) {
                        throw ir::Error{7, token, ins.il_offset, "invocation array budget"};
                    }
                    const auto array = heap.allocate_i32_array(length);
                    if (!array) {
                        throw ir::Error{7, token, ins.il_offset, "array allocation limit"};
                    }
                    ++result.allocations;
                    remaining_elements -= length;
                    write(r, {0, array});
                    collect();
                    break;
                }
                case Op::Store:
                case Op::Item: {
                    ReadOnlyI32Span span{value.owner, value.length};
                    if (ins.op == Op::Store) {
                        if (!value.owner) {
                            throw ManagedFailure{Fault::Null, token, ins.il_offset};
                        }
                        check(as_span(heap, value.owner, span) == Access::Ok, "invalid array");
                    } else {
                        ++result.indexers;
                        collect();
                    }
                    gc::ByRef item{};
                    const auto access = get_item(heap, span, regs[r + 1].integer, item);
                    if (access == Access::IndexOutOfRange) {
                        throw ManagedFailure{Fault::Bounds, token, ins.il_offset};
                    }
                    check(access == Access::Ok, "invalid array reference");
                    if (ins.op == Op::Store) {
                        check(heap.write_i32(item.owner, item.offset, regs[r + 2].integer),
                              "array store rejected");
                        write(r, {});
                    } else {
                        check(frame.set_byref(r, item), "invalid interior root");
                        regs[r] = {0, item.owner, 0, item.offset};
                        collect();
                    }
                    break;
                }
                case Op::Call: {
                    collect();
                    ++result.calls;
                    const auto count = plan.at(arg).arguments.size();
                    const auto returned = run(arg, &regs[r], depth + 1);
                    for (uint32_t i = 1; i < count; ++i) {
                        write(r + i, {});
                    }
                    write(r, {returned});
                    break;
                }
                case Op::Convert: {
                    collect();
                    ReadOnlyI32Span span{};
                    check(as_span(heap, value.owner, span) == Access::Ok, "invalid array conversion");
                    ++result.conversions;
                    write(r, {0, span.owner, span.length});
                    break;
                }
                case Op::Load: {
                    int32_t loaded = 0;
                    check(load_i32(heap, {value.owner, value.offset}, loaded) == Access::Ok,
                          "invalid interior read");
                    ++result.indirect_loads;
                    write(r, {loaded});
                    break;
                }
                case Op::Return:
                    return value.integer;
                case Op::LoadLocal:
                    write(r, {locals[arg]});
                    break;
                case Op::StoreLocal:
                    locals[arg] = value.integer;
                    break;
                case Op::LoadStatic:
                    write(r, {fields->values[arg]});
                    break;
                case Op::StoreStatic:
                    fields->values[arg] = value.integer;
                    ++result.static_stores;
                    break;
                case Op::Add:
                case Op::Multiply: {
                    const auto a = static_cast<uint32_t>(value.integer);
                    const auto b = static_cast<uint32_t>(regs[r + 1].integer);
                    write(r, {interp::signed_bits(ins.op == Op::Add ? a + b : a * b)});
                    break;
                }
                case Op::Pop:
                    write(r, {});
                    break;
                case Op::Leave:
                    transfer.emplace(heap);
                    check(transfer->leave({&fn.regions, ins.il_offset}, arg), "invalid leave");
                    advance = true;
                    break;
                case Op::EndFinally:
                    advance = true;
                    break;
                }
            } catch (const ManagedFailure& failure) {
                if (fn.regions.clauses().empty()) {
                    throw;
                }
                // Clear evaluation roots, retaining arguments. A throw in
                // a finally replaces the old transfer at the new IL site.
                for (auto i = static_cast<uint32_t>(fn.arguments.size()); i < max_registers; ++i) {
                    write(i, {});
                }
                transfer.emplace(heap);
                pending = failure;
                // The restricted handler may only pop its exception. Keep
                // an internal type tag, never expose it as a BCL object.
                const auto exception = heap.allocate(sizeof(int32_t));
                check(exception && heap.write_i32(exception, 0, static_cast<int32_t>(failure.kind)),
                      "exception allocation failed");
                struct Search { const Function& function; Fault kind; };
                Search search{fn, failure.kind};
                const auto matches = [](std::size_t, uint32_t type, void* state) {
                    const auto& current = *static_cast<Search*>(state);
                    return current.function.catch_types.at(type) == current.kind;
                };
                check(transfer->raise(exception, {{&fn.regions, ins.il_offset}}, matches, &search),
                      "exception dispatch failed");
                advance = true;
            }
        }
        throw ir::Error{6, token, 0, "missing return in verified plan"};
    }
};

}  // namespace

Plan compile(const CoreLib& core, const metadata::Image& image, uint32_t entry) {
    if (!core.prepared()) {
        throw ir::Error{5, entry, 0, "unprepared CoreLib"};
    }
    Plan plan;
    Verifier(core, image, plan, false).compile(entry);
    return plan;
}

Result execute(const CoreLib& core, gc::Heap& heap, const metadata::Image& image,
               uint32_t entry, const std::vector<int32_t>& arguments, uint64_t budget, bool stress,
               StaticFields* fields) {
    Result result;
    result.token = entry;
    try {
        if (!core.active()) {
            throw ir::Error{5, entry, 0, "inactive CoreLib"};
        }
        Plan plan;
        if (fields && &fields->image != &image) {
            throw ir::Error{2, entry, 0, "wrong static field store"};
        }
        const auto& fn = Verifier(core, image, plan, fields != nullptr).compile(entry);
        if (fn.arguments.size() != arguments.size()) {
            throw ir::Error{2, entry, 0, "argument count"};
        }
        std::array<Value, max_arguments> args{};
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            if (fn.arguments[i] != Kind::Int) {
                throw ir::Error{5, entry, 0, "only i32 arguments permitted"};
            }
            args[i].integer = arguments[i];
        }
        Execution execution{plan, heap, result, budget, stress, fields};
        result.value = execution.run(entry, args.data(), 1);
    } catch (const ManagedFailure& failure) {
        result.status = 6;
        result.token = failure.token;
        result.il_offset = failure.il_offset;
        result.reason = fault_name(failure.kind);
    } catch (const ir::Error& error) {
        result.status = error.status;
        result.token = error.token;
        result.il_offset = error.il_offset;
        result.reason = error.reason;
    } catch (const metadata::ParseError& error) {
        result.status = error.status;
        result.reason = error.reason;
    } catch (const std::bad_alloc&) {
        result.status = 7;
        result.reason = "allocation limit";
    }
    return result;
}

}  // namespace novaclr::vm::semantics
