#ifndef NOVACLR_VM_TYPED_LINKED_INTERLOCKED_H
#define NOVACLR_VM_TYPED_LINKED_INTERLOCKED_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Verified .NET 10.0.14 System.Private.CoreLib.dll IL closure for
// System.Threading.Interlocked and System.Threading.Volatile.
// All symbols belong strictly to the pinned CoreLib image.
class LinkedInterlocked final {
public:
    // The process-wide QCall requires cross-processor synchronization.
    static bool process_wide_barrier() noexcept;

    enum class Routine : uint8_t {
        Unsupported,
        // Interlocked (57)
        IncI4, IncI8, DecI4, DecI8,
        ExchI4, ExchI8, ExchObj, ExchObjICall,
        CasI4, CasI8, CasObj, CasObjICall,
        AddI4, AddI8, ExchAddI4, ExchAddI8,
        ReadI8, MemBarrierProcWideQCall, MemBarrierProcWide,
        IncU4, IncU8, DecU4, DecU8,
        ExchI1, ExchI2, ExchU1, ExchU2, ExchU4, ExchU8,
        ExchR4, ExchR8, ExchI, ExchU, ExchGeneric,
        CasI1, CasI2, CasU1, CasU2, CasU4, CasU8,
        CasR4, CasR8, CasI, CasU, CasGeneric,
        AddU4, AddU8, ReadU8,
        AndI4, AndU4, AndI8, AndU8,
        OrI4, OrU4, OrI8, OrU8,
        MemBarrier,
        // Volatile (30)
        VolReadBool, VolWriteBool,
        VolReadU1, VolWriteU1,
        VolReadR8, VolWriteR8,
        VolReadI2, VolWriteI2,
        VolReadI4, VolWriteI4,
        VolReadI8, VolWriteI8,
        VolReadI, VolWriteI,
        VolReadI1, VolWriteI1,
        VolReadR4, VolWriteR4,
        VolReadU2, VolWriteU2,
        VolReadU4, VolWriteU4,
        VolReadU8, VolWriteU8,
        VolReadU, VolWriteU,
        VolReadGeneric, VolWriteGeneric,
        VolReadBarrier, VolWriteBarrier,
        // CoreLib IL helpers (18)
        BitConvDoubleToI64, BitConvI64ToDouble,
        ThrowNullRef,
        SrArgNullArgNullRef, SrArgNullRef, SrArgNotSupported, SrNotSupportedRefEnumPrim,
        NreCtorMsg, NseCtorMsg, SysExCtorMsg, ExCtorMsg, ExCtorEmpty, ExSetHResult, ObjectCtor,
        TypeGetFromHandle, TypeGetIsValueType, TypeGetIsPrimitive, TypeGetIsEnum,
        // CoreLib VM service boundaries (8)
        SrGetResourceString,
        UnsafeAsObj, UnsafeAsRef2, UnsafeBitCast, UnsafeAsRef1, UnsafeIsNullRef,
        TypeIsValueTypeImpl, TypeIsPrimitiveImpl, TypeIsSubclassOf,
    };

    enum class Field : uint8_t {
        Unsupported,
        VolBool, VolU1, VolI2, VolI4, VolI, VolI1, VolR4, VolU2, VolU4, VolU, VolObj,
        RuntimeTypeHandleType, ExceptionMessage, ExceptionHResult, ExceptionXcode,
    };

    enum class CastKind : uint8_t {
        None,
        ToU1, ToU2, ToI4, ToI8,
        FromU1, FromU2, FromI4, FromI8,
        R4ToI4, I4ToR4, R8ToI8, I8ToR8,
    };

    struct GenericArg {
        bool valid = false;
        bool is_value_type = false;
        bool is_primitive = false;
        bool is_enum = false;
        bool is_signed = false;
        uint8_t size_bytes = 0; // 1, 2, 4, 8 for primitive/enum; 0 for reference/non-primitive struct
        uint8_t element_tag = 0; // CLI ElementType for primitives / underlying enum type
        Type type{};
    };

    struct Graph {
        explicit Graph(const Module& core);

        const Module& core;
        size_t bytes = 0;
        uint32_t enum_typedef = 0;
        uint32_t valuetype_typedef = 0;
        uint32_t mvar0_typespec = 0;
        std::map<Routine, Function> functions;
        std::map<uint32_t, Routine> calls;
        std::map<uint32_t, CastKind> casts;
        std::map<uint32_t, Field> fields;
        std::map<uint32_t, std::u16string> literals;

        const Function& body(Routine id) const { return functions.at(id); }
        Routine call(uint32_t token) const {
            const auto it = calls.find(token);
            return it == calls.end() ? Routine::Unsupported : it->second;
        }
        CastKind cast_kind(uint32_t token) const {
            const auto it = casts.find(token);
            return it == casts.end() ? CastKind::None : it->second;
        }
        Field field(uint32_t token) const {
            const auto it = fields.find(token);
            return it == fields.end() ? Field::Unsupported : it->second;
        }
        const std::u16string& text(uint32_t token) const { return literals.at(token); }
        static bool is_self_intrinsic(Routine id) noexcept;
    };

    LinkedInterlocked(std::shared_ptr<const Graph> graph, Routine entry, GenericArg generic = {})
        : graph_(std::move(graph)), entry_(entry), generic_(generic) {}

    const Graph& graph() const noexcept { return *graph_; }
    const Module& core() const noexcept { return graph_->core; }
    const Image& image() const noexcept { return graph_->core.image; }
    Routine root() const noexcept { return entry_; }
    const Method& target() const { return *graph_->body(entry_).method; }
    const GenericArg& generic() const noexcept { return generic_; }
    size_t graph_bytes() const noexcept { return graph_->bytes; }

    static bool candidate(std::string_view assembly, std::string_view type, std::string_view name) noexcept;
    static GenericArg describe_generic(const Module& source, Type type, uint8_t tag);

private:
    std::shared_ptr<const Graph> graph_;
    Routine entry_ = Routine::Unsupported;
    GenericArg generic_{};
};

}  // namespace novaclr::vm::typed

#endif
