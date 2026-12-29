#include "vm/typed/char_span.h"

#include "vm/typed/array_statics.h"
#include "vm/typed/char_bind.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/strings.h"

#include <bitset>
#include <cstring>

#include "vm/typed/linked_encoding_wide.inc"

namespace novaclr::vm::typed {
namespace {
constexpr uint32_t string_tag = 0x80000000u;
using Op = CharSpanOp;
constexpr Type span{Kind::CharSpan}, ro{Kind::ReadOnlyCharSpan}, array_type{Kind::CharArray};
constexpr Type integer{Kind::I32}, text{Kind::String};

std::string_view span_name(Type type) {
    return type == span ? "Span`1" : "ReadOnlySpan`1";
}

bool span_shape(Shape& shape, Type type, uint8_t element) {
    return shape.take({0x15, 0x11}) && shape.runtime(span_name(type)) &&
           shape.take({1, element}) && (element == 3 || shape.take({0}));
}

bool search_values(Shape& shape, uint8_t element) {
    return shape.take({0x15, 0x12}) && shape.runtime("SearchValues`1", "System.Buffers") &&
           shape.take({1, element});
}

bool search_factory(const BindingRequest& request, Call& result) {
    auto s = request.shape;
    if (s.take({0, 1}) && search_values(s, 3) && span_shape(s, ro, 3) && s.end()) {
        result = {{{Kind::SearchChars}, {ro}, false}, {}, request.token,
                  Builtin::CharSpan, static_cast<uint32_t>(Op::SearchChars)};
        return true;
    }
    auto values = request.shape;
    if (!values.take({0, 2}) || !search_values(values, 0x0e) ||
        !values.take({0x15, 0x11}) || !values.runtime("ReadOnlySpan`1") ||
        !values.take({1, 0x0e, 0x11}) || !values.runtime("StringComparison") || !values.end()) return false;
    result = {{{Kind::SearchStrings}, {{Kind::ReadOnlyStringSpan}, integer}, false}, {}, request.token,
              Builtin::CharSpan, static_cast<uint32_t>(Op::SearchStrings)};
    return true;
}

bool span_member(const BindingRequest& request, Call& result) {
    const auto& tables = request.module.tables;
    const auto rid = request.parent >> 3;
    if (!rid || rid > tables.count(27)) return false;
    Shape owner(request.module, tables.blob(tables.get(27, rid, 0)));
    auto read = owner;
    const bool immutable = span_shape(read, ro, 3) && read.end();
    if (!immutable && !(span_shape(owner, span, 3) && owner.end())) return false;
    const auto type = immutable ? ro : span;
    const auto name = request.name;
    const auto bind = [&](Op op, Type ret, std::initializer_list<Type> params, bool instance = true) {
        result = {{ret, params, instance}, instance ? type : Type{}, request.token,
                  Builtin::CharSpan, static_cast<uint32_t>(op)};
        return true;
    };
    auto s = request.shape;
    if (name == "get_Empty") {
        return s.take({0, 0}) && span_shape(s, type, 0x13) && s.end() && bind(Op::EmptyView, type, {}, false);
    }
    if (name == "op_Implicit" && s.take({0, 1})) {
        auto from = s;
        if (span_shape(from, type, 0x13) && from.end({0x1d, 0x13, 0})) {
            return bind(Op::Array, type, {array_type}, false);
        }
        return !immutable && span_shape(s, ro, 0x13) && span_shape(s, span, 0x13) && s.end() &&
               bind(Op::View, ro, {span}, false);
    }
    if (name == ".ctor") {
        if (s.end({0x20, 1, 1, 0x1d, 0x13, 0})) return bind(Op::Array, {}, {array_type});
        if (s.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8})) {
            return bind(Op::Array, {}, {array_type, integer, integer});
        }
    }
    if (name == "get_Length" && s.end({0x20, 0, 8})) return bind(Op::Length, integer, {});
    if (name == "get_IsEmpty" && s.end({0x20, 0, 2})) return bind(Op::Empty, integer, {});
    if (name == "get_Item" && s.take({0x20, 1})) {
        if (immutable && !(s.take({0x1f}) && s.runtime("InAttribute", "System.Runtime.InteropServices"))) {
            return false;
        }
        return s.end({0x10, 0x13, 0, 8}) && bind(Op::Item, {Kind::CharAddress}, {integer});
    }
    if (name == "ToArray" && s.end({0x20, 0, 0x1d, 0x13, 0})) return bind(Op::ToArray, array_type, {});
    if (name == "ToString" && s.end({0x20, 0, 0x0e})) return bind(Op::ToString, text, {});
    if (!immutable && name == "Clear" && s.end({0x20, 0, 1})) return bind(Op::Clear, {}, {});
    if (!immutable && name == "Fill" && s.end({0x20, 1, 1, 0x13, 0})) return bind(Op::Fill, {}, {integer});
    if (name == "Slice") {
        auto one = s;
        if (one.take({0x20, 1}) && span_shape(one, type, 0x13) && one.end({8})) {
            return bind(Op::Slice, type, {integer});
        }
        return s.take({0x20, 2}) && span_shape(s, type, 0x13) && s.end({8, 8}) &&
               bind(Op::Slice, type, {integer, integer});
    }
    if (name == "CopyTo" || name == "TryCopyTo") {
        const bool attempt = name == "TryCopyTo";
        const uint8_t tag = attempt ? 2 : 1;
        return s.take({0x20, 1, tag}) && span_shape(s, span, 0x13) && s.end() &&
               bind(attempt ? Op::TryCopy : Op::Copy, attempt ? integer : Type{}, {span});
    }
    if (name == "op_Equality" || name == "op_Inequality") {
        return s.take({0, 2, 2}) && span_shape(s, type, 0x13) && span_shape(s, type, 0x13) && s.end() &&
               bind(name == "op_Equality" ? Op::Equal : Op::NotEqual, integer, {type, type}, false);
    }
    return false;
}

bool as_span(const BindingRequest& request, Call& result) {
    const bool generic = request.instantiated;
    const auto source = generic ? array_type : text;
    const auto target = generic ? span : ro;
    const auto op = generic ? Op::Array : Op::String;
    for (uint8_t n = generic ? 1 : 2; n <= 3; ++n) {
        auto s = request.shape;
        if (generic) {
            if (!s.take({0x10, 1, n}) || !span_shape(s, span, 0x1e) || !s.take({0x1d, 0x1e, 0})) continue;
        } else if (!s.take({0, n}) || !span_shape(s, ro, 3) || !s.take({0x0e})) continue;
        Signature sig{target, {source}, false};
        if (n == 1 && !s.end()) return false;
        if (n == 2) {
            if (s.end({8})) sig.parameters.push_back(integer);
            else {
                if (!s.take({0x11})) return false;
                auto index = s;
                if (index.runtime("Index") && index.end()) sig.parameters.push_back({Kind::IndexValue});
                else if (s.runtime("Range") && s.end()) sig.parameters.push_back({Kind::RangeValue});
                else return false;
            }
        }
        if (n == 3) {
            if (!s.end({8, 8})) return false;
            sig.parameters.insert(sig.parameters.end(), 2, integer);
        }
        result = {sig, {}, request.token, Builtin::CharSpan, static_cast<uint32_t>(op)};
        return true;
    }
    return false;
}

using Enumerator = TextEnumeratorOp;
constexpr Type char_iterator{Kind::CharEnumerator};
constexpr Type string_runes{Kind::StringRuneEnumerator};
constexpr Type span_runes{Kind::SpanRuneEnumerator};
constexpr Type lines{Kind::SpanLineEnumerator};

bool memory_enumerator(const Module& module, uint32_t rid, Type type) {
    constexpr std::string_view identity =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    return assembly_type_ref(module, rid, type == lines ? "SpanLineEnumerator" : "SpanRuneEnumerator",
                             "System.Text", identity);
}

bool memory_return(const Module& module, Shape& s, Type type) {
    uint32_t token = 0;
    return s.take({0x11}) && s.type_ref(token) && memory_enumerator(module, token & 0xffffffu, type);
}

bool bind_enumerator(const BindingRequest& request, Call& result) {
    if ((request.parent & 7u) != 1) return false;
    const auto rid = request.parent >> 3;
    const auto name = request.name;
    const auto instance = [&](Enumerator op, Type owner, Type ret) {
        result = {{ret, {}, true}, owner, request.token, Builtin::TextEnumerator, static_cast<uint32_t>(op)};
        return true;
    };
    auto s = request.shape;
    if (name == "EnumerateRunes" || name == "EnumerateLines") {
        if (request.runtime_owner("String")) {
            return name == "EnumerateRunes" && s.take({0x20, 0, 0x11}) &&
                   s.runtime("StringRuneEnumerator", "System.Text") && s.end() &&
                   instance(Enumerator::StringRunes, text, string_runes);
        }
        if (!memory_extensions_owner(request) || !s.take({0, 1})) return false;
        const auto ret = name == "EnumerateLines" ? lines : span_runes;
        const auto op = ret == lines ? Enumerator::Lines : Enumerator::SpanRunes;
        if (!memory_return(request.module, s, ret)) return false;
        for (auto type : {span, ro}) {
            auto copy = s;
            if (span_shape(copy, type, 3) && copy.end()) {
                result = {{ret, {type}, false}, {}, request.token, Builtin::TextEnumerator,
                          static_cast<uint32_t>(op)};
                return true;
            }
        }
        return false;
    }
    if (name != "GetEnumerator" && name != "MoveNext" && name != "get_Current" &&
        name != "Clone" && name != "Reset" && name != "Dispose") return false;
    if (!s.take({0x20, 0})) return false;
    if (request.runtime_owner("String")) {
        return name == "GetEnumerator" && s.take({0x12}) && s.runtime("CharEnumerator") &&
               s.end() && instance(Enumerator::Chars, text, char_iterator);
    }
    Type owner{};
    if (request.runtime_owner("CharEnumerator")) owner = char_iterator;
    else if (request.runtime_owner("StringRuneEnumerator", "System.Text")) owner = string_runes;
    else if (memory_enumerator(request.module, rid, lines)) owner = lines;
    else if (memory_enumerator(request.module, rid, span_runes)) owner = span_runes;
    else return false;
    if (name == "MoveNext") return s.end({2}) && instance(Enumerator::Move, owner, integer);
    if (owner == char_iterator) {
        if (name == "get_Current") return s.end({3}) && instance(Enumerator::Current, owner, integer);
        if (name == "Clone") return s.end({0x1c}) && instance(Enumerator::Clone, owner, owner);
        if (name == "Reset") return s.end({1}) && instance(Enumerator::Reset, owner, {});
        return name == "Dispose" && s.end({1}) && instance(Enumerator::Dispose, owner, {});
    }
    if (name == "GetEnumerator") {
        const bool valid = owner == string_runes ?
            s.take({0x11}) && s.runtime("StringRuneEnumerator", "System.Text") :
            memory_return(request.module, s, owner);
        return valid && s.end() && instance(Enumerator::Copy, owner, owner);
    }
    if (name != "get_Current") return false;
    if (owner == lines) {
        return span_shape(s, ro, 3) && s.end() && instance(Enumerator::Current, owner, ro);
    }
    return s.take({0x11}) && s.runtime("Rune", "System.Text") && s.end() &&
           instance(Enumerator::Current, owner, {Kind::Rune});
}
}

bool bind_text_dispose(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto rid = token & 0xffffffu;
    const auto type = constraint & 0xffffffu;
    const auto& t = module.tables;
    if (token >> 24 != 0x0a || !rid || rid > t.count(10) ||
        constraint >> 24 != 1 || !type || type > t.count(1) ||
        !runtime_type(module, type, "StringRuneEnumerator", "System.Text")) return false;
    const auto parent = t.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "IDisposable") ||
        t.string(t.get(10, rid, 1)) != "Dispose" ||
        !Shape(module, t.blob(t.get(10, rid, 2))).end({0x20, 0, 1})) return false;
    result = {{{}, {}, true}, string_runes, token, Builtin::TextEnumerator,
              static_cast<uint32_t>(Enumerator::Dispose)};
    return true;
}

bool bind_constrained_char_span(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto rid = token & 0xffffffu;
    const auto type = constraint & 0xffffffu;
    const auto& t = module.tables;
    if (token >> 24 != 0x0a || !rid || rid > t.count(10) ||
        constraint >> 24 != 0x1b || !type || type > t.count(27)) return false;
    const auto parent = t.get(10, rid, 0);
    const auto name = t.string(t.get(10, rid, 1));
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object") || name != "ToString") return false;
    // Reuse the direct member check for both the closed char TypeSpec and the exact signature.
    Shape shape(module, t.blob(t.get(10, rid, 2)));
    return span_member({module, token, 0, (type << 3) | 4, name, shape, false, false}, result);
}

bool bind_char_span(const BindingRequest& request, Call& result) {
    if (request.instantiated) {
        if (request.method_arity != 1 || request.method_argument_tag != 3) return false;
    } else if (request.method_arity || request.method_argument_tag) return false;
    if (!request.instantiated && request.name == "Create" &&
        request.runtime_owner("SearchValues", "System.Buffers")) return search_factory(request, result);
    if (!request.instantiated && bind_enumerator(request, result)) return true;
    if ((request.parent & 7u) == 4) return !request.instantiated && span_member(request, result);
    if (!memory_extensions_owner(request)) return false;
    const auto name = request.name;
    if (name == "AsSpan") return as_span(request, result);
    if (request.instantiated) return false;
    const auto bind = [&](Op op, Type ret, std::initializer_list<Type> params) {
        result = {{ret, params, false}, {}, request.token, Builtin::CharSpan, static_cast<uint32_t>(op)};
        return true;
    };
    auto s = request.shape;
    if (name == "ContainsAny" || name == "IndexOfAny") {
        const bool contains = name == "ContainsAny";
        const uint8_t tag = contains ? 2 : 8;
        if (!s.take({0, 2, tag})) return false;
        for (auto type : {span, ro}) {
            auto shape = s;
            if (span_shape(shape, type, 3) && search_values(shape, 0x0e) && shape.end()) {
                return bind(contains ? Op::ContainsAny : Op::IndexOfAny, integer, {type, {Kind::SearchStrings}});
            }
        }
        return false;
    }
    if (name == "Trim" || name == "TrimStart" || name == "TrimEnd") {
        const auto op = name == "Trim" ? Op::Trim : name == "TrimStart" ? Op::TrimStart : Op::TrimEnd;
        for (auto type : {span, ro}) {
            auto one = s;
            if (one.take({0, 1}) && span_shape(one, type, 3) && span_shape(one, type, 3) && one.end()) {
                return bind(op, type, {type});
            }
        }
        if (!s.take({0, 2}) || !span_shape(s, ro, 3) || !span_shape(s, ro, 3)) return false;
        if (s.end({3})) return bind(op, ro, {ro, integer});
        return span_shape(s, ro, 3) && s.end() && bind(op, ro, {ro, ro});
    }
    if (name == "IsWhiteSpace") {
        return s.take({0, 1, 2}) && span_shape(s, ro, 3) && s.end() && bind(Op::WhiteSpace, integer, {ro});
    }
    if (name == "ToUpper" || name == "ToLower") {
        return s.take({0, 3, 8}) && span_shape(s, ro, 3) && span_shape(s, span, 3) &&
               s.take({0x12}) && s.runtime("CultureInfo", "System.Globalization") && s.end() &&
               bind(name == "ToUpper" ? Op::Upper : Op::Lower, integer, {ro, span, {Kind::InvariantCulture}});
    }
    if (name == "ToUpperInvariant" || name == "ToLowerInvariant") {
        return s.take({0, 2, 8}) && span_shape(s, ro, 3) && span_shape(s, span, 3) && s.end() &&
               bind(name == "ToUpperInvariant" ? Op::Upper : Op::Lower, integer, {ro, span});
    }
    struct Comparison { std::string_view name; Op op; uint8_t tag; };
    constexpr Comparison comparisons[] = {
        {"Contains", Op::Contains, 2}, {"StartsWith", Op::Starts, 2}, {"EndsWith", Op::Ends, 2},
        {"Equals", Op::Equals, 2}, {"CompareTo", Op::Compare, 8}, {"IndexOf", Op::Find, 8},
        {"LastIndexOf", Op::Last, 8}
    };
    for (const auto& c : comparisons) {
        if (name == c.name && s.take({0, 3, c.tag}) && span_shape(s, ro, 3) &&
            span_shape(s, ro, 3) && s.take({0x11}) && s.runtime("StringComparison") && s.end()) {
            return bind(c.op, integer, {ro, ro, integer});
        }
    }
    return false;
}

uint32_t StringSearches::create(const StringPool& strings, uint32_t owner, uint32_t index,
                                uint32_t count, uint32_t comparison) {
    if (comparison != 4 && comparison != 5) throw StorageError{6, "System.ArgumentException"};
    constexpr uint32_t budget = 16u * 1024 * 1024;
    constexpr uint32_t overhead = 64;
    if (count > budget / 4 || count * 4 + overhead > budget - used_) {
        throw StorageError{7, "string search storage limit"};
    }
    Search search{{}, comparison == 5};
    if (count) {
        const auto& values = strings.array(owner);
        if (index > values.size() || count > values.size() - index) {
            throw StorageError{3, "invalid search string view"};
        }
        search.values.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            const auto id = values[index + i];
            if (!id) throw StorageError{6, "System.ArgumentNullException"};
            search.values.push_back(id);
        }
    }
    sets_.push_back(std::move(search));
    used_ += count * 4 + overhead;
    return static_cast<uint32_t>(sets_.size());
}

int32_t StringSearches::find(const StringPool& strings, uint32_t id, std::u16string_view input) const {
    if (!id) throw StorageError{6, "System.ArgumentNullException"};
    if (id > sets_.size()) throw StorageError{3, "invalid string search handle"};
    const auto& search = sets_[id - 1];
    int32_t first = -1;
    for (const auto value : search.values) {
        const auto at = find_char_text(input, strings.text(value), search.fold, false);
        if (at == 0) return 0;
        if (at >= 0 && (first < 0 || at < first)) first = at;
    }
    return first;
}

uint32_t Chars::create(int32_t count) {
    if (count < 0) throw StorageError{6, "System.OverflowException"};
    constexpr uint32_t budget = 16u * 1024 * 1024;
    constexpr uint32_t overhead = 64;
    const auto n = static_cast<uint32_t>(count);
    if (n > budget / 2 || 2 * n + overhead > budget - used_) {
        throw StorageError{7, "char array storage limit"};
    }
    arrays_.emplace_back(n, char16_t{});
    used_ += 2 * n + overhead;
    return static_cast<uint32_t>(arrays_.size());
}

uint32_t Chars::create(std::u16string_view source) {
    if (source.size() > INT32_MAX) throw StorageError{7, "char array storage limit"};
    const auto id = create(static_cast<int32_t>(source.size()));
    copy(id, 0, source);
    return id;
}

std::u16string_view Chars::array(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (linked_arrays_) {
        if (const auto* value = linked_arrays_->pool(id); value && value->chars)
            return value->chars->array(value->local_id);
    }
    if (id > arrays_.size()) throw StorageError{3, "invalid char array"};
    return arrays_[id - 1];
}

uint32_t Chars::size(uint32_t id) const {
    return static_cast<uint32_t>(array(id).size());
}

uint32_t Chars::from_string(uint32_t id) const {
    if (id & string_tag) throw StorageError{3, "invalid string span owner"};
    return id ? id | string_tag : 0;
}

std::u16string_view Chars::view(uint32_t id, uint32_t index, uint32_t count,
                                const StringPool& strings) const {
    std::u16string_view source;
    if (id & string_tag) source = strings.text(id ^ string_tag);
    else if (id) source = array(id);
    if (index > source.size() || count > source.size() - index) {
        throw StorageError{3, "invalid char span"};
    }
    return source.substr(index, count);
}

uint16_t Chars::read(uint32_t id, uint32_t index, const StringPool* strings) const {
    std::u16string_view source;
    if ((id & string_tag) && strings) source = strings->text(id ^ string_tag);
    else source = array(id);
    if (index >= source.size()) throw StorageError{6, "System.IndexOutOfRangeException"};
    return source[index];
}

void Chars::write(uint32_t id, uint32_t index, uint16_t unit) {
    if (index >= size(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
    arrays_[id - 1][index] = static_cast<char16_t>(unit);
}

void Chars::copy(uint32_t dest, uint32_t index, std::u16string_view source) {
    if (!dest && !index && source.empty()) return;
    const auto capacity = size(dest);
    if (index > capacity || source.size() > capacity - index) {
        throw StorageError{6, "System.ArgumentException"};
    }
    if (!source.empty()) {
        std::memmove(arrays_[dest - 1].data() + index, source.data(), source.size() * sizeof(char16_t));
    }
}

void trim_char_span(Op op, std::u16string_view source, std::u16string_view trim,
                    uint32_t& index, uint32_t& count) {
    std::bitset<65536> set;
    for (const auto c : trim) set.set(c);
    const auto remove = [&](char16_t c) {
        return trim.empty() ? char_value(CharOp::IsWhiteSpace, c) != 0 : set.test(c);
    };
    uint32_t start = 0;
    if (op != Op::TrimEnd) while (start < count && remove(source[start])) ++start;
    if (op != Op::TrimStart) while (count > start && remove(source[count - 1])) --count;
    index += start;
    count -= start;
}

uint32_t map_char_span(Chars& chars, std::u16string_view source, uint32_t dest,
                       uint32_t offset, uint32_t length, bool upper) {
    if (length < source.size()) return UINT32_MAX;
    for (uint32_t i = 0; i < source.size(); ++i) {
        if (i + 1 < source.size() && char_value(CharOp::IsSurrogatePair, source[i], source[i + 1])) {
            const auto scalar = char_value(CharOp::ConvertToUtf32, source[i], source[i + 1]);
            const auto mapped = char_case(scalar, upper) - 0x10000u;
            chars.write(dest, offset + i, static_cast<uint16_t>(0xd800 + (mapped >> 10)));
            ++i;
            chars.write(dest, offset + i, static_cast<uint16_t>(0xdc00 + (mapped & 1023)));
        } else {
            chars.write(dest, offset + i, static_cast<uint16_t>(char_case(source[i], upper)));
        }
    }
    return static_cast<uint32_t>(source.size());
}

int32_t compare_char_span(Op op, std::u16string_view source, std::u16string_view needle,
                          uint32_t comparison) {
    if (comparison > 5) throw StorageError{6, "System.ArgumentException"};
    if (comparison < 4) throw StorageError{5, "culture-sensitive char span comparison"};
    const bool fold = comparison == 5;
    if (op == Op::Compare) return compare_char_text(source, needle, fold);
    if (op == Op::Equals) return compare_char_text(source, needle, fold) == 0;
    if (op == Op::Starts || op == Op::Ends) {
        if (source.size() < needle.size()) return 0;
        const auto start = op == Op::Starts ? 0 : source.size() - needle.size();
        return compare_char_text(source.substr(start, needle.size()), needle, fold) == 0;
    }
    const auto index = find_char_text(source, needle, fold, op == Op::Last);
    return op == Op::Contains ? index >= 0 : index;
}

}  // namespace novaclr::vm::typed
