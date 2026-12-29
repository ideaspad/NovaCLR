// Included at the bottom of managed_calls.cpp so the image-owned Stopwatch IL
// graph outlives every call/field site and Win32 headers never leak macros.
#include "vm/typed/linked_signature.h"
#include "vm/typed/linked_stopwatch.h"

#include <chrono>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace novaclr::vm::typed {
namespace stopwatch_il {

inline void require(bool condition, const char* reason) {
    if (!condition) throw metadata::ParseError{5, 0, reason};
}

inline void check_image(const Module& core) {
    constexpr std::string_view hash = sizeof(void*) == 8
        ? "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
        : "d905ac7b156baf8de3e698f8d55ab615efe10f31945b8cb109e52c02dbc5aa9f";
    constexpr auto hex = "0123456789abcdef";
    size_t i = 0;
    require(linked_core_module(core), "invalid Stopwatch implementation");
    for (const auto b : core.image.sha256) {
        require(hash[i++] == hex[b >> 4] && hash[i++] == hex[b & 15], "unverified Stopwatch layout");
    }
}

inline bool blob_equals(const Module& core, metadata::FileRange range, std::initializer_list<uint8_t> expected) {
    if (range.size != expected.size() || range.offset > core.image.bytes.size() ||
        range.size > core.image.bytes.size() - range.offset) return false;
    size_t i = 0;
    for (const auto byte : expected) {
        if (core.image.bytes[range.offset + i++] != byte) return false;
    }
    return true;
}

inline bool encode_type_def_coded(uint32_t token, std::vector<uint8_t>& out) {
    if ((token >> 24) != 2) return false;
    const uint32_t coded = (token & 0xffffffu) << 2;
    if (!coded) return false;
    if (coded < 0x80u) {
        out.push_back(static_cast<uint8_t>(coded));
    } else if (coded < 0x4000u) {
        out.push_back(static_cast<uint8_t>(0x80u | (coded >> 8)));
        out.push_back(static_cast<uint8_t>(coded & 0xffu));
    } else if (coded < 0x20000000u) {
        out.push_back(static_cast<uint8_t>(0xc0u | (coded >> 24)));
        out.push_back(static_cast<uint8_t>((coded >> 16) & 0xffu));
        out.push_back(static_cast<uint8_t>((coded >> 8) & 0xffu));
        out.push_back(static_cast<uint8_t>(coded & 0xffu));
    } else {
        return false;
    }
    return true;
}

inline bool blob_equals_vec(const Module& core, metadata::FileRange range, const std::vector<uint8_t>& expected) {
    return range.size == expected.size() && range.offset <= core.image.bytes.size() &&
           range.size <= core.image.bytes.size() - range.offset &&
           std::memcmp(core.image.bytes.data() + range.offset, expected.data(), expected.size()) == 0;
}

inline bool ascii_iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        const auto la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca + 32) : ca;
        const auto lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb + 32) : cb;
        if (la != lb) return false;
    }
    return true;
}

inline uint32_t find_type(const Module& core, std::string_view ns, std::string_view name) {
    const auto& t = core.tables;
    uint32_t found = 0;
    for (uint32_t rid = 1; rid <= t.count(2); ++rid) {
        if (t.string(t.get(2, rid, 1)) == name && t.string(t.get(2, rid, 2)) == ns) {
            require(!found, "ambiguous CoreLib Stopwatch helper type");
            found = 0x02000000u | rid;
        }
    }
    require(found != 0, "missing CoreLib Stopwatch helper type");
    return found;
}

inline uint32_t find_nested_type(const Module& core, uint32_t enclosing, std::string_view name) {
    const auto& t = core.tables;
    uint32_t found = 0;
    for (uint32_t row = 1; row <= t.count(41); ++row) {
        if ((0x02000000u | t.get(41, row, 1)) != enclosing) continue;
        const uint32_t nested_rid = t.get(41, row, 0);
        if (t.string(t.get(2, nested_rid, 1)) == name && t.string(t.get(2, nested_rid, 2)).empty()) {
            require(!found, "ambiguous CoreLib nested interop type");
            found = 0x02000000u | nested_rid;
        }
    }
    require(found != 0, "missing CoreLib nested interop type");
    return found;
}

inline void check_pinvoke(const Module& core, const Method& method, uint32_t kernel32_type,
                          uint32_t bool_type, bool is_frequency) {
    const auto& t = core.tables;
    const uint32_t rid = method.token & 0xffffffu;
    const std::string_view expected_name = is_frequency ? "QueryPerformanceFrequency" : "QueryPerformanceCounter";
    require((method.token >> 24) == 6 && rid && rid <= core.image.methods.size() &&
            &core.image.methods.at(rid - 1) == &method &&
            core.owners.at(method.token) == kernel32_type &&
            method.name == expected_name && t.string(t.get(6, rid, 3)) == expected_name &&
            method.flags == 0x2093u && t.get(6, rid, 2) == 0x2093u &&
            method.impl_flags == 0x0080u && t.get(6, rid, 1) == 0x0080u &&
            !method.rva && !t.get(6, rid, 0) && !method.il_size && !method.has_sections &&
            method.calling_convention == 0 && method.parameter_count == 1,
            "invalid Stopwatch QPC P/Invoke declaration");
    std::vector<uint8_t> expected_sig{0x00, 0x01, 0x11};
    require(encode_type_def_coded(bool_type, expected_sig), "invalid Interop.BOOL token");
    expected_sig.push_back(0x0f);
    expected_sig.push_back(0x0a);
    const auto sig = t.blob(t.get(6, rid, 4));
    require(sig.offset == method.signature_offset && sig.size == method.signature_size &&
            blob_equals_vec(core, sig, expected_sig), "invalid Stopwatch QPC P/Invoke signature");
    const uint32_t coded_member = (rid << 1) | 1u;
    bool found = false;
    for (uint32_t row = 1; row <= t.count(28); ++row) {
        if (t.get(28, row, 1) != coded_member) continue;
        require(!found, "duplicate Stopwatch QPC ImplMap");
        const uint32_t map_flags = t.get(28, row, 0);
        const auto import_name = t.string(t.get(28, row, 2));
        const uint32_t mod_rid = t.get(28, row, 3);
        require(mod_rid && mod_rid <= t.count(26), "invalid Stopwatch QPC ModuleRef");
        const auto mod_name = t.string(t.get(26, mod_rid, 0));
        require(map_flags == 0x0101u && import_name == expected_name && ascii_iequals(mod_name, "kernel32.dll"),
                "invalid Stopwatch QPC ImplMap target");
        found = true;
    }
    require(found, "missing Stopwatch QPC ImplMap");
}

inline uint32_t query_performance_service(bool is_frequency, int64_t& value) {
#if defined(_WIN32)
    LARGE_INTEGER counter{};
    const BOOL ok = is_frequency ? QueryPerformanceFrequency(&counter) : QueryPerformanceCounter(&counter);
    if (!ok || (is_frequency && counter.QuadPart <= 0)) {
        throw StorageError{5, "unavailable performance counter"};
    }
    value = static_cast<int64_t>(counter.QuadPart);
    return static_cast<uint32_t>(ok);
#else
    if (is_frequency) {
        value = 1000000000LL;
        return 1u;
    }
    const auto elapsed = std::chrono::steady_clock::now().time_since_epoch();
    value = static_cast<int64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count());
    return 1u;
#endif
}

enum class Tag : uint8_t {
    Empty,
    I32,
    I64,
    F64,
    Stopwatch,
    TimeSpan,
    TimeSpanThis,
    LocalInt64Ptr,
};

struct Slot {
    Tag tag = Tag::Empty;
    uint64_t bits = 0;
};

}  // namespace stopwatch_il

struct LinkedStopwatch::Activation {
    const LinkedStopwatch& graph;
    Storage* storage;
    StopwatchStatics& statics;
    uint64_t& budget;
    Trace* trace;
    bool in_cctor = false;
    StopwatchStatics staged{};

    void emit(const Method& caller, const Instruction& ins, const Method& callee, const char* stage) {
        if (!trace) return;
        if (trace->count >= trace->events.size()) {
            throw ir::Error{7, caller.token, ins.il, "Stopwatch trace limit", graph.core_image_};
        }
        trace->events[trace->count++] = {&caller, &ins, &callee, stage};
    }

    void ensure_cctor(const Method& caller, const Instruction& ins, uint32_t depth) {
        if (statics.initialized || in_cctor) return;
        if (depth <= 1) {
            throw ir::Error{7, caller.token, ins.il, "Stopwatch call depth", graph.core_image_};
        }
        const auto& cctor_body = graph.bodies_.at(graph.cctor_index_);
        const auto& cctor_method = *cctor_body.fn.method;
        emit(caller, ins, cctor_method, "enter");
        in_cctor = true;
        staged = StopwatchStatics{};
        try {
            const std::array<stopwatch_il::Slot, 3> no_args{};
            const auto out = run(graph.cctor_index_, no_args, 0, depth - 1);
            stopwatch_il::require(out.tag == stopwatch_il::Tag::Empty, "invalid Stopwatch .cctor result");
            staged.initialized = true;
            statics = staged;
            in_cctor = false;
        } catch (...) {
            in_cctor = false;
            throw;
        }
        emit(caller, ins, cctor_method, "return");
    }

    stopwatch_il::Slot run(size_t body_index, const std::array<stopwatch_il::Slot, 3>& args,
                           size_t arg_count, uint32_t depth) {
        using namespace stopwatch_il;
        const auto& body = graph.bodies_.at(body_index);
        const auto& fn = body.fn;
        const auto& method = *fn.method;
        if (!depth) throw ir::Error{7, method.token, 0, "Stopwatch call depth", graph.core_image_};

        std::array<Slot, 16> stack{};
        size_t top = 0;
        int64_t local0 = 0;
        int64_t timespan_ticks = 0;

        const auto push = [&](Slot slot, uint32_t il) {
            if (top >= method.max_stack || top >= stack.size()) {
                throw ir::Error{3, method.token, il, "Stopwatch stack overflow", graph.core_image_};
            }
            stack[top++] = slot;
        };
        const auto pop = [&](uint32_t il) -> Slot {
            if (!top) throw ir::Error{3, method.token, il, "Stopwatch stack underflow", graph.core_image_};
            return stack[--top];
        };

        const auto& code = fn.code;
        size_t pc = 0;
        while (pc < code.size()) {
            const auto& ins = code[pc];
            if (!budget) throw ir::Error{7, method.token, ins.il, "Stopwatch instruction budget", graph.core_image_};
            --budget;
            size_t next_pc = pc + 1;
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: {
                const size_t idx = ins.op - 0x02u;
                require(idx < arg_count, "Stopwatch argument out of range");
                push(args[idx], ins.il);
                break;
            }
            case 0x06:
                require(body.has_i64_local, "Stopwatch unexpected ldloc.0");
                push({Tag::I64, static_cast<uint64_t>(local0)}, ins.il);
                break;
            case 0x0a: {
                require(body.has_i64_local, "Stopwatch unexpected stloc.0");
                const auto v = pop(ins.il);
                require(v.tag == Tag::I64, "Stopwatch stloc.0 type mismatch");
                local0 = static_cast<int64_t>(v.bits);
                break;
            }
            case 0x12:
                require(body.has_i64_local && ins.operand == 0, "Stopwatch unexpected ldloca.s");
                push({Tag::LocalInt64Ptr, 0}, ins.il);
                break;
            case 0x16: case 0x17:
                push({Tag::I32, ins.op - 0x16u}, ins.il);
                break;
            case 0x1f: case 0x20:
                push({Tag::I32, ins.operand}, ins.il);
                break;
            case 0x21:
                push({Tag::I64, ins.wide}, ins.il);
                break;
            case 0x23:
                push({Tag::F64, ins.wide}, ins.il);
                break;
            case 0x25: {
                require(top > 0, "Stopwatch dup underflow");
                push(stack[top - 1], ins.il);
                break;
            }
            case 0x26:
                pop(ins.il);
                break;
            case 0x2b: case 0x38:
                require(ins.target < code.size(), "Stopwatch invalid branch target");
                next_pc = ins.target;
                break;
            case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                const auto cond = pop(ins.il);
                require(cond.tag == Tag::I32 || cond.tag == Tag::I64, "Stopwatch branch condition mismatch");
                const bool truthy = cond.tag == Tag::I32 ? (static_cast<uint32_t>(cond.bits) != 0) : (cond.bits != 0);
                const bool branch_true = (ins.op == 0x2d || ins.op == 0x3a);
                require(ins.target < code.size(), "Stopwatch invalid branch target");
                if (truthy == branch_true) next_pc = ins.target;
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x5b: {
                const auto rhs = pop(ins.il);
                const auto lhs = pop(ins.il);
                require(lhs.tag == rhs.tag && (lhs.tag == Tag::I64 || lhs.tag == Tag::F64),
                        "Stopwatch arithmetic operand mismatch");
                const Kind k = lhs.tag == Tag::I64 ? Kind::I64 : Kind::F64;
                const auto res = numeric_binary(ins.op, {k, lhs.bits}, {k, rhs.bits});
                push({lhs.tag, res.bits}, ins.il);
                break;
            }
            case 0x6a: {
                const auto v = pop(ins.il);
                require(v.tag == Tag::I32 || v.tag == Tag::I64 || v.tag == Tag::F64, "Stopwatch conv.i8 mismatch");
                const Kind k = v.tag == Tag::I32 ? Kind::I32 : v.tag == Tag::I64 ? Kind::I64 : Kind::F64;
                const auto res = numeric_unary(0x6a, {k, v.bits});
                push({Tag::I64, res.bits}, ins.il);
                break;
            }
            case 0x6c: {
                const auto v = pop(ins.il);
                require(v.tag == Tag::I32 || v.tag == Tag::I64 || v.tag == Tag::F64, "Stopwatch conv.r8 mismatch");
                const Kind k = v.tag == Tag::I32 ? Kind::I32 : v.tag == Tag::I64 ? Kind::I64 : Kind::F64;
                const auto res = numeric_unary(0x6c, {k, v.bits});
                push({Tag::F64, res.bits}, ins.il);
                break;
            }
            case 0xe0: {
                const auto v = pop(ins.il);
                require(v.tag == Tag::LocalInt64Ptr, "Stopwatch conv.u mismatch");
                push(v, ins.il);
                break;
            }
            case 0x7b: {
                const auto obj = pop(ins.il);
                require(obj.tag == Tag::Stopwatch && storage != nullptr, "Stopwatch ldfld receiver mismatch");
                const uint32_t id = static_cast<uint32_t>(obj.bits);
                if (!id) throw StorageError{6, "System.NullReferenceException"};
                if (ins.operand == graph.field_elapsed_) {
                    push({Tag::I64, storage->read_stopwatch_i64(id, 0)}, ins.il);
                } else if (ins.operand == graph.field_start_) {
                    push({Tag::I64, storage->read_stopwatch_i64(id, 1)}, ins.il);
                } else if (ins.operand == graph.field_running_) {
                    push({Tag::I32, storage->read_stopwatch_bool(id) ? 1u : 0u}, ins.il);
                } else {
                    require(false, "Stopwatch unexpected ldfld target");
                }
                break;
            }
            case 0x7d: {
                const auto val = pop(ins.il);
                const auto obj = pop(ins.il);
                if (body.kind == BodyKind::TimeSpanCtor) {
                    require(obj.tag == Tag::TimeSpanThis && ins.operand == graph.field_timespan_ticks_ &&
                            val.tag == Tag::I64, "TimeSpan stfld mismatch");
                    timespan_ticks = static_cast<int64_t>(val.bits);
                } else {
                    require(obj.tag == Tag::Stopwatch && storage != nullptr, "Stopwatch stfld receiver mismatch");
                    const uint32_t id = static_cast<uint32_t>(obj.bits);
                    if (!id) throw StorageError{6, "System.NullReferenceException"};
                    if (ins.operand == graph.field_elapsed_) {
                        require(val.tag == Tag::I64, "Stopwatch _elapsed type mismatch");
                        storage->write_stopwatch_i64(id, 0, val.bits);
                    } else if (ins.operand == graph.field_start_) {
                        require(val.tag == Tag::I64, "Stopwatch _startTimeStamp type mismatch");
                        storage->write_stopwatch_i64(id, 1, val.bits);
                    } else if (ins.operand == graph.field_running_) {
                        require(val.tag == Tag::I32, "Stopwatch _isRunning type mismatch");
                        storage->write_stopwatch_bool(id, (static_cast<uint32_t>(val.bits) & 0xffu) != 0);
                    } else {
                        require(false, "Stopwatch unexpected stfld target");
                    }
                }
                break;
            }
            case 0x7e: {
                ensure_cctor(method, ins, depth);
                const auto& cur = in_cctor ? staged : statics;
                if (ins.operand == graph.field_frequency_) {
                    push({Tag::I64, static_cast<uint64_t>(cur.frequency)}, ins.il);
                } else if (ins.operand == graph.field_high_res_) {
                    push({Tag::I32, cur.is_high_resolution ? 1u : 0u}, ins.il);
                } else if (ins.operand == graph.field_tick_freq_) {
                    uint64_t bits = 0;
                    std::memcpy(&bits, &cur.tick_frequency, sizeof(bits));
                    push({Tag::F64, bits}, ins.il);
                } else {
                    require(false, "Stopwatch unexpected ldsfld target");
                }
                break;
            }
            case 0x80: {
                require(body.kind == BodyKind::Cctor && in_cctor, "Stopwatch stsfld outside .cctor");
                const auto val = pop(ins.il);
                if (ins.operand == graph.field_frequency_) {
                    require(val.tag == Tag::I64, "Stopwatch Frequency stsfld mismatch");
                    staged.frequency = static_cast<int64_t>(val.bits);
                } else if (ins.operand == graph.field_high_res_) {
                    require(val.tag == Tag::I32, "Stopwatch IsHighResolution stsfld mismatch");
                    staged.is_high_resolution = (static_cast<uint32_t>(val.bits) & 0xffu) != 0;
                } else if (ins.operand == graph.field_tick_freq_) {
                    require(val.tag == Tag::F64, "Stopwatch s_tickFrequency stsfld mismatch");
                    std::memcpy(&staged.tick_frequency, &val.bits, sizeof(staged.tick_frequency));
                } else {
                    require(false, "Stopwatch unexpected stsfld target");
                }
                break;
            }
            case 0x28: case 0x6f: {
                if (ins.op == 0x28 && graph.qpc_method_ && ins.operand == graph.qpc_method_->token) {
                    const auto ptr = pop(ins.il);
                    require(ptr.tag == Tag::LocalInt64Ptr && body.has_i64_local, "Stopwatch QPC pointer mismatch");
                    const uint32_t ok = query_performance_service(false, local0);
                    emit(method, ins, *graph.qpc_method_, "service");
                    push({Tag::I32, ok}, ins.il);
                    break;
                }
                if (ins.op == 0x28 && graph.qpf_method_ && ins.operand == graph.qpf_method_->token) {
                    const auto ptr = pop(ins.il);
                    require(ptr.tag == Tag::LocalInt64Ptr && body.has_i64_local, "Stopwatch QPF pointer mismatch");
                    const uint32_t ok = query_performance_service(true, local0);
                    emit(method, ins, *graph.qpf_method_, "service");
                    push({Tag::I32, ok}, ins.il);
                    break;
                }
                const auto it = graph.by_token_.find(ins.operand);
                require(it != graph.by_token_.end(), "Stopwatch unexpected call target");
                const auto& child_body = graph.bodies_.at(it->second);
                const auto& child_sig = child_body.fn.signature;
                const size_t total = child_sig.parameters.size() + (child_sig.instance ? 1u : 0u);
                require(total <= 3, "Stopwatch call arity exceeded");
                std::array<Slot, 3> child_args{};
                for (size_t i = total; i > 0; --i) child_args[i - 1] = pop(ins.il);
                if (ins.op == 0x6f) {
                    require(child_sig.instance && child_args[0].tag == Tag::Stopwatch, "Stopwatch callvirt mismatch");
                    if (!child_args[0].bits) throw StorageError{6, "System.NullReferenceException"};
                }
                emit(method, ins, *child_body.fn.method, "enter");
                const auto res = run(it->second, child_args, total, depth - 1);
                emit(method, ins, *child_body.fn.method, "return");
                if (child_sig.result.kind != Kind::Void) push(res, ins.il);
                break;
            }
            case 0x73: {
                const auto it = graph.by_token_.find(ins.operand);
                require(it != graph.by_token_.end(), "Stopwatch unexpected newobj target");
                const auto& ctor_body = graph.bodies_.at(it->second);
                if (ctor_body.kind == BodyKind::Ctor) {
                    require(storage != nullptr, "Stopwatch newobj requires storage");
                    const uint32_t id = storage->new_stopwatch();
                    std::array<Slot, 3> ctor_args{Slot{Tag::Stopwatch, id}};
                    emit(method, ins, *ctor_body.fn.method, "enter");
                    const auto res = run(it->second, ctor_args, 1, depth - 1);
                    require(res.tag == Tag::Empty, "Stopwatch .ctor non-void return");
                    emit(method, ins, *ctor_body.fn.method, "return");
                    push({Tag::Stopwatch, id}, ins.il);
                } else if (ctor_body.kind == BodyKind::TimeSpanCtor) {
                    const auto ticks_arg = pop(ins.il);
                    require(ticks_arg.tag == Tag::I64, "TimeSpan .ctor argument mismatch");
                    std::array<Slot, 3> ctor_args{Slot{Tag::TimeSpanThis, 0}, ticks_arg};
                    emit(method, ins, *ctor_body.fn.method, "enter");
                    const auto res = run(it->second, ctor_args, 2, depth - 1);
                    require(res.tag == Tag::TimeSpan, "TimeSpan .ctor result mismatch");
                    emit(method, ins, *ctor_body.fn.method, "return");
                    push(res, ins.il);
                } else {
                    require(false, "Stopwatch unsupported newobj target");
                }
                break;
            }
            case 0x2a: {
                if (body.kind == BodyKind::TimeSpanCtor) {
                    require(top == 0, "TimeSpan .ctor non-empty return stack");
                    return {Tag::TimeSpan, static_cast<uint64_t>(timespan_ticks)};
                }
                if (fn.signature.result.kind == Kind::Void) {
                    require(top == 0, "Stopwatch void return stack mismatch");
                    return {Tag::Empty, 0};
                }
                require(top == 1, "Stopwatch non-void return stack mismatch");
                return pop(ins.il);
            }
            default:
                throw metadata::ParseError{5, 0, "unsupported Stopwatch IL instruction"};
            }
            pc = next_pc;
        }
        throw metadata::ParseError{5, 0, "missing Stopwatch return"};
    }
};

LinkedStopwatch::LinkedStopwatch(const Module& core, uint32_t target_token, uint32_t owner_token, bool is_field)
    : core_image_(&core.image), is_field_(is_field) {
    using namespace stopwatch_il;
    check_image(core);

    const auto& t = core.tables;
    const uint32_t owner_row = owner_token & 0xffffffu;
    const auto& cls = core.classes.at(owner_token);
    require((owner_token >> 24) == 2 && owner_row && owner_row <= t.count(2) &&
            !cls.value_type && !cls.generic && !cls.is_interface && cls.initializer != 0 &&
            t.string(t.get(2, owner_row, 1)) == "Stopwatch" &&
            t.string(t.get(2, owner_row, 2)) == "System.Diagnostics" &&
            (t.get(2, owner_row, 0) & 0x0010001fu) == 0x00100001u &&
            (cls.base >> 24) == 2 && t.get(2, owner_row, 3) == ((cls.base & 0xffffffu) << 2),
            "invalid Stopwatch TypeDef");
    const uint32_t object_type = cls.base;
    const uint32_t object_row = object_type & 0xffffffu;
    require(t.string(t.get(2, object_row, 1)) == "Object" &&
            t.string(t.get(2, object_row, 2)) == "System" &&
            !t.get(2, object_row, 3) && !core.classes.at(object_type).initializer,
            "invalid Stopwatch base type");

    const uint32_t first_field = t.get(2, owner_row, 4);
    const uint32_t end_field = owner_row == t.count(2) ? t.count(4) + 1 : t.get(2, owner_row + 1, 4);
    require(first_field && end_field >= first_field, "invalid Stopwatch field range");
    for (uint32_t rid = first_field; rid < end_field; ++rid) {
        const uint32_t tok = 0x04000000u | rid;
        require(core.owners.at(tok) == owner_token, "inconsistent Stopwatch field owner");
        const uint32_t flags = t.get(4, rid, 0);
        const auto name = t.string(t.get(4, rid, 1));
        const auto sig = t.blob(t.get(4, rid, 2));
        if (name == "_elapsed") {
            require(!field_elapsed_ && flags == 0x0001u && blob_equals(core, sig, {0x06, 0x0a}), "invalid _elapsed");
            field_elapsed_ = tok;
        } else if (name == "_startTimeStamp") {
            require(!field_start_ && flags == 0x0001u && blob_equals(core, sig, {0x06, 0x0a}), "invalid _startTimeStamp");
            field_start_ = tok;
        } else if (name == "_isRunning") {
            require(!field_running_ && flags == 0x0001u && blob_equals(core, sig, {0x06, 0x02}), "invalid _isRunning");
            field_running_ = tok;
        } else if (name == "Frequency") {
            require(!field_frequency_ && flags == 0x0036u && blob_equals(core, sig, {0x06, 0x0a}), "invalid Frequency");
            field_frequency_ = tok;
        } else if (name == "IsHighResolution") {
            require(!field_high_res_ && flags == 0x0036u && blob_equals(core, sig, {0x06, 0x02}), "invalid IsHighResolution");
            field_high_res_ = tok;
        } else if (name == "s_tickFrequency") {
            require(!field_tick_freq_ && flags == 0x0031u && blob_equals(core, sig, {0x06, 0x0d}), "invalid s_tickFrequency");
            field_tick_freq_ = tok;
        }
    }
    require(field_elapsed_ && field_start_ && field_running_ &&
            field_frequency_ && field_high_res_ && field_tick_freq_,
            "incomplete Stopwatch field layout");

    const uint32_t timespan_type = find_type(core, "System", "TimeSpan");
    const uint32_t ts_row = timespan_type & 0xffffffu;
    const auto& ts_cls = core.classes.at(timespan_type);
    require(ts_cls.sealed && !ts_cls.generic && (ts_cls.base >> 24) == 2 &&
            t.string(t.get(2, ts_cls.base & 0xffffffu, 1)) == "ValueType" &&
            t.string(t.get(2, ts_cls.base & 0xffffffu, 2)) == "System", "invalid CoreLib TimeSpan type");
    const uint32_t ts_f0 = t.get(2, ts_row, 4);
    const uint32_t ts_f1 = ts_row == t.count(2) ? t.count(4) + 1 : t.get(2, ts_row + 1, 4);
    for (uint32_t rid = ts_f0; rid < ts_f1; ++rid) {
        if (t.string(t.get(4, rid, 1)) != "_ticks") continue;
        require(!field_timespan_ticks_ && t.get(4, rid, 0) == 0x0023u &&
                blob_equals(core, t.blob(t.get(4, rid, 2)), {0x06, 0x0a}), "invalid TimeSpan._ticks");
        field_timespan_ticks_ = 0x04000000u | rid;
    }
    require(field_timespan_ticks_ != 0, "missing TimeSpan._ticks");

    const uint32_t interop_type = find_type(core, "", "Interop");
    const uint32_t kernel32_type = find_nested_type(core, interop_type, "Kernel32");
    const uint32_t bool_type = find_nested_type(core, interop_type, "BOOL");

    std::vector<uint8_t> sig_start_new{0x00, 0x00, 0x12};
    require(encode_type_def_coded(owner_token, sig_start_new), "invalid Stopwatch coded token");
    std::vector<uint8_t> sig_elapsed_1{0x00, 0x01, 0x11};
    require(encode_type_def_coded(timespan_type, sig_elapsed_1), "invalid TimeSpan coded token");
    sig_elapsed_1.push_back(0x0a);
    std::vector<uint8_t> sig_elapsed_2{0x00, 0x02, 0x11};
    require(encode_type_def_coded(timespan_type, sig_elapsed_2), "invalid TimeSpan coded token");
    sig_elapsed_2.push_back(0x0a);
    sig_elapsed_2.push_back(0x0a);
    std::vector<uint8_t> sig_get_elapsed{0x20, 0x00, 0x11};
    require(encode_type_def_coded(timespan_type, sig_get_elapsed), "invalid TimeSpan coded token");

    const auto bind_body = [&](uint32_t token) -> size_t {
        const auto existing = by_token_.find(token);
        if (existing != by_token_.end()) return existing->second;
        require(bodies_.size() < 12, "Stopwatch call graph too large");
        const uint32_t rid = token & 0xffffffu;
        require((token >> 24) == 6 && rid && rid <= core.image.methods.size(), "expected Stopwatch MethodDef");
        const auto& method = core.image.methods.at(rid - 1);
        const uint32_t declaring = core.owners.at(token);
        const auto sig = t.blob(t.get(6, rid, 4));
        require(method.token == token && method.name == t.string(t.get(6, rid, 3)) &&
                method.flags == t.get(6, rid, 2) && !method.impl_flags && !t.get(6, rid, 1) &&
                method.rva && method.rva == t.get(6, rid, 0) &&
                sig.offset == method.signature_offset && sig.size == method.signature_size,
                "invalid Stopwatch MethodDef");

        Body body;
        body.fn.method = &method;
        body.fn.owner = declaring;
        body.fn.origin = &core.image;

        bool expect_i64_local = false;
        if (declaring == object_type && method.name == ".ctor") {
            require(method.flags == 0x1886u && blob_equals(core, sig, {0x20, 0x00, 0x01}), "invalid Object..ctor");
            body.kind = BodyKind::ObjectCtor;
            body.fn.signature = {{Kind::Void}, {}, true};
        } else if (declaring == timespan_type && method.name == ".ctor") {
            require(method.flags == 0x1886u && blob_equals(core, sig, {0x20, 0x01, 0x01, 0x0a}), "invalid TimeSpan..ctor");
            body.kind = BodyKind::TimeSpanCtor;
            body.fn.signature = {{Kind::Void}, {{Kind::I64}}, true};
        } else {
            require(declaring == owner_token && method.type == "System.Diagnostics.Stopwatch", "unexpected Stopwatch owner");
            if (method.name == ".cctor") {
                require(token == cls.initializer && method.flags == 0x1891u &&
                        blob_equals(core, sig, {0x00, 0x00, 0x01}), "invalid Stopwatch..cctor");
                body.kind = BodyKind::Cctor;
                body.fn.signature = {{Kind::Void}, {}, false};
            } else if (method.name == "GetFrequency") {
                require(method.flags == 0x0091u && blob_equals(core, sig, {0x00, 0x00, 0x0a}), "invalid GetFrequency");
                body.kind = BodyKind::GetFrequency;
                body.fn.signature = {{Kind::I64}, {}, false};
                expect_i64_local = true;
            } else if (method.name == "GetTimestamp") {
                require(method.flags == 0x0096u && blob_equals(core, sig, {0x00, 0x00, 0x0a}), "invalid GetTimestamp");
                body.kind = BodyKind::GetTimestamp;
                body.fn.signature = {{Kind::I64}, {}, false};
                expect_i64_local = true;
            } else if (method.name == "GetElapsedTime" && method.parameter_count == 1) {
                require(method.flags == 0x0096u && blob_equals_vec(core, sig, sig_elapsed_1), "invalid GetElapsedTime(Int64)");
                body.kind = BodyKind::GetElapsedTime1;
                body.fn.signature = {{Kind::TimeSpan}, {{Kind::I64}}, false};
            } else if (method.name == "GetElapsedTime" && method.parameter_count == 2) {
                require(method.flags == 0x0096u && blob_equals_vec(core, sig, sig_elapsed_2), "invalid GetElapsedTime(Int64, Int64)");
                body.kind = BodyKind::GetElapsedTime2;
                body.fn.signature = {{Kind::TimeSpan}, {{Kind::I64}, {Kind::I64}}, false};
            } else if (method.name == ".ctor") {
                require(method.flags == 0x1886u && blob_equals(core, sig, {0x20, 0x00, 0x01}), "invalid Stopwatch..ctor");
                body.kind = BodyKind::Ctor;
                body.fn.signature = {{Kind::Void}, {}, true};
            } else if (method.name == "StartNew") {
                require(method.flags == 0x0096u && blob_equals_vec(core, sig, sig_start_new), "invalid StartNew");
                body.kind = BodyKind::StartNew;
                body.fn.signature = {{Kind::Stopwatch}, {}, false};
            } else if (method.name == "Start") {
                require(method.flags == 0x0086u && blob_equals(core, sig, {0x20, 0x00, 0x01}), "invalid Start");
                body.kind = BodyKind::Start;
                body.fn.signature = {{Kind::Void}, {}, true};
            } else if (method.name == "Stop") {
                require(method.flags == 0x0086u && blob_equals(core, sig, {0x20, 0x00, 0x01}), "invalid Stop");
                body.kind = BodyKind::Stop;
                body.fn.signature = {{Kind::Void}, {}, true};
            } else if (method.name == "Reset") {
                require(method.flags == 0x0086u && blob_equals(core, sig, {0x20, 0x00, 0x01}), "invalid Reset");
                body.kind = BodyKind::Reset;
                body.fn.signature = {{Kind::Void}, {}, true};
            } else if (method.name == "Restart") {
                require(method.flags == 0x0086u && blob_equals(core, sig, {0x20, 0x00, 0x01}), "invalid Restart");
                body.kind = BodyKind::Restart;
                body.fn.signature = {{Kind::Void}, {}, true};
            } else if (method.name == "get_IsRunning") {
                require(method.flags == 0x0886u && blob_equals(core, sig, {0x20, 0x00, 0x02}), "invalid get_IsRunning");
                body.kind = BodyKind::GetIsRunning;
                body.fn.signature = {{Kind::I32}, {}, true};
            } else if (method.name == "get_ElapsedTicks") {
                require(method.flags == 0x0886u && blob_equals(core, sig, {0x20, 0x00, 0x0a}), "invalid get_ElapsedTicks");
                body.kind = BodyKind::GetElapsedTicks;
                body.fn.signature = {{Kind::I64}, {}, true};
                expect_i64_local = true;
            } else if (method.name == "get_ElapsedTimeSpanTicks") {
                require(method.flags == 0x0881u && blob_equals(core, sig, {0x20, 0x00, 0x0a}), "invalid get_ElapsedTimeSpanTicks");
                body.kind = BodyKind::GetElapsedTimeSpanTicks;
                body.fn.signature = {{Kind::I64}, {}, true};
            } else if (method.name == "get_Elapsed") {
                require(method.flags == 0x0886u && blob_equals_vec(core, sig, sig_get_elapsed), "invalid get_Elapsed");
                body.kind = BodyKind::GetElapsed;
                body.fn.signature = {{Kind::TimeSpan}, {}, true};
            } else if (method.name == "get_ElapsedMilliseconds") {
                require(method.flags == 0x0886u && blob_equals(core, sig, {0x20, 0x00, 0x0a}), "invalid get_ElapsedMilliseconds");
                body.kind = BodyKind::GetElapsedMilliseconds;
                body.fn.signature = {{Kind::I64}, {}, true};
            } else {
                require(false, "unsupported Stopwatch method");
            }
        }

        const auto header = core.pe.method_body(method.rva, t.offset(6, rid, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        require(!method.has_sections && !header.has_sections &&
                method.il_size && method.il_size <= 256 &&
                header.il.offset == method.il_offset && header.il.size == method.il_size &&
                header.max_stack == method.max_stack && method.max_stack <= 16 &&
                header.local_signature == method.local_signature,
                "invalid Stopwatch IL body");
        if (expect_i64_local) {
            const uint32_t lrid = method.local_signature & 0xffffffu;
            require((method.local_signature >> 24) == 17 && lrid && lrid <= t.count(17) &&
                    method.local_count == 1 &&
                    blob_equals(core, t.blob(t.get(17, lrid, 0)), {0x07, 0x01, 0x0a}),
                    "invalid Stopwatch local signature");
            body.has_i64_local = true;
        } else {
            require(!method.local_count && !method.local_signature, "unexpected Stopwatch locals");
        }
        decode(core, body.fn);
        for (const auto& ins : body.fn.code) {
            require(!ins.constraint && !ins.tail && !ins.read_only && !ins.alignment && !ins.is_volatile,
                    "unsupported Stopwatch IL prefix");
        }
        bytes_ += method.il_size;
        const size_t index = bodies_.size();
        bodies_.push_back(std::move(body));
        by_token_.emplace(token, index);
        return index;
    };

    cctor_index_ = bind_body(cls.initializer);
    if (is_field_) {
        require(target_token == field_frequency_ || target_token == field_high_res_, "unsupported Stopwatch static field");
        field_token_ = target_token;
        entry_index_ = cctor_index_;
        signature_ = {{target_token == field_frequency_ ? Kind::I64 : Kind::I32}, {}, false};
    } else {
        entry_index_ = bind_body(target_token);
        const auto& root = bodies_.at(entry_index_);
        require(root.kind != BodyKind::Cctor && root.kind != BodyKind::GetFrequency &&
                root.kind != BodyKind::GetElapsedTimeSpanTicks && root.kind != BodyKind::ObjectCtor &&
                root.kind != BodyKind::TimeSpanCtor, "non-public Stopwatch entry");
        signature_ = root.fn.signature;
        if (root.kind == BodyKind::Ctor) signature_.result = {Kind::Stopwatch};
    }

    // Transitively discover and bind every CoreLib callee & QPC/QPF P/Invoke.
    for (size_t idx = 0; idx < bodies_.size(); ++idx) {
        const auto code_size = bodies_[idx].fn.code.size();
        for (size_t i = 0; i < code_size; ++i) {
            const auto ins = bodies_[idx].fn.code[i];
            if (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) continue;
            const uint32_t callee = ins.operand;
            const uint32_t rid = callee & 0xffffffu;
            require((callee >> 24) == 6 && rid && rid <= core.image.methods.size(), "invalid Stopwatch callee token");
            const auto& m = core.image.methods.at(rid - 1);
            if (ins.op == 0x28 && core.owners.at(callee) == kernel32_type) {
                if (m.name == "QueryPerformanceCounter") {
                    check_pinvoke(core, m, kernel32_type, bool_type, false);
                    qpc_method_ = &m;
                } else if (m.name == "QueryPerformanceFrequency") {
                    check_pinvoke(core, m, kernel32_type, bool_type, true);
                    qpf_method_ = &m;
                } else {
                    require(false, "unexpected Kernel32 P/Invoke in Stopwatch");
                }
                continue;
            }
            bind_body(callee);
        }
    }

    // Bind-time typed dataflow verification over all reachable paths of every body.
    const auto tag_for = [](Type t) -> Tag {
        switch (t.kind) {
        case Kind::Void: return Tag::Empty;
        case Kind::I32: return Tag::I32;
        case Kind::I64: return Tag::I64;
        case Kind::F64: return Tag::F64;
        case Kind::Stopwatch: return Tag::Stopwatch;
        case Kind::TimeSpan: return Tag::TimeSpan;
        default: require(false, "unexpected Stopwatch signature type"); return Tag::Empty;
        }
    };
    for (const auto& body : bodies_) {
        const auto& fn = body.fn;
        const auto& method = *fn.method;
        const auto& code = fn.code;
        require(!code.empty(), "empty Stopwatch IL body");
        std::vector<Tag> arg_tags;
        if (fn.signature.instance) {
            arg_tags.push_back(body.kind == BodyKind::TimeSpanCtor ? Tag::TimeSpanThis : Tag::Stopwatch);
        }
        for (const auto& p : fn.signature.parameters) arg_tags.push_back(tag_for(p));
        const Tag ret_tag = body.kind == BodyKind::TimeSpanCtor ? Tag::Empty : tag_for(fn.signature.result);

        std::vector<bool> visited(code.size(), false);
        std::vector<std::vector<Tag>> entry_stacks(code.size());
        std::vector<size_t> worklist{0};
        visited[0] = true;

        const auto enqueue = [&](size_t target, const std::vector<Tag>& st) {
            require(target < code.size(), "Stopwatch branch out of bounds");
            if (!visited[target]) {
                visited[target] = true;
                entry_stacks[target] = st;
                worklist.push_back(target);
            } else {
                require(entry_stacks[target] == st, "Stopwatch stack merge mismatch");
            }
        };

        while (!worklist.empty()) {
            const size_t pc = worklist.back();
            worklist.pop_back();
            auto st = entry_stacks[pc];
            const auto& ins = code[pc];
            const auto push = [&](Tag t) {
                require(st.size() < method.max_stack && st.size() < 16, "Stopwatch verify stack overflow");
                st.push_back(t);
            };
            const auto pop = [&]() -> Tag {
                require(!st.empty(), "Stopwatch verify stack underflow");
                const Tag t = st.back();
                st.pop_back();
                return t;
            };
            bool fallthrough = true;
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: {
                const size_t idx = ins.op - 0x02u;
                require(idx < arg_tags.size(), "Stopwatch verify argument out of range");
                push(arg_tags[idx]);
                break;
            }
            case 0x06:
                require(body.has_i64_local, "Stopwatch verify ldloc.0");
                push(Tag::I64);
                break;
            case 0x0a:
                require(body.has_i64_local && pop() == Tag::I64, "Stopwatch verify stloc.0");
                break;
            case 0x12:
                require(body.has_i64_local && ins.operand == 0, "Stopwatch verify ldloca.s");
                push(Tag::LocalInt64Ptr);
                break;
            case 0x16: case 0x17: case 0x1f: case 0x20:
                push(Tag::I32);
                break;
            case 0x21:
                push(Tag::I64);
                break;
            case 0x23:
                push(Tag::F64);
                break;
            case 0x25:
                require(!st.empty(), "Stopwatch verify dup");
                push(st.back());
                break;
            case 0x26:
                pop();
                break;
            case 0x2b: case 0x38:
                enqueue(ins.target, st);
                fallthrough = false;
                break;
            case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                const Tag c = pop();
                require(c == Tag::I32 || c == Tag::I64, "Stopwatch verify branch cond");
                enqueue(ins.target, st);
                break;
            }
            case 0x58: case 0x59: case 0x5a: case 0x5b: {
                const Tag r = pop();
                const Tag l = pop();
                require(l == r && (l == Tag::I64 || l == Tag::F64), "Stopwatch verify arith");
                push(l);
                break;
            }
            case 0x6a: {
                const Tag v = pop();
                require(v == Tag::I32 || v == Tag::I64 || v == Tag::F64, "Stopwatch verify conv.i8");
                push(Tag::I64);
                break;
            }
            case 0x6c: {
                const Tag v = pop();
                require(v == Tag::I32 || v == Tag::I64 || v == Tag::F64, "Stopwatch verify conv.r8");
                push(Tag::F64);
                break;
            }
            case 0xe0:
                require(pop() == Tag::LocalInt64Ptr, "Stopwatch verify conv.u");
                push(Tag::LocalInt64Ptr);
                break;
            case 0x7b:
                require(pop() == Tag::Stopwatch, "Stopwatch verify ldfld receiver");
                if (ins.operand == field_elapsed_ || ins.operand == field_start_) push(Tag::I64);
                else if (ins.operand == field_running_) push(Tag::I32);
                else require(false, "Stopwatch verify unknown ldfld");
                break;
            case 0x7d: {
                const Tag v = pop();
                const Tag o = pop();
                if (body.kind == BodyKind::TimeSpanCtor) {
                    require(o == Tag::TimeSpanThis && ins.operand == field_timespan_ticks_ && v == Tag::I64,
                            "TimeSpan verify stfld");
                } else {
                    require(o == Tag::Stopwatch, "Stopwatch verify stfld receiver");
                    if (ins.operand == field_elapsed_ || ins.operand == field_start_) require(v == Tag::I64, "stfld i64");
                    else if (ins.operand == field_running_) require(v == Tag::I32, "stfld bool");
                    else require(false, "Stopwatch verify unknown stfld");
                }
                break;
            }
            case 0x7e:
                if (ins.operand == field_frequency_) push(Tag::I64);
                else if (ins.operand == field_high_res_) push(Tag::I32);
                else if (ins.operand == field_tick_freq_) push(Tag::F64);
                else require(false, "Stopwatch verify unknown ldsfld");
                break;
            case 0x80: {
                require(body.kind == BodyKind::Cctor, "Stopwatch verify stsfld outside .cctor");
                const Tag v = pop();
                if (ins.operand == field_frequency_) require(v == Tag::I64, "stsfld Frequency");
                else if (ins.operand == field_high_res_) require(v == Tag::I32, "stsfld IsHighResolution");
                else if (ins.operand == field_tick_freq_) require(v == Tag::F64, "stsfld s_tickFrequency");
                else require(false, "Stopwatch verify unknown stsfld");
                break;
            }
            case 0x28: case 0x6f:
                if (ins.op == 0x28 && ((qpc_method_ && ins.operand == qpc_method_->token) ||
                                       (qpf_method_ && ins.operand == qpf_method_->token))) {
                    require(body.has_i64_local && pop() == Tag::LocalInt64Ptr, "Stopwatch verify QPC arg");
                    push(Tag::I32);
                    break;
                }
                {
                    const auto it = by_token_.find(ins.operand);
                    require(it != by_token_.end(), "Stopwatch verify callee");
                    const auto& child = bodies_.at(it->second);
                    const auto& csig = child.fn.signature;
                    require((ins.op == 0x6f) ? csig.instance : true, "Stopwatch verify callvirt static");
                    for (auto pit = csig.parameters.rbegin(); pit != csig.parameters.rend(); ++pit) {
                        require(pop() == tag_for(*pit), "Stopwatch verify call arg");
                    }
                    if (csig.instance) {
                        require(pop() == (child.kind == BodyKind::TimeSpanCtor ? Tag::TimeSpanThis : Tag::Stopwatch),
                                "Stopwatch verify call receiver");
                    }
                    if (csig.result.kind != Kind::Void) push(tag_for(csig.result));
                }
                break;
            case 0x73: {
                const auto it = by_token_.find(ins.operand);
                require(it != by_token_.end(), "Stopwatch verify newobj");
                const auto& ctor = bodies_.at(it->second);
                if (ctor.kind == BodyKind::Ctor) {
                    push(Tag::Stopwatch);
                } else if (ctor.kind == BodyKind::TimeSpanCtor) {
                    require(pop() == Tag::I64, "Stopwatch verify TimeSpan newobj arg");
                    push(Tag::TimeSpan);
                } else {
                    require(false, "Stopwatch verify unsupported newobj");
                }
                break;
            }
            case 0x2a:
                if (ret_tag == Tag::Empty) require(st.empty(), "Stopwatch verify void ret");
                else require(st.size() == 1 && st.back() == ret_tag, "Stopwatch verify value ret");
                fallthrough = false;
                break;
            default:
                require(false, "Stopwatch verify unsupported opcode");
            }
            if (fallthrough) {
                require(pc + 1 < code.size(), "Stopwatch verify fallthrough");
                enqueue(pc + 1, st);
            }
        }
    }
}

Number LinkedStopwatch::execute(Storage& storage, StopwatchStatics& statics, uint32_t receiver,
                                const std::array<Number, 2>& args, size_t arg_count, uint64_t& budget,
                                uint32_t depth, Trace* trace) const {
    using namespace stopwatch_il;
    if (trace) trace->count = 0;
    if (is_field_) throw StorageError{3, "Stopwatch field cannot execute as call"};
    const auto& entry = bodies_.at(entry_index_);
    if (arg_count != entry.fn.signature.parameters.size()) {
        throw StorageError{3, "Stopwatch argument count mismatch"};
    }
    std::array<Slot, 3> slots{};
    size_t n = 0;
    uint32_t created = 0;
    if (entry.kind == BodyKind::Ctor) {
        if (receiver != 0) throw StorageError{3, "Stopwatch constructor received existing instance"};
        created = storage.new_stopwatch();
        slots[n++] = {Tag::Stopwatch, created};
    } else if (entry.fn.signature.instance) {
        if (!receiver) throw StorageError{6, "System.NullReferenceException"};
        if (!storage.is_stopwatch(receiver)) throw StorageError{3, "invalid Stopwatch receiver"};
        slots[n++] = {Tag::Stopwatch, receiver};
    } else if (receiver != 0) {
        throw StorageError{3, "static Stopwatch call received instance"};
    }
    for (size_t i = 0; i < arg_count; ++i) {
        if (entry.fn.signature.parameters[i].kind != Kind::I64 || args[i].kind != Kind::I64) {
            throw StorageError{3, "Stopwatch argument kind mismatch"};
        }
        slots[n++] = {Tag::I64, args[i].bits};
    }
    Activation act{*this, &storage, statics, budget, trace};
    const auto out = act.run(entry_index_, slots, n, depth);
    if (entry.kind == BodyKind::Ctor) return {Kind::Stopwatch, created};
    switch (entry.fn.signature.result.kind) {
    case Kind::Void: return {Kind::Void, 0};
    case Kind::I32: return {Kind::I32, static_cast<uint32_t>(out.bits) & 0xffu};
    case Kind::I64: return {Kind::I64, out.bits};
    case Kind::TimeSpan: return {Kind::TimeSpan, out.bits};
    case Kind::Stopwatch: return {Kind::Stopwatch, static_cast<uint32_t>(out.bits)};
    default: throw StorageError{3, "unexpected Stopwatch result kind"};
    }
}

Number LinkedStopwatch::read_field(StopwatchStatics& statics, uint64_t& budget, uint32_t depth,
                                   Trace* trace, bool& ran_cctor) const {
    using namespace stopwatch_il;
    if (trace) trace->count = 0;
    ran_cctor = false;
    if (!is_field_) throw StorageError{3, "Stopwatch method cannot read as field"};
    if (!statics.initialized) {
        if (!depth) throw ir::Error{7, cctor().token, 0, "Stopwatch call depth", core_image_};
        Activation act{*this, nullptr, statics, budget, trace};
        act.in_cctor = true;
        act.staged = StopwatchStatics{};
        const std::array<Slot, 3> no_args{};
        const auto out = act.run(cctor_index_, no_args, 0, depth);
        require(out.tag == Tag::Empty, "invalid Stopwatch .cctor result");
        act.staged.initialized = true;
        statics = act.staged;
        ran_cctor = true;
    }
    if (field_token_ == field_frequency_) {
        return {Kind::I64, static_cast<uint64_t>(statics.frequency)};
    }
    if (field_token_ == field_high_res_) {
        return {Kind::I32, statics.is_high_resolution ? 1u : 0u};
    }
    throw StorageError{3, "invalid Stopwatch static field"};
}

}  // namespace novaclr::vm::typed
