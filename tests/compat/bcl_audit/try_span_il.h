#ifndef NOVACLR_TESTS_BCL_AUDIT_TRY_SPAN_IL_H
#define NOVACLR_TESTS_BCL_AUDIT_TRY_SPAN_IL_H

#include "vm/typed/local_method_spec.h"

#include <array>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <vector>

namespace audit {

// Test-only System.Linq 10.0.14 probe. The input and span slots carry a
// prevalidated owner identity only. The driver retains the actual storage
// and must check its lifetime and bounds before reading any element.
class TrySpanI32 {
    using Module = novaclr::vm::typed::Module;
    using Function = novaclr::vm::typed::Function;
    using Method = novaclr::metadata::Method;
    using Arguments = novaclr::vm::typed::LinkedArguments;
    enum class Kind { Empty, Boolean, Object, Type, Handle, Array, List, Span, ReadOnlySpan, Out };
    struct Slot {
        Kind kind = Kind::Empty;
        int value = 0;
    };
    const Function body_;

    static void check(bool ok, const char* reason) {
        if (!ok) throw std::runtime_error(reason);
    }

    static Function decode_body(const Module& module, const Method& method) {
        Function fn;
        fn.method = &method;
        fn.origin = &module.image;
        novaclr::vm::typed::decode(module, fn);
        return fn;
    }

    static Function resolve(const Module& module) {
        // MethodSpec, TypeSpec and MemberRef operands below are module-local.
        constexpr std::array<uint8_t, 32> digest{
            0x1c, 0x68, 0x86, 0xfb, 0x23, 0x9a, 0x6a, 0xf5, 0x9d, 0xa0, 0xdc, 0x15, 0x61, 0xd9, 0xf0, 0x10,
            0xe2, 0xe9, 0x83, 0xa1, 0xe8, 0x26, 0xd6, 0xe8, 0xf8, 0xa6, 0x1f, 0x7e, 0xa4, 0x2a, 0x3a, 0xf1};
        check(module.image.sha256 == digest, "TryGetSpan requires pinned System.Linq");
        const auto nested = [&](const Method& caller, uint32_t offset, const Arguments& scope) {
            const auto fn = decode_body(module, caller);
            for (const auto& ins : fn.code) {
                if (ins.il != offset) continue;
                check(ins.op == 0x28 && !ins.constraint && !ins.tail, "expected direct call");
                return novaclr::vm::typed::local_i4_spec(module, caller, ins.operand, scope);
            }
            throw std::runtime_error("missing TryGetSpan call path");
        };
        const auto sum = nested(module.image.methods.at(0x10c), 1, {});
        check(sum.method->token == 0x06000112 && sum.arguments.method.size() == 2, "wrong Sum closure");
        const auto target = nested(*sum.method, 0xd, sum.arguments);
        check(target.method->token == 0x06000062 && target.arguments.method.size() == 1 &&
              target.method->parameter_count == 2 && target.method->local_count == 1, "wrong TryGetSpan closure");
        return decode_body(module, *target.method);
    }

public:
    explicit TrySpanI32(const Module& module) : body_(resolve(module)) {}

    // Shapes 1 and 2 denote exact Int32[] and List<Int32> respectively.
    // Shape 3 denotes a different non-null IEnumerable<Int32> runtime type.
    bool accept(int source, const std::function<void()>& as_span = {}, uint32_t budget = 64) const {
        check(source >= 1 && source <= 3, "invalid TryGetSpan source");
        Slot local, output;
        std::vector<Slot> stack;
        const auto push = [&](Kind kind, int value = 0) {
            check(stack.size() < body_.method->max_stack, "TryGetSpan stack overflow");
            stack.push_back({kind, value});
        };
        const auto pop = [&](Kind kind) {
            check(!stack.empty() && stack.back().kind == kind, "TryGetSpan stack type");
            const auto result = stack.back();
            stack.pop_back();
            return result.value;
        };
        uint32_t pc = 0;
        while (budget) {
            --budget;
            const auto& ins = body_.code.at(pc++);
            const auto token = ins.operand;
            check(!ins.constraint && !ins.tail, "unexpected TryGetSpan prefix");
            switch (ins.op) {
            case 0x02: push(Kind::Object, source); break;
            case 0x03: push(Kind::Out); break;
            case 0x06:
                check(local.kind == Kind::Boolean, "uninitialized TryGetSpan local");
                push(local.kind, local.value);
                break;
            case 0x0a: local = {Kind::Boolean, pop(Kind::Boolean)}; break;
            case 0x16: case 0x17: push(Kind::Boolean, static_cast<int>(token)); break;
            case 0x2b: pc = ins.target; break;
            case 0x2c:
                if (!pop(Kind::Boolean)) pc = ins.target;
                break;
            case 0xd0:
                check(token == 0x1b000034 || token == 0x1b000044, "unknown TryGetSpan handle");
                push(Kind::Handle, token == 0x1b000034 ? 1 : 2);
                break;
            case 0x6f:
                check(token == 0x0a0000a7, "expected Object.GetType");
                push(Kind::Type, pop(Kind::Object));
                break;
            case 0x28:
                switch (token) {
                case 0x0a000003: push(Kind::Type, pop(Kind::Handle)); break;
                case 0x0a0000a8: {
                    const auto right = pop(Kind::Type);
                    push(Kind::Boolean, pop(Kind::Type) == right);
                    break;
                }
                case 0x2b000040: case 0x2b000041: {
                    const auto owner = pop(Kind::Object);
                    const bool array = token == 0x2b000040;
                    check(owner == (array ? 1 : 2), "invalid Unsafe.As owner");
                    push(array ? Kind::Array : Kind::List, owner);
                    break;
                }
                case 0x2b00003f: {
                    const auto owner = pop(Kind::List);
                    if (as_span) as_span();
                    push(Kind::Span, owner);
                    break;
                }
                case 0x0a0000aa: push(Kind::ReadOnlySpan, pop(Kind::Array)); break;
                case 0x0a0000ab: push(Kind::ReadOnlySpan, pop(Kind::Span)); break;
                default: throw std::runtime_error("unknown TryGetSpan call");
                }
                break;
            case 0x81: case 0xfe15: {
                check(token == 0x1b00000d && output.kind == Kind::Empty, "wrong TryGetSpan out");
                const int owner = ins.op == 0x81 ? pop(Kind::ReadOnlySpan) : 0;
                pop(Kind::Out);
                output = {Kind::ReadOnlySpan, owner};
                break;
            }
            case 0x2a: {
                const auto result = pop(Kind::Boolean);
                check(stack.empty() && output.kind == Kind::ReadOnlySpan &&
                      output.value == (result ? source : 0), "inconsistent TryGetSpan out");
                return result != 0;
            }
            default: throw std::runtime_error("unsupported TryGetSpan opcode");
            }
        }
        throw std::length_error("TryGetSpan instruction budget");
    }
};

}  // namespace audit

#endif
