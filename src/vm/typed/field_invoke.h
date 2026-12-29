#ifndef NOVACLR_VM_TYPED_FIELD_INVOKE_H
#define NOVACLR_VM_TYPED_FIELD_INVOKE_H

#include "metadata/field_data.h"
#include "metadata/type_spec.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// Execute original .NET 10.0.14 CoreLib IL for FieldInfo metadata properties,
// equality, GetRawConstantValue, GetValue, SetValue and MemberInfo overrides
// on FieldInfo receivers. Only true CLR InternalCalls, QCall P/Invokes and
// calli allocation/boxing stubs remain at the VM service boundary.
class FieldInvocation final {
public:
    static constexpr uint32_t operation = 0x53000004u;

    enum class Request : uint32_t {
        FieldAttributes,
        FieldToken,
        FieldIsLiteral,
        FieldName,
        FieldType,
        FieldDeclaringType,
        FieldReflectedType,
        FieldModule,
        FieldSameRef,
        FieldAccessorGet,
        FieldAccessorSet,
        ConstantTag,
        ConstantBits,
        ConstantText,
        ConstantTextLength,
        EmptyString,
        DbNull,
        LiteralString,
        ResourceString,
        FormatMessage1,
        FormatMessage2,
        FormatMessage3,
        ObjectType,
        IsInstanceOf,
        TypeElement,
        TypeBase,
        TypeIsValueType,
        TypeIsEnum,
        TypeEnumUnderlying,
        TypeIsAssignableTo,
        TypeName,
        AllocateDefaultValue,
        BoxPrimitive,
        BoxEnum,
        ConvertPrimitive,
        LiveGet,
        LiveSet,
        RaiseException,
    };

    enum class Fault : uint32_t {
        Target = 1,
        Argument = 2,
        FieldAccess = 3,
        InvalidOperation = 4,
        NotSupported = 5,
        ArgumentNull = 6,
    };

    static bool field_candidate(std::string_view name) {
        return name == "get_Attributes" || name == "get_FieldType" || name == "get_MemberType" ||
               name == "get_IsInitOnly" || name == "get_IsLiteral" || name == "get_IsNotSerialized" ||
               name == "get_IsPinvokeImpl" || name == "get_IsSpecialName" || name == "get_IsStatic" ||
               name == "get_IsAssembly" || name == "get_IsFamily" || name == "get_IsFamilyAndAssembly" ||
               name == "get_IsFamilyOrAssembly" || name == "get_IsPrivate" || name == "get_IsPublic" ||
               name == "op_Equality" || name == "op_Inequality" ||
               name == "GetRawConstantValue" || name == "GetValue" || name == "SetValue";
    }

    static bool member_candidate(std::string_view name) {
        return name == "get_Name" || name == "get_DeclaringType" || name == "get_ReflectedType" ||
               name == "get_MetadataToken" || name == "get_Module";
    }

    FieldInvocation(const Module& core, uint32_t token) : core_(core) {
        // Pin the exact x64 .NET 10.0.14 CoreLib image.
        constexpr std::string_view digest = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28";
        constexpr auto hex = "0123456789abcdef";
        for (size_t i = 0; i < core.image.sha256.size(); ++i) {
            const auto b = core.image.sha256[i];
            require(digest[i * 2] == hex[b >> 4] && digest[i * 2 + 1] == hex[b & 15], "unsupported field CoreLib");
        }

        const auto& slot = definition(token);
        entry_slot_ = &slot;
        is_virtual_ = (slot.flags & 0x40u) != 0;
        is_static_ = (slot.flags & 0x10u) != 0;
        is_member_ = slot.type == "System.Reflection.MemberInfo";
        require(slot.type == "System.Reflection.FieldInfo" || is_member_, "unexpected field entry owner");
        require(is_member_ ? member_candidate(slot.name) : field_candidate(slot.name), "unexpected field entry name");

        md_field_type_ = find_type("System.Reflection", "MdFieldInfo");
        rt_field_type_ = find_type("System.Reflection", "RtFieldInfo");
        runtime_field_type_ = find_type("System.Reflection", "RuntimeFieldInfo");
        field_info_type_ = find_type("System.Reflection", "FieldInfo");
        runtime_type_ = find_type("System", "RuntimeType");
        value_type_token_ = find_type("System", "ValueType");
        default_binder_type_ = find_type("System", "DefaultBinder");
        enum_type_ = find_type("System", "Enum");
        intptr_type_ = find_type("System", "IntPtr");
        char_type_ = find_type("System", "Char");
        datetime_type_ = find_type("System", "DateTime");
        md_utf8_type_ = find_type("System", "MdUtf8String");
        target_ex_type_ = find_type("System.Reflection", "TargetException");
        arg_ex_type_ = find_type("System", "ArgumentException");
        arg_null_ex_type_ = find_type("System", "ArgumentNullException");
        field_access_ex_type_ = find_type("System", "FieldAccessException");
        invalid_op_ex_type_ = find_type("System", "InvalidOperationException");
        not_sup_ex_type_ = find_type("System", "NotSupportedException");

        index_primitives();
        bind_slot(slot, 0);
        // Also ensure static Enum..cctor is available if Enum.InternalGetUnderlyingType is reached.
        enum_cctor_token_ = find_method("System.Enum", ".cctor", {0, 0, 1});
        if (bodies_.count(find_method("System.Enum", "InternalGetUnderlyingType", {0, 1, 0x12, 0x82, 0xd4, 0x12, 0x82, 0xd4}))) {
            bind_method(enum_cctor_token_, 1);
            const auto& init = bodies_.at(enum_cctor_token_).code;
            require(init.size() >= 2 && init[init.size() - 2].op == 0x80 && init.back().op == 0x2a);
            enum_types_field_ = init[init.size() - 2].operand;
        }
        require(!root_md_ || bodies_.count(root_md_));
        require(!root_rt_ || bodies_.count(root_rt_));
        require(root_md_ || root_rt_ || bodies_.count(root_direct_));
    }

    const Image& image() const { return core_.image; }
    const Module& module() const { return core_; }
    const Method& entry() const {
        if (root_direct_) return *bodies_.at(root_direct_).method;
        return *entry_slot_;
    }
    const Method& dispatch_entry(bool is_literal) const {
        if (root_direct_) return *bodies_.at(root_direct_).method;
        return *bodies_.at(is_literal ? root_md_ : root_rt_).method;
    }
    bool is_virtual() const { return is_virtual_; }
    bool is_static() const { return is_static_; }
    bool needs_storage() const {
        return entry_slot_->type == "System.Reflection.FieldInfo" &&
               (entry_slot_->name == "GetValue" || entry_slot_->name == "SetValue");
    }
    size_t bytes() const { return bytes_; }
    size_t depth() const { return depth_; }

    Call call(uint32_t token) const {
        constexpr Type field{Kind::FieldInfo}, object{Kind::Object}, integer{Kind::I32}, type{Kind::RuntimeType};
        const auto& name = entry_slot_->name;
        if (name == "op_Equality" || name == "op_Inequality") {
            return {{integer, {field, field}, false}, {}, token, Builtin::ImageQuery, operation};
        }
        if (name == "get_FieldType") {
            return {{type, {}, true}, field, token, Builtin::ImageQuery, operation};
        }
        if (name == "GetRawConstantValue") {
            return {{object, {}, true}, field, token, Builtin::ImageQuery, operation};
        }
        if (name == "GetValue") {
            return {{object, {object}, true}, field, token, Builtin::ImageQuery, operation};
        }
        if (name == "SetValue") {
            if (entry_slot_->parameter_count == 2) {
                return {{{Kind::Void}, {object, object}, true}, field, token, Builtin::ImageQuery, operation};
            }
            return {{{Kind::Void}, {object, object, integer, object, object}, true}, field, token,
                    Builtin::ImageQuery, operation};
        }
        // Boolean flag getters, get_Attributes, get_MemberType
        return {{integer, {}, true}, field, token, Builtin::ImageQuery, operation};
    }

    template<class Value, class Tick, class Event, class Read>
    Value execute(Value receiver, const std::vector<Value>& args, Tick tick, Event event, Read read) const {
        enum class Tag {
            Word, Null, Field, Object, Type, String, Module, Import, Signature, ConstArray,
            Utf8, Accessor, Handle, Address, Exception, Binder, Array, WideSpan, SpanElem,
            ObjectHandle, QCallType, MethodTable, Auxiliary, Exposed
        };
        struct Cell {
            uint64_t bits;
            Tag tag;
            uint32_t aux;
            Cell(uint64_t b = 0, Tag t = Tag::Word, uint32_t a = 0) : bits(b), tag(t), aux(a) {}
        };
        struct ExceptionDraft {
            Fault fault = Fault::InvalidOperation;
            uint32_t message = 0;
            uint32_t hresult = 0;
        };

        const auto reject = [](bool ok, const char* msg = "unsupported field reflection instruction") {
            if (!ok) throw StorageError{5, msg};
        };
        const auto& t = core_.tables;
        constexpr size_t width = 28;
        std::vector<Cell> regs(width * (depth_ + 8));
        std::vector<ExceptionDraft> exceptions;
        std::vector<std::vector<Cell>> arrays{{}};
        std::vector<std::pair<uint32_t, uint32_t>> signatures;
        std::map<uint32_t, uint32_t> cached_types;
        std::map<uint32_t, uint32_t> cached_names;
        Cell default_binder{0, Tag::Null, 0};
        uint32_t enum_table_id = 0;
        uint32_t widen_table_id = 0;
        std::vector<Value> managed_values;
        managed_values.push_back(Value{});

        const auto intern_value = [&](Value v) -> Cell {
            if (!v.bits && (v.kind == Kind::Null || v.kind == Kind::Object || v.kind == Kind::String ||
                            v.kind == Kind::Array || v.kind == Kind::ObjectArray || v.kind == Kind::StringArray))
                return {0, Tag::Null, 0};
            const auto id = static_cast<uint32_t>(managed_values.size());
            managed_values.push_back(v);
            return {id, Tag::Object, static_cast<uint32_t>(v.kind)};
        };
        const auto to_value = [&](Cell c) -> Value {
            if (c.tag == Tag::Null || !c.bits) return Value{0, Kind::Null};
            if (c.tag == Tag::Object) {
                reject(c.bits < managed_values.size());
                return managed_values[static_cast<size_t>(c.bits)];
            }
            if (c.tag == Tag::String) return Value{static_cast<uint32_t>(c.bits), Kind::String};
            if (c.tag == Tag::Type) return Value{static_cast<uint32_t>(c.bits), Kind::RuntimeType};
            if (c.tag == Tag::Module) return Value{static_cast<uint32_t>(c.bits), Kind::RuntimeModule};
            if (c.tag == Tag::Word) return Value::number(static_cast<int32_t>(c.bits));
            reject(false, "invalid field reflection return value");
            return {};
        };

        const auto address = [](size_t slot) { return Cell{slot + 1, Tag::Address, 0}; };
        const auto ref_slot = [&](Cell c) -> Cell& {
            reject(c.tag == Tag::Address && c.bits && c.bits <= regs.size());
            return regs[static_cast<size_t>(c.bits) - 1];
        };
        const auto deref = [&](Cell c) { return c.tag == Tag::Address ? ref_slot(c) : c; };

        const auto is_literal_field = [&](uint64_t fid) -> bool {
            return read(Request::FieldIsLiteral, fid, 0, 0, nullptr) != 0;
        };

        const auto field_info = [&](uint32_t token, uint32_t& owner, std::string_view& name, bool is_static) {
            const auto rid = row(token);
            reject((token >> 24) == 4 && rid && rid <= t.count(4) &&
                   ((t.get(4, rid, 0) & 0x10u) != 0) == is_static);
            owner = core_.owners.at(token);
            name = t.string(t.get(4, rid, 1));
        };

        const auto load_field = [&](uint32_t token, Cell self) -> Cell {
            uint32_t owner = 0;
            std::string_view name;
            field_info(token, owner, name, false);
            const auto item = deref(self);
            if (item.tag == Tag::Field) {
                if (name == "m_fieldAttributes") {
                    return {read(Request::FieldAttributes, item.bits, 0, 0, nullptr), Tag::Word, 0};
                }
                if (name == "m_tkField") {
                    return {read(Request::FieldToken, item.bits, 0, 0, nullptr), Tag::Word, 0};
                }
                if (name == "m_fieldHandle") {
                    return {item.bits, Tag::Handle, 0};
                }
                if (name == "m_declaringType") {
                    return {read(Request::FieldDeclaringType, item.bits, 0, 0, nullptr), Tag::Type, 0};
                }
                if (name == "m_reflectedTypeCache") {
                    return {read(Request::FieldReflectedType, item.bits, 0, 0, nullptr), Tag::Type, 1};
                }
                if (name == "m_name") {
                    const auto it = cached_names.find(static_cast<uint32_t>(item.bits));
                    return it != cached_names.end() && it->second ? Cell{it->second, Tag::String, 0}
                                                                  : Cell{0, Tag::Null, 0};
                }
                if (name == "m_fieldType") {
                    const auto it = cached_types.find(static_cast<uint32_t>(item.bits));
                    return it != cached_types.end() && it->second ? Cell{it->second, Tag::Type, 0}
                                                                  : Cell{0, Tag::Null, 0};
                }
                if (name == "m_fieldAccessor") {
                    const auto st = read(Request::FieldAccessorGet, item.bits, 0, 0, nullptr);
                    return st ? Cell{item.bits, Tag::Accessor, static_cast<uint32_t>(st - 1)} : Cell{0, Tag::Null, 0};
                }
            }
            if (item.tag == Tag::Accessor) {
                if (name == "_fieldInfo") return {item.bits, Tag::Field, 0};
                if (name == "_fieldAccessType") {
                    const auto st = read(Request::FieldAccessorGet, item.bits, 0, 0, nullptr);
                    return {st ? (st - 1) : 0u, Tag::Word, 0};
                }
            }
            if (item.tag == Tag::Import && name == "m_metadataImport2") return {item.bits, Tag::Word, 0};
            if (item.tag == Tag::Signature) {
                reject(item.bits && item.bits <= signatures.size());
                const auto& sig = signatures[static_cast<size_t>(item.bits) - 1];
                if (name == "_returnTypeORfieldType" || name == "m_returnTypeORfieldType") return {sig.first, Tag::Type, 0};
                if (name == "_declaringType" || name == "m_declaringType") return {sig.second, Tag::Type, 0};
            }
            if (item.tag == Tag::ConstArray) {
                if (name == "m_constArray") return {item.bits, Tag::Word, 0};
                if (name == "m_length") return {1, Tag::Word, 0};
            }
            if (item.tag == Tag::Type) {
                if (name == "m_handle" || name == "m_type") return {item.bits, Tag::Type, 0};
                if (name == "m_asTAddr") return {item.bits << 2, Tag::MethodTable, 0};
                if (name == "m_isGlobal") return {0, Tag::Word, 0};
                if (name == "m_runtimeType") return {item.bits, Tag::Type, 0};
            }
            if (item.tag == Tag::Handle) {
                if (name == "m_handle" || name == "m_ptr") return item;
            }
            if (item.tag == Tag::MethodTable) {
                if (name == "m_asTAddr") return item;
                const auto tid = item.bits >> 2;
                if (name == "Flags") {
                    const auto is_val = read(Request::TypeIsValueType, tid, 0, 0, nullptr);
                    const auto is_enum = read(Request::TypeIsEnum, tid, 0, 0, nullptr);
                    const auto elem = read(Request::TypeElement, tid, 0, 0, nullptr);
                    const bool prim = elem >= 2 && elem <= 13 && !is_enum;
                    return {prim ? 0x60000u : is_val ? 0x40000u : 0u, Tag::Word, 0};
                }
                if (name == "ParentMethodTable") {
                    const auto base = read(Request::TypeBase, tid, 0, 0, nullptr);
                    return base ? Cell{base << 2, Tag::MethodTable, 0} : Cell{0, Tag::Null, 0};
                }
                if (name == "AuxiliaryData") {
                    return {tid, Tag::Auxiliary, 0};
                }
            }
            if (item.tag == Tag::WideSpan) {
                if (name == "_length") return {item.aux, Tag::Word, 0};
                if (name == "_reference") return {item.bits, Tag::SpanElem, 0};
            }
            if (item.tag == Tag::ObjectHandle && name == "_ptr") return {item.bits, Tag::Address, 0};
            if (item.tag == Tag::QCallType) {
                if (name == "_ptr") return {item.bits, Tag::Address, 0};
                if (name == "_handle") return {item.aux, Tag::Type, 0};
            }
            if (name == "Value" && (self.tag == Tag::Address || self.tag == Tag::SpanElem)) {
                return deref(self);
            }
            reject(false, "unsupported field reflection instance field load");
            return {};
        };

        const auto store_field = [&](uint32_t token, Cell self, Cell value) {
            uint32_t owner = 0;
            std::string_view name;
            field_info(token, owner, name, false);
            if (self.tag == Tag::Address) {
                auto& target = ref_slot(self);
                if (name == "m_metadataImport2") { target = {value.bits, Tag::Import, 0}; return; }
                if (name == "m_pStringHeap") { target = {value.bits, Tag::Utf8, target.aux}; return; }
                if (name == "m_StringHeapByteLength") { target.aux = static_cast<uint32_t>(value.bits); return; }
                if (name == "_ptr" && value.tag == Tag::Address) {
                    const bool qtype = core_.tables.string(core_.tables.get(2, row(owner), 1)) == "QCallTypeHandle";
                    target = {value.bits, qtype ? Tag::QCallType : Tag::ObjectHandle, target.aux};
                    return;
                }
                if (name == "_handle") { target.aux = static_cast<uint32_t>(value.bits); return; }
                if (name == "m_handle") {
                    target = {value.bits, value.tag == Tag::Handle ? Tag::Handle : Tag::Type, 0};
                    return;
                }
                if (name == "m_asTAddr") {
                    target = {value.tag == Tag::MethodTable ? value.bits : (value.bits << 2), Tag::MethodTable, 0};
                    return;
                }
                if (name == "m_type") {
                    target = {value.bits, Tag::Type, 0};
                    return;
                }
                if (name == "m_ptr") { target = {value.bits, Tag::Handle, 0}; return; }
                if (name == "_reference" && value.tag == Tag::SpanElem) {
                    target = {value.bits, Tag::WideSpan, target.aux};
                    return;
                }
                if (name == "_length" && target.tag == Tag::WideSpan) {
                    target.aux = static_cast<uint32_t>(value.bits);
                    return;
                }
                if (name == "_dateData") { target = {value.bits, Tag::Word, 0}; return; }
            }
            if (self.tag == Tag::Field) {
                if (name == "m_name") {
                    cached_names[static_cast<uint32_t>(self.bits)] = static_cast<uint32_t>(value.bits);
                    return;
                }
                if (name == "m_fieldType") {
                    cached_types[static_cast<uint32_t>(self.bits)] = static_cast<uint32_t>(value.bits);
                    return;
                }
                if (name == "m_fieldAccessor") {
                    if (value.tag == Tag::Accessor) {
                        const auto cur = read(Request::FieldAccessorGet, self.bits, 0, 0, nullptr);
                        if (!cur) read(Request::FieldAccessorSet, self.bits, value.aux + 1u, 0, nullptr);
                    }
                    return;
                }
            }
            if (self.tag == Tag::Accessor) {
                if (name == "_fieldInfo") return;
                if (name == "_fieldAccessType") {
                    read(Request::FieldAccessorSet, self.bits, value.bits + 1u, 0, nullptr);
                    return;
                }
            }
            if (self.tag == Tag::Signature && self.bits && self.bits <= signatures.size()) {
                if (name == "_declaringType" || name == "m_declaringType") {
                    signatures[static_cast<size_t>(self.bits) - 1].second = static_cast<uint32_t>(value.bits);
                    return;
                }
            }
            if (self.tag == Tag::Exception && self.bits && self.bits <= exceptions.size()) {
                auto& ex = exceptions[static_cast<size_t>(self.bits) - 1];
                if (name == "_message") { ex.message = static_cast<uint32_t>(value.bits); return; }
                if (name == "_HResult") { ex.hresult = static_cast<uint32_t>(value.bits); return; }
                if (name == "_xcode" || name == "_innerException") return;
            }
            reject(false, "unsupported field reflection field store");
        };

        const auto run = [&](const auto& recurse, const Body& body, size_t level) -> Cell {
            reject(level <= depth_ + 4, "field reflection recursion depth");
            const auto& fn = *body.method;
            const auto base = level * width;
            auto* locals_base = regs.data() + base;
            auto* fargs = locals_base;
            auto* flocals = locals_base + 8;

            // Leaf VM services (InternalCalls, QCall P/Invokes, calli allocator/boxer)
            switch (body.service) {
            case Service::Body: break;
            case Service::IsFastPathSupported:
                return {0, Tag::Word, 0}; // Route cleanly into CoreLib FieldAccessor SlowPath.
            case Service::GetToken:
                reject(fargs[0].tag == Tag::Handle || fargs[0].tag == Tag::Field);
                return {read(Request::FieldToken, fargs[0].bits, 0, 0, nullptr), Tag::Word, 0};
            case Service::GetUtf8Name:
                reject(fargs[0].tag == Tag::Handle || fargs[0].tag == Tag::Field);
                return {fargs[0].bits, Tag::Utf8, 0};
            case Service::GetApproxDeclaring:
                reject(fargs[0].tag == Tag::Handle || fargs[0].tag == Tag::Field);
                return {read(Request::FieldDeclaringType, fargs[0].bits, 0, 0, nullptr) << 2, Tag::MethodTable, 0};
            case Service::GetModuleIfExists:
                reject(fargs[0].tag == Tag::Type);
                return {read(Request::FieldModule, receiver.numeric().bits, fargs[0].bits, 0, nullptr), Tag::Module, 0};
            case Service::GetMetadataImport:
                return {fargs[0].bits, Tag::Word, 0};
            case Service::MdGetName:
                reject(fargs[2].tag == Tag::Address);
                ref_slot(fargs[2]) = {receiver.numeric().bits, Tag::Utf8, 0};
                return {0, Tag::Word, 0}; // S_OK
            case Service::MdGetSigOfFieldDef:
                reject(fargs[2].tag == Tag::Address);
                ref_slot(fargs[2]) = {receiver.numeric().bits, Tag::ConstArray, 0};
                return {0, Tag::Word, 0}; // S_OK
            case Service::MdUtf8ToString: {
                const auto u = deref(fargs[0]);
                reject(u.tag == Tag::Utf8);
                return {read(Request::FieldName, u.bits, 0, 0, nullptr), Tag::String, 0};
            }
            case Service::MdGetDefaultValue: {
                // (IntPtr scope, int token, out long rawValue, out char* str, out int len, out int corType) -> HR
                reject(fargs[2].tag == Tag::Address && fargs[3].tag == Tag::Address &&
                       fargs[4].tag == Tag::Address && fargs[5].tag == Tag::Address);
                const auto fid = receiver.numeric().bits;
                const auto tag = read(Request::ConstantTag, fid, 0, 0, nullptr);
                const auto bits = read(Request::ConstantBits, fid, 0, 0, nullptr);
                const auto slen = read(Request::ConstantTextLength, fid, 0, 0, nullptr);
                ref_slot(fargs[2]) = {bits, Tag::Word, 0};
                ref_slot(fargs[3]) = tag == 0x0eu ? Cell{fid, Tag::String, 0} : Cell{0, Tag::Null, 0};
                ref_slot(fargs[4]) = {slen, Tag::Word, 0};
                ref_slot(fargs[5]) = {tag, Tag::Word, 0};
                return {0, Tag::Word, 0}; // S_OK
            }
            case Service::StringCtorCharPtr: {
                // new string(char* ptr, int start, int len) inside MetadataImport.ConvertMetadataStringPermitInvalidContent
                return {read(Request::ConstantText, fargs[1].bits, 0, 0, nullptr), Tag::String, 0};
            }
            case Service::MdUtf8Len:
                return {1, Tag::Word, 0};
            case Service::SignatureInit: {
                // (ObjectHandleOnStack thisSig, void* pCorSig, int cCorSig, RuntimeFieldHandleInternal field, RuntimeMethodHandleInternal method)
                reject(fargs[0].tag == Tag::ObjectHandle);
                const auto sig_cell = ref_slot({fargs[0].bits, Tag::Address, 0});
                reject(sig_cell.tag == Tag::Signature && sig_cell.bits && sig_cell.bits <= signatures.size());
                const auto ftype = static_cast<uint32_t>(read(Request::FieldType, receiver.numeric().bits, 0, 0, nullptr));
                signatures[static_cast<size_t>(sig_cell.bits) - 1].first = ftype;
                return {};
            }
            case Service::LiveGet: {
                // RuntimeFieldHandle.<GetValue>g____PInvoke(IntPtr field, ObjectHandleOnStack instance, QCallTypeHandle fieldType, QCallTypeHandle declaringType, int* domainInitialized, ObjectHandleOnStack result)
                reject(fargs[1].tag == Tag::ObjectHandle && fargs[4].tag == Tag::Address && fargs[5].tag == Tag::ObjectHandle);
                const auto target_cell = ref_slot({fargs[1].bits, Tag::Address, 0});
                Value target_val = to_value(target_cell);
                Value out_val{};
                read(Request::LiveGet, fargs[0].bits, reinterpret_cast<uintptr_t>(&target_val),
                     reinterpret_cast<uintptr_t>(&out_val), nullptr);
                ref_slot(fargs[4]) = {1, Tag::Word, 0};
                ref_slot({fargs[5].bits, Tag::Address, 0}) = intern_value(out_val);
                return {};
            }
            case Service::LiveSet: {
                // RuntimeFieldHandle.<SetValue>g____PInvoke(IntPtr field, ObjectHandleOnStack instance, ObjectHandleOnStack value, QCallTypeHandle fieldType, QCallTypeHandle declaringType, int* domainInitialized)
                reject(fargs[1].tag == Tag::ObjectHandle && fargs[2].tag == Tag::ObjectHandle && fargs[5].tag == Tag::Address);
                Value target_val = to_value(ref_slot({fargs[1].bits, Tag::Address, 0}));
                Value assign_val = to_value(ref_slot({fargs[2].bits, Tag::Address, 0}));
                read(Request::LiveSet, fargs[0].bits, reinterpret_cast<uintptr_t>(&target_val),
                     reinterpret_cast<uintptr_t>(&assign_val), nullptr);
                ref_slot(fargs[5]) = {1, Tag::Word, 0};
                return {};
            }
            case Service::ContainsGenericVariables:
                return {0, Tag::Word, 0};
            case Service::GetCache:
                return {1, Tag::Word, 0};
            case Service::TypeHandleOf:
                return {uint64_t{body.aux} << 2, Tag::MethodTable, 0};
            case Service::SpanFromRef: {
                // Span<T>.ctor(ref T) -> write ref T into this span slot
                ref_slot(fargs[0]) = fargs[1];
                return {};
            }
            case Service::SpanIdentity:
                return fargs[0];
            case Service::IsInstanceOfPInvoke: {
                // CastHelpers.<IsInstanceOf_NoCacheLookup>g____PInvoke(void* toTypeHnd, int isCheck, ObjectHandleOnStack obj)
                reject(fargs[2].tag == Tag::ObjectHandle);
                Value obj_val = to_value(ref_slot({fargs[2].bits, Tag::Address, 0}));
                const auto tid = fargs[0].tag == Tag::MethodTable ? (fargs[0].bits >> 2) : fargs[0].bits;
                const auto ok = read(Request::IsInstanceOf, tid,
                                     reinterpret_cast<uintptr_t>(&obj_val), 0, nullptr);
                return {ok ? 1u : 0u, Tag::Word, 0};
            }
            case Service::GetMethodTable: {
                Value obj_val = to_value(fargs[0]);
                const auto tid = read(Request::ObjectType, reinterpret_cast<uintptr_t>(&obj_val), 0, 0, nullptr);
                return {tid << 2, Tag::MethodTable, 0};
            }
            case Service::ObjectGetType: {
                Value obj_val = to_value(fargs[0]);
                const auto tid = read(Request::ObjectType, reinterpret_cast<uintptr_t>(&obj_val), 0, 0, nullptr);
                return {tid, Tag::Type, 0};
            }
            case Service::GetCorElementType:
                return {read(Request::TypeElement,
                             fargs[0].tag == Tag::MethodTable ? (fargs[0].bits >> 2) : fargs[0].bits,
                             0, 0, nullptr), Tag::Word, 0};
            case Service::GetPrimitiveCorElementType:
                return {read(Request::TypeElement,
                             fargs[0].tag == Tag::MethodTable ? (fargs[0].bits >> 2) : fargs[0].bits,
                             0, 0, nullptr), Tag::Word, 0};
            case Service::GetUninitializedObject: {
                // CreateUninitializedCache.CreateUninitializedObject(RuntimeType)
                Value out_val{};
                read(Request::AllocateDefaultValue, fargs[1].bits, reinterpret_cast<uintptr_t>(&out_val), 0, nullptr);
                return intern_value(out_val);
            }
            case Service::BoxCacheBox: {
                // BoxCache.Box(RuntimeType, ref byte) -> boxed enum or value
                const auto payload = deref(fargs[2]);
                Value out_val{};
                read(Request::BoxEnum, fargs[1].bits, payload.bits, reinterpret_cast<uintptr_t>(&out_val), nullptr);
                return intern_value(out_val);
            }
            case Service::CanCastTo:
                return {read(Request::TypeIsAssignableTo,
                             fargs[0].tag == Tag::MethodTable ? (fargs[0].bits >> 2) : fargs[0].bits,
                             fargs[1].tag == Tag::MethodTable ? (fargs[1].bits >> 2) : fargs[1].bits,
                             0, nullptr) ? 1u : 0u,
                        Tag::Word, 0};
            case Service::CreateWidenSpan: {
                if (!widen_table_id) {
                    const auto field_tok = static_cast<uint32_t>(fargs[0].bits);
                    const auto fid = row(field_tok);
                    reject((field_tok >> 24) == 4 && fid && fid <= t.count(4));
                    uint32_t rva = 0;
                    size_t rva_off = 0;
                    for (uint32_t r = 1; r <= t.count(29); ++r) {
                        if (t.get(29, r, 1) == fid) {
                            rva = t.get(29, r, 0);
                            rva_off = t.offset(29, r, 0);
                            break;
                        }
                    }
                    reject(rva != 0, "missing widen table RVA");
                    const auto sig = t.blob(t.get(4, fid, 2));
                    const auto shape = metadata::decode_type_spec(
                        core_.image.bytes.data() + sig.offset + 1, sig.size - 1, sig.offset + 1,
                        {t.count(2), t.count(1), 0, 0});
                    reject(shape.kind == metadata::ElementType::ValueType && (shape.type_token >> 24) == 2);
                    const auto td_row = row(shape.type_token);
                    uint32_t pack = 0, byte_size = 0;
                    for (uint32_t r = 1; r <= t.count(15); ++r) {
                        if (t.get(15, r, 2) == td_row) {
                            pack = t.get(15, r, 0);
                            byte_size = t.get(15, r, 1);
                            break;
                        }
                    }
                    reject(pack == 2 && byte_size >= 2 && byte_size <= 64 && (byte_size & 1u) == 0,
                           "invalid widen table layout");
                    const auto mapped = core_.pe.map_payload_rva(rva, rva_off, "widen table RVA");
                    reject(mapped.size >= byte_size && mapped.offset + byte_size <= core_.image.bytes.size());
                    const auto* raw = core_.image.bytes.data() + mapped.offset;
                    widen_table_id = static_cast<uint32_t>(arrays.size());
                    std::vector<Cell> elems;
                    elems.reserve(byte_size / 2);
                    for (size_t i = 0; i + 1 < byte_size; i += 2) {
                        const uint32_t u16 = raw[i] | (uint32_t{raw[i + 1]} << 8);
                        elems.emplace_back(u16, Tag::Word, 0);
                    }
                    arrays.push_back(std::move(elems));
                }
                return {widen_table_id, Tag::WideSpan, static_cast<uint32_t>(arrays[widen_table_id].size())};
            }
            case Service::UnsafeAs:
            case Service::UnsafeAsRef:
            case Service::UnsafeAsPointer:
                return fargs[0];
            case Service::CompareExchangeObject: {
                reject(fargs[0].tag == Tag::Address);
                auto& slot = ref_slot(fargs[0]);
                const auto before = slot;
                if (before.bits == fargs[2].bits) slot = fargs[1];
                return before;
            }
            case Service::GetResourceString: {
                reject(fargs[0].tag == Tag::String);
                return {read(Request::ResourceString, fargs[0].bits, 0, 0, nullptr), Tag::String, 0};
            }
            case Service::SrFormat: {
                const auto fmt = fargs[0].bits;
                const auto to_str = [&](Cell c) -> uint32_t {
                    if (c.tag == Tag::String) return static_cast<uint32_t>(c.bits);
                    if (c.tag == Tag::Type) return static_cast<uint32_t>(read(Request::TypeName, c.bits, 1, 0, nullptr));
                    return static_cast<uint32_t>(read(Request::EmptyString, 0, 0, 0, nullptr));
                };
                if (fn.parameter_count == 2) {
                    return {read(Request::FormatMessage1, fmt, to_str(fargs[1]), 0, nullptr), Tag::String, 0};
                }
                if (fn.parameter_count == 3) {
                    return {read(Request::FormatMessage2, fmt, to_str(fargs[1]), to_str(fargs[2]), nullptr), Tag::String, 0};
                }
                const auto m2 = read(Request::FormatMessage2, fmt, to_str(fargs[1]), to_str(fargs[2]), nullptr);
                return {read(Request::FormatMessage3, m2, to_str(fargs[3]), 0, nullptr), Tag::String, 0};
            }
            case Service::ConvertPrimitive: {
                Value src_val = to_value(fargs[0]);
                const auto out_tag = body.aux;
                uint64_t out_bits = 0;
                read(Request::ConvertPrimitive, out_tag, reinterpret_cast<uintptr_t>(&src_val),
                     reinterpret_cast<uintptr_t>(&out_bits), nullptr);
                return {out_bits, Tag::Word, 0};
            }
            case Service::CastCacheTryGet:
                return {2, Tag::Word, 0}; // Cache miss -> falls into IsInstanceOfAny_NoCacheLookup!
            case Service::GetRawData:
                return fargs[0];
            case Service::Noop:
                return {};
            }

            std::array<Cell, 16> stack{};
            size_t top = 0;
            const auto push = [&](Cell c) {
                reject(top < fn.max_stack && top < stack.size(), "field IL stack overflow");
                stack[top++] = c;
            };
            const auto pop = [&]() {
                reject(top != 0, "field IL stack underflow");
                return stack[--top];
            };

            for (size_t pc = 0; pc < body.code.size();) {
                const auto& ins = body.code[pc++];
                tick(fn, ins);
                const auto op = ins.op;
                const auto id = ins.operand;
                if (op >= 0x15 && op <= 0x20) {
                    push({id, Tag::Word, 0});
                    continue;
                }
                switch (op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: push(fargs[id]); break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: push(flocals[id]); break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: flocals[id] = pop(); break;
                case 0x0f: push(address(base + id)); break;
                case 0x10: fargs[id] = pop(); break;
                case 0x12: push(address(base + 8 + id)); break;
                case 0x14: push({0, Tag::Null, 0}); break;
                case 0x21: push({ins.wide, Tag::Word, 0}); break;
                case 0x25: { const auto v = pop(); push(v); push(v); break; }
                case 0x26: pop(); break;
                case 0x2a: {
                    const auto res = returns(fn) ? pop() : Cell{};
                    reject(top == 0 && res.tag != Tag::Address, "unbalanced field return");
                    return res;
                }
                case 0x2b: case 0x38: pc = ins.target; break;
                case 0x2c: case 0x39: if (!pop().bits) pc = ins.target; break;
                case 0x2d: case 0x3a: if (pop().bits) pc = ins.target; break;
                case 0x2e: case 0x33: case 0x3b: case 0x40: {
                    const auto r = pop(), l = pop();
                    const bool eq = l.bits == r.bits && (!l.bits || l.tag == r.tag);
                    if ((op == 0x2e || op == 0x3b) ? eq : !eq) pc = ins.target;
                    break;
                }
                case 0x2f: case 0x30: case 0x31: case 0x32: case 0x34: case 0x35: case 0x36: case 0x37:
                case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x41: case 0x42: case 0x43: case 0x44: {
                    const auto r = pop(), l = pop();
                    const auto base_op = op > 0x37 ? op - 13u : op;
                    const auto sl = static_cast<int64_t>(l.bits), sr = static_cast<int64_t>(r.bits);
                    const bool taken =
                        base_op == 0x2f ? sl >= sr :
                        base_op == 0x30 ? sl > sr :
                        base_op == 0x31 ? sl <= sr :
                        base_op == 0x32 ? sl < sr :
                        base_op == 0x34 ? l.bits >= r.bits :
                        base_op == 0x35 ? l.bits > r.bits :
                        base_op == 0x36 ? l.bits <= r.bits : l.bits < r.bits;
                    if (taken) pc = ins.target;
                    break;
                }
                case 0x45: {
                    const auto idx = pop().bits;
                    if (idx < ins.targets.size()) pc = ins.targets[static_cast<size_t>(idx)];
                    break;
                }
                case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b:
                case 0x4c: case 0x4d: case 0x4e: case 0x4f: case 0x50: {
                    const auto ptr = pop();
                    if (ptr.tag == Tag::Exposed && op == 0x50) {
                        push({ptr.bits, Tag::Type, 0});
                        break;
                    }
                    Cell v;
                    if (ptr.tag == Tag::SpanElem) {
                        reject(ptr.bits < arrays.size() && ptr.aux < arrays[static_cast<size_t>(ptr.bits)].size());
                        v = arrays[static_cast<size_t>(ptr.bits)][ptr.aux];
                    } else {
                        v = deref(ptr);
                    }
                    if (op == 0x46) push({static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(v.bits))), Tag::Word, 0});
                    else if (op == 0x47) push({v.bits & 0xffu, Tag::Word, 0});
                    else if (op == 0x48) push({static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(v.bits))), Tag::Word, 0});
                    else if (op == 0x49) push({v.bits & 0xffffu, Tag::Word, 0});
                    else if (op == 0x4a) push({static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v.bits))), Tag::Word, 0});
                    else if (op == 0x4b) push({v.bits & 0xffffffffu, Tag::Word, 0});
                    else if (op == 0x4e) push({v.bits & 0xffffffffu, Tag::Word, 0});
                    else push(v);
                    break;
                }
                case 0x51: case 0x52: case 0x54: {
                    const auto val = pop();
                    const auto dst = pop();
                    ref_slot(dst) = op == 0x52 ? Cell{val.bits & 0xffu, Tag::Word, 0} : val;
                    break;
                }
                case 0x58: case 0x59: case 0x5f: case 0x60: case 0x61: case 0x62: case 0x64: {
                    const auto r = pop(), l = pop();
                    const uint64_t out =
                        op == 0x58 ? (l.bits + r.bits) :
                        op == 0x59 ? (l.bits - r.bits) :
                        op == 0x5f ? (l.bits & r.bits) :
                        op == 0x60 ? (l.bits | r.bits) :
                        op == 0x61 ? (l.bits ^ r.bits) :
                        op == 0x62 ? (l.bits << (r.bits & 63u)) : (l.bits >> (r.bits & 63u));
                    push({out, Tag::Word, 0});
                    break;
                }
                case 0x69: push({pop().bits & 0xffffffffu, Tag::Word, 0}); break;
                case 0x6a: push({static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(pop().bits))), Tag::Word, 0}); break;
                case 0x6b: {
                    const float f = static_cast<float>(static_cast<int32_t>(pop().bits));
                    uint32_t raw = 0;
                    std::memcpy(&raw, &f, sizeof(raw));
                    push({raw, Tag::Word, 0});
                    break;
                }
                case 0x6c: {
                    const double d = static_cast<double>(static_cast<int32_t>(pop().bits));
                    uint64_t raw = 0;
                    std::memcpy(&raw, &d, sizeof(raw));
                    push({raw, Tag::Word, 0});
                    break;
                }
                case 0x6e: push({pop().bits & 0xffffffffu, Tag::Word, 0}); break;
                case 0xd2: push({pop().bits & 0xffu, Tag::Word, 0}); break;
                case 0xd3: case 0xe0: break;
                case 0x72: {
                    auto text = metadata::UserStringHeap(core_.pe).read(id, fn.il_offset + ins.il + 1, 1024);
                    const auto sid = read(Request::LiteralString, id, reinterpret_cast<uintptr_t>(&text), 0, nullptr);
                    push({sid, Tag::String, 0});
                    break;
                }
                case 0x74: {
                    const auto v = pop();
                    if (id == rt_field_type_) reject(v.tag == Tag::Field && !is_literal_field(v.bits));
                    else if (id == md_field_type_) reject(v.tag == Tag::Field && is_literal_field(v.bits));
                    else if (id == runtime_type_) reject(v.tag == Tag::Type || v.tag == Tag::Null);
                    else if (id == default_binder_type_) reject(v.tag == Tag::Binder || v.tag == Tag::Null);
                    push(v);
                    break;
                }
                case 0x75: {
                    const auto v = pop();
                    if (id == md_field_type_) push((v.tag == Tag::Field && is_literal_field(v.bits)) ? v : Cell{0, Tag::Null, 0});
                    else if (id == rt_field_type_) push((v.tag == Tag::Field && !is_literal_field(v.bits)) ? v : Cell{0, Tag::Null, 0});
                    else if (id == runtime_type_) push(v.tag == Tag::Type ? v : Cell{0, Tag::Null, 0});
                    else if (id == default_binder_type_) push(v.tag == Tag::Binder ? v : Cell{0, Tag::Null, 0});
                    else push({0, Tag::Null, 0});
                    break;
                }
                case 0x7a: {
                    const auto ex_cell = pop();
                    reject(ex_cell.tag == Tag::Exception && ex_cell.bits && ex_cell.bits <= exceptions.size());
                    const auto& ex = exceptions[static_cast<size_t>(ex_cell.bits) - 1];
                    event(fn, ins, fn, "throw");
                    read(Request::RaiseException, static_cast<uint64_t>(ex.fault), ex.message, ex.hresult, nullptr);
                    reject(false, "field exception did not throw");
                    break;
                }
                case 0x7b: push(load_field(id, pop())); break;
                case 0x7c: {
                    const auto self = pop();
                    if (self.tag == Tag::Auxiliary) {
                        push({self.bits, Tag::Exposed, 0});
                        break;
                    }
                    reject(self.tag == Tag::Address);
                    push(self);
                    break;
                }
                case 0x7d: {
                    const auto val = pop();
                    store_field(id, pop(), val);
                    break;
                }
                case 0x7e: case 0x7f: {
                    uint32_t owner = 0;
                    std::string_view fname;
                    field_info(id, owner, fname, true);
                    if (fname == "Value" && core_.tables.string(core_.tables.get(2, row(owner), 1)) == "DBNull") {
                        Value dbn{static_cast<uint32_t>(read(Request::DbNull, 0, 0, 0, nullptr)), Kind::Object};
                        push(intern_value(dbn));
                    } else if (fname == "Empty" && core_.tables.string(core_.tables.get(2, row(owner), 1)) == "String") {
                        push({read(Request::EmptyString, 0, 0, 0, nullptr), Tag::String, 0});
                    } else if (fname == "Zero" && owner == intptr_type_) {
                        push({0, Tag::Word, 0});
                    } else if (fname == "IsLittleEndian") {
                        push({1, Tag::Word, 0});
                    } else if (fname == "s_isSupported" || fname == "<IsSupported>k__BackingField" ||
                               fname == "s_useResourceKeys") {
                        push({0, Tag::Word, 0});
                    } else if (fname == "s_defaultBinder" || fname == "<DefaultBinder>k__BackingField") {
                        if (op == 0x7f) {
                            regs[width * (depth_ + 7)] = default_binder;
                            push(address(width * (depth_ + 7)));
                        } else {
                            push(default_binder);
                        }
                    } else if (fname == "s_cache" || fname == "s_table") {
                        push({1, Tag::Word, 0}); // CastCache table
                    } else if (owner == runtime_type_ && fname == "ValueType") {
                        push({value_type_token_, Tag::Type, 0});
                    } else if (owner == runtime_type_ && fname == "ObjectType") {
                        push({static_cast<uint32_t>(Kind::Object), Tag::Type, 0});
                    } else if (owner == runtime_type_ && fname == "StringType") {
                        push({static_cast<uint32_t>(Kind::String), Tag::Type, 0});
                    } else if (enum_types_field_ && id == enum_types_field_) {
                        if (!enum_table_id) {
                            const auto& init = bodies_.at(enum_cctor_token_);
                            const auto next = base + width;
                            std::fill_n(regs.begin() + next, width, Cell{});
                            event(fn, ins, *init.method, "enter");
                            try { recurse(recurse, init, level + 1); }
                            catch (...) { event(fn, ins, *init.method, "unwind"); throw; }
                            event(fn, ins, *init.method, "return");
                            reject(enum_table_id != 0);
                        }
                        push({enum_table_id, Tag::Array, 0});
                    } else {
                        reject(false, "unsupported static field in field reflection");
                    }
                    break;
                }
                case 0x80: {
                    const auto val = pop();
                    if (enum_types_field_ && id == enum_types_field_) {
                        reject(val.tag == Tag::Array && val.bits);
                        enum_table_id = static_cast<uint32_t>(val.bits);
                    } else {
                        reject(false, "unsupported static field store in field reflection");
                    }
                    break;
                }
                case 0x8c: {
                    const auto val = pop();
                    if (val.tag == Tag::Binder || val.tag == Tag::Null) { push(val); break; }
                    const auto it = prim_tag_by_token_.find(id);
                    reject(it != prim_tag_by_token_.end(), "unsupported box type in field reflection");
                    Value boxed{};
                    read(Request::BoxPrimitive, it->second, val.bits, reinterpret_cast<uintptr_t>(&boxed), nullptr);
                    push(intern_value(boxed));
                    break;
                }
                case 0x8d: {
                    const auto count = pop().bits;
                    reject(count <= 64);
                    arrays.emplace_back(static_cast<size_t>(count));
                    push({arrays.size() - 1, Tag::Array, 0});
                    break;
                }
                case 0x9a: {
                    const auto idx = pop().bits;
                    const auto arr = pop();
                    reject(arr.tag == Tag::Array && arr.bits < arrays.size() && idx < arrays[static_cast<size_t>(arr.bits)].size());
                    push(arrays[static_cast<size_t>(arr.bits)][static_cast<size_t>(idx)]);
                    break;
                }
                case 0xa2: {
                    const auto val = pop(), idx = pop(), arr = pop();
                    reject(arr.tag == Tag::Array && arr.bits < arrays.size() && idx.bits < arrays[static_cast<size_t>(arr.bits)].size());
                    arrays[static_cast<size_t>(arr.bits)][static_cast<size_t>(idx.bits)] = val;
                    break;
                }
                case 0xa5: {
                    // unbox.any Char inside ConvertOrWiden
                    const auto val = pop();
                    Value src_val = to_value(val);
                    uint64_t out_bits = 0;
                    read(Request::ConvertPrimitive, 3u, reinterpret_cast<uintptr_t>(&src_val),
                         reinterpret_cast<uintptr_t>(&out_bits), nullptr);
                    push({out_bits, Tag::Word, 0});
                    break;
                }
                case 0xd0: {
                    if (id >> 24 == 4) {
                        push({id, Tag::Word, 0});
                    } else if (id >> 24 == 2) {
                        const auto it = prim_kind_by_token_.find(id);
                        push({it != prim_kind_by_token_.end() ? it->second : id, Tag::Type, 0});
                    } else {
                        push({id, Tag::Type, 0});
                    }
                    break;
                }
                case 0xfe01: {
                    const auto r = pop(), l = pop();
                    push({(l.bits == r.bits && (!l.bits || l.tag == r.tag)) ? 1u : 0u, Tag::Word, 0});
                    break;
                }
                case 0xfe03: {
                    const auto r = pop(), l = pop();
                    push({l.bits > r.bits ? 1u : 0u, Tag::Word, 0});
                    break;
                }
                case 0xfe15: {
                    ref_slot(pop()) = {0, Tag::Word, 0};
                    break;
                }
                case 0x28: case 0x6f: case 0x73: {
                    const bool construct = op == 0x73;
                    // Resolve dynamic virtual override when receiver is a FieldInfo (MdFieldInfo vs RtFieldInfo).
                    uint32_t dispatch_key = id;
                    if (ins.constraint == md_utf8_type_) dispatch_key = md_utf8_to_string_token_;
                    const auto dyn = dynamic_slots_.find(dispatch_key);
                    const auto found_base = bodies_.find(dispatch_key);
                    const Method* proto = nullptr;
                    if (dyn != dynamic_slots_.end()) proto = &definition(dispatch_key);
                    else if (found_base != bodies_.end()) proto = found_base->second.method;
                    else if (id >> 24 == 43) {
                        const auto sp = resolve_spec(id);
                        if (sp && bodies_.count(sp)) { dispatch_key = sp; proto = bodies_.at(sp).method; }
                    } else if (id >> 24 == 10) {
                        const auto mr = resolve_member_ref(id);
                        if (mr && bodies_.count(mr)) { dispatch_key = mr; proto = bodies_.at(mr).method; }
                    }
                    if (!proto) throw StorageError{5, "unprojected field reflection dependency"};

                    const bool instance = !(proto->flags & 0x10u);
                    const auto argc = proto->parameter_count;
                    const auto next = base + width;
                    std::fill_n(regs.begin() + next, width, Cell{});
                    for (size_t i = argc; i; --i) regs[next + i - 1 + instance] = pop();

                    bool value_ctor = false;
                    bool ex_ctor = false;
                    bool acc_ctor = false;
                    bool sig_ctor = false;
                    bool binder_ctor = false;
                    bool str_ctor = false;
                    size_t created_slot = 0;

                    if (construct) {
                        const auto owner_tok = core_.owners.at(proto->token);
                        if (proto->type == "System.String") {
                            str_ctor = true;
                            regs[next] = {0, Tag::Null, 0};
                        } else if (proto->type == "System.Reflection.FieldAccessor") {
                            acc_ctor = true;
                            regs[next] = {regs[next + 1].bits, Tag::Accessor, 0};
                        } else if (proto->type == "System.Signature") {
                            sig_ctor = true;
                            const auto decl = static_cast<uint32_t>(regs[next + argc].bits);
                            signatures.emplace_back(0u, decl);
                            regs[next] = {signatures.size(), Tag::Signature, 0};
                        } else if (proto->type == "System.DefaultBinder") {
                            binder_ctor = true;
                            regs[next] = {1, Tag::Binder, 0};
                        } else if (owner_tok == target_ex_type_ || owner_tok == arg_ex_type_ ||
                                   owner_tok == arg_null_ex_type_ || owner_tok == field_access_ex_type_ ||
                                   owner_tok == invalid_op_ex_type_ || owner_tok == not_sup_ex_type_) {
                            ex_ctor = true;
                            const Fault f =
                                owner_tok == target_ex_type_ ? Fault::Target :
                                owner_tok == arg_ex_type_ ? Fault::Argument :
                                owner_tok == arg_null_ex_type_ ? Fault::ArgumentNull :
                                owner_tok == field_access_ex_type_ ? Fault::FieldAccess :
                                owner_tok == invalid_op_ex_type_ ? Fault::InvalidOperation : Fault::NotSupported;
                            exceptions.push_back({f, 0, 0});
                            regs[next] = {exceptions.size(), Tag::Exception, 0};
                        } else if (core_.classes.at(owner_tok).base == value_type_token_) {
                            value_ctor = true;
                            created_slot = next + 26;
                            regs[created_slot] = {0, Tag::Word, 0};
                            regs[next] = address(created_slot);
                        } else {
                            reject(false, "unsupported field reflection newobj");
                        }
                    } else if (instance) {
                        regs[next] = pop();
                        if (op == 0x6f && !ins.constraint) reject(regs[next].bits != 0, "null field reflection receiver");
                    }

                    // Dynamic override selection for MdFieldInfo vs RtFieldInfo / constrained MdUtf8String
                    if (ins.constraint == md_utf8_type_ && proto->name == "ToString") {
                        dispatch_key = md_utf8_to_string_token_;
                    } else if (dyn != dynamic_slots_.end()) {
                        const auto& pair = dyn->second;
                        const bool lit = regs[next].tag == Tag::Field && is_literal_field(regs[next].bits);
                        dispatch_key = lit ? pair.first : pair.second;
                    }
                    // Handle ReadOnlySpan<ushort>::get_Item / get_Length on WideSpan
                    if (proto->type == "System.ReadOnlySpan`1" && proto->name == "get_Length") {
                        const auto span = deref(regs[next]);
                        reject(span.tag == Tag::WideSpan);
                        push({span.aux, Tag::Word, 0});
                        break;
                    }
                    if (proto->type == "System.ReadOnlySpan`1" && proto->name == "get_Item") {
                        const auto span = deref(regs[next]);
                        reject(span.tag == Tag::WideSpan && regs[next + 1].bits < span.aux);
                        push({span.bits, Tag::SpanElem, static_cast<uint32_t>(regs[next + 1].bits)});
                        break;
                    }

                    const auto bit = bodies_.find(dispatch_key);
                    if (bit == bodies_.end()) throw StorageError{5, "unprojected field reflection target"};
                    const auto& child = bit->second;
                    const auto& target = *child.method;
                    const bool svc = child.service != Service::Body;
                    event(fn, ins, target, svc ? "service" : "enter");
                    Cell res;
                    try {
                        res = recurse(recurse, child, level + 1);
                    } catch (...) {
                        if (!svc) event(fn, ins, target, "unwind");
                        throw;
                    }
                    if (!svc) event(fn, ins, target, "return");
                    // Update default_binder if CompareExchange wrote to the static slot.
                    if (child.service == Service::CompareExchangeObject) {
                        default_binder = regs[width * (depth_ + 7)];
                    }
                    if (str_ctor) push(res);
                    else if (value_ctor) push(regs[created_slot]);
                    else if (acc_ctor || sig_ctor || binder_ctor || ex_ctor) push(regs[next]);
                    else if (returns(target)) push(res);
                    break;
                }
                default:
                    throw StorageError{5, "unprojected field reflection opcode"};
                }
            }
            throw StorageError{3, "field reflection body falls through"};
        };

        // Entry setup
        uint32_t start_key = root_direct_;
        if (is_static_) {
            reject(args.size() == 2);
            const auto canon = [&](Value v) -> Cell {
                if (!v.bits) return {0, Tag::Null, 0};
                const auto raw = v.numeric().bits;
                const auto id = static_cast<uint32_t>(raw);
                const auto ref_type = static_cast<uint32_t>(raw >> 32);
                const auto actual_ref = ref_type ? ref_type
                    : static_cast<uint32_t>(read(Request::FieldReflectedType, raw, 0, 0, nullptr));
                return {uint64_t{id} | (uint64_t{actual_ref} << 32), Tag::Field, 0};
            };
            regs[0] = canon(args[0]);
            regs[1] = canon(args[1]);
        } else {
            reject(receiver.bits != 0);
            const auto fid = receiver.numeric().bits;
            regs[0] = {fid, Tag::Field, 0};
            for (size_t i = 0; i < args.size(); ++i) {
                if (entry_slot_->name == "SetValue" && i == 2) regs[i + 1] = {args[i].bits, Tag::Word, 0};
                else regs[i + 1] = intern_value(args[i]);
            }
            if (!start_key) start_key = is_literal_field(fid) ? root_md_ : root_rt_;
        }
        const auto& root_body = bodies_.at(start_key);
        const bool bridged = root_body.method != &entry();
        Instruction virtual_ins{};
        virtual_ins.op = 0x6f;
        virtual_ins.operand = entry_slot_->token;
        if (bridged) event(*entry_slot_, virtual_ins, *root_body.method, "enter");
        Cell output;
        try {
            output = run(run, root_body, 0);
        } catch (...) {
            if (bridged) event(*entry_slot_, virtual_ins, *root_body.method, "unwind");
            throw;
        }
        if (bridged) event(*entry_slot_, virtual_ins, *root_body.method, "return");
        if (!returns(*root_body.method)) return Value{0, Kind::Void};
        return to_value(output);
    }

private:
    enum class Service {
        Body,
        IsFastPathSupported,
        GetToken,
        GetUtf8Name,
        GetApproxDeclaring,
        GetModuleIfExists,
        GetMetadataImport,
        MdGetName,
        MdGetSigOfFieldDef,
        MdUtf8ToString,
        MdUtf8Len,
        MdGetDefaultValue,
        StringCtorCharPtr,
        SignatureInit,
        LiveGet,
        LiveSet,
        ContainsGenericVariables,
        GetCache,
        TypeHandleOf,
        SpanFromRef,
        SpanIdentity,
        IsInstanceOfPInvoke,
        GetMethodTable,
        ObjectGetType,
        GetCorElementType,
        GetPrimitiveCorElementType,
        GetUninitializedObject,
        BoxCacheBox,
        CanCastTo,
        CreateWidenSpan,
        UnsafeAs,
        UnsafeAsRef,
        UnsafeAsPointer,
        CompareExchangeObject,
        GetResourceString,
        SrFormat,
        ConvertPrimitive,
        CastCacheTryGet,
        GetRawData,
        Noop,
    };
    struct Body {
        const Method* method;
        Service service;
        std::vector<Instruction> code;
        uint32_t aux = 0;
    };

    const Module& core_;
    const Method* entry_slot_ = nullptr;
    uint32_t root_direct_ = 0;
    uint32_t root_md_ = 0;
    uint32_t root_rt_ = 0;
    bool is_virtual_ = false;
    bool is_static_ = false;
    bool is_member_ = false;

    uint32_t md_field_type_ = 0;
    uint32_t rt_field_type_ = 0;
    uint32_t runtime_field_type_ = 0;
    uint32_t field_info_type_ = 0;
    uint32_t runtime_type_ = 0;
    uint32_t value_type_token_ = 0;
    uint32_t default_binder_type_ = 0;
    uint32_t enum_type_ = 0;
    uint32_t intptr_type_ = 0;
    uint32_t char_type_ = 0;
    uint32_t datetime_type_ = 0;
    uint32_t md_utf8_type_ = 0;
    uint32_t md_utf8_to_string_token_ = 0;
    uint32_t target_ex_type_ = 0;
    uint32_t arg_ex_type_ = 0;
    uint32_t arg_null_ex_type_ = 0;
    uint32_t field_access_ex_type_ = 0;
    uint32_t invalid_op_ex_type_ = 0;
    uint32_t not_sup_ex_type_ = 0;
    uint32_t enum_cctor_token_ = 0;
    uint32_t enum_types_field_ = 0;

    std::map<uint32_t, uint32_t> prim_tag_by_token_;
    std::map<uint32_t, uint32_t> prim_kind_by_token_;
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> dynamic_slots_;
    std::map<uint32_t, Body> bodies_;
    size_t bytes_ = 0;
    size_t depth_ = 0;

    static void require(bool ok, const char* reason = "unsupported field reflection graph") {
        if (!ok) throw metadata::ParseError{5, 0, reason};
    }
    static uint32_t row(uint32_t token) { return token & 0xffffffu; }

    const Method& definition(uint32_t token) const {
        require((token >> 24) == 6 && row(token) && row(token) <= core_.image.methods.size());
        const auto& m = core_.image.methods.at(row(token) - 1);
        require(m.token == token);
        return m;
    }

    uint32_t find_type(std::string_view ns, std::string_view name) const {
        const auto& t = core_.tables;
        uint32_t found = 0;
        for (uint32_t r = 1; r <= t.count(2); ++r) {
            if (t.string(t.get(2, r, 1)) != name || t.string(t.get(2, r, 2)) != ns) continue;
            require(!found);
            found = 0x02000000u | r;
        }
        require(found != 0);
        return found;
    }

    uint32_t find_method(std::string_view type, std::string_view name, std::initializer_list<uint8_t> sig) const {
        uint32_t found = 0;
        for (const auto& m : core_.image.methods) {
            if (m.type != type || m.name != name) continue;
            if (!Shape(core_, {m.signature_offset, m.signature_size}).end(sig)) continue;
            require(!found);
            found = m.token;
        }
        require(found != 0);
        return found;
    }

    void index_primitives() {
        const struct { const char* name; uint32_t tag; Kind kind; } list[] = {
            {"Boolean", 2, Kind::Boolean}, {"Char", 3, Kind::Character},
            {"SByte", 4, Kind::I8}, {"Byte", 5, Kind::U8},
            {"Int16", 6, Kind::I16}, {"UInt16", 7, Kind::U16},
            {"Int32", 8, Kind::I32}, {"UInt32", 9, Kind::U32},
            {"Int64", 10, Kind::I64}, {"UInt64", 11, Kind::U64},
            {"Single", 12, Kind::F32}, {"Double", 13, Kind::F64},
            {"String", 14, Kind::String}, {"Object", 28, Kind::Object},
            {"Decimal", 0x11, Kind::Decimal}, {"DateTime", 0x11, Kind::DateTime},
        };
        for (const auto& item : list) {
            const auto tok = find_type("System", item.name);
            if (item.tag >= 2 && item.tag <= 13) prim_tag_by_token_.emplace(tok, item.tag);
            prim_kind_by_token_.emplace(tok, static_cast<uint32_t>(item.kind));
        }
        md_utf8_to_string_token_ = find_method("System.MdUtf8String", "ToString", {0x20, 0, 14});
        bodies_.emplace(md_utf8_to_string_token_,
                        Body{&definition(md_utf8_to_string_token_), Service::MdUtf8ToString, {}});
    }

    bool returns(const Method& m) const {
        const auto idx = (m.calling_convention & 0x10u) ? 3u : 2u;
        require(idx < m.signature_size);
        return core_.image.bytes.at(m.signature_offset + idx) != 1;
    }

    const Method* find_override(const Method& slot, std::string_view type) const {
        const auto* bytes = core_.image.bytes.data();
        const Method* found = nullptr;
        for (const auto& m : core_.image.methods) {
            if (m.type != type || m.name != slot.name || m.signature_size != slot.signature_size ||
                !std::equal(bytes + slot.signature_offset, bytes + slot.signature_offset + slot.signature_size,
                            bytes + m.signature_offset)) continue;
            require(!found);
            found = &m;
        }
        return found;
    }

    void bind_slot(const Method& slot, size_t level) {
        if ((slot.flags & 0x40u) && (slot.type == "System.Reflection.FieldInfo" ||
            slot.type == "System.Reflection.RuntimeFieldInfo" || slot.type == "System.Reflection.MemberInfo")) {
            const auto* md = find_override(slot, "System.Reflection.MdFieldInfo");
            const auto* rt = find_override(slot, "System.Reflection.RtFieldInfo");
            const auto* rf = find_override(slot, "System.Reflection.RuntimeFieldInfo");
            if (md && rt) {
                dynamic_slots_.emplace(slot.token, std::make_pair(md->token, rt->token));
                if (level == 0) { root_md_ = md->token; root_rt_ = rt->token; }
                bind_method(md->token, level + 1);
                bind_method(rt->token, level + 1);
                return;
            }
            if (rf) {
                if (level == 0) root_direct_ = rf->token;
                else dynamic_slots_.emplace(slot.token, std::make_pair(rf->token, rf->token));
                bind_method(rf->token, level + 1);
                return;
            }
        }
        if (level == 0) root_direct_ = slot.token;
        bind_method(slot.token, level + 1);
    }

    uint32_t resolve_spec(uint32_t key) const {
        const auto coded = core_.tables.get(43, row(key), 0);
        if (coded & 1u) return resolve_member_ref(0x0a000000u | (coded >> 1));
        return 0x06000000u | (coded >> 1);
    }

    uint32_t resolve_member_ref(uint32_t ref) const {
        const auto& t = core_.tables;
        const auto coded = t.get(10, row(ref), 0);
        if ((coded & 7u) != 4u) return 0;
        const auto spec = metadata::read_type_spec(core_.pe, t, 0x1b000000u | (coded >> 3), {2, 2});
        if (spec.type.kind != metadata::ElementType::GenericInst || spec.type.children.empty()) return 0;
        const auto owner = spec.type.children.front().type_token;
        if (owner >> 24 != 2) return 0;
        const auto name = t.string(t.get(10, row(ref), 1));
        const auto sig = t.blob(t.get(10, row(ref), 2));
        const auto* bytes = core_.image.bytes.data();
        const auto rid = row(owner);
        const auto begin = t.get(2, rid, 5);
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (uint32_t i = begin; i < end; ++i) {
            if (t.string(t.get(6, i, 3)) != name) continue;
            const auto cand = t.blob(t.get(6, i, 4));
            if (cand.size == sig.size &&
                std::equal(bytes + cand.offset, bytes + cand.offset + cand.size, bytes + sig.offset))
                return 0x06000000u | i;
        }
        return 0;
    }

    bool service_edge(uint32_t key, const Method& m) {
        const auto& ty = m.type;
        const auto& nm = m.name;
        Service svc = Service::Body;
        uint32_t aux = 0;
        if (ty == "System.RuntimeFieldHandle" && nm == "IsFastPathSupported" && m.impl_flags == 0x1000u)
            svc = Service::IsFastPathSupported;
        else if (ty == "System.RuntimeFieldHandle" && nm == "GetToken" && m.impl_flags == 0x1000u)
            svc = Service::GetToken;
        else if (ty == "System.RuntimeFieldHandle" && nm == "GetUtf8NameInternal" && m.impl_flags == 0x1000u)
            svc = Service::GetUtf8Name;
        else if (ty == "System.RuntimeFieldHandle" && nm == "GetApproxDeclaringMethodTable" && m.impl_flags == 0x1000u)
            svc = Service::GetApproxDeclaring;
        else if (ty == "System.RuntimeTypeHandle" && nm == "GetModuleIfExists" && m.impl_flags == 0x1000u)
            svc = Service::GetModuleIfExists;
        else if (ty == "System.Reflection.MetadataImport" && nm == "GetMetadataImport" && m.impl_flags == 0x1000u)
            svc = Service::GetMetadataImport;
        else if (ty == "System.RuntimeTypeHandle" &&
                 (nm == "ContainsGenericVariables" || nm == "IsGenericVariable") && m.impl_flags == 0x1000u)
            svc = Service::ContainsGenericVariables;
        else if (ty == "System.Reflection.MetadataImport" && nm == "GetName" && m.impl_flags == 0x1000u)
            svc = Service::MdGetName;
        else if (ty == "System.Reflection.MetadataImport" && nm == "GetSigOfFieldDef" && m.impl_flags == 0x1000u)
            svc = Service::MdGetSigOfFieldDef;
        else if (ty == "System.Reflection.MetadataImport" && nm == "GetDefaultValue" && m.impl_flags == 0x1000u)
            svc = Service::MdGetDefaultValue;
        else if (ty == "System.String" && nm == "strlen")
            svc = Service::MdUtf8Len;
        else if (ty == "System.RuntimeType" && (nm == "GetCacheIfExists" || nm == "GetOrCreateCacheEntry"))
            svc = Service::GetCache;
        else if (ty == "System.ReadOnlySpan`1" && (nm == "get_Length" || nm == "get_Item"))
            svc = Service::Noop;
        else if (ty == "System.Runtime.CompilerServices.TypeHandle" && nm == "TypeHandleOf") {
            svc = Service::TypeHandleOf;
            aux = enum_type_;
            if (key >> 24 == 43) {
                const auto spec = metadata::read_method_spec(core_.pe, core_.tables, key);
                if (spec.arguments.size() == 1 && spec.arguments.front().type_token)
                    aux = spec.arguments.front().type_token;
            }
        } else if ((ty == "System.Span`1" || ty == "System.ReadOnlySpan`1") && nm == ".ctor" && m.parameter_count == 1)
            svc = Service::SpanFromRef;
        else if (ty == "System.Runtime.InteropServices.MemoryMarshal" &&
                 (nm == "AsBytes" || nm == "GetReference"))
            svc = Service::SpanIdentity;
        else if (ty == "System.String" && nm == ".ctor" && m.impl_flags == 0x1000u && m.parameter_count == 3)
            svc = Service::StringCtorCharPtr;
        else if (ty == "System.Signature" && nm == "Init" && !m.il_size && m.impl_flags == 0x80u)
            svc = Service::SignatureInit;
        else if (ty == "System.RuntimeFieldHandle" && nm == "<GetValue>g____PInvoke|30_0" && !m.il_size)
            svc = Service::LiveGet;
        else if (ty == "System.RuntimeFieldHandle" && nm == "<SetValue>g____PInvoke|34_0" && !m.il_size)
            svc = Service::LiveSet;
        else if (ty == "System.Runtime.CompilerServices.CastHelpers" && nm == "<IsInstanceOf_NoCacheLookup>g____PInvoke|4_0" && !m.il_size)
            svc = Service::IsInstanceOfPInvoke;
        else if (ty == "System.Runtime.CompilerServices.CastCache" && nm == "TryGet")
            svc = Service::CastCacheTryGet;
        else if (ty == "System.Runtime.CompilerServices.RuntimeHelpers" && nm == "GetMethodTable")
            svc = Service::GetMethodTable;
        else if (ty == "System.Runtime.CompilerServices.RuntimeHelpers" && nm == "GetRawData")
            svc = Service::GetRawData;
        else if (ty == "System.Object" && nm == "GetType")
            svc = Service::ObjectGetType;
        else if (ty == "System.Runtime.CompilerServices.TypeHandle" && nm == "GetCorElementType" && !m.il_size)
            svc = Service::GetCorElementType;
        else if (ty == "System.Runtime.CompilerServices.MethodTable" && nm == "GetPrimitiveCorElementType" && m.impl_flags == 0x1000u)
            svc = Service::GetPrimitiveCorElementType;
        else if (ty == "System.RuntimeType+CreateUninitializedCache" && nm == "CreateUninitializedObject")
            svc = Service::GetUninitializedObject;
        else if (ty == "System.RuntimeType+BoxCache" && nm == "Box")
            svc = Service::BoxCacheBox;
        else if (ty == "System.Runtime.CompilerServices.TypeHandle" && nm == "CanCastTo_NoCacheLookup" && !m.il_size)
            svc = Service::CanCastTo;
        else if (ty == "System.Runtime.CompilerServices.RuntimeHelpers" && nm == "CreateSpan")
            svc = Service::CreateWidenSpan;
        else if (ty == "System.Runtime.CompilerServices.Unsafe" && nm == "As")
            svc = Service::UnsafeAs;
        else if (ty == "System.Runtime.CompilerServices.Unsafe" && nm == "AsRef")
            svc = Service::UnsafeAsRef;
        else if (ty == "System.Runtime.CompilerServices.Unsafe" && nm == "AsPointer")
            svc = Service::UnsafeAsPointer;
        else if (ty == "System.Threading.Interlocked" &&
                 (nm == "CompareExchangeObject" || nm == "CompareExchange"))
            svc = Service::CompareExchangeObject;
        else if (ty == "System.SR" && nm == "GetResourceString")
            svc = Service::GetResourceString;
        else if (ty == "System.SR" && nm == "Format")
            svc = Service::SrFormat;
        else if (ty == "System.Convert" && nm.substr(0, 2) == "To" && m.parameter_count == 1) {
            if (nm == "ToBoolean") aux = 2;
            else if (nm == "ToChar") aux = 3;
            else if (nm == "ToSByte") aux = 4;
            else if (nm == "ToByte") aux = 5;
            else if (nm == "ToInt16") aux = 6;
            else if (nm == "ToUInt16") aux = 7;
            else if (nm == "ToInt32") aux = 8;
            else if (nm == "ToUInt32") aux = 9;
            else if (nm == "ToInt64") aux = 10;
            else if (nm == "ToUInt64") aux = 11;
            else if (nm == "ToSingle") aux = 12;
            else if (nm == "ToDouble") aux = 13;
            if (!aux) return false;
            svc = Service::ConvertPrimitive;
        } else if (ty == "System.GC" && nm == "KeepAlive")
            svc = Service::Noop;
        else if (ty == "System.Runtime.CompilerServices.RuntimeHelpers" && nm == "IsBitwiseEquatable")
            svc = Service::Noop;
        else
            return false;
        bodies_.emplace(key, Body{&m, svc, {}, aux});
        return true;
    }

    bool approved(const Method& m) const {
        const auto& ty = m.type;
        const auto& nm = m.name;
        if (ty == "System.Reflection.FieldInfo") return field_candidate(nm);
        if (ty == "System.Reflection.MdFieldInfo") {
            return nm == "get_Attributes" || nm == "get_Name" || nm == "get_MetadataToken" ||
                   nm == "GetRuntimeModule" || nm == "Equals" || nm == "get_FieldType" ||
                   nm == "GetValue" || nm == "GetRawConstantValue" || nm == "SetValue";
        }
        if (ty == "System.Reflection.RtFieldInfo") {
            return nm == "get_Attributes" || nm == "get_Name" || nm == "get_MetadataToken" ||
                   nm == "GetRuntimeModule" || nm == "Equals" || nm == "get_FieldType" ||
                   nm == "InitializeFieldType" || nm == "GetSignature" || nm == "GetFieldDesc" ||
                   nm == "System.IRuntimeFieldInfo.get_Value" || nm == "get_FieldAccessor" ||
                   nm == "GetValue" || nm == "GetRawConstantValue" || nm == "SetValue";
        }
        if (ty == "System.Reflection.RuntimeFieldInfo") {
            return nm == "get_MemberType" || nm == "get_ReflectedType" || nm == "get_DeclaringType" ||
                   nm == "get_Module" || nm == "get_ReflectedTypeInternal" ||
                   nm == "GetDeclaringTypeInternal" || nm == "GetRuntimeType";
        }
        if (ty == "System.Reflection.FieldAccessor") {
            return nm == ".ctor" || nm == "Initialize" || nm == "GetValue" || nm == "SetValue" ||
                   nm == "IsStatic" || nm == "VerifyStaticField" || nm == "VerifyInstanceField" ||
                   nm == "VerifyTarget" || nm == "CheckValue" || nm == "VerifyInitOnly" ||
                   nm == "ThrowHelperTargetException" || nm == "ThrowHelperArgumentException" ||
                   nm == "ThrowHelperFieldAccessException";
        }
        if (ty == "System.RuntimeFieldHandle") {
            return nm == "GetName" || nm == "GetUtf8Name" || nm == "GetApproxDeclaringType" ||
                   nm == "GetToken" || nm == "GetValue" || nm == "SetValue";
        }
        if (ty == "System.RuntimeFieldHandleInternal") return nm == ".ctor";
        if (ty == "System.Signature") return nm == ".ctor" || nm == "Init" || nm == "get_FieldType";
        if (ty == "System.Reflection.MetadataImport") {
            return nm == ".ctor" || nm == "GetName" || nm == "GetSigOfFieldDef" || nm == "GetDefaultValue" ||
                   nm == "ThrowBadImageExceptionForHR" || nm == "ConvertMetadataStringPermitInvalidContent";
        }
        if (ty == "System.Reflection.MdConstant") return nm == "GetValue";
        if (ty == "System.Reflection.ConstArray") return nm == "get_Signature" || nm == "get_Length";
        if (ty == "System.Reflection.RuntimeModule") return nm == "get_MetadataImport";
        if (ty == "System.RuntimeType+RuntimeTypeCache") return nm == "get_IsGlobal" || nm == "GetRuntimeType";
        if (ty == "System.RuntimeType") {
            return nm == "GetRuntimeModule" || nm == "get_TypeHandle" || nm == "GetNativeTypeHandle" ||
                   nm == "GetUnderlyingNativeHandle" || nm == "IsInstanceOfType" || nm == "get_IsActualValueType" ||
                   nm == "get_IsActualEnum" || nm == "get_IsActualInterface" || nm == "get_IsNullableOfT" ||
                   nm == "get_ContainsGenericParameters" || nm == "get_UnderlyingSystemType" ||
                   nm == "GetCorElementType" || nm == "GetUnderlyingCorElementType" ||
                   nm == "TryGetByRefElementType" || nm == "CheckValue" || nm == "AllocateValueType" ||
                   nm == "TryChangeType" || nm == "TryChangeTypeSpecial" || nm == "CanValueSpecialCast" ||
                   nm == "GetUninitializedObject" || nm == "Box" || nm == "IsPointerImpl" || nm == "IsByRefImpl" ||
                   nm == "IsPrimitiveImpl" || nm == "IsValueTypeImpl" || nm == "HasElementTypeImpl" ||
                   nm == "get_IsFunctionPointer" || nm == "get_IsByRefLike" ||
                   nm == "get_BaseType" || nm == "GetBaseType" || nm == "GetParentType" ||
                   nm == "IsAssignableFrom" || nm == "GetEnumUnderlyingType";
        }
        if (ty == "System.Type") {
            return nm == "GetTypeFromHandle" || nm == "op_Equality" || nm == "op_Inequality" || nm == "Equals" ||
                   nm == "get_DefaultBinder" || nm == "get_IsPointer" || nm == "get_IsFunctionPointer" ||
                   nm == "get_IsByRefLike" || nm == "get_IsEnum" || nm == "get_IsPrimitive" ||
                   nm == "get_IsValueType" || nm == "get_HasElementType" || nm == "GetRootElementType" ||
                   nm == "get_UnderlyingSystemType" || nm == "IsSubclassOf" || nm == "IsAssignableTo" ||
                   nm == "IsAssignableFrom" || nm == "IsInstanceOfType" || nm == "GetEnumUnderlyingType";
        }
        if (ty == "System.RuntimeTypeHandle") {
            return nm == "GetModule" || nm == "GetRuntimeType" || nm == "GetRuntimeTypeChecked" ||
                   nm == "GetRuntimeTypeFromHandle" || nm == "HasElementType" || nm == "ContainsGenericVariables" ||
                   nm == "IsPointer" || nm == "IsByRef" || nm == "IsPrimitive" || nm == "IsByRefLike" ||
                   nm == "IsFunctionPointer" || nm == "IsGenericVariable" || nm == "IsNullHandle" ||
                   nm == "get_Value" || nm == ".ctor" || nm == "CanCastTo";
        }
        if (ty == "System.Runtime.CompilerServices.TypeHandle") {
            return nm == ".ctor" || nm == "get_IsTypeDesc" || nm == "AsMethodTable" ||
                   nm == "GetCorElementType" || nm == "CanCastToForReflection" || nm == "TryCanCastTo" ||
                   nm == "CanCastToWorker";
        }
        if (ty == "System.Runtime.CompilerServices.MethodTable") {
            return nm == "get_IsValueType" || nm == "get_IsPrimitive" || nm == "get_IsNullable" ||
                   nm == "get_IsByRefLike" || nm == "get_IsInterface" || nm == "get_HasComponentSize";
        }
        if (ty == "System.Runtime.CompilerServices.MethodTableAuxiliaryData") {
            return nm == "get_ExposedClassObject";
        }
        if (ty == "System.Runtime.CompilerServices.CastHelpers") {
            return nm == "IsInstanceOfAny" || nm == "IsInstanceOfAny_NoCacheLookup" ||
                   nm == "IsInstanceOf_NoCacheLookup" || nm == "IsNullableForType";
        }
        if (ty == "System.Runtime.CompilerServices.RuntimeHelpers") {
            return nm == "IsPrimitiveType" || nm == "CanPrimitiveWiden" || nm == "GetUninitializedObject" ||
                   nm == "Box" || nm == "GetSpanDataFrom";
        }
        if (ty == "System.Enum") {
            return nm == "ToObject" || nm == "GetUnderlyingType" || nm == "ValidateRuntimeType" ||
                   nm == "InternalBoxEnum" || nm == "InternalGetUnderlyingType" || nm == ".cctor";
        }
        if (ty == "System.Reflection.InvokeUtils") return nm == "ConvertOrWiden";
        if (ty == "System.Runtime.CompilerServices.ObjectHandleOnStack") return nm == ".ctor" || nm == "Create";
        if (ty == "System.Runtime.CompilerServices.QCallTypeHandle") return nm == ".ctor";
        if (ty == "System.IntPtr") return nm == "ToPointer" || nm == "op_Equality" || nm == "op_Inequality";
        if (ty == "System.Reflection.Metadata.MetadataUpdater") return nm == "get_IsSupported";
        if (ty == "System.MdUtf8String") return nm == ".ctor";
        if (ty == "System.DateTime") return nm == ".ctor" && m.parameter_count == 1;
        if (ty == "System.DefaultBinder") return nm == ".ctor" || nm == "ChangeType";
        if (ty == "System.Reflection.Binder" || ty == "System.Object")
            return nm == ".ctor";
        if (ty == "System.ArgumentNullException") return nm == "ThrowIfNull" || nm == ".ctor";
        if (ty == "System.SR") return nm.substr(0, 4) == "get_" || nm == "UsingResourceKeys";
        if (ty == "System.Reflection.TargetException" || ty == "System.ArgumentException" ||
            ty == "System.FieldAccessException" || ty == "System.MemberAccessException" ||
            ty == "System.InvalidOperationException" || ty == "System.NotSupportedException" ||
            ty == "System.SystemException" || ty == "System.ApplicationException" || ty == "System.Exception")
            return nm == ".ctor" || nm == "set_HResult";
        return false;
    }

    void bind_method(uint32_t key, size_t level) {
        require(level <= 24 && bodies_.size() < 256, "field reflection graph size limit");
        depth_ = std::max(depth_, level);
        if (bodies_.count(key) || dynamic_slots_.count(key)) return;
        uint32_t tok = key;
        if (key >> 24 == 43) tok = resolve_spec(key);
        else if (key >> 24 == 10) tok = resolve_member_ref(key);
        if (tok >> 24 != 6) return;
        const auto& decl = definition(tok);

        // Virtual slots on FieldInfo / RuntimeFieldInfo / MemberInfo / Object.Equals / Type / IRuntimeFieldInfo
        if (decl.type == "System.Reflection.FieldInfo" && (decl.flags & 0x40u) &&
            (decl.name == "get_Attributes" || decl.name == "get_FieldType" || decl.name == "GetValue" ||
             decl.name == "SetValue" || decl.name == "GetRawConstantValue")) {
            bind_slot(decl, level);
            return;
        }
        if (decl.type == "System.Reflection.RuntimeFieldInfo" && decl.name == "GetRuntimeModule") {
            bind_slot(decl, level);
            return;
        }
        if (decl.type == "System.Reflection.MemberInfo" && member_candidate(decl.name)) {
            bind_slot(decl, level);
            return;
        }
        if (decl.type == "System.Object" && decl.name == "Equals" && decl.parameter_count == 1) {
            const auto* md = find_override(decl, "System.Reflection.MdFieldInfo");
            const auto* rt = find_override(decl, "System.Reflection.RtFieldInfo");
            require(md && rt);
            dynamic_slots_.emplace(key, std::make_pair(md->token, rt->token));
            bind_method(md->token, level + 1);
            bind_method(rt->token, level + 1);
            return;
        }
        if (decl.type == "System.IRuntimeFieldInfo" && decl.name == "get_Value") {
            const auto* impl = find_override(decl, "System.Reflection.RtFieldInfo");
            if (!impl) {
                for (const auto& m : core_.image.methods) {
                    if (m.type == "System.Reflection.RtFieldInfo" && m.name == "System.IRuntimeFieldInfo.get_Value") {
                        impl = &m; break;
                    }
                }
            }
            require(impl != nullptr);
            bind_body(key, *impl, level);
            return;
        }
        const Method* target = &decl;
        if (decl.type == "System.Reflection.Binder" && decl.name == "ChangeType") {
            target = find_override(decl, "System.DefaultBinder");
            if (!target) return;
        }
        if (decl.type == "System.Type" && (decl.flags & 0x40u) &&
            (decl.name == "get_TypeHandle" || decl.name == "IsInstanceOfType" ||
             decl.name == "get_ContainsGenericParameters" || decl.name == "IsPointerImpl" ||
             decl.name == "IsByRefImpl" || decl.name == "IsPrimitiveImpl" || decl.name == "IsValueTypeImpl" ||
             decl.name == "HasElementTypeImpl" || decl.name == "get_UnderlyingSystemType" ||
             decl.name == "get_IsFunctionPointer" || decl.name == "get_IsByRefLike" ||
             decl.name == "get_BaseType" || decl.name == "IsAssignableFrom" ||
             decl.name == "GetEnumUnderlyingType")) {
            target = find_override(decl, "System.RuntimeType");
            if (!target) return;
        }
        if (service_edge(key, *target)) return;
        if (!approved(*target)) return;
        bind_body(key, *target, level);
    }

    void bind_body(uint32_t key, const Method& fn, size_t level) {
        if (bodies_.count(key)) return;
        require(fn.il_size && fn.il_size <= 1024 && !fn.has_sections && fn.max_stack <= 16 &&
                fn.local_count <= 16 && fn.parameter_count < 8 && bytes_ + fn.il_size <= 24576,
                "unsupported field reflection method shape");
        Function body;
        body.method = &fn;
        decode(core_, body);
        bytes_ += fn.il_size;
        const auto saved = bodies_.emplace(key, Body{&fn, Service::Body, std::move(body.code)});
        for (const auto& op : saved.first->second.code) {
            if (op.op == 0x28 || op.op == 0x6f || op.op == 0x73) {
                if (op.constraint == md_utf8_type_) continue;
                bind_method(op.operand, level + 1);
            }
        }
    }
};

}  // namespace novaclr::vm::typed

#endif
