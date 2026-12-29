#include "vm/typed/composite.h"
#include "vm/typed/interpolated.h"
#include "vm/typed/span_bind.h"

#include <algorithm>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr Type text{Kind::String}, integer{Kind::I32}, provider{Kind::Null};
constexpr Type parsed{Kind::CompositeFormat}, builder{Kind::Builder};
constexpr Type captured{Kind::Formattable}, objects{Kind::ObjectArray};

bool composite_ref(Shape& shape) {
    return shape.take({0x12}) && shape.runtime("CompositeFormat", "System.Text");
}

bool format_provider(Shape& shape) {
    return shape.take({0x12}) && shape.runtime("IFormatProvider");
}

bool read_only_objects(Shape& shape) {
    return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") && shape.end({1, 0x1c});
}

[[noreturn]] void invalid() {
    throw StorageError{6, "System.FormatException"};
}

[[noreturn]] void exhausted() {
    throw StorageError{7, "composite format budget exhausted"};
}

uint32_t digits(std::u16string_view input, std::size_t& pos) {
    const auto start = pos;
    uint32_t number = 0;
    while (pos < input.size() && input[pos] >= u'0' && input[pos] <= u'9') {
        number = number * 10u + static_cast<uint32_t>(input[pos++] - u'0');
    }
    if (pos == start) invalid();
    if (number > INT32_MAX) throw StorageError{5, "overflowing composite format index or alignment"};
    return number;
}

CompositeItem hole(std::u16string_view input, std::size_t& pos) {
    const auto skip_spaces = [&]() {
        while (pos < input.size() && input[pos] == u' ') ++pos;
    };
    CompositeItem result;
    result.index = digits(input, pos);
    skip_spaces();
    if (pos < input.size() && input[pos] == u',') {
        ++pos;
        skip_spaces();
        const bool left = pos < input.size() && input[pos] == u'-';
        if (left) ++pos;
        result.alignment = static_cast<int32_t>(digits(input, pos));
        if (left) result.alignment = -result.alignment;
        skip_spaces();
    }
    if (pos < input.size() && input[pos] == u':') {
        const auto start = ++pos;
        while (pos < input.size() && input[pos] != u'}') {
            if (input[pos++] == u'{') invalid();
        }
        result.text.assign(input.substr(start, pos - start));
    }
    if (pos == input.size() || input[pos++] != u'}') invalid();
    return result;
}

}  // namespace

std::vector<uint32_t> format_overrides(const Module& module, uint32_t type) {
    const auto rid = type & 0xffffffu;
    const auto& tables = module.tables;
    const auto end = rid == tables.count(2) ? tables.count(6) + 1 : tables.get(2, rid + 1, 5);
    std::vector<uint32_t> methods;
    for (auto row = tables.get(2, rid, 5); row < end; ++row) {
        const auto token = 0x06000000u | row;
        if (format_slot(module, token) != FormatSlot::None) methods.push_back(token);
    }
    return methods;
}

bool bind_composite(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    const auto bind = [&](Type owner, Type output, std::vector<Type> args, CompositeOp op) {
        result = {{output, std::move(args), owner.kind != Kind::Void}, owner, request.token,
                  Builtin::Composite, static_cast<uint32_t>(op)};
        return true;
    };
    if (!request.instantiated && name == ".ctor" &&
        (request.runtime_owner("FormattableString") || request.runtime_owner("StringComparer")) &&
        request.shape.end({0x20, 0, 1})) {
        const Type owner{Kind::Object, 0x01000000u | (request.parent >> 3)};
        result = {{{}, {}, true}, owner, request.token, Builtin::ObjectCtor};
        return true;
    }
    if (!request.instantiated && name == "Format" && request.runtime_owner("ICustomFormatter")) {
        auto shape = request.shape;
        if (!shape.take({0x20, 3, 14, 14, 0x1c}) || !format_provider(shape) || !shape.end()) return false;
        return bind({Kind::Object}, text, {text, {Kind::Object}, {Kind::InvariantCulture}}, CompositeOp::Custom);
    }
    if (!request.instantiated && name == "GetFormat" &&
        (request.runtime_owner("IFormatProvider") || request.runtime_owner("CultureInfo", "System.Globalization"))) {
        auto shape = request.shape;
        if (!shape.take({0x20, 1, 0x1c, 0x12}) || !shape.runtime("Type") || !shape.end()) return false;
        // Of the projected runtime type handles, only DateTimeFormatInfo
        // can currently name a non-null format object.
        return bind({Kind::InvariantCulture}, {Kind::DateFormatInfo}, {{Kind::RuntimeType}}, CompositeOp::GetFormat);
    }
    if (!request.instantiated && name == "ToString" && request.runtime_owner("IFormattable")) {
        auto shape = request.shape;
        if (!shape.take({0x20, 2, 14, 14}) || !format_provider(shape) || !shape.end()) return false;
        return bind({Kind::Object}, text, {text, {Kind::InvariantCulture}}, CompositeOp::FormatScalar);
    }
    if (!request.instantiated && name == "TryFormat" &&
        (request.runtime_owner("ISpanFormattable") || request.runtime_owner("IUtf8SpanFormattable"))) {
        const bool utf8 = request.runtime_owner("IUtf8SpanFormattable");
        const uint8_t element = utf8 ? 5 : 3;
        auto shape = request.shape;
        if (!shape.take({0x20, 4, 2, 0x15, 0x11}) || !shape.runtime("Span`1") ||
            !shape.take({1, element, 0x10, 8, 0x15, 0x11}) || !shape.runtime("ReadOnlySpan`1") ||
            !shape.take({1, 3}) || !format_provider(shape) || !shape.end()) return false;
        return bind({Kind::Object}, integer, {{utf8 ? Kind::ByteSpan : Kind::CharSpan}, {Kind::ByRef},
                                             {Kind::ReadOnlyCharSpan}, {Kind::InvariantCulture}},
                    utf8 ? CompositeOp::TryFormatBytes : CompositeOp::TryFormatChars);
    }
    if (!request.instantiated && name == "Create" &&
        request.runtime_owner("FormattableStringFactory", "System.Runtime.CompilerServices")) {
        auto shape = request.shape;
        if (shape.take({0, 2, 0x12}) && shape.runtime("FormattableString") && shape.end({14, 0x1d, 0x1c})) {
            return bind({}, captured, {text, objects}, CompositeOp::Capture);
        }
        return false;
    }
    if (!request.instantiated && request.runtime_owner("FormattableString")) {
        auto shape = request.shape;
        if (name == "get_Format" && shape.end({0x20, 0, 14})) {
            return bind(captured, text, {}, CompositeOp::CapturedFormat);
        }
        if (name == "get_ArgumentCount" && shape.end({0x20, 0, 8})) {
            return bind(captured, integer, {}, CompositeOp::ArgumentCount);
        }
        if (name == "GetArgument" && shape.end({0x20, 1, 0x1c, 8})) {
            return bind(captured, {Kind::Object}, {integer}, CompositeOp::Argument);
        }
        if (name == "GetArguments" && shape.end({0x20, 0, 0x1d, 0x1c})) {
            return bind(captured, objects, {}, CompositeOp::Arguments);
        }
        if ((name == "Invariant" || name == "CurrentCulture") && shape.take({0, 1, 14, 0x12}) &&
            shape.runtime("FormattableString") && shape.end()) {
            return bind({}, text, {captured}, CompositeOp::RenderStatic);
        }
        if (name == "ToString" && shape.end({0x20, 0, 14})) {
            return bind(captured, text, {}, CompositeOp::Render);
        }
        if (name == "ToString" && shape.take({0x20, 1, 14}) && format_provider(shape) && shape.end()) {
            return bind(captured, text, {{Kind::InvariantCulture}}, CompositeOp::Render);
        }
        return false;
    }
    if (!request.instantiated && request.runtime_owner("CompositeFormat", "System.Text")) {
        auto shape = request.shape;
        if (name == "Parse" && shape.take({0, 1}) && composite_ref(shape) && shape.end({14})) {
            return bind({}, parsed, {text}, CompositeOp::Parse);
        }
        if (name == "get_Format" && shape.end({0x20, 0, 14})) {
            return bind(parsed, text, {}, CompositeOp::FormatProperty);
        }
        if (name == "get_MinimumArgumentCount" && shape.end({0x20, 0, 8})) {
            return bind(parsed, integer, {}, CompositeOp::Minimum);
        }
        return false;
    }
    const bool append = name == "AppendFormat" && request.runtime_owner("StringBuilder", "System.Text");
    const bool write = name == "TryWrite" && memory_extensions_owner(request);
    const bool format = name == "Format" && request.runtime_owner("String");
    if (!append && !write && !format) return false;
    const auto arity = request.method_arity;
    if (arity > 3 || request.instantiated != (arity != 0) ||
        (arity && request.method_argument_tag != 8)) return false;
    const Type output = append ? builder : write ? integer : text;
    const Type owner = append ? builder : Type{};
    const auto cc = static_cast<uint8_t>((append ? 0x20 : 0) | (arity ? 0x10 : 0));
    for (uint8_t count = 2; count <= 7; ++count) {
        auto shape = request.shape;
        if (!shape.take({cc}) || (arity && !shape.take({static_cast<uint8_t>(arity)})) ||
            !shape.take({count})) continue;
        if (append) {
            if (!shape.take({0x12}) || !shape.runtime("StringBuilder", "System.Text")) continue;
        } else if (!shape.take({static_cast<uint8_t>(write ? 2 : 14)})) continue;
        std::vector<Type> args;
        if (write) {
            if (!shape.take({0x15, 0x11}) || !shape.runtime("Span`1") || !shape.take({1, 3})) continue;
            args.push_back({Kind::CharSpan});
        }
        if (count > 2) {
            if (!format_provider(shape)) continue;
            args.push_back(provider);
        }
        auto raw = shape;
        if (!write && !arity && (count == 2 || count == 3) && raw.take({14}) && read_only_objects(raw)) {
            args.push_back(text);
            args.push_back({Kind::ReadOnlyObjectSpan});
            return bind(owner, output, std::move(args), append ? CompositeOp::RawAppend : CompositeOp::RawFormat);
        }
        if (count != (write ? 4u : 2u) + (arity ? arity : 1u) || !composite_ref(shape)) continue;
        args.push_back(parsed);
        if (write) {
            if (!shape.take({0x10, 8})) continue;
            args.push_back({Kind::ByRef});
        }
        if (arity) {
            for (uint8_t i = 0; i < arity; ++i) {
                if (!shape.take({0x1e, i})) return false;
                args.push_back(integer);
            }
            if (!shape.end()) return false;
        } else if (shape.end({0x1d, 0x1c})) {
            args.push_back({Kind::ObjectArray});
        } else if (read_only_objects(shape)) {
            args.push_back({Kind::ReadOnlyObjectSpan});
        } else {
            return false;
        }
        return bind(owner, output, std::move(args),
                    write ? CompositeOp::Write : append ? CompositeOp::Append : CompositeOp::Format);
    }
    return false;
}

CompositePattern Composites::parse(uint32_t source, const StringPool& pool) {
    if (!source) throw StorageError{6, "System.ArgumentNullException"};
    const std::u16string_view input = pool.text(source);
    CompositePattern pattern;
    pattern.source = source;
    CompositeItem literal;
    const auto flush = [&]() {
        if (literal.text.empty()) return;
        pattern.literal_length += static_cast<uint32_t>(literal.text.size());
        pattern.items.push_back(std::move(literal));
        literal = {};
    };
    for (std::size_t pos = 0; pos < input.size();) {
        const auto c = input[pos++];
        if (c != u'{' && c != u'}') {
            literal.text.push_back(c);
            continue;
        }
        if (pos < input.size() && input[pos] == c) {
            literal.text.push_back(c);
            ++pos;
            continue;
        }
        if (c != u'{') invalid();
        flush();
        if (pattern.items.size() >= 65536) exhausted();
        auto item = hole(input, pos);
        if (item.index != INT32_MAX) pattern.minimum = std::max(pattern.minimum, item.index + 1);
        pattern.items.push_back(std::move(item));
    }
    flush();
    return pattern;
}

uint32_t Composites::create(uint32_t source, const StringPool& pool) {
    return store(parse(source, pool), pool);
}

uint32_t Composites::store(CompositePattern pattern, const StringPool& pool) {
    const auto charge = sizeof(CompositePattern) + pattern.items.capacity() * sizeof(CompositeItem) +
                        pool.text(pattern.source).size() * sizeof(char16_t);
    if (charge > remaining_ || patterns_.size() >= 65536) exhausted();
    patterns_.push_back(std::move(pattern));
    remaining_ -= charge;
    return static_cast<uint32_t>(patterns_.size());
}

const CompositePattern& Composites::get(uint32_t handle) const {
    if (!handle) throw StorageError{6, "System.ArgumentNullException"};
    if (handle > patterns_.size()) throw StorageError{3, "invalid composite format handle"};
    return patterns_[handle - 1];
}

std::u16string Composites::format(Number item, std::u16string_view format, const StringPool& pool) {
    if (item.kind == Kind::Null) return {};
    if (item.kind == Kind::String) {
        return item.bits ? pool.text(static_cast<uint32_t>(item.bits)) : std::u16string{};
    }
    uint32_t tag = 0;
    switch (item.kind) {
    case Kind::Boolean: tag = 2; break;
    case Kind::Character: tag = 3; break;
    case Kind::I8: tag = 4; break;
    case Kind::U8: tag = 5; break;
    case Kind::I16: tag = 6; break;
    case Kind::U16: tag = 7; break;
    case Kind::I32: tag = 8; break;
    case Kind::U32: tag = 9; break;
    default: throw StorageError{5, "unsupported composite argument"};
    }
    item.kind = Kind::I32;
    return interpolation_scalar(static_cast<uint32_t>(Interpolation::Scalar) + tag, item, format);
}

}  // namespace novaclr::vm::typed
