#ifndef NOVACLR_VM_TYPED_PARAMETER_DEFAULT_H
#define NOVACLR_VM_TYPED_PARAMETER_DEFAULT_H

#include "metadata/type_spec.h"
#include "metadata/user_string.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/linked_byte_move.h"

#include <algorithm>
#include <array>
#include <map>

namespace novaclr::vm::typed {

// The base accessors throw. Bind to the registered RuntimeParameterInfo
// overrides and retain their actual bodies, including MdConstant's switch
// and MetadataImport's managed wrapper. No metadata row is a global token.
class ParameterDefaultInvocation final {
public:
    enum class Request {
        Token, Flags, DeclaredKind, Literal, TextLength, Tag, Text, Empty, Box, DbNull, Missing,
        EnumType, EnumBox, Budget, Charge, AttributeTag, Argument, DateBox, DecimalBox,
        Resource, LiteralString, RaiseArgument, NoDefault, CacheNoDefault, ByRef
    };
    struct Statics {
        // Execution-local CoreLib fields used by the parameter graph. The
        // closed empty enumerator has a null array and a zero end index.
        std::array<uint32_t, 3> runtime_types{};
        uint32_t empty_index = 0;
        bool empty_ready = false;
    };
    template<class Read>
    struct Provider {
        const Read& read;
        Statics& statics;
    };
    static bool candidate(std::string_view name) {
        return name == "get_DefaultValue" || name == "get_RawDefaultValue" || name == "get_HasDefaultValue";
    }

    ParameterDefaultInvocation(const Module& core, const Method& slot) : core_(core), key_(slot.token) {
        const bool boolean = slot.name == "get_HasDefaultValue";
        require(slot.type == "System.Reflection.ParameterInfo" && candidate(slot.name) &&
                (slot.flags & 0x457u) == 0x46 && slot.calling_convention == 0x20 && !slot.parameter_count &&
                Shape(core, {slot.signature_offset, slot.signature_size}).end({0x20, 0, uint8_t(boolean ? 2 : 28)}));
        bind(key_, 1);
        require(bodies_.at(key_).method->type == "System.Reflection.RuntimeParameterInfo");
    }

    // This is the same helper used by MethodBaseInvoker.CheckArguments.
    // Resolve it in the selected CoreLib, including its two exact input types.
    explicit ParameterDefaultInvocation(const Module& core) : core_(core), key_(0), missing_(true) {
        key_ = attribute_method("System.Reflection.MethodBase", "HandleTypeMissing", [&](Shape sig) {
            uint32_t parameter = 0, type = 0;
            return sig.take({0, 2, 28, 18}) && sig.type_def(parameter) &&
                   named(parameter, "System.Reflection", "ParameterInfo") && sig.take({18}) &&
                   sig.type_def(type) && named(type, "System", "RuntimeType") && sig.end();
        });
        bind(key_, 1);
        require(bodies_.count(key_) && entry().flags == 0x93 && !entry().impl_flags &&
                entry().parameter_count == 2, "invalid Type.Missing handler");
    }

    std::u16string literal(uint32_t token) const {
        return metadata::UserStringHeap(core_.pe).read(token, 0, 1024);
    }

    const Module& module() const { return core_; }
    const Image& image() const { return core_.image; }
    const Method& entry() const { return *bodies_.at(key_).method; }
    size_t bytes() const { return bytes_; }
    size_t depth() const { return depth_; }

    template<class Value, class Tick, class Event, class Read>
    Value execute(Value receiver, const std::vector<Value>&, Tick tick, Event event, Read read) const;

private:
    enum class Service {
        Body, Metadata, String, ContainsReferences, Retype, ReadByte, Move,
        Attributes, AttributeData, GenericVariable, ArrayView, ExposedAddress, Resource
    };
    struct Body {
        const Method* method;
        Service service;
        std::vector<Instruction> code;
        uint32_t argument;
        Handler cleanup{};
    };
    const Module& core_;
    uint32_t key_;
    bool missing_ = false;
    std::map<uint32_t, Body> bodies_;
    std::map<uint32_t, uint32_t> fields_;
    std::unique_ptr<LinkedByteMove> move_;
    uint32_t enum_base_ = 0;
    uint32_t empty_initializer_ = 0, empty_field_ = 0, runtime_initializer_ = 0;
    std::array<uint32_t, 3> attribute_ctors_{};
    size_t bytes_ = 0;
    size_t depth_ = 0;

    static void require(bool valid, const char* reason = "unsupported parameter default graph") {
        if (!valid) throw metadata::ParseError{5, 0, reason};
    }
    static uint32_t row(uint32_t token) { return token & 0xffffffu; }

    bool named(uint32_t token, std::string_view ns, std::string_view name) const {
        const auto& t = core_.tables;
        return token >> 24 == 2 && row(token) && row(token) <= t.count(2) &&
               t.string(t.get(2, row(token), 1)) == name && t.string(t.get(2, row(token), 2)) == ns;
    }
    uint32_t parent(uint32_t token) const {
        const auto coded = core_.tables.get(2, row(token), 3);
        if (!coded) return 0;
        require((coded & 3u) == 0 && (coded >> 2) <= core_.tables.count(2));
        return 0x02000000u | (coded >> 2);
    }
    const Method& override_method(const Method& slot, std::string_view type) const {
        require((slot.flags & 0x50u) == 0x40u);
        const auto* bytes = image().bytes.data();
        const auto declaration = core_.owners.at(slot.token);
        const Method* body = nullptr;
        for (const auto& m : image().methods) {
            if (m.type != type || m.name != slot.name || (m.flags & 0x157u) != 0x46u ||
                m.signature_size != slot.signature_size ||
                !std::equal(bytes + slot.signature_offset, bytes + slot.signature_offset + slot.signature_size,
                            bytes + m.signature_offset)) continue;
            auto current = core_.owners.at(m.token);
            for (unsigned i = 0; current && current != declaration && i < 4; ++i) current = parent(current);
            require(!body && current == declaration);
            body = &m;
        }
        require(body != nullptr, "missing runtime parameter override");
        return *body;
    }

#include "vm/typed/parameter_enum_bind.inc"
#include "vm/typed/parameter_attribute_bind.inc"

    static bool approved(const Method& m) {
        const auto& type = m.type;
        const auto& name = m.name;
        if (type == "System.Reflection.RuntimeParameterInfo")
            return candidate(name) || name == "GetDefaultValue" || name == "TryGetDefaultValueInternal";
        if (type == "System.Reflection.ParameterInfo")
            return name == "get_IsOptional" || name == "get_Attributes" || name == "get_ParameterType";
        if (type == "System.Reflection.MetadataToken") return name == "IsNullToken";
        if (type == "System.Reflection.MdConstant") return name == "GetValue";
        if (type == "System.Reflection.MetadataImport")
            return name == "GetDefaultValue" || name == "ThrowBadImageExceptionForHR" ||
                   name == "ConvertMetadataStringPermitInvalidContent";
        if (type == "System.RuntimeTypeHandle")
            return name == ".ctor" || name == "GetRuntimeType" || name == "get_Value" || name == "ToIntPtr" ||
                   name == "IsNullHandle";
        if (type == "System.Runtime.CompilerServices.TypeHandle")
            return name == ".ctor" || name == "get_IsTypeDesc" || name == "AsMethodTable" || name == "TypeHandleOf";
        if (type == "System.RuntimeType")
            return name == "get_IsEnum" || name == "GetNativeTypeHandle" || name == "get_TypeHandle" ||
                   name == "get_IsActualEnum" || name == "Box" || name == "GetOrCreateCacheEntry" ||
                   name == "get_Cache";
        if (type == "System.Enum") return name == "ToObject" || name == "InternalBoxEnum" ||
                                           name == "ValidateRuntimeType";
        if (type == "System.ArgumentNullException") return name == "ThrowIfNull";
        if (type == "System.ReadOnlySpan`1") return name == ".ctor" || name == "get_Length";
        if (type == "System.Runtime.InteropServices.MemoryMarshal") return name == "AsBytes" || name == "GetReference";
        if (type == "System.Runtime.InteropServices.GCHandle") return name == "InternalGet";
        if (type == "System.Runtime.CompilerServices.RuntimeHelpers") return name == "Box" || name == "GetRawData";
        if (type == "System.Runtime.CompilerServices.MethodTable") return name == "get_ContainsGCPointers";
        if (type == "System.RuntimeType+BoxCache") return name == "Box";
        if (type == "System.RuntimeType+IGenericCacheEntry`1") return name == "GetOrCreate";
        if (type == "System.RuntimeType+RuntimeTypeCache") return name == "get_GenericCache";
        if (type == "System.Type") return name == "GetTypeFromHandle" || name == "op_Equality";
        return type == "System.GC" && name == "KeepAlive";
    }

    bool missing_body(const Method& fn, Shape sig) const {
        if (!missing_) return false;
        if (fn.token == key_) return true;
        if (fn.type == "System.RuntimeType" && fn.name == "get_IsNullableOfT")
            return sig.end({0x20, 0, 2});
        if (fn.type == "System.Runtime.CompilerServices.MethodTable" && fn.name == "get_IsNullable")
            return sig.end({0x20, 0, 2});
        if (fn.type == "System.SR" && fn.name == "get_Arg_VarMissNull")
            return fn.flags == 0x893 && sig.end({0, 0, 14});
        if (fn.type == "System.Exception" && fn.name == "set_HResult")
            return sig.end({0x20, 1, 1, 8});
        if (fn.name != ".ctor" || fn.flags != 0x1886) return false;
        if (fn.type == "System.ArgumentException") return sig.end({0x20, 2, 1, 14, 14});
        if (fn.type == "System.SystemException") return sig.end({0x20, 1, 1, 14});
        return fn.type == "System.Exception" && (sig.end({0x20, 0, 1}) || sig.end({0x20, 1, 1, 14}));
    }

    static constexpr std::array<std::string_view, 3> runtime_fields{"ValueType", "ObjectType", "StringType"};

    size_t runtime_slot(uint32_t token) const {
        const auto& t = core_.tables;
        if (token >> 24 != 4 || !named(core_.owners.at(token), "System", "RuntimeType") ||
            (t.get(4, row(token), 0) & 0x30u) != 0x30u) return runtime_fields.size();
        const auto name = t.string(t.get(4, row(token), 1));
        for (size_t i = 0; i < runtime_fields.size(); ++i)
            if (name == runtime_fields[i]) return i;
        return runtime_fields.size();
    }

    void bind_initializer(const Method& caller, const Instruction& op, uint32_t argument, size_t level) {
        const auto match = [](Shape sig) { return sig.end({0, 0, 1}); };
        if (op.operand >> 24 == 10 && caller.type == "System.SZArrayHelper" && caller.name == "GetEnumerator") {
            uint32_t field_arg = 0;
            const auto field = enum_member(op.operand, argument, field_arg, true);
            const auto& t = core_.tables;
            require(field && field_arg == argument && named(field_arg, reflection_ns, "CustomAttributeData") &&
                    t.string(t.get(4, row(field), 1)) == "Empty" && (t.get(4, row(field), 0) & 0x30u) == 0x30u);
            empty_field_ = field;
            fields_.emplace(op.operand, field);
            empty_initializer_ = attribute_method("System.SZGenericArrayEnumerator`1", ".cctor", match);
            bind(empty_initializer_, level + 1, field_arg);
        } else if (!runtime_initializer_ && runtime_slot(op.operand) < runtime_fields.size()) {
            runtime_initializer_ = attribute_method("System.RuntimeType", ".cctor", match);
            bind(runtime_initializer_, level + 1);
        }
    }

    void bind(uint32_t key, size_t level, uint32_t context = 0) {
        // The additional closed attribute and array bodies share the existing
        // 8 KiB IL budget with the enum graph.
        require(level <= 24 && bodies_.size() < 128);
        depth_ = std::max(depth_, level);
        if (bodies_.count(key)) return;
        uint32_t token = key, argument = 0;
        if (key >> 24 == 43) {
            token = enum_spec(key, context, argument);
        } else if (key >> 24 == 10) {
            token = enum_member(key, context, argument, false);
            if (!token) token = attribute_member(key, context, argument);
        }
        if (token >> 24 != 6) return;
        const auto& declaration = image().methods.at(row(token) - 1);
        require(declaration.token == token);
        const bool nested = missing_ && declaration.type == "System.Reflection.ParameterInfo" &&
                            declaration.name == "get_DefaultValue";
        if (nested) require((declaration.flags & 0x457u) == 0x46 &&
            Shape(core_, {declaration.signature_offset, declaration.signature_size}).end({0x20, 0, 28}));
        const bool parameter = (!missing_ && key == key_) || nested;
        const auto& fn = parameter ? override_method(declaration, "System.Reflection.RuntimeParameterInfo") :
            declaration.type == "System.Type" &&
                (declaration.name == "get_TypeHandle" || declaration.name == "get_IsEnum" ||
                 declaration.name == "IsSubclassOf") ?
                override_method(declaration, "System.RuntimeType") : attribute_override(declaration);
        Shape sig(core_, {fn.signature_offset, fn.signature_size});
        if (enum_service(key, level, fn, argument, sig) || attribute_service(key, level, fn, sig)) return;
        if (missing_ && fn.type == "System.SR" && fn.name == "GetResourceString" &&
            fn.flags == 0x93 && fn.il_size && !fn.impl_flags && sig.end({0, 1, 14, 14})) {
            bodies_.emplace(key, Body{&fn, Service::Resource, {}, 0});
            return;
        }
        if (fn.type == "System.Reflection.MetadataImport" && fn.name == "GetDefaultValue" && (fn.flags & 16u)) {
            require(!fn.rva && !fn.il_size && (fn.impl_flags & 0x1000u) &&
                    sig.end({0, 6, 8, 0x18, 8, 0x10, 10, 0x10, 15, 3, 0x10, 8, 0x10, 8}),
                    "unsupported metadata default import");
            bodies_.emplace(key, Body{&fn, Service::Metadata, {}, 0});
            return;
        }
        if (fn.type == "System.String" && fn.name == ".ctor" && sig.end({0x20, 3, 1, 15, 3, 8, 8})) {
            bodies_.emplace(key, Body{&fn, Service::String, {}, 0});
            return;
        }
        // A taken edge must be in this closed graph.
        if (key == empty_initializer_ || key == runtime_initializer_) {
            require(fn.flags == 0x1891 && !fn.impl_flags && fn.name == ".cctor" && sig.end({0, 0, 1}));
            argument = context;
        } else if (!approved(fn) && !attribute_body(fn, sig, argument) && !missing_body(fn, sig)) return;
        require(fn.il_size && fn.il_size <= 1024 && fn.max_stack <= 16 &&
                fn.local_count <= 8 && fn.parameter_count < 8 && bytes_ + fn.il_size <= 8192,
                "unsupported parameter default method shape");
        Function body;
        body.method = &fn;
        decode(core_, body);
        Handler cleanup{};
        if (fn.has_sections) {
            require(fn.type == "System.Reflection.RuntimeParameterInfo" &&
                    fn.name == "GetDefaultValueFromCustomAttributeData");
            decode_handlers(core_, body);
            require(body.handlers.size() == 1);
            cleanup = body.handlers.front();
            require(!cleanup.catch_type && cleanup.filter == UINT32_MAX && !cleanup.fault &&
                    cleanup.end == cleanup.handler && cleanup.handler_end > cleanup.handler &&
                    body.code.at(cleanup.handler_end - 1).op == 0xdc);
        }
        bytes_ += fn.il_size;
        const auto saved = bodies_.emplace(key, Body{&fn, Service::Body, std::move(body.code), argument, cleanup});
        for (const auto& op : saved.first->second.code) {
            require(!op.tail && !op.read_only && !op.is_volatile && !op.alignment);
            if (op.constraint) {
                if (fn.name == "GetOrCreate" && op.op == 0x28) continue;
                require(fn.type == "System.ArgumentOutOfRangeException" && fn.name == "ThrowIfGreaterThan" &&
                        op.op == 0x6f && argument == 8 && op.constraint >> 24 == 27);
                const auto type = metadata::read_type_spec(core_.pe, core_.tables, op.constraint, {0, 1});
                require(type.type.kind == metadata::ElementType::MethodVar && !type.type.variable);
            }
            if (op.op == 0x28 || op.op == 0x6f || op.op == 0x73) bind(op.operand, level + 1, argument);
            if (op.op == 0x7e) bind_initializer(fn, op, argument, level);
            if (op.op == 0x80 && key == empty_initializer_) {
                uint32_t field_arg = 0;
                require(op.operand >> 24 == 10 && enum_member(op.operand, argument, field_arg, true) == empty_field_ &&
                        field_arg == argument);
                fields_.emplace(op.operand, empty_field_);
            }
            if ((op.op == 0x7b || op.op == 0x7d) && op.operand >> 24 == 10) {
                uint32_t field_arg = 0;
                const auto field = enum_member(op.operand, argument, field_arg, true);
                require(field != 0);
                fields_.emplace(op.operand, field);
            }
            if (op.op == 0x72) metadata::UserStringHeap(core_.pe).payload(op.operand, fn.il_offset + op.il);
            if (op.op == 0x29) require(fn.type == "System.RuntimeType+BoxCache" && fn.name == "Box" &&
                (op.operand >> 24) == 17 && Shape(core_, core_.tables.blob(
                    core_.tables.get(17, row(op.operand), 0))).end({0, 1, 28, 15, 1}));
        }
    }

    Kind primitive(uint32_t token) const {
        static constexpr std::pair<std::string_view, Kind> kinds[] = {
            {"Boolean", Kind::Boolean}, {"Char", Kind::Character}, {"SByte", Kind::I8}, {"Byte", Kind::U8},
            {"Int16", Kind::I16}, {"UInt16", Kind::U16}, {"Int32", Kind::I32}, {"UInt32", Kind::U32},
            {"Int64", Kind::I64}, {"UInt64", Kind::U64}, {"Single", Kind::F32}, {"Double", Kind::F64},
            {"String", Kind::String}, {"Object", Kind::Object},
            {"Decimal", Kind::Decimal}, {"DateTime", Kind::DateTime}
        };
        for (const auto& item : kinds) if (named(token, "System", item.first)) return item.second;
        return Kind::Void;
    }
};

}  // namespace novaclr::vm::typed

#endif
