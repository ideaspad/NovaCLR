#ifndef NOVACLR_VM_TYPED_BUFFER_OWNER_H
#define NOVACLR_VM_TYPED_BUFFER_OWNER_H

#include "vm/typed/bind_extension.h"

#include <array>
#include <utility>
#include <vector>

namespace novaclr::vm::typed::buffer_owner {

// Keep ArrayBufferWriter, IBufferWriter and ArrayPool distinct. The low bit
// identifies Int32 (one) vs Byte (zero). No generic object storage is exposed.
inline constexpr auto memory = "System.Memory, Version=10.0.0.0, Culture=neutral, "
                               "PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
inline constexpr uint32_t writer = 0, contract = 2, pool = 4, invalid = 6;

inline uint32_t owner(const Module& module, uint32_t token) {
    if (token >> 24 != 1) return invalid;
    const auto row = token & 0xffffff;
    if (runtime_type(module, row, "ArrayPool`1", "System.Buffers")) return pool;
    if (assembly_type_ref(module, row, "ArrayBufferWriter`1", "System.Buffers", memory)) return writer;
    if (assembly_type_ref(module, row, "IBufferWriter`1", "System.Buffers", memory)) return contract;
    return invalid;
}

inline bool assignable(Type expected, Type actual) {
    if (actual == expected || actual.kind == Kind::Null) return true;
    return (expected.token == contract || expected.token == contract + 1) &&
           actual == Type{Kind::BufferOwner, expected.token - contract};
}

enum class Op : uint32_t {
    Construct, Advance, Clear, Reset, Capacity, Free, Written, WrittenSpan, WrittenMemory,
    GetSpan, GetMemory, Write, Shared, Create, Rent, Return,
};

inline bool bind(const BindingRequest& req, Call& result) {
    if (req.int_comparer || req.forwarding_exception) return false;
    const auto row = req.parent >> 3;
    const auto& module = req.module;
    auto sig = req.shape;
    if (req.instantiated) {
        if (req.name != "Write" || (req.parent & 7u) != 1 || req.method_arity != 1 ||
            (req.method_argument_tag != 5 && req.method_argument_tag != 8) ||
            !assembly_type_ref(module, row, "BuffersExtensions", "System.Buffers", memory)) return false;
        uint32_t type = 0;
        if (!sig.take({0x10, 1, 2, 1, 0x15, 0x12}) || !sig.type_ref(type) || owner(module, type) != contract ||
            !sig.take({1, 0x1e, 0, 0x15, 0x11}) || !sig.runtime("ReadOnlySpan`1") ||
            !sig.end({1, 0x1e, 0})) return false;
        const bool ints = req.method_argument_tag == 8;
        result = {{{}, {{Kind::BufferOwner, contract + (ints ? 1u : 0u)},
                        {ints ? Kind::ReadOnlySpan : Kind::ReadOnlyByteSpan}}, false},
                  {}, req.token, Builtin::BufferOwner, static_cast<uint32_t>(Op::Write)};
        return true;
    }
    if ((req.parent & 7u) != 4 || !row || row > module.tables.count(27)) return false;
    Shape parent(module, module.tables.blob(module.tables.get(27, row, 0)));
    uint32_t type = 0;
    if (!parent.take({0x15, 0x12}) || !parent.type_ref(type)) return false;
    const auto family = owner(module, type);
    const bool ints = parent.end({1, 8});
    if (family == invalid || (!ints && !parent.end({1, 5}))) return false;
    const Type receiver{Kind::BufferOwner, family + (ints ? 1u : 0u)};
    const Type number{Kind::I32};
    const Type array{ints ? Kind::Array : Kind::ByteArray};
    const auto bind_call = [&](Op op, Type output, std::vector<Type> args, bool instance = true) {
        result = {{output, std::move(args), instance}, instance ? receiver : Type{}, req.token,
                  Builtin::BufferOwner, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = req.name;
    if (family == pool) {
        if (name == "Rent" && sig.end({0x20, 1, 0x1d, 0x13, 0, 8}))
            return bind_call(Op::Rent, array, {number});
        if (name == "Return" && sig.end({0x20, 2, 1, 0x1d, 0x13, 0, 2}))
            return bind_call(Op::Return, {}, {array, number});
        if (name != "Create" && name != "get_Shared") return false;
        const bool with_limits = name == "Create" && sig.take({0, 2});
        if (!with_limits && !sig.take({0, 0})) return false;
        uint32_t output = 0;
        if (!sig.take({0x15, 0x12}) || !sig.type_ref(output) || owner(module, output) != pool ||
            !sig.take({1, 0x13, 0})) return false;
        if (with_limits) return sig.end({8, 8}) && bind_call(Op::Create, receiver, {number, number}, false);
        return sig.end() && bind_call(name == "Create" ? Op::Create : Op::Shared, receiver, {}, false);
    }
    if (name == "Advance" && sig.end({0x20, 1, 1, 8})) return bind_call(Op::Advance, {}, {number});
    if (name == "GetMemory" || name == "GetSpan") {
        const bool mem = name == "GetMemory";
        if (!sig.take({0x20, 1, 0x15, 0x11}) || !sig.runtime(mem ? "Memory`1" : "Span`1") ||
            !sig.end({1, 0x13, 0, 8})) return false;
        const Type output{mem ? (ints ? Kind::Memory : Kind::ByteMemory) : (ints ? Kind::Span : Kind::ByteSpan)};
        return bind_call(mem ? Op::GetMemory : Op::GetSpan, output, {number});
    }
    if (family != writer) return false;
    if (name == ".ctor") {
        if (sig.end({0x20, 0, 1})) return bind_call(Op::Construct, {}, {});
        if (sig.end({0x20, 1, 1, 8})) return bind_call(Op::Construct, {}, {number});
    }
    if (sig.end({0x20, 0, 1})) {
        if (name == "Clear") return bind_call(Op::Clear, {}, {});
        if (name == "ResetWrittenCount") return bind_call(Op::Reset, {}, {});
    }
    if (sig.end({0x20, 0, 8})) {
        if (name == "get_Capacity") return bind_call(Op::Capacity, number, {});
        if (name == "get_FreeCapacity") return bind_call(Op::Free, number, {});
        if (name == "get_WrittenCount") return bind_call(Op::Written, number, {});
    }
    if (name == "get_WrittenMemory" || name == "get_WrittenSpan") {
        const bool mem = name == "get_WrittenMemory";
        if (!sig.take({0x20, 0, 0x15, 0x11}) || !sig.runtime(mem ? "ReadOnlyMemory`1" : "ReadOnlySpan`1") ||
            !sig.end({1, 0x13, 0})) return false;
        const Type output{mem ? (ints ? Kind::ReadOnlyMemory : Kind::ReadOnlyByteMemory)
                              : (ints ? Kind::ReadOnlySpan : Kind::ReadOnlyByteSpan)};
        return bind_call(mem ? Op::WrittenMemory : Op::WrittenSpan, output, {});
    }
    return false;
}

struct Bucket {
    uint32_t outstanding = 0;
    std::vector<uint32_t> returned;
};

struct State {
    bool ints = false;
    bool pooled = false;
    bool shared = false;
    uint32_t array = 0;
    uint32_t capacity = 0;
    uint32_t written = 0;
    uint32_t limit = 0;
    uint32_t per_bucket = 0;
    std::vector<Bucket> buckets;
};

struct Store {
    std::array<uint32_t, 2> shared{};
    std::vector<State> entries;

    template<class Roots>
    void append_roots(Roots& roots) const {
        for (const auto& state : entries) {
            if (!state.ints) continue;
            if (state.array) roots.push_back(state.array);
            for (const auto& bucket : state.buckets)
                roots.insert(roots.end(), bucket.returned.begin(), bucket.returned.end());
        }
    }
};

}  // namespace novaclr::vm::typed::buffer_owner

#endif
