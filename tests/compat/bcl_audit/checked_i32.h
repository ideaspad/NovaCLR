#ifndef NOVACLR_TESTS_BCL_AUDIT_CHECKED_I32_H
#define NOVACLR_TESTS_BCL_AUDIT_CHECKED_I32_H

#include "interp/execute.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string_view>

namespace audit {

// Physical MethodDefs from the Windows x64 .NET 10.0.14 interface map.
// Keep the parsed CoreLib immutable and alive for the lifetime of this probe.
class CheckedI32 {
public:
    explicit CheckedI32(const novaclr::metadata::Image& core) {
        constexpr std::array<uint8_t, 32> digest{
            0x69, 0xd5, 0x6e, 0x12, 0x53, 0x5d, 0x3a, 0x8f, 0x2f, 0x8f, 0x89, 0xac, 0x8f, 0x97, 0x57, 0x7e,
            0x6d, 0xc7, 0x88, 0xd2, 0x6f, 0x2e, 0x7b, 0x69, 0xbe, 0x8f, 0xb5, 0xf6, 0xff, 0x17, 0xff, 0x28};
        if (core.assembly_name != "System.Private.CoreLib" || core.module_name != "System.Private.CoreLib.dll" ||
            core.sha256 != digest) {
            throw std::invalid_argument("unexpected CoreLib image");
        }
        add_ = bind(core, 0x0600167f,
                    "System.Numerics.IAdditionOperators<System.Int32,System.Int32,System.Int32>.op_CheckedAddition",
                    {0x02, 0x03, 0xd6, 0x2a}, true);
        zero_ = bind(core, 0x060016ae, "System.Numerics.INumberBase<System.Int32>.get_Zero", {0x16, 0x2a});
        minimum_ = bind(core, 0x0600169f, "System.Numerics.IMinMaxValue<System.Int32>.get_MinValue",
                        {0x20, 0, 0, 0, 0x80, 0x2a});
    }

    CheckedI32(novaclr::metadata::Image&&) = delete;

    int32_t add(int32_t x, int32_t y) const {
        const int32_t args[]{x, y};
        const auto result = novaclr::interp::execute(add_, args, 2);
        const auto& entry = add_.functions.front();
        if (result.status == 6 && result.method == entry.method && result.image == entry.image &&
            result.il_offset == 2 && result.reason && std::string_view(result.reason) == "System.OverflowException") {
            throw std::overflow_error(result.reason);
        }
        return value(result);
    }

    int32_t zero() const { return value(novaclr::interp::execute(zero_, nullptr, 0)); }
    int32_t minimum() const { return value(novaclr::interp::execute(minimum_, nullptr, 0)); }

private:
    using Program = novaclr::ir::Program;
    using Bytes = std::initializer_list<uint8_t>;

    static Program bind(const novaclr::metadata::Image& core, uint32_t token, const char* name,
                        Bytes il, bool binary = false) {
        const auto matches = [&](size_t offset, size_t size, Bytes expected) {
            return size == expected.size() && offset <= core.bytes.size() && size <= core.bytes.size() - offset &&
                   std::equal(expected.begin(), expected.end(), core.bytes.data() + offset);
        };
        const auto index = (token & 0xffffffu) - 1;
        if (index >= core.methods.size()) throw std::invalid_argument(name);
        const auto& method = core.methods[index];
        if (method.token != token || method.type != "System.Int32" || method.name != name ||
            method.flags != (binary ? 0x91 : 0x891) || method.impl_flags || !method.supported ||
            method.has_sections || method.parameter_count != (binary ? 2u : 0u) ||
            method.signature != (binary ? "i32(i32,i32)" : "i32()") ||
            !matches(method.signature_offset, method.signature_size, binary ? Bytes{0, 2, 8, 8, 8} : Bytes{0, 0, 8}) ||
            !matches(method.il_offset, method.il_size, il)) {
            throw std::invalid_argument(name);
        }
        return novaclr::ir::compile(core, method);
    }

    static int32_t value(const novaclr::interp::Result& result) {
        if (result.status) throw std::runtime_error(result.reason ? result.reason : "Int32 execution failed");
        return result.value;
    }

    Program add_, zero_, minimum_;
};

}  // namespace audit

#endif
