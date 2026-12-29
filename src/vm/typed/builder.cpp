#include "vm/typed/builder.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>

namespace novaclr::vm::typed {
namespace {

enum class Op {
    Create, Capacity, SetCapacity, Max, Ensure, Text, Clear, Length, SetLength,
    Get, Set, Append, Line, Insert, Remove, Format, Replace, Equals, Copy, Join
};

// ECMA-335 signature tags. A sentinel represents each exact TypeRef. Append
// and Insert can use the same invariant box conversion as span joins.
constexpr uint8_t v = 1, boolean = 2, ch = 3, i8 = 4, u8 = 5, i16 = 6, u16 = 7;
constexpr uint8_t i32 = 8, u32 = 9, i64 = 10, u64 = 11, f32 = 12, f64 = 13;
constexpr uint8_t str = 0x0e, obj = 0x1c, builder = 0xf0, provider = 0xf1, span = 0xf2;
constexpr uint8_t chars = 0xf3, writable = 0xf4, strings_tag = 0xf5, objects_tag = 0xf6;
constexpr uint8_t ints = 0xf7, char_memory = 0xf8, char_pointer = 0xf9, decimal_tag = 0xfa;
struct Overload {
    std::string_view name;
    Op op;
    uint8_t result;
    std::initializer_list<uint8_t> parameters;
};
const Overload methods[] = {
    {".ctor", Op::Create, v, {}}, {".ctor", Op::Create, v, {i32}},
    {".ctor", Op::Create, v, {i32, i32}}, {".ctor", Op::Create, v, {str}},
    {".ctor", Op::Create, v, {str, i32}}, {".ctor", Op::Create, v, {str, i32, i32, i32}},
    {"get_Capacity", Op::Capacity, i32, {}}, {"set_Capacity", Op::SetCapacity, v, {i32}},
    {"get_MaxCapacity", Op::Max, i32, {}}, {"EnsureCapacity", Op::Ensure, i32, {i32}},
    {"ToString", Op::Text, str, {}}, {"ToString", Op::Text, str, {i32, i32}},
    {"Clear", Op::Clear, builder, {}}, {"get_Length", Op::Length, i32, {}},
    {"set_Length", Op::SetLength, v, {i32}}, {"get_Chars", Op::Get, ch, {i32}},
    {"set_Chars", Op::Set, v, {i32, ch}}, {"Equals", Op::Equals, boolean, {builder}},
    {"Append", Op::Append, builder, {ch, i32}},
    {"Append", Op::Append, builder, {str, i32, i32}},
    {"Append", Op::Append, builder, {builder}},
    {"Append", Op::Append, builder, {builder, i32, i32}},
    {"AppendLine", Op::Line, builder, {}}, {"AppendLine", Op::Line, builder, {str}},
    {"Insert", Op::Insert, builder, {i32, str, i32}}, {"Remove", Op::Remove, builder, {i32, i32}},
    {"Replace", Op::Replace, builder, {str, str}}, {"Replace", Op::Replace, builder, {ch, ch}},
    {"Replace", Op::Replace, builder, {str, str, i32, i32}},
    {"Replace", Op::Replace, builder, {ch, ch, i32, i32}},
    {"AppendFormat", Op::Format, builder, {str, obj}},
    {"AppendFormat", Op::Format, builder, {str, obj, obj}},
    {"AppendFormat", Op::Format, builder, {str, obj, obj, obj}},
    {"AppendFormat", Op::Format, builder, {provider, str, obj}},
    {"AppendFormat", Op::Format, builder, {provider, str, obj, obj}},
    {"AppendFormat", Op::Format, builder, {provider, str, obj, obj, obj}},
    {"Append", Op::Append, builder, {str}}, {"Insert", Op::Insert, builder, {i32, str}},
    {"Append", Op::Append, builder, {obj}}, {"Insert", Op::Insert, builder, {i32, obj}},
    {"Append", Op::Append, builder, {boolean}}, {"Insert", Op::Insert, builder, {i32, boolean}},
    {"Append", Op::Append, builder, {ch}}, {"Insert", Op::Insert, builder, {i32, ch}},
    {"Append", Op::Append, builder, {i8}}, {"Insert", Op::Insert, builder, {i32, i8}},
    {"Append", Op::Append, builder, {u8}}, {"Insert", Op::Insert, builder, {i32, u8}},
    {"Append", Op::Append, builder, {i16}}, {"Insert", Op::Insert, builder, {i32, i16}},
    {"Append", Op::Append, builder, {u16}}, {"Insert", Op::Insert, builder, {i32, u16}},
    {"Append", Op::Append, builder, {i32}}, {"Insert", Op::Insert, builder, {i32, i32}},
    {"Append", Op::Append, builder, {u32}}, {"Insert", Op::Insert, builder, {i32, u32}},
    {"Append", Op::Append, builder, {i64}}, {"Insert", Op::Insert, builder, {i32, i64}},
    {"Append", Op::Append, builder, {u64}}, {"Insert", Op::Insert, builder, {i32, u64}},
    {"Append", Op::Append, builder, {f32}}, {"Insert", Op::Insert, builder, {i32, f32}},
    {"Append", Op::Append, builder, {f64}}, {"Insert", Op::Insert, builder, {i32, f64}},
    {"Append", Op::Append, builder, {span}}, {"Insert", Op::Insert, builder, {i32, span}},
    {"Equals", Op::Equals, boolean, {span}},
    {"Replace", Op::Replace, builder, {span, span}},
    {"Replace", Op::Replace, builder, {span, span, i32, i32}},
    {"Append", Op::Append, builder, {chars}}, {"Append", Op::Append, builder, {chars, i32, i32}},
    {"Insert", Op::Insert, builder, {i32, chars}}, {"Insert", Op::Insert, builder, {i32, chars, i32, i32}},
    {"CopyTo", Op::Copy, v, {i32, chars, i32, i32}}, {"CopyTo", Op::Copy, v, {i32, writable, i32}},
    {"AppendJoin", Op::Join, builder, {str, strings_tag}},
    {"AppendJoin", Op::Join, builder, {ch, strings_tag}},
    {"AppendJoin", Op::Join, builder, {str, objects_tag}},
    {"AppendJoin", Op::Join, builder, {ch, objects_tag}},
    {"AppendFormat", Op::Format, builder, {str, objects_tag}},
    {"AppendFormat", Op::Format, builder, {provider, str, objects_tag}},
    {"AppendJoin", Op::Join, builder, {ch, ints}},
    {"AppendJoin", Op::Join, builder, {str, ints}},
    {"Append", Op::Append, builder, {char_memory}},
    {"Append", Op::Append, builder, {char_pointer, i32}},
    {"Append", Op::Append, builder, {decimal_tag}},
    {"Insert", Op::Insert, builder, {i32, decimal_tag}}
};

Type stack_type(uint8_t tag) {
    switch (tag) {
    case v: return {};
    case str: case obj: return {Kind::String};
    case builder: return {Kind::Builder};
    case provider: return {Kind::Null};
    case span: return {Kind::ReadOnlyCharSpan};
    case writable: return {Kind::CharSpan};
    case chars: return {Kind::CharArray};
    case strings_tag: return {Kind::StringArray};
    case objects_tag: return {Kind::ObjectArray};
    case ints: return {Kind::Array};
    case char_memory: return {Kind::ReadOnlyCharMemory};
    case decimal_tag: return {Kind::Decimal};
    case char_pointer: return {Kind::StackPtr};
    case i64: case u64: return {Kind::I64};
    case f32: return {Kind::F32};
    case f64: return {Kind::F64};
    default: return {Kind::I32};
    }
}

bool match(Shape& shape, uint8_t tag) {
    if (tag == decimal_tag) return shape.take({0x11}) && shape.runtime("Decimal");
    if (tag == char_pointer) return shape.take({0x0f, ch});
    if (tag == builder) return shape.take({0x12}) && shape.runtime("StringBuilder", "System.Text");
    if (tag == provider) return shape.take({0x12}) && shape.runtime("IFormatProvider");
    if (tag == span || tag == writable) {
        return shape.take({0x15, 0x11}) && shape.runtime(tag == span ? "ReadOnlySpan`1" : "Span`1") &&
               shape.take({1, ch});
    }
    if (tag == chars || tag == strings_tag) return shape.take({0x1d, tag == chars ? ch : str});
    if (tag == objects_tag) return shape.take({0x1d, obj});
    if (tag == ints) {
        return shape.take({0x15, 0x12}) && shape.runtime("IEnumerable`1", "System.Collections.Generic") &&
               shape.take({1, 0x1e, 0});
    }
    if (tag == char_memory) {
        return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlyMemory`1") && shape.take({1, ch});
    }
    return shape.take({tag});
}

[[noreturn]] void invalid() { throw StorageError{3, "invalid builder operation"}; }
[[noreturn]] void range() { throw StorageError{6, "System.ArgumentOutOfRangeException"}; }
[[noreturn]] void missing() { throw StorageError{6, "System.ArgumentNullException"}; }
[[noreturn]] void budget() { throw StorageError{7, "typed builder budget exhausted"}; }

void check_range(std::size_t length, std::size_t start, std::size_t count) {
    if (start > length || count > length - start) range();
}

template<class T>
std::u16string decimal(T value) {
    char buf[32];
    const auto converted = std::to_chars(buf, buf + sizeof buf, value);
    if (converted.ec != std::errc{}) invalid();
    return std::u16string(buf, converted.ptr);
}

// The invariant general format uses the shortest round-trippable digit
// sequence. Pick fixed notation for exponents in [-4, max_digits10).
template<class T, class U>
std::u16string real(U bits) {
    T value;
    static_assert(sizeof value == sizeof bits);
    std::memcpy(&value, &bits, sizeof value);
    if (std::isnan(value)) return u"NaN";
    if (std::isinf(value)) return value < 0 ? u"-Infinity" : u"Infinity";
    char buf[64];
    auto converted = std::to_chars(buf, buf + sizeof buf, value, std::chars_format::scientific);
    if (converted.ec != std::errc{}) invalid();
    const auto e = std::find(buf, converted.ptr, 'e');
    if (e == converted.ptr || e + 1 == converted.ptr) invalid();
    int exponent = 0;
    for (auto p = e + 2; p < converted.ptr; ++p) exponent = exponent * 10 + (*p - '0');
    if (e[1] == '-') exponent = -exponent;
    if (exponent < -4 || exponent >= std::numeric_limits<T>::max_digits10) {
        *e = 'E';
        return std::u16string(buf, converted.ptr);
    }
    std::u16string digits;
    for (auto p = buf; p != e; ++p) if (*p != '-' && *p != '.') digits += static_cast<char16_t>(*p);
    if (exponent < 0) {
        digits.insert(0, static_cast<std::size_t>(-1 - exponent), u'0');
        digits.insert(0, u"0.");
    } else {
        const auto point = static_cast<std::size_t>(exponent + 1);
        if (point < digits.size()) digits.insert(point, 1, u'.');
        else digits.resize(point, u'0');
    }
    if (buf[0] == '-') digits.insert(0, 1, u'-');
    return digits;
}

std::u16string render(uint8_t type, uint64_t raw) {
    switch (type) {
    case boolean: return raw ? u"True" : u"False";
    case ch: return std::u16string(1, static_cast<char16_t>(raw));
    case i8: return decimal(static_cast<int8_t>(raw));
    case u8: return decimal(static_cast<uint8_t>(raw));
    case i16: return decimal(static_cast<int16_t>(raw));
    case u16: return decimal(static_cast<uint16_t>(raw));
    case i32: return decimal(static_cast<int32_t>(raw));
    case u32: return decimal(static_cast<uint32_t>(raw));
    case i64: return decimal(static_cast<int64_t>(raw));
    case u64: return decimal(raw);
    case f32: return real<float>(static_cast<uint32_t>(raw));
    case f64: return real<double>(raw);
    default: invalid();
    }
}

bool chunk_type(const Module& module, uint32_t rid) {
    const auto& tables = module.tables;
    if (!rid || rid > tables.count(1)) return false;
    const auto parent = tables.get(1, rid, 0);
    return (parent & 3u) == 3 && (parent >> 2) && (parent >> 2) <= tables.count(1) &&
           tables.string(tables.get(1, rid, 1)) == "ChunkEnumerator" &&
           tables.string(tables.get(1, rid, 2)).empty() &&
           runtime_type(module, parent >> 2, "StringBuilder", "System.Text");
}

bool bind_chunks(const BindingRequest& request, Call& result) {
    if (request.instantiated || (request.parent & 7u) != 1) return false;
    const bool create = request.name == "GetChunks";
    if (create ? !request.runtime_owner("StringBuilder", "System.Text") :
                 !chunk_type(request.module, request.parent >> 3)) return false;
    const auto bind = [&](Kind output, ChunkOp op) {
        result = {{{output}, {}, true}, {create ? Kind::Builder : Kind::ChunkEnumerator}, request.token,
                  Builtin::Builder, static_cast<uint32_t>(op)};
        return true;
    };
    auto shape = request.shape;
    if (create || request.name == "GetEnumerator") {
        uint32_t ref = 0;
        if (!shape.take({0x20, 0, 0x11}) || !shape.type_ref(ref) || !shape.end() ||
            !chunk_type(request.module, ref & 0xffffffu)) return false;
        return bind(Kind::ChunkEnumerator, create ? ChunkOp::Create : ChunkOp::Enumerate);
    }
    if (request.name == "MoveNext" && shape.end({0x20, 0, 2})) return bind(Kind::I32, ChunkOp::Next);
    if (request.name == "get_Current" && shape.take({0x20, 0}) && match(shape, char_memory) && shape.end()) {
        return bind(Kind::ReadOnlyCharMemory, ChunkOp::Current);
    }
    return false;
}

}  // namespace

bool builder_copy(const Call& call) {
    return call.id && call.id <= std::size(methods) && methods[call.id - 1].op == Op::Copy;
}

bool builder_overwrites(const Call& call) {
    if (!call.id || call.id > std::size(methods)) return false;
    const auto op = methods[call.id - 1].op;
    return op == Op::Set || op == Op::Replace;
}

std::u16string builder_scalar(uint8_t tag, uint64_t raw) {
    return render(tag, raw);
}

bool bind_builder(const BindingRequest& request, Call& result) {
    if (bind_chunks(request, result)) return true;
    if (!request.runtime_owner("StringBuilder", "System.Text")) return false;
    uint32_t id = 0;
    for (const auto& method : methods) {
        ++id;
        auto shape = request.shape;
        if (request.name != method.name) continue;
        const bool generic = method.op == Op::Join && method.parameters.begin()[1] == ints;
        if (generic != request.instantiated) continue;
        if (generic) {
            if (request.method_arity != 1 || request.method_argument_tag != i32 ||
                !shape.take({0x30, 1})) continue;
        } else if (!shape.take({0x20})) continue;
        if (!shape.take({static_cast<uint8_t>(method.parameters.size())}) || !match(shape, method.result)) continue;
        Signature signature{stack_type(method.result), {}, true};
        for (const auto tag : method.parameters) {
            if (!match(shape, tag)) break;
            const bool object_text = tag == obj && (method.op == Op::Append || method.op == Op::Insert);
            signature.parameters.push_back(object_text ? Type{Kind::Object} : stack_type(tag));
        }
        if (signature.parameters.size() != method.parameters.size() || !shape.end()) continue;
        result = {std::move(signature), {Kind::Builder}, request.token, Builtin::Builder, id};
        return true;
    }
    return false;
}

void Builders::reserve(Buffer& buffer, std::size_t size) {
    if (size > buffer.capacity) {
        const auto extra = size - buffer.capacity;
        if (extra > remaining_) budget();
        buffer.text.reserve(size);
        remaining_ -= extra;
    }
    buffer.capacity = size;
    buffer.capacities.back() = size - buffer.starts.back();
}

void Builders::grow(Buffer& buffer, std::size_t extra) {
    if (extra <= buffer.capacity - buffer.text.size()) return;
    const auto length = buffer.text.size();
    if (length > buffer.maximum || extra > buffer.maximum - length) range();
    // Append consumes free space in the current chunk before starting another.
    const auto block = std::max(length + extra - buffer.capacity,
                                std::min<std::size_t>(buffer.capacity, 8000));
    const auto offset = buffer.capacity;
    const auto target = offset + block;
    if (target > buffer.capacity && target - buffer.capacity > remaining_) budget();
    buffer.text.reserve(target);
    if (offset || !length) {
        buffer.starts.push_back(offset);
        buffer.capacities.push_back(0);
    }
    reserve(buffer, target);
}

uint32_t Builders::chunk_count(uint32_t receiver) const {
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > buffers_.size()) invalid();
    return static_cast<uint32_t>(buffers_[receiver - 1].starts.size());
}

std::u16string_view Builders::chunk(uint32_t receiver, uint32_t position) const {
    if (!position || position > chunk_count(receiver)) throw StorageError{6, "System.InvalidOperationException"};
    const auto& b = buffers_[receiver - 1];
    const auto start = b.starts[position - 1];
    const auto end = position == b.starts.size() ? b.text.size() : b.starts[position];
    if (start > end || end > b.text.size()) invalid();
    return std::u16string_view(b.text).substr(start, end - start);
}

void Builders::make_room(Buffer& buffer, std::size_t start, std::size_t amount) {
    auto& offsets = buffer.starts;
    if (amount > remaining_) budget();
    buffer.text.reserve(buffer.capacity + amount);
    const auto idx = static_cast<std::size_t>(
        std::upper_bound(offsets.begin(), offsets.end(), start) - offsets.begin() - 1);
    const auto boundary = offsets[idx];
    offsets.insert(offsets.begin() + idx, boundary);
    buffer.capacities.insert(buffer.capacities.begin() + idx, amount);
    for (std::size_t i = idx + 1; i < offsets.size(); ++i) offsets[i] += amount;
    remaining_ -= amount;
    buffer.capacity += amount;
}

void Builders::close_gap(Buffer& buffer, std::size_t start, std::size_t amount) {
    auto& offsets = buffer.starts;
    if (start >= offsets.back()) return;
    const auto old_tail = offsets.back();
    const auto end = start + amount;
    auto first = std::upper_bound(offsets.begin(), offsets.end(), start);
    auto last = std::upper_bound(offsets.begin(), offsets.end(), end);
    if (last != first && *(first - 1) < start) {
        // Both edge chunks survive. Keep their join at the removal point.
        *first++ = start;
    }
    const auto f = static_cast<std::size_t>(first - offsets.begin());
    const auto l = static_cast<std::size_t>(last - offsets.begin());
    offsets.erase(offsets.begin() + f, offsets.begin() + l);
    buffer.capacities.erase(buffer.capacities.begin() + f, buffer.capacities.begin() + l);
    for (std::size_t i = f; i < offsets.size(); ++i) offsets[i] -= amount;
    buffer.capacity -= old_tail - offsets.back();
}

std::u16string_view Builders::contents(uint32_t receiver) const {
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > buffers_.size()) invalid();
    return buffers_[receiver - 1].text;
}

uint32_t Builders::to_string(uint32_t receiver, StringPool& strings) const {
    return strings.create(contents(receiver));
}

uint32_t Builders::temporary() {
    if (buffers_.size() >= 65536) budget();
    buffers_.push_back({{}, 0, INT32_MAX});
    return static_cast<uint32_t>(buffers_.size());
}

void Builders::append_text(uint32_t receiver, std::u16string_view text) {
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > buffers_.size()) invalid();
    auto& buffer = buffers_[receiver - 1];
    grow(buffer, text.size());
    buffer.text.append(text);
}

std::u16string_view Builders::copy_source(uint32_t receiver, uint32_t start, uint32_t count,
                                         uint32_t destination, uint32_t offset, uint32_t length, bool array) const {
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > buffers_.size()) invalid();
    if (array && !destination) missing();
    if (offset > INT32_MAX || count > INT32_MAX) range();
    if (offset > length || count > length - offset) throw StorageError{6, "System.ArgumentException"};
    const auto& text = buffers_[receiver - 1].text;
    check_range(text.size(), start, count);
    return std::u16string_view(text).substr(start, count);
}

Number Builders::invoke(const Call& call, uint32_t receiver, const std::vector<Number>& args,
                        StringPool& strings, const std::vector<uint32_t>* objects,
                        std::u16string_view decimal_text) try {
    if (!call.id || call.id > std::size(methods)) invalid();
    const auto& method = methods[call.id - 1];
    if (args.size() != method.parameters.size()) invalid();
    const auto tags = method.parameters.begin();
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto expected = stack_type(tags[i]).kind;
        if (args[i].kind != expected &&
            !(args[i].kind == Kind::Null && (expected == Kind::Builder || expected == Kind::String ||
                                             expected == Kind::CharArray || expected == Kind::StringArray ||
                                             expected == Kind::ObjectArray || expected == Kind::Array))) invalid();
    }
    const auto arg = [&](std::size_t i) { return static_cast<uint32_t>(args.at(i).bits); };
    const auto text = [&](uint32_t id) {
        return id ? std::u16string_view(strings.text(id)) : std::u16string_view{};
    };
    const auto other = [&](uint32_t id) {
        if (id > buffers_.size()) invalid();
        return id ? std::u16string_view(buffers_[id - 1].text) : std::u16string_view{};
    };
    if (method.op == Op::Create) {
        std::size_t maximum = INT32_MAX, capacity = 0;
        std::u16string_view initial;
        if (!args.empty()) {
            if (tags[0] == str) {
                initial = text(arg(0));
                if (args.size() == 4) {
                    check_range(initial.size(), arg(1), arg(2));
                    initial = initial.substr(arg(1), arg(2));
                }
                if (args.size() >= 2) capacity = arg(args.size() - 1);
            } else {
                capacity = arg(0);
                if (args.size() == 2) maximum = arg(1);
            }
        }
        if (!maximum || maximum > INT32_MAX || capacity > maximum) range();
        if (!capacity) capacity = std::min<std::size_t>(16, maximum);
        capacity = std::max(capacity, initial.size());
        if (buffers_.size() >= 65536) budget();
        Buffer temp{{}, 0, maximum};
        reserve(temp, capacity);
        temp.text.assign(initial);
        buffers_.push_back(std::move(temp));
        return {Kind::Builder, buffers_.size()};
    }
    if (!receiver) throw StorageError{6, "System.NullReferenceException"};
    if (receiver > buffers_.size()) invalid();
    auto& buffer = buffers_[receiver - 1];
    auto& value = buffer.text;
    const auto length = value.size();
    const Number self{Kind::Builder, receiver};
    const auto append = [&](std::u16string_view source) {
        grow(buffer, source.size());
        value.append(source);
    };
    const auto shrink = [&](std::size_t size) {
        if (size < buffer.starts.back()) {
            // On truncation across chunks the tail is rebuilt with up to
            // twenty percent slack, retaining at least the previous tail.
            const auto keep = std::min(buffer.capacity,
                std::max(length * 6 / 5, buffer.capacity - buffer.starts.back()));
            buffer.capacity = keep;
            const auto pos = static_cast<std::size_t>(
                std::upper_bound(buffer.starts.begin(), buffer.starts.end(), size) - buffer.starts.begin());
            buffer.starts.resize(pos);
            buffer.capacities.resize(pos);
            buffer.capacities.back() = keep - buffer.starts.back();
        }
        value.resize(size);
    };
    switch (method.op) {
    case Op::Capacity: return {Kind::I32, buffer.capacity};
    case Op::Max: return {Kind::I32, buffer.maximum};
    case Op::Length: return {Kind::I32, length};
    case Op::SetCapacity:
        if (arg(0) < length || arg(0) > buffer.maximum) range();
        reserve(buffer, arg(0));
        return {};
    case Op::Ensure:
        if (arg(0) > INT32_MAX) range();
        if (arg(0) > buffer.capacity) {
            if (arg(0) > buffer.maximum) range();
            reserve(buffer, arg(0));
        }
        return {Kind::I32, buffer.capacity};
    case Op::SetLength:
        if (arg(0) > buffer.maximum) range();
        if (arg(0) > length) {
            grow(buffer, arg(0) - length);
            value.resize(arg(0), 0);
        } else {
            shrink(arg(0));
        }
        return {};
    case Op::Clear:
        shrink(0);
        return self;
    case Op::Get:
        if (arg(0) >= length) throw StorageError{6, "System.IndexOutOfRangeException"};
        return {Kind::I32, value[arg(0)]};
    case Op::Set:
        if (arg(0) >= length) range();
        value[arg(0)] = static_cast<char16_t>(arg(1));
        return {};
    case Op::Equals:
        if (tags[0] == span) return {Kind::I32, value == text(arg(0))};
        return {Kind::I32, arg(0) && value == other(arg(0))};
    case Op::Text:
        if (args.empty()) return {Kind::String, to_string(receiver, strings)};
        check_range(length, arg(0), arg(1));
        return {Kind::String, strings.create(std::u16string_view(value).substr(arg(0), arg(1)))};
    case Op::Line:
        if (!args.empty()) append(text(arg(0)));
#ifdef _WIN32
        append(u"\r\n");
#else
        append(u"\n");
#endif
        return self;
    case Op::Append:
        if (tags[0] == ch && args.size() == 2) {
            if (arg(1) > INT32_MAX) range();
            grow(buffer, arg(1));
            value.append(arg(1), static_cast<char16_t>(arg(0)));
        } else if (tags[0] == str || tags[0] == obj || tags[0] == builder || tags[0] == span ||
                   tags[0] == chars || tags[0] == char_memory) {
            auto source = tags[0] == builder ? other(arg(0)) : text(arg(0));
            if (args.size() == 3) {
                if (arg(1) > INT32_MAX || arg(2) > INT32_MAX) range();
                if (!arg(0) && (arg(1) || arg(2))) missing();
                check_range(source.size(), arg(1), arg(2));
                source = source.substr(arg(1), arg(2));
            }
            // A self append can reallocate the receiver mid-copy.
            if (tags[0] == builder && arg(0) == receiver) append(std::u16string(source));
            else append(source);
        } else {
            if (tags[0] == decimal_tag) append(decimal_text);
            else append(render(tags[0], args[0].bits));
        }
        return self;
    case Op::Format: {
        if (tags[args.size() - 1] == objects_tag) {
            const auto pattern = arg(args.size() - 2);
            if (!objects || !pattern) missing();
            append(text(strings.format(text(pattern), objects->data(), objects->size())));
            return self;
        }
        std::vector<uint32_t> bits;
        for (const auto& item : args) bits.push_back(static_cast<uint32_t>(item.bits));
        const auto op = tags[0] == provider ? Builtin::StringFormatProviderObjects : Builtin::StringFormatObjects;
        append(text(strings.invoke(op, 0, bits)));
        return self;
    }
    case Op::Join: {
        if ((tags[1] == objects_tag || tags[1] == ints) && !objects) missing();
        const auto& pieces = objects ? *objects : strings.array(arg(1));
        const auto unit = static_cast<char16_t>(arg(0));
        const auto separator = tags[0] == str ? text(arg(0)) : std::u16string_view(&unit, 1);
        bool first = true;
        for (const auto piece : pieces) {
            if (!first) append(separator);
            append(text(piece));
            first = false;
        }
        return self;
    }
    case Op::Insert: {
        const auto start = arg(0);
        if (tags[1] == obj && !arg(1)) return self;
        if (start > length) range();
        const auto copies = args.size() == 3 ? arg(2) : 1u;
        if (copies > INT32_MAX) range();
        std::u16string rendered;
        const bool literal = tags[1] == str || tags[1] == obj || tags[1] == span || tags[1] == chars;
        if (tags[1] == decimal_tag) rendered = decimal_text;
        else if (!literal) rendered = render(tags[1], args[1].bits);
        auto source = literal ? text(arg(1)) : std::u16string_view(rendered);
        if (args.size() == 4) {
            if (!arg(1) && (arg(2) || arg(3))) missing();
            check_range(source.size(), arg(2), arg(3));
            source = source.substr(arg(2), arg(3));
        }
        if (!copies || source.empty()) return self;
        if (length > buffer.maximum || copies > (buffer.maximum - length) / source.size()) {
            if (args.size() == 3) throw StorageError{6, "System.OutOfMemoryException"};
            range();
        }
        const auto amount = source.size() * copies;
        const auto tail = buffer.starts.back();
        if (start < tail || length - tail > 32 || amount > buffer.capacity - length) {
            make_room(buffer, start, amount);
        }
        value.insert(start, amount, 0);
        for (std::size_t i = 0; i < copies; ++i) {
            std::copy(source.begin(), source.end(), value.begin() + start + i * source.size());
        }
        return self;
    }
    case Op::Remove: {
        const auto start = arg(0), count = arg(1);
        check_range(length, start, count);
        if (count == length) shrink(0);
        else if (count) {
            close_gap(buffer, start, count);
            value.erase(start, count);
        }
        return self;
    }
    case Op::Replace: {
        const std::size_t start = args.size() == 4 ? arg(2) : 0;
        const std::size_t count = args.size() == 4 ? arg(3) : length;
        check_range(length, start, count);
        if (tags[0] == ch) {
            const auto first = value.begin() + start;
            std::replace(first, first + count, static_cast<char16_t>(arg(0)), static_cast<char16_t>(arg(1)));
            return self;
        }
        if (!arg(0) && tags[0] == str) missing();
        if (text(arg(0)).empty()) throw StorageError{6, "System.ArgumentException"};
        const auto slice = strings.create(std::u16string_view(value).substr(start, count));
        const auto replaced = strings.invoke(Builtin::StringReplace, slice, {arg(0), arg(1)});
        if (slice == replaced) return self;
        const auto result = text(replaced);
        if (result.size() > count) {
            const auto extra = result.size() - count;
            if (length > buffer.maximum || extra > buffer.maximum - length) range();
            make_room(buffer, start, extra);
        } else if (result.size() < count) {
            close_gap(buffer, start, count - result.size());
        }
        value.replace(start, count, result);
        return self;
    }
    default: invalid();
    }
} catch (const std::bad_alloc&) {
    budget();
}

}  // namespace novaclr::vm::typed
