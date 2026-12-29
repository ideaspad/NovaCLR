#include "vm/typed/array_callback.h"

#include "interp/arithmetic.h"
#include "vm/typed/delegate_bind.h"

namespace novaclr::vm::typed {
namespace {

using Op = ArrayCallbackOp;
constexpr Type array{Kind::Array};
constexpr Type integer{Kind::I32};

struct Callback {
    std::string_view name;
    Op operation;
    std::string_view family = "Predicate`1";
};

constexpr Callback callbacks[] = {
    {"Exists", Op::Exists}, {"Find", Op::Find}, {"FindAll", Op::FindAll},
    {"FindIndex", Op::FindIndex}, {"FindLast", Op::FindLast},
    {"FindLastIndex", Op::FindLastIndex}, {"TrueForAll", Op::TrueForAll},
    {"ForEach", Op::ForEach, "Action`1"}, {"ConvertAll", Op::ConvertAll, "Converter`2"},
    {"Sort", Op::Sort, "Comparison`1"},
};

bool output(Shape& shape, Op op, Type& result) {
    result = integer;
    switch (op) {
    case Op::Find: case Op::FindLast: return shape.take({0x1e, 0});
    case Op::Exists: case Op::TrueForAll: return shape.take({2});
    case Op::FindIndex: case Op::FindLastIndex: return shape.take({8});
    case Op::FindAll: case Op::ConvertAll:
        result = array;
        return shape.take({0x1d, 0x1e, static_cast<uint8_t>(op == Op::ConvertAll)});
    case Op::ForEach: case Op::Sort:
        result = {};
        return shape.take({1});
    default: return false;
    }
}

bool bind_contract(const BindingRequest& request, Call& result) {
    constexpr auto identity = "System.Diagnostics.Contracts, Version=10.0.0.0, Culture=neutral, "
                              "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if ((request.parent & 7u) != 1 || !assembly_type_ref(request.module, request.parent >> 3,
        "Contract", "System.Diagnostics.Contracts", identity)) return false;
    auto shape = request.shape;
    const auto bind = [&](Op op, std::initializer_list<Type> args) {
        result = {{integer, args, false}, {}, request.token, Builtin::ArrayCallback, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    if (request.instantiated) {
        if (request.method_arity != 1 || request.method_argument_tag != 8) return false;
        if (name == "Result" && shape.end({0x10, 1, 0, 0x1e, 0})) return bind(Op::ContractDefault, {});
        if (name == "OldValue" && shape.end({0x10, 1, 1, 0x1e, 0, 0x1e, 0}))
            return bind(Op::ContractDefault, {integer});
        if (name == "ValueAtReturn" && shape.end({0x10, 1, 1, 0x1e, 0, 0x10, 0x1e, 0}))
            return bind(Op::ContractReturn, {{Kind::ByRef}});
    }
    if (name != "ForAll" && name != "Exists") return false;
    if (request.instantiated) {
        if (!shape.take({0x10, 1, 2, 2, 0x15, 0x12}) ||
            !shape.runtime("IEnumerable`1", "System.Collections.Generic") ||
            !shape.take({1, 0x1e, 0, 0x15, 0x12}) || !shape.runtime("Predicate`1") ||
            !shape.end({1, 0x1e, 0})) return false;
    } else if (!shape.take({0, 3, 2, 8, 8, 0x15, 0x12}) || !shape.runtime("Predicate`1") ||
               !shape.end({1, 8})) return false;
    auto predicate = int_delegate_spec(request.module, "Predicate`1");
    if (predicate.kind == Kind::Void) predicate = {Kind::Null};
    const auto op = name == "ForAll" ? Op::ContractAll : Op::ContractAny;
    return request.instantiated ? bind(op, {{Kind::IntEnumerable}, predicate}) :
                                  bind(op, {integer, integer, predicate});
}

[[noreturn]] void out_of_range() {
    throw StorageError{6, "System.ArgumentOutOfRangeException"};
}

[[noreturn]] void null_argument() {
    throw StorageError{6, "System.ArgumentNullException"};
}

Number number(int32_t value) {
    return {Kind::I32, static_cast<uint32_t>(value)};
}

}  // namespace

bool bind_array_callback(const BindingRequest& request, Call& result) {
    if ((request.name == "ForAll" || request.name == "Exists" || request.name == "OldValue" ||
         request.name == "Result" || request.name == "ValueAtReturn") && bind_contract(request, result)) return true;
    if (!request.instantiated || !request.runtime_owner("Array")) return false;
    if (request.name == "Resize" && request.method_arity == 1 &&
        request.shape.end({0x10, 1, 2, 1, 0x10, 0x1d, 0x1e, 0, 8})) {
        constexpr Type address{Kind::ReferenceAddress, static_cast<uint32_t>(Kind::Array)};
        result = {{{}, {address, integer}, false}, array, request.token,
                  Builtin::ArrayCallback, static_cast<uint32_t>(Op::Resize)};
        return true;
    }
    for (const auto& entry : callbacks) {
        if (request.name != entry.name) continue;
        const auto op = entry.operation;
        const uint8_t arity = op == Op::ConvertAll ? 2 : 1;
        if (request.method_arity != arity) return false;
        const bool indexed = op == Op::FindIndex || op == Op::FindLastIndex;
        for (uint8_t count = 2; count <= (indexed ? 4 : 2); ++count) {
            auto s = request.shape;
            Type ret;
            if (!s.take({0x10, arity, count}) || !output(s, op, ret) ||
                !s.take({0x1d, 0x1e, 0})) continue;
            if (count >= 3 && !s.take({8})) continue;
            if (count == 4 && !s.take({8})) continue;
            if (!s.take({0x15, 0x12}) || !s.runtime(entry.family)) continue;
            if (arity == 2 ? !s.end({2, 0x1e, 0, 0x1e, 1}) : !s.end({1, 0x1e, 0})) continue;
            auto callback = int_delegate_spec(request.module, entry.family);
            // A call passing a null literal can lack any corresponding TypeSpec.
            // In that case do not accept an arbitrary delegate as a substitute.
            if (callback.kind == Kind::Void) callback = {Kind::Null};
            std::vector<Type> args(count, integer);
            args.front() = array;
            args.back() = callback;
            result = {{ret, args, false}, array, request.token,
                      Builtin::ArrayCallback, static_cast<uint32_t>(op)};
            return true;
        }
    }
    return false;
}

Number run_array_callback(Storage& storage, ArrayCallbackOp op, const std::vector<Number>& args,
                          uint32_t& find_all_empty, const ArrayComparison& invoke) {
    constexpr Number done{Kind::Void, 0};
    const auto ref = static_cast<uint32_t>(args.at(0).bits);
    if (!ref) null_argument();
    const auto size = storage.length(ref);
    const auto arg = [&](size_t i) { return interp::signed_bits(static_cast<uint32_t>(args.at(i).bits)); };
    const bool backwards = op == Op::FindLast || op == Op::FindLastIndex;
    // FindIndex validates its range before the predicate. FindLastIndex
    // checks for a null predicate first, even with a bad start index.
    if (op != Op::FindIndex && !args.back().bits) null_argument();
    const auto start = args.size() > 2 ? arg(1) : (backwards ? size - 1 : 0);
    if (backwards ? (size ? start < 0 || start >= size : start != -1) : (start < 0 || start > size)) {
        out_of_range();
    }
    const auto available = backwards ? start + 1 : size - start;
    const auto count = args.size() == 4 ? arg(2) : available;
    if (count < 0 || count > available) out_of_range();
    if (!args.back().bits) null_argument();
    if (op == Op::Sort) {
        sort_with_callback(storage, ref, invoke);
        return done;
    }

    const auto converted = op == Op::ConvertAll ? storage.array(size) : 0;
    Storage::CallbackRoot keep_result(storage, converted);
    std::vector<int32_t> found;
    for (int32_t step = 0; step < count; ++step) {
        const auto i = backwards ? start - step : start + step;
        const auto value = invoke(storage.element(ref, i), 0);
        switch (op) {
        case Op::ConvertAll: storage.set_element(converted, i, value); break;
        case Op::ForEach: break;
        case Op::TrueForAll: if (!value) return number(0); break;
        case Op::Exists: if (value) return number(1); break;
        case Op::FindIndex: case Op::FindLastIndex: if (value) return number(i); break;
        // The callback may have modified this element through an alias.
        case Op::Find: case Op::FindLast: if (value) return number(storage.element(ref, i)); break;
        case Op::FindAll: if (value) found.push_back(storage.element(ref, i)); break;
        default: throw StorageError{3, "invalid array callback operation"};
        }
    }
    switch (op) {
    case Op::ConvertAll: return {Kind::Array, converted};
    case Op::ForEach: return done;
    case Op::TrueForAll: return number(1);
    case Op::FindIndex: case Op::FindLastIndex: return number(-1);
    case Op::FindAll: {
        if (found.empty()) {
            if (!find_all_empty) find_all_empty = storage.array(0);
            return {Kind::Array, find_all_empty};
        }
        const auto length = static_cast<int32_t>(found.size());
        const auto output_ref = storage.array(length);
        for (int32_t i = 0; i < length; ++i) storage.set_element(output_ref, i, found[i]);
        return {Kind::Array, output_ref};
    }
    case Op::Find: case Op::FindLast: case Op::Exists: return number(0);
    default: throw StorageError{3, "invalid array callback operation"};
    }
}

}  // namespace novaclr::vm::typed
