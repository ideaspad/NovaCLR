#ifndef NOVACLR_VM_TYPED_AGGREGATE_EXCEPTION_H
#define NOVACLR_VM_TYPED_AGGREGATE_EXCEPTION_H

#include "vm/typed/plan.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace novaclr::vm::typed {

// Synthetic override slot for virtual Exception.get_Message() overrides on local
// exception subclasses. Disjoint from metadata tokens and context_load_slot (0x10000004).
constexpr uint32_t exception_message_slot = 0x10000008u;

struct AggregateProgram {
    enum class MethodId : uint8_t {
        Ctor0,
        CtorMsg,
        CtorSingle,
        CtorEnum,
        CtorArray,
        CtorMsgEnum,
        CtorMsgArray,
        CtorCore,
        GetBase,
        GetInnerExceptions,
        Handle,
        Flatten,
        AggGetMessage,
        RocCtor,
        RocCount,
        RocItem,
        SzCount,
        SzItem,
        ThrowIfNull,
        ThrowNullArg,
        ArgNullCtor,
        ArgCtorMsg,
        ArgCtorMsgParam,
        SysExCtor,
        ExCtor0,
        ExCtorMsg,
        ExCtorInner,
        ExSetHResult,
        ExGetMessage,
        ExGetInner,
        ExGetType,
        ObjCtor,
        SrDefault,
        SrNullElem,
        SrArgNull,
        ThrowIndexLess,
        ThrowNullHelper,
        VsbCtorSpan,
        VsbGetLength,
        VsbSetLength,
        VsbAppendChar,
        VsbAppendString,
        VsbAppendSlow,
        VsbGrowAndAppend,
        VsbGrow,
        VsbToString,
        VsbDispose,
        Count
    };

    enum class FieldId : uint8_t {
        None,
        AggInnerExceptions,
        AggRocView,
        ExMessage,
        ExInnerException,
        ExXcode,
        ExHResult,
        ArgParamName,
        RocList,
        VsbArray,
        VsbChars,
        VsbPos
    };

    enum class ServiceId : uint8_t {
        None,
        ArrayEmptyException,
        SrGetResourceString,
        SrExceptionWasThrown,
        SrFormat1,
        ExGetClassName,
        ObjectGetType,
        TypeGetTypeFromHandle,
        TypeOpEquality,
        Func2Invoke,
        ListExCtorEmpty,
        ListExCtorEnum,
        ListExAdd,
        ListExToArray,
        ListAggCtorEmpty,
        ListAggAdd,
        ListAggGetItem,
        ListAggGetCount,
        UnsafeAsArray,
        ThrowGetOor,
        ThrowGetArgName,
        SpanCtorPtr,
        SpanOpImplicit,
        SpanGetLength,
        SpanGetItem,
        SpanSlice1,
        SpanSlice2,
        SpanCopyTo,
        SpanToString,
        StringGetLength,
        StringGetChars,
        StringCopyToSpan,
        MathMinU32,
        MathMaxU32,
        ArrayPoolShared,
        ArrayPoolRent,
        ArrayPoolReturn
    };

    enum class TypeRole : uint8_t {
        None,
        Exception,
        AggregateException,
        ValueStringBuilder,
        SpanChar,
        MethodGeneric0
    };

    enum class EdgeKind : uint8_t {
        None,
        CallMethod,
        NewObjMethod,
        Service,
        Field,
        TypeToken
    };

    struct Edge {
        EdgeKind kind = EdgeKind::None;
        MethodId target = MethodId::Count;
        ServiceId service = ServiceId::None;
        FieldId field = FieldId::None;
        TypeRole type_role = TypeRole::None;
        const metadata::Method* service_method = nullptr;
        bool virtual_dispatch = false;
    };

    struct Body {
        Function fn;
        uint32_t local_count = 0;
        std::map<uint32_t, std::u16string> literals;
        std::map<uint32_t, Edge> edges;
    };

    const metadata::Image* image = nullptr;
    uint32_t aggregate_type = 0;
    uint32_t exception_type = 0;
    std::array<Body, static_cast<size_t>(MethodId::Count)> methods;
    std::map<int32_t, std::u16string> arg_names;
    std::map<int32_t, std::u16string> resource_names;

    const Body& body(MethodId id) const { return methods.at(static_cast<size_t>(id)); }
    Body& body(MethodId id) { return methods.at(static_cast<size_t>(id)); }
};

// Returns the validated CoreLib image when framework assemblies are loaded.
// Sets framework_present=true whenever System.Runtime or System.Private.CoreLib
// is present (even if incomplete or mismatched), and throws metadata::ParseError
// with status 5 when framework assemblies are partial, decoy, or invalid.
// Returns nullptr with framework_present=false only in bare single-image mode.
const metadata::Image* resolve_aggregate_core(ManagedCalls* dependencies, const metadata::Image& caller,
                                              const metadata::Image*& facade, bool& framework_present);

// Decode and strictly verify the full System.AggregateException and
// ReadOnlyCollection<Exception> CoreLib IL graph before execution.
std::shared_ptr<const AggregateProgram> bind_aggregate_program(const metadata::Image& core,
                                                               const metadata::Image* facade);

// Returns true when a call instruction targets an AggregateException or
// ReadOnlyCollection<Exception> member executed via AggregateProgram.
bool is_aggregate_call(const Call& call, const std::map<uint32_t, std::string>& exceptions,
                       const std::map<uint32_t, uint32_t>& exception_bases);

}  // namespace novaclr::vm::typed

#endif
