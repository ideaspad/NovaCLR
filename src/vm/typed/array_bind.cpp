#include "vm/typed/array_bind.h"

#include "vm/typed/array_identity.h"
#include "vm/typed/array_statics.h"
#include "interp/arithmetic.h"
#include "vm/typed/values.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr Type i32{Kind::I32};
constexpr Type i64{Kind::I64};
constexpr Type object{Kind::Object};
constexpr Type array{Kind::Array};
constexpr Type system_array{Kind::SystemArray};
constexpr Number done{Kind::Void, 0};

Number integer(int32_t value) {
    return {Kind::I32, static_cast<uint32_t>(value)};
}

uint32_t handle(Number value) {
    return static_cast<uint32_t>(value.bits);
}

[[noreturn]] void out_of_range() {
    throw StorageError{6, "System.ArgumentOutOfRangeException"};
}

int32_t matrix_extent(int32_t total, int32_t lower, int32_t length) {
    if (length && lower > INT32_MAX - (length - 1)) out_of_range();
    if (length && total > INT32_MAX / length) throw StorageError{7, "matrix length limit"};
    return total * length;
}

int32_t index_of(Number value) {
    const auto low = interp::signed_bits(static_cast<uint32_t>(value.bits));
    if (value.kind == Kind::I64 && value.bits != static_cast<uint64_t>(low)) {
        out_of_range();
    }
    return low;
}

int32_t array_length(const Storage& storage, uint32_t ref) {
    if (!ref) {
        throw StorageError{6, "System.ArgumentNullException"};
    }
    return storage.length(ref);
}

int32_t element_index(const Storage& storage, const std::vector<Number>& args, size_t first) {
    const auto argument = args.at(first);
    if (argument.kind != Kind::I32 && argument.kind != Kind::I64) {
        const auto indices = handle(argument);
        if (array_length(storage, indices) != 1) {
            throw StorageError{6, "System.ArgumentException"};
        }
        return storage.element(indices, 0);
    }
    // Long overloads narrow every index before testing the rank.
    if (args.size() != first + 1) {
        for (size_t i = first; i < args.size(); ++i) {
            index_of(args[i]);
        }
        throw StorageError{6, "System.ArgumentException"};
    }
    return index_of(argument);
}

int32_t element_value(const Storage& storage, Number value) {
    const auto ref = handle(value);
    if (!ref) return 0;
    if (value.kind == Kind::Object) {
        for (const auto kind : {Kind::I32, Kind::I8, Kind::U8, Kind::I16, Kind::U16, Kind::Character}) {
            if (storage.boxed(ref, kind)) return storage.unbox(ref, kind);
        }
        if (storage.boxed(ref, Kind::Boolean) || storage.boxed(ref, Kind::U32)) {
            throw StorageError{6, "System.ArgumentException"};
        }
    }
    throw StorageError{6, "System.InvalidCastException"};
}

uint64_t wide_value(const Storage& storage, Number value, Kind target) {
    const auto ref = handle(value);
    if (!ref) return 0;
    if (value.kind == Kind::Object) {
        if (storage.boxed(ref, target)) return storage.unbox_i64(ref, target);
        for (const auto kind : {Kind::U8, Kind::U16, Kind::Character, Kind::U32}) {
            if (storage.boxed(ref, kind)) return static_cast<uint32_t>(storage.unbox(ref, kind));
        }
        for (const auto kind : {Kind::I8, Kind::I16, Kind::I32}) {
            if (!storage.boxed(ref, kind)) continue;
            if (target != Kind::I64) throw StorageError{6, "System.ArgumentException"};
            return static_cast<uint64_t>(storage.unbox(ref, kind));
        }
        for (const auto kind : {Kind::Boolean, Kind::I64, Kind::U64, Kind::F32, Kind::F64}) {
            if (storage.boxed(ref, kind)) throw StorageError{6, "System.ArgumentException"};
        }
    }
    throw StorageError{6, "System.InvalidCastException"};
}

Number find(const Storage& storage, bool backwards, const std::vector<Number>& args) {
    const auto ref = handle(args.at(0));
    // The non-generic LastIndexOf returns early on an empty array, even
    // when a supplied start or count is outside the array.
    if (backwards && !array_length(storage, ref)) return integer(-1);
    const auto needle = args.at(1);
    const bool matches = needle.kind == Kind::Object && storage.boxed(handle(needle));
    const int32_t value = matches ? storage.unbox(handle(needle)) : 0;
    std::optional<int32_t> start, count;
    if (args.size() > 2) start = index_of(args[2]);
    if (args.size() > 3) count = index_of(args[3]);
    const auto result = backwards ? storage.last_index_of(ref, value, start, count)
                                  : storage.index_of(ref, value, start.value_or(0), count);
    return integer(matches ? result : -1);
}

// The order of equal keys is visible through the paired items. Use median
// partitioning above 16 keys and insertion sort below it. Depth is bounded
// independently of the input distribution, including sorted runs and ties.
class ArraySort {
public:
    ArraySort(Storage& storage, uint32_t keys, uint32_t items, const ArrayComparison* compare = nullptr)
        : storage_(storage), keys_(keys), items_(items), compare_(compare) {}

    ArraySort(Storage& storage, std::vector<int32_t>& values, const ArrayComparison& compare)
        : ArraySort(storage, 0, 0, &compare) { list_ = &values; }

    void run(int32_t start, int32_t count) {
        if (count < 2) return;
        int depth = 0;
        for (auto length = count; length; length /= 2) depth += 2;
        if (items_ || compare_) partition(start, count, depth);
        else heap_sort(start, count);
    }

private:
    struct Row { int32_t key, item; };

    std::vector<int32_t>* list_ = nullptr;

    int32_t key(int32_t i) const {
        return list_ ? list_->at(i) : storage_.element(keys_, i);
    }

    int32_t compare(int32_t a, int32_t b) const {
        return compare_ ? (*compare_)(a, b) : (a > b) - (a < b);
    }

    Row read(int32_t i) const {
        return {key(i), items_ ? storage_.element(items_, i) : 0};
    }

    void write(int32_t i, Row row) {
        if (list_) list_->at(i) = row.key;
        else storage_.set_element(keys_, i, row.key);
        if (items_) storage_.set_element(items_, i, row.item);
    }

    void exchange(int32_t i, int32_t j) {
        // The paired sort exchanges keys and then items. With identical arrays
        // the second exchange undoes the first, unlike insertion-sort shifts.
        if (i == j || (items_ && keys_ == items_)) return;
        const auto tmp = read(i);
        write(i, read(j));
        write(j, tmp);
    }

    void order(int32_t i, int32_t j) {
        if (compare(key(i), key(j)) > 0) exchange(i, j);
    }

    void heap_sort(int32_t start, int32_t count) {
        const auto sift = [&](int32_t root, int32_t length, Row value) {
            while (root < length / 2) {
                auto child = root * 2 + 1;
                if (child + 1 < length && compare(key(start + child), key(start + child + 1)) < 0) ++child;
                const auto larger = read(start + child);
                if (compare(value.key, larger.key) >= 0) break;
                write(start + root, larger);
                root = child;
            }
            write(start + root, value);
        };
        for (auto i = count / 2; i > 0; --i) sift(i - 1, count, read(start + i - 1));
        for (auto i = count - 1; i > 0; --i) {
            exchange(start, start + i);
            sift(0, i, read(start));
        }
    }

    void partition(int32_t start, int32_t count, int depth) {
        while (count > 16) {
            if (depth == 0) return heap_sort(start, count);
            --depth;
            const auto middle = start + (count - 1) / 2;
            const auto end = start + count - 1;
            order(start, middle);
            order(start, end);
            order(middle, end);
            const auto pivot = key(middle);
            exchange(middle, end - 1);
            // Aliased key/item arrays or a non-transitive callback may leave
            // the sentinels unordered. Keep both scans within the partition.
            auto left = start;
            auto right = end - 1;
            for (;;) {
                do {
                    if (++left > end) throw StorageError{6, "System.ArgumentException"};
                } while (compare(key(left), pivot) < 0);
                do {
                    if (--right < start) throw StorageError{6, "System.ArgumentException"};
                } while (compare(pivot, key(right)) < 0);
                if (left >= right) break;
                exchange(left, right);
            }
            exchange(left, end - 1);
            partition(left + 1, end - left, depth);
            count = left - start;
        }
        if (count == 2) {
            order(start, start + 1);
            return;
        }
        if (count == 3) {
            order(start, start + 1);
            order(start, start + 2);
            order(start + 1, start + 2);
            return;
        }
        for (auto i = start + 1; i < start + count; ++i) {
            const auto row = read(i);
            auto pos = i;
            while (pos > start && compare(row.key, key(pos - 1)) < 0) {
                write(pos, read(pos - 1));
                --pos;
            }
            write(pos, row);
        }
    }

    Storage& storage_;
    uint32_t keys_, items_;
    const ArrayComparison* compare_;
};

Number ordered(Storage& storage, ArrayOp op, const std::vector<Number>& args) {
    const bool paired = op == ArrayOp::SortPairs || op == ArrayOp::SortPairsComparer;
    const bool search = op == ArrayOp::BinarySearch || op == ArrayOp::BinarySearchComparer;
    const bool comparer = op == ArrayOp::SortComparer || op == ArrayOp::SortPairsComparer ||
                          op == ArrayOp::BinarySearchComparer;
    if (comparer && args.back().bits) throw StorageError{5, "custom array comparer"};
    const auto ref = handle(args.at(0));
    const auto size = array_length(storage, ref);
    const auto items = paired ? handle(args.at(1)) : 0;
    const size_t first = paired ? 2 : 1;
    const size_t tail = args.size() - (comparer ? 1 : 0);
    const bool range = tail >= first + 2;
    const auto start = range ? index_of(args.at(first)) : 0;
    const auto count = range ? index_of(args.at(first + 1)) : size;
    if (start < 0 || count < 0) out_of_range();
    if (count > size - start || (items && count > storage.length(items) - start)) {
        throw StorageError{6, "System.ArgumentException"};
    }
    if (!search) {
        ArraySort(storage, ref, items).run(start, count);
        return done;
    }
    auto needle = args.at(tail - 1);
    if (needle.kind != Kind::I32) {
        if (!count || !handle(needle)) return integer(~start);
        if (needle.kind != Kind::Object || !storage.boxed(handle(needle))) {
            throw StorageError{6, "System.InvalidOperationException"};
        }
        needle = integer(storage.unbox(handle(needle)));
    }
    const auto value = index_of(needle);
    auto lower = start;
    auto upper = start + count - 1;
    while (lower <= upper) {
        const auto mid = lower + (upper - lower) / 2;
        const auto element = storage.element(ref, mid);
        if (element == value) return integer(mid);
        if (element < value) lower = mid + 1;
        else upper = mid - 1;
    }
    return integer(~lower);
}

bool bind_ordered(const BindingRequest& request, Call& result) {
    const bool search = request.name == "BinarySearch";
    const bool generic = request.instantiated;
    const uint8_t output = search ? 8 : 1;
    for (const bool paired : {false, true}) {
        if (paired && search) continue;
        const uint8_t arity = paired ? 2 : 1;
        if (generic && request.method_arity != arity) continue;
        for (const bool range : {false, true}) {
            for (const bool comparer : {false, true}) {
                const auto count = static_cast<uint8_t>(arity + search + 2 * range + comparer);
                auto cursor = request.shape;
                if (generic) {
                    if (!cursor.take({0x10, arity, count, output, 0x1d, 0x1e, 0})) continue;
                    if (paired && !cursor.take({0x1d, 0x1e, 1})) continue;
                } else {
                    if (!cursor.take({0, count, output, 0x12}) || !cursor.runtime("Array")) continue;
                    if (paired && !(cursor.take({0x12}) && cursor.runtime("Array"))) continue;
                }
                if (range && !cursor.take({8, 8})) continue;
                if (search && !(generic ? cursor.take({0x1e, 0}) : cursor.take({0x1c}))) continue;
                if (comparer) {
                    if (generic) {
                        if (!cursor.take({0x15, 0x12}) ||
                            !cursor.runtime("IComparer`1", "System.Collections.Generic") ||
                            !cursor.take({1, 0x1e, 0})) continue;
                    } else if (!cursor.take({0x12}) || !cursor.runtime("IComparer", "System.Collections")) {
                        continue;
                    }
                }
                if (!cursor.end()) continue;
                std::vector<Type> args(arity, array);
                if (range) args.insert(args.end(), {i32, i32});
                if (search) args.push_back(generic ? i32 : object);
                // A proven null comparer requests the built-in Int32 ordering.
                if (comparer) args.push_back({Kind::Null});
                using Op = ArrayOp;
                const auto op = search ? (comparer ? Op::BinarySearchComparer : Op::BinarySearch)
                    : paired ? (comparer ? Op::SortPairsComparer : Op::SortPairs)
                             : (comparer ? Op::SortComparer : Op::Sort);
                result = {{search ? i32 : Type{}, args, false}, array, request.token,
                          Builtin::ArrayExtension, static_cast<uint32_t>(op)};
                return true;
            }
        }
    }
    return false;
}

Number create_array(Storage& storage, const std::vector<Number>& args, bool from_array_type) {
    const auto element = args.at(0);
    if (!element.bits) throw StorageError{6, "System.ArgumentNullException"};
    const auto sizes = args.at(1);
    int32_t length = 0;
    if (sizes.kind == Kind::I32) {
        length = index_of(sizes);
    } else {
        const auto rank = array_length(storage, handle(sizes));
        if ((args.size() == 3 && rank != array_length(storage, handle(args[2]))) || !rank) {
            throw StorageError{6, "System.ArgumentException"};
        }
        // Only CreateInstanceFromArrayType reaches this path with a length array.
        if (!from_array_type) throw StorageError{3, "invalid vector shape"};
        if (rank != 1) throw StorageError{6, "System.ArgumentException"};
        length = storage.element(handle(sizes), 0);
        if (length < 0) out_of_range();
        if (args.size() == 3) {
            const auto lower = storage.element(handle(args[2]), 0);
            if (lower != 0) throw StorageError{6, "System.ArgumentException"};
        }
    }
    if (length < 0) out_of_range();
    if (element.kind != Kind::RuntimeType) throw StorageError{3, "invalid array type argument"};
    if (from_array_type) {
        // This allocator only supports Int32[] storage.
        if (element.bits != static_cast<uint32_t>(Kind::Array)) {
            throw StorageError{6, "System.ArgumentException"};
        }
    } else if (element.bits != static_cast<uint32_t>(Kind::I32)) {
        throw StorageError{5, "unsupported array element type"};
    }
    return {Kind::Array, storage.array(length)};
}

}  // namespace

void sort_with_callback(Storage& storage, uint32_t ref, const ArrayComparison& compare) {
    ArraySort(storage, ref, 0, &compare).run(0, array_length(storage, ref));
}

void sort_with_callback(Storage& storage, std::vector<int32_t>& values, const ArrayComparison& compare) {
    sort_with_callback(storage, values, static_cast<int32_t>(values.size()), compare);
}

void sort_with_callback(Storage& storage, std::vector<int32_t>& values, int32_t count,
                        const ArrayComparison& compare) {
    if (count < 0 || static_cast<size_t>(count) > values.size())
        throw StorageError{3, "invalid array sort prefix"};
    ArraySort(storage, values, compare).run(0, count);
}

bool bind_buffer(const BindingRequest& request, Call& result) {
    if (request.instantiated || !request.runtime_owner("Buffer")) return false;
    auto s = request.shape;
    const auto name = request.name;
    using Op = BufferOp;
    const auto bind = [&](Op op, Type ret, std::initializer_list<Type> args) {
        result = {{ret, std::vector<Type>(args), false}, {}, request.token,
                  Builtin::Buffer, static_cast<uint32_t>(op)};
        return true;
    };
    constexpr Type primitive{Kind::PrimitiveArray};
    if (name == "ByteLength" && s.take({0, 1, 8, 0x12}) && s.runtime("Array") && s.end()) {
        return bind(Op::ByteLength, i32, {primitive});
    }
    if (name == "GetByte" && s.take({0, 2, 5, 0x12}) && s.runtime("Array") && s.end({8})) {
        return bind(Op::GetByte, i32, {primitive, i32});
    }
    if (name == "SetByte" && s.take({0, 3, 1, 0x12}) && s.runtime("Array") && s.end({8, 5})) {
        return bind(Op::SetByte, {}, {primitive, i32, i32});
    }
    if (name == "BlockCopy" && s.take({0, 5, 1, 0x12}) && s.runtime("Array") &&
        s.take({8, 0x12}) && s.runtime("Array") && s.end({8, 8})) {
        return bind(Op::BlockCopy, {}, {primitive, i32, primitive, i32, i32});
    }
    if (name == "MemoryCopy" && s.take({0, 4, 1, 0x0f, 1, 0x0f, 1})) {
        constexpr Type ptr{Kind::StackPtr};
        if (s.end({10, 10})) return bind(Op::CopySigned, {}, {ptr, ptr, i64, i64});
        if (s.end({11, 11})) return bind(Op::CopyUnsigned, {}, {ptr, ptr, i64, i64});
    }
    return false;
}

bool bind_array_view(const BindingRequest& request, Call& result) {
    using Op = ArrayOp;
    const auto name = request.name;
    auto s = request.shape;
    constexpr Type wrapper{Kind::ReadOnlyArray};
    constexpr Type iter{Kind::ArrayEnumerator};
    const auto bind = [&](Op op, Type owner, Type ret, std::initializer_list<Type> args = {}) {
        result = {{ret, std::vector<Type>(args), op != Op::Wrap}, owner, request.token,
                  Builtin::ArrayView, static_cast<uint32_t>(op)};
        return true;
    };
    if (request.instantiated) {
        if (request.method_arity != 1 || !request.runtime_owner("Array") || name != "AsReadOnly" ||
            !s.take({0x10, 1, 1, 0x15, 0x12}) ||
            !s.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") ||
            !s.end({1, 0x1e, 0, 0x1d, 0x1e, 0})) return false;
        return bind(Op::Wrap, array, wrapper, {array});
    }
    if (request.runtime_owner("Array") && name == "GetEnumerator" && s.take({0x20, 0, 0x12}) &&
        s.runtime("IEnumerator", "System.Collections") && s.end()) {
        return bind(Op::Enumerate, array, iter);
    }
    if (request.runtime_owner("IEnumerator", "System.Collections")) {
        if (name == "MoveNext" && s.end({0x20, 0, 2})) return bind(Op::MoveNext, iter, i32);
        if (name == "Reset" && s.end({0x20, 0, 1})) return bind(Op::Reset, iter, {});
        if (name == "get_Current" && s.end({0x20, 0, 0x1c})) return bind(Op::Current, iter, object);
    }
    if ((request.parent & 7) != 4) return false;
    const auto& tables = request.module.tables;
    const auto rid = request.parent >> 3;
    if (!rid || rid > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, rid, 0)));
    if (!owner.take({0x15, 0x12}) ||
        !owner.runtime("ReadOnlyCollection`1", "System.Collections.ObjectModel") || !owner.end({1, 8})) {
        return false;
    }
    if (name == "get_Count" && s.end({0x20, 0, 8})) return bind(Op::Length, wrapper, i32);
    if (name == "get_Item" && s.end({0x20, 1, 0x13, 0, 8})) return bind(Op::Item, wrapper, i32, {i32});
    if (name == "Contains" && s.end({0x20, 1, 2, 0x13, 0})) return bind(Op::Contains, wrapper, i32, {i32});
    if (name == "IndexOf" && s.end({0x20, 1, 8, 0x13, 0})) return bind(Op::IndexOf, wrapper, i32, {i32});
    if (name == "CopyTo" && s.end({0x20, 2, 1, 0x1d, 0x13, 0, 8})) {
        return bind(Op::CopyTo, wrapper, {}, {array, i32});
    }
    return false;
}

static bool take_coded_token(Shape& shape, uint32_t token) {
    const uint32_t tag = (token >> 24) == 1 ? 1u : 0u;
    const auto coded = ((token & 0xffffffu) << 2) | tag;
    if (coded < 0x80) return shape.take({static_cast<uint8_t>(coded)});
    if (coded < 0x4000) {
        return shape.take({static_cast<uint8_t>(0x80u | (coded >> 8)), static_cast<uint8_t>(coded)});
    }
    return shape.take({static_cast<uint8_t>(0xc0u | (coded >> 24)), static_cast<uint8_t>(coded >> 16),
                       static_cast<uint8_t>(coded >> 8), static_cast<uint8_t>(coded)});
}

static bool take_closed_arg(Shape& shape, uint8_t tag) {
    if (tag == 29u) return shape.take({0x1d, 0x08});
    return tag != 0 && shape.take({tag});
}

// Match both the element kind and its canonical TypeDefOrRefEncoded / GenericInst.
// A MemberRef must not substitute a base class, another assembly, or a wrong arg.
static bool matrix_named_element(Shape& shape, Type element) {
    if (element.kind == Kind::Struct && closed_identity(element.token) && !closed_rank(element.token)) {
        if (!shape.take({0x15, 0x11}) || !take_coded_token(shape, closed_definition(element.token)))
            return false;
        if (closed_pair_value(element.token)) {
            return shape.take({2}) &&
                   take_closed_arg(shape, closed_pair_arg_tag(closed_pair_arg0(element.token))) &&
                   take_closed_arg(shape, closed_pair_arg_tag(closed_pair_arg1(element.token)));
        }
        return shape.take({1}) && take_closed_arg(shape, static_cast<uint8_t>((element.token >> 19) & 31u));
    }
    const uint8_t tag = element.kind == Kind::Object ? 0x12 : 0x11;
    return shape.take({tag}) && take_coded_token(shape, element.token);
}

static bool bind_rectangular(const BindingRequest& request, Call& result) {
    const auto row = request.parent >> 3;
    const auto& t = request.module.tables;
    if (request.instantiated || (request.parent & 7) != 4 || !row || row > t.count(27)) return false;
    const auto name = request.name;
    if (name != ".ctor" && name != "Get" && name != "Set" && name != "Address") return false;
    Shape spec(request.module, t.blob(t.get(27, row, 0)));
    if (!spec.take({0x14, 8}) && !spec.take({0x14, 10}) && !spec.take({0x14, 11}) &&
        !spec.take({0x14, 0x11}) && !spec.take({0x14, 0x12}) && !spec.take({0x14, 0x15}) &&
        !spec.take({0x14, 0x1c})) return false;
    const auto owner = request.module.type(0x1b000000u | row);
    const auto value_rank = struct_matrix_rank(owner);
    if (!rectangular_type(owner) && !value_rank) return false;
    const auto rank = static_cast<uint8_t>(value_rank ? value_rank : matrix_type_rank(owner));
    const auto kind = matrix_element(owner);
    const uint8_t tag = kind == Kind::I64 ? 10 : kind == Kind::U64 ? 11 : kind == Kind::Object ? 0x1c : 8;
    const auto element = value_rank ? Type{Kind::Struct, struct_element_token(owner)} :
                         kind == Kind::Object ? Type{Kind::Object, reference_matrix_element(owner.token)} :
                         tag == 8 ? i32 : i64;
    auto count = static_cast<uint8_t>(rank + (name == "Set"));
    const auto op = name == ".ctor" ? ArrayOp::MatrixCtor :
                    name == "Get" ? ArrayOp::MatrixGet :
                    name == "Address" ? ArrayOp::MatrixAddress : ArrayOp::MatrixSet;
    auto signature = request.shape;
    if (!signature.take({0x20, count})) {
        // CLI matrix constructors also accept (lower, length) per dimension.
        count = static_cast<uint8_t>(rank * 2);
        if (op != ArrayOp::MatrixCtor || !signature.take({0x20, count})) return false;
    }
    const auto take_element = [&]() {
        return element.token ? matrix_named_element(signature, element) : signature.take({tag});
    };
    Type output{};
    if (op == ArrayOp::MatrixAddress) {
        if (!signature.take({0x10}) || !take_element()) return false;
        output = value_rank ? Type{Kind::StructAddress, element.token} :
                 kind == Kind::Object ? Type{Kind::StructReferenceAddress, element.token} :
                 tag == 8 ? Type{Kind::ByRef} : Type{Kind::NativeAddress, tag};
    } else if (op == ArrayOp::MatrixGet) {
        if (!take_element()) return false;
        output = element;
    } else if (!signature.take({1})) return false;
    const auto indices = op == ArrayOp::MatrixSet ? rank : count;
    for (uint8_t i = 0; i < indices; ++i)
        if (!signature.take({8})) return false;
    if (op == ArrayOp::MatrixSet && !take_element()) return false;
    if (!signature.end()) return false;
    std::vector<Type> parameters(indices, i32);
    if (op == ArrayOp::MatrixSet) parameters.push_back(element);
    result = {{output, std::move(parameters), true},
              owner, request.token, Builtin::ArrayExtension, static_cast<uint32_t>(op)};
    return true;
}

bool bind_array_extension(const BindingRequest& request, Call& result) {
    if (bind_rectangular(request, result)) return true;
    if (!request.runtime_owner("Array")) return false;
    const auto name = request.name;
    auto shape = request.shape;
    using Op = ArrayOp;
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{output, std::vector<Type>(args), instance}, array, request.token,
                  Builtin::ArrayExtension, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "Sort" || name == "BinarySearch") return bind_ordered(request, result);
    if (request.instantiated) return false;
    if (name == "CreateInstance" || name == "CreateInstanceFromArrayType") {
        const auto op = name == "CreateInstance" ? Op::Create : Op::CreateFromArrayType;
        constexpr Type type{Kind::RuntimeType};
        for (const uint8_t count : {uint8_t{2}, uint8_t{3}, uint8_t{4}}) {
            auto cursor = shape;
            if (!cursor.take({0, count, 0x12}) || !cursor.runtime("Array") ||
                !cursor.take({0x12}) || !cursor.runtime("Type")) continue;
            if (op == Op::Create) {
                if (count == 2 && cursor.end({0x1d, 10})) {
                    return bind(Op::CreateMatrix, system_array, {type, {Kind::LongArray}}, false);
                }
                if (count == 2 && cursor.end({0x1d, 8})) {
                    return bind(Op::CreateMatrix, system_array, {type, array}, false);
                }
                if (count == 3 && cursor.end({0x1d, 8, 0x1d, 8})) {
                    return bind(Op::CreateMatrix, system_array, {type, array, array}, false);
                }
                if (count == 3 && cursor.end({8, 8})) {
                    return bind(Op::CreateMatrix, system_array, {type, i32, i32}, false);
                }
                if (count == 4 && cursor.end({8, 8, 8})) {
                    return bind(Op::CreateMatrix, system_array, {type, i32, i32, i32}, false);
                }
            }
            if (count == 2 && cursor.end({8})) return bind(op, array, {type, i32}, false);
            if (count == 2 && cursor.end({0x1d, 8})) return bind(op, array, {type, array}, false);
            if (count == 3 && cursor.end({0x1d, 8, 0x1d, 8})) {
                return bind(op, array, {type, array, array}, false);
            }
        }
        return false;
    }
    if (shape.end({0x20, 0, 8})) {
        if (name == "get_Length") return bind(Op::Length, i32);
        if (name == "get_Rank") return bind(Op::Rank, i32);
    }
    if (name == "get_LongLength" && shape.end({0x20, 0, 10})) return bind(Op::LongLength, i64);
    if (shape.end({0x20, 0, 2})) {
        if (name == "get_IsFixedSize") return bind(Op::FixedSize, i32);
        if (name == "get_IsReadOnly") return bind(Op::ReadOnly, i32);
        if (name == "get_IsSynchronized") return bind(Op::Synchronized, i32);
    }
    if (shape.end({0x20, 0, 0x1c})) {
        if (name == "get_SyncRoot") return bind(Op::SyncRoot, object);
        // The declared Object result is always an array of the same shape.
        if (name == "Clone") return bind(Op::Clone, system_array);
    }
    if (name == "Initialize" && shape.end({0x20, 0, 1})) return bind(Op::Initialize, {});
    if (shape.end({0x20, 1, 8, 8})) {
        if (name == "GetLength") return bind(Op::GetLength, i32, {i32});
        if (name == "GetLowerBound") return bind(Op::LowerBound, i32, {i32});
        if (name == "GetUpperBound") return bind(Op::UpperBound, i32, {i32});
    }
    if (name == "GetLongLength" && shape.end({0x20, 1, 10, 8})) {
        return bind(Op::GetLongLength, i64, {i32});
    }
    if (name == "GetValue" || name == "SetValue") {
        const bool get = name == "GetValue";
        const auto op = get ? Op::GetValue : Op::SetValue;
        const auto output = get ? object : Type{};
        for (uint8_t count = 1; count <= 3; ++count) {
            auto cursor = shape;
            if (get ? !cursor.take({0x20, count, 0x1c})
                    : !cursor.take({0x20, static_cast<uint8_t>(count + 1), 1, 0x1c})) continue;
            if (count == 1 && cursor.end({0x1d, 10})) {
                constexpr Type wide{Kind::LongArray};
                return get ? bind(op, output, {wide}) : bind(op, output, {object, wide});
            }
            if (count == 1 && cursor.end({0x1d, 8})) {
                return get ? bind(op, output, {array}) : bind(op, output, {object, array});
            }
            for (const uint8_t tag : {uint8_t{8}, uint8_t{10}}) {
                const auto type = tag == 8 ? i32 : i64;
                if (count == 1 && cursor.end({tag})) {
                    return get ? bind(op, output, {type}) : bind(op, output, {object, type});
                }
                if (count == 2 && cursor.end({tag, tag})) {
                    return get ? bind(op, output, {type, type}) : bind(op, output, {object, type, type});
                }
                if (count == 3 && cursor.end({tag, tag, tag})) {
                    return get ? bind(op, output, {type, type, type})
                               : bind(op, output, {object, type, type, type});
                }
            }
        }
        return false;
    }
    if (name == "CopyTo" && shape.take({0x20, 2, 1, 0x12}) && shape.runtime("Array")) {
        if (shape.end({8})) return bind(Op::CopyTo, {}, {array, i32});
        if (shape.end({10})) return bind(Op::CopyTo, {}, {array, i64});
        return false;
    }
    if (name == "Copy" || name == "ConstrainedCopy") {
        const bool simple = name == "Copy";
        auto short_form = shape;
        if (simple && short_form.take({0, 3, 1, 0x12}) && short_form.runtime("Array") &&
            short_form.take({0x12}) && short_form.runtime("Array") && short_form.end({10})) {
            return bind(Op::Copy, {}, {array, array, i64}, false);
        }
        const uint8_t tag = simple ? 10 : 8;
        const auto type = simple ? i64 : i32;
        if (shape.take({0, 5, 1, 0x12}) && shape.runtime("Array") &&
            shape.take({tag, 0x12}) && shape.runtime("Array") && shape.end({tag, tag})) {
            return bind(Op::Copy, {}, {array, type, array, type, type}, false);
        }
        return false;
    }
    if (name == "IndexOf" || name == "LastIndexOf") {
        const auto op = name == "IndexOf" ? Op::IndexOf : Op::LastIndexOf;
        for (uint8_t count = 2; count <= 4; ++count) {
            auto cursor = shape;
            if (!cursor.take({0, count, 8, 0x12}) || !cursor.runtime("Array")) continue;
            if (count == 2 && cursor.end({0x1c})) return bind(op, i32, {array, object}, false);
            if (count == 3 && cursor.end({0x1c, 8})) return bind(op, i32, {array, object, i32}, false);
            if (count == 4 && cursor.end({0x1c, 8, 8})) return bind(op, i32, {array, object, i32, i32}, false);
        }
    }
    return false;
}

// The vector shape is independent of its backing store. ValuePool
// array IDs must never be interpreted as primitive Storage handles.
static Number vector_dimension(ArrayOp op, int32_t size, const std::vector<Number>& args) {
    if (op == ArrayOp::Rank) return integer(1);
    if (op == ArrayOp::Length) return integer(size);
    if (op == ArrayOp::LongLength) return {Kind::I64, static_cast<uint64_t>(size)};
    if (index_of(args.at(0)) != 0) throw StorageError{6, "System.IndexOutOfRangeException"};
    if (op == ArrayOp::LowerBound) return integer(0);
    if (op == ArrayOp::UpperBound) return integer(size - 1);
    if (op == ArrayOp::GetLongLength) return {Kind::I64, static_cast<uint64_t>(size)};
    return integer(size);
}

static Number clone_vector_storage(Storage& storage, uint32_t receiver, int32_t size) {
    const auto copy = storage.array(size);
    storage.copy(receiver, 0, copy, 0, size);
    return {Kind::Array, copy};
}

Number invoke_array_extension(Storage& storage, uint32_t op, uint32_t receiver,
                              const std::vector<Number>& args) {
    using Op = ArrayOp;
    const auto operation = static_cast<Op>(op);
    switch (operation) {
    case Op::Copy:
        if (args.size() == 3) {
            storage.copy(handle(args[0]), 0, handle(args[1]), 0, index_of(args[2]));
        } else {
            storage.copy(handle(args.at(0)), index_of(args.at(1)), handle(args.at(2)),
                         index_of(args.at(3)), index_of(args.at(4)));
        }
        return done;
    case Op::IndexOf: case Op::LastIndexOf:
        return find(storage, operation == Op::LastIndexOf, args);
    case Op::Create: case Op::CreateFromArrayType:
        return create_array(storage, args, operation == Op::CreateFromArrayType);
    case Op::Sort: case Op::BinarySearch: case Op::SortPairs:
    case Op::SortComparer: case Op::SortPairsComparer: case Op::BinarySearchComparer:
        return ordered(storage, operation, args);
    default: break;
    }

    const auto size = storage.length(receiver);
    if (matrix_dimension(operation)) return vector_dimension(operation, size, args);
    switch (operation) {
    case Op::FixedSize: return integer(1);
    case Op::ReadOnly: case Op::Synchronized: return integer(0);
    case Op::SyncRoot: return {Kind::Array, receiver};
    case Op::Initialize: return done; // Int32 has no explicit parameterless value constructor.
    case Op::CopyTo:
        storage.copy(receiver, 0, handle(args.at(0)), index_of(args.at(1)), size);
        return done;
    case Op::Clone: return clone_vector_storage(storage, receiver, size);
    case Op::GetValue:
        return {Kind::Object, storage.box(storage.element(receiver, element_index(storage, args, 0)))};
    case Op::SetValue: {
        const auto index = element_index(storage, args, 1);
        if (index < 0 || index >= size) throw StorageError{6, "System.IndexOutOfRangeException"};
        storage.set_element(receiver, index, element_value(storage, args.at(0)));
        return done;
    }
    default:
        throw StorageError{3, "unknown array operation"};
    }
}

uint32_t ArrayViews::create_long(int32_t size) {
    if (size < 0) throw StorageError{6, "System.OverflowException"};
    const auto count = static_cast<uint32_t>(size);
    if (count > wide_budget_ || longs_.size() >= 65536) throw StorageError{7, "long array limit"};
    longs_.emplace_back(count);
    wide_budget_ -= count;
    return static_cast<uint32_t>(longs_.size());
}

uint32_t ArrayViews::long_length(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (linked_arrays_) {
        if (const auto* value = linked_arrays_->pool(id); value && value->wide)
            return value->wide->long_length(value->local_id);
    }
    return static_cast<uint32_t>(longs_.at(id - 1).size());
}

uint64_t ArrayViews::read_long(uint32_t id, uint32_t index) const {
    if (index >= long_length(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
    return longs_[id - 1][index];
}

void ArrayViews::write_long(uint32_t id, uint32_t index, uint64_t bits) {
    if (index >= long_length(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
    longs_[id - 1][index] = bits;
}

uint32_t ArrayViews::matrix_root(uint32_t id) const {
    const auto& matrix = matrices_.at(id - 1);
    return matrix.element == Kind::I32 || matrix.element == Kind::Object ? matrix.data : 0;
}

int32_t ArrayViews::matrix_length(const Storage& storage, uint32_t id) const {
    const auto& matrix = matrices_.at(id - 1);
    return matrix.element == Kind::I64 || matrix.element == Kind::U64
        ? static_cast<int32_t>(long_length(matrix.data)) : storage.length(matrix.data);
}

bool ArrayViews::borrow_matrix_bytes(Storage& storage, uint32_t id, size_t offset, size_t count, uint8_t*& out) {
    if (!matrix_rank(id)) return false;
    const auto& matrix = matrices_[id - 1];
    if (matrix.element == Kind::I32)
        return storage.borrow_local_i32_bytes(matrix.data, offset, count, out);
    if (matrix.element != Kind::I64 && matrix.element != Kind::U64) return false;
    auto& cells = longs_.at(matrix.data - 1);
    const auto extent = cells.size() * sizeof(uint64_t);
    if (offset > extent || count > extent - offset) return false;
    auto* bytes = reinterpret_cast<uint8_t*>(cells.data());
    out = offset ? bytes + offset : bytes;
    return true;
}

Number ArrayViews::enumerated_root(uint32_t cursor) const {
    // Other collections use tagged handles with the same IEnumerator kind.
    if (!cursor || cursor > enumerators_.size()) return {};
    const auto& iterator = enumerators_[cursor - 1];
    if (iterator.element == Kind::Struct) return {Kind::StructArray, iterator.array};
    if (iterator.element == Kind::I32) return {Kind::Array, iterator.array};
    if (iterator.element == Kind::Object) return {Kind::ObjectArray, iterator.array};
    return {};
}

Number ArrayViews::create_matrix(Storage& storage, const Call& call, const std::vector<Number>& args) {
    const auto kind = call.signature.parameters.at(1).kind;
    const bool wide = kind == Kind::LongArray;
    const bool vector = kind == Kind::Array;
    const auto sizes = handle(args.at(1));
    const auto read = [&](uint32_t i) {
        if (wide) return index_of({Kind::I64, read_long(sizes, i)});
        if (vector) return storage.element(sizes, static_cast<int32_t>(i));
        return index_of(args.at(i + 1));
    };
    const auto null_arg = []() { throw StorageError{6, "System.ArgumentNullException"}; };
    // The Int64[] overload narrows its dimensions before invoking the Int32[]
    // overload, even when the supplied element type is null.
    if (wide && !sizes) null_arg();
    const auto count = wide ? long_length(sizes) : vector
        ? static_cast<uint32_t>(array_length(storage, sizes))
        : static_cast<uint32_t>(args.size() - 1);
    if (wide) {
        for (uint32_t i = 0; i < count; ++i) read(i);
    }
    if (!handle(args[0])) null_arg();
    const auto bounds = vector && args.size() == 3 ? handle(args[2]) : 0u;
    if (vector && args.size() == 3 && static_cast<uint32_t>(array_length(storage, bounds)) != count) {
        throw StorageError{6, "System.ArgumentException"};
    }
    if (!count) throw StorageError{6, "System.ArgumentException"};
    for (uint32_t i = 0; i < count; ++i) {
        if (read(i) < 0) out_of_range();
    }
    const auto type = handle(args[0]);
    const auto identity = type >> 24 == 2 ? local_vector_identity(type) : 0u;
    const auto element = identity || type == static_cast<uint32_t>(Kind::Object) ? Kind::Object :
                         type == static_cast<uint32_t>(Kind::I64) ? Kind::I64 :
                         type == static_cast<uint32_t>(Kind::U64) ? Kind::U64 : Kind::I32;
    if (args[0].kind != Kind::RuntimeType || (!identity && type != static_cast<uint32_t>(element))) {
        throw StorageError{5, "unsupported matrix element"};
    }
    if (count > 32) throw StorageError{6, "System.TypeLoadException"};

    Matrix matrix{};
    matrix.element = element;
    matrix.shape.reserve(count);
    int32_t total = 1;
    for (uint32_t i = 0; i < count; ++i) {
        const auto length = read(i);
        const auto lower = bounds ? storage.element(bounds, static_cast<int32_t>(i)) : 0;
        total = matrix_extent(total, lower, length);
        matrix.shape.push_back({length, lower});
    }
    // A zero-based vector must remain castable to int[], including the
    // explicit zero lower bound overload. Other shapes never expose their payload.
    if (count == 1 && !matrix.shape.front().lower) {
        if (element != Kind::I32) throw StorageError{5, "unsupported vector factory"};
        return {Kind::Array, storage.array(total)};
    }
    return publish_matrix(storage, std::move(matrix), total, identity);
}

Number ArrayViews::publish_matrix(Storage& storage, Matrix matrix, int32_t total, uint32_t vector) {
    if (matrices_.size() >= 65536) throw StorageError{7, "matrix limit"};
    if (matrix.element == Kind::Object) {
        // Zero is the ordinary System.Object[] storage identity. Named
        // reference matrices always supply a checked, nonzero class identity.
        if (vector && !local_vector_element(vector)) throw StorageError{3, "invalid matrix identity"};
        matrix.data = storage.object_array(total, vector);
    } else {
        matrix.data = matrix.element == Kind::I32 ? storage.array(total) : create_long(total);
    }
    matrices_.push_back(std::move(matrix));
    return {Kind::SystemArray, static_cast<uint32_t>(matrices_.size())};
}

int32_t ArrayViews::Matrix::position(const Number* indices, size_t count) const {
    // Scalar Int64 overloads narrow every index before rank and bounds
    // checks. A CLI matrix has at most 32 dimensions.
    std::array<int32_t, 32> values{};
    if (count > values.size()) throw StorageError{3, "invalid matrix index arity"};
    for (size_t i = 0; i < count; ++i) values[i] = index_of(indices[i]);
    return position(values.data(), count);
}

int32_t ArrayViews::Matrix::position(const int32_t* indices, size_t count) const {
    if (count != shape.size()) throw StorageError{6, "System.ArgumentException"};
    // Matrix creation checked the product of all dimension lengths. Subtract
    // in unsigned arithmetic so an extreme index cannot overflow signed int.
    int32_t offset = 0;
    for (size_t i = 0; i < shape.size(); ++i) {
        const auto [length, lower] = shape[i];
        const auto delta = static_cast<uint32_t>(indices[i]) - static_cast<uint32_t>(lower);
        if (delta >= static_cast<uint32_t>(length)) throw StorageError{6, "System.IndexOutOfRangeException"};
        offset = offset * length + static_cast<int32_t>(delta);
    }
    return offset;
}

uint32_t ArrayViews::matrix_identity(const Storage& storage, uint32_t id) const {
    const auto rank = matrix_rank(id);
    if (!rank || rank > 32) return 0;
    const auto kind = element_kind(id);
    if (kind == Kind::Object) {
        const auto identity = storage.type(matrix_root(id));
        if (!identity) return object_matrix_type(rank).token;
        return reference_matrix_type(local_vector_element(identity), rank).token;
    }
    const uint8_t tag = kind == Kind::I64 ? 0x0a : kind == Kind::U64 ? 0x0b : 0x08;
    return matrix_id(tag, rank);
}

int32_t ArrayViews::Matrix::header_word(uint32_t index) const {
    // The projected CoreLib header stores every length, then every lower bound.
    const auto rank = shape.size();
    if (index >= 2 * rank) throw StorageError{3, "invalid matrix header offset"};
    return index < rank ? shape[index].length : shape[index - rank].lower;
}

int32_t ArrayViews::matrix_header_word(uint32_t id, uint32_t index) const {
    if (!matrix_rank(id)) throw StorageError{3, "invalid matrix header owner"};
    return matrices_[id - 1].header_word(index);
}

int32_t StructMatrices::matrix_header_word(uint32_t id, uint32_t index) const {
    const auto found = matrices_.find(id);
    if (found == matrices_.end()) throw StorageError{3, "invalid struct matrix header owner"};
    return found->second.header_word(index);
}

bool ArrayViews::matches(const Storage& storage, uint32_t id, Type type) const {
    if (!rectangular_type(type) || matrix_rank(id) != matrix_type_rank(type)) return false;
    const auto actual = element_kind(id);
    if (reference_matrix(type)) {
        const auto element = reference_matrix_element(type.token);
        const auto identity = element ? local_vector_identity(element) : 0;
        return actual == Kind::Object && storage.array_accepts(matrix_root(id), identity);
    }
    // Signed and unsigned 64-bit slots share the CLI storage width.
    return actual != Kind::Object && (actual == Kind::I32) == (matrix_element(type) == Kind::I32);
}

ArrayViews::Cell ArrayViews::matrix_address(const Storage& storage, const Call& call, Number receiver,
                                           const std::vector<Number>& args) const {
    if (!handle(receiver)) throw StorageError{6, "System.NullReferenceException"};
    if (receiver.kind != Kind::SystemArray || !matches(storage, handle(receiver), call.owner) ||
        args.size() != matrix_rank(handle(receiver)))
        throw StorageError{3, "matrix rank mismatch"};
    const auto& matrix = matrices_.at(handle(receiver) - 1);
    // Address exposes a writable location. Check the allocated element
    // before indexing, including for a covariant view with bad bounds.
    if (matrix.element == Kind::Object &&
        local_vector_element(storage.type(matrix.data)) != reference_matrix_element(call.owner.token))
        throw StorageError{6, "System.ArrayTypeMismatchException"};
    // Keep the backing vector ID. Int32 and references use heap handles. Int64
    // and UInt64 use the invocation's wide slot pool.
    return {matrix.data, static_cast<uint32_t>(matrix.position(args.data(), args.size()))};
}

static int32_t linear_index(int32_t index, int32_t lower) {
    // Clear uses a linear index relative to the first lower bound.
    const int64_t offset = static_cast<int64_t>(index) - lower;
    if (offset < 0 || offset > INT32_MAX) throw StorageError{6, "System.IndexOutOfRangeException"};
    return static_cast<int32_t>(offset);
}

void ArrayViews::clear(Storage& storage, Number target, int32_t index, int32_t count, bool whole) {
    auto data = handle(target);
    if (!data) throw StorageError{6, "System.ArgumentNullException"};
    int32_t lower = 0;
    if (target.kind == Kind::SystemArray) {
        const auto& matrix = matrices_.at(data - 1);
        data = matrix.data;
        lower = matrix.shape.front().lower;
        if (matrix.element == Kind::Object) throw StorageError{5, "unsupported reference matrix clear"};
        if (matrix.element != Kind::I32) {
            auto& cells = longs_.at(data - 1);
            const auto size = static_cast<int32_t>(cells.size());
            const auto first = whole ? 0 : linear_index(index, lower);
            const auto length = whole ? size : count;
            if (length < 0 || first > size || length > size - first) {
                throw StorageError{6, "System.IndexOutOfRangeException"};
            }
            std::fill_n(cells.begin() + first, length, uint64_t{0});
            return;
        }
    } else if (target.kind != Kind::Array) {
        throw StorageError{5, "unsupported array storage"};
    }
    if (whole) {
        storage.clear(data);
        return;
    }
    storage.clear(data, linear_index(index, lower), count);
}

int32_t ArrayViews::Matrix::construct(uint32_t rank, const std::vector<Number>& args) {
    const bool bounded = args.size() == rank * 2u;
    if (rank < 2 || rank > 32 || (!bounded && args.size() != rank)) {
        throw StorageError{3, "invalid matrix constructor"};
    }
    shape.reserve(rank);
    int32_t total = 1;
    for (size_t i = 0; i < args.size();) {
        const auto lower = bounded ? index_of(args[i++]) : 0;
        const auto length = index_of(args[i++]);
        if (length < 0) throw StorageError{6, "System.OverflowException"};
        total = matrix_extent(total, lower, length);
        shape.push_back({length, lower});
    }
    return total;
}

Number ArrayViews::Matrix::dimension(ArrayOp op, int32_t total, const std::vector<Number>& args) const {
    if (op == ArrayOp::Rank) return integer(static_cast<int32_t>(shape.size()));
    if (op == ArrayOp::Length) return integer(total);
    if (op == ArrayOp::LongLength) return {Kind::I64, static_cast<uint64_t>(total)};
    const auto dim = static_cast<uint32_t>(index_of(args.at(0)));
    if (dim >= shape.size()) throw StorageError{6, "System.IndexOutOfRangeException"};
    const auto [length, lower] = shape[dim];
    if (op == ArrayOp::GetLongLength) return {Kind::I64, static_cast<uint64_t>(length)};
    if (op == ArrayOp::UpperBound) {
        // An empty dimension at Int32.MinValue has a wrapped upper bound.
        return {Kind::I32, static_cast<uint32_t>(lower) + static_cast<uint32_t>(length) - 1u};
    }
    return integer(op == ArrayOp::LowerBound ? lower : length);
}

Type StructMatrices::type(const ValuePool& values, uint32_t id) const {
    const auto element = values.array_element_type(id);
    const auto found = matrices_.find(id);
    if (found == matrices_.end()) return {Kind::StructArray, element};
    return struct_matrix_type(element, static_cast<uint32_t>(found->second.shape.size()));
}

void StructMatrices::copy(Storage& storage, ValuePool& values, ArrayViews& views,
                          Number source, Number destination, Number length,
                          const Number* source_index, const Number* destination_index) const {
    // Int64 overloads narrow their arguments before entering the array store.
    const auto start = source_index ? index_of(*source_index) : 0;
    const auto target = destination_index ? index_of(*destination_index) : 0;
    const auto count = index_of(length);
    if (!handle(source) || !handle(destination)) throw StorageError{6, "System.ArgumentNullException"};
    struct Region {
        uint32_t data, rank, element;
        int32_t lower, size;
        bool wide = false;
    };
    const auto region = [&](Number value) -> Region {
        const auto id = handle(value);
        if (value.kind == Kind::Array) return {id, 1, 0, 0, storage.length(id)};
        if (value.kind == Kind::ObjectArray && storage.local_object_vector(id))
            return {id, 1, storage.type(id), 0, storage.length(id)};
        if (value.kind == Kind::SystemArray) {
            const auto& matrix = views.matrices_.at(id - 1);
            if (matrix.element == Kind::Object)
                return {matrix.data, static_cast<uint32_t>(matrix.shape.size()), storage.type(matrix.data),
                        matrix.shape.front().lower, storage.length(matrix.data)};
            const bool wide = matrix.element != Kind::I32;
            const auto size = wide ? static_cast<int32_t>(views.long_length(matrix.data)) : storage.length(matrix.data);
            return {matrix.data, static_cast<uint32_t>(matrix.shape.size()), 0,
                    matrix.shape.front().lower, size, wide};
        }
        if (value.kind != Kind::StructArray) throw StorageError{5, "unsupported copy storage"};
        const auto found = matrices_.find(id);
        const auto element = values.array_element_type(id);
        if (found == matrices_.end()) return {id, 1, element, 0, values.array_length(id)};
        const auto& shape = found->second.shape;
        return {id, static_cast<uint32_t>(shape.size()), element, shape.front().lower, values.array_length(id)};
    };
    const auto from = region(source);
    const auto to = region(destination);
    if (from.rank != to.rank) throw StorageError{6, "System.RankException"};
    if (count < 0) out_of_range();
    // Validate the entire source range before the destination. Only the first
    // lower bound participates in the linear offset, even across rows.
    const auto offset = [count](const Region& range, int32_t index) {
        const int64_t delta = static_cast<int64_t>(index) - range.lower;
        if (delta < 0) out_of_range();
        if (delta + count > range.size) throw StorageError{6, "System.ArgumentException"};
        return static_cast<int32_t>(delta);
    };
    const auto first = offset(from, source_index ? start : from.lower);
    const auto second = offset(to, destination_index ? target : to.lower);
    // Reuse rank and range checks in their existing order. The linked
    // graph is the only writer for reference vectors. Never fall through
    // to the scalar or value-pool copy with a GC array handle.
    if ((source.kind == Kind::SystemArray && views.element_kind(handle(source)) == Kind::Object) ||
        (destination.kind == Kind::SystemArray && views.element_kind(handle(destination)) == Kind::Object))
        throw StorageError{5, "reference matrix copy requires a supported CoreLib path"};
    if (source.kind == Kind::ObjectArray || destination.kind == Kind::ObjectArray) {
        if (source.kind == destination.kind && storage.disjoint_object_vectors(from.data, to.data))
            throw StorageError{6, "System.ArrayTypeMismatchException"};
        throw StorageError{5, "reference array copy requires a supported CoreLib path"};
    }
    if (from.element != to.element) throw StorageError{6, "System.ArrayTypeMismatchException"};
    if (from.wide != to.wide) throw StorageError{5, "unsupported mixed-width array copy"};
    if (from.wide) {
        if (!count) return;
        auto& output = views.longs_.at(to.data - 1);
        const auto& input = views.longs_.at(from.data - 1);
        std::memmove(output.data() + second, input.data() + first, sizeof(uint64_t) * count);
    } else if (from.element) values.copy_array(from.data, first, to.data, second, count);
    else storage.copy(from.data, first, to.data, second, count);
}

void StructMatrices::clear(ValuePool& values, uint32_t id, int32_t index, int32_t count, bool whole) const {
    const auto found = matrices_.find(id);
    const auto lower = found == matrices_.end() ? 0 : found->second.shape.front().lower;
    values.clear_array(id, whole ? 0 : linear_index(index, lower), whole ? values.array_length(id) : count);
}

Number StructMatrices::memberwise_clone(ValuePool& values, uint32_t id) {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    const auto found = matrices_.find(id);
    if (found != matrices_.end() && matrices_.size() >= 65536) throw StorageError{7, "matrix limit"};
    const auto copy = values.clone_array(id);
    if (found != matrices_.end()) matrices_.emplace(copy, found->second);
    return {Kind::StructArray, copy};
}

Number StructMatrices::invoke(ValuePool& values, const Call& call, uint32_t id, const std::vector<Number>& args) {
    const auto op = static_cast<ArrayOp>(call.id);
    if (op == ArrayOp::MatrixCtor) {
        if (matrices_.size() >= 65536) throw StorageError{7, "matrix limit"};
        ArrayViews::Matrix matrix{};
        const auto size = matrix.construct(struct_matrix_rank(call.owner), args);
        const auto result = values.new_array(struct_element_token(call.owner), size);
        matrices_.emplace(result, std::move(matrix));
        return {Kind::StructArray, result};
    }
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    const auto found = matrices_.find(id);
    if (op == ArrayOp::Clone) return memberwise_clone(values, id);
    if (matrix_dimension(op)) {
        const auto size = values.array_length(id);
        return found == matrices_.end() ? vector_dimension(op, size, args) : found->second.dimension(op, size, args);
    }
    if (found == matrices_.end() ||
        (op != ArrayOp::MatrixGet && op != ArrayOp::MatrixAddress && op != ArrayOp::MatrixSet)) {
        throw StorageError{5, "unsupported value array operation"};
    }
    const auto& matrix = found->second;
    if (call.owner != type(values, id) || args.size() != matrix.shape.size() + (op == ArrayOp::MatrixSet)) {
        throw StorageError{3, "invalid struct matrix call"};
    }
    const auto cell = values.element_address(id, matrix.position(args.data(), matrix.shape.size()));
    if (op == ArrayOp::MatrixAddress) return {Kind::StructAddress, cell};
    if (op == ArrayOp::MatrixGet) return {Kind::Struct, values.clone(cell)};
    values.copy_into(cell, handle(args.back()));
    return done;
}

Number ArrayViews::memberwise_clone(Storage& storage, Number receiver) {
    const auto id = handle(receiver);
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (receiver.kind == Kind::Array) return clone_vector_storage(storage, id, storage.length(id));
    if (receiver.kind != Kind::SystemArray) throw StorageError{3, "invalid matrix receiver"};
    const auto& matrix = matrices_.at(id - 1);
    // Publishing can reallocate matrices_. Retain the source handle by value.
    const auto source = matrix.data;
    const bool references = matrix.element == Kind::Object;
    const auto vector = references ? storage.type(source) : 0u;
    const bool wide = matrix.element == Kind::I64 || matrix.element == Kind::U64;
    const auto size = matrix_length(storage, id);
    const auto copy = publish_matrix(storage, matrix, size, vector);
    const auto target = matrices_.at(handle(copy) - 1).data;
    if (references) {
        for (int32_t i = 0; i < size; ++i)
            storage.set_object_element(target, i, storage.object_element(source, i));
    } else if (wide) longs_.at(target - 1) = longs_.at(source - 1);
    else storage.copy(source, 0, target, 0, size);
    return copy;
}

Number ArrayViews::matrix_call(Storage& storage, const Call& call, Number receiver,
                               const std::vector<Number>& args) {
    using Op = ArrayOp;
    const auto op = static_cast<Op>(call.id);
    if (op == Op::CreateMatrix) return create_matrix(storage, call, args);
    if (op == Op::MatrixCtor) {
        if (!rectangular_type(call.owner)) throw StorageError{3, "invalid matrix constructor"};
        Matrix matrix{};
        matrix.element = matrix_element(call.owner);
        const auto total = matrix.construct(matrix_type_rank(call.owner), args);
        const auto element = reference_matrix_element(call.owner.token);
        return publish_matrix(storage, std::move(matrix), total, element ? local_vector_identity(element) : 0);
    }
    const auto id = handle(receiver);
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    const auto& matrix = matrices_.at(id - 1);
    const auto rank = matrix.shape.size();
    const auto element = matrix.element;
    const auto wide = element == Kind::I64 || element == Kind::U64;
    const auto size = matrix_length(storage, id);
    switch (op) {
    case Op::Clone: return memberwise_clone(storage, receiver);
    case Op::SyncRoot: return receiver;
    case Op::Rank: case Op::Length: case Op::LongLength:
    case Op::GetLength: case Op::GetLongLength: case Op::UpperBound: case Op::LowerBound:
        return matrix.dimension(op, size, args);
    case Op::FixedSize: return integer(1);
    case Op::ReadOnly: case Op::Synchronized: return integer(0);
    case Op::Initialize: return done;
    case Op::MatrixGet: case Op::MatrixSet:
    case Op::GetValue: case Op::SetValue: {
        const bool typed = op == Op::MatrixGet || op == Op::MatrixSet;
        if (typed && (receiver.kind != Kind::SystemArray || !matches(storage, id, call.owner)))
            throw StorageError{3, "matrix rank mismatch"};
        // CLI Set checks covariance before the index calculation. Array.SetValue
        // validates indices first and reports an invalid cast on an incompatible value.
        const auto compatible = [&](Number value) {
            return storage.object_element_assignable(matrix.data, {handle(value), value.kind});
        };
        if (element == Kind::Object && op == Op::MatrixSet && !compatible(args.back()))
            throw StorageError{6, "System.ArrayTypeMismatchException"};
        const size_t first = op == Op::SetValue ? 1 : 0;
        int32_t position;
        const auto shape = call.signature.parameters.at(first).kind;
        if (shape == Kind::Array || shape == Kind::LongArray) {
            const auto ref = handle(args.at(first));
            if (!ref) throw StorageError{6, "System.ArgumentNullException"};
            const auto count = shape == Kind::LongArray ? long_length(ref)
                                                        : static_cast<uint32_t>(storage.length(ref));
            // The array overload checks rank before narrowing its Int64
            // values. Preserve that order even for an invalid first index.
            if (count != rank) throw StorageError{6, "System.ArgumentException"};
            std::array<int32_t, 32> indices{};
            if (count > indices.size()) throw StorageError{3, "invalid matrix rank"};
            for (uint32_t i = 0; i < count; ++i) {
                indices[i] = shape == Kind::LongArray ? index_of({Kind::I64, read_long(ref, i)})
                                                     : storage.element(ref, static_cast<int32_t>(i));
            }
            position = matrix.position(indices.data(), count);
        } else {
            const auto end = args.size() - (op == Op::MatrixSet ? 1 : 0);
            position = matrix.position(args.data() + first, end - first);
        }
        if (element == Kind::Object) {
            if (op == Op::MatrixGet || op == Op::GetValue) {
                const auto value = storage.object_element(matrix.data, position);
                return {value.kind, value.bits};
            }
            const auto value = op == Op::MatrixSet ? args.back() : args.front();
            if (op == Op::SetValue && !compatible(value)) throw StorageError{6, "System.InvalidCastException"};
            storage.set_object_element(matrix.data, position, {handle(value), value.kind});
            return done;
        }
        if (wide) {
            if (op == Op::MatrixGet) return {Kind::I64, read_long(matrix.data, position)};
            if (op == Op::GetValue) {
                return {Kind::Object, storage.box_i64(read_long(matrix.data, position), element)};
            }
            const auto bits = op == Op::MatrixSet ? args.back().bits : wide_value(storage, args.front(), element);
            write_long(matrix.data, position, bits);
            return done;
        }
        if (op == Op::MatrixGet) return integer(storage.element(matrix.data, position));
        if (op == Op::MatrixSet) {
            storage.set_element(matrix.data, position, index_of(args.back()));
            return done;
        }
        if (op == Op::GetValue) return {Kind::Object, storage.box(storage.element(matrix.data, position))};
        storage.set_element(matrix.data, position, element_value(storage, args.front()));
        return done;
    }
    default: throw StorageError{5, "unsupported matrix operation"};
    }
}

Number ArrayViews::invoke(Storage& storage, const Call& call, Number receiver,
                          const std::vector<Number>& args, ValuePool* values) {
    using Op = ArrayOp;
    const auto op = static_cast<Op>(call.id);
    const auto id = handle(receiver);
    if (call.builtin == Builtin::ArrayExtension) {
        if (op == Op::CreateMatrix || rectangular_type(call.owner) || receiver.kind == Kind::SystemArray) {
            return matrix_call(storage, call, receiver, args);
        }
        if (!call.signature.parameters.empty() && call.signature.parameters.back().kind == Kind::LongArray) {
            const auto ref = handle(args.back());
            if (!ref) throw StorageError{6, "System.ArgumentNullException"};
            const auto length = long_length(ref);
            if (length != 1) throw StorageError{6, "System.ArgumentException"};
            auto scalar = args;
            scalar.back() = integer(index_of({Kind::I64, read_long(ref, 0)}));
            return invoke_array_extension(storage, call.id, id, scalar);
        }
        return invoke_array_extension(storage, call.id, id, args);
    }
    if (op == Op::Wrap) {
        const auto ref = handle(args.at(0));
        const auto size = array_length(storage, ref);
        if (!size && empty_wrapper_) return {Kind::ReadOnlyArray, empty_wrapper_};
        if (wrappers_.size() >= 65536) throw StorageError{7, "read-only array limit"};
        // The shared empty wrapper must not keep its first caller's array alive.
        wrappers_.push_back(size ? ref : storage.empty_array());
        if (!size) empty_wrapper_ = static_cast<uint32_t>(wrappers_.size());
        return {Kind::ReadOnlyArray, static_cast<uint32_t>(wrappers_.size())};
    }
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (op == Op::Enumerate) {
        if (enumerators_.size() >= 65536) throw StorageError{7, "array enumerator limit"};
        const auto ref = receiver.kind == Kind::SystemArray ? matrices_.at(id - 1).data : id;
        const auto element = receiver.kind == Kind::SystemArray ? element_kind(id) :
                             receiver.kind == Kind::StructArray ? Kind::Struct : Kind::I32;
        enumerators_.push_back({ref, -1, element});
        return {Kind::ArrayEnumerator, static_cast<uint32_t>(enumerators_.size())};
    }
    if (receiver.kind == Kind::ArrayEnumerator) {
        auto& iterator = enumerators_.at(id - 1);
        if (iterator.element == Kind::Struct && !values) throw StorageError{3, "missing value array store"};
        const auto wide = iterator.element == Kind::I64 || iterator.element == Kind::U64;
        const auto size = wide ? static_cast<int32_t>(long_length(iterator.array)) :
                          iterator.element == Kind::Struct ? values->array_length(iterator.array) :
                          storage.length(iterator.array);
        if (op == Op::Reset) {
            iterator.index = -1;
            return done;
        }
        if (op == Op::MoveNext) {
            if (iterator.index < size) ++iterator.index;
            return integer(iterator.index < size);
        }
        if (op != Op::Current) throw StorageError{3, "invalid enumerator operation"};
        if (iterator.index < 0 || iterator.index >= size) throw StorageError{6, "System.InvalidOperationException"};
        if (wide) {
            const auto bits = read_long(iterator.array, iterator.index);
            return {Kind::Object, storage.box_i64(bits, iterator.element)};
        }
        if (iterator.element == Kind::Object) {
            const auto value = storage.object_element(iterator.array, iterator.index);
            return {value.kind, value.bits};
        }
        if (iterator.element == Kind::Struct) {
            const auto cell = values->element_address(iterator.array, iterator.index);
            return {Kind::BoxedStruct, values->box(cell)};
        }
        return {Kind::Object, storage.box(storage.element(iterator.array, iterator.index))};
    }
    const auto ref = wrappers_.at(id - 1);
    switch (op) {
    case Op::Length: return integer(storage.length(ref));
    case Op::Item: {
        const auto i = index_of(args.at(0));
        if (i < 0 || i >= storage.length(ref)) out_of_range();
        return integer(storage.element(ref, i));
    }
    case Op::Contains: case Op::IndexOf: {
        const auto i = storage.index_of(ref, index_of(args.at(0)));
        return integer(op == Op::Contains ? static_cast<int32_t>(i >= 0) : i);
    }
    case Op::CopyTo:
        storage.copy(ref, 0, handle(args.at(0)), index_of(args.at(1)), storage.length(ref));
        return done;
    default: throw StorageError{3, "invalid array view operation"};
    }
}

}  // namespace novaclr::vm::typed
