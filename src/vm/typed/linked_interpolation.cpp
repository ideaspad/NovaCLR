#include "vm/typed/linked_interpolation.h"
#include "vm/typed/integer_try_format.h"
#include "vm/typed/enum_bind.h"
#include "vm/typed/linked_resource.h"

#include "metadata/field_data.h"
#include "metadata/user_string.h"
#include "vm/typed/linked_span.h"

#include <array>
#include <cstring>
#include <limits>
#include <utility>

namespace novaclr::vm::typed {
namespace {

// This projection uses the private layout and closed Span<Char> member
// references of a single implementation image. Tokens below are relative
// to that image only. A caller MemberRef is always resolved through the
// registry first, including the forwarded owner and complete signature.
bool known_image(const Image& image) {
    constexpr std::string_view digest = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr auto hex = "0123456789abcdef";
    size_t i = 0;
    for (const auto value : image.sha256)
        if (digest[i++] != hex[value >> 4] || digest[i++] != hex[value & 15]) return false;
    return i == digest.size();
}

constexpr std::string_view handler = "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler";
constexpr uint32_t create = 0x060009b1, create_buffer = 0x060009b2;
constexpr uint32_t snapshot = 0x060082b7, finish = 0x060082b8, clear = 0x060082b9, text = 0x060082ba;
constexpr uint32_t string_ctor = 0x060009ae, unsafe_add = 0x06008364;
constexpr uint32_t span_slice = 0x06001e8c, implicit_read_only = 0x06001e89;
constexpr uint32_t span_ctor = 0x06001e78, read_only_ctor = 0x06001cd8;
constexpr uint32_t rented = 0x040016a4, chars = 0x040016a5, position_field = 0x040016a6;
constexpr uint32_t span_ref = 0x0a000823, span_len = 0x0a000950;
constexpr uint32_t read_only_ref = 0x0a00081d, read_only_len = 0x0a00081e;

uint32_t root(const Call& binding, uint32_t resolved = 0) {
    if (binding.builtin != Builtin::Interpolated) return 0;
    if (binding.id == static_cast<uint32_t>(Interpolation::StringCreate))
        return binding.signature.parameters.size() == 3 ? create_buffer : create;
    if (binding.id == static_cast<uint32_t>(Interpolation::TryWrite))
        return binding.signature.parameters.size() == 4 ? 0x06001a18 : 0x06001a17;
    const auto tag = binding.id - static_cast<uint32_t>(Interpolation::Scalar);
    const bool primitive = tag >= 2 && tag <= 11;
    if (binding.owner.kind == Kind::WriteHandler) {
        const auto& params = binding.signature.parameters;
        if (binding.id == static_cast<uint32_t>(Interpolation::Create))
            return params.size() == 5 ? 0x06001a96 : 0x06001a95;
        if (binding.id == static_cast<uint32_t>(Interpolation::AppendLiteral)) return 0x06001a97;
        if (binding.id == static_cast<uint32_t>(Interpolation::AppendSpan))
            return params.size() == 1 ? 0x06001a9c : 0x06001a9d;
        if (binding.id == static_cast<uint32_t>(Interpolation::AppendText)) {
            if (params.size() == 1) return 0x06001a9e;
            // The existing binder admits only String/null for either the
            // String or Object parameter. Preserve the actual resolved
            // overload, whose complete MemberRef signature was checked.
            return resolved == 0x06001aa0 ? 0x06001aa0 : 0x06001a9f;
        }
        if (primitive || tag == 14u) {
            if (params.size() == 1) return 0x06001a98;
            if (params.size() == 2) return params.back().kind == Kind::String ? 0x06001a99 : 0x06001a9a;
            if (params.size() == 3) return 0x06001a9b;
        }
        return 0;
    }
    if (binding.owner != Type{Kind::Interpolated}) return 0;
    if (binding.id == static_cast<uint32_t>(Interpolation::Create)) {
        switch (binding.signature.parameters.size()) {
        case 2: return 0x060082b3;
        case 3: return 0x060082b4;
        case 4: return 0x060082b5;
        default: return 0;
        }
    }
    if (primitive || tag == 14u) {
        const auto& params = binding.signature.parameters;
        if (params.size() == 1) return 0x060082bc;
        if (params.size() == 2) return params.back().kind == Kind::String ? 0x060082bd : 0x060082be;
        if (params.size() == 3) return 0x060082bf;
    }
    switch (static_cast<Interpolation>(binding.id)) {
    case Interpolation::AppendLiteral: return 0x060082bb;
    case Interpolation::AppendText:
        if (binding.signature.parameters.size() == 1) return 0x060082c2;
        return resolved == 0x060082c5 ? 0x060082c5 : 0x060082c4;
    case Interpolation::AppendSpan: return binding.signature.parameters.size() == 1 ? 0x060082c0 : 0x060082c1;
    case Interpolation::Finish: return finish;
    case Interpolation::Snapshot: return snapshot;
    case Interpolation::Clear: return clear;
    case Interpolation::Text: return text;
    default: return 0;
    }
}

void check(bool condition, const char* message) {
    if (!condition) throw metadata::ParseError{5, 0, message};
}

const Method& definition(const Image& image, uint32_t token) {
    const auto row = token & 0xffffffu;
    check((token >> 24) == 6 && row && row <= image.methods.size(), "invalid interpolation MethodDef");
    const auto& target = image.methods[row - 1];
    check(target.token == token, "interpolation MethodDef mismatch");
    return target;
}

// The only projections with no body are string allocation (InternalCall)
// and checked, element-scaled byref arithmetic (Unsafe.Add intrinsic).
bool service(uint32_t target) {
    return target == string_ctor || target == unsafe_add;
}

uint32_t callee(uint32_t caller, uint32_t member) {
    if (caller == create || caller == create_buffer)
        return member == finish ? finish : 0;
    if (caller == finish || caller == snapshot) {
        if (member == text || member == string_ctor || (caller == finish && member == clear)) return member;
    } else if (caller == text) {
        if (member == 0x0a00000c) return span_slice;
        if (member == 0x0a00000b) return implicit_read_only;
    } else if (caller == span_slice) {
        if (member == 0x2b0004b3) return unsafe_add;
        if (member == 0x0a000764) return span_ctor;
    } else if (caller == implicit_read_only && member == 0x0a000819) return read_only_ctor;
    if (caller == clear && member == 0x0a0001f1) return 0x060039d8;
    if (caller == clear && member == 0x0a0001f3) return 0x06003a17;
    // The caller proves position <= length before entry to Slice.
    return 0;
}

enum class Tag { Void, Number, Handler, Span, ReadOnly, Reference, Constructed, String, Object };

struct Cell {
    Tag tag = Tag::Void;
    uint64_t value = 0;
    uint32_t count = 0;
};
using Args = std::array<Cell, 4>;

}  // namespace

bool LinkedInterpolation::candidate(const Call& binding) {
    return enum_format_member(binding) || enum_constrained_format(binding) || root(binding) != 0;
}

LinkedInterpolation::LinkedInterpolation(const Module& core, const Method& entry, const Call& binding)
    : image_(core.image), entry_(entry) {
    if (enum_format_member(binding) || enum_constrained_format(binding) ||
        (binding.builtin == Builtin::StringToString && entry.token == 0x06000501)) {
        // The registry resolved the exact forwarded MemberRef and any override.
        // Verify the exact entry MethodDef on the pinned CoreLib image.
        const bool valid_root =
            (entry.token == 0x06000501 && entry.name == "ToString" && entry.flags == 0xc6 && entry.parameter_count == 0) ||
            (entry.token == 0x06000502 && entry.name == "ToString" && entry.flags == 0x86 && entry.parameter_count == 1) ||
            (entry.token == 0x06000503 && entry.name == "ToString" && entry.flags == 0x1e6 && entry.parameter_count == 1) ||
            (entry.token == 0x06000504 && entry.name == "ToString" && entry.flags == 0x1e6 && entry.parameter_count == 2) ||
            (entry.token == 0x0600050b && entry.name == "Format" && entry.flags == 0x96 && entry.parameter_count == 3);
        check(sizeof(uintptr_t) == 8 && known_image(image_) && entry.type == "System.Enum" && valid_root,
              "unsupported enum formatter");
        prepare_numeric(core, entry);
        return;
    }
    if (integer_try_format::candidate(binding)) {
        const bool returns_text = integer_try_format::text(binding);
        check(known_image(image_) && entry.name == (returns_text ? "ToString" : "TryFormat") &&
              entry.parameter_count == binding.signature.parameters.size() &&
              (entry.flags & 0x17u) == 6u, "unsupported integer formatter");
        auto& tags = methods_[entry.token].storage;
        tags = {2u, scalar_member_tag(binding)};
        bytes_ += tags.size();
        prepare_numeric(core, entry);
        return;
    }
    writing_ = binding.owner.kind == Kind::WriteHandler ||
               binding.id == static_cast<uint32_t>(Interpolation::TryWrite);
    const bool owner = writing_ ? entry.type == "System.MemoryExtensions" ||
                                  entry.type == "System.MemoryExtensions+TryWriteInterpolatedStringHandler"
                                : entry.type == handler || entry.type == "System.String";
    check(known_image(image_) && root(binding, entry.token) == entry.token &&
          entry.parameter_count == binding.signature.parameters.size() &&
          owner && (entry.flags & 7u) == 6u &&
          ((entry.flags & 0x10u) == 0) == binding.signature.instance,
          "unsupported interpolation implementation");
    numeric_ = entry.token >= 0x060082bb && entry.token <= 0x060082c5;
    const auto element = binding.id - static_cast<uint32_t>(Interpolation::Scalar);
    if ((element >= 2 && element <= 11) || element == 14) {
        // Retain the exact MethodSpec. Boolean, Char and the smaller integers
        // share the I4 stack representation and use different interface slots.
        auto& tags = methods_[entry.token].storage;
        tags.resize(entry.parameter_count + 1, 8u);
        tags[0] = writing_ ? 2u : 1u;
        tags[1] = static_cast<uint8_t>(element);
        if (binding.signature.parameters.back().kind == Kind::String) tags.back() = 14;
        bytes_ += tags.size();
    }
    if (numeric_ || writing_ || binding.id == static_cast<uint32_t>(Interpolation::Create))
        prepare_numeric(core, entry);
    else prepare(core, entry);
    if (writing_ && ((entry.token >= 0x06001a98 && entry.token <= 0x06001a9b) ||
                     entry.token == 0x06001a9f || entry.token == 0x06001aa0)) {
        // The four generic writer bodies share one type argument through
        // each alignment and format wrapper. Preserve this on the closed
        // Function because all supported arguments use the same MethodDef.
        const auto argument = entry.token == 0x06001aa0 ? Type{Kind::Object} : binding.signature.parameters.front();
        for (auto& method : methods_) {
            if (method.first >= 0x06001a98 && method.first <= 0x06001a9b) {
                method.second.method_arguments.push_back(argument);
                bytes_ += sizeof(Type);
            }
        }
    }
}

void LinkedInterpolation::prepare(const Module& core, const Method& target) {
    if (methods_.count(target.token)) return;
    const auto& tables = core.tables;
    const auto row = target.token & 0xffffffu;
    const auto blob = tables.blob(tables.get(6, row, 4));
    check(tables.get(6, row, 0) == target.rva && tables.get(6, row, 1) == target.impl_flags &&
          tables.get(6, row, 2) == target.flags && tables.string(tables.get(6, row, 3)) == target.name &&
          blob.offset == target.signature_offset && blob.size == target.signature_size,
          "inconsistent interpolation method");
    if (target.token == string_ctor) {
        check(target.type == "System.String" && target.name == ".ctor" && !target.il_size &&
              (target.impl_flags & 0x1000u), "invalid string allocation boundary");
        return;
    }
    if (target.token == unsafe_add) {
        check(target.type == "System.Runtime.CompilerServices.Unsafe" && target.name == "Add" &&
              target.parameter_count == 2, "invalid span offset intrinsic");
        return;
    }
    if (target.token == span_slice || target.token == span_ctor || target.token == read_only_ctor) {
        LinkedSignature shape;
        check(linked_span_signature(core, target, shape), "invalid interpolation span shape");
    }
    check(!target.has_sections && target.max_stack <= 8 && target.local_count <= 1 &&
          target.il_size && target.il_size <= 64, "unsupported interpolation body");
    auto& fn = methods_[target.token];
    fn.method = &target;
    fn.origin = &image_;
    fn.owner = core.owners.at(target.token);
    decode(core, fn);
    bytes_ += target.il_size;
    for (const auto& ins : fn.code) {
        check(!ins.tail && !ins.constraint && !ins.is_volatile && !ins.read_only && !ins.alignment,
              "unsupported interpolation prefix");
        if (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) continue;
        const auto next = callee(target.token, ins.operand);
        if (!next) {
            check(target.token == span_slice && ins.operand == 0x0600244a, "unknown interpolation edge");
            continue;
        }
        if (target.token == clear) prepare_numeric(core, definition(image_, next));
        else prepare(core, definition(image_, next));
    }
}

struct LinkedInterpolation::Run {
    const LinkedInterpolation& graph;
    std::u16string_view backing;
    uint32_t position;
    StringPool& strings;
    uint64_t& fuel;
    Observer observer;
    Cell view;
    NumberStatics& statics;
    Cell pooled{Tag::Object};
    bool cleared = false;

    [[noreturn]] void fail(const Method& method, uint32_t il, int32_t status, const char* reason) const {
        throw ir::Error{status, method.token, il, reason, &graph.image_};
    }

    Cell run(const Method& method, const Args& args, uint32_t depth) {
        if (!depth) fail(method, 0, 7, "interpolation depth limit");
        const auto& body = graph.methods_.at(method.token);
        Cell local, constructed;
        std::array<Cell, 8> stack{};
        size_t top = 0;
        size_t pc = 0;
        while (pc < body.code.size()) {
            const auto& ins = body.code.at(pc++);
            if (!fuel) fail(method, ins.il, 7, "interpolation instruction budget");
            --fuel;
            const auto require = [&](bool valid) {
                if (!valid) fail(method, ins.il, 3, "invalid interpolation frame");
            };
            const auto push = [&](Cell value) {
                require(top < method.max_stack && top < stack.size());
                stack[top++] = value;
            };
            const auto pop = [&]() {
                require(top != 0);
                return stack[--top];
            };
            const auto number = [&]() {
                const auto value = pop();
                require(value.tag == Tag::Number);
                return value.value;
            };
            const auto member = ins.operand;
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f:
                // ldarga only addresses the immutable Span argument of op_Implicit.
                require(member < args.size() && args[member].tag != Tag::Void);
                push(args[member]);
                break;
            case 0x06: require(local.tag != Tag::Void); push(local); break;
            case 0x0a: local = pop(); break;
            case 0x14: push({Tag::Object}); break;
            case 0x16: push({Tag::Number}); break;
            case 0x2c: {
                const auto condition = pop();
                require(condition.tag == Tag::Object);
                if (!condition.value) pc = ins.target;
                break;
            }
            case 0x36: {
                const auto right = number();
                if (number() <= right) pc = ins.target;
                break;
            }
            case 0x58: {
                const auto right = number();
                const auto left = number();
                push({Tag::Number, left + right});
                break;
            }
            case 0x6e: case 0xe0: push({Tag::Number, static_cast<uint32_t>(number())}); break;
            case 0x7b: case 0x7c: {
                const auto owner = pop();
                if (owner.tag == Tag::Handler) {
                    if (member == chars && ins.op == 0x7c) push(view);
                    else if (member == position_field && ins.op == 0x7b) push({Tag::Number, position});
                    else if (member == rented && ins.op == 0x7b) push(pooled);
                    else require(false);
                } else {
                    require(owner.tag == Tag::Span && ins.op == 0x7b);
                    if (member == span_ref) push({Tag::Reference, owner.value, owner.count});
                    else if (member == span_len) push({Tag::Number, owner.count});
                    else require(false);
                }
                break;
            }
            case 0x7d: {
                const auto value = pop();
                const auto owner = pop();
                if (owner.tag == Tag::Handler) {
                    if (member == rented && value.tag == Tag::Object) pooled = value;
                    else if (member == position_field && value.tag == Tag::Number && value.value <= view.count)
                        position = static_cast<uint32_t>(value.value);
                    else require(false);
                } else {
                    require(owner.tag == Tag::Constructed);
                    const bool writable = method.token == span_ctor;
                    if (member == (writable ? span_ref : read_only_ref)) {
                        require(value.tag == Tag::Reference);
                        constructed = {writable ? Tag::Span : Tag::ReadOnly, value.value, value.count};
                    } else {
                        require(member == (writable ? span_len : read_only_len) && value.tag == Tag::Number &&
                                value.value <= constructed.count);
                        constructed.count = static_cast<uint32_t>(value.value);
                    }
                }
                break;
            }
            case 0xfe15:
                require(method.token == clear && member == 0x1b000006 && pop().tag == Tag::Span);
                view = {Tag::Span};
                cleared = true;
                break;
            case 0x28: case 0x6f: case 0x73: {
                const auto target = callee(method.token, member);
                if (!target) fail(method, ins.il, 5, "unavailable interpolation dependency");
                const auto& next = definition(graph.image_, target);
                if (service(target)) {
                    if (observer) observer(graph.image_, method, ins, next, "service");
                    if (target == string_ctor) {
                        const auto source = pop();
                        require(ins.op == 0x73 && source.tag == Tag::ReadOnly &&
                                source.value <= backing.size() && source.count <= backing.size() - source.value);
                        push({Tag::String, strings.create(backing.substr(static_cast<size_t>(source.value),
                                                                       source.count))});
                    } else {
                        const auto offset = number();
                        auto source = pop();
                        require(source.tag == Tag::Reference && offset <= source.count);
                        source.value += offset;
                        source.count -= static_cast<uint32_t>(offset);
                        push(source);
                    }
                    break;
                }
                const bool ctor = ins.op == 0x73;
                const auto count = next.parameter_count + ((next.flags & 0x10u) ? 0u : 1u);
                Args incoming{};
                require(count <= incoming.size() && (!ctor || count > 0));
                for (size_t i = count; i > (ctor ? 1u : 0u); --i) incoming[i - 1] = pop();
                if (ctor) incoming[0] = {Tag::Constructed};
                if (depth <= 1) fail(method, ins.il, 7, "interpolation depth limit");
                if (observer) observer(graph.image_, method, ins, next, "enter");
                Cell result;
                if (method.token == clear) {
                    const bool get = target == 0x060039d8;
                    if (!get) require(incoming[0].tag == Tag::Object && incoming[0].value &&
                                      incoming[1].tag == Tag::Object && incoming[1].value &&
                                      incoming[2].tag == Tag::Number && !incoming[2].value);
                    graph.pool_call(next, get ? 0u : static_cast<uint32_t>(incoming[1].value),
                                    strings, statics, fuel, depth - 1, observer);
                    if (get) result = {Tag::Object, 1};
                } else result = run(next, incoming, depth - 1);
                if (observer) observer(graph.image_, method, ins, next, "return");
                if (result.tag != Tag::Void) push(result);
                break;
            }
            case 0x2a:
                if (method.token == span_ctor || method.token == read_only_ctor) {
                    require(!top && constructed.tag != Tag::Void);
                    return constructed;
                }
                if (method.token == clear) {
                    require(!top && cleared && !position && !pooled.value);
                    return {};
                }
                require(top == 1);
                return pop();
            default: fail(method, ins.il, 5, "unsupported interpolation opcode");
            }
        }
        fail(method, 0, 3, "missing interpolation return");
    }
};

LinkedInterpolation::Output LinkedInterpolation::invoke(std::u16string_view buffer, uint32_t position,
                                                        uint32_t ticket, StringPool& strings, NumberStatics& statics,
                                                        uint64_t& fuel, uint32_t depth, Observer observe) const {
    if (position > buffer.size() || buffer.size() > std::numeric_limits<uint32_t>::max())
        throw ir::Error{3, entry_.token, 0, "invalid handler buffer", &image_};
    Run execution{*this, buffer, position, strings, fuel, observe,
                  {Tag::Span, 0, static_cast<uint32_t>(buffer.size())}, statics, {Tag::Object, ticket}};
    // The provider and optional Span argument to String.Create are not read
    // by this implementation. Only the original ref handler may be loaded.
    Args args{};
    const auto index = entry_.flags & 0x10u ? entry_.parameter_count - 1 : 0u;
    args.at(index) = {Tag::Handler};
    const auto result = execution.run(entry_, args, depth);
    Output output;
    output.cleared = execution.cleared;
    if (result.tag == Tag::String) output.text = static_cast<uint32_t>(result.value);
    else if (result.tag == Tag::ReadOnly) {
        output.offset = static_cast<uint32_t>(result.value);
        output.length = result.count;
    } else if (result.tag != Tag::Void) {
        throw ir::Error{3, entry_.token, 0, "invalid handler result", &image_};
    }
    return output;
}

}  // namespace novaclr::vm::typed

#include "vm/typed/linked_interpolation_number.inc"
