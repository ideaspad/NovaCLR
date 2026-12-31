#include "transfer.h"

namespace novaclr::il {

std::optional<ir::ManagedOp> binding_for(const Decoded& ins) {
    using M = ir::ManagedOp;
    switch (ins.code) {
    case Code::Newarr: return M::NewArray;
    case Code::Ldelema: return M::ElementAddress;
    case Code::Ldelem: return M::LoadElement;
    case Code::Stelem: return M::StoreElement;
    case Code::Newobj: return M::NewObject;
    case Code::Ldftn: return M::LoadFunction;
    case Code::Ldvirtftn: return M::LoadVirtualFunction;
    case Code::Calli: return M::CallIndirect;
    case Code::Ldfld: return M::LoadField;
    case Code::Stfld: return M::StoreField;
    case Code::Ldflda: return M::FieldAddress;
    case Code::Ldsfld: return M::LoadStatic;
    case Code::Stsfld: return M::StoreStatic;
    case Code::Ldsflda: return M::StaticAddress;
    case Code::Ldobj: return M::LoadIndirect;
    case Code::Cpobj: return M::CopyObject;
    case Code::Stobj: return M::StoreIndirect;
    case Code::Initobj: return M::InitObject;
    case Code::Jmp: case Code::Call: return M::Call;
    case Code::Callvirt: return M::CallVirt;
    case Code::Isinst: return M::IsInstance;
    case Code::Castclass: return M::CastClass;
    case Code::Box: return M::Box;
    case Code::Unbox: return M::Unbox;
    case Code::UnboxAny: return M::UnboxAny;
    case Code::Ldtoken: return M::TypeToken;
    case Code::Ldstr: return M::LoadString;
    case Code::Sizeof: return M::SizeOf;
    case Code::Mkrefany: return M::MkRefAny;
    case Code::Refanyval: return M::RefAnyVal;
    case Code::Refanytype: return M::RefAnyType;
    case Code::Arglist: return M::Arglist;
    default: return std::nullopt;
    }
}

namespace {

using ir::Kind;
using ir::Op;
using ir::Numeric;
using M = ir::ManagedOp;
using V = ir::ValueType;
using Index = std::uint32_t;
constexpr V i32{Kind::I32, 0};
constexpr V i64{Kind::I64, 0};
constexpr V native{Kind::NativeInt, 0};
constexpr V null_reference{Kind::Ref, 0};
constexpr V f32{Kind::F32, 0};
constexpr V f64{Kind::F64, 0};

Transition scalar(Index pop, V output = {}, Op op = Op::Nop) {
    return {op, M::Copy, pop, output, false};
}

Transition managed(M op, Index pop, V output = {}, bool clear = false) {
    return {Op::Managed, op, pop, output, clear};
}

Transition numeric(Numeric op, Kind source) {
    return {Op::Managed, M::Numeric, ir::numeric_inputs(op), {ir::numeric_result(op, source), 0}, false, op};
}

bool integer(Kind kind) {
    return kind == Kind::I32 || kind == Kind::NativeInt || kind == Kind::I64;
}

bool floating(Kind kind) {
    return kind == Kind::F32 || kind == Kind::F64;
}

// This view contains no mutable flow state. Re-evaluating a block with new
// incoming values uses the same resolved symbols, without running user code.
struct Step {
    const ManagedInput& input;
    const Decoded& ins;
    const std::vector<V>& stack;
    void* context;
    const Decoded* next;

    [[noreturn]] void reject(const char* reason, Error error = Error::BadImage) const {
        throw Failure{error, reason, unknown_offset, ins.il_offset};
    }

    void require(bool condition, const char* reason) const {
        if (!condition) {
            reject(reason);
        }
    }

    V top(Index depth = 0) const {
        require(depth < stack.size(), "Typed evaluation stack underflow");
        const auto result = stack[stack.size() - 1 - depth];
        require(result.kind != Kind::Void, "Void evaluation stack entry");
        return result;
    }

    void assign(V actual, V expected) const {
        if (actual.kind != expected.kind && floating(actual.kind) && floating(expected.kind)) {
            reject("Floating assignment requires explicit precision conversion", Error::Unsupported);
        }
        if (input.checking_signatures && actual.kind == Kind::NativeInt &&
            expected.kind == Kind::ByRef && expected.type != 0) {
            return;
        }
        require(actual.kind == expected.kind && expected.kind != Kind::Void,
                "Incompatible evaluation stack kinds");
        if (actual.kind == Kind::ByRef) {
            require(!actual.readonly_byref || expected.readonly_byref,
                    "Controlled address requires a read-only consumer");
        }
        if (floating(expected.kind)) {
            require(!actual.type || !expected.type || actual.type == expected.type,
                    "Inconsistent floating primitive identity");
            return;
        }
        if (integer(expected.kind)) {
            return; // Storage width and sign are restored at the destination.
        }
        if (actual.kind == Kind::Ref && actual.type == 0) {
            return; // ldnull
        }
        if (actual.type == expected.type && actual.type != 0) {
            return;
        }
        if (actual.kind == Kind::Ref && expected.type != 0) {
            if (!input.compatible) {
                reject("Missing reference compatibility proof", Error::Unsupported);
            }
            if (input.compatible(context, actual, expected)) {
                return;
            }
        }
        reject("Incompatible closed evaluation stack types");
    }

    bool frame_type(V type) const {
        return type.type && (type.type == input.argument_handle_type ||
                             type.type == input.argument_iterator_type);
    }

    V address_of(V target, bool accepts_readonly = false) const {
        if (target.kind == Kind::TypedRef && !input.returns_typed_reference) {
            reject("Typed reference address is restricted to an authenticated producer", Error::Unsupported);
        }
        if (target.kind == Kind::ByRef || target.kind == Kind::Resource) {
            reject("Managed pointer to managed pointer", Error::Unsupported);
        }
        require(target.kind != Kind::Void && target.type != 0, "Address without referent type");
        return {Kind::ByRef, target.type, accepts_readonly};
    }

    V referent(V pointer) const {
        require(pointer.kind == Kind::ByRef && pointer.type != 0, "Expected managed address");
        if (!input.describe) {
            reject("Missing managed address type description", Error::Unsupported);
        }
        const V target = input.describe(context, pointer.type);
        require(target.type == pointer.type && target.kind != Kind::Resource,
                "Inconsistent managed address identity");
        return target;
    }

    V element(V array) const {
        require(array.kind == Kind::Ref, "Expected array reference");
        if (!array.type || !input.element) {
            reject("Missing array element type proof", Error::Unsupported);
        }
        const V value = input.element(context, array.type);
        require(value.kind != Kind::Void && value.kind != Kind::ByRef && value.kind != Kind::Resource,
                "Expected array type");
        return value;
    }

    void index(V value) const {
        require(value.kind == Kind::I32 || value.kind == Kind::NativeInt, "Invalid array index type");
    }

    Op extend(V type) const {
        if (type.kind != Kind::I32 || !type.type || !input.integer_element) {
            return Op::Nop;
        }
        switch (input.integer_element(context, type.type)) {
        case 0x04: return Op::ConvI1;
        case 0x02: case 0x05: return Op::ConvU1;
        case 0x06: return Op::ConvI2;
        case 0x03: case 0x07: return Op::ConvU2;
        default: return Op::Nop;
        }
    }

    Transition variable() const {
        const Code code = ins.code;
        const bool local = code == Code::Ldloc || code == Code::Stloc || code == Code::Ldloca;
        const auto& declarations = local ? input.locals : input.arguments;
        require(ins.operand < declarations.size(), "Variable index out of range");
        const V declared = declarations[ins.operand];
        require(declared.kind != Kind::Void, "Invalid variable type");
        if (code == Code::Ldloca || code == Code::Ldarga) {
            return managed(M::Address, 0, address_of(declared));
        }
        const bool store = code == Code::Stloc || code == Code::Starg;
        if (store) {
            if (code == Code::Stloc && top().kind == Kind::ByRef && declared.kind == Kind::ByRef &&
                top().type && declared.type && top().type != declared.type &&
                input.checked_pointer_convert) {
                const V target = input.checked_pointer_convert(context, ins.il_offset, top());
                if (target == declared) {
                    require(!top().readonly_byref || target.readonly_byref,
                            "Cannot weaken readonly managed address");
                    return managed(M::AddressCast, 1, V{});
                }
            }
            assign(top(), declared);
        } else if (declared.kind == Kind::ByRef && declared.type && input.checked_pointer_convert) {
            const V target = input.checked_pointer_convert(context, ins.il_offset, declared);
            if (target.kind == Kind::ByRef && target.type && target.type != declared.type) {
                require(!declared.readonly_byref || target.readonly_byref,
                        "Cannot weaken readonly managed address");
                return managed(M::AddressCast, 0, target);
            }
        }
        const V result = store ? V{} : declared;
        if (floating(declared.kind)) {
            return scalar(store, result, Op::Move64);
        }
        // The storage might have changed through an alias. Extend on each
        // read, including the first ldarg after a call with a narrow formal.
        return declared.kind == Kind::I32 ? scalar(store, result, store ? Op::Nop : extend(declared))
                                           : managed(M::Copy, store, result);
    }

    Transition call(M op, const ir::ManagedBinding& target) const {
        if (target.vararg_start != UINT32_MAX) {
            require(op == M::Call && target.symbol && !target.service && !target.constructor &&
                    !target.constrained_type && !target.argument_frame && !target.returns_typed_reference &&
                    target.owner.kind == Kind::Void && target.vararg_start <= target.parameters.size(),
                    "Invalid static variable argument call");
            const auto id = input.primitive ? input.primitive(context, 8) : 0;
            if (!id || target.value.kind != Kind::I32 || target.value.type != id) {
                reject("Unsupported variable argument result", Error::Unsupported);
            }
            for (const auto parameter : target.parameters) {
                if (parameter.kind != Kind::I32 || parameter.type != id) {
                    reject("Unsupported variable argument type", Error::Unsupported);
                }
            }
        }
        if (target.owner.kind == Kind::TypedRef ||
            (target.value.kind == Kind::TypedRef) != target.returns_typed_reference ||
            (target.returns_typed_reference &&
             (op != M::Call || !target.argument_frame || !input.argument_iterator_type ||
              !(target.owner == V{Kind::Value, input.argument_iterator_type}) || !input.primitive ||
              target.value.type != input.primitive(context, 0x16)))) {
            reject("Unverified typed reference producer", Error::Unsupported);
        }
        for (const auto parameter : target.parameters) {
            if ((parameter.kind == Kind::TypedRef && op != M::Call) ||
                (frame_type(parameter) && !target.argument_frame)) {
                reject("Escaping stack-only argument", Error::Unsupported);
            }
        }
        const bool construct = op == M::NewObject;
        if (target.delegate && construct) {
            require(top().kind == Kind::Function && top(1).kind == Kind::Ref,
                    "Delegate constructor requires a verified method");
            return managed(M::NewDelegate, 2, target.owner);
        }
        const bool instance = target.owner.kind != Kind::Void;
        require(instance || (!construct && op != M::CallVirt), "Missing instance call owner");
        const bool receiver = instance && !construct;
        if (target.parameters.size() > UINT16_MAX) {
            reject("Managed argument count limit exceeded", Error::LimitExceeded);
        }
        const auto count = static_cast<Index>(target.parameters.size());
        if (target.transfer != ir::CallTransfer::Normal) {
            if (instance || op != M::Call || target.service || target.constructor ||
                target.constrained_type || !target.symbol) {
                reject("Only direct managed frame transfers are supported", Error::Unsupported);
            }
            require(input.result == target.value, "Incompatible frame transfer result");
            if (target.transfer == ir::CallTransfer::Jump) {
                require(stack.empty(), "jmp requires an empty evaluation stack");
                require(input.arguments == target.parameters, "Incompatible jmp parameters");
                return managed(M::Call, 0); // Arguments are already in this frame.
            }
            require(stack.size() == count, "tail. requires only the outgoing arguments");
            require(next && next->code == Code::Ret && next->il_offset == ins.next_offset,
                    "tail. requires an immediate ret");
        }
        require(stack.size() >= count + receiver, "Missing managed call arguments");
        if (target.constrained_type != 0 && op == M::Call) {
            require(!instance && target.symbol && !target.constructor, "Invalid static interface binding");
        } else if (target.constrained_type != 0) {
            require(op == M::CallVirt && receiver, "Invalid constrained call");
            if (target.readonly_receiver) {
                require(!target.constructor && !target.service && !target.delegate &&
                        !target.function && !target.host_callback && !target.argument_frame &&
                        !target.returns_typed_reference && !target.writes_last_argument &&
                        !target.writes_receiver && target.transfer == ir::CallTransfer::Normal &&
                        target.vararg_start == UINT32_MAX,
                        "Invalid read-only constrained receiver binding");
            }
            assign(top(count), {Kind::ByRef, target.constrained_type, target.readonly_receiver});
        } else if (receiver) {
            // A value-type instance method receives the address of its payload.
            const auto owner = target.owner;
            const bool value_receiver = owner.kind == Kind::Value || integer(owner.kind) || floating(owner.kind);
            if (op == M::CallVirt && owner.kind != Kind::Ref) {
                reject("Unconstrained virtual call requires an object receiver", Error::Unsupported);
            }
            if (target.readonly_receiver) {
                require(op == M::Call && value_receiver && !target.constructor && !target.service &&
                        !target.constrained_type && !target.delegate && !target.host_callback &&
                        !target.argument_frame && !target.returns_typed_reference &&
                        !target.writes_last_argument && !target.writes_receiver &&
                        target.transfer == ir::CallTransfer::Normal && target.vararg_start == UINT32_MAX,
                        "Invalid read-only value receiver binding");
            }
            assign(top(count), value_receiver ? address_of(owner, target.readonly_receiver) : owner);
        } else if (target.readonly_receiver) {
            reject("Read-only receiver requires a value-type instance call");
        }
        for (Index i = 0; i < count; ++i) {
            assign(top(count - 1 - i), target.parameters[i]);
        }
        if (construct) {
            require(target.owner.kind != Kind::ByRef && target.owner.type != 0,
                    "Invalid constructed type");
        }
        return managed(target.delegate ? M::InvokeDelegate : op, count + receiver,
                       construct ? target.owner : target.value);
    }

    Transition field(M op, const ir::ManagedBinding& target) const {
        const bool store = op == M::StoreField || op == M::StoreStatic;
        const bool address = op == M::FieldAddress || op == M::StaticAddress;
        const bool instance = op == M::LoadField || op == M::StoreField || op == M::FieldAddress;
        require(target.value.kind != Kind::Void, "Void field type");
        // The binder proves stack-only layout and carry of borrow metadata.
        // A byref field can be read or assigned, never addressed again.
        if (target.value.kind == Kind::ByRef &&
            (!instance || target.owner.kind != Kind::Value || address)) {
            reject("Byref field requires a stack-only value", Error::Unsupported);
        }
        bool controlled = op == M::FieldAddress && target.readonly_field;
        if (instance) {
            const auto object = top(store ? 1 : 0);
            if (target.owner.kind == Kind::Ref) {
                assign(object, target.owner);
            } else if (object.kind == Kind::ByRef ||
                       (input.checking_signatures && object.kind == Kind::NativeInt)) {
                assign(object, address_of(target.owner, !store));
                controlled |= object.readonly_byref;
            } else {
                // A temporary value supports reading a copy but cannot own an
                // escaping field address or act as the target of a write.
                require(!address && !store && object.kind == Kind::Value,
                        "Field requires object or managed address");
                assign(object, target.owner);
            }
        }
        if (store) {
            assign(top(), target.value);
            return managed(op, instance ? 2 : 1);
        }
        return managed(op, instance ? 1 : 0, address ? address_of(target.value, controlled) : target.value);
    }

    Transition array(M op, const ir::ManagedBinding& target) const {
        require(target.owner.kind == Kind::Ref && target.owner.type != 0 &&
                target.value.kind != Kind::Void && target.value.kind != Kind::ByRef,
                "Invalid array binding");
        if (op == M::NewArray) {
            index(top());
            return managed(op, 1, target.owner);
        }
        const bool store = op == M::StoreElement;
        const auto array_ref = top(store ? 2 : 1);
        assign(array_ref, target.owner);
        index(top(store ? 1 : 0));
        if (store) {
            assign(top(), target.value);
            return managed(op, 3);
        }
        if (op == M::ElementAddress) {
            const bool controlled = !ins.prefixes.empty() && ins.prefixes[0].code == Code::Readonly;
            return managed(op, 2, address_of(target.value, controlled));
        }
        return managed(op, 2, target.value);
    }

    Transition bound(M op, const ir::ManagedBinding& target) const {
        if (target.owner.kind == Kind::Resource ||
            (target.value.kind == Kind::Resource &&
             (op != M::LoadField || !target.symbol || !target.value.type ||
              target.owner.kind != Kind::Ref || !target.owner.type))) {
            reject("Resource requires an authenticated instance field load", Error::Unsupported);
        }
        for (const auto parameter : target.parameters) {
            if (parameter.kind == Kind::Resource &&
                (!parameter.type || target.parameters.size() != (op == M::Call ? 1u : 2u) ||
                 (op != M::Call && op != M::NewObject) || target.service || target.delegate ||
                 !target.symbol || !(target.parameters.front() == parameter) ||
                 (op == M::Call ? target.owner.kind != Kind::Void || target.value.kind != Kind::I32
                                : target.owner.kind != Kind::Value || target.parameters[1].kind != Kind::I32))) {
                reject("Unsupported resource argument", Error::Unsupported);
            }
        }
        if (target.nonzero_result) {
            require(target.argument_frame && (op == M::Call || op == M::LoadField) &&
                    (target.value.kind == Kind::I32 || target.value.kind == Kind::NativeInt),
                    "Unproven nonzero result");
        }
        if (target.readonly_field && op != M::FieldAddress) {
            reject("Read-only field flag requires an instance field address");
        }
        if (target.readonly_receiver && op != M::Call &&
            !(op == M::CallVirt && target.constrained_type != 0)) {
            reject("Read-only receiver flag requires a direct or constrained call");
        }
        if (op != M::Call && target.vararg_start != UINT32_MAX) {
            reject("Variable argument boundary requires a direct call");
        }
        if (op != M::Arglist && !target.argument_frame &&
            (frame_type(target.owner) || frame_type(target.value))) {
            reject("Unverified argument frame use", Error::Unsupported);
        }
        if (op != M::MkRefAny && op != M::RefAnyVal && op != M::RefAnyType &&
            op != M::Call && op != M::CallVirt && op != M::NewObject &&
            !(op == M::InitObject && input.returns_typed_reference) &&
            (target.owner.kind == Kind::TypedRef || target.value.kind == Kind::TypedRef)) {
            reject("Typed reference cannot be stored or boxed", Error::Unsupported);
        }
        switch (op) {
        case M::LoadVirtualFunction:
            assign(top(), target.owner);
            return managed(op, 1, {Kind::Function, target.symbol});
        case M::LoadFunction:
            if (target.value.kind == Kind::Function) {
                require(target.symbol != 0 && !target.value.readonly_byref &&
                        (!target.value.type || target.owner.kind == Kind::Void),
                        "Invalid function pointer binding");
                return managed(op, 0, target.value);
            }
            return managed(op, 0, {Kind::Function, target.symbol});
        case M::CallIndirect: {
            const bool typed_sig = target.owner.kind == Kind::Function && target.owner.type != 0;
            if (typed_sig) {
                require(target.symbol == 0 && !target.owner.readonly_byref &&
                        top().kind == Kind::Function && top().type == target.owner.type,
                        "Indirect target differs from verified signature");
            } else {
                require(target.symbol != 0 && top().kind == Kind::Function &&
                        top().type == target.symbol,
                        "Indirect target differs from verified method");
            }
            const auto count = static_cast<Index>(target.parameters.size());
            for (Index i = 0; i < count; ++i) {
                if (target.parameters[i].kind == Kind::TypedRef || frame_type(target.parameters[i])) {
                    reject("Escaping stack-only argument", Error::Unsupported);
                }
                assign(top(count - i), target.parameters[i]);
            }
            return managed(op, count + 1, target.value);
        }
        case M::MkRefAny:
            require(target.symbol && target.owner.kind == Kind::ByRef && !target.owner.readonly_byref &&
                    target.owner.type == target.symbol && target.value.kind == Kind::TypedRef &&
                    target.value.type && target.symbol != target.value.type && input.primitive &&
                    target.value.type == input.primitive(context, 0x16) &&
                    (!input.describe || input.describe(context, target.symbol).kind != Kind::Function),
                    "Invalid typed reference construction");
            assign(top(), target.owner);
            return managed(op, 1, target.value);
        case M::RefAnyVal: case M::RefAnyType:
            require(target.owner.kind == Kind::TypedRef && target.owner.type && target.value.type &&
                    target.owner.type != target.value.type && input.primitive &&
                    target.owner.type == input.primitive(context, 0x16) &&
                    (op == M::RefAnyVal
                        ? target.symbol == target.value.type && target.value.kind == Kind::ByRef &&
                          !target.value.readonly_byref &&
                          (!input.describe || input.describe(context, target.symbol).kind != Kind::Function)
                        : !target.symbol && target.value.kind == Kind::Value),
                    "Invalid typed reference extraction");
            assign(top(), target.owner);
            // The embedded referent is a runtime tag. A mismatch throws
            // InvalidCastException on execution, not during verification.
            return managed(op, 1, target.value);
        case M::Arglist:
            require(input.vararg_method && target.owner.kind == Kind::Void && !target.symbol &&
                    target.value.kind == Kind::Value && target.value.type &&
                    target.value.type == input.argument_handle_type,
                    "Argument list requires an active variable argument method");
            return managed(op, 0, target.value);
        case M::Call: case M::CallVirt: case M::NewObject:
            return call(op, target);
        case M::LoadField: case M::FieldAddress: case M::StoreField:
        case M::LoadStatic: case M::StaticAddress: case M::StoreStatic:
            return field(op, target);
        case M::NewArray: case M::ElementAddress: case M::LoadElement: case M::StoreElement:
            return array(op, target);
        case M::CopyObject:
            require(target.symbol != 0 && target.symbol == target.value.type,
                    "Copy requires a closed storage type");
            assign(top(1), address_of(target.value));
            assign(top(), address_of(target.value, true));
            return managed(op, 2);
        case M::LoadIndirect: case M::StoreIndirect: case M::InitObject:
            assign(top(op == M::StoreIndirect ? 1 : 0), address_of(target.value, op == M::LoadIndirect));
            if (op == M::StoreIndirect) {
                assign(top(), target.value);
            }
            return managed(op, op == M::StoreIndirect ? 2 : 1,
                           op == M::LoadIndirect ? target.value : V{});
        case M::Box:
            require(target.value.kind != Kind::ByRef && target.value.kind != Kind::Function &&
                    target.value.type != 0,
                    "Invalid boxing operand type");
            assign(top(), target.value);
            if (input.is_byref_like && input.is_byref_like(context, target.value.type)) {
                if (target.value.kind != Kind::Value || target.owner.kind != Kind::Void ||
                    !ins.prefixes.empty() || !next || !next->prefixes.empty() ||
                    (next->code != Code::Brfalse && next->code != Code::Brtrue)) {
                    reject("Cannot box a byref-like type");
                }
                return scalar(1, {Kind::Ref, target.value.type});
            }
            if (target.owner.kind != Kind::Void) {
                require(target.owner.kind == Kind::Ref && target.owner.type != 0 &&
                        target.value.kind == Kind::Value, "Invalid nullable boxing target");
                return managed(op, 1, target.owner);
            }
            return managed(op, 1, {Kind::Ref, target.value.type});
        case M::Unbox:
            require(top().kind == Kind::Ref, "Unbox requires an object reference");
            require(target.symbol == target.value.type && target.value.kind != Kind::Ref &&
                    target.value.kind != Kind::Function,
                    "Unbox requires a closed value type");
            return managed(op, 1, address_of(target.value));
        case M::IsInstance: case M::CastClass: case M::UnboxAny:
            require(top().kind == Kind::Ref, "Expected object for cast");
            require(target.value.type != 0 && target.value.kind != Kind::ByRef &&
                    target.value.kind != Kind::Void && target.value.kind != Kind::Function,
                    "Invalid cast target");
            return managed(op, 1, op == M::UnboxAny ? target.value : V{Kind::Ref, target.value.type});
        case M::SizeOf:
            return managed(op, 0, i32);
        case M::TypeToken:
            require(target.value.kind != Kind::Void, "Missing runtime handle type");
            return managed(op, 0, target.value);
        case M::LoadString:
            require((ins.operand >> 24) == 0x70 && (ins.operand & 0xffffff) != 0 &&
                    target.symbol == ins.operand && target.value.kind == Kind::Ref &&
                    target.value.type != 0, "Invalid user string binding");
            return managed(op, 0, target.value);
        default:
            reject("Missing managed binding rule", Error::InternalError);
        }
    }

    // Both operand widths are part of the instruction. A mixed-width
    // operation promotes the single, never reinterprets its slot as a double.
    Transition binary_float(Kind left, Kind right) const {
        require(floating(left) && floating(right), "Invalid floating operands");
        const auto result = left == Kind::F64 || right == Kind::F64 ? f64 : f32;
        const auto binary = [&](Op op, V output = V{}) {
            return scalar(2, output, ir::floating_op(op, left, right));
        };
        switch (ins.code) {
        case Code::Add: return binary(Op::Add, result);
        case Code::Sub: return binary(Op::Sub, result);
        case Code::Mul: return binary(Op::Mul, result);
        case Code::Div: return binary(Op::Div, result);
        case Code::Rem: return binary(Op::Rem, result);
        case Code::Ceq: return binary(Op::Ceq, i32);
        case Code::Cgt: return binary(Op::Cgt, i32);
        case Code::CgtUn: return binary(Op::CgtUn, i32);
        case Code::Clt: return binary(Op::Clt, i32);
        case Code::CltUn: return binary(Op::CltUn, i32);
        case Code::Beq: return binary(Op::Beq);
        case Code::BneUn: return binary(Op::BneUn);
        case Code::Bge: return binary(Op::Bge);
        case Code::BgeUn: return binary(Op::BgeUn);
        case Code::Bgt: return binary(Op::Bgt);
        case Code::BgtUn: return binary(Op::BgtUn);
        case Code::Ble: return binary(Op::Ble);
        case Code::BleUn: return binary(Op::BleUn);
        case Code::Blt: return binary(Op::Blt);
        case Code::BltUn: return binary(Op::BltUn);
        default: reject("Invalid floating operation");
        }
    }

    Transition compare() const {
        const Code code = ins.code;
        const Kind left = top(1).kind;
        const Kind right = top().kind;
        const bool equal = code == Code::Ceq || code == Code::Beq || code == Code::BneUn;
        const bool test = code >= Code::Ceq && code <= Code::CltUn;
        if (floating(left) || floating(right)) {
            return binary_float(left, right);
        }
        if (left == Kind::Ref && right == Kind::Ref) {
            require(equal || code == Code::CgtUn, "Invalid object comparison");
        } else if (left == Kind::Function && right == Kind::Function) {
            require(equal && top(1).type != 0 && top(1).type == top().type,
                    "Invalid function pointer comparison");
        } else {
            if (left == Kind::ByRef || right == Kind::ByRef ||
                (integer(left) && integer(right) && left != right)) {
                reject("Comparison requires address or width conversion", Error::Unsupported);
            }
            require(integer(left) && left == right, "Invalid comparison operands");
            if (left != Kind::I32) {
                switch (code) {
                case Code::Cgt: return scalar(2, i32, Op::Cgt64);
                case Code::Clt: return scalar(2, i32, Op::Clt64);
                case Code::Bge: return scalar(2, {}, Op::Bge64);
                case Code::Bgt: return scalar(2, {}, Op::Bgt64);
                case Code::Ble: return scalar(2, {}, Op::Ble64);
                case Code::Blt: return scalar(2, {}, Op::Blt64);
                default: break; // Equality and unsigned operations already use the full slot.
                }
            }
        }
        return scalar(2, test ? i32 : V{});
    }

    Transition from_float(Kind source) const {
        const bool single = source == Kind::F32;
        switch (ins.code) {
        case Code::ConvR4: return scalar(1, f32, single ? Op::Nop : Op::F64ToF32);
        case Code::ConvR8: return scalar(1, f64, single ? Op::F32ToF64 : Op::Nop);
        case Code::ConvI1: return scalar(1, i32, single ? Op::F32ToI8 : Op::F64ToI8);
        case Code::ConvU1: return scalar(1, i32, single ? Op::F32ToU8 : Op::F64ToU8);
        case Code::ConvI2: return scalar(1, i32, single ? Op::F32ToI16 : Op::F64ToI16);
        case Code::ConvU2: return scalar(1, i32, single ? Op::F32ToU16 : Op::F64ToU16);
        case Code::ConvI4: return scalar(1, i32, single ? Op::F32ToI32 : Op::F64ToI32);
        case Code::ConvU4: return scalar(1, i32, single ? Op::F32ToU32 : Op::F64ToU32);
        case Code::ConvI8: return scalar(1, i64, single ? Op::F32ToI64 : Op::F64ToI64);
        case Code::ConvU8: return scalar(1, i64, single ? Op::F32ToU64 : Op::F64ToU64);
        case Code::ConvI: return scalar(1, native, single ? Op::F32ToI64 : Op::F64ToI64);
        case Code::ConvU: return scalar(1, native, single ? Op::F32ToU64 : Op::F64ToU64);
        default: reject("Invalid floating conversion");
        }
    }

    Transition conversion() const {
        const Kind kind = top().kind;
        if (ins.code == Code::ConvU && input.checked_pointer_convert) {
            const V target = input.checked_pointer_convert(context, ins.il_offset, top());
            if (target.kind == Kind::ByRef && target.type) {
                if (kind == Kind::ByRef) {
                    require(!top().readonly_byref || target.readonly_byref,
                            "Cannot weaken readonly managed address");
                    return managed(M::AddressCast, 1, target);
                }
                if (kind == Kind::I32) {
                    return managed(M::AddressNull, 1, target);
                }
            }
        }
        if (kind == Kind::ByRef) {
            if (input.checking_signatures && (ins.code == Code::ConvU || ins.code == Code::ConvI)) {
                return scalar(1, native);
            }
            reject("Managed address conversion requires provenance", Error::Unsupported);
        }
        if (floating(kind)) {
            return from_float(kind);
        }
        require(integer(kind), "Invalid integer conversion");
        switch (ins.code) {
        case Code::ConvR4: return scalar(1, f32, kind == Kind::I32 ? Op::I32ToF32 : Op::I64ToF32);
        case Code::ConvR8: return scalar(1, f64, kind == Kind::I32 ? Op::I32ToF64 : Op::I64ToF64);
        case Code::ConvRUn:
            // CoreCLR imports the adjacent unsigned-to-single idiom as one
            // rounding step. Keep both IL offsets and both execution charges.
            if (next && next->code == Code::ConvR4 && next->prefixes.empty()) {
                return scalar(1, f32, kind == Kind::I32 ? Op::U32ToF32 : Op::U64ToF32);
            }
            return scalar(1, f64, kind == Kind::I32 ? Op::U32ToF64 : Op::U64ToF64);
        case Code::ConvI1: return scalar(1, i32, Op::ConvI1);
        case Code::ConvU1: return scalar(1, i32, Op::ConvU1);
        case Code::ConvI2: return scalar(1, i32, Op::ConvI2);
        case Code::ConvU2: return scalar(1, i32, Op::ConvU2);
        case Code::ConvI4: case Code::ConvU4:
            return scalar(1, i32, kind == Kind::I32 ? Op::Nop : Op::ConvI4);
        default: {
            // This managed backend targets x64. Both native and i8 are full
            // slots. Extending a full slot via the low 32 bits would lose data.
            const bool wide = ins.code == Code::ConvI8 || ins.code == Code::ConvU8;
            const bool sign = ins.code == Code::ConvI || ins.code == Code::ConvI8;
            const auto op = kind != Kind::I32 ? Op::Nop : sign ? Op::ConvI : Op::ConvU;
            return scalar(1, wide ? V{Kind::I64, 0} : native, op);
        }
        }
    }

    Transition checked_conversion() const {
        const auto source = top().kind;
        if (source == Kind::ByRef) {
            reject("Managed address conversion requires provenance", Error::Unsupported);
        }
        require(integer(source) || floating(source), "Invalid checked conversion source");
        switch (ins.code) {
        case Code::ConvOvfI1: return numeric(Numeric::ConvOvfI1, source);
        case Code::ConvOvfI1Un: return numeric(Numeric::ConvOvfI1Un, source);
        case Code::ConvOvfU1: return numeric(Numeric::ConvOvfU1, source);
        case Code::ConvOvfU1Un: return numeric(Numeric::ConvOvfU1Un, source);
        case Code::ConvOvfI2: return numeric(Numeric::ConvOvfI2, source);
        case Code::ConvOvfI2Un: return numeric(Numeric::ConvOvfI2Un, source);
        case Code::ConvOvfU2: return numeric(Numeric::ConvOvfU2, source);
        case Code::ConvOvfU2Un: return numeric(Numeric::ConvOvfU2Un, source);
        case Code::ConvOvfI4: return numeric(Numeric::ConvOvfI4, source);
        case Code::ConvOvfI4Un: return numeric(Numeric::ConvOvfI4Un, source);
        case Code::ConvOvfU4: return numeric(Numeric::ConvOvfU4, source);
        case Code::ConvOvfU4Un: return numeric(Numeric::ConvOvfU4Un, source);
        case Code::ConvOvfI8: return numeric(Numeric::ConvOvfI8, source);
        case Code::ConvOvfI8Un: return numeric(Numeric::ConvOvfI8Un, source);
        case Code::ConvOvfU8: return numeric(Numeric::ConvOvfU8, source);
        case Code::ConvOvfU8Un: return numeric(Numeric::ConvOvfU8Un, source);
        case Code::ConvOvfI: return numeric(Numeric::ConvOvfI, source);
        case Code::ConvOvfIUn: return numeric(Numeric::ConvOvfIUn, source);
        case Code::ConvOvfU: return numeric(Numeric::ConvOvfU, source);
        case Code::ConvOvfUUn: return numeric(Numeric::ConvOvfUUn, source);
        default: reject("Missing checked conversion", Error::InternalError);
        }
    }

    Transition arithmetic() const {
        const Kind left = top(1).kind;
        const Kind right = top().kind;
        if (ins.code == Code::Mul && left == Kind::NativeInt && right == Kind::I32 &&
            stack.size() >= 3 && top(2).kind == Kind::Resource && top(2).type) {
            return managed(M::ResourceScale, 2, native);
        }
        if (ins.code == Code::Add && left == Kind::Resource && top(1).type && right == Kind::NativeInt) {
            return managed(M::ResourceAdd, 2, top(1));
        }
        if (input.checked_pointer_arithmetic) {
            if (ins.code == Code::Mul && left == Kind::NativeInt && right == Kind::I32 &&
                input.checked_pointer_arithmetic(context, ins.il_offset, true)) {
                return managed(M::AddressScale, 2, native);
            }
            if ((ins.code == Code::Add || ins.code == Code::Sub) &&
                left == Kind::ByRef && top(1).type &&
                (right == Kind::I32 || right == Kind::NativeInt) &&
                input.checked_pointer_arithmetic(context, ins.il_offset, false)) {
                auto tr = managed(ins.code == Code::Add ? M::AddressAdd : M::AddressSub, 2, top(1));
                tr.storage = {right, 0};
                return tr;
            }
        }
        if (floating(left) || floating(right)) {
            return binary_float(left, right);
        }
        if (ins.code == Code::Add && left == Kind::NativeInt && right == Kind::I32) {
            return scalar(2, native, Op::AddNativeI32);
        }
        if (ins.code == Code::Sub && left == Kind::NativeInt && right == Kind::I32) {
            return scalar(2, native, Op::SubNativeI32);
        }
        if (ins.code == Code::MulOvfUn && left == Kind::NativeInt && right == Kind::I32) {
            return numeric(Numeric::MulOvfUnNativeI32, Kind::NativeInt);
        }
        if (input.checking_signatures && (ins.code == Code::Sub || ins.code == Code::Add) &&
            ((left == Kind::NativeInt && right == Kind::I32) ||
             (left == Kind::I32 && right == Kind::NativeInt))) {
            return scalar(2, native);
        }
        if (left == Kind::ByRef || right == Kind::ByRef ||
            (integer(left) && integer(right) && left != right)) {
            reject("Arithmetic requires address or width conversion", Error::Unsupported);
        }
        require(integer(left) && left == right, "Invalid arithmetic operands");
        const V result{left, 0};
        switch (ins.code) {
        case Code::Div: return numeric(Numeric::Div, left);
        case Code::DivUn: return numeric(Numeric::DivUn, left);
        case Code::Rem: return numeric(Numeric::Rem, left);
        case Code::RemUn: return numeric(Numeric::RemUn, left);
        case Code::AddOvfUn: return numeric(Numeric::AddOvfUn, left);
        case Code::SubOvfUn: return numeric(Numeric::SubOvfUn, left);
        case Code::MulOvfUn: return numeric(Numeric::MulOvfUn, left);
        case Code::AddOvf: return managed(M::AddOvf, 2, result);
        case Code::SubOvf: return managed(M::SubOvf, 2, result);
        case Code::MulOvf: return managed(M::MulOvf, 2, result);
        default: break;
        }
        if (left == Kind::I32) {
            return scalar(2, i32);
        }
        switch (ins.code) {
        case Code::Add: return scalar(2, result, Op::Add64);
        case Code::Sub: return scalar(2, result, Op::Sub64);
        case Code::Mul: return scalar(2, result, Op::Mul64);
        case Code::And: return scalar(2, result, Op::And64);
        case Code::Or: return scalar(2, result, Op::Or64);
        case Code::Xor: return scalar(2, result, Op::Xor64);
        default: reject("Unsupported wide arithmetic", Error::Unsupported);
        }
    }

    std::uint8_t integer_view(V storage) const {
        if (!integer(storage.kind) || !storage.type) {
            return 0;
        }
        if (input.integer_element) {
            return input.integer_element(context, storage.type);
        }
        // A minimal resolver can identify primitive operands without a layout
        // provider. Require a positive identity match even at known widths.
        if (input.primitive) {
            constexpr std::uint8_t elements[]{2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 0x18, 0x19};
            for (auto code : elements) {
                if (input.primitive(context, code) == storage.type) {
                    return code;
                }
            }
        }
        return 0;
    }

    // Normalize the extension behavior only. A Boolean is a byte on read,
    // and a Char is an unsigned 16-bit code unit. Keep the declared type id.
    V access_type(V storage, std::uint8_t element, bool store) const {
        if (!element) {
            require(storage.kind == Kind::Ref && storage.type, "Expected reference storage");
            return storage;
        }
        if (element == 0x0c || element == 0x0d) {
            if (!input.primitive || !storage.type ||
                storage.kind != (element == 0x0c ? Kind::F32 : Kind::F64) ||
                storage.type != input.primitive(context, element)) {
                reject("Incompatible floating storage", Error::Unsupported);
            }
            return storage;
        }
        if (element == 0x18 && storage.kind == Kind::Function && storage.type) {
            return storage;
        }
        const auto declared = integer_view(storage);
        const auto view = declared == 2 ? 5 : declared == 3 ? 7 : declared;
        const auto kind = element == 0x18 ? Kind::NativeInt : element == 0x0a ? Kind::I64 : Kind::I32;
        // Each signed primitive has an even number and is followed by the
        // unsigned primitive of the same width. NativeInt stays distinct.
        if (storage.kind != kind || (view & ~1) != (element & ~1)) {
            reject("Incompatible integer storage", Error::Unsupported);
        }
        if (!store && element < 8 && view != element) {
            const auto id = input.primitive ? input.primitive(context, element) : 0;
            if (!id) {
                reject("Missing integer extension type", Error::Unsupported);
            }
            return {kind, id};
        }
        return storage;
    }

    // Ref with type zero is precisely the CLI null type. It reaches array
    // operations in both faulting code and the checked arm of a null test.
    // The suffix defines the stack representation, never an array identity.
    // Keep the original operation so the VM checks null after its operands.
    V array_storage(V array, std::uint8_t suffix) const {
        if (!(array == null_reference)) {
            return element(array);
        }
        if (!input.primitive || !input.describe) {
            reject("Missing primitive array operand proof", Error::Unsupported);
        }
        const auto id = input.primitive(context, suffix ? suffix : std::uint8_t{0x1c});
        if (!id) {
            reject("Missing primitive array operand identity", Error::Unsupported);
        }
        const auto value = input.describe(context, id);
        require(value.type == id && !value.readonly_byref, "Inconsistent primitive array identity");
        return value;
    }

    Transition access(bool array_access, bool store, std::uint8_t element_code) const {
        const auto count = 1u + store + array_access;
        const auto destination = top(count - 1);
        const bool unmanaged = !array_access && input.checking_signatures &&
                               destination.kind == Kind::NativeInt;
        const auto storage = array_access ? array_storage(destination, element_code)
                           : unmanaged ? array_storage(null_reference, element_code)
                           : referent(destination);
        require(!store || !destination.readonly_byref, "Write through a controlled address");
        if (array_access) {
            index(top(store ? 1 : 0));
        }
        if (!array_access && !store && ins.prefixes.empty() &&
            destination.kind == Kind::ByRef && destination.type && destination.readonly_byref &&
            element_code >= 4 && element_code <= 10 && input.checked_pointer_load) {
            const auto declared = integer_view(storage);
            const auto view = declared == 2 ? 5 : declared == 3 ? 7 : declared;
            const auto expected_kind = element_code == 0x0a ? Kind::I64 : Kind::I32;
            if (declared >= 2 && declared <= 11 &&
                (storage.kind != expected_kind || (view & ~1) != (element_code & ~1))) {
                const V result = input.checked_pointer_load(context, ins.il_offset, destination, element_code);
                if (result.kind == expected_kind && result.type && !result.readonly_byref &&
                    integer_view(result) == element_code) {
                    auto transition = managed(M::AddressLoad, 1, result);
                    transition.storage = storage;
                    return transition;
                }
            }
        }
        auto output = access_type(storage, element_code, store);
        if (array_access && !store && !element_code && destination == null_reference) {
            // A known null array can never deliver a value to the successor.
            // Keep the null verification type for reference consumers. A
            // later non-null predecessor replaces it and rechecks this block.
            output = null_reference;
        }
        if (store) {
            assign(top(), storage);
        }
        const auto op = array_access ? (store ? M::StoreElement : M::LoadElement)
                                     : (store ? M::StoreIndirect : M::LoadIndirect);
        auto transition = managed(op, count, store ? V{} : output);
        transition.storage = storage;
        return transition;
    }

    Transition block(bool copy) const {
        const auto destination = top(2);
        const bool unmanaged_dst = input.checking_signatures && destination.kind == Kind::NativeInt;
        require(unmanaged_dst || (destination.kind == Kind::ByRef && destination.type && !destination.readonly_byref),
                "Block write requires a writable managed address");
        if (copy) {
            const bool unmanaged_src = input.checking_signatures && top(1).kind == Kind::NativeInt;
            require(unmanaged_src || (top(1).kind == Kind::ByRef && top(1).type),
                    "Block read requires a managed address");
        } else {
            assign(top(1), i32);
        }
        // A cursor contains frame state, not caller-owned raw bytes. Do not
        // permit a read, write or copy to manufacture another frame handle.
        if (frame_type(destination) || (copy && frame_type(top(1)))) {
            reject("Block access to argument frame state", Error::Unsupported);
        }
        if ((!unmanaged_dst && referent(destination).kind == Kind::Function) ||
            (copy && !(input.checking_signatures && top(1).kind == Kind::NativeInt) &&
             referent(top(1)).kind == Kind::Function)) {
            reject("Block access to managed function pointer", Error::Unsupported);
        }
        require(top().kind == Kind::I32 || top().kind == Kind::NativeInt,
                "Invalid block byte count");
        return managed(copy ? M::CopyBlock : M::InitBlock, 3);
    }

    Transition unbound() const {
        const Code code = ins.code;
        if ((code >= Code::ConvOvfI1Un && code <= Code::ConvOvfUUn) ||
            (code >= Code::ConvOvfI1 && code <= Code::ConvOvfU8) ||
            code == Code::ConvOvfI || code == Code::ConvOvfU) {
            return checked_conversion();
        }
        if ((code >= Code::Beq && code <= Code::BltUn) ||
            (code >= Code::Ceq && code <= Code::CltUn)) {
            return compare();
        }
        switch (code) {
        case Code::Nop: case Code::Br: return scalar(0);
        case Code::Break: return managed(M::Break, 0);
        case Code::Cpblk: return block(true);
        case Code::Initblk: return block(false);
        case Code::Switch:
            require(top().kind == Kind::I32, "Switch requires an int32 selector");
            return managed(M::Switch, 1);
        case Code::Localloc: {
            require(stack.size() == 1 && top().kind == Kind::NativeInt, "Invalid localloc stack");
            if (!input.local_allocation) {
                reject("Unverified stack allocation", Error::Unsupported);
            }
            const auto result = input.local_allocation(context, ins.il_offset);
            if (result.kind != Kind::ByRef || !result.type || result.readonly_byref) {
                reject("Unverified stack allocation element", Error::Unsupported);
            }
            return managed(M::LocalAlloc, 1, result);
        }
        case Code::Ldnull: return managed(M::Null, 0, null_reference);
        case Code::LdcI4: return scalar(0, i32);
        case Code::LdcI8: return scalar(0, i64, Op::ConstI64);
        case Code::LdcR4: return scalar(0, f32, Op::ConstF32);
        case Code::LdcR8: return scalar(0, f64, Op::ConstF64);
        case Code::Ldarg: case Code::Ldarga: case Code::Starg:
        case Code::Ldloc: case Code::Ldloca: case Code::Stloc:
            return variable();
        case Code::Pop:
            top();
            return scalar(1);
        case Code::Dup:
            if (floating(top().kind)) {
                return scalar(0, top(), Op::Move64);
            }
            return top().kind == Kind::I32 ? scalar(0, top()) : managed(M::Copy, 0, top());
        case Code::Ldlen:
            if (!(top() == null_reference)) {
                element(top());
            }
            return managed(M::ArrayLength, 1, native);
        case Code::LdindI1: return access(false, false, 0x04);
        case Code::LdindU1: return access(false, false, 0x05);
        case Code::LdindI2: return access(false, false, 0x06);
        case Code::LdindU2: return access(false, false, 0x07);
        case Code::LdindI4: return access(false, false, 0x08);
        case Code::LdindU4: return access(false, false, 0x09);
        case Code::LdindI8: return access(false, false, 0x0a);
        case Code::LdindI: return access(false, false, 0x18);
        case Code::LdindR4: return access(false, false, 0x0c);
        case Code::LdindR8: return access(false, false, 0x0d);
        case Code::LdindRef: return access(false, false, 0);
        case Code::StindI1: return access(false, true, 0x04);
        case Code::StindI2: return access(false, true, 0x06);
        case Code::StindI4: return access(false, true, 0x08);
        case Code::StindI8: return access(false, true, 0x0a);
        case Code::StindI: return access(false, true, 0x18);
        case Code::StindR4: return access(false, true, 0x0c);
        case Code::StindR8: return access(false, true, 0x0d);
        case Code::StindRef: return access(false, true, 0);
        case Code::LdelemI1: return access(true, false, 0x04);
        case Code::LdelemU1: return access(true, false, 0x05);
        case Code::LdelemI2: return access(true, false, 0x06);
        case Code::LdelemU2: return access(true, false, 0x07);
        case Code::LdelemI4: return access(true, false, 0x08);
        case Code::LdelemU4: return access(true, false, 0x09);
        case Code::LdelemI8: return access(true, false, 0x0a);
        case Code::LdelemI: return access(true, false, 0x18);
        case Code::LdelemR4: return access(true, false, 0x0c);
        case Code::LdelemR8: return access(true, false, 0x0d);
        case Code::LdelemRef: return access(true, false, 0);
        case Code::StelemI1: return access(true, true, 0x04);
        case Code::StelemI2: return access(true, true, 0x06);
        case Code::StelemI4: return access(true, true, 0x08);
        case Code::StelemI8: return access(true, true, 0x0a);
        case Code::StelemI: return access(true, true, 0x18);
        case Code::StelemR4: return access(true, true, 0x0c);
        case Code::StelemR8: return access(true, true, 0x0d);
        case Code::StelemRef: return access(true, true, 0);
        case Code::Brfalse: case Code::Brtrue:
            if (top().kind == Kind::ByRef) {
                reject("Unsupported address branch", Error::Unsupported);
            }
            require(integer(top().kind) || top().kind == Kind::Ref ||
                    (top().kind == Kind::Function && top().type != 0), "Invalid branch operand");
            return scalar(1);
        case Code::ConvI: case Code::ConvU: case Code::ConvI4: case Code::ConvU4:
        case Code::ConvI8: case Code::ConvU8:
        case Code::ConvR4: case Code::ConvR8: case Code::ConvRUn:
        case Code::ConvU1: case Code::ConvI1: case Code::ConvI2: case Code::ConvU2:
            return conversion();
        case Code::Ckfinite:
            require(floating(top().kind), "ckfinite requires a floating operand");
            return numeric(Numeric::Ckfinite, top().kind);
        case Code::Add: case Code::Sub: case Code::Mul:
        case Code::Div: case Code::DivUn: case Code::Rem: case Code::RemUn:
        case Code::And: case Code::Or: case Code::Xor:
        case Code::AddOvf: case Code::SubOvf: case Code::MulOvf:
        case Code::AddOvfUn: case Code::SubOvfUn: case Code::MulOvfUn:
            return arithmetic();
        case Code::Neg: case Code::Not:
            if (code == Code::Neg && floating(top().kind)) {
                return top().kind == Kind::F32 ? scalar(1, f32, Op::NegF32)
                                               : scalar(1, f64, Op::NegF64);
            }
            if (top().kind != Kind::I32 && integer(top().kind)) {
                return scalar(1, {top().kind, 0}, code == Code::Not ? Op::Not64 : Op::Neg64);
            }
            assign(top(), i32);
            return scalar(1, i32);
        case Code::Shl: case Code::Shr: case Code::ShrUn:
            require(integer(top(1).kind), "Invalid shifted value");
            index(top());
            if (top(1).kind != Kind::I32) {
                const auto op = code == Code::Shl ? Op::Shl64 :
                                code == Code::Shr ? Op::Shr64 : Op::ShrUn64;
                return scalar(2, {top(1).kind, 0}, op);
            }
            return scalar(2, i32);
        case Code::Ret:
            if (frame_type(input.result) ||
                (input.result.kind == Kind::TypedRef && !input.returns_typed_reference)) {
                reject("Stack-only reference cannot escape on return", Error::Unsupported);
            }
            if (input.result.kind == Kind::Void) {
                require(stack.empty(), "Void return with residual values");
                return scalar(0);
            }
            require(stack.size() == 1, "Return requires exactly one value");
            assign(top(), input.result);
            if (input.result.kind == Kind::Resource) {
                reject("Resource return requires a verified issuer", Error::Unsupported);
            }
            if (input.result.kind == Kind::ByRef && !input.returns_borrowed_field &&
                !input.returns_borrowed_argument && !input.returns_readonly_field_address &&
                !input.returns_indexed_borrow && !input.verify_borrow_return &&
                !input.returns_checked_pointer) {
                reject("Address return requires lifetime proof", Error::Unsupported);
            }
            return input.result.kind == Kind::I32 && extend(input.result) == Op::Nop
                ? scalar(1) : managed(M::Return, 1);
        case Code::Throw:
            require(top().kind == Kind::Ref, "Expected exception object");
            if (input.exception_type && top().type != 0 && top().type != input.exception_type &&
                (!input.compatible ||
                 !input.compatible(context, top(), {Kind::Ref, input.exception_type}))) {
                reject("Wrapping non-exception objects is unsupported", Error::Unsupported);
            }
            return managed(M::Throw, 1, {}, true);
        case Code::Rethrow:
            require(stack.empty(), "Rethrow requires empty stack");
            return managed(M::Rethrow, 0);
        case Code::Leave:
            return managed(M::Leave, 0, {}, true);
        case Code::Endfilter:
            require(stack.size() == 1 && top().kind == Kind::I32,
                    "Filter requires one int32 result");
            return managed(M::EndFilter, 1);
        case Code::Endfinally:
            require(stack.empty(), "Cleanup requires empty stack");
            return managed(M::EndFinally, 0);
        default:
            reject("CIL operation outside managed subset", Error::Unsupported);
        }
    }
};

}  // namespace

Transition transfer(const ManagedInput& input, const Decoded& ins, const std::vector<ir::ValueType>& stack,
                    const ir::ManagedBinding* binding, void* context, const Decoded* next) {
    const Step step{input, ins, stack, context, next};
    const bool constrained = (ins.code == Code::Callvirt || ins.code == Code::Call) &&
                             ins.prefixes.size() == 1 &&
                             ins.prefixes.front().code == Code::Constrained;
    const bool ordered_field = ins.prefixes.size() == 1 && ins.prefixes.front().code == Code::Volatile &&
        (ins.code == Code::Ldfld || ins.code == Code::Stfld ||
         ins.code == Code::Ldsfld || ins.code == Code::Stsfld) &&
        binding && (binding->value.kind == Kind::I32 || binding->value.kind == Kind::I64 ||
                    binding->value.kind == Kind::F32 ||
                    binding->value.kind == Kind::NativeInt || binding->value.kind == Kind::Ref);
    const bool readonly_element = ins.code == Code::Ldelema && ins.prefixes.size() == 1 &&
                                  ins.prefixes.front().code == Code::Readonly;
    const bool unaligned = ins.prefixes.size() == 1 && ins.prefixes.front().code == Code::Unaligned;
    const bool tail = ins.code == Code::Call && ins.prefixes.size() == 1 &&
                      ins.prefixes.front().code == Code::Tail;
    if (unaligned) {
        const auto alignment = ins.prefixes.front().operand;
        const auto code = ins.code;
        const bool access = (code >= Code::LdindI1 && code <= Code::StindR8) ||
                            code == Code::StindI || code == Code::Ldobj || code == Code::Stobj ||
                            code == Code::Ldfld || code == Code::Stfld ||
                            code == Code::Cpblk || code == Code::Initblk;
        step.require(access && (alignment == 1 || alignment == 2 || alignment == 4),
                     "Invalid unaligned memory access");
    }
    if (!ins.prefixes.empty() && !constrained && !readonly_element && !unaligned && !ordered_field && !tail) {
        step.reject("CIL prefix outside managed subset", Error::Unsupported);
    }
    const auto expected = ins.code == Code::Jmp ? ir::CallTransfer::Jump :
                          tail ? ir::CallTransfer::Tail : ir::CallTransfer::Normal;
    if ((binding ? binding->transfer : ir::CallTransfer::Normal) != expected) {
        step.reject("Mismatched frame transfer binding");
    }
    if (constrained != (binding != nullptr && binding->constrained_type != 0)) {
        step.reject("Missing or unexpected constrained call binding");
    }
    const auto op = binding_for(ins);
    try {
        if (!op) {
            return step.unbound();
        }
        if (!binding) {
            step.reject("Missing bound managed operand", Error::Unsupported);
        }
        return step.bound(*op, *binding);
    } catch (Failure& failure) {
        if (failure.il_offset == unknown_offset) {
            failure.il_offset = ins.il_offset;
        }
        throw;
    }
}

}  // namespace novaclr::il
