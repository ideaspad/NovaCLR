#include "vm/typed/task_span.h"

#include "vm/typed/bind_extension.h"
#include "vm/typed/struct_field_borrow.h"
#include "vm/typed/user_inline_array.h"

namespace novaclr::vm::typed {
namespace {

using Op = TaskSpanOp;
constexpr Type integer{Kind::I32};
constexpr auto compiler_services = "System.Runtime.CompilerServices";
constexpr auto tasks = "System.Threading.Tasks";
constexpr uint32_t plain_buffer = 0x80000000u;

bool task_element(Shape& shape, bool plain) {
    if (plain) return shape.take({0x12}) && shape.runtime("Task", tasks);
    return shape.take({0x15, 0x12}) && shape.runtime("Task`1", tasks) && shape.take({1, 8});
}

bool view(Shape& sig) {
    return sig.take({0x15, 0x11}) && sig.runtime("ReadOnlySpan`1") && sig.take({1, 0x13, 0});
}

// The .NET 10 SDK uses the framework inline-array types for params
// lowering. Reject lookalike local/generated definitions and wrong scopes.
uint32_t capacity(const Module& module, uint32_t token) {
    constexpr const char* types[] = {
        "InlineArray2`1", "InlineArray3`1", "InlineArray4`1", "InlineArray5`1",
        "InlineArray6`1", "InlineArray7`1", "InlineArray8`1", "InlineArray9`1",
        "InlineArray10`1", "InlineArray11`1", "InlineArray12`1", "InlineArray13`1",
        "InlineArray14`1", "InlineArray15`1", "InlineArray16`1"
    };
    const auto row = token & 0xffffffu;
    if (token >> 24 != 1 || !row || row > module.tables.count(1)) return 0;
    uint32_t length = 2;
    for (const auto name : types) {
        if (runtime_type(module, row, name, compiler_services)) return length;
        ++length;
    }
    return 0;
}

enum class Step { AsRef, As, Add, ReadOnlySpan, WritableSpan };

bool helper_step(const Module& module, const uint8_t* il, Step step) {
    if (il[0] != 0x28 || il[4] != 0x2b) return false;
    const auto& t = module.tables;
    const uint32_t spec = il[1] | (uint32_t{il[2]} << 8) | (uint32_t{il[3]} << 16);
    if (!spec || spec > t.count(43)) return false;
    const auto method = t.get(43, spec, 0);
    const auto row = method >> 1;
    if (!(method & 1u) || !row || row > t.count(10)) return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 1) return false;
    const auto name = t.string(t.get(10, row, 1));
    Shape args(module, t.blob(t.get(43, spec, 1)));
    Shape sig(module, t.blob(t.get(10, row, 2)));
    if (step == Step::ReadOnlySpan || step == Step::WritableSpan) {
        const bool readonly = step == Step::ReadOnlySpan;
        return runtime_type(module, parent >> 3, "MemoryMarshal", "System.Runtime.InteropServices") &&
               name == (readonly ? "CreateReadOnlySpan" : "CreateSpan") && args.end({0x0a, 1, 0x1e, 1}) &&
               sig.take({0x10, 1, 2, 0x15, 0x11}) && sig.runtime(readonly ? "ReadOnlySpan`1" : "Span`1") &&
               sig.end({1, 0x1e, 0, 0x10, 0x1e, 0, 8});
    }
    if (!runtime_type(module, parent >> 3, "Unsafe", compiler_services)) return false;
    if (step == Step::AsRef) {
        return name == "AsRef" && args.end({0x0a, 1, 0x1e, 0}) &&
               sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0});
    }
    if (step == Step::As) {
        return name == "As" && args.end({0x0a, 2, 0x1e, 0, 0x1e, 1}) &&
               sig.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0});
    }
    return name == "Add" && args.end({0x0a, 1, 0x1e, 1}) &&
           sig.end({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 8});
}

}  // namespace

bool task_inline_type(const Module& module, uint32_t type) {
    return capacity(module, type & ~plain_buffer) != 0;
}

// Lower only the exact generic IL operations over a checked buffer.
// A same-named wrapper with different calls or side effects is not an intrinsic.
bool bind_task_inline(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto spec = token & 0xffffffu;
    if (token >> 24 != 0x2b || !spec || spec > t.count(43)) return false;
    const auto coded = t.get(43, spec, 0);
    const auto row = coded >> 1;
    if ((coded & 1u) || !row || row > module.image.methods.size()) return false;
    Shape args(module, t.blob(t.get(43, spec, 1)));
    uint32_t buffer = 0;
    if (!args.take({0x0a, 2, 0x15, 0x11}) || !args.type_ref(buffer) || !args.take({1})) return false;
    auto probe = args;
    const bool plain = task_element(probe, true);
    if (!task_element(args, plain) || !task_element(args, plain) || !args.end()) return false;
    const auto count = capacity(module, buffer);
    if (!count) return false;
    const auto& method = module.image.methods.at(row - 1);
    const auto declaring = module.owners.find(method.token);
    if (declaring == module.owners.end()) return false;
    const auto cls = module.classes.find(declaring->second);
    if (cls == module.classes.end() || cls->second.initializer || cls->second.generic) return false;
    if (method.flags != 0x93 || method.impl_flags || method.has_sections || method.local_signature ||
        method.max_stack < 2 || !method.il_size ||
        method.il_offset > module.image.bytes.size() ||
        method.il_size > module.image.bytes.size() - method.il_offset) return false;
    const auto* il = module.image.bytes.data() + method.il_offset;
    if (il[0] != 2 || il[method.il_size - 1] != 0x2a) return false;
    Shape sig(module, t.blob(t.get(6, row, 4)));
    const bool element = sig.end({0x10, 2, 2, 0x10, 0x1e, 1, 0x10, 0x1e, 0, 8});
    if (element) {
        if (method.il_size != 13 || il[6] != 3 || !helper_step(module, il + 1, Step::As) ||
            !helper_step(module, il + 7, Step::Add)) return false;
    } else {
        if (!sig.take({0x10, 2, 2, 0x15, 0x11}) || !sig.runtime("ReadOnlySpan`1") ||
            !sig.end({1, 0x1e, 1, 0x10, 0x1e, 0, 8}) || method.il_size != 18 || il[11] != 3 ||
            !helper_step(module, il + 1, Step::AsRef) || !helper_step(module, il + 6, Step::As) ||
            !helper_step(module, il + 12, Step::ReadOnlySpan)) return false;
    }
    const auto id = static_cast<uint32_t>(element ? Op::InlineRef : Op::InlineView) | (count << 8);
    const Type output{element ? Kind::TaskElementAddress : Kind::TaskSpan, plain ? 1u : 0u};
    if (plain) buffer |= plain_buffer;
    result = {{output, {{Kind::TaskInlineAddress, buffer}, integer}, false},
              {}, token, Builtin::TaskSpan, id};
    return true;
}

bool bind_user_inline_array(const Module& module, uint32_t token, Call& result) {
    using namespace user_inline_array;
    const auto& t = module.tables;
    const auto spec = token & 0xffffffu;
    if (token >> 24 != 0x2b || !spec || spec > t.count(43)) return false;
    const auto coded = t.get(43, spec, 0);
    const auto row = coded >> 1;
    if ((coded & 1u) || !row || row > module.image.methods.size()) return false;
    const auto spec_blob = t.blob(t.get(43, spec, 1));
    Shape args(module, spec_blob);
    if (!args.take({0x0a, 2})) return false;
    uint32_t def = 0;
    uint8_t elem_tag = 0;
    bool is_generic = false;
    if (args.take({0x11})) {
        if (!args.type_def(def)) return false;
    } else if (args.take({0x15, 0x11})) {
        if (!args.type_def(def) || !args.take({1})) return false;
        is_generic = true;
        if (!args.remaining()) return false;
        elem_tag = module.image.bytes[spec_blob.offset + spec_blob.size - args.remaining()];
        if (!args.take({elem_tag})) return false;
    } else {
        return false;
    }
    if (!args.remaining()) return false;
    const uint8_t second_tag = module.image.bytes[spec_blob.offset + spec_blob.size - args.remaining()];
    if (!args.end({second_tag})) return false;
    Info info{};
    if (!inspect(module, def, info)) return false;
    if (info.generic != is_generic) return false;
    if (!is_generic) elem_tag = info.element_tag;
    if (second_tag != elem_tag || !supported_element_tag(elem_tag)) return false;

    const auto& method = module.image.methods.at(row - 1);
    const auto declaring = module.owners.find(method.token);
    if (declaring == module.owners.end()) return false;
    const auto cls = module.classes.find(declaring->second);
    if (cls == module.classes.end() || cls->second.initializer || cls->second.generic) return false;
    if ((method.flags & ~0x0007u) != 0x90u || method.impl_flags || method.has_sections ||
        method.local_signature || method.max_stack < 1 || !method.il_size ||
        method.il_offset > module.image.bytes.size() ||
        method.il_size > module.image.bytes.size() - method.il_offset) return false;
    const auto* il = module.image.bytes.data() + method.il_offset;
    if (il[0] != 2 || il[method.il_size - 1] != 0x2a) return false;

    const auto sig_blob = t.blob(t.get(6, row, 4));
    const auto match_in_modreq = [](Shape& s) {
        auto probe = s;
        if (probe.take({0x1f}) && probe.runtime("InAttribute", "System.Runtime.InteropServices")) {
            s.commit(probe);
            return true;
        }
        return false;
    };

    user_inline_array::Op op{};
    Type output{};
    bool has_index = true;
    {
        Shape s(module, sig_blob);
        if (s.take({0x10, 2, 2, 0x15, 0x11}) && s.runtime("ReadOnlySpan`1") &&
            s.end({1, 0x1e, 1, 0x10, 0x1e, 0, 8})) {
            if (method.il_size != 18 || il[11] != 3 ||
                !helper_step(module, il + 1, Step::AsRef) ||
                !helper_step(module, il + 6, Step::As) ||
                !helper_step(module, il + 12, Step::ReadOnlySpan)) return false;
            op = user_inline_array::Op::AsReadOnlySpan;
            output = span_type(elem_tag, true);
        } else {
            Shape s2(module, sig_blob);
            if (s2.take({0x10, 2, 2, 0x15, 0x11}) && s2.runtime("Span`1") &&
                s2.end({1, 0x1e, 1, 0x10, 0x1e, 0, 8})) {
                if (method.il_size != 13 || il[6] != 3 ||
                    !helper_step(module, il + 1, Step::As) ||
                    !helper_step(module, il + 7, Step::WritableSpan)) return false;
                op = user_inline_array::Op::AsSpan;
                output = span_type(elem_tag, false);
            } else {
                Shape s3(module, sig_blob);
                const bool two_args = s3.take({0x10, 2, 2});
                Shape s3b(module, sig_blob);
                Shape& ref_sig = two_args ? s3 : s3b;
                if (!two_args) {
                    if (!ref_sig.take({0x10, 2, 1})) return false;
                    has_index = false;
                }
                const bool ro_ret = match_in_modreq(ref_sig);
                if (!ref_sig.take({0x10, 0x1e, 1, 0x10, 0x1e, 0})) return false;
                if (two_args ? !ref_sig.end({8}) : !ref_sig.end()) return false;
                if (two_args) {
                    if (method.il_size == 13 && !ro_ret && il[6] == 3 &&
                        helper_step(module, il + 1, Step::As) &&
                        helper_step(module, il + 7, Step::Add)) {
                        op = user_inline_array::Op::ElementRef;
                    } else if (method.il_size == 18 && il[11] == 3 &&
                               helper_step(module, il + 1, Step::AsRef) &&
                               helper_step(module, il + 6, Step::As) &&
                               helper_step(module, il + 12, Step::Add)) {
                        op = user_inline_array::Op::ElementRefReadOnly;
                    } else {
                        return false;
                    }
                } else {
                    if (method.il_size == 7 && !ro_ret && helper_step(module, il + 1, Step::As)) {
                        op = user_inline_array::Op::FirstElementRef;
                    } else if (method.il_size == 12 &&
                               helper_step(module, il + 1, Step::AsRef) &&
                               helper_step(module, il + 6, Step::As)) {
                        op = user_inline_array::Op::FirstElementRefReadOnly;
                    } else {
                        return false;
                    }
                }
                output = element_address_type(elem_tag);
            }
        }
    }
    if (output.kind == Kind::Void) return false;
    const Type buf_addr{Kind::InlineBufferAddress, encode_token(def, elem_tag)};
    std::vector<Type> params{buf_addr};
    if (has_index) params.push_back(integer);
    const uint32_t id = static_cast<uint32_t>(op) | (info.length << 8);
    result = {{output, std::move(params), false}, {}, token, Builtin::UserInlineArray, id};
    return true;
}

bool bind_task_span(const BindingRequest& request, Call& result) {
    if (request.instantiated || request.method_arity || (request.parent & 7u) != 4) return false;
    const auto& t = request.module.tables;
    const auto row = request.parent >> 3;
    if (!row || row > t.count(27)) return false;
    Shape owner(request.module, t.blob(t.get(27, row, 0)));
    if (!owner.take({0x15, 0x11}) || !owner.runtime("ReadOnlySpan`1") || !owner.take({1})) return false;
    auto probe = owner;
    const bool plain = task_element(probe, true);
    if (!task_element(owner, plain) || !owner.end()) return false;
    const Type span{Kind::TaskSpan, plain ? 1u : 0u};
    const auto bind = [&](Op op, Type output, std::initializer_list<Type> args = {}, bool instance = true) {
        result = {{output, args, instance}, span, request.token, Builtin::TaskSpan, static_cast<uint32_t>(op)};
        return true;
    };
    const auto name = request.name;
    auto sig = request.shape;
    if (name == "get_Length" && sig.end({0x20, 0, 8})) return bind(Op::Length, integer);
    if (name == "get_IsEmpty" && sig.end({0x20, 0, 2})) return bind(Op::IsEmpty, integer);
    if (name == "get_Empty" && sig.take({0, 0}) && view(sig) && sig.end()) return bind(Op::Empty, span, {}, false);
    if (name == ".ctor") {
        if (sig.end({0x20, 1, 1, 0x1d, 0x13, 0}))
            return bind(Op::Convert, {}, {{Kind::TaskArray, span.token}});
        if (sig.end({0x20, 3, 1, 0x1d, 0x13, 0, 8, 8}))
            return bind(Op::Convert, {}, {{Kind::TaskArray, span.token}, integer, integer});
    }
    if (name == "op_Implicit" && sig.take({0, 1}) && view(sig) && sig.end({0x1d, 0x13, 0})) {
        return bind(Op::Convert, span, {{Kind::TaskArray, span.token}}, false);
    }
    if (name == "Slice") {
        auto tail = sig;
        if (tail.take({0x20, 1}) && view(tail) && tail.end({8})) return bind(Op::Slice, span, {integer});
        if (sig.take({0x20, 2}) && view(sig) && sig.end({8, 8})) return bind(Op::Slice, span, {integer, integer});
    }
    if (name == "get_Item" && sig.take({0x20, 1, 0x1f}) &&
        sig.runtime("InAttribute", "System.Runtime.InteropServices") && sig.end({0x10, 0x13, 0, 8})) {
        return bind(Op::Item, {Kind::TaskElementAddress, span.token}, {integer});
    }
    return false;
}

uint32_t inline_array_capacity(const Module& module, uint32_t type) {
    return capacity(module, type);
}

Type inline_buffer_element_address(uint8_t element_tag) {
    switch (element_tag) {
    case 2: case 4: case 6: case 7: return {Kind::NarrowElementAddress, element_tag};
    case 3: return {Kind::CharAddress};
    case 5: return {Kind::ByteAddress};
    case 8: return {Kind::ByRef};
    case 9: return {Kind::ByRef, 9};
    case 10: case 11: case 13: return {Kind::NativeAddress, element_tag};
    case 12: return {Kind::SingleAddress};
    case 14: return struct_field_borrow::text;
    case 28: return struct_field_borrow::object;
    default: return {};
    }
}

Type inline_buffer_span(uint8_t element_tag, bool readonly) {
    switch (element_tag) {
    case 2: case 4: case 6: case 7: case 10: case 11: case 13:
        return {readonly ? Kind::ReadOnlyNumericSpan : Kind::NumericSpan, element_tag};
    case 3: return {readonly ? Kind::ReadOnlyCharSpan : Kind::CharSpan};
    case 5: return {readonly ? Kind::ReadOnlyByteSpan : Kind::ByteSpan};
    case 8: return {readonly ? Kind::ReadOnlySpan : Kind::Span};
    case 9: return {readonly ? Kind::ReadOnlySpan : Kind::Span, 9};
    case 12: return {readonly ? Kind::ReadOnlySingleSpan : Kind::SingleSpan};
    case 14: return readonly ? Type{Kind::ReadOnlyStringSpan} : Type{};
    case 28: return readonly ? Type{Kind::ReadOnlyObjectSpan} : Type{};
    default: return {};
    }
}

bool inline_buffer_valid(uint32_t encoded) {
    const uint32_t count = encoded >> 8;
    const uint8_t tag = static_cast<uint8_t>(encoded & 0xffu);
    return count >= 2 && count <= 16 && (encoded & 0xffff0000u) == 0 &&
           inline_buffer_element_address(tag) != Type{};
}

Type inline_buffer_type(const Module& module, uint32_t type, uint8_t element_tag) {
    const uint32_t count = capacity(module, type);
    if (!count || inline_buffer_element_address(element_tag) == Type{}) return {};
    return {Kind::InlineBuffer, (count << 8) | element_tag};
}

// Lower only verified compiler-generated InlineArray helpers over framework
// InlineArray2..16<T> stack buffers. Reject any modified or lookalike body.
bool bind_inline_array(const Module& module, uint32_t token, Call& result) {
    const auto& t = module.tables;
    const auto spec = token & 0xffffffu;
    if (token >> 24 != 0x2b || !spec || spec > t.count(43)) return false;
    const auto coded = t.get(43, spec, 0);
    const auto row = coded >> 1;
    if ((coded & 1u) || !row || row > module.image.methods.size()) return false;
    Shape args(module, t.blob(t.get(43, spec, 1)));
    uint32_t buffer = 0;
    if (!args.take({0x0a, 2, 0x15, 0x11}) || !args.type_ref(buffer) || !args.take({1})) return false;
    const uint32_t count = capacity(module, buffer);
    if (!count) return false;
    uint8_t tag = 0;
    for (const uint8_t candidate : {uint8_t{2}, uint8_t{3}, uint8_t{4}, uint8_t{5}, uint8_t{6}, uint8_t{7},
                                    uint8_t{8}, uint8_t{9}, uint8_t{10}, uint8_t{11}, uint8_t{12}, uint8_t{13},
                                    uint8_t{14}, uint8_t{28}}) {
        auto probe = args;
        if (probe.end({candidate, candidate})) {
            tag = candidate;
            break;
        }
    }
    if (!tag) return false;
    const auto& method = module.image.methods.at(row - 1);
    const auto declaring = module.owners.find(method.token);
    if (declaring == module.owners.end()) return false;
    const auto cls = module.classes.find(declaring->second);
    if (cls == module.classes.end() || cls->second.initializer || cls->second.generic) return false;
    if (method.flags != 0x93 || method.impl_flags || method.has_sections || method.local_signature ||
        method.max_stack < 1 || !method.il_size ||
        method.il_offset > module.image.bytes.size() ||
        method.il_size > module.image.bytes.size() - method.il_offset) return false;
    const auto* il = module.image.bytes.data() + method.il_offset;
    if (il[0] != 2 || il[method.il_size - 1] != 0x2a) return false;
    const auto sig_range = t.blob(t.get(6, row, 4));
    InlineArrayOp op{};
    Type output{};
    bool takes_index = true;
    Shape sig_elem(module, sig_range);
    Shape sig_first(module, sig_range);
    Shape sig_ro(module, sig_range);
    Shape sig_rw(module, sig_range);
    if (sig_elem.end({0x10, 2, 2, 0x10, 0x1e, 1, 0x10, 0x1e, 0, 8})) {
        if (method.max_stack < 2 || method.il_size != 13 || il[6] != 3 ||
            !helper_step(module, il + 1, Step::As) || !helper_step(module, il + 7, Step::Add)) return false;
        op = InlineArrayOp::ElementRef;
        output = inline_buffer_element_address(tag);
    } else if (sig_first.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0})) {
        if (method.il_size != 7 || !helper_step(module, il + 1, Step::As)) return false;
        op = InlineArrayOp::FirstElementRef;
        output = inline_buffer_element_address(tag);
        takes_index = false;
    } else if (sig_ro.take({0x10, 2, 2, 0x15, 0x11}) && sig_ro.runtime("ReadOnlySpan`1") &&
               sig_ro.end({1, 0x1e, 1, 0x10, 0x1e, 0, 8})) {
        if (method.max_stack < 2 || method.il_size != 18 || il[11] != 3 ||
            !helper_step(module, il + 1, Step::AsRef) || !helper_step(module, il + 6, Step::As) ||
            !helper_step(module, il + 12, Step::ReadOnlySpan)) return false;
        op = InlineArrayOp::AsReadOnlySpan;
        output = inline_buffer_span(tag, true);
    } else if (sig_rw.take({0x10, 2, 2, 0x15, 0x11}) && sig_rw.runtime("Span`1") &&
               sig_rw.end({1, 0x1e, 1, 0x10, 0x1e, 0, 8})) {
        if (method.max_stack < 2 || method.il_size != 13 || il[6] != 3 ||
            !helper_step(module, il + 1, Step::As) || !helper_step(module, il + 7, Step::WritableSpan)) return false;
        op = InlineArrayOp::AsSpan;
        output = inline_buffer_span(tag, false);
    } else {
        return false;
    }
    if (output == Type{}) return false;
    const uint32_t encoded = (count << 8) | tag;
    const uint32_t id = (count << 16) | (uint32_t{tag} << 8) | static_cast<uint32_t>(op);
    std::vector<Type> params{{Kind::InlineBufferAddress, encoded}};
    if (takes_index) params.push_back(integer);
    result = {{output, std::move(params), false}, {}, token, Builtin::InlineArray, id};
    return true;
}

}  // namespace novaclr::vm::typed
