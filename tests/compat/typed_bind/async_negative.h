#ifndef NOVACLR_TESTS_COMPAT_TYPED_BIND_ASYNC_NEGATIVE_H
#define NOVACLR_TESTS_COMPAT_TYPED_BIND_ASYNC_NEGATIVE_H

#include "vm/typed/async_machine.h"
#include "vm/typed/plan.h"

#include <string_view>

inline bool check_machine_metadata(const novaclr::vm::typed::Module& module) {
    using namespace novaclr::vm::typed;
    const auto& t = module.tables;
    uint32_t machines = 0;
    for (uint32_t row = 1; row <= t.count(2); ++row) {
        const auto type = 0x02000000u | row;
        if (!async_machine_type(module, type)) continue;
        ++machines;
        const auto move = async_move_next(module, type);
        if (!move || module.owners.at(move) != type) return false;
        const auto first_field = 0x04000000u | t.get(2, row, 4);
        const auto rejected = [&](size_t offset, uint8_t replacement) {
            auto bytes = module.image.bytes;
            if (bytes.at(offset) == replacement) return false;
            bytes[offset] = replacement;
            const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
            const Module changed(image);
            Call field;
            return !async_machine_type(changed, type) && !async_move_next(changed, type) &&
                   !bind_async_field(changed, first_field, field);
        };

        // Neither a public nested struct nor static storage is a machine slot.
        if (!rejected(t.offset(2, row, 0), 2)) return false;
        uint32_t fields = 0;
        for (const auto& [token, owner] : module.owners) {
            if (owner != type || token >> 24 != 4) continue;
            Call c;
            if (!bind_async_field(module, token, c) || c.method != token || c.builtin != Builtin::AsyncField ||
                c.owner != Type{Kind::AsyncMachine, type} || !c.signature.instance) return false;
            const auto index = token & 0xffffff;
            if (!rejected(t.offset(4, index, 0), static_cast<uint8_t>(t.get(4, index, 0) | 0x10))) return false;
            ++fields;
        }
        if (fields != 4) return false;

        // In this small fixture both MethodImpl indices fit in one byte.
        // Duplicate a valid body or a valid interface slot, retaining valid tags.
        uint32_t first = 0, second = 0;
        for (uint32_t i = 1; i <= t.count(25); ++i) {
            if (t.get(25, i, 0) != row) continue;
            if (!first) first = i;
            else second = i;
        }
        if (!second) return false;
        for (uint32_t column : {1u, 2u}) {
            const auto index = t.get(25, first, column);
            if (index > UINT8_MAX || t.get(25, second, column) > UINT8_MAX ||
                !rejected(t.offset(25, second, column), static_cast<uint8_t>(index))) return false;
        }

        // Break the source method's attribute association without changing
        // the actual TypeDef, type name or any of the implementation methods.
        bool found = false;
        for (uint32_t i = 1; i <= t.count(12); ++i) {
            if (t.get(12, i, 0) & 31) continue;
            const auto data = t.blob(t.get(12, i, 2));
            const auto begin = reinterpret_cast<const char*>(module.image.bytes.data() + data.offset);
            const auto pos = std::string_view(begin, data.size).find(t.string(t.get(2, row, 1)));
            if (pos == std::string_view::npos) continue;
            if (!rejected(data.offset + pos, static_cast<uint8_t>(begin[pos] ^ 1))) return false;
            found = true;
        }
        if (!found) return false;
    }
    return machines == 6;
}

#endif
