#ifndef NOVACLR_VM_TYPED_SQL_EXTRA_H
#define NOVACLR_VM_TYPED_SQL_EXTRA_H

#include "vm/typed/date_value.h"
#include "vm/typed/guid_value.h"
#include "vm/typed/sql_decimal.h"

namespace novaclr::vm::typed::sql::extra {

#include "vm/typed/sql_stamp.inc"
#include "vm/typed/sql_binary.inc"

inline bool handles(const Call& call) {
    return extra_type(call.owner) || extra_type(call.signature.result) ||
           (!call.signature.parameters.empty() && extra_type(call.signature.parameters.front()));
}

inline Cell evaluate(const Call& call, Cell self, const Cell* args, StringPool& strings,
                     Bytes& bytes, GuidValues& guids, ScanBudget& budget) {
    const auto member = static_cast<Member>(call.id);
    const auto operation = static_cast<ExtraOp>(call.id);
    const auto op = static_cast<Op>(call.id);
    const auto& sig = call.signature;
    const auto source = sig.instance ? call.owner : sig.parameters.front();
    const auto a = sig.instance ? self : args[0], b = sig.instance ? args[0] : args[1];
    const auto parse_text = [&](Cell text, Type type, bool literal_null) {
        if (!low(text)) throw StorageError{6, "System.ArgumentNullException"};
        const auto& value = strings.text(low(text));
        if (literal_null && value == u"Null") return Cell{};
        return type == stamp_type ? stamp::parse(value) : parse_guid(value, guids);
    };
    if (member == Member::Parse || operation == ExtraOp::FromText)
        return a.present ? parse_text(a, sig.result, true) : Cell{};
    if (member == Member::Constructor || operation == ExtraOp::From || operation == ExtraOp::Wrap) {
        const Type type = sig.instance ? source : sig.result;
        if (type == stamp_type) return stamp::construct(args, sig.parameters.size());
        if (type == binary_type) {
            if (!low(args[0])) return {};
            return scalar(operation == ExtraOp::Wrap ? low(args[0]) : copy(bytes, low(args[0])));
        }
        if (sig.parameters.size() == 11) return guid_parts(args, guids);
        if (sig.parameters.front().kind == Kind::String) return parse_text(args[0], type, false);
        if (sig.parameters.front().kind == Kind::ByteArray) return read_guid(low(args[0]), bytes, guids);
        return scalar(low(args[0]));
    }
    if (member == Member::IsNull) return integer(!a.present);
    if (member == Member::Compare || member == Member::Equals || (op >= Op::Equal && op <= Op::GreaterEqual)) {
        if (!a.present || !b.present) {
            if (member == Member::Compare) return integer(static_cast<uint32_t>(int(a.present) - int(b.present)));
            if (member == Member::Equals) return integer(a.present == b.present);
            return {};
        }
        const auto diff = source == binary_type ? budget.compare(low(a), low(b), bytes) :
            source == guid_type ? compare_guids(guids.get(low(a)), guids.get(low(b))) :
            int(a.value.bits > b.value.bits) - int(a.value.bits < b.value.bits);
        if (member == Member::Compare) return integer(static_cast<uint32_t>(diff));
        if (member == Member::Equals) return integer(diff == 0);
        return scalar(op == Op::Equal ? diff == 0 : op == Op::Unequal ? diff != 0 :
                      op == Op::Greater ? diff > 0 : op == Op::Less ? diff < 0 :
                      op == Op::LessEqual ? diff <= 0 : diff >= 0);
    }
    if (!a.present) {
        if (member == Member::Hash) return integer(0);
        if (member == Member::Format) return {{Kind::String, strings.create(u"Null")}, true};
        if (operation == ExtraOp::Bytes) return {{Kind::ByteArray, 0}, true};
        if (sig.result.kind == Kind::SqlScalar) return {};
        throw StorageError{6, "System.Data.SqlTypes.SqlNullValueException"};
    }
    if (member == Member::Value) {
        if (source == binary_type) return {{Kind::ByteArray, copy(bytes, low(a))}, true};
        if (source == stamp_type) return {{Kind::DateTime, stamp::to_native(a.value.bits)}, true};
        return {{Kind::GuidValue, low(a)}, true};
    }
    if (member == Member::Format || operation == ExtraOp::ToText) {
        const auto id = strings.create(source == binary_type ? binary_text(bytes.size(low(a))) :
            source == guid_type ? guid_text(guids.get(low(a))) :
            date_output({Kind::DateTime, stamp::to_native(a.value.bits)}, u"MM/dd/yyyy HH:mm:ss", {}));
        return operation == ExtraOp::ToText ? sql_text::make(id) : Cell{{Kind::String, id}, true};
    }
    if (member == Member::Hash) {
        if (source == binary_type) return integer(budget.hash(low(a), bytes));
        if (source == guid_type) return integer(hash_guid(guids.get(low(a))));
        const auto ticks = stamp::to_native(a.value.bits);
        return integer(static_cast<uint32_t>(ticks ^ (ticks >> 32)));
    }
    if (operation == ExtraOp::ToBinary) return scalar(from_guid(guids.get(low(a)), bytes));
    if (operation == ExtraOp::ToGuid) return read_guid(low(a), bytes, guids);
    if (operation == ExtraOp::Bytes) return {{Kind::ByteArray, from_guid(guids.get(low(a)), bytes)}, true};
    if (operation == ExtraOp::Length) return integer(bytes.size(low(a)));
    if (operation == ExtraOp::Item) return integer(bytes.read(low(a), low(b)));
    if (operation == ExtraOp::TimeTicks) return integer(static_cast<uint32_t>(a.value.bits % stamp::day));
    if (operation == ExtraOp::DayTicks)
        return integer(static_cast<uint32_t>(a.value.bits / stamp::day - stamp::epoch));
    if (source == binary_type && op == Op::Add) return b.present ? scalar(copy(bytes, low(a), low(b))) : Cell{};
    if (source == stamp_type && (op == Op::Add || op == Op::Sub)) return stamp::add(a, b, op == Op::Sub);
    throw StorageError{3, "invalid SQL value operation"};
}

}  // namespace novaclr::vm::typed::sql::extra
#endif
