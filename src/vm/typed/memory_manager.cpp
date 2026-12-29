#include "vm/typed/memory_manager.h"

namespace novaclr::vm::typed {
namespace {

constexpr Type i32{Kind::I32};
constexpr Type handle{Kind::MemoryHandle};
constexpr Type memory{Kind::Memory};
constexpr Type span{Kind::Span};

bool view(Shape& sig, const char* name) {
    return sig.take({0x15, 0x11}) && sig.runtime(name) && sig.take({1, 0x13, 0});
}

bool owner(const BindingRequest& request, Type& type) {
    const auto row = request.parent >> 3;
    if ((request.parent & 7u) == 1 && runtime_type(request.module, row, "IPinnable", "System.Buffers")) {
        type = pinnable_type;
        return true;
    }
    if ((request.parent & 7u) != 4 || !row || row > request.module.tables.count(27)) return false;
    if (memory_manager_base(request.module, 0x1b000000u | row)) {
        type = manager_type;
        return true;
    }
    const auto& tables = request.module.tables;
    Shape shape(request.module, tables.blob(tables.get(27, row, 0)));
    if (!shape.take({0x15, 0x12}) || !shape.runtime("IMemoryOwner`1", "System.Buffers") ||
        !shape.end({1, 8})) return false;
    type = memory_owner_type;
    return true;
}

}  // namespace

bool bind_memory_manager(const BindingRequest& request, Call& result) {
    Type type;
    if (request.instantiated || request.method_arity || !owner(request, type)) return false;
    const auto bind = [&](ManagerOp op, Type output, std::initializer_list<Type> args = {}) {
        result = {{output, args, true}, type, request.token, Builtin::MemoryManager, static_cast<uint32_t>(op)};
        return true;
    };
    auto sig = request.shape;
    const auto name = request.name;
    if (type != pinnable_type && name == "get_Memory" && sig.take({0x20, 0}) &&
        view(sig, "Memory`1") && sig.end()) return bind(ManagerOp::GetMemory, memory);
    if (type != memory_owner_type) {
        if (name == "Pin" && sig.take({0x20, 1, 0x11}) && sig.runtime("MemoryHandle", "System.Buffers") &&
            sig.end({8})) return bind(ManagerOp::Pin, handle, {i32});
        if (name == "Unpin" && sig.end({0x20, 0, 1})) return bind(ManagerOp::Unpin, {});
    }
    if (type != manager_type) return false;
    if (name == ".ctor" && sig.end({0x20, 0, 1})) return bind(ManagerOp::Construct, {});
    if (name == "Dispose" && sig.end({0x20, 1, 1, 2})) return bind(ManagerOp::Dispose, {}, {i32});
    if (name == "GetSpan" && sig.take({0x20, 0}) && view(sig, "Span`1") && sig.end()) {
        return bind(ManagerOp::GetSpan, span);
    }
    if (name == "TryGetArray" && sig.take({0x20, 1, 2, 0x10}) &&
        view(sig, "ArraySegment`1") && sig.end()) {
        return bind(ManagerOp::Array, i32, {{Kind::SegmentAddress}});
    }
    if (name == "CreateMemory") {
        auto one = sig;
        if (one.take({0x20, 1}) && view(one, "Memory`1") && one.end({8})) {
            return bind(ManagerOp::Create, memory, {i32});
        }
        if (sig.take({0x20, 2}) && view(sig, "Memory`1") && sig.end({8, 8})) {
            return bind(ManagerOp::Create, memory, {i32, i32});
        }
    }
    return false;
}

bool memory_manager_override(const Module& module, uint32_t method, const Signature& sig) {
    const auto row = method & 0xffffffu;
    if (!sig.instance || method >> 24 != 6 || !row || row > module.image.methods.size()) return false;
    const auto& info = module.classes.at(module.owners.at(method));
    if (!info.sealed || info.abstract || info.generic || !memory_manager_base(module, info.base)) return false;
    const auto& candidate = module.image.methods.at(row - 1);
    // ReuseSlot virtual only. No abstract, static, newslot or generic methods.
    if ((candidate.flags & 0x550) != 0x40 || candidate.calling_convention != 0x20) return false;
    Shape raw(module, module.tables.blob(module.tables.get(6, row, 4)));
    const auto name = candidate.name;
    if (name == "Dispose") {
        return (candidate.flags & 7) == 4 && sig.result == Type{} && sig.parameters == std::vector<Type>{{Kind::I32, 2}} &&
               raw.end({0x20, 1, 1, 2});
    }
    if ((candidate.flags & 7) != 6) return false;
    if (name == "Unpin") return sig.result == Type{} && sig.parameters.empty() && raw.end({0x20, 0, 1});
    if (name == "Pin") {
        return sig.result == handle && sig.parameters == std::vector<Type>{i32} &&
               raw.take({0x20, 1, 0x11}) && raw.runtime("MemoryHandle", "System.Buffers") && raw.end({8});
    }
    return name == "GetSpan" && sig.result == span && sig.parameters.empty() &&
           raw.take({0x20, 0, 0x15, 0x11}) && raw.runtime("Span`1") && raw.end({1, 8});
}

std::vector<uint32_t> memory_manager_targets(const Module& module, uint32_t type) {
    std::vector<uint32_t> targets;
    if (!memory_manager_base(module, module.classes.at(type).base)) return targets;
    const auto row = type & 0xffffffu;
    const auto end = row == module.tables.count(2) ? module.tables.count(6) + 1 : module.tables.get(2, row + 1, 5);
    for (auto i = module.tables.get(2, row, 5); i < end; ++i) {
        const auto& candidate = module.image.methods.at(i - 1);
        if (!(candidate.flags & 0x40)) continue;
        if (!memory_manager_override(module, candidate.token, module.signature(candidate.token))) {
            fail(candidate.token, 0, 5, "unsupported memory manager override");
        }
        for (const auto previous : targets) {
            if (module.image.methods.at((previous & 0xffffffu) - 1).name == candidate.name) {
                fail(candidate.token, 0, 3, "ambiguous memory manager override");
            }
        }
        targets.push_back(candidate.token);
    }
    if (targets.size() != 4) fail(type, 0, 5, "incomplete memory manager overrides");
    return targets;
}

}  // namespace novaclr::vm::typed
