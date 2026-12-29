#ifndef NOVACLR_TESTS_BCL_AUDIT_CREATE_I32_H
#define NOVACLR_TESTS_BCL_AUDIT_CREATE_I32_H

#include "base/sha256.h"
#include "vm/typed/plan.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace audit {

// Isolated Windows x64 10.0.14 diagnostic. The caller supplies the closed
// CreateChecked<Int32> binding. No fallback for other type arguments.
class CreateI32 {
public:
    static constexpr uint32_t steps = 24; // entry 13, two handle reads (3 each), equality 5

    explicit CreateI32(const novaclr::metadata::Image& core) {
        constexpr std::array<uint8_t, 32> digest{
            0x69, 0xd5, 0x6e, 0x12, 0x53, 0x5d, 0x3a, 0x8f, 0x2f, 0x8f, 0x89, 0xac, 0x8f, 0x97, 0x57, 0x7e,
            0x6d, 0xc7, 0x88, 0xd2, 0x6f, 0x2e, 0x7b, 0x69, 0xbe, 0x8f, 0xb5, 0xf6, 0xff, 0x17, 0xff, 0x28};
        if (core.assembly_name != "System.Private.CoreLib" || core.module_name != "System.Private.CoreLib.dll" ||
            core.sha256 != digest || novaclr::base::sha256(core.bytes.data(), core.bytes.size()) != digest ||
            core.methods.size() != 0xa588) {
            throw std::invalid_argument("unexpected CreateChecked CoreLib image");
        }
        const novaclr::vm::typed::Module module(core);
        const auto& tables = module.tables;
        const auto spec = tables.blob(tables.get(27, method_arg & 0xffffff, 0));
        if (module.owners.at(create) != i32 || spec.size != 2 ||
            core.bytes.at(spec.offset) != 0x1e || core.bytes.at(spec.offset + 1) != 0) {
            throw std::invalid_argument("unexpected Int32 owner or !!0 TypeSpec");
        }
        // Offsets are file offsets within this exact image. Verify the parsed
        // MethodDef projections too, including the single uninitialized local.
        const auto bind = [&](uint32_t token, const char* type, const char* name, uint16_t flags,
                              size_t sig, size_t size, size_t il, size_t length) {
            const auto& m = core.methods.at((token & 0xffffff) - 1);
            const bool entry = token == create;
            if (m.type != type || m.name != name || m.token != token || m.flags != flags ||
                m.impl_flags != (entry ? 0x100 : 0) || m.has_sections || m.init_locals ||
                m.signature_offset != sig || m.signature_size != size || m.il_offset != il || m.il_size != length ||
                m.parameter_count != (token == equality ? 2u : 1u) || m.max_stack != (entry ? 2 : 8) ||
                m.local_signature != (entry ? 0x1100000au : 0u) || m.local_count != (entry ? 1u : 0u) ||
                !m.locals_i32) {
                throw std::invalid_argument(name);
            }
            novaclr::vm::typed::Function fn;
            fn.method = &m;
            fn.origin = &core;
            novaclr::vm::typed::decode(module, fn);
            return std::move(fn.code);
        };
        entry_ = bind(create, "System.Int32", "CreateChecked", 0x96, 0xcd9f3b, 6, 0x864820, 74);
        handle_ = bind(from_handle, "System.Type", "GetTypeFromHandle", 0x96, 0xcd47ac, 8, 0x8405a9, 8);
        equal_ = bind(equality, "System.Type", "op_Equality", 0x896, 0xcd4c9e, 9, 0x841199, 38);
    }

    int32_t convert(int32_t value) const {
        uint32_t fuel = steps;
        const auto result = run(entry_, {Kind::Number, value}, {}, fuel);
        require(result.kind == Kind::Number && !fuel);
        return result.value;
    }

private:
    static constexpr uint32_t create = 0x060016b0, from_handle = 0x06000a81, equality = 0x06000b35;
    static constexpr uint32_t i32 = 0x0200016e, method_arg = 0x1b00002b;
    using Code = std::vector<novaclr::vm::typed::Instruction>;
    Code entry_, handle_, equal_;

    enum class Kind { Empty, Number, Handle, Address, Type, Box };
    struct Slot {
        Kind kind = Kind::Empty;
        int32_t value = 0;
        uint32_t type = 0;
    };

    static void require(bool ok) {
        if (!ok) throw std::runtime_error("unexpected CreateChecked<Int32> execution path");
    }

    static uint32_t closed_type(uint32_t token) {
        require(token == i32 || token == method_arg);
        return token == method_arg ? i32 : token;
    }

    Slot run(const Code& code, Slot first, Slot second, uint32_t& fuel) const {
        std::array<Slot, 2> stack{};
        size_t depth = 0;
        Slot local;
        const auto push = [&](Slot item) {
            require(item.kind != Kind::Empty && depth < stack.size());
            stack[depth++] = item;
        };
        const auto pop = [&](Kind kind) {
            require(depth && stack[depth - 1].kind == kind);
            return stack[--depth];
        };
        uint32_t pc = 0;
        while (fuel) {
            --fuel;
            const auto& ins = code.at(pc++);
            switch (ins.op) {
            case 0xd0: push({Kind::Handle, 0, closed_type(ins.operand)}); break;
            case 0x28:
                require(&code == &entry_ && !ins.constraint);
                if (ins.operand == from_handle) {
                    push(run(handle_, pop(Kind::Handle), {}, fuel));
                } else {
                    require(ins.operand == equality);
                    const auto right = pop(Kind::Type);
                    push(run(equal_, pop(Kind::Type), right, fuel));
                }
                break;
            case 0x0f:
                require(ins.operand == 0 && first.kind == Kind::Handle);
                push({Kind::Address, 0, first.type});
                break;
            case 0x7b: // RuntimeTypeHandle.m_type, represented by a module-local TypeDef
                require(ins.operand == 0x040002f7);
                push({Kind::Type, 0, pop(Kind::Address).type});
                break;
            case 0x02: push(first); break;
            case 0x03: push(second); break;
            case 0x33: {
                const auto right = pop(Kind::Type);
                if (pop(Kind::Type).type != right.type) pc = ins.target;
                break;
            }
            case 0x17: push({Kind::Number, 1}); break;
            case 0x2c: if (!pop(Kind::Number).value) pc = ins.target; break;
            case 0x8c: push({Kind::Box, pop(Kind::Number).value, closed_type(ins.operand)}); break;
            case 0xa5: {
                const auto box = pop(Kind::Box);
                require(box.type == closed_type(ins.operand));
                push({Kind::Number, box.value});
                break;
            }
            case 0x0a: local = pop(Kind::Number); break;
            case 0x2b: pc = ins.target; break;
            case 0x06: push(local); break;
            case 0x2a:
                require(depth == 1);
                return stack[0];
            default: throw std::runtime_error("unsupported CreateChecked<Int32> instruction");
            }
        }
        throw std::length_error("CreateChecked<Int32> instruction budget");
    }
};

}  // namespace audit

#endif
