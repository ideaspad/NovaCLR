#include "vm/typed/split_span.h"

#include "vm/typed/char_bind.h"
#include "vm/typed/char_span.h"
#include "vm/typed/span_bind.h"
#include "vm/typed/strings.h"

namespace novaclr::vm::typed {
namespace {
using Op = SplitOp;
constexpr Type iterator_type{Kind::SpanSplitEnumerator};
constexpr Type text{Kind::ReadOnlyCharSpan};
constexpr Type integer{Kind::I32};
constexpr Type ranges{Kind::RangeSpan};
constexpr Type range{Kind::RangeValue};

bool iterator(Shape& s, const Module& m, uint8_t tag) {
    uint32_t token = 0;
    if (!s.take({0x15, 0x11}) || !s.type_ref(token)) return false;
    const auto rid = token & 0xffffff;
    const auto& t = m.tables;
    const auto scope = t.get(1, rid, 0);
    if ((scope & 3) != 3 || t.string(t.get(1, rid, 1)) != "SpanSplitEnumerator`1" ||
        !t.string(t.get(1, rid, 2)).empty()) return false;
    constexpr std::string_view identity =
        "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51, Flags=0";
    return assembly_type_ref(m, scope >> 2, "MemoryExtensions", "System", identity) &&
           s.take({1, tag}) && (tag == 3 || s.take({0}));
}

bool source(Shape& s, uint8_t tag) {
    return s.take({0x15, 0x11}) && s.runtime("ReadOnlySpan`1") && s.take({1, tag}) &&
           ((tag != 0x13 && tag != 0x1e) || s.take({0}));
}

bool destination(Shape& s, bool open = false) {
    if (!s.take({0x15, 0x11}) || !s.runtime("Span`1") || !s.take({1})) return false;
    return open ? s.take({0x13, 0}) : s.take({0x11}) && s.runtime("Range");
}

bool member(const BindingRequest& request, Call& result) {
    const auto row = request.parent >> 3;
    const auto& m = request.module;
    if (!row || row > m.tables.count(27)) return false;
    Shape owner(m, m.tables.blob(m.tables.get(27, row, 0)));
    auto span = owner;
    auto s = request.shape;
    const auto name = request.name;
    const auto bind = [&](Op op, Type type, Type ret, std::initializer_list<Type> args = {}) {
        result = {{ret, args, type.kind != Kind::Void}, type, request.token, Builtin::SpanSplit,
                  static_cast<uint32_t>(op)};
        return true;
    };
    if (iterator(owner, m, 3) && owner.end()) {
        if (!s.take({0x20, 0})) return false;
        if (name == "GetEnumerator") return iterator(s, m, 0x13) && s.end() &&
            bind(Op::Copy, iterator_type, iterator_type);
        if (name == "get_Source") return source(s, 0x13) && s.end() && bind(Op::Source, iterator_type, text);
        if (name == "get_Current") return s.take({0x11}) && s.runtime("Range") && s.end() &&
            bind(Op::Current, iterator_type, range);
        return name == "MoveNext" && s.end({2}) && bind(Op::Move, iterator_type, integer);
    }
    if (!destination(span) || !span.end()) return false;
    if (name == "op_Implicit") return s.take({0, 1}) && destination(s, true) && s.end({0x1d, 0x13, 0}) &&
        bind(Op::FromArray, {}, ranges, {{Kind::RangeArray}});
    if (name == "get_Length") return s.end({0x20, 0, 8}) && bind(Op::Length, ranges, integer);
    if (name == "Slice") {
        auto one = s;
        if (one.take({0x20, 1}) && destination(one, true) && one.end({8})) {
            return bind(Op::Slice, ranges, ranges, {integer});
        }
        return s.take({0x20, 2}) && destination(s, true) && s.end({8, 8}) &&
               bind(Op::Slice, ranges, ranges, {integer, integer});
    }
    return false;
}

bool space(char16_t c) {
    return char_value(CharOp::IsWhiteSpace, c) != 0;
}

SplitRange trim(std::u16string_view input, SplitRange part, bool enabled) {
    if (enabled) {
        while (part.start < part.end && space(input[part.start])) ++part.start;
        while (part.start < part.end && space(input[part.end - 1])) --part.end;
    }
    return part;
}
}  // namespace

bool bind_span_split_dispose(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& t = module.tables;
    const auto method = token & 0xffffffu;
    const auto type = constraint & 0xffffffu;
    if (token >> 24 != 10 || !method || method > t.count(10) ||
        constraint >> 24 != 27 || !type || type > t.count(27)) return false;
    Shape owner(module, t.blob(t.get(27, type, 0)));
    const auto parent = t.get(10, method, 0);
    if (!iterator(owner, module, 3) || !owner.end() || (parent & 7) != 1 ||
        !runtime_type(module, parent >> 3, "IDisposable") ||
        t.string(t.get(10, method, 1)) != "Dispose" ||
        !Shape(module, t.blob(t.get(10, method, 2))).end({0x20, 0, 1})) return false;
    result = {{{}, {}, true}, iterator_type, token, Builtin::SpanSplit, static_cast<uint32_t>(Op::Dispose)};
    return true;
}

bool bind_span_split(const BindingRequest& request, Call& result) {
    if ((request.parent & 7) == 4) return !request.instantiated && !request.method_arity && member(request, result);
    const bool any = request.name == "SplitAny";
    if ((!any && request.name != "Split") || !memory_extensions_owner(request)) return false;
    auto s = request.shape;
    Op op = any ? Op::Any : Op::Sequence;
    Type separator = text;
    if (request.instantiated) {
        if (request.method_arity != 1 || request.method_argument_tag != 3 || !s.take({0x10, 1, 2}) ||
            !iterator(s, request.module, 0x1e) || !source(s, 0x1e)) return false;
        auto values = s;
        if (any && values.take({0x15, 0x12}) && values.runtime("SearchValues`1", "System.Buffers") &&
            values.end({1, 0x1e, 0})) {
            op = Op::Search;
            separator = {Kind::SearchChars};
        } else if (!any && s.end({0x1e, 0})) {
            op = Op::Unit;
            separator = integer;
        } else if (!source(s, 0x1e) || !s.end()) return false;
        result = {{iterator_type, {text, separator}, false}, {}, request.token, Builtin::SpanSplit,
                  static_cast<uint32_t>(op)};
        return true;
    }
    if (request.method_arity || request.method_argument_tag || !s.take({0, 4, 8}) ||
        !source(s, 3) || !destination(s)) return false;
    auto strings = s;
    if (!any && s.take({3})) {
        op = Op::Unit;
        separator = integer;
    } else if (any && source(strings, 0x0e)) {
        op = Op::Strings;
        separator = {Kind::ReadOnlyStringSpan};
    } else if (!source(s, 3)) return false;
    auto& tail = op == Op::Strings ? strings : s;
    if (!tail.take({0x11}) || !tail.runtime("StringSplitOptions") || !tail.end()) return false;
    result = {{integer, {text, ranges, separator, integer}, false}, {}, request.token, Builtin::SpanSplit,
              static_cast<uint32_t>(op)};
    return true;
}

uint32_t SplitRanges::create(int32_t count) {
    if (count < 0) throw StorageError{6, "System.OverflowException"};
    const auto n = static_cast<uint32_t>(count);
    constexpr uint32_t budget = 16u * 1024 * 1024;
    if (n > budget / 8 || 8 * n + 64 > budget - used_) throw StorageError{7, "range array limit"};
    arrays_.emplace_back(n);
    used_ += 8 * n + 64;
    return static_cast<uint32_t>(arrays_.size());
}

uint32_t SplitRanges::size(uint32_t id) const {
    if (!id) throw StorageError{6, "System.NullReferenceException"};
    if (id > arrays_.size()) throw StorageError{3, "invalid range array"};
    return static_cast<uint32_t>(arrays_[id - 1].size());
}

SplitRange SplitRanges::read(uint32_t id, uint32_t index) const {
    if (index >= size(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
    return arrays_[id - 1][index];
}

void SplitRanges::write(uint32_t id, uint32_t index, SplitRange value) {
    if (index >= size(id)) throw StorageError{6, "System.IndexOutOfRangeException"};
    arrays_[id - 1][index] = value;
}

uint32_t SplitRanges::add(SplitSource value) {
    if (sources_.size() >= 65536) throw StorageError{7, "split view limit"};
    sources_.push_back(value);
    return static_cast<uint32_t>(sources_.size());
}

const SplitSource& SplitRanges::get(uint32_t id) const {
    if (!id || id > sources_.size()) throw StorageError{3, "invalid split view"};
    return sources_[id - 1];
}

SplitRange split_next(const SplitSource& src, uint32_t& next, const Chars& chars, const StringPool& strings) {
    const auto input = chars.view(src.text.owner, src.text.index, src.text.count, strings);
    const auto& sep = src.separator;
    const auto start = next;
    size_t at = std::u16string_view::npos;
    size_t width = 1;
    if (src.op == Op::Unit) {
        at = input.find(static_cast<char16_t>(sep.owner), start);
    } else if (src.op == Op::Sequence) {
        width = sep.count;
        if (width) at = input.find(chars.view(sep.owner, sep.index, sep.count, strings), start);
    } else if (src.op == Op::Search) {
        // The factory accepts null here. MoveNext performs the actual search,
        // and an empty SearchValues set never denotes whitespace.
        if (!sep.owner) throw StorageError{6, "System.ArgumentNullException"};
        at = input.find_first_of(chars.array(sep.owner), start);
    } else if (!sep.count) {
        for (size_t i = start; i < input.size(); ++i) {
            if (space(input[i])) { at = i; break; }
        }
    } else if (src.op == Op::Any) {
        at = input.find_first_of(chars.view(sep.owner, sep.index, sep.count, strings), start);
    } else {
        const auto& list = strings.array(sep.owner);
        if (sep.index > list.size() || sep.count > list.size() - sep.index) {
            throw StorageError{3, "invalid string separator view"};
        }
        for (size_t i = start; i < input.size() && at == std::u16string_view::npos; ++i) {
            for (uint32_t j = 0; j < sep.count; ++j) {
                const auto id = list[sep.index + j];
                if (!id) continue;
                const auto& value = strings.text(id);
                if (!value.empty() && input.substr(i, value.size()) == value) {
                    at = i;
                    width = value.size();
                    break;
                }
            }
        }
    }
    if (at == std::u16string_view::npos) {
        next = UINT32_MAX;
        return {start, src.text.count};
    }
    next = static_cast<uint32_t>(at + width);
    return {start, static_cast<uint32_t>(at)};
}

uint32_t SplitRanges::split(SplitSource src, SplitView output, uint32_t options,
                            const Chars& chars, const StringPool& strings) {
    if (options > 3) throw StorageError{6, "System.ArgumentException"};
    const auto capacity = output.owner ? size(output.owner) : 0;
    if (output.index > capacity || output.count > capacity - output.index) {
        throw StorageError{3, "invalid range destination"};
    }
    if (!output.count) return 0;
    const auto input = chars.view(src.text.owner, src.text.index, src.text.count, strings);
    const bool remove = (options & 1) != 0;
    const bool strip = (options & 2) != 0;
    uint32_t count = 0, next = 0;
    // Reserve the last slot for the unsplit suffix. Empty entries before
    // that suffix are still skipped when RemoveEmptyEntries was requested.
    while (output.count > 1 && next != UINT32_MAX) {
        const auto start = next;
        const auto part = trim(input, split_next(src, next, chars, strings), strip);
        if (remove && part.start == part.end) continue;
        if (count == output.count - 1) {
            next = start;
            break;
        }
        write(output.owner, output.index + count++, part);
    }
    if (next != UINT32_MAX) {
        const auto part = trim(input, {next, src.text.count}, strip);
        if (!remove || part.start != part.end) write(output.owner, output.index + count++, part);
    }
    return count;
}

}  // namespace novaclr::vm::typed
