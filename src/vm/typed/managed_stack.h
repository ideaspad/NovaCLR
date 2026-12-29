#ifndef NOVACLR_VM_TYPED_MANAGED_STACK_H
#define NOVACLR_VM_TYPED_MANAGED_STACK_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed::managed_stack {

inline constexpr auto identity = "System.Diagnostics.StackTrace, Version=10.0.0.0, Culture=neutral, "
                                 "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
inline constexpr Type frame{Kind::ProcessStartInfo, 45};
inline constexpr Type trace{Kind::ProcessStartInfo, 46};

inline constexpr Type method_info{Kind::ProcessStartInfo, 47};

inline bool supported(Type type) { return type == frame || type == trace || type == method_info; }

enum class Op : uint32_t {
    Create, File, Line, Column, Method, HasSource, HasMethod, HasIL, IL, Native, Count, Get,
    FromFrame, FromDelegate, Name, DeclaringType, DeclaringAssembly
};

inline Type owner(const Module& module, uint32_t row) {
    if (assembly_type_ref(module, row, "DiagnosticMethodInfo", "System.Diagnostics", identity)) return method_info;
    if (assembly_type_ref(module, row, "StackFrame", "System.Diagnostics", identity)) return frame;
    if (assembly_type_ref(module, row, "StackTrace", "System.Diagnostics", identity)) return trace;
    return {};
}

inline bool bind(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    const auto row = request.parent >> 3;
    const auto type = owner(request.module, row);
    const auto name = request.name;
    auto shape = request.shape;
    constexpr Type text{Kind::String}, integer{Kind::I32};
    const auto project = [&](Op op, Type output, std::initializer_list<Type> args = {}) {
        const bool instance = type.kind != Kind::Void;
        result = {{output, args, instance}, instance ? type : frame, request.token,
                  Builtin::ProcessStart, static_cast<uint32_t>(op)};
        return true;
    };
    uint32_t token;
    if (type == method_info) {
        if (name == "Create") {
            if (!shape.take({0, 1, 0x12}) || !shape.type_ref(token) ||
                owner(request.module, token & 0xffffffu) != method_info || !shape.take({0x12})) return false;
            const auto callback = shape.runtime("Delegate");
            if (!callback && (!shape.type_ref(token) || owner(request.module, token & 0xffffffu) != frame)) return false;
            if (!shape.end()) return false;
            const auto op = callback ? Op::FromDelegate : Op::FromFrame;
            result = {{method_info, {callback ? Type{Kind::Delegate} : frame}, false}, method_info, request.token,
                      Builtin::ProcessStart, static_cast<uint32_t>(op)};
            return true;
        }
        if (!shape.end({0x20, 0, 14})) return false;
        if (name == "get_Name") return project(Op::Name, text);
        if (name == "get_DeclaringTypeName") return project(Op::DeclaringType, text);
        if (name == "get_DeclaringAssemblyName") return project(Op::DeclaringAssembly, text);
        return false;
    }
    if (type.kind == Kind::Void) {
        if (!assembly_type_ref(request.module, row, "StackFrameExtensions", "System.Diagnostics", identity) ||
            !shape.take({0, 1, 2, 0x12}) || !shape.type_ref(token) || !shape.end() ||
            owner(request.module, token & 0xffffffu) != frame) return false;
        if (name == "HasSource") return project(Op::HasSource, integer, {frame});
        if (name == "HasMethod") return project(Op::HasMethod, integer, {frame});
        if (name == "HasILOffset") return project(Op::HasIL, integer, {frame});
        return false;
    }
    if (name == ".ctor") {
        if (shape.end({0x20, 0, 1})) return project(Op::Create, {});
        if (shape.end({0x20, 1, 1, 8})) return project(Op::Create, {}, {integer});
        if (shape.end({0x20, 2, 1, 8, 2})) return project(Op::Create, {}, {integer, {Kind::I32, 2}});
        if (shape.end({0x20, 1, 1, 2})) return project(Op::Create, {}, {{Kind::I32, 2}});
        if (type == frame) {
            if (shape.end({0x20, 2, 1, 14, 8})) return project(Op::Create, {}, {text, integer});
            return shape.end({0x20, 3, 1, 14, 8, 8}) && project(Op::Create, {}, {text, integer, integer});
        }
        auto single = shape;
        if (single.take({0x20, 1, 1, 0x12}) && single.type_ref(token) && single.end() &&
            owner(request.module, token & 0xffffffu) == frame) return project(Op::Create, {}, {frame});
        for (uint8_t count = 1; count <= 3; ++count) {
            auto error = shape;
            if (!error.take({0x20, count, 1, 0x12}) || !error.runtime("Exception", "System", &token)) continue;
            const Type exception{Kind::Exception, token};
            if (count == 1 && error.end()) return project(Op::Create, {}, {exception});
            if (count == 2 && error.end({2})) return project(Op::Create, {}, {exception, {Kind::I32, 2}});
            if (count == 2 && error.end({8})) return project(Op::Create, {}, {exception, integer});
            if (count == 3 && error.end({8, 2})) return project(Op::Create, {}, {exception, integer, {Kind::I32, 2}});
        }
        return false;
    }
    if (type == frame) {
        if (name == "GetFileName" && shape.end({0x20, 0, 14})) return project(Op::File, text);
        if (name == "GetMethod" && shape.take({0x20, 0, 0x12}) &&
            shape.runtime("MethodBase", "System.Reflection") && shape.end())
            return project(Op::Method, {Kind::ExceptionMethod});
        if (!shape.end({0x20, 0, 8})) return false;
        if (name == "GetFileColumnNumber") return project(Op::Column, integer);
        if (name == "GetFileLineNumber") return project(Op::Line, integer);
        if (name == "GetILOffset") return project(Op::IL, integer);
        if (name == "GetNativeOffset") return project(Op::Native, integer);
        return false;
    }
    if (name == "get_FrameCount" && shape.end({0x20, 0, 8})) return project(Op::Count, integer);
    return name == "GetFrame" && shape.take({0x20, 1, 0x12}) && shape.type_ref(token) &&
           owner(request.module, token & 0xffffffu) == frame && shape.end({8}) &&
           project(Op::Get, frame, {integer});
}

}  // namespace novaclr::vm::typed::managed_stack
#endif
