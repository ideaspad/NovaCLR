// Included once by managed_calls.cpp, which owns the per-image projections.
#include "vm/typed/span_bind.h"
#include "vm/typed/vector_bind.h"
#include "vm/typed/vector_value.h"

namespace novaclr::vm::typed {

bool LinkedVectorIO::request(const Module& source, uint32_t token, Request& req) {
    const auto& t = source.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 == 43 && rid && rid <= t.count(43)) {
        const auto method = t.get(43, rid, 0);
        const auto row = method >> 1;
        if (!(method & 1u) || !row || row > t.count(10)) return false;
        const auto name = t.string(t.get(10, row, 1));
        const bool load = name == "Load" || name == "LoadUnsafe" || name == "LoadAligned" ||
                          name == "LoadAlignedNonTemporal";
        if (!load && name != "Store" && name != "StoreUnsafe" && name != "StoreAligned" &&
            name != "StoreAlignedNonTemporal") return false;
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 1 || !hardware_detail::numerics_vector(source, parent >> 3, false)) return false;
        Shape generic(source, t.blob(t.get(43, rid, 1)));
        const uint8_t tag = generic.end({10, 1, 5}) ? 5 : generic.end({10, 1, 8}) ? 8 :
                            generic.end({10, 1, 12}) ? 12 : 0;
        if (!tag) return false;
        const auto mode = name == "LoadUnsafe" || name == "StoreUnsafe" ? Mode::Borrow :
                          name == "LoadAligned" || name == "StoreAligned" ? Mode::Aligned :
                          name == "Load" || name == "Store" ? Mode::Raw : Mode::NonTemporal;
        Shape sig(source, t.blob(t.get(10, row, 2)));
        const uint8_t count = load ? 1 : 2;
        if (!sig.take({0x10, 1})) return false;
        const bool indexed = !sig.take({count});
        if (indexed && (mode != Mode::Borrow || !sig.take({static_cast<uint8_t>(count + 1)}))) return false;
        if ((!load && !sig.take({1})) || !vector_bind::vector_prefix(sig, vector_bind::portable) ||
            !sig.take({0x1e, 0}) || !sig.take({static_cast<uint8_t>(mode == Mode::Borrow ? 0x10 : 0x0f), 0x1e, 0}) ||
            !(indexed ? sig.end({0x19}) : sig.end())) return false;
        const auto index = vector_bind::portable.index() * isa_detail::element_count + vector_bind::element(tag);
        req = {{Kind::IsaValue, index}, 0, load, tag, mode, indexed};
        return true;
    }
    if (token >> 24 != 10 || !rid || rid > t.count(10)) return false;
    const auto parent = t.get(10, rid, 0);
    const auto name = t.string(t.get(10, rid, 1));
    if ((parent & 7u) == 4 && (name == "CopyTo" || name == "TryCopyTo")) {
        const auto type = parent >> 3;
        if (!type || type > t.count(27)) return false;
        Shape owner(source, t.blob(t.get(27, type, 0)));
        if (!vector_bind::vector_prefix(owner, vector_bind::portable)) return false;
        // Match only the writable Span<!0> overload. Keep Span<byte>, arrays
        // and the existing Byte, Int32 and Single projections independent.
        constexpr uint8_t tags[] = {4, 6, 7, 9, 10, 11, 13};
        uint8_t tag = 0;
        for (const auto candidate : tags)
            if (owner.end({candidate})) { tag = candidate; break; }
        if (!tag) return false;
        Shape sig(source, t.blob(t.get(10, rid, 2)));
        const auto attempt = name == "TryCopyTo";
        if (!sig.take({0x20, 1, static_cast<uint8_t>(attempt ? 2 : 1), 0x15, 0x11}) ||
            !sig.runtime("Span`1") || !sig.end({1, 0x13, 0})) return false;
        const auto index = vector_bind::portable.index() * isa_detail::element_count + vector_bind::element(tag);
        req = {{Kind::IsaValue, index}, 0, false, tag, attempt ? Mode::TryCopy : Mode::Copy};
        return true;
    }
    if ((parent & 7u) != 1 || (name != "Load" && name != "Store")) return false;
    Shape sig(source, t.blob(t.get(10, rid, 2)));
    const bool load = name == "Load";
    uint32_t ref = 0;
    if (!(load ? sig.take({0, 1, 0x11}) : sig.take({0, 2, 1, 0x11})) ||
        !sig.type_ref(ref) || !sig.end({0x0f, 12})) return false;
    const auto row = ref & 0xffffffu;
    constexpr auto vectors = "System.Numerics.Vectors, Version=10.0.0.0, Culture=neutral, "
                             "PublicKeyToken=b03f5f7f11d50a3a, Flags=0";
    if (load ? row != (parent >> 3)
             : !assembly_type_ref(source, parent >> 3, "Vector", "System.Numerics", vectors)) return false;
    const auto vector = geometry_type(source, row);
    if (vector.kind != Kind::GeometryValue) return false;
    const auto type = t.string(t.get(1, row, 1));
    if (type != "Vector2" && type != "Vector3" && type != "Vector4") return false;
    req = {vector, type == "Vector2" ? 2u : type == "Vector3" ? 3u : 4u, load};
    return true;
}

// Close the graph over the verified element. A register and a Vector4 use the same
// immutable 16-byte payload, but have different stack types at every call site.
struct LinkedVectorIO::Builder {
    LinkedVectorIO& graph;
    const Module& core;
    uint32_t vector, reg, element, byte, span;

    bool load() const { return graph.load(); }
    bool quad() const { return graph.req_.width == 4; }
    bool portable() const { return graph.portable(); }
    bool packed_io() const { return portable() || quad(); }
    bool borrowed(Form form) const {
        return form == Helper || (form == Entry && graph.req_.mode == Mode::Borrow);
    }
    bool aligned(Form form) const {
        return form == Aligned || (form == Entry && graph.req_.mode == Mode::Aligned);
    }
    static bool guard(Form form) { return form == Guard || form == ByteGuard; }
    static bool supported(Form form) { return form == Supported || form == ByteSupported; }
    static void require(bool valid, size_t at) {
        if (!valid) throw metadata::ParseError{5, at, "invalid vector memory IL"};
    }
    bool value(Shape& sig) const {
        uint32_t type = 0;
        return sig.take({0x11}) && sig.type_def(type) && type == vector;
    }
    bool packed(Shape& sig, bool generic) const {
        uint32_t type = 0;
        return sig.take({0x15, 0x11}) && sig.type_def(type) && type == reg && sig.take({1}) &&
               (generic ? sig.take({0x1e, 0}) : sig.take({12}));
    }
    static bool closed(Shape& sig, uint32_t expected, uint8_t variable = 0x13) {
        uint32_t type = 0;
        return sig.take({0x15, 0x11}) && sig.type_def(type) && type == expected && sig.end({1, variable, 0});
    }

    bool signature(const Method& m, Form form) const {
        if (!m.il_size || m.il_size > 512 || m.max_stack > 8 || m.local_signature || m.has_sections) return false;
        Shape sig(core, {m.signature_offset, m.signature_size});
        if (graph.copy() && form == Entry)
            return m.type == "System.Numerics.Vector`1" && m.flags == 0x86 && m.impl_flags == 0x100 &&
                   m.name == (graph.attempt() ? "TryCopyTo" : "CopyTo") &&
                   sig.take({0x20, 1, static_cast<uint8_t>(graph.attempt() ? 2 : 1)}) && closed(sig, span);
        if (form == Length)
            return m.type == "System.Span`1" && m.name == "get_Length" && m.flags == 0x886 &&
                   !m.impl_flags && sig.end({0x20, 0, 8});
        if (form == Reference)
            return m.type == "System.Runtime.InteropServices.MemoryMarshal" && m.name == "GetReference" &&
                   m.flags == 0x96 && !m.impl_flags && sig.take({0x10, 1, 1, 0x10, 0x1e, 0}) &&
                   closed(sig, span, 0x1e);
        if (form == TooShort)
            return m.type == "System.ThrowHelper" && m.name == "ThrowArgumentException_DestinationTooShort" &&
                   m.flags == 0x93 && !m.impl_flags && sig.end({0, 0, 1});
        const auto flags = guard(form) || form == Violation ? 0x93 : supported(form) || form == Count ? 0x896 :
                           form == Alignment ? 0x893 : 0x96;
        const bool inline_hint = guard(form) || supported(form) || borrowed(form) || aligned(form) ||
                                 (form == Entry && quad() && load());
        if (m.flags != flags || m.impl_flags != (inline_hint ? 0x100 : 0)) return false;
        if (supported(form))
            return m.type == (portable() ? "System.Numerics.Vector`1" : "System.Runtime.Intrinsics.Vector128`1") &&
                   m.name == "get_IsSupported" &&
                   sig.end({0, 0, 2});
        if (guard(form))
            return m.type == "System.ThrowHelper" &&
                   m.name == (portable() ? "ThrowForUnsupportedNumericsVectorBaseType" :
                                           "ThrowForUnsupportedIntrinsicsVector128BaseType") &&
                   sig.end({0x10, 1, 0, 1});
        if (form == Alignment)
            return m.type == "System.Numerics.Vector" && m.name == "get_Alignment" && sig.end({0, 0, 8});
        if (form == Count)
            return m.type == "System.Numerics.Vector`1" && m.name == "get_Count" && sig.end({0, 0, 8});
        if (form == Violation)
            return m.type == "System.ThrowHelper" && m.name == "ThrowAccessViolationException" && sig.end({0, 0, 1});
        if (portable()) {
            const bool hint = form == Entry && graph.req_.mode == Mode::NonTemporal;
            const bool offset = form == Entry && graph.indexed();
            const auto name = borrowed(form) ? (load() ? "LoadUnsafe" : "StoreUnsafe") :
                              aligned(form) ? (load() ? "LoadAligned" : "StoreAligned") :
                              hint ? (load() ? "LoadAlignedNonTemporal" : "StoreAlignedNonTemporal") :
                              (load() ? "Load" : "Store");
            const auto count = static_cast<uint8_t>((load() ? 1 : 2) + (offset ? 1 : 0));
            return m.type == "System.Numerics.Vector" && m.name == name && sig.take({0x10, 1, count}) &&
                (load() || sig.take({1})) && packed(sig, true) &&
                sig.take({static_cast<uint8_t>(borrowed(form) ? 0x10 : 0x0f), 0x1e, 0}) &&
                (offset ? sig.end({0x19}) : sig.end());
        }
        if (form == Convert)
            return m.type == "System.Runtime.Intrinsics.Vector128" &&
                   m.name == (load() ? "AsVector4" : "AsVector128") && sig.take({0, 1}) &&
                   (load() ? value(sig) && packed(sig, false) : packed(sig, false) && value(sig)) && sig.end();
        const bool helper = form == Helper;
        if (m.name != (load() ? (helper ? "LoadUnsafe" : "Load") : (helper ? "StoreUnsafe" : "Store")))
            return false;
        if (quad() && form != Entry) {
            return m.type == "System.Runtime.Intrinsics.Vector128" &&
                (load() ? sig.take({0x10, 1, 1}) : sig.take({0x10, 1, 2, 1})) && packed(sig, true) &&
                (helper ? sig.end({0x10, 0x1e, 0}) : sig.end({0x0f, 0x1e, 0}));
        }
        return m.type == (load() ? graph.req_.vector_name() : "System.Numerics.Vector") &&
               (load() ? sig.take({0, 1}) : sig.take({0, 2, 1})) && value(sig) &&
               (helper ? sig.end({0x10, 12}) : sig.end({0x0f, 12}));
    }

    const Method& find(uint32_t owner, Form form) const {
        const auto& t = core.tables;
        const auto end = owner < t.count(2) ? t.get(2, owner + 1, 5) : t.count(6) + 1;
        const Method* result = nullptr;
        for (auto rid = t.get(2, owner, 5); rid < end; ++rid) {
            const auto& method = core.image.methods.at(rid - 1);
            if (!signature(method, form)) continue;
            if (result) throw metadata::ParseError{4, 0, "ambiguous vector memory declaration"};
            result = &method;
        }
        if (!result) throw metadata::ParseError{4, 0, "missing vector memory declaration"};
        return *result;
    }

    Action intrinsic(const Method& m, Shape generic, Form source) const {
        if (m.type != "System.Runtime.CompilerServices.Unsafe" || m.flags != 0x96 || m.impl_flags != 0x100)
            return Action::None;
        Shape sig(core, {m.signature_offset, m.signature_size});
        if (source == Convert && m.name == "BitCast" && sig.end({0x10, 2, 1, 0x1e, 1, 0x1e, 0}) &&
            generic.take({10, 2}) && (load() ? packed(generic, false) && value(generic)
                                            : value(generic) && packed(generic, false)) && generic.end())
            return Action::BitCast;
        if (source == Entry && graph.copy()) {
            if (m.name == "As" && generic.end({10, 2, 0x13, 0, 5}) &&
                sig.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0})) return Action::As;
            if (m.name == "WriteUnaligned" && generic.take({10, 1}) && closed(generic, reg) &&
                sig.end({0x10, 1, 2, 1, 0x10, 5, 0x1e, 0})) return Action::Write;
            return Action::None;
        }
        if (!borrowed(source)) return Action::None;
        if (m.name == "Add" && graph.indexed() && generic.end({10, 1, 0x1e, 0}) &&
            sig.end({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18})) return Action::Add;
        if (m.name == "AsRef" && (packed_io() ? generic.end({10, 1, 0x1e, 0}) : generic.end({10, 1, 12})) &&
            sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x10, 0x1e, 0})) return Action::AsRef;
        if (m.name == "As" && (packed_io() ? generic.end({10, 2, 0x1e, 0, 5}) : generic.end({10, 2, 12, 5})) &&
            sig.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0})) return Action::As;
        if (!generic.take({10, 1}) || !(packed_io() ? packed(generic, true) : value(generic)) || !generic.end())
            return Action::None;
        if (load() && m.name == "ReadUnaligned" && sig.end({0x10, 1, 1, 0x1e, 0, 0x10, 5}))
            return Action::Read;
        if (!load() && m.name == "WriteUnaligned" && sig.end({0x10, 1, 2, 1, 0x10, 5, 0x1e, 0}))
            return Action::Write;
        return Action::None;
    }

    Edge call(Form source, uint32_t token, size_t at) {
        const auto& t = core.tables;
        const auto rid = token & 0xffffffu;
        const auto invoke = [&](Form target, const Method& method) -> Edge {
            auto& node = graph.nodes_.at(target);
            require(!node.body.method && signature(method, target), at);
            node.body.method = &method;
            return {Action::Invoke, target};
        };
        if (source == Entry && graph.copy() && token >> 24 == 10) {
            require(rid && rid <= t.count(10), at);
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27), at);
            Shape owner(core, t.blob(t.get(27, parent >> 3, 0)));
            Shape sig(core, t.blob(t.get(10, rid, 2)));
            const auto name = t.string(t.get(10, rid, 1));
            if (name == "get_Length" && closed(owner, span) && sig.end({0x20, 0, 8}))
                return invoke(Length, find(span & 0xffffffu, Length));
            require(name == "get_Count" && closed(owner, reg) && sig.end({0, 0, 8}), at);
            return invoke(Count, find(reg & 0xffffffu, Count));
        }
        if (source == Alignment && token >> 24 == 10) {
            require(rid && rid <= t.count(10), at);
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4 && t.string(t.get(10, rid, 1)) == "get_Count" &&
                    Shape(core, t.blob(t.get(10, rid, 2))).end({0, 0, 8}), at);
            Shape owner(core, t.blob(t.get(27, parent >> 3, 0)));
            uint32_t type = 0;
            require(owner.take({0x15, 0x11}) && owner.type_def(type) && type == reg && owner.end({1, 5}), at);
            return invoke(Count, find(reg & 0xffffffu, Count));
        }
        if (guard(source) && token >> 24 == 10) {
            require(rid && rid <= t.count(10), at);
            const auto parent = t.get(10, rid, 0);
            require((parent & 7u) == 4 && t.string(t.get(10, rid, 1)) == "get_IsSupported" &&
                    Shape(core, t.blob(t.get(10, rid, 2))).end({0, 0, 2}), at);
            Shape owner(core, t.blob(t.get(27, parent >> 3, 0)));
            require(packed(owner, true) && owner.end(), at);
            const auto target = source == ByteGuard ? ByteSupported : Supported;
            return invoke(target, find(reg & 0xffffffu, target));
        }
        if (token >> 24 == 43) {
            require(rid && rid <= t.count(43), at);
            const auto def = t.get(43, rid, 0);
            require(def && !(def & 1u) && (def >> 1) <= core.image.methods.size(), at);
            const auto& method = core.image.methods.at((def >> 1) - 1);
            Shape generic(core, t.blob(t.get(43, rid, 1)));
            if (portable() && source == Entry && generic.end({10, 1, 0x1e, 0})) {
                if (graph.req_.mode == Mode::Raw) return invoke(Helper, method);
                if (graph.req_.mode == Mode::NonTemporal) return invoke(Aligned, method);
            }
            if (source == Entry && graph.copy() && generic.end({10, 1, 0x13, 0}))
                return invoke(Reference, method);
            if (source == Count && generic.end({10, 1, 0x13, 0}))
                return invoke(graph.copy() ? Guard : ByteGuard, method);
            if (quad() && source == Entry && generic.end({10, 1, 12})) return invoke(Memory, method);
            if (quad() && source == Memory && generic.end({10, 1, 0x1e, 0})) return invoke(Helper, method);
            if (packed_io() && (borrowed(source) || aligned(source)) &&
                method.type == "System.ThrowHelper" && generic.end({10, 1, 0x1e, 0}))
                return invoke(Guard, method);
            const auto action = intrinsic(method, generic, source);
            require(action != Action::None, at);
            return {action};
        }
        require(token >> 24 == 6 && rid && rid <= core.image.methods.size(), at);
        const auto& method = core.image.methods.at(rid - 1);
        if (source == Entry && graph.copy() && !graph.attempt()) return invoke(TooShort, method);
        if (source == TooShort) {
            require(method.type == "System.SR" && method.name == "get_Argument_DestinationTooShort" &&
                    Shape(core, {method.signature_offset, method.signature_size}).end({0, 0, 0x0e}), at);
            return {Action::Message};
        }
        if (aligned(source)) return invoke(method.type == "System.ThrowHelper" ? Violation : Alignment, method);
        if (source == Entry && !portable()) return invoke(quad() ? Convert : Helper, method);
        if (supported(source) && method.type == "System.Type") {
            if (method.name == "GetTypeFromHandle" && method.parameter_count == 1) return {Action::Handle};
            if (method.name == "op_Equality" && method.parameter_count == 2) return {Action::Equal};
        }
        require(guard(source) && method.type == "System.ThrowHelper" &&
                method.name == "ThrowNotSupportedException" && method.parameter_count == 1, at);
        return {Action::Throw};
    }

    uint32_t type_handle(Form form, uint32_t token, size_t at) const {
        const auto& t = core.tables;
        const auto rid = token & 0xffffffu;
        if (token >> 24 == 2 && rid && rid <= t.count(2)) return token;
        require(token >> 24 == 27 && rid && rid <= t.count(27) &&
                Shape(core, t.blob(t.get(27, rid, 0))).end({0x13, 0}), at);
        return form == ByteSupported ? byte : element;
    }

    enum class Tag { Void, Pointer, ElementRef, ByteRef, Vector, Register, Handle, Type, Boolean, Resource,
                     Offset, Integer, Exception, String, Span, SpanRef, VectorRef };
    struct Signature {
        uint8_t arity;
        Tag result;
        Tag args[3];
    };

    Signature shape(Form form) const {
        if (form == Entry && graph.copy())
            return {2, graph.attempt() ? Tag::Boolean : Tag::Void, {Tag::VectorRef, Tag::Span}};
        if (form == Length) return {1, Tag::Integer, {Tag::SpanRef}};
        if (form == Reference) return {1, Tag::ElementRef, {Tag::Span}};
        if (form == TooShort) return {0, Tag::Void, {}};
        if (form == Convert)
            return load() ? Signature{1, Tag::Vector, {Tag::Register}} : Signature{1, Tag::Register, {Tag::Vector}};
        if (guard(form) || supported(form) || form == Violation)
            return {0, supported(form) ? Tag::Boolean : Tag::Void, {}};
        if (form == Alignment || form == Count) return {0, Tag::Integer, {}};
        const auto address = borrowed(form) ? Tag::ElementRef : Tag::Pointer;
        const auto data = quad() && form != Entry ? Tag::Register : Tag::Vector;
        if (form == Entry && graph.indexed())
            return load() ? Signature{2, data, {address, Tag::Offset}} :
                            Signature{3, Tag::Void, {data, address, Tag::Offset}};
        return load() ? Signature{1, data, {address}} : Signature{2, Tag::Void, {data, address}};
    }

    void bind(Form form) {
        auto& node = graph.nodes_.at(form);
        auto& fn = node.body;
        if (!fn.method) throw metadata::ParseError{5, 0, "missing vector memory helper"};
        fn.origin = &core.image;
        decode(core, fn);
        node.edges.resize(fn.code.size());
        graph.bytes_ += fn.method->il_size;
        const auto sig = shape(form);
        node.arity = sig.arity;
        node.result = sig.result != Tag::Void;
        std::vector<Tag> stack;
        const auto data = quad() ? Tag::Register : Tag::Vector;
        bool returned = false;
        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            auto& edge = node.edges[i];
            const auto at = fn.method->il_offset + ins.il;
            const auto pop = [&](Tag expected) {
                require(!stack.empty() && stack.back() == expected, at);
                stack.pop_back();
            };
            require(!ins.constraint && !ins.tail && !ins.read_only && !ins.is_volatile && !ins.alignment, at);
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04:
                require(ins.op - 2 < sig.arity, at);
                stack.push_back(sig.args[ins.op - 2]);
                break;
            case 0x0f:
                require(ins.operand < sig.arity && sig.args[ins.operand] == Tag::Span, at);
                stack.push_back(Tag::SpanRef);
                break;
            case 0x7b: {
                const auto& t = core.tables;
                const auto rid = ins.operand & 0xffffffu;
                require((form == Length || form == Reference) && ins.operand >> 24 == 10 &&
                        rid && rid <= t.count(10), at);
                const auto parent = t.get(10, rid, 0);
                require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27), at);
                Shape owner(core, t.blob(t.get(27, parent >> 3, 0)));
                Shape field(core, t.blob(t.get(10, rid, 2)));
                const auto name = t.string(t.get(10, rid, 1));
                require(closed(owner, span, form == Length ? 0x13 : 0x1e) &&
                        (form == Length ? name == "_length" && field.end({6, 8}) :
                                          name == "_reference" && field.end({6, 0x10, 0x13, 0})), at);
                pop(Tag::SpanRef);
                stack.push_back(form == Length ? Tag::Integer : Tag::ElementRef);
                edge.callee = form;
                break;
            }
            case 0x2f:
                pop(Tag::Integer);
                pop(Tag::Integer);
                require(form == Entry && graph.copy() && stack.empty() && ins.target > i &&
                        ins.target < fn.code.size() && fn.code[ins.target].op == 0x03, at);
                break;
            case 0xd0:
                require(supported(form), at);
                edge.type = type_handle(form, ins.operand, at);
                stack.push_back(Tag::Handle);
                break;
            case 0x1f: require(guard(form), at); stack.push_back(Tag::Resource); break;
            case 0x16: case 0x17:
                require((supported(form) && ins.op == 0x17) || (form == Entry && graph.attempt()), at);
                stack.push_back(Tag::Boolean);
                break;
            case 0x10:
                require(graph.indexed() && form == Entry && !load() && ins.operand == 1, at);
                pop(Tag::ElementRef);
                break;
            case 0xe0: require(aligned(form), at); pop(Tag::Integer); stack.push_back(Tag::Offset); break;
            case 0x5e:
                require(aligned(form), at);
                pop(Tag::Offset);
                pop(Tag::Pointer);
                stack.push_back(Tag::Integer);
                break;
            case 0x2c:
                pop(Tag::Integer);
                require(aligned(form) && stack.empty() && ins.target > i && ins.target < fn.code.size() &&
                        fn.code[ins.target].op == (load() ? 0x02u : 0x03u), at);
                break;
            case 0x71: case 0x81: case 0xfe1c: {
                const auto& t = core.tables;
                const auto rid = ins.operand & 0xffffffu;
                require(ins.operand >> 24 == 27 && rid && rid <= t.count(27), at);
                Shape type(core, t.blob(t.get(27, rid, 0)));
                if (ins.op == 0xfe1c) {
                    require(form == Count, at);
                    if (type.end({0x13, 0})) edge.type = graph.copy() ? graph.element_size() : 1;
                    else {
                        uint32_t owner = 0;
                        require(type.take({0x15, 0x11}) && type.type_def(owner) && owner == reg &&
                                type.end({1, 0x13, 0}), at);
                        edge.type = hardware_detail::numerics_width;
                    }
                    stack.push_back(Tag::Integer);
                } else if (graph.copy()) {
                    require(form == Entry && ins.op == 0x71 && closed(type, reg), at);
                    pop(Tag::VectorRef);
                    stack.push_back(Tag::Vector);
                    edge.action = Action::BitCast;
                } else {
                    require(aligned(form) && (ins.op == 0x71) == load() && packed(type, true) && type.end(), at);
                    if (!load()) pop(Tag::Vector);
                    pop(Tag::Pointer);
                    if (load()) stack.push_back(Tag::Vector);
                    edge.action = load() ? Action::Read : Action::Write;
                }
                break;
            }
            case 0x5b:
                require(form == Count, at);
                pop(Tag::Integer); pop(Tag::Integer); stack.push_back(Tag::Integer);
                break;
            case 0x72:
                require(form == TooShort && ins.operand >> 24 == 0x70, at);
                stack.push_back(Tag::String);
                break;
            case 0x73: {
                const auto rid = ins.operand & 0xffffffu;
                require((form == Violation || form == TooShort) && ins.operand >> 24 == 6 &&
                        rid && rid <= core.image.methods.size(), at);
                const auto& ctor = core.image.methods.at(rid - 1);
                Shape signature(core, {ctor.signature_offset, ctor.signature_size});
                require(ctor.name == ".ctor", at);
                if (form == TooShort) {
                    require(ctor.type == "System.ArgumentException" && signature.end({0x20, 2, 1, 0x0e, 0x0e}), at);
                    pop(Tag::String);
                    pop(Tag::String);
                } else {
                    require(ctor.type == "System.AccessViolationException" && signature.end({0x20, 0, 1}), at);
                }
                stack.push_back(Tag::Exception);
                break;
            }
            case 0x7a:
                pop(Tag::Exception);
                require((form == Violation || form == TooShort) && stack.empty() && i + 1 == fn.code.size(), at);
                edge.callee = form;
                returned = true;
                break;
            case 0x2d: case 0x3a:
                pop(Tag::Boolean);
                require(stack.empty() && ins.target > i && ins.target < fn.code.size() &&
                        ((supported(form) && fn.code[ins.target].op == 0x17) ||
                         (guard(form) && fn.code[ins.target].op == 0x2a)), at);
                break;
            case 0x28: {
                edge = call(form, ins.operand, at);
                switch (edge.action) {
                case Action::Invoke: {
                    const auto child = shape(edge.callee);
                    for (size_t n = child.arity; n; --n) {
                        // The admitted framework wrappers alone adapt the raw pointer argument to a byref.
                        const auto arg = child.args[n - 1];
                        pop(arg == Tag::ElementRef ? Tag::Pointer : arg);
                    }
                    if (child.result != Tag::Void) stack.push_back(child.result);
                    break;
                }
                case Action::AsRef: pop(Tag::ElementRef); stack.push_back(Tag::ElementRef); break;
                case Action::Add: pop(Tag::Offset); pop(Tag::ElementRef); stack.push_back(Tag::ElementRef); break;
                case Action::As: pop(Tag::ElementRef); stack.push_back(Tag::ByteRef); break;
                case Action::Read: pop(Tag::ByteRef); stack.push_back(data); break;
                case Action::Write: pop(data); pop(Tag::ByteRef); break;
                case Action::BitCast: pop(sig.args[0]); stack.push_back(sig.result); break;
                case Action::Handle: pop(Tag::Handle); stack.push_back(Tag::Type); break;
                case Action::Equal: pop(Tag::Type); pop(Tag::Type); stack.push_back(Tag::Boolean); break;
                case Action::Throw: pop(Tag::Resource); break;
                case Action::Message: stack.push_back(Tag::String); break;
                default: require(false, at);
                }
                break;
            }
            case 0x2a:
                if (node.result) pop(sig.result);
                require(stack.empty() && (i + 1 == fn.code.size() ||
                        (supported(form) && fn.code[i + 1].op == 0x17) ||
                        (form == Entry && graph.attempt() && fn.code[i + 1].op == 0x03)), at);
                returned = i + 1 == fn.code.size();
                break;
            default: require(false, at);
            }
            require(stack.size() <= 2 && stack.size() <= fn.method->max_stack, at);
        }
        require(returned, fn.method->il_offset);
    }
};

LinkedVectorIO::LinkedVectorIO(const Module& core, uint32_t owner, uint32_t vector, Request req,
                               uint32_t register_type, uint32_t element_type, uint32_t byte_type,
                               uint32_t span_type) : req_(req) {
    // Only the inspected CoreLib may pass its pointer argument to a byref helper.
    constexpr std::string_view release = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
    constexpr char digits[] = "0123456789abcdef";
    size_t i = 0;
    for (const auto b : core.image.sha256)
        if (release[i++] != digits[b >> 4] || release[i++] != digits[b & 15])
            throw metadata::ParseError{5, 0, "unsupported vector memory implementation"};
    Builder builder{*this, core, 0x02000000u | vector, register_type, element_type, byte_type, span_type};
    nodes_.resize(copy() ? End : portable() ? Length : req.width == 4 ? Aligned : Convert);
    nodes_[Entry].body.method = &builder.find(owner, Entry);
    builder.bind(Entry);
    if (portable()) {
        if (copy()) {
            builder.bind(Length);
            builder.bind(Count);
            builder.bind(Reference);
            if (!attempt()) builder.bind(TooShort);
        }
        if (req.mode == Mode::Raw) builder.bind(Helper);
        if (req.mode == Mode::NonTemporal) builder.bind(Aligned);
        builder.bind(Guard);
        builder.bind(Supported);
        if (req.mode == Mode::Aligned || req.mode == Mode::NonTemporal) {
            builder.bind(Alignment);
            builder.bind(Count);
            builder.bind(ByteGuard);
            builder.bind(ByteSupported);
            builder.bind(Violation);
        }
        return;
    }
    if (req.width == 4) {
        builder.bind(Convert);
        builder.bind(Memory);
    }
    builder.bind(Helper);
    if (req.width == 4) {
        builder.bind(Guard);
        builder.bind(Supported);
    }
}

uint32_t LinkedVectorIO::execute(FrameBlocks& blocks, Geometry& geometry, uint32_t block, uint32_t offset,
                                 uint32_t value, uint64_t& budget, uint32_t depth, Observer trace,
                                 VectorValues& vectors, const SpanView& view, uint64_t displacement,
                                 const LaneWriter& store) const {
    struct Operand { uint32_t id, index; };
    using Slots = std::array<Operand, 3>;
    const auto run = [&](const auto& self, const Node& node, Slots args, uint32_t frames) -> Operand {
        const auto& fn = node.body;
        Slots stack{};
        size_t top = 0;
        for (size_t pc = 0; pc < fn.code.size();) {
            const auto& edge = node.edges[pc];
            const auto& ins = fn.code[pc++];
            if (!budget) throw StorageError{7, "vector memory instruction budget"};
            --budget;
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: stack[top++] = args[ins.op - 2]; break;
            case 0x0f: stack[top++] = args[ins.operand]; break;
            case 0x7b:
                if (edge.callee == Length) stack[top - 1] = {view.length, 0};
                break;
            case 0x2f: {
                const auto count = stack[--top].id;
                if (stack[--top].id >= count) pc = ins.target;
                break;
            }
            case 0x10: args[ins.operand] = stack[--top]; break;
            case 0xd0: case 0xfe1c: stack[top++] = {edge.type, 0}; break;
            case 0xe0: break; // Positive alignment, already represented without sign extension.
            case 0x5b: case 0x5e: {
                const auto divisor = stack[--top].id;
                if (!divisor) throw StorageError{3, "zero vector alignment"};
                auto& lhs = stack[top - 1];
                // Frame blocks have aligned logical bases. Only their byte offsets
                // participate in rem.un, never the host allocator's virtual addresses.
                lhs.id = ins.op == 0x5b ? lhs.id / divisor :
                    static_cast<uint32_t>((view.byte_offset + uint64_t{lhs.index} * view.element_size) % divisor);
                break;
            }
            case 0x2c:
                if (!stack[--top].id) pc = ins.target;
                break;
            case 0x72: stack[top++] = {ins.operand, 0}; break;
            case 0x73:
                // StorageError carries the managed exception type only.
                top = 1;
                stack[0] = {1, 0};
                break;
            case 0x7a:
                throw StorageError{6, edge.callee == TooShort ? "System.ArgumentException" :
                                                                 "System.AccessViolationException"};
            case 0x16: stack[top++] = {0, 0}; break;
            case 0x17: stack[top++] = {1, 0}; break;
            case 0x1f: stack[top++] = {ins.operand, 0}; break;
            case 0x2d: case 0x3a:
                if (stack[--top].id) pc = ins.target;
                break;
            case 0x28: case 0x71: case 0x81: {
                const auto action = edge.action;
                if (action == Action::Invoke) {
                    if (frames < 2) throw StorageError{7, "vector memory call depth"};
                    const auto& child = nodes_[edge.callee];
                    const auto& method = *child.body.method;
                    Slots inputs{};
                    for (size_t n = child.arity; n; --n) inputs[n - 1] = stack[--top];
                    if (trace) trace(image(), *fn.method, ins, method, "enter");
                    Operand result{};
                    try {
                        result = self(self, child, inputs, frames - 1);
                    } catch (...) {
                        if (trace) trace(image(), *fn.method, ins, method, "unwind");
                        throw;
                    }
                    if (trace) trace(image(), *fn.method, ins, method, "return");
                    if (child.result) stack[top++] = result;
                } else if (action == Action::Equal) {
                    const auto right = stack[--top].id;
                    stack[top - 1].id = stack[top - 1].id == right ? 1u : 0u;
                } else if (action == Action::Throw) {
                    throw StorageError{6, "System.NotSupportedException"};
                } else if (action == Action::Message) {
                    stack[top++] = {ins.operand, 0};
                } else if (action == Action::Add) {
                    const auto delta = stack[--top];
                    auto& pointer = stack[top - 1];
                    if (delta.index || pointer.index > view.length || delta.id > view.length - pointer.index)
                        throw StorageError{5, "vector transfer exceeds managed storage"};
                    pointer.index += delta.id;
                } else if (action == Action::Read || action == Action::Write) {
                    const auto handle = action == Action::Write ? stack[--top].id : 0;
                    const auto location = stack[--top];
                    if (copy()) {
                        if (!store || location.index || action != Action::Write)
                            throw StorageError{3, "invalid vector span write"};
                        vectors.store_lanes(req_.vector.token, handle, view.element_size, view.length, store);
                        break;
                    }
                    if (portable()) {
                        const auto payload = vectors.transfer_lanes(req_.vector.token, action == Action::Read,
                                                                    handle, view, location.index);
                        if (action == Action::Read) stack[top++] = {payload, 0};
                        break;
                    }
                    // Check the entire unaligned range before changing even the first lane.
                    blocks.validate_i32_span(location.id, location.index, static_cast<int32_t>(req_.width));
                    if (action == Action::Read) {
                        Geometry::Components lanes{};
                        for (uint32_t n = 0; n < req_.width; ++n)
                            lanes[n] = static_cast<uint32_t>(blocks.read(location.id, location.index + 4 * n, 4));
                        if (geometry.values_.size() >= 1048576) throw StorageError{6, "System.OutOfMemoryException"};
                        stack[top++] = {static_cast<uint32_t>(geometry.values_.size()), 0};
                        geometry.values_.push_back(lanes);
                    } else {
                        if (handle >= geometry.values_.size()) throw StorageError{3, "invalid vector memory value"};
                        const auto& lanes = geometry.values_[handle];
                        for (uint32_t n = 0; n < req_.width; ++n)
                            blocks.write(location.id, location.index + 4 * n, 4, lanes[n]);
                    }
                } else if (action != Action::AsRef && action != Action::As && action != Action::BitCast &&
                           action != Action::Handle) {
                    throw StorageError{3, "invalid vector memory intrinsic"};
                }
                // Checked casts preserve the location or snapshot. A runtime type within
                // this single image retains the exact TypeDef identity of its handle.
                break;
            }
            case 0x2a: return node.result ? stack[0] : Operand{};
            default: throw StorageError{3, "invalid vector memory opcode"};
            }
        }
        throw StorageError{3, "missing vector memory return"};
    };
    const Operand location{block, portable() ? 0u : offset};
    Slots args{};
    const size_t position = load() ? 0u : 1u;
    if (!load()) args[0] = {value, 0};
    args[position] = location;
    if (indexed()) args[position + 1] = {static_cast<uint32_t>(displacement),
                                        static_cast<uint32_t>(displacement >> 32)};
    return run(run, nodes_[Entry], args, depth).id;
}

}  // namespace novaclr::vm::typed
