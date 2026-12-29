#ifndef NOVACLR_VM_TYPED_SQL_BUFFERS_H
#define NOVACLR_VM_TYPED_SQL_BUFFERS_H

#include "vm/typed/char_span.h"
#include "vm/typed/sql_extra.h"

namespace novaclr::vm::typed::sql {

// Storage is fixed-capacity. SetNull resets the logical length but retains
// the backing array, so another reference can revive the same SQL wrapper.
class Buffers {
    struct Entry {
        Kind kind;
        uint32_t array;
        uint32_t length;
        bool present;
    };

    std::vector<Entry> values_;
    uint32_t budget_ = 64 * 1024 * 1024;

    [[noreturn]] static void invalid() { throw StorageError{6, "System.Data.SqlTypes.SqlTypeException"}; }
    [[noreturn]] static void range() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
    [[noreturn]] static void missing() { throw StorageError{6, "System.Data.SqlTypes.SqlNullValueException"}; }

    void charge(uint32_t count) {
        if (count > budget_) throw StorageError{7, "SQL buffer copy limit"};
        budget_ -= count;
    }

    Entry& get(uint32_t id, Kind kind) {
        if (!id) throw StorageError{6, "System.NullReferenceException"};
        if (id > values_.size() || values_[id - 1].kind != kind)
            throw StorageError{3, "invalid SQL buffer"};
        return values_[id - 1];
    }

public:
    Cell evaluate(const Call& call, uint32_t self, const Cell* input, StringPool& strings,
                  Bytes& bytes, Chars& chars) {
        const auto op = static_cast<BufferOp>(call.id);
        const auto& sig = call.signature;
        const auto kind = sig.instance ? call.owner.kind :
                          op == BufferOp::ToScalar ? sig.parameters.front().kind : sig.result.kind;
        const bool text = kind == Kind::SqlCharBuffer;
        const auto array = text ? Kind::CharArray : Kind::ByteArray;
        const auto size = [&](uint32_t id) { return text ? chars.size(id) : bytes.size(id); };
        const auto read = [&](uint32_t id, uint32_t i) -> uint32_t {
            return text ? chars.read(id, i) : bytes.read(id, i);
        };
        const auto write = [&](uint32_t id, uint32_t i, uint32_t data) {
            if (text) chars.write(id, i, static_cast<uint16_t>(data));
            else bytes.write(id, i, static_cast<uint8_t>(data));
        };
        const auto copy = [&](uint32_t dst, uint32_t start, uint32_t src, uint32_t from, uint32_t count) {
            charge(count);
            if (src == dst && start > from && start - from < count) {
                for (uint32_t i = count; i-- > 0;) write(dst, start + i, read(src, from + i));
            } else {
                for (uint32_t i = 0; i < count; ++i) write(dst, start + i, read(src, from + i));
            }
        };
        const auto a = input[0];
        const auto bits = a.value.bits;
        if (op == BufferOp::Construct || op == BufferOp::Null || op == BufferOp::FromScalar) {
            uint32_t id = 0;
            if (!sig.parameters.empty() && a.present) {
                id = fixed::low(a);
                if (sig.parameters.front().kind == Kind::SqlScalar)
                    id = text ? chars.create(strings.text(id)) : extra::copy(bytes, id);
            }
            if (values_.size() >= 65536) throw StorageError{7, "SQL buffer count limit"};
            values_.push_back({kind, id, id ? size(id) : 0, id != 0});
            return {{kind, values_.size()}, true};
        }
        auto& v = get(sig.instance ? self : fixed::low(a), kind);
        const auto capacity = v.array ? size(v.array) : 0;
        if (op == BufferOp::IsNull) return integer(!v.present);
        if (op == BufferOp::MaxLength) return {{Kind::I64, v.array ? capacity : UINT64_MAX}, true};
        if (op == BufferOp::Buffer) return {{array, v.array}, true};
        if (op == BufferOp::SetNull) {
            v.present = false;
            v.length = 0;
            return {};
        }
        if (op == BufferOp::SetLength) {
            if (!v.array) invalid();
            if (bits > capacity) range();
            v.present = true;
            v.length = fixed::low(a);
            return {};
        }
        if (op == BufferOp::Write || op == BufferOp::Set) {
            if (!v.array) invalid();
            if (bits >> 63) range();
            if (bits > v.length) invalid();
            const auto pos = fixed::low(a);
            if (op == BufferOp::Set) {
                if (pos == capacity) invalid();
                write(v.array, pos, fixed::low(input[1]));
                v.length = std::max(v.length, pos + 1);
            } else {
                const auto from = fixed::low(input[1]);
                if (!from) throw StorageError{6, "System.ArgumentNullException"};
                const auto index = fixed::low(input[2]), count = fixed::low(input[3]);
                if (index > size(from) || count > size(from) - index) range();
                if (count > capacity - pos) invalid();
                copy(v.array, pos, from, index, count);
                v.length = std::max(v.length, pos + count);
            }
            v.present = true;
            return {};
        }
        if (!v.present) {
            if (op == BufferOp::ToScalar) return {};
            missing();
        }
        if (op == BufferOp::Length) return {{Kind::I64, v.length}, true};
        if (op == BufferOp::Storage) return integer(0); // StorageState.Buffer
        if (op == BufferOp::Get) {
            if (bits >= v.length) range();
            return integer(read(v.array, fixed::low(a)));
        }
        if (op == BufferOp::Read) {
            const auto dst = fixed::low(input[1]);
            if (!dst) throw StorageError{6, "System.ArgumentNullException"};
            const auto index = fixed::low(input[2]), count = fixed::low(input[3]);
            if (bits > v.length || index > size(dst) || count > size(dst) - index) range();
            const auto actual = std::min(count, v.length - fixed::low(a));
            copy(dst, index, v.array, fixed::low(a), actual);
            return {{Kind::I64, actual}, true};
        }
        if (op == BufferOp::Value || op == BufferOp::ToScalar) {
            if (op == BufferOp::ToScalar && text)
                return sql_text::make(strings.create(chars.array(v.array).substr(0, v.length)));
            const auto count = static_cast<int32_t>(v.length);
            const auto id = text ? chars.create(count) : bytes.create(count);
            copy(id, 0, v.array, 0, v.length);
            return op == BufferOp::ToScalar ? scalar(id) : Cell{{array, id}, true};
        }
        throw StorageError{3, "invalid SQL buffer operation"};
    }
};

}  // namespace novaclr::vm::typed::sql
#endif
