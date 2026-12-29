#ifndef NOVACLR_VM_TYPED_INTEROP_VALUES_H
#define NOVACLR_VM_TYPED_INTEROP_VALUES_H

#include "vm/typed/guid_value.h"
#include "vm/typed/builder.h"
#include "vm/typed/interop_methods.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <vector>

namespace novaclr::vm::typed::interop_record {

// The cells hold managed values. IntPtr is a number and is never dereferenced.
// Snapshot IDs are invocation-local. A managed box owns a copy of its cells.
// Guid handles belong to an invocation and must be expanded before storage.
class Values {
    using Cells = Storage::InteropCells;
    static_assert(Cells{}.size() == layouts[TYPEATTR].width);
    struct Record {
        Cells cells{};
        uint32_t edge = 0; // No supported shape contains more than one managed object.
    };
    std::vector<Record> records_;
    // Numeric GC identities never repeat. This lookup does not root a box.
    std::map<uint32_t, uint32_t> restored_;

    Record snapshot(uint32_t id) const {
        if (id > records_.size()) throw StorageError{3, "invalid interop record"};
        return id ? records_[id - 1] : Record{};
    }

    uint32_t publish(const Record& record) {
        if (records_.size() >= 32768) throw StorageError{7, "interop record budget exhausted"};
        records_.push_back(record);
        return static_cast<uint32_t>(records_.size());
    }

    static Number object(uint64_t value) {
        const auto kind = value ? static_cast<Kind>(value >> 32) : Kind::Object;
        return {kind, static_cast<uint32_t>(value)};
    }

    static uint64_t reference(Record& record, Number input) {
        if (!input.bits) {
            record.edge = 0;
            return 0;
        }
        if (input.kind != Kind::String && input.kind != Kind::Object &&
            input.kind != Kind::Array && input.kind != Kind::ObjectArray)
            throw StorageError{5, "unsupported interop reference"};
        record.edge = input.kind == Kind::String ? 0 : static_cast<uint32_t>(input.bits);
        return (static_cast<uint64_t>(input.kind) << 32) | static_cast<uint32_t>(input.bits);
    }

public:
    uint32_t box(Storage& storage, uint32_t tag, uint32_t id) const {
        if (!valid(tag)) throw StorageError{3, "invalid interop tag"};
        const auto data = snapshot(id);
        return storage.box_interop(tag, layouts[tag].width, data.cells, data.edge);
    }

    uint64_t unbox(const Storage& storage, uint32_t ref) {
        const auto header = storage.unbox_i64(ref, Kind::InteropValue);
        const auto tag = static_cast<uint32_t>(header >> 32);
        if (!valid(tag)) throw StorageError{3, "invalid interop tag"};
        auto it = restored_.find(ref);
        if (it == restored_.end()) {
            Record data;
            data.edge = storage.read_interop(ref, layouts[tag].width, data.cells);
            it = restored_.emplace(ref, publish(data)).first;
        }
        return (uint64_t{tag} << 32) | it->second;
    }

    uint32_t edge(uint32_t id) const { return snapshot(id).edge; }

    Number field(uint32_t& id, const Field& field, uint32_t base, const Number* input, GuidValues& guids) {
        auto data = snapshot(id);
        const auto tag = field.value;
        const auto width = layouts[tag].width;
        if (base >= data.cells.size() || base + field.offset + width > data.cells.size())
            throw StorageError{3, "invalid interop field offset"};
        auto& cell = data.cells[base + field.offset];
        const auto kind = stack_type(tag).kind;
        if (input) {
            if (valid(tag)) {
                const auto source = snapshot(static_cast<uint32_t>(input->bits));
                std::copy_n(source.cells.begin(), width, &cell);
            } else if (tag == Guid) {
                const auto bytes = guids.get(static_cast<uint32_t>(input->bits)).to_byte_array(true);
                std::memcpy(&cell, bytes.data(), bytes.size());
            } else if (tag == Object || tag == IAdviseSink) {
                if (tag == IAdviseSink && input->bits) throw StorageError{5, "unsupported advise sink"};
                cell = reference(data, *input);
            } else if (tag == Int16 || tag == IDLFLAG || tag == PARAMFLAG || tag == LIBFLAGS || tag == TYPEFLAGS) {
                cell = static_cast<uint16_t>(input->bits);
            } else if (tag == Int32 && field.owner == VARDESC_DESCUNION) {
                // oInst aliases the low word of lpvarValue on the supported little-endian targets.
                cell = (cell & 0xffffffff00000000ULL) | static_cast<uint32_t>(input->bits);
            } else {
                cell = kind == Kind::I64 ? input->bits : static_cast<uint32_t>(input->bits);
            }
            id = publish(data);
            return {};
        }
        if (valid(tag)) {
            Record result;
            std::copy_n(&cell, width, result.cells.begin());
            return {kind, publish(result)};
        }
        if (tag == Guid) {
            GuidValues::Guid::Bytes bytes{};
            std::memcpy(bytes.data(), &cell, bytes.size());
            return {kind, guids.restore(bytes)};
        }
        if (tag == Object || tag == IAdviseSink) return object(cell);
        if (tag == Int16 || tag == IDLFLAG || tag == PARAMFLAG || tag == LIBFLAGS || tag == TYPEFLAGS)
            return {Kind::I32, static_cast<uint32_t>((static_cast<uint16_t>(cell) ^ 32768) - 32768)};
        return {kind, kind == Kind::I64 ? cell : static_cast<uint32_t>(cell)};
    }

    template<class Compare>
    bool equal_boxes(uint64_t left, uint64_t right, const StringPool& strings, Compare compare) const {
        const auto tag = static_cast<uint32_t>(left >> 32);
        if (tag != (right >> 32) || !valid(tag)) return false;
        auto a = snapshot(static_cast<uint32_t>(left));
        const auto b = snapshot(static_cast<uint32_t>(right));
        for (const auto& f : fields) {
            if (f.owner != tag) continue;
            auto& x = a.cells[f.offset];
            const auto y = b.cells[f.offset];
            if (x == y) continue;
            if (f.value == String && strings.equal(static_cast<uint32_t>(x), static_cast<uint32_t>(y))) x = y;
            if (f.value == Object && compare(object(x), object(y))) x = y;
        }
        if (tag == HandleRef) {
            if (!compare(object(a.cells[0]), object(b.cells[0]))) return false;
            a.cells[0] = b.cells[0];
        }
        return a.cells == b.cells;
    }

    Number invoke(const Call& call, uint32_t receiver, const Number* args, Storage& storage, StringPool& strings) {
        const auto op = static_cast<Op>(call.id);
        const bool sign = call.owner.token == CLong;
        const auto native = stack_type(IntPtr).kind;
        // The Windows ABI keeps C long at 32 bits on x64. LP64 targets use
        // the full native word. No native address or OS handle is accessed.
        constexpr bool wide = sizeof(long) == 8;
        const auto low = static_cast<uint32_t>(args[0].bits);
        Record data{};
        if (op == From32 || op == FromNative) {
            const uint64_t extended = sign && (low & 0x80000000u) ? low | 0xffffffff00000000ULL : low;
            if (!wide && op == FromNative && native == Kind::I64 && extended != args[0].bits)
                throw StorageError{6, "System.OverflowException"};
            data.cells[0] = wide && op == FromNative ? args[0].bits : extended;
        } else if (op == HandleCtor) {
            data.cells[0] = reference(data, args[0]);
            data.cells[1] = args[1].bits;
        } else if (op == OffsetCtor) {
            if (low && args[0].kind != Kind::Array) {
                if (args[0].kind == Kind::ByteArray || args[0].kind == Kind::CharArray)
                    throw StorageError{5, "unsupported offset array storage"};
                throw StorageError{6, "System.ArgumentException"};
            }
            const uint64_t size = low ? static_cast<uint64_t>(storage.length(low)) * 4 : 0;
            if (args[1].bits > size) throw StorageError{6, "System.IndexOutOfRangeException"};
            data.cells[0] = reference(data, args[0]);
            data.cells[1] = args[1].bits;
            data.cells[2] = size;
        } else {
            const auto value = snapshot(call.signature.instance ? receiver : low);
            const auto raw = value.cells[0];
            switch (op) {
            case GetValue: return {native, native == Kind::I64 ? raw : static_cast<uint32_t>(raw)};
            case GetWrapper: case GetArray: return object(raw);
            case GetHandle: case ConvertHandle: return {native, value.cells[1]};
            case GetOffset: return {Kind::I32, value.cells[1]};
            case Format: {
                const uint8_t format = wide ? (sign ? 10 : 11) : (sign ? 8 : 9);
                return {Kind::String, strings.create(builder_scalar(format, raw))};
            }
            case Hash:
                if (call.owner.token == ArrayWithOffset) return {Kind::I32, value.cells[2]};
                return {Kind::I32, static_cast<uint32_t>(wide ? raw ^ (raw >> 32) : raw)};
            case EqualBox:
                if (args[0].kind != Kind::InteropValue || (args[0].bits >> 32) != call.owner.token)
                    return {Kind::I32, 0};
                [[fallthrough]];
            case EqualTyped: case Equal: case Unequal: {
                const auto other = call.signature.instance ? low : static_cast<uint32_t>(args[1].bits);
                return {Kind::I32, (value.cells == snapshot(other).cells) != (op == Unequal)};
            }
            default: throw StorageError{3, "invalid interop operation"};
            }
        }
        return {Kind::InteropValue, publish(data)};
    }
};

}  // namespace novaclr::vm::typed::interop_record
#endif
