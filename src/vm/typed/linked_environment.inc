// Included at the bottom of managed_calls.cpp so the image-owned Environment IL
// graph outlives every call site and Win32 headers never leak macros.
#include "metadata/user_string.h"
#include "vm/typed/linked_environment.h"
#include "vm/typed/linked_signature.h"

#include <atomic>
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
namespace environment_il {

inline void require(bool condition, const char* reason) {
    if (!condition) throw metadata::ParseError{5, 0, reason};
}

inline void check_image(const Module& core) {
    constexpr std::string_view hash = sizeof(void*) == 8
        ? "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
        : "d905ac7b156baf8de3e698f8d55ab615efe10f31945b8cb109e52c02dbc5aa9f";
    constexpr auto hex = "0123456789abcdef";
    size_t i = 0;
    require(linked_core_module(core), "invalid Environment implementation");
    for (const auto b : core.image.sha256) {
        require(hash[i++] == hex[b >> 4] && hash[i++] == hex[b & 15], "unverified Environment layout");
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
            require(!found, "ambiguous CoreLib Environment helper type");
            found = 0x02000000u | rid;
        }
    }
    require(found != 0, "missing CoreLib Environment helper type");
    return found;
}

inline uint32_t find_nested_type(const Module& core, uint32_t enclosing, std::string_view name) {
    const auto& t = core.tables;
    uint32_t found = 0;
    for (uint32_t row = 1; row <= t.count(41); ++row) {
        if ((0x02000000u | t.get(41, row, 1)) != enclosing) continue;
        const uint32_t nested_rid = t.get(41, row, 0);
        if (t.string(t.get(2, nested_rid, 1)) == name && t.string(t.get(2, nested_rid, 2)).empty()) {
            require(!found, "ambiguous CoreLib nested Environment type");
            found = 0x02000000u | nested_rid;
        }
    }
    require(found != 0, "missing CoreLib nested Environment type");
    return found;
}

inline void check_impl_map(const Module& core, const Method& method, uint32_t owner_token,
                           std::string_view expected_name, uint16_t expected_flags,
                           const std::vector<uint8_t>& expected_sig,
                           std::string_view expected_import, std::string_view expected_module) {
    const auto& t = core.tables;
    const uint32_t rid = method.token & 0xffffffu;
    require((method.token >> 24) == 6 && rid && rid <= core.image.methods.size() &&
            &core.image.methods.at(rid - 1) == &method &&
            core.owners.at(method.token) == owner_token &&
            method.name == expected_name && t.string(t.get(6, rid, 3)) == expected_name &&
            method.flags == expected_flags && t.get(6, rid, 2) == expected_flags &&
            method.impl_flags == 0x0080u && t.get(6, rid, 1) == 0x0080u &&
            !method.rva && !t.get(6, rid, 0) && !method.il_size && !method.has_sections &&
            method.calling_convention == 0,
            "invalid Environment service declaration");
    const auto sig = t.blob(t.get(6, rid, 4));
    require(sig.offset == method.signature_offset && sig.size == method.signature_size &&
            blob_equals_vec(core, sig, expected_sig), "invalid Environment service signature");
    const uint32_t coded_member = (rid << 1) | 1u;
    bool found = false;
    for (uint32_t row = 1; row <= t.count(28); ++row) {
        if (t.get(28, row, 1) != coded_member) continue;
        require(!found, "duplicate Environment service ImplMap");
        const uint32_t map_flags = t.get(28, row, 0);
        const auto import_name = t.string(t.get(28, row, 2));
        const uint32_t mod_rid = t.get(28, row, 3);
        require(mod_rid && mod_rid <= t.count(26), "invalid Environment service ModuleRef");
        const auto mod_name = t.string(t.get(26, mod_rid, 0));
        require(map_flags == 0x0101u && import_name == expected_import &&
                ascii_iequals(mod_name, expected_module),
                "invalid Environment service ImplMap target");
        found = true;
    }
    require(found, "missing Environment service ImplMap");
}

inline int32_t query_processor_count() {
#if defined(_WIN32)
    DWORD_PTR affinity = 0, system = 0;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &affinity, &system)) {
        throw StorageError{5, "unavailable process affinity"};
    }
    uint32_t count = 0;
    for (; affinity; affinity &= affinity - 1) ++count;
    if (!count) count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (!count || count > static_cast<uint32_t>(INT32_MAX)) {
        throw StorageError{5, "unavailable processor count"};
    }
    return static_cast<int32_t>(count);
#else
    return 1;
#endif
}

inline uint64_t query_tick_count64() {
#if defined(_WIN32)
    return static_cast<uint64_t>(GetTickCount64());
#else
    const auto elapsed = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
#endif
}

inline uint32_t query_process_id() {
#if defined(_WIN32)
    return static_cast<uint32_t>(GetCurrentProcessId());
#else
    return 1u;
#endif
}

inline int32_t query_system_page_size() {
#if defined(_WIN32)
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    if (!info.dwPageSize || info.dwPageSize > static_cast<DWORD>(INT32_MAX)) {
        throw StorageError{5, "unavailable system page size"};
    }
    return static_cast<int32_t>(info.dwPageSize);
#else
    return 4096;
#endif
}

enum class Tag : uint8_t {
    Empty,
    I32,
    I64,
    String,
    SystemInfoValue,
    LocalSystemInfoPtr,
};

struct Slot {
    Tag tag = Tag::Empty;
    uint64_t bits = 0;
};

}  // namespace environment_il

struct LinkedEnvironment::Activation {
    const LinkedEnvironment& graph;
    EnvironmentStatics& statics;
    uint64_t& budget;
    Trace* trace;
    const InternString& intern;
    bool in_cctor = false;
    int32_t staged_processor_count = 0;

    void emit(const Method& caller, const Instruction& ins, const Method& callee, const char* stage) {
        if (!trace) return;
        if (trace->count >= trace->events.size()) {
            throw ir::Error{7, caller.token, ins.il, "Environment trace limit", graph.core_image_};
        }
        trace->events[trace->count++] = {&caller, &ins, &callee, stage};
    }

    void ensure_cctor(const Method& caller, const Instruction& ins, uint32_t depth) {
        if (statics.cctor_initialized || in_cctor) return;
        if (depth <= 1) {
            throw ir::Error{7, caller.token, ins.il, "Environment call depth", graph.core_image_};
        }
        const auto& cctor_body = graph.bodies_.at(graph.cctor_index_);
        const auto& cctor_method = *cctor_body.fn.method;
        emit(caller, ins, cctor_method, "enter");
        in_cctor = true;
        staged_processor_count = 0;
        try {
            const auto out = run(graph.cctor_index_, depth - 1);
            environment_il::require(out.tag == environment_il::Tag::Empty, "invalid Environment .cctor result");
            statics.processor_count = staged_processor_count;
            statics.cctor_initialized = true;
            in_cctor = false;
        } catch (...) {
            in_cctor = false;
            throw;
        }
        emit(caller, ins, cctor_method, "return");
    }

    environment_il::Slot run(size_t body_index, uint32_t depth) {
        using namespace environment_il;
        const auto& body = graph.bodies_.at(body_index);
        const auto& fn = body.fn;
        const auto& method = *fn.method;
        if (!depth) throw ir::Error{7, method.token, 0, "Environment call depth", graph.core_image_};

        std::array<Slot, 16> stack{};
        size_t top = 0;
        int32_t local_i32 = 0;
        int32_t local_sysinfo_page_size = 0;

        const auto push = [&](Slot slot, uint32_t il) {
            if (top >= method.max_stack || top >= stack.size()) {
                throw ir::Error{3, method.token, il, "Environment stack overflow", graph.core_image_};
            }
            stack[top++] = slot;
        };
        const auto pop = [&](uint32_t il) -> Slot {
            if (!top) throw ir::Error{3, method.token, il, "Environment stack underflow", graph.core_image_};
            return stack[--top];
        };

        const auto& code = fn.code;
        size_t pc = 0;
        while (pc < code.size()) {
            const auto& ins = code[pc];
            if (!budget) throw ir::Error{7, method.token, ins.il, "Environment instruction budget", graph.core_image_};
            --budget;
            size_t next_pc = pc + 1;
            switch (ins.op) {
            case 0x06:
                if (body.local == LocalKind::I32) {
                    push({Tag::I32, static_cast<uint32_t>(local_i32)}, ins.il);
                } else if (body.local == LocalKind::SystemInfo) {
                    push({Tag::SystemInfoValue, static_cast<uint32_t>(local_sysinfo_page_size)}, ins.il);
                } else {
                    require(false, "Environment unexpected ldloc.0");
                }
                break;
            case 0x0a: {
                require(body.local == LocalKind::I32, "Environment unexpected stloc.0");
                const auto v = pop(ins.il);
                require(v.tag == Tag::I32, "Environment stloc.0 type mismatch");
                local_i32 = static_cast<int32_t>(static_cast<uint32_t>(v.bits));
                break;
            }
            case 0x12:
                require(body.local == LocalKind::SystemInfo && ins.operand == 0, "Environment unexpected ldloca.s");
                push({Tag::LocalSystemInfoPtr, 0}, ins.il);
                break;
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
                push({Tag::I32, ins.op - 0x16u}, ins.il);
                break;
            case 0x1f: case 0x20:
                push({Tag::I32, ins.operand}, ins.il);
                break;
            case 0x25:
                require(top > 0, "Environment dup underflow");
                push(stack[top - 1], ins.il);
                break;
            case 0x2b: case 0x38:
                require(ins.target < code.size(), "Environment invalid branch target");
                next_pc = ins.target;
                break;
            case 0x2c: case 0x39: case 0x2d: case 0x3a: {
                const auto cond = pop(ins.il);
                require(cond.tag == Tag::I32, "Environment branch condition mismatch");
                const bool truthy = static_cast<uint32_t>(cond.bits) != 0;
                const bool branch_true = (ins.op == 0x2d || ins.op == 0x3a);
                require(ins.target < code.size(), "Environment invalid branch target");
                if (truthy == branch_true) next_pc = ins.target;
                break;
            }
            case 0x69: {
                const auto v = pop(ins.il);
                require(v.tag == Tag::I64 || v.tag == Tag::I32, "Environment conv.i4 mismatch");
                push({Tag::I32, static_cast<uint32_t>(v.bits)}, ins.il);
                break;
            }
            case 0xe0: {
                const auto v = pop(ins.il);
                require(v.tag == Tag::LocalSystemInfoPtr, "Environment conv.u mismatch");
                push(v, ins.il);
                break;
            }
            case 0xfe01: {
                const auto rhs = pop(ins.il);
                const auto lhs = pop(ins.il);
                require(lhs.tag == Tag::I32 && rhs.tag == Tag::I32, "Environment ceq mismatch");
                push({Tag::I32, static_cast<uint32_t>(lhs.bits) == static_cast<uint32_t>(rhs.bits) ? 1u : 0u}, ins.il);
                break;
            }
            case 0x72: {
                const auto it = graph.user_strings_.find(ins.operand);
                require(it != graph.user_strings_.end() && static_cast<bool>(intern), "Environment ldstr mismatch");
                push({Tag::String, intern(it->second)}, ins.il);
                break;
            }
            case 0x7b: {
                const auto val = pop(ins.il);
                require(val.tag == Tag::SystemInfoValue && ins.operand == graph.field_sysinfo_page_size_,
                        "Environment ldfld mismatch");
                push({Tag::I32, static_cast<uint32_t>(val.bits)}, ins.il);
                break;
            }
            case 0x7e: {
                ensure_cctor(method, ins, depth);
                if (ins.is_volatile) std::atomic_thread_fence(std::memory_order_acquire);
                if (ins.operand == graph.field_processor_count_) {
                    const int32_t v = in_cctor ? staged_processor_count : statics.processor_count;
                    push({Tag::I32, static_cast<uint32_t>(v)}, ins.il);
                } else if (ins.operand == graph.field_process_id_) {
                    push({Tag::I32, static_cast<uint32_t>(statics.process_id)}, ins.il);
                } else if (ins.operand == graph.field_page_size_) {
                    push({Tag::I32, static_cast<uint32_t>(statics.system_page_size)}, ins.il);
                } else {
                    require(false, "Environment unexpected ldsfld");
                }
                break;
            }
            case 0x80: {
                const auto val = pop(ins.il);
                require(val.tag == Tag::I32, "Environment stsfld type mismatch");
                const int32_t v = static_cast<int32_t>(static_cast<uint32_t>(val.bits));
                if (ins.is_volatile) std::atomic_thread_fence(std::memory_order_release);
                if (ins.operand == graph.field_processor_count_) {
                    require(body.kind == BodyKind::Cctor && in_cctor, "Environment ProcessorCount stsfld outside .cctor");
                    staged_processor_count = v;
                } else if (ins.operand == graph.field_process_id_) {
                    require(body.kind == BodyKind::GetProcessIdProp, "Environment s_processId stsfld mismatch");
                    statics.process_id = v;
                } else if (ins.operand == graph.field_page_size_) {
                    require(body.kind == BodyKind::GetSystemPageSizeProp, "Environment s_systemPageSize stsfld mismatch");
                    statics.system_page_size = v;
                } else {
                    require(false, "Environment unexpected stsfld");
                }
                break;
            }
            case 0x28: {
                if (graph.svc_processor_count_ && ins.operand == graph.svc_processor_count_->token) {
                    const int32_t count = query_processor_count();
                    emit(method, ins, *graph.svc_processor_count_, "service");
                    push({Tag::I32, static_cast<uint32_t>(count)}, ins.il);
                    break;
                }
                if (graph.svc_tick_count64_ && ins.operand == graph.svc_tick_count64_->token) {
                    const uint64_t ticks = query_tick_count64();
                    emit(method, ins, *graph.svc_tick_count64_, "service");
                    push({Tag::I64, ticks}, ins.il);
                    break;
                }
                if (graph.svc_process_id_ && ins.operand == graph.svc_process_id_->token) {
                    const uint32_t pid = query_process_id();
                    emit(method, ins, *graph.svc_process_id_, "service");
                    push({Tag::I32, pid}, ins.il);
                    break;
                }
                if (graph.svc_system_info_ && ins.operand == graph.svc_system_info_->token) {
                    const auto ptr = pop(ins.il);
                    require(ptr.tag == Tag::LocalSystemInfoPtr && body.local == LocalKind::SystemInfo,
                            "Environment GetSystemInfo pointer mismatch");
                    local_sysinfo_page_size = query_system_page_size();
                    emit(method, ins, *graph.svc_system_info_, "service");
                    break;
                }
                const auto it = graph.by_token_.find(ins.operand);
                require(it != graph.by_token_.end(), "Environment unexpected call target");
                const auto& child = graph.bodies_.at(it->second);
                emit(method, ins, *child.fn.method, "enter");
                const auto res = run(it->second, depth - 1);
                emit(method, ins, *child.fn.method, "return");
                if (child.fn.signature.result.kind != Kind::Void) push(res, ins.il);
                break;
            }
            case 0x2a: {
                if (fn.signature.result.kind == Kind::Void) {
                    require(top == 0, "Environment void return stack mismatch");
                    return {Tag::Empty, 0};
                }
                require(top == 1, "Environment non-void return stack mismatch");
                return pop(ins.il);
            }
            default:
                throw metadata::ParseError{5, 0, "unsupported Environment IL instruction"};
            }
            pc = next_pc;
        }
        throw metadata::ParseError{5, 0, "missing Environment return"};
    }
};

LinkedEnvironment::LinkedEnvironment(const Module& core, uint32_t target_token, uint32_t owner_token)
    : core_image_(&core.image) {
    using namespace environment_il;
    check_image(core);

    const auto& t = core.tables;
    const uint32_t owner_row = owner_token & 0xffffffu;
    const auto& cls = core.classes.at(owner_token);
    require((owner_token >> 24) == 2 && owner_row && owner_row <= t.count(2) &&
            !cls.value_type && !cls.generic && !cls.is_interface && cls.sealed && cls.abstract &&
            cls.initializer != 0 &&
            t.string(t.get(2, owner_row, 1)) == "Environment" &&
            t.string(t.get(2, owner_row, 2)) == "System" &&
            (t.get(2, owner_row, 0) & 0x0010019fu) == 0x00100181u &&
            (cls.base >> 24) == 2 && t.get(2, owner_row, 3) == ((cls.base & 0xffffffu) << 2),
            "invalid Environment TypeDef");
    const uint32_t object_row = cls.base & 0xffffffu;
    require(t.string(t.get(2, object_row, 1)) == "Object" &&
            t.string(t.get(2, object_row, 2)) == "System" &&
            !t.get(2, object_row, 3), "invalid Environment base type");

    const uint32_t volatile_type = find_type(core, "System.Runtime.CompilerServices", "IsVolatile");
    std::vector<uint8_t> sig_volatile_i32{0x06, 0x1f};
    require(encode_type_def_coded(volatile_type, sig_volatile_i32), "invalid IsVolatile coded token");
    sig_volatile_i32.push_back(0x08);

    const uint32_t first_field = t.get(2, owner_row, 4);
    const uint32_t end_field = owner_row == t.count(2) ? t.count(4) + 1 : t.get(2, owner_row + 1, 4);
    require(first_field && end_field >= first_field, "invalid Environment field range");
    for (uint32_t rid = first_field; rid < end_field; ++rid) {
        const uint32_t tok = 0x04000000u | rid;
        require(core.owners.at(tok) == owner_token, "inconsistent Environment field owner");
        const uint32_t flags = t.get(4, rid, 0);
        const auto name = t.string(t.get(4, rid, 1));
        const auto sig = t.blob(t.get(4, rid, 2));
        if (name == "<ProcessorCount>k__BackingField") {
            require(!field_processor_count_ && flags == 0x0031u && blob_equals(core, sig, {0x06, 0x08}),
                    "invalid ProcessorCount backing field");
            field_processor_count_ = tok;
        } else if (name == "s_processId") {
            require(!field_process_id_ && flags == 0x0011u && blob_equals_vec(core, sig, sig_volatile_i32),
                    "invalid s_processId field");
            field_process_id_ = tok;
        } else if (name == "s_systemPageSize") {
            require(!field_page_size_ && flags == 0x0011u && blob_equals_vec(core, sig, sig_volatile_i32),
                    "invalid s_systemPageSize field");
            field_page_size_ = tok;
        }
    }
    require(field_processor_count_ && field_process_id_ && field_page_size_,
            "incomplete Environment static field layout");

    const uint32_t interop_type = find_type(core, "", "Interop");
    const uint32_t kernel32_type = find_nested_type(core, interop_type, "Kernel32");
    const uint32_t sysinfo_type = find_nested_type(core, kernel32_type, "SYSTEM_INFO");
    const uint32_t si_row = sysinfo_type & 0xffffffu;
    const auto& si_cls = core.classes.at(sysinfo_type);
    require(si_cls.sealed && !si_cls.generic && (si_cls.base >> 24) == 2 &&
            t.string(t.get(2, si_cls.base & 0xffffffu, 1)) == "ValueType" &&
            t.string(t.get(2, si_cls.base & 0xffffffu, 2)) == "System", "invalid SYSTEM_INFO type");
    const uint32_t si_f0 = t.get(2, si_row, 4);
    const uint32_t si_f1 = si_row == t.count(2) ? t.count(4) + 1 : t.get(2, si_row + 1, 4);
    for (uint32_t rid = si_f0; rid < si_f1; ++rid) {
        if (t.string(t.get(4, rid, 1)) != "dwPageSize") continue;
        require(!field_sysinfo_page_size_ && t.get(4, rid, 0) == 0x0003u &&
                blob_equals(core, t.blob(t.get(4, rid, 2)), {0x06, 0x08}), "invalid SYSTEM_INFO.dwPageSize");
        field_sysinfo_page_size_ = 0x04000000u | rid;
    }
    require(field_sysinfo_page_size_ != 0, "missing SYSTEM_INFO.dwPageSize");

    std::vector<uint8_t> local_sysinfo_sig{0x07, 0x01, 0x11};
    require(encode_type_def_coded(sysinfo_type, local_sysinfo_sig), "invalid SYSTEM_INFO local sig");
    std::vector<uint8_t> get_sysinfo_sig{0x00, 0x01, 0x01, 0x0f, 0x11};
    require(encode_type_def_coded(sysinfo_type, get_sysinfo_sig), "invalid GetSystemInfo sig");

    const metadata::UserStringHeap user_strings(core.pe);

    const auto bind_body = [&](uint32_t token) -> size_t {
        const auto existing = by_token_.find(token);
        if (existing != by_token_.end()) return existing->second;
        require(bodies_.size() < 8, "Environment call graph too large");
        const uint32_t rid = token & 0xffffffu;
        require((token >> 24) == 6 && rid && rid <= core.image.methods.size(), "expected Environment MethodDef");
        const auto& method = core.image.methods.at(rid - 1);
        const uint32_t declaring = core.owners.at(token);
        const auto sig = t.blob(t.get(6, rid, 4));
        require(method.token == token && declaring == owner_token && method.type == "System.Environment" &&
                method.name == t.string(t.get(6, rid, 3)) &&
                method.flags == t.get(6, rid, 2) && method.impl_flags == t.get(6, rid, 1) &&
                method.rva && method.rva == t.get(6, rid, 0) &&
                sig.offset == method.signature_offset && sig.size == method.signature_size,
                "invalid Environment MethodDef");

        Body body;
        body.fn.method = &method;
        body.fn.owner = declaring;
        body.fn.origin = &core.image;
        uint16_t expected_impl = 0;

        if (method.name == ".cctor") {
            require(token == cls.initializer && method.flags == 0x1891u &&
                    blob_equals(core, sig, {0x00, 0x00, 0x01}), "invalid Environment..cctor");
            body.kind = BodyKind::Cctor;
            body.fn.signature = {{Kind::Void}, {}, false};
        } else if (method.name == "get_ProcessorCount") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x08}), "invalid get_ProcessorCount");
            body.kind = BodyKind::GetProcessorCountProp;
            body.fn.signature = {{Kind::I32}, {}, false};
        } else if (method.name == "get_HasShutdownStarted") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x02}), "invalid get_HasShutdownStarted");
            body.kind = BodyKind::GetHasShutdownStarted;
            body.fn.signature = {{Kind::I32}, {}, false};
        } else if (method.name == "get_ProcessId") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x08}), "invalid get_ProcessId");
            body.kind = BodyKind::GetProcessIdProp;
            body.fn.signature = {{Kind::I32}, {}, false};
            body.local = LocalKind::I32;
        } else if (method.name == "GetProcessId") {
            expected_impl = 0x0008u; // MethodImplAttributes.NoInlining
            require(method.flags == 0x0091u && blob_equals(core, sig, {0x00, 0x00, 0x08}), "invalid GetProcessId");
            body.kind = BodyKind::GetProcessIdHelper;
            body.fn.signature = {{Kind::I32}, {}, false};
        } else if (method.name == "get_Is64BitProcess") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x02}), "invalid get_Is64BitProcess");
            body.kind = BodyKind::GetIs64BitProcess;
            body.fn.signature = {{Kind::I32}, {}, false};
        } else if (method.name == "get_Is64BitOperatingSystem") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x02}), "invalid get_Is64BitOperatingSystem");
            body.kind = BodyKind::GetIs64BitOperatingSystem;
            body.fn.signature = {{Kind::I32}, {}, false};
        } else if (method.name == "get_NewLine") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x0e}), "invalid get_NewLine");
            body.kind = BodyKind::GetNewLine;
            body.fn.signature = {{Kind::String}, {}, false};
        } else if (method.name == "get_SystemPageSize") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x08}), "invalid get_SystemPageSize");
            body.kind = BodyKind::GetSystemPageSizeProp;
            body.fn.signature = {{Kind::I32}, {}, false};
            body.local = LocalKind::I32;
        } else if (method.name == "GetSystemPageSize") {
            require(method.flags == 0x0091u && blob_equals(core, sig, {0x00, 0x00, 0x08}), "invalid GetSystemPageSize");
            body.kind = BodyKind::GetSystemPageSizeHelper;
            body.fn.signature = {{Kind::I32}, {}, false};
            body.local = LocalKind::SystemInfo;
        } else if (method.name == "get_TickCount") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x08}), "invalid get_TickCount");
            body.kind = BodyKind::GetTickCount;
            body.fn.signature = {{Kind::I32}, {}, false};
        } else if (method.name == "get_TickCount64") {
            require(method.flags == 0x0896u && blob_equals(core, sig, {0x00, 0x00, 0x0a}), "invalid get_TickCount64");
            body.kind = BodyKind::GetTickCount64;
            body.fn.signature = {{Kind::I64}, {}, false};
        } else {
            require(false, "unsupported Environment method");
        }
        require(method.impl_flags == expected_impl, "unexpected Environment MethodImpl flags");

        const auto header = core.pe.method_body(method.rva, t.offset(6, rid, 0),
                                                {t.count(1), t.count(2), t.count(27)});
        require(!method.has_sections && !header.has_sections &&
                method.il_size && method.il_size <= 128 &&
                header.il.offset == method.il_offset && header.il.size == method.il_size &&
                header.max_stack == method.max_stack && method.max_stack <= 16 &&
                header.local_signature == method.local_signature,
                "invalid Environment IL body");
        if (body.local == LocalKind::None) {
            require(!method.local_count && !method.local_signature, "unexpected Environment locals");
        } else {
            const uint32_t lrid = method.local_signature & 0xffffffu;
            require((method.local_signature >> 24) == 17 && lrid && lrid <= t.count(17) && method.local_count == 1,
                    "invalid Environment local signature token");
            const auto lblob = t.blob(t.get(17, lrid, 0));
            if (body.local == LocalKind::I32) {
                require(blob_equals(core, lblob, {0x07, 0x01, 0x08}), "invalid Environment I32 local signature");
            } else {
                require(blob_equals_vec(core, lblob, local_sysinfo_sig), "invalid Environment SYSTEM_INFO local signature");
            }
        }
        decode(core, body.fn);
        for (const auto& ins : body.fn.code) {
            require(!ins.constraint && !ins.tail && !ins.read_only && !ins.alignment,
                    "unsupported Environment IL prefix");
            if (ins.is_volatile) {
                require((ins.op == 0x7e || ins.op == 0x80) &&
                        (ins.operand == field_process_id_ || ins.operand == field_page_size_),
                        "unexpected volatile prefix in Environment IL");
            }
            if (ins.op == 0x72) {
                require(body.kind == BodyKind::GetNewLine, "unexpected ldstr outside get_NewLine");
                const auto text = user_strings.read_with_control_flags(ins.operand, method.il_offset + ins.il + 1, 16);
                require(!text.empty() && text.size() <= 4, "unexpected Environment.NewLine string length");
                user_strings_.emplace(ins.operand, text);
            }
        }
        bytes_ += method.il_size;
        const size_t index = bodies_.size();
        bodies_.push_back(std::move(body));
        by_token_.emplace(token, index);
        return index;
    };

    cctor_index_ = bind_body(cls.initializer);
    entry_index_ = bind_body(target_token);
    const auto& root = bodies_.at(entry_index_);
    require(root.kind != BodyKind::Cctor && root.kind != BodyKind::GetProcessIdHelper &&
            root.kind != BodyKind::GetSystemPageSizeHelper, "non-public Environment entry");
    signature_ = root.fn.signature;

    // Transitively bind CoreLib IL callees and check OS/QCall service ImplMaps.
    for (size_t idx = 0; idx < bodies_.size(); ++idx) {
        const auto code_size = bodies_[idx].fn.code.size();
        for (size_t i = 0; i < code_size; ++i) {
            const auto ins = bodies_[idx].fn.code[i];
            if (ins.op != 0x28) continue;
            const uint32_t callee = ins.operand;
            const uint32_t rid = callee & 0xffffffu;
            require((callee >> 24) == 6 && rid && rid <= core.image.methods.size(), "invalid Environment callee token");
            const auto& m = core.image.methods.at(rid - 1);
            const uint32_t m_owner = core.owners.at(callee);
            if (m_owner == owner_token && m.name == "GetProcessorCount") {
                check_impl_map(core, m, owner_token, "GetProcessorCount", 0x2091u,
                               {0x00, 0x00, 0x08}, "Environment_GetProcessorCount", "QCall");
                svc_processor_count_ = &m;
                continue;
            }
            if (m_owner == kernel32_type) {
                if (m.name == "GetTickCount64") {
                    check_impl_map(core, m, kernel32_type, "GetTickCount64", 0x2093u,
                                   {0x00, 0x00, 0x0b}, "GetTickCount64", "kernel32.dll");
                    svc_tick_count64_ = &m;
                } else if (m.name == "GetCurrentProcessId") {
                    check_impl_map(core, m, kernel32_type, "GetCurrentProcessId", 0x2093u,
                                   {0x00, 0x00, 0x09}, "GetCurrentProcessId", "kernel32.dll");
                    svc_process_id_ = &m;
                } else if (m.name == "GetSystemInfo") {
                    check_impl_map(core, m, kernel32_type, "GetSystemInfo", 0x2093u,
                                   get_sysinfo_sig, "GetSystemInfo", "kernel32.dll");
                    svc_system_info_ = &m;
                } else {
                    require(false, "unexpected Kernel32 P/Invoke in Environment");
                }
                continue;
            }
            bind_body(callee);
        }
    }

    // Bind-time typed dataflow verification over all reachable paths of every body.
    const auto tag_for = [](Type ty) -> Tag {
        switch (ty.kind) {
        case Kind::Void: return Tag::Empty;
        case Kind::I32: return Tag::I32;
        case Kind::I64: return Tag::I64;
        case Kind::String: return Tag::String;
        default: require(false, "unexpected Environment signature type"); return Tag::Empty;
        }
    };
    for (const auto& body : bodies_) {
        const auto& fn = body.fn;
        const auto& method = *fn.method;
        const auto& code = fn.code;
        require(!code.empty(), "empty Environment IL body");
        const Tag ret_tag = tag_for(fn.signature.result);

        std::vector<bool> visited(code.size(), false);
        std::vector<std::vector<Tag>> entry_stacks(code.size());
        std::vector<size_t> worklist{0};
        visited[0] = true;

        const auto enqueue = [&](size_t target, const std::vector<Tag>& st) {
            require(target < code.size(), "Environment branch out of bounds");
            if (!visited[target]) {
                visited[target] = true;
                entry_stacks[target] = st;
                worklist.push_back(target);
            } else {
                require(entry_stacks[target] == st, "Environment stack merge mismatch");
            }
        };

        while (!worklist.empty()) {
            const size_t pc = worklist.back();
            worklist.pop_back();
            auto st = entry_stacks[pc];
            const auto& ins = code[pc];
            const auto push = [&](Tag tg) {
                require(st.size() < method.max_stack && st.size() < 16, "Environment verify stack overflow");
                st.push_back(tg);
            };
            const auto pop = [&]() -> Tag {
                require(!st.empty(), "Environment verify stack underflow");
                const Tag tg = st.back();
                st.pop_back();
                return tg;
            };
            bool fallthrough = true;
            switch (ins.op) {
            case 0x06:
                if (body.local == LocalKind::I32) push(Tag::I32);
                else if (body.local == LocalKind::SystemInfo) push(Tag::SystemInfoValue);
                else require(false, "Environment verify ldloc.0");
                break;
            case 0x0a:
                require(body.local == LocalKind::I32 && pop() == Tag::I32, "Environment verify stloc.0");
                break;
            case 0x12:
                require(body.local == LocalKind::SystemInfo && ins.operand == 0, "Environment verify ldloca.s");
                push(Tag::LocalSystemInfoPtr);
                break;
            case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e:
            case 0x1f: case 0x20:
                push(Tag::I32);
                break;
            case 0x25:
                require(!st.empty(), "Environment verify dup");
                push(st.back());
                break;
            case 0x2b: case 0x38:
                enqueue(ins.target, st);
                fallthrough = false;
                break;
            case 0x2c: case 0x39: case 0x2d: case 0x3a:
                require(pop() == Tag::I32, "Environment verify branch cond");
                enqueue(ins.target, st);
                break;
            case 0x69: {
                const Tag v = pop();
                require(v == Tag::I64 || v == Tag::I32, "Environment verify conv.i4");
                push(Tag::I32);
                break;
            }
            case 0xe0:
                require(pop() == Tag::LocalSystemInfoPtr, "Environment verify conv.u");
                push(Tag::LocalSystemInfoPtr);
                break;
            case 0xfe01:
                require(pop() == Tag::I32 && pop() == Tag::I32, "Environment verify ceq");
                push(Tag::I32);
                break;
            case 0x72:
                require(user_strings_.count(ins.operand) != 0, "Environment verify ldstr");
                push(Tag::String);
                break;
            case 0x7b:
                require(pop() == Tag::SystemInfoValue && ins.operand == field_sysinfo_page_size_,
                        "Environment verify ldfld");
                push(Tag::I32);
                break;
            case 0x7e:
                require(ins.operand == field_processor_count_ || ins.operand == field_process_id_ ||
                        ins.operand == field_page_size_, "Environment verify unknown ldsfld");
                push(Tag::I32);
                break;
            case 0x80:
                require(pop() == Tag::I32, "Environment verify stsfld val");
                if (ins.operand == field_processor_count_) {
                    require(body.kind == BodyKind::Cctor, "Environment verify ProcessorCount stsfld");
                } else if (ins.operand == field_process_id_) {
                    require(body.kind == BodyKind::GetProcessIdProp, "Environment verify s_processId stsfld");
                } else if (ins.operand == field_page_size_) {
                    require(body.kind == BodyKind::GetSystemPageSizeProp, "Environment verify s_systemPageSize stsfld");
                } else {
                    require(false, "Environment verify unknown stsfld");
                }
                break;
            case 0x28:
                if (svc_processor_count_ && ins.operand == svc_processor_count_->token) {
                    push(Tag::I32);
                } else if (svc_tick_count64_ && ins.operand == svc_tick_count64_->token) {
                    push(Tag::I64);
                } else if (svc_process_id_ && ins.operand == svc_process_id_->token) {
                    push(Tag::I32);
                } else if (svc_system_info_ && ins.operand == svc_system_info_->token) {
                    require(body.local == LocalKind::SystemInfo && pop() == Tag::LocalSystemInfoPtr,
                            "Environment verify GetSystemInfo arg");
                } else {
                    const auto it = by_token_.find(ins.operand);
                    require(it != by_token_.end(), "Environment verify callee");
                    const auto& child = bodies_.at(it->second);
                    if (child.fn.signature.result.kind != Kind::Void) push(tag_for(child.fn.signature.result));
                }
                break;
            case 0x2a:
                if (ret_tag == Tag::Empty) require(st.empty(), "Environment verify void ret");
                else require(st.size() == 1 && st.back() == ret_tag, "Environment verify value ret");
                fallthrough = false;
                break;
            default:
                require(false, "Environment verify unsupported opcode");
            }
            if (fallthrough) {
                require(pc + 1 < code.size(), "Environment verify fallthrough");
                enqueue(pc + 1, st);
            }
        }
    }
}

Number LinkedEnvironment::execute(EnvironmentStatics& statics, uint64_t& budget, uint32_t depth,
                                  Trace* trace, const InternString& intern) const {
    using namespace environment_il;
    if (trace) trace->count = 0;
    Activation act{*this, statics, budget, trace, intern};
    const auto out = act.run(entry_index_, depth);
    switch (signature_.result.kind) {
    case Kind::I32: return {Kind::I32, static_cast<uint32_t>(out.bits)};
    case Kind::I64: return {Kind::I64, out.bits};
    case Kind::String: return {Kind::String, static_cast<uint32_t>(out.bits)};
    default: throw StorageError{3, "unexpected Environment result kind"};
    }
}

}  // namespace novaclr::vm::typed
