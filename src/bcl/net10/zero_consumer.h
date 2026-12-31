#ifndef NOVACLR_BCL_NET10_ZERO_CONSUMER_H
#define NOVACLR_BCL_NET10_ZERO_CONSUMER_H

#include "service_catalog.h"
#include "il/decode.h"
#include "metadata/cli_signature.h"

#include <algorithm>
#include <map>
#include <vector>

namespace novaclr::bcl::net10::zero_consumer {

using Id = std::uint32_t;
using il::Code;

// The count is measured in native words. A pointer is either base + k or
// base + remaining + k. No raw value, local, or alternate address may flow
// into a read, typed reference, return value or unverified callee.
enum class Kind { Base, End, Remaining, I32, Native, Decreased };
struct Value {
    Kind kind;
    std::int64_t offset = 0;
};

struct Point {
    bool empty = false;
    bool resets = false;
    bool fallthrough = true;
    Id minimum = 0;
    Id after = 0;
};

// Verify the exact registered Add overload and the actual closed element.
// The ordinary method planner binds every call and emits the managed body.
inline Service addition(const types::BindingScope& scope, Id image, Id spec) {
    if ((spec >> 24) != 0x2b) return Service::Managed;
    const auto& tables = scope.image(image).tables();
    const auto args = metadata::parse_signature(tables.blob(tables.column(spec, 1)),
                                                metadata::SignatureKind::MethodSpec);
    if (args.type_arguments.size() != 1) return Service::Managed;
    const auto& type = args.type_arguments.front();
    if (type.element != 0x18 || type.pinned || !type.modifiers.empty()) return Service::Managed;
    const auto base = tables.column(spec, 0);
    const auto token = ((base & 1u) ? 0x0a000000u : 0x06000000u) | (base >> 1);
    const auto def = scope.method(image, token);
    return classify_service(scope, def);
}

inline bool address(Value value) {
    return value.kind == Kind::Base || value.kind == Kind::End;
}

inline bool add(const types::BindingScope& scope, Id image, Id token,
                std::vector<Value>& stack, Point& point) {
    if (stack.size() != 2 || !address(stack.front())) return false;
    const auto index = stack.back();
    stack.pop_back();
    auto& pointer = stack.front();
    const auto operation = addition(scope, image, token);
    if (operation == Service::AddNativeInt && pointer.kind == Kind::Base &&
        !pointer.offset && index.kind == Kind::Remaining) {
        pointer.kind = Kind::End;
        return true;
    }
    if (operation != Service::AddInt32 || index.kind != Kind::I32) return false;
    pointer.offset += index.offset;
    const auto distance = pointer.kind == Kind::Base ? pointer.offset : -pointer.offset;
    if (distance < 0 || distance >= UINT32_MAX) return false;
    point.minimum = static_cast<Id>(distance);
    return true;
}

inline bool verify(const types::BindingScope& scope, types::Definition consumer) {
    const auto& image = scope.image(consumer.image);
    const auto method = image.method(consumer.token);
    // Closed static void (native int&, native unsigned int), managed IL.
    const auto sig = method.signature;
    if (!(method.flags & 0x10) || !method.rva || (method.impl_flags & 0x1007) ||
        sig.size != 6 || sig.data[0] || sig.data[1] != 2 || sig.data[2] != 1 ||
        sig.data[3] != 0x10 || sig.data[4] != 0x18 || sig.data[5] != 0x19) return false;
    const auto body = image.body(consumer.token);
    if (body.has_eh || body.local_signature) return false;
    const auto code = il::decode(body.il);
    std::vector<Value> stack;
    std::vector<Point> points(code.size());
    std::map<Id, Id> incoming;
    bool stores = false, returns = false;
    const auto edge = [&](Id target, Id bound) {
        const auto previous = incoming.emplace(target, bound);
        if (!previous.second) previous.first->second = std::min(previous.first->second, bound);
    };
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (!ins.prefixes.empty()) return false;
        auto& point = points[i];
        point.empty = stack.empty();
        switch (ins.code) {
        case Code::Nop:
            break;
        case Code::Ldarg:
            if (ins.operand > 1) return false;
            stack.push_back({ins.operand ? Kind::Remaining : Kind::Base});
            break;
        case Code::LdcI4:
            stack.push_back({Kind::I32, ins.operand <= INT32_MAX ? std::int64_t{ins.operand} :
                std::int64_t{ins.operand} - (INT64_C(1) << 32)});
            break;
        case Code::ConvI:
        case Code::ConvU:
            if (stack.empty() || stack.back().kind != Kind::I32 || stack.back().offset < 0) return false;
            stack.back().kind = Kind::Native;
            break;
        case Code::Call:
            if (!add(scope, consumer.image, ins.operand, stack, point)) return false;
            break;
        case Code::StindI: {
            if (stack.size() != 2 || !address(stack.front()) ||
                stack.back().kind != Kind::Native || stack.back().offset) return false;
            const auto pointer = stack.front();
            if (pointer.kind == Kind::End && pointer.offset >= 0) return false;
            point.minimum = static_cast<Id>(pointer.kind == Kind::Base ? pointer.offset + 1 : -pointer.offset);
            stack.clear();
            stores = true;
            break;
        }
        case Code::Sub:
        case Code::BgeUn:
        case Code::BgtUn: {
            if (stack.size() != 2 || stack.front().kind != Kind::Remaining ||
                (stack.back().kind != Kind::Native && stack.back().kind != Kind::I32) ||
                stack.back().offset < 0) return false;
            const auto distance = static_cast<Id>(stack.back().offset);
            stack.clear();
            if (ins.code == Code::Sub) {
                if (!distance) return false;
                stack.push_back({Kind::Decreased, distance});
            } else {
                edge(ins.operand, distance + (ins.code == Code::BgtUn ? 1u : 0u));
            }
            break;
        }
        case Code::Starg:
            if (ins.operand != 1 || stack.size() != 1 || stack.back().kind != Kind::Decreased) return false;
            point.minimum = static_cast<Id>(stack.back().offset);
            point.resets = true;
            stack.clear();
            break;
        case Code::Brtrue:
        case Code::Brfalse:
            if (stack.size() != 1 || stack.back().kind != Kind::Remaining) return false;
            edge(ins.operand, ins.code == Code::Brtrue ? 1u : 0u);
            point.after = ins.code == Code::Brfalse ? 1u : 0u;
            stack.clear();
            break;
        case Code::Br:
        case Code::Ret:
            if (!stack.empty()) return false;
            if (ins.code == Code::Br) edge(ins.operand, 0);
            else returns = true;
            point.fallthrough = false;
            break;
        default:
            return false;
        }
        if (stack.size() > 2) return false;
    }
    // All explicit edges have empty stacks. A jump contributes only a
    // bound implied by its own comparison, never a fact assumed at its
    // source. This makes joins and backedges independent of traversal order.
    Id lower = 0;
    bool live = true;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& point = points[i];
        const auto join = incoming.find(code[i].il_offset);
        if (join != incoming.end()) {
            if (!point.empty) return false;
            lower = live ? std::min(lower, join->second) : join->second;
            live = true;
        }
        if (!live || lower < point.minimum) return false;
        lower = point.resets ? 0 : std::max(lower, point.after);
        live = point.fallthrough;
    }
    return !live && stores && returns;
}

}  // namespace novaclr::bcl::net10::zero_consumer

#endif
