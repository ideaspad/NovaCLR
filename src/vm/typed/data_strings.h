#ifndef NOVACLR_VM_TYPED_DATA_STRINGS_H
#define NOVACLR_VM_TYPED_DATA_STRINGS_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/strings.h"

#include <array>
#include <iterator>

namespace novaclr::vm::typed {

namespace data_strings {
inline constexpr auto assembly =
    "System.Data.Common, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0";

struct Entry {
    std::string_view owner, name;
    std::u16string_view value;
};

inline constexpr Entry entries[] = {
#include "vm/typed/data_strings.inc"
};
}  // namespace data_strings

inline bool bind_data_string_field(const Module& module, uint32_t token, Call& result) {
    const auto& tables = module.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > tables.count(10)) return false;
    const auto parent = tables.get(10, row, 0);
    const auto owner = parent >> 3;
    if ((parent & 7u) != 1 || !owner || owner > tables.count(1) ||
        tables.string(tables.get(1, owner, 2)) != "System.Data.Common") return false;
    if (!Shape(module, tables.blob(tables.get(10, row, 2))).end({0x06, 0x0e})) return false;
    const auto name = tables.string(tables.get(10, row, 1));
    for (uint32_t i = 0; i < std::size(data_strings::entries); ++i) {
        const auto& entry = data_strings::entries[i];
        if (entry.name == name && assembly_type_ref(module, owner, entry.owner, "System.Data.Common",
                                                    data_strings::assembly)) {
            result = {{{Kind::String}, {}, false}, {}, token, Builtin::DataStringField, i};
            return true;
        }
    }
    return false;
}

// Read-only framework fields share the image's literal pool. Cache the ID
// per image so repeated field loads do not consume the string budget.
class DataStrings {
public:
    uint32_t load(uint32_t index, StringPool& strings) {
        if (index >= ids_.size()) throw StorageError{3, "invalid data string field"};
        auto& id = ids_[index];
        if (!id) {
            const auto value = strings.create(data_strings::entries[index].value);
            id = strings.invoke(Builtin::StringIntern, 0, {value});
        }
        return id;
    }

private:
    std::array<uint32_t, std::size(data_strings::entries)> ids_{};
};

}  // namespace novaclr::vm::typed

#endif
