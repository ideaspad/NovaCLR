#ifndef NOVACLR_VM_TYPED_TABLE_READ_H
#define NOVACLR_VM_TYPED_TABLE_READ_H

#include "vm/typed/blob_reader.h"
#include "vm/typed/metadata_value.h"
#include "vm/typed/table_bind.h"

namespace novaclr::vm::typed::symbols {

inline const metadata_handle::Coded& coded_layout(std::string_view name) {
    for (const auto& layout : metadata_handle::coded)
        if (layout.name == name) return layout;
    throw StorageError{3, "invalid coded index name"};
}

// A row borrows the reader ID and keeps the row number separately. Fetch
// columns lazily so copying a row does not dereference an invalid handle.
template<class Root> struct TableData {
    const Root& root;
    FrameBlocks& blocks;

    uint32_t cell(uint32_t table, uint32_t rid, uint32_t column) const {
        if (table >= root.rows.size() || !rid || rid > root.rows[table]) bad_image();
        const auto& layout = root.layouts[table];
        if (column >= layout.columns) bad_image();
        const uint32_t bytes = layout.offsets[column + 1] - layout.offsets[column];
        const auto at = root.starts[table] + uint64_t{rid - 1} * layout.size() + layout.offsets[column];
        if (at + bytes > root.size) bad_image();
        return low(blocks.read(root.block, root.start + at, bytes));
    }

    // Association tables are ordered by the parent column. Both bounds
    // are found independently, including in large runs of identical keys.
    uint32_t lower(uint32_t table, uint32_t column, uint32_t key) const {
        uint32_t begin = 1, end = root.rows[table] + 1;
        while (begin < end) {
            const auto mid = begin + ((end - begin) >> 1);
            if (cell(table, mid, column) < key) begin = mid + 1;
            else end = mid;
        }
        return begin;
    }
    uint32_t find(uint32_t table, uint32_t column, uint32_t key) const {
        const auto first = lower(table, column, key);
        return first <= root.rows[table] && cell(table, first, column) == key ? first : 0;
    }
    uint64_t matching(uint32_t table, uint32_t column, uint32_t key) const {
        const auto first = find(table, column, key);
        if (!first) return 0;
        const auto end = lower(table, column, key + 1);
        if (end < first) bad_image();
        return pair(first, end - first);
    }
    uint64_t children(uint32_t table, uint32_t rid, uint32_t target) const {
        if (target == 42) return matching(42, 2, (rid << 1) | (table == 6));
        if (target == 9 || target == 25 || target == 44) return matching(target, 0, rid);
        if (target == 20 || target == 23) {
            table = target == 20 ? 18 : 21;
            rid = find(table, 0, rid);
            if (!rid) return 0;
        }
        const auto col = table == 50 ? (target == 51 ? 2u : 3u) :
                         table == 18 || table == 21 ? 1u : target == 4 ? 4u : 5u;
        const auto first = cell(table, rid, col);
        const auto stop = root.rows[target] + 1;
        const auto next = rid < root.rows[table] ? cell(table, rid + 1, col) : stop;
        if (!first) return 0;
        if (next < first || next > stop) bad_image();
        return pair(first, next - first);
    }
    uint32_t declaring(uint32_t table, uint32_t rid) const {
        if (table == 2) {
            const auto nested = find(41, 0, rid);
            return nested ? cell(41, nested, 1) : 0;
        }
        if (!rid || rid > root.rows[table]) return 0;
        const auto parent = table == 20 ? 18u : table == 23 ? 21u : 2u;
        const auto col = parent != 2 ? 1u : table == 4 ? 4u : 5u;
        const auto owner = lower(parent, col, rid + 1) - 1;
        return !owner || parent == 2 ? owner : cell(parent, owner, 0);
    }

    uint32_t field(const table_types::Field& f, uint32_t rid) const {
        using table_types::Form;
        if (f.table == 28 && !rid) return 0;
        const auto raw = cell(f.table, rid, f.column);
        switch (f.form) {
        case Form::File: return !(raw & 1);
        case Form::Nested: return (raw & 7) >= 2;
        case Form::Forwarder: return (raw & 0x200000) && (cell(f.table, rid, 4) & 3) == 1;
        case Form::Coded: {
            const auto& layout = coded_layout(f.name);
            const auto tag = raw & ((1u << layout.shift) - 1);
            const auto index = raw >> layout.shift;
            if (tag >= layout.size || layout.tags[tag] == 255 || index > 0xffffff) bad_image();
            return (uint32_t{layout.tags[tag]} << 24) | index;
        }
        case Form::Handle:
            if (raw > 0xffffff) bad_image();
            break;
        case Form::Guid: case Form::Document: case Form::String: case Form::Blob: case Form::Namespace:
            if (raw > metadata_handle::offset_mask) bad_image();
            break;
        default: break;
        }
        return raw;
    }
};

template<class View, class Root>
Number read_table(const std::vector<Root>& roots, const Call& call, uint64_t& self, const Number* input, FrameBlocks& blocks) {
    namespace tt = table_types;
    namespace mh = metadata_handle;
    using tt::Op;
    const auto op = static_cast<Op>(call.id);
    const auto output = call.signature.result;
    const auto result = output.kind;
    const auto a = low(input[0].bits);
    // Collections are (first row, count). Iterators keep an independent
    // (current row, remaining count) snapshot and reset Current at the end.
    switch (op) {
    case Op::ChildMove:
        if (!self) return {result, 0};
        break;
    case Op::ChildCurrent: return {result, low(self) & 0xffffffu};
    case Op::Dispose: return {};
    case Op::Count: case Op::Packing: return {result, high(self)};
    case Op::LayoutSize: case Op::Current: return {result, low(self)};
    case Op::LayoutDefault: return {result, self == 0};
    case Op::Item:
        if (a >= high(self)) range_error();
        return {result, low(self) + a};
    case Op::Enumerator: return {result, pair(low(self) ? low(self) - 1 : 0, high(self))};
    case Op::Move: {
        const bool more = high(self) != 0;
        self = more ? pair(low(self) + 1, high(self) - 1) : 0;
        return {result, more};
    }
    default: break;
    }
    const auto id = op == Op::ChildMove ? low(self >> 48) : call.signature.instance ? low(self) : a;
    if (!id && !call.signature.instance) null_error();
    if (!id && call.owner == value(MethodImport)) return {result, 0};
    if (!id && (call.owner == value(PropertyAccessors) || call.owner == value(EventAccessors))) return {result, 0};
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > roots.size()) bad_image();
    const auto& root = roots[id - 1];
    const TableData<Root> data{root, blocks};
    if (op == Op::Size || op == Op::Offset) {
        const auto t = low(input[1].bits);
        if (t >= root.layouts.size() || (t >= 45 && t < 48)) range_error();
        return {result, op == Op::Size ? root.layouts[t].size() : root.starts[t]};
    }
    if (op == Op::ChildMove) {
        const auto scope = low(self >> 24) & 0xffffffu;
        const auto previous = low(self) & 0xffffffu;
        const auto method = data.cell(50, scope, 0);
        const auto end = [&](uint32_t row) { return data.cell(50, row, 4) + data.cell(50, row, 5); };
        const auto stop = end(scope);
        auto current = previous ? previous + 1 : scope + 1;
        const auto skip_until = previous ? end(previous) : 0u;
        while (current <= root.rows[50] && data.cell(50, current, 0) == method) {
            const auto start = data.cell(50, current, 4);
            if (start >= stop) break;
            if (start >= skip_until) {
                self = (self & ~0xffffffull) | current;
                return {result, 1};
            }
            ++current;
        }
        self = 0;
        return {result, 0};
    }
    if (op == Op::All) return {result, pair(1, root.rows[output.token - tt::collection_base])};
    if (op == Op::Row) return {result, pair(id, a)};
    const auto owner = call.owner.token;
    const auto table = owner == ModuleRow ? 0u : owner == AssemblyRow ? 32u : owner == MethodImport ? 28u :
                       owner >= tt::row_base ? owner - tt::row_base : 0u;
    const auto rid = owner == ModuleRow || owner == AssemblyRow ? 1u : high(self);
    if (op >= Op::FieldBase) {
        const auto index = call.id - static_cast<uint32_t>(Op::FieldBase);
        if (index >= std::size(tt::fields)) bad_image();
        return {result, data.field(tt::fields[index], rid)};
    }
    if (op >= Op::Accessor) {
        const auto selector = call.id - static_cast<uint32_t>(Op::Accessor);
        const auto range = data.matching(24, 2, rid);
        for (uint32_t i = 0; i < high(range); ++i)
            if (data.cell(24, low(range) + i, 0) == selector)
                return {result, data.cell(24, low(range) + i, 1)};
        return {result, 0};
    }
    const auto key = [&](std::string_view name) {
        return mh::encode(coded_layout(name), op == Op::AttrByHandle ? a : (table << 24) | rid);
    };
    switch (op) {
    case Op::LocalScopes: return {result, data.matching(50, 0, a)};
    case Op::EndOffset: return {result, data.cell(50, rid, 4) + data.cell(50, rid, 5)};
    case Op::Kickoff: {
        const auto row = data.find(54, 0, rid);
        return {result, row ? data.cell(54, row, 1) : 0};
    }
    case Op::LocalSignature: {
        const auto offset = data.cell(49, rid, 1);
        if (!offset) return {result, 0};
        const View view(root, blocks);
        const auto range = view.blob(offset, false);
        uint32_t pos = range.start, sig = 0;
        if (!view.unpack(pos, pos + range.length, sig) || sig > 0xffffff) bad_image();
        return {result, sig};
    }
    case Op::ScopeChildren:
        // The frame admits at most 1024 readers and each RID is 24 bits.
        return {result, (uint64_t{id} << 48) | (uint64_t{rid} << 24)};
    case Op::DebugAttributes: {
        const auto& layout = coded_layout("HasCustomDebugInformation");
        const auto source = (a >> 24) & 0x7fu;
        for (uint32_t i = 0; i < layout.size; ++i)
            if (layout.tags[i] == source) return {result, data.matching(55, 0, mh::encode(layout, a))};
        return {result, 0};
    }
    case Op::Accessors: return {result, pair(id, (rid << 1) | (table == 23))};
    case Op::Attributes: case Op::AttrByHandle: {
        // A handle outside HasCustomAttribute (e.g. MethodImpl) has no
        // attributes. The standalone CodedIndex API still rejects it.
        const auto& layout = coded_layout("HasCustomAttribute");
        const auto source = op == Op::AttrByHandle ? (a >> 24) & 0x7fu : table;
        for (uint32_t i = 0; i < layout.size; ++i)
            if (layout.tags[i] == source) return {result, data.matching(12, 0, key(layout.name))};
        return {result, 0};
    }
    case Op::Security: return {result, data.matching(14, 1, key("HasDeclSecurity"))};
    case Op::Children: return {result, data.children(table, rid, output.token - tt::collection_base)};
    case Op::Default: return {result, data.find(11, 1, key("HasConstant"))};
    case Op::Import: return {result, pair(id, data.find(28, 1, (rid << 1) | 1))};
    case Op::Declaring: return {result, data.declaring(table, rid)};
    case Op::Marshal: {
        const auto row = data.find(13, 0, key("HasFieldMarshal"));
        return {result, row ? data.cell(13, row, 1) : 0};
    }
    case Op::Layout: {
        const auto row = data.find(15, 2, rid);
        if (!row) return {result, 0};
        const auto size = data.cell(15, row, 1);
        if (size > 0x7fffffffu) bad_image();
        return {result, pair(size, data.cell(15, row, 0))};
    }
    case Op::FieldOffset: case Op::Rva: {
        const auto source = op == Op::Rva ? 29u : 16u;
        const auto row = data.find(source, 1, rid);
        return {result, row ? data.cell(source, row, 0) : op == Op::Rva ? 0u : 0xffffffffu};
    }
    case Op::Kind: {
        const View view(root, blocks);
        const auto signature = view.blob(data.cell(table, rid, table == 10 ? 2 : 0), false);
        if (!signature.length) bad_image();
        const auto code = view.byte(signature.start) & 15;
        if (code <= 5 || code == 9) return {result, 0};
        if (code == (table == 10 ? 6u : 7u)) return {result, 1};
        bad_image();
    }
    default: throw StorageError{3, "invalid metadata row operation"};
    }
}

}  // namespace novaclr::vm::typed::symbols
#endif
