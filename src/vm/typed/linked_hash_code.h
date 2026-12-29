#ifndef NOVACLR_VM_TYPED_LINKED_HASH_CODE_H
#define NOVACLR_VM_TYPED_LINKED_HASH_CODE_H

#include "vm/typed/plan.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Value-type payload of System.HashCode (eight uint32_t fields).
// Stored copy-on-mutate in an invocation-local pool so struct value copies
// never alias across assignments.
struct HashCodeState {
    uint32_t v1 = 0;
    uint32_t v2 = 0;
    uint32_t v3 = 0;
    uint32_t v4 = 0;
    uint32_t q1 = 0;
    uint32_t q2 = 0;
    uint32_t q3 = 0;
    uint32_t length = 0;
};

// Structurally verified CoreLib IL graph for System.HashCode public APIs:
// Add<T>, AddBytes(ReadOnlySpan<byte>), ToHashCode(), Combine<T1..T8>(...),
// GetHashCode(), and Equals(object).
class LinkedHashCode final {
public:
    enum class Op : uint8_t {
        Add,
        AddBytes,
        ToHashCode,
        Combine,
        GetHashCode,
        Equals,
    };

    enum class ArgKind : uint8_t {
        PrimBool,
        PrimChar,
        PrimI8,
        PrimU8,
        PrimI16,
        PrimU16,
        PrimI32,
        PrimU32,
        PrimI64,
        PrimU64,
        PrimF32,
        PrimF64,
        PrimNInt,
        PrimNUInt,
        String,
        Object,
        Array,
        Enum,
        UserStruct,
        UserClass,
        HashCode,
        Nullable,
    };

    struct ArgSpec {
        ArgKind kind = ArgKind::PrimI32;
        Type stack_type{};
        uint8_t cor_element = 0;
        uint32_t owner_token = 0;
        uint32_t callback = 0;
        // For ArgKind::Nullable, describes the non-null payload T.
        ArgKind inner_kind = ArgKind::PrimI32;
        uint8_t inner_cor_element = 0;
        uint32_t inner_owner_token = 0;
        uint32_t inner_callback = 0;

        bool value_type() const noexcept {
            return kind != ArgKind::String && kind != ArgKind::Object &&
                   kind != ArgKind::Array && kind != ArgKind::UserClass;
        }
        bool nullable_or_ref() const noexcept {
            return !value_type() || kind == ArgKind::Nullable;
        }
    };

    enum class CoreKind : uint8_t {
        None,
        IL,
        Service,
        VirtualObjectHashCode,
    };

    enum class ServiceOp : uint8_t {
        None,
        BCryptGenRandom,
        ResourceString,
        UnsafeAddI4,
        UnsafeAddByteOffsetI,
        UnsafeAddByteOffsetU,
        UnsafeByteOffset,
        UnsafeSubtractI,
        UnsafeReadUnalignedI4,
        UnsafeReadUnalignedU4,
        UnsafeReadUnalignedU2,
        UnsafeIsAddressLessThan,
        UnsafeAs,
        UnsafeBitCastF32ToU32,
        UnsafeBitCastF64ToU64,
        RuntimeHelpersGetHashCode,
        RuntimeHelpersGetRawData,
        EnumGetCorElementType,
    };

    enum class FieldOp : uint8_t {
        None,
        HashSeed,
        HashV1,
        HashV2,
        HashV3,
        HashV4,
        HashQ1,
        HashQ2,
        HashQ3,
        HashLength,
        SpanRef,
        SpanLength,
        StringFirstChar,
        StringLength,
        MarvinSeed,
        BitConverterLittleEndian,
        IntPtrZero,
        NullableHasValue,
        NullableValue,
    };

    struct CoreMethod {
        Function fn;
        CoreKind kind = CoreKind::None;
        ServiceOp service = ServiceOp::None;
        uint32_t param_count = 0;
        bool has_return = false;
        std::vector<uint32_t> site_target;
        std::vector<FieldOp> site_field;
        std::vector<ServiceOp> site_service;
        std::vector<uint8_t> site_generic; // 0xFF if none, else !!k index (0..7)
    };

    LinkedHashCode(const Module& core, const Module& caller, const Call& binding,
                   Op op, uint32_t entry_token, std::vector<ArgSpec> args,
                   std::vector<uint32_t> callbacks, bool dynamic_overrides);

    static bool candidate(const Module& caller, uint32_t token, const Function& scope,
                          uint32_t constraint, Call& out, Op& op,
                          std::vector<ArgSpec>& args, std::vector<uint32_t>& callbacks,
                          bool& dynamic_overrides);

    bool matches(const Call& other) const;
    const Call& call() const { return binding_; }
    Op op() const { return op_; }
    const Module& core() const { return core_; }
    uint32_t entry_token() const { return entry_token_; }
    uint32_t hash_code_type() const { return hash_code_type_; }
    uint32_t marvin_type() const { return marvin_type_; }
    uint32_t seed_field() const { return seed_field_; }
    uint32_t marvin_seed_field() const { return marvin_seed_field_; }
    uint32_t hash_cctor() const { return hash_cctor_; }
    uint32_t marvin_cctor() const { return marvin_cctor_; }
    uint32_t object_hash_token() const { return object_hash_token_; }
    uint32_t hash_get_hash_token() const { return hash_get_hash_token_; }
    uint32_t string_hash_token() const { return string_hash_token_; }
    uint32_t enum_hash_token() const { return enum_hash_token_; }
    uint32_t nullable_hash_token() const { return nullable_hash_token_; }
    const std::vector<ArgSpec>& arg_specs() const { return args_; }
    const std::vector<uint32_t>& callbacks() const { return callbacks_; }
    bool dynamic_overrides() const { return dynamic_overrides_; }
    const CoreMethod& method(uint32_t token) const { return methods_.at(token); }
    const CoreMethod* method_or_null(uint32_t token) const {
        const auto it = methods_.find(token);
        return it == methods_.end() ? nullptr : &it->second;
    }
    uint32_t prim_hash_token(ArgKind kind) const;
    const std::u16string* literal(uint32_t token) const {
        const auto it = literals_.find(token);
        return it == literals_.end() ? nullptr : &it->second;
    }
    size_t bytes() const { return bytes_; }

private:
    const Module& core_;
    Call binding_;
    Op op_ = Op::ToHashCode;
    uint32_t entry_token_ = 0;
    uint32_t hash_code_type_ = 0;
    uint32_t marvin_type_ = 0;
    uint32_t seed_field_ = 0;
    uint32_t marvin_seed_field_ = 0;
    uint32_t hash_cctor_ = 0;
    uint32_t marvin_cctor_ = 0;
    uint32_t object_hash_token_ = 0;
    uint32_t hash_get_hash_token_ = 0;
    uint32_t string_hash_token_ = 0;
    uint32_t enum_hash_token_ = 0;
    uint32_t nullable_hash_token_ = 0;
    std::array<uint32_t, 14> prim_hash_tokens_{};
    std::vector<ArgSpec> args_;
    std::vector<uint32_t> callbacks_;
    bool dynamic_overrides_ = false;
    std::map<uint32_t, CoreMethod> methods_;
    std::map<uint32_t, std::u16string> literals_;
    size_t bytes_ = 0;
};

}  // namespace novaclr::vm::typed

#endif
