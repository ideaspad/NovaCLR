#ifndef NOVACLR_TYPES_RELATION_INDEX_H
#define NOVACLR_TYPES_RELATION_INDEX_H

#include "metadata/cli_tables.h"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace novaclr::types {

// Immutable parent -> row ranges in one image. Preserve source order for
// multiple rows of an owner, including inputs without an ordered table.
class RelationIndex {
public:
    class Rows {
    public:
        Rows(const metadata::CliTables& tables, std::uint32_t table, std::uint32_t column) {
            const auto count = tables.rows(table);
            if (count > (1u << 20)) {
                throw Failure{Error::LimitExceeded, "CLI relation row limit"};
            }
            rows_.reserve(count);
            for (std::uint32_t row = 1; row <= count; ++row) {
                const auto token = (table << 24) | row;
                rows_.emplace_back(tables.column(token, column), token);
            }
            if (!std::is_sorted(rows_.begin(), rows_.end())) {
                std::sort(rows_.begin(), rows_.end());
            }
        }

        template<class Visitor>
        void visit(std::uint32_t key, Visitor visitor) const {
            auto it = std::lower_bound(rows_.begin(), rows_.end(), Entry{key, 0});
            for (; it != rows_.end() && it->first == key; ++it) {
                visitor(it->second);
            }
        }

    private:
        using Entry = std::pair<std::uint32_t, std::uint32_t>;
        std::vector<Entry> rows_;
    };

    explicit RelationIndex(const metadata::CliTables& tables)
        : interfaces(tables, 9, 0), attributes(tables, 12, 0), implementations(tables, 25, 0),
          parameters(tables, 42, 2), constraints(tables, 44, 0),
          field_rvas(tables, 29, 1), class_sizes(tables, 15, 2) {}

    Rows interfaces;   // TypeDef row number
    Rows attributes;   // HasCustomAttribute
    Rows implementations;  // TypeDef row number
    Rows parameters;   // TypeOrMethodDef
    Rows constraints;  // GenericParam row number
    Rows field_rvas;    // Field row number
    Rows class_sizes;   // TypeDef row number

};

}  // namespace novaclr::types

#endif
