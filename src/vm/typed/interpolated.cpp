#include "vm/typed/interpolated.h"
#include "vm/typed/builder.h"
#include "vm/typed/span_bind.h"

#include <charconv>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr std::string_view handler = "DefaultInterpolatedStringHandler";
constexpr std::string_view compiler = "System.Runtime.CompilerServices";
constexpr Type integer{Kind::I32}, text{Kind::String}, provider = number_provider;
constexpr Type builder{Kind::Builder}, char_view{Kind::ReadOnlyCharSpan};
constexpr auto scalar_base = static_cast<uint32_t>(Interpolation::Scalar);

bool nested_handler(const Module& module, uint32_t rid) {
    const auto& tables = module.tables;
    if (rid == 0 || rid > tables.count(1)) return false;
    const auto parent = tables.get(1, rid, 0);
    return (parent & 3u) == 3 && (parent >> 2) && (parent >> 2) <= tables.count(1) &&
           tables.string(tables.get(1, rid, 1)) == "AppendInterpolatedStringHandler" &&
           tables.string(tables.get(1, rid, 2)).empty() &&
           runtime_type(module, parent >> 2, "StringBuilder", "System.Text");
}

bool write_handler(const BindingRequest& request, uint32_t rid) {
    const auto& tables = request.module.tables;
    if (!rid || rid > tables.count(1)) return false;
    const auto parent = tables.get(1, rid, 0);
    if ((parent & 3u) != 3 || !(parent >> 2) || (parent >> 2) > tables.count(1) ||
        tables.string(tables.get(1, rid, 1)) != "TryWriteInterpolatedStringHandler" ||
        !tables.string(tables.get(1, rid, 2)).empty()) return false;
    auto outer = request;
    outer.parent = ((parent >> 2) << 3) | 1;
    return memory_extensions_owner(outer);
}

bool format_provider(Shape& shape) {
    return shape.take({0x12}) && shape.runtime("IFormatProvider");
}

bool builder_type(Shape& shape) {
    return shape.take({0x12}) && shape.runtime("StringBuilder", "System.Text");
}

bool span(Shape& shape, bool writable) {
    return shape.take({0x15, 0x11}) && shape.runtime(writable ? "Span`1" : "ReadOnlySpan`1") &&
           shape.take({1, 3});
}

Type argument(uint8_t tag) {
    switch (tag) {
    case 10: case 11: return {Kind::I64};
    case 12: return {Kind::F32};
    case 13: return {Kind::F64};
    case 14: return text;
    default: return integer;
    }
}

}  // namespace

bool bind_interpolated(const BindingRequest& request, Call& result) {
    const auto name = request.name;
    const auto bind = [&](Type owner, Type output, std::vector<Type> args, Interpolation op) {
        result = {{output, std::move(args), owner.kind != Kind::Void}, owner, request.token,
                  Builtin::Interpolated, static_cast<uint32_t>(op)};
        return true;
    };
    if (!request.instantiated && name == "TryWrite" && memory_extensions_owner(request)) {
        for (uint8_t n = 3; n <= 4; ++n) {
            auto shape = request.shape;
            if (!shape.take({0, n, 2}) || !span(shape, true)) continue;
            std::vector<Type> args{{Kind::CharSpan}};
            if (n == 4) {
                if (!format_provider(shape)) continue;
                args.push_back(provider);
            }
            uint32_t ref = 0;
            if (!shape.take({0x10, 0x11}) || !shape.type_ref(ref) ||
                !write_handler(request, ref & 0xffffffu) || !shape.end({0x10, 8})) continue;
            args.push_back({Kind::WriteHandlerAddress});
            args.push_back({Kind::ByRef});
            return bind({}, integer, std::move(args), Interpolation::TryWrite);
        }
        return false;
    }
    if (!request.instantiated && name == "Create" && request.runtime_owner("String")) {
        for (uint8_t n = 2; n <= 3; ++n) {
            auto shape = request.shape;
            if (!shape.take({0, n, 0x0e}) || !format_provider(shape)) continue;
            std::vector<Type> args{provider};
            if (n == 3) {
                if (!span(shape, true)) continue;
                args.push_back({Kind::CharSpan});
            }
            if (!shape.take({0x10, 0x11}) || !shape.runtime(handler, compiler) || !shape.end()) continue;
            args.push_back({Kind::InterpolatedAddress});
            return bind({}, text, std::move(args), Interpolation::StringCreate);
        }
        return false;
    }
    if (!request.instantiated && (name == "Append" || name == "AppendLine") &&
        request.runtime_owner("StringBuilder", "System.Text")) {
        for (uint8_t n = 1; n <= 2; ++n) {
            auto shape = request.shape;
            if (!shape.take({0x20, n}) || !builder_type(shape)) continue;
            std::vector<Type> args;
            if (n == 2) {
                if (!format_provider(shape)) continue;
                args.push_back(provider);
            }
            uint32_t ref = 0;
            if (!shape.take({0x10, 0x11}) || !shape.type_ref(ref) ||
                !nested_handler(request.module, ref & 0xffffffu) || !shape.end()) continue;
            args.push_back({Kind::AppendHandlerAddress});
            return bind(builder, builder, std::move(args),
                        name == "Append" ? Interpolation::EndAppend : Interpolation::EndLine);
        }
        return false;
    }
    const bool nested = (request.parent & 7u) == 1 && nested_handler(request.module, request.parent >> 3);
    const bool writing = (request.parent & 7u) == 1 && write_handler(request, request.parent >> 3);
    if (!nested && !writing && !request.runtime_owner(handler, compiler)) return false;
    const Type owner{writing ? Kind::WriteHandler : nested ? Kind::AppendHandler : Kind::Interpolated};
    const Type output = writing ? integer : Type{};
    const uint8_t result_tag = writing ? 2 : 1;
    if (request.instantiated) {
        const auto tag = request.method_argument_tag;
        if (name != "AppendFormatted" || request.method_arity != 1 || tag < 2 || tag > 14) return false;
        for (uint8_t count = 1; count <= 3; ++count) {
            auto shape = request.shape;
            if (!shape.take({0x30, 1, count, result_tag, 0x1e, 0})) continue;
            std::vector<Type> args{argument(tag)};
            if (count == 3) {
                if (!shape.end({8, 14})) continue;
                args.push_back(integer);
                args.push_back(text);
            } else if (count == 2) {
                if (shape.end({8})) args.push_back(integer);
                else if (shape.end({14})) args.push_back(text);
                else continue;
            } else if (!shape.end()) continue;
            return bind(owner, output, std::move(args), static_cast<Interpolation>(scalar_base + tag));
        }
        return false;
    }
    auto shape = request.shape;
    if (writing && name == ".ctor") {
        for (uint8_t n = 4; n <= 5; ++n) {
            auto ctor = request.shape;
            if (!ctor.take({0x20, n, 1, 8, 8}) || !span(ctor, true)) continue;
            std::vector<Type> args{integer, integer, {Kind::CharSpan}};
            if (n == 5) {
                if (!format_provider(ctor)) continue;
                args.push_back(provider);
            }
            if (!ctor.end({0x10, 2})) continue;
            args.push_back({Kind::ByRef, 2});
            return bind(owner, {}, std::move(args), Interpolation::Create);
        }
    } else if (name == ".ctor") {
        for (uint8_t n = 2; n <= 4; ++n) {
            auto ctor = request.shape;
            if (!ctor.take({0x20, n, 1, 8, 8})) continue;
            std::vector<Type> args{integer, integer};
            if (nested) {
                if (n < 3 || !builder_type(ctor)) continue;
                args.push_back(builder);
            }
            if (n > args.size()) {
                if (!format_provider(ctor)) continue;
                args.push_back(provider);
            }
            if (n > args.size()) {
                if (!span(ctor, true)) continue;
                args.push_back({Kind::CharSpan});
            }
            if (ctor.end()) return bind(owner, {}, std::move(args), Interpolation::Create);
        }
    } else if (name == "AppendLiteral" && shape.end({0x20, 1, result_tag, 14})) {
        return bind(owner, output, {text}, Interpolation::AppendLiteral);
    } else if (name == "AppendFormatted") {
        for (uint8_t n = 1; n <= 3; n += 2) {
            auto item = request.shape;
            if (!item.take({0x20, n, result_tag})) continue;
            auto span_shape = item;
            const bool is_span = span(span_shape, false);
            const auto op = is_span ? Interpolation::AppendSpan : Interpolation::AppendText;
            const Type param = is_span ? char_view : text;
            if (n == 1 && (is_span ? span_shape.end() : item.end({14}))) return bind(owner, output, {param}, op);
            if (n == 3 && (is_span ? span_shape.end({8, 14}) : item.end({14, 8, 14}) || item.end({28, 8, 14}))) {
                return bind(owner, output, {param, integer, text}, op);
            }
        }
    } else if (!nested && !writing && name == "get_Text" && shape.take({0x20, 0}) &&
               span(shape, false) && shape.end()) {
        return bind(owner, char_view, {}, Interpolation::Text);
    } else if (!nested && !writing && name == "Clear" && shape.end({0x20, 0, 1})) {
        return bind(owner, {}, {}, Interpolation::Clear);
    } else if (!nested && !writing && (name == "ToString" || name == "ToStringAndClear") &&
               shape.end({0x20, 0, 14})) {
        return bind(owner, text, {}, name == "ToString" ? Interpolation::Snapshot : Interpolation::Finish);
    }
    return false;
}

bool bind_constrained_interpolated(const Module& module, uint32_t token, uint32_t constraint, Call& result) {
    const auto& tables = module.tables;
    const auto type = constraint & 0xffffffu;
    const auto rid = token & 0xffffffu;
    if (constraint >> 24 != 1 || !type || type > tables.count(1) ||
        !runtime_type(module, type, handler, compiler) || token >> 24 != 10 ||
        !rid || rid > tables.count(10)) return false;
    const auto parent = tables.get(10, rid, 0);
    if ((parent & 7u) != 1 || !runtime_type(module, parent >> 3, "Object") ||
        tables.string(tables.get(10, rid, 1)) != "ToString" ||
        !Shape(module, tables.blob(tables.get(10, rid, 2))).end({0x20, 0, 14})) return false;
    result = {{text, {}, true}, {Kind::Interpolated}, token, Builtin::Interpolated,
              static_cast<uint32_t>(Interpolation::Snapshot)};
    return true;
}

std::u16string interpolation_scalar(uint32_t id, Number number, std::u16string_view format) {
    const auto tag = static_cast<uint8_t>(id - scalar_base);
    if (tag < 2 || tag > 13 || number.kind != argument(tag).kind) {
        throw StorageError{3, "invalid interpolation argument"};
    }
    if (format.empty() || tag <= 3 || format == u"G" || format == u"g") return builder_scalar(tag, number.bits);
    const auto code = format.front();
    const bool decimal = code == u'D' || code == u'd';
    const bool binary = code == u'B' || code == u'b';
    const bool hex = code == u'X' || code == u'x';
    if (!decimal && !binary && !hex) {
        throw StorageError{5, "unsupported interpolation format"};
    }
    if (tag > 11) throw StorageError{6, "System.FormatException"};
    std::size_t width = 0;
    for (const auto digit : format.substr(1)) {
        if (digit < u'0' || digit > u'9') throw StorageError{5, "custom interpolation format"};
        width = width * 10 + (digit - u'0');
        if (width > 0x800000u) throw StorageError{7, "interpolation width limit"};
    }
    std::u16string output;
    if (decimal) {
        output = builder_scalar(tag, number.bits);
    } else {
        const auto bits = 8u << ((tag - 4u) / 2u);
        const auto mask = UINT64_MAX >> (64 - bits);
        char data[64];
        const auto r = std::to_chars(data, data + sizeof data, number.bits & mask, binary ? 2 : 16);
        for (auto p = data; p != r.ptr; ++p) {
            output += static_cast<char16_t>(code == u'X' && *p >= 'a' ? *p - 32 : *p);
        }
    }
    const std::size_t sign = output.front() == u'-' ? 1 : 0;
    if (width > output.size() - sign) output.insert(sign, width - (output.size() - sign), u'0');
    return output;
}

}  // namespace novaclr::vm::typed
