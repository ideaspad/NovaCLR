// Included inside Execution in src/vm/typed/execute.cpp.
// Provides:
// 1. Unified lock-guarded atomic/volatile storage helpers across locals, static fields,
//    class instance fields, struct instance fields, array elements, and null byref checks.
// 2. Execution of verified .NET 10.0.14 System.Private.CoreLib.dll IL frames for
//    System.Threading.Interlocked and System.Threading.Volatile down to true hardware/JIT
//    [Intrinsic], InternalCall, QCall, and volatile. ldfld/stfld boundaries.

std::vector<Value> interlocked_roots_;

static bool atomic_is_null(const Value& address) noexcept {
    return !address.bits && !address.index && !address.frame && !address.field && !address.stack_backed;
}

static uint64_t atomic_normalize_bits(uint8_t tag, uint64_t bits) noexcept {
    switch (tag) {
    case 2: case 5: return bits & 0xffu;
    case 4: return static_cast<uint64_t>(static_cast<uint32_t>(((bits & 0xffu) ^ 0x80u) - 0x80u));
    case 6: return static_cast<uint64_t>(static_cast<uint32_t>(((bits & 0xffffu) ^ 0x8000u) - 0x8000u));
    case 3: case 7: return bits & 0xffffu;
    case 8: case 9: case 12: return static_cast<uint32_t>(bits);
    default: return bits;
    }
}

static Value atomic_make_scalar(uint8_t tag, uint64_t bits) noexcept {
    bits = atomic_normalize_bits(tag, bits);
    if (tag == 12) return {static_cast<uint32_t>(bits), Kind::F32};
    if (tag == 13) return Value::from({Kind::F64, bits});
    if (tag == 10 || tag == 11 || ((tag == 0x18 || tag == 0x19) && sizeof(void*) == 8))
        return Value::from({Kind::I64, bits});
    return {static_cast<uint32_t>(bits), Kind::I32};
}

// Read a managed reference location (caller must hold atomic_access_lock and check null).
Value atomic_read_ref(const Value& address, Type expected, Location site) {
    if (address.kind == Kind::ReadOnlyStringAddress) {
        return {strings_.element(address.bits, interp::signed_bits(address.index)), Kind::String};
    }
    if (address.kind == Kind::StaticReferenceAddress) {
        if (!address.field) site.error(3, "invalid static reference address");
        const auto& field = plan_.fields.at(address.field);
        if (!field.is_static) site.error(3, "invalid static reference field");
        return read_static_slot(address.bits, field, site);
    }
    if (address.kind == Kind::StructReferenceAddress) {
        if (address.field) {
            const auto loaded = values_.read_ref(address.bits, address.field);
            return {loaded.bits, loaded.kind};
        }
        if (address.high == 0x0eu)
            return {strings_.element(address.bits, interp::signed_bits(address.index)), Kind::String};
        return read_object_array({address.bits, Kind::ObjectArray}, interp::signed_bits(address.index), site);
    }
    if (address.kind == Kind::ReferenceAddress) {
        if (address.frame) {
            if (address.stack_backed) site.error(3, "invalid atomic reference address");
            return slot(address, site);
        }
        if ((address.field >> 24) == 4) {
            const auto& field = plan_.fields.at(address.field);
            if (field.is_static || value_field(address.field))
                site.error(3, "invalid class reference field address");
            if (field.type == Type{Kind::Object}) {
                const auto item = storage_.object_field(address.bits, address.field);
                return {item.bits, item.kind};
            }
            const auto raw = storage_.read(address.bits, address.field);
            return {raw, raw ? field.type.kind : (expected.kind == Kind::String ? Kind::String : field.type.kind)};
        }
        if (!address.field && !address.stack_backed) {
            return {strings_.element(address.bits, interp::signed_bits(address.index)), Kind::String};
        }
    }
    site.error(3, "invalid atomic reference address");
}

// Write a managed reference location with proper GC write barrier (caller holds atomic_access_lock).
void atomic_write_ref(const Value& address, Value value, Location site) {
    if (address.read_only) site.error(3, "readonly atomic reference address");
    if (address.kind == Kind::StaticReferenceAddress) {
        if (!address.field) site.error(3, "invalid static reference address");
        const auto& field = plan_.fields.at(address.field);
        if (!field.is_static || field.read_only) site.error(3, "readonly static reference field");
        write_static_slot(address.bits, address.field, value, site);
        return;
    }
    if (address.kind == Kind::StructReferenceAddress) {
        if (address.field) {
            write_value_reference(address.bits, address.field, value, site);
        } else if (address.high == 0x0eu) {
            if (value.bits && value.kind != Kind::String) site.error(3, "invalid string element");
            strings_.set_element(address.bits, interp::signed_bits(address.index), value.bits);
        } else {
            write_object_array({address.bits, Kind::ObjectArray}, interp::signed_bits(address.index), value, site);
        }
        return;
    }
    if (address.kind == Kind::ReferenceAddress) {
        if (address.frame) {
            if (address.stack_backed) site.error(3, "invalid atomic reference address");
            slot(address, site) = value;
            return;
        }
        if ((address.field >> 24) == 4) {
            const auto& field = plan_.fields.at(address.field);
            if (field.is_static || value_field(address.field) || field.read_only)
                site.error(3, "readonly class reference field");
            if (field.type == Type{Kind::Object} && value.kind == Kind::WeakTarget) {
                heap_.weak_tables.write_field(storage_, address.bits, address.field, value.bits);
                return;
            }
            if (erased_object_field(field)) {
                storage_.set_object_field(address.bits, address.field, {value.bits, value.kind});
                return;
            }
            if (field.type.kind == Kind::WeakTarget) {
                heap_.weak_tables.write_field(storage_, address.bits, address.field, value.bits);
                return;
            }
            storage_.write(address.bits, address.field, value.bits);
            return;
        }
        if (!address.field && !address.stack_backed) {
            if (value.bits && value.kind != Kind::String) site.error(3, "invalid string element store");
            strings_.set_element(address.bits, interp::signed_bits(address.index), value.bits);
            return;
        }
    }
    site.error(3, "invalid atomic reference address");
}

// Read raw 1/2/4/8-byte scalar bits from any managed numeric byref (caller holds atomic_access_lock).
uint64_t atomic_read_bits(const Value& address, uint8_t width_bytes, Location site) {
    if (address.kind == Kind::SingleAddress) {
        return static_cast<uint32_t>(storage_.element(address.bits, interp::signed_bits(address.index)));
    }
    if (address.kind == Kind::ByteAddress) {
        if (address.frame) return slot(address, site).bits & 0xffu;
        return bytes_.read(address.bits, address.index);
    }
    if (address.kind == Kind::CharAddress) {
        if (address.frame) return slot(address, site).bits & 0xffffu;
        if (address.field) {
            const auto& field = plan_.fields.at(address.field);
            if (field.is_static) return static_cast<uint32_t>(static_integer(address.field, site)) & 0xffffu;
            if (value_field(address.field)) return static_cast<uint32_t>(values_.read_i32(address.bits, address.field)) & 0xffffu;
            return storage_.read(address.bits, address.field) & 0xffffu;
        }
        return chars_.read(address.bits, address.index, &strings_);
    }
    if (address.kind == Kind::NarrowElementAddress) {
        const auto elem = address.high;
        if (elem == 4 || elem == 5 || elem == 2) return bytes_.read(address.bits, address.index);
        if (elem == 6 || elem == 7 || elem == 3) return chars_.read(address.bits, address.index);
        site.error(3, "invalid narrow element address");
    }
    if (address.kind == Kind::NativeAddress) {
        if (address.frame) {
            const auto v = slot(address, site);
            return v.kind == Kind::F32 || v.kind == Kind::I32 ? uint64_t{v.bits} : v.numeric().bits;
        }
        if (address.field == wide_element_borrow || (!address.field && !address.stack_backed)) {
            return array_views_.read_long(address.bits, address.index);
        }
        if (address.stack_backed) {
            return blocks_.read(address.bits, address.index, width_bytes);
        }
        if (address.field) {
            const auto& field = plan_.fields.at(address.field);
            if (field.is_static) return static_wide_bits(address.field, site);
            if (value_field(address.field)) return values_.read_bits(address.bits, address.field);
            return storage_.read_bits(address.bits, address.field);
        }
        site.error(3, "invalid native atomic address");
    }
    if (address.kind == Kind::ByRef) {
        const auto old = read(address, site);
        return old.kind == Kind::I32 || old.kind == Kind::F32 ? uint64_t{old.bits} : old.numeric().bits;
    }
    site.error(3, "invalid atomic numeric address");
}

// Write raw 1/2/4/8-byte scalar bits to any managed numeric byref (caller holds atomic_access_lock).
void atomic_write_bits(const Value& address, uint8_t width_bytes, uint64_t bits, Location site) {
    if (address.read_only) site.error(3, "readonly atomic numeric address");
    if (address.kind == Kind::SingleAddress) {
        storage_.set_element(address.bits, interp::signed_bits(address.index),
                             interp::signed_bits(static_cast<uint32_t>(bits)));
        return;
    }
    if (address.kind == Kind::ByteAddress) {
        if (address.frame) {
            auto& target = slot(address, site);
            target.bits = static_cast<uint32_t>(bits & 0xffu);
        } else {
            bytes_.write(address.bits, address.index, static_cast<uint8_t>(bits & 0xffu));
        }
        return;
    }
    if (address.kind == Kind::CharAddress) {
        if (address.frame) {
            auto& target = slot(address, site);
            target.bits = static_cast<uint32_t>(bits & 0xffffu);
        } else if (address.field) {
            const auto& field = plan_.fields.at(address.field);
            const auto val = static_cast<int32_t>(bits & 0xffffu);
            if (field.is_static) static_integer(address.field, site) = val;
            else if (value_field(address.field)) values_.write_i32(address.bits, address.field, val);
            else storage_.write(address.bits, address.field, static_cast<uint32_t>(val));
        } else {
            chars_.write(address.bits, address.index, static_cast<uint16_t>(bits & 0xffffu));
        }
        return;
    }
    if (address.kind == Kind::NarrowElementAddress) {
        const auto elem = address.high;
        if (elem == 4 || elem == 5 || elem == 2) bytes_.write(address.bits, address.index, static_cast<uint8_t>(bits & 0xffu));
        else if (elem == 6 || elem == 7 || elem == 3) chars_.write(address.bits, address.index, static_cast<uint16_t>(bits & 0xffffu));
        else site.error(3, "invalid narrow element address");
        return;
    }
    if (address.kind == Kind::NativeAddress) {
        if (address.frame) {
            auto& target = slot(address, site);
            if (target.kind == Kind::F32) target = {static_cast<uint32_t>(bits), Kind::F32};
            else if (target.kind == Kind::F64) target = Value::from({Kind::F64, bits});
            else if (target.kind == Kind::I64) target = Value::from({Kind::I64, bits});
            else target = {static_cast<uint32_t>(bits), target.kind};
            return;
        }
        if (address.field == wide_element_borrow || (!address.field && !address.stack_backed)) {
            array_views_.write_long(address.bits, address.index, bits);
            return;
        }
        if (address.stack_backed) {
            blocks_.write(address.bits, address.index, width_bytes, bits);
            return;
        }
        if (address.field) {
            const auto& field = plan_.fields.at(address.field);
            if (field.read_only) site.error(3, "readonly numeric field");
            const uint64_t stored = field.type.kind == Kind::F32 ? uint64_t{static_cast<uint32_t>(bits)} : bits;
            if (field.is_static) static_wide_bits(address.field, site) = stored;
            else if (value_field(address.field)) values_.write_bits(address.bits, address.field, stored);
            else storage_.write_bits(address.bits, address.field, stored);
            return;
        }
        site.error(3, "invalid native atomic address");
    }
    if (address.kind == Kind::ByRef) {
        if (address.frame) {
            auto& target = slot(address, site);
            // The byref retains the declared local element. The intrinsic may
            // operate on unsigned bits, but ldloc reads the widened I4 slot.
            if (narrow_integer_element(address.high))
                bits = atomic_normalize_bits(static_cast<uint8_t>(address.high), bits);
            target.bits = static_cast<uint32_t>(bits);
            return;
        }
        if (address.field) {
            const auto& field = plan_.fields.at(address.field);
            if (field.read_only) site.error(3, "readonly integer field");
            uint32_t stored = static_cast<uint32_t>(bits);
            if (field.storage_element >= 2 && field.storage_element <= 7)
                stored = static_cast<uint32_t>(atomic_normalize_bits(field.storage_element, stored));
            if (field.is_static) static_integer(address.field, site) = interp::signed_bits(stored);
            else if (value_field(address.field)) values_.write_i32(address.bits, address.field, interp::signed_bits(stored));
            else storage_.write(address.bits, address.field, stored);
            return;
        }
        write(address, {static_cast<uint32_t>(bits), Kind::I32}, site);
        return;
    }
    site.error(3, "invalid atomic numeric address");
}

// ============================================================================
// Verified .NET 10.0.14 CoreLib IL execution for Interlocked & Volatile
// ============================================================================
enum class IlAtomTag : uint8_t {
    Empty, Int32, Int64, Float32, Float64, Ref, ByRef, LocalRef,
    TypeHandle, RuntimeType, Exception, StructVal
};

struct IlAtomCell {
    IlAtomTag tag = IlAtomTag::Empty;
    uint64_t bits = 0; // I32/I64/F32-bits/F64-bits, or local index, or TypeHandle/Exception id
    Value value{};     // Managed reference Value, caller ByRef Value, or StructVal

    static IlAtomCell i32(uint32_t v) noexcept { return {IlAtomTag::Int32, v, {}}; }
    static IlAtomCell i64(uint64_t v) noexcept { return {IlAtomTag::Int64, v, {}}; }
    static IlAtomCell f32(uint32_t v) noexcept { return {IlAtomTag::Float32, v, {}}; }
    static IlAtomCell f64(uint64_t v) noexcept { return {IlAtomTag::Float64, v, {}}; }
    static IlAtomCell ref(Value v) noexcept { return {IlAtomTag::Ref, 0, v}; }
    static IlAtomCell byref(Value v) noexcept { return {IlAtomTag::ByRef, 0, v}; }
};

struct InterlockedRootGuard {
    std::vector<Value>& roots;
    size_t saved;
    explicit InterlockedRootGuard(std::vector<Value>& r) noexcept : roots(r), saved(r.size()) {}
    ~InterlockedRootGuard() { roots.resize(saved); }
};

static constexpr uint32_t il_atom_type_t = 1;
static constexpr uint32_t il_atom_type_enum = 2;
static constexpr uint32_t il_atom_type_valuetype = 3;

void interlocked_raise(const LinkedInterlocked::Graph& graph, const Function& fn,
                       const Instruction& ins, uint32_t ex_id, Location site) {
#ifdef NOVACLR_BCL_AUDIT
    const auto* hash = graph.core.image.sha256.data();
    priority_linked(hash, fn.method->token, ins.il, 0u, hash, fn.method->token,
                    fn.method->type.c_str(), fn.method->name.c_str(), "throw");
#else
    (void)graph; (void)fn; (void)ins;
#endif
    const auto& rec = exception_types_.at(ex_id - 1);
    throw Raised{{6, site.token, site.il, rec.reason, site.image}, ex_id};
}

void interlocked_raise_nre(const LinkedInterlocked::Graph& graph, const Function& fn,
                           const Instruction& ins, Location site) {
    const auto id = exception_id("System.NullReferenceException", site);
    auto& rec = exception_types_.at(id - 1);
    rec.hresult = 0x80004003u;
    interlocked_raise(graph, fn, ins, id, site);
}

std::optional<IlAtomCell> interlocked_service(
    const LinkedInterlocked& binding, LinkedInterlocked::Routine id, uint32_t call_token,
    const std::vector<IlAtomCell>& args, const Function& caller_fn, const Instruction& call_ins,
    Location site) {
    using R = LinkedInterlocked::Routine;
    using CK = LinkedInterlocked::CastKind;
    const auto& graph = binding.graph();
    const auto& gen = binding.generic();

    const auto require_byref = [&](size_t idx) -> const IlAtomCell& {
        if (idx >= args.size() || (args[idx].tag != IlAtomTag::ByRef && args[idx].tag != IlAtomTag::LocalRef))
            site.error(3, "invalid interlocked byref");
        return args[idx];
    };

    switch (id) {
    case R::MemBarrierProcWideQCall:
        if (!LinkedInterlocked::process_wide_barrier())
            site.error(5, "process-wide memory barrier unavailable");
        return std::nullopt;
    case R::MemBarrier:
    case R::VolReadBarrier:
    case R::VolWriteBarrier:
        std::atomic_thread_fence(std::memory_order_seq_cst);
        return std::nullopt;

    case R::UnsafeAsRef1:
    case R::UnsafeAsRef2:
        return args.at(0);

    case R::UnsafeAsObj:
        return args.at(0);

    case R::UnsafeIsNullRef: {
        const auto& a = require_byref(0);
        if (a.tag == IlAtomTag::LocalRef) return IlAtomCell::i32(0);
        return IlAtomCell::i32(atomic_is_null(a.value) ? 1u : 0u);
    }

    case R::UnsafeBitCast: {
        const auto& a = args.at(0);
        const auto ck = graph.cast_kind(call_token);
        switch (ck) {
        case CK::R4ToI4: return IlAtomCell::i32(static_cast<uint32_t>(a.bits));
        case CK::I4ToR4: return IlAtomCell::f32(static_cast<uint32_t>(a.bits));
        case CK::R8ToI8: return IlAtomCell::i64(a.bits);
        case CK::I8ToR8: return IlAtomCell::f64(a.bits);
        case CK::ToU1: return IlAtomCell::i32(static_cast<uint32_t>(a.bits & 0xffu));
        case CK::ToU2: return IlAtomCell::i32(static_cast<uint32_t>(a.bits & 0xffffu));
        case CK::ToI4: return IlAtomCell::i32(static_cast<uint32_t>(a.bits));
        case CK::ToI8: return IlAtomCell::i64(a.bits);
        case CK::FromU1: {
            const uint32_t raw = static_cast<uint32_t>(a.bits & 0xffu);
            return IlAtomCell::i32(gen.is_signed ? static_cast<uint32_t>((raw ^ 0x80u) - 0x80u) : raw);
        }
        case CK::FromU2: {
            const uint32_t raw = static_cast<uint32_t>(a.bits & 0xffffu);
            return IlAtomCell::i32(gen.is_signed ? static_cast<uint32_t>((raw ^ 0x8000u) - 0x8000u) : raw);
        }
        case CK::FromI4: {
            const uint32_t raw = static_cast<uint32_t>(a.bits);
            return gen.element_tag == 12 ? IlAtomCell::f32(raw) : IlAtomCell::i32(raw);
        }
        case CK::FromI8:
            return gen.element_tag == 13 ? IlAtomCell::f64(a.bits) : IlAtomCell::i64(a.bits);
        default:
            site.error(3, "unsupported BitCast kind");
        }
    }

    case R::SrGetResourceString: {
        const auto& key = args.at(0);
        if (key.tag != IlAtomTag::Ref || key.value.kind != Kind::String || !key.value.bits)
            site.error(3, "invalid SR key");
        const auto text_id = linked_resource_id(graph.core, graph.core.image, key.value.bits, site);
        return IlAtomCell::ref({text_id, Kind::String});
    }

    case R::TypeIsValueTypeImpl: {
        const auto tid = static_cast<uint32_t>(args.at(0).bits);
        return IlAtomCell::i32(tid == il_atom_type_t && gen.is_value_type ? 1u : 0u);
    }

    case R::TypeIsPrimitiveImpl: {
        const auto tid = static_cast<uint32_t>(args.at(0).bits);
        return IlAtomCell::i32(tid == il_atom_type_t && gen.is_primitive ? 1u : 0u);
    }

    case R::TypeIsSubclassOf: {
        const auto self = static_cast<uint32_t>(args.at(0).bits);
        const auto base = static_cast<uint32_t>(args.at(1).bits);
        if (self == il_atom_type_t && base == il_atom_type_enum)
            return IlAtomCell::i32(gen.is_enum ? 1u : 0u);
        if (self == il_atom_type_t && base == il_atom_type_valuetype)
            return IlAtomCell::i32(gen.is_value_type ? 1u : 0u);
        return IlAtomCell::i32(0);
    }

    case R::ExchObjICall:
    case R::CasObjICall: {
        const auto& addr = require_byref(0);
        if (addr.tag != IlAtomTag::ByRef || atomic_is_null(addr.value))
            interlocked_raise_nre(graph, caller_fn, call_ins, site);
        const auto replacement = args.at(1).value;
        const std::lock_guard<std::mutex> guard(atomic_access_lock());
        const auto previous = atomic_read_ref(addr.value, gen.valid ? gen.type : Type{Kind::Object}, site);
        if (id == R::ExchObjICall || object_equal(previous, args.at(2).value, true)) {
            atomic_write_ref(addr.value, replacement, site);
        }
        return IlAtomCell::ref(previous);
    }

    case R::ExchU1: case R::ExchU2: case R::ExchI4: case R::ExchI8:
    case R::CasU1: case R::CasU2: case R::CasI4: case R::CasI8:
    case R::ExchAddI4: case R::ExchAddI8: {
        const auto& addr = require_byref(0);
        if (addr.tag != IlAtomTag::ByRef || atomic_is_null(addr.value))
            interlocked_raise_nre(graph, caller_fn, call_ins, site);
        const bool is_u1 = (id == R::ExchU1 || id == R::CasU1);
        const bool is_u2 = (id == R::ExchU2 || id == R::CasU2);
        const bool is_i8 = (id == R::ExchI8 || id == R::CasI8 || id == R::ExchAddI8);
        const uint8_t width = is_u1 ? 1u : is_u2 ? 2u : is_i8 ? 8u : 4u;
        const uint64_t mask = is_u1 ? 0xffull : is_u2 ? 0xffffull : is_i8 ? ~0ull : 0xffffffffull;
        const std::lock_guard<std::mutex> guard(atomic_access_lock());
        const uint64_t before = atomic_read_bits(addr.value, width, site) & mask;
        if (id == R::ExchU1 || id == R::ExchU2 || id == R::ExchI4 || id == R::ExchI8) {
            atomic_write_bits(addr.value, width, args.at(1).bits & mask, site);
        } else if (id == R::CasU1 || id == R::CasU2 || id == R::CasI4 || id == R::CasI8) {
            if (before == (args.at(2).bits & mask))
                atomic_write_bits(addr.value, width, args.at(1).bits & mask, site);
        } else {
            // ExchangeAdd returns old value and writes (before + delta)
            atomic_write_bits(addr.value, width, (before + args.at(1).bits) & mask, site);
        }
        return is_i8 ? IlAtomCell::i64(before) : IlAtomCell::i32(static_cast<uint32_t>(before));
    }

    default:
        site.error(5, "unsupported interlocked service");
    }
}

std::optional<IlAtomCell> interlocked_run(
    const LinkedInterlocked& binding, LinkedInterlocked::Routine routine,
    std::vector<IlAtomCell> args, size_t depth, Location caller_site) {
    using R = LinkedInterlocked::Routine;
    using F = LinkedInterlocked::Field;
    if (frames_.size() + depth >= depth_) caller_site.error(7, "interlocked call depth");
    const auto& graph = binding.graph();
    const auto& fn = graph.body(routine);
    const auto& gen = binding.generic();
    std::vector<IlAtomCell> stack;
    std::vector<IlAtomCell> locals(fn.method->local_count);

    size_t pc = 0;
    while (pc < fn.code.size()) {
        const auto& ins = fn.code[pc++];
        const Location site{fn.method->token, ins.il, fn.origin};
        if (!remaining_) site.error(7, "interlocked instruction limit");
        --remaining_;
        const auto pop = [&]() -> IlAtomCell {
            if (stack.empty()) site.error(3, "empty interlocked stack");
            auto top = stack.back();
            stack.pop_back();
            return top;
        };
        const auto op = ins.op;
        if ((op >= 0x02 && op <= 0x05) || op == 0x0e) {
            stack.push_back(args.at(ins.operand));
        } else if ((op >= 0x06 && op <= 0x09) || op == 0x11) {
            stack.push_back(locals.at(ins.operand));
        } else if ((op >= 0x0a && op <= 0x0d) || op == 0x13) {
            locals.at(ins.operand) = pop();
        } else if (op >= 0x15 && op <= 0x20) {
            stack.push_back(IlAtomCell::i32(ins.operand));
        } else switch (op) {
        case 0x0f: // ldarga.s
            stack.push_back({IlAtomTag::LocalRef, 0x80000000u | ins.operand, {}});
            break;
        case 0x12: // ldloca.s
            stack.push_back({IlAtomTag::LocalRef, ins.operand, {}});
            break;
        case 0x14: // ldnull
            stack.push_back(IlAtomCell::ref({0, Kind::Null}));
            break;
        case 0x25: { // dup
            const auto v = pop();
            stack.push_back(v);
            stack.push_back(v);
            break;
        }
        case 0x26: // pop
            (void)pop();
            break;
        case 0x2a: // ret
            if (stack.size() > 1) site.error(3, "unbalanced interlocked stack");
            if (stack.empty()) return std::nullopt;
            return pop();
        case 0x2b: // br
            pc = ins.target;
            break;
        case 0x2c: // brfalse
        case 0x2d: { // brtrue
            const auto v = pop();
            const bool truth = v.tag == IlAtomTag::Ref ? (v.value.bits != 0) : (v.bits != 0);
            if (truth == (op == 0x2d)) pc = ins.target;
            break;
        }
        case 0x33: { // bne.un
            const auto right = pop();
            const auto left = pop();
            if (left.bits != right.bits) pc = ins.target;
            break;
        }
        case 0x4a: // ldind.i4
        case 0x4c: { // ldind.i8
            const auto addr = pop();
            if (addr.tag != IlAtomTag::ByRef || atomic_is_null(addr.value))
                interlocked_raise_nre(graph, fn, ins, site);
            const std::lock_guard<std::mutex> guard(atomic_access_lock());
            const uint8_t width = (op == 0x4c) ? 8u : 4u;
            const uint64_t raw = atomic_read_bits(addr.value, width, site);
            stack.push_back(op == 0x4c ? IlAtomCell::i64(raw) : IlAtomCell::i32(static_cast<uint32_t>(raw)));
            break;
        }
        case 0x58: // add
        case 0x5f: // and
        case 0x60: { // or
            const auto right = pop();
            const auto left = pop();
            const bool wide = (left.tag == IlAtomTag::Int64 || right.tag == IlAtomTag::Int64);
            const uint64_t l = wide ? left.bits : static_cast<uint32_t>(left.bits);
            const uint64_t r = wide ? right.bits : static_cast<uint32_t>(right.bits);
            const uint64_t out = (op == 0x58) ? (l + r) : (op == 0x5f) ? (l & r) : (l | r);
            stack.push_back(wide ? IlAtomCell::i64(out) : IlAtomCell::i32(static_cast<uint32_t>(out)));
            break;
        }
        case 0x67: { // conv.i1
            const uint32_t b = static_cast<uint32_t>(pop().bits & 0xffu);
            stack.push_back(IlAtomCell::i32((b ^ 0x80u) - 0x80u));
            break;
        }
        case 0x68: { // conv.i2
            const uint32_t b = static_cast<uint32_t>(pop().bits & 0xffffu);
            stack.push_back(IlAtomCell::i32((b ^ 0x8000u) - 0x8000u));
            break;
        }
        case 0xd1: // conv.u2
            stack.push_back(IlAtomCell::i32(static_cast<uint32_t>(pop().bits & 0xffffu)));
            break;
        case 0xd2: // conv.u1
            stack.push_back(IlAtomCell::i32(static_cast<uint32_t>(pop().bits & 0xffu)));
            break;
        case 0x6a: { // conv.i8
            const auto v = pop();
            const uint64_t ext = v.tag == IlAtomTag::Int64
                ? v.bits
                : static_cast<uint64_t>(static_cast<int64_t>(interp::signed_bits(static_cast<uint32_t>(v.bits))));
            stack.push_back(IlAtomCell::i64(ext));
            break;
        }
        case 0x6e: { // conv.u8
            const auto v = pop();
            const uint64_t ext = v.tag == IlAtomTag::Int64 ? v.bits : uint64_t{static_cast<uint32_t>(v.bits)};
            stack.push_back(IlAtomCell::i64(ext));
            break;
        }
        case 0xd3: // conv.i (64-bit on x64)
        case 0xe0: { // conv.u (64-bit on x64)
            const auto v = pop();
            if constexpr (sizeof(void*) == 8) {
                const uint64_t ext = v.tag == IlAtomTag::Int64 ? v.bits
                    : (op == 0xd3 ? static_cast<uint64_t>(static_cast<int64_t>(interp::signed_bits(static_cast<uint32_t>(v.bits))))
                                  : uint64_t{static_cast<uint32_t>(v.bits)});
                stack.push_back(IlAtomCell::i64(ext));
            } else {
                stack.push_back(IlAtomCell::i32(static_cast<uint32_t>(v.bits)));
            }
            break;
        }
        case 0x72: // ldstr
            stack.push_back(IlAtomCell::ref({strings_.create(graph.text(ins.operand)), Kind::String}));
            break;
        case 0xd0: // ldtoken
            if (ins.operand == graph.enum_typedef) stack.push_back({IlAtomTag::TypeHandle, il_atom_type_enum, {}});
            else if (ins.operand == graph.valuetype_typedef) stack.push_back({IlAtomTag::TypeHandle, il_atom_type_valuetype, {}});
            else stack.push_back({IlAtomTag::TypeHandle, il_atom_type_t, {}});
            break;
        case 0xfe1c: // sizeof !!0
            stack.push_back(IlAtomCell::i32(gen.size_bytes));
            break;
        case 0x8c: { // box !!0 (for reference T in Exchange<T>/CompareExchange<T>/Volatile.Write<T>, no-op)
            const auto v = pop();
            if (v.tag != IlAtomTag::Ref) site.error(3, "unexpected non-reference box in Interlocked/Volatile");
            stack.push_back(v);
            break;
        }
        case 0x71: { // ldobj !!0 (reads local[0] in Exchange<T>/CompareExchange<T>)
            const auto addr = pop();
            if (addr.tag != IlAtomTag::LocalRef) site.error(3, "unexpected ldobj target");
            const bool is_arg = (addr.bits & 0x80000000u) != 0;
            const auto idx = static_cast<size_t>(addr.bits & 0x7fffffffu);
            stack.push_back(is_arg ? args.at(idx) : locals.at(idx));
            break;
        }
        case 0x7b: { // ldfld (Volatile*.Value or RuntimeTypeHandle.m_type)
            const auto obj = pop();
            const auto f = graph.field(ins.operand);
            if (f == F::RuntimeTypeHandleType) {
                if (obj.tag != IlAtomTag::LocalRef || !(obj.bits & 0x80000000u))
                    site.error(3, "invalid RuntimeTypeHandle");
                const auto& h = args.at(static_cast<size_t>(obj.bits & 0x7fffffffu));
                stack.push_back({IlAtomTag::RuntimeType, h.bits, {}});
                break;
            }
            if (f >= F::VolBool && f <= F::VolObj) {
                if (obj.tag != IlAtomTag::ByRef || atomic_is_null(obj.value))
                    interlocked_raise_nre(graph, fn, ins, site);
                const std::lock_guard<std::mutex> guard(atomic_access_lock());
                if (f == F::VolObj) {
                    const auto loaded = atomic_read_ref(obj.value, gen.valid ? gen.type : Type{Kind::Object}, site);
                    stack.push_back(IlAtomCell::ref(loaded));
                } else {
                    const uint8_t width = (f == F::VolBool || f == F::VolU1 || f == F::VolI1) ? 1u
                        : (f == F::VolI2 || f == F::VolU2) ? 2u
                        : (f == F::VolI4 || f == F::VolU4 || f == F::VolR4) ? 4u
                        : static_cast<uint8_t>(sizeof(void*));
                    const uint64_t raw = atomic_read_bits(obj.value, width, site);
                    if (f == F::VolR4) stack.push_back(IlAtomCell::f32(static_cast<uint32_t>(raw)));
                    else if (f == F::VolI || f == F::VolU) {
                        stack.push_back(sizeof(void*) == 8 ? IlAtomCell::i64(raw)
                                                           : IlAtomCell::i32(static_cast<uint32_t>(raw)));
                    } else {
                        const uint8_t tag = (f == F::VolBool) ? 2u : (f == F::VolI1) ? 4u : (f == F::VolU1) ? 5u
                            : (f == F::VolI2) ? 6u : (f == F::VolU2) ? 7u : (f == F::VolI4) ? 8u : 9u;
                        stack.push_back(IlAtomCell::i32(static_cast<uint32_t>(atomic_normalize_bits(tag, raw))));
                    }
                }
                break;
            }
            site.error(3, "unsupported Interlocked/Volatile ldfld");
        }
        case 0x7d: { // stfld (Volatile*.Value or Exception._message/_HResult/_xcode)
            const auto val = pop();
            const auto obj = pop();
            const auto f = graph.field(ins.operand);
            if (f == F::ExceptionMessage) {
                if (obj.tag != IlAtomTag::Exception) site.error(3, "invalid exception object");
                exception_types_.at(static_cast<size_t>(obj.bits) - 1).message = val.value.bits;
                break;
            }
            if (f == F::ExceptionHResult) {
                if (obj.tag != IlAtomTag::Exception) site.error(3, "invalid exception object");
                exception_types_.at(static_cast<size_t>(obj.bits) - 1).hresult = static_cast<uint32_t>(val.bits);
                break;
            }
            if (f == F::ExceptionXcode) {
                if (obj.tag != IlAtomTag::Exception) site.error(3, "invalid exception object");
                exception_types_.at(static_cast<size_t>(obj.bits) - 1).xcode = static_cast<uint32_t>(val.bits);
                break;
            }
            if (f >= F::VolBool && f <= F::VolObj) {
                if (obj.tag != IlAtomTag::ByRef || atomic_is_null(obj.value))
                    interlocked_raise_nre(graph, fn, ins, site);
                const std::lock_guard<std::mutex> guard(atomic_access_lock());
                if (f == F::VolObj) {
                    atomic_write_ref(obj.value, val.value, site);
                } else {
                    const uint8_t width = (f == F::VolBool || f == F::VolU1 || f == F::VolI1) ? 1u
                        : (f == F::VolI2 || f == F::VolU2) ? 2u
                        : (f == F::VolI4 || f == F::VolU4 || f == F::VolR4) ? 4u
                        : static_cast<uint8_t>(sizeof(void*));
                    atomic_write_bits(obj.value, width, val.bits, site);
                }
                break;
            }
            site.error(3, "unsupported Interlocked/Volatile stfld");
        }
        case 0x7a: { // throw
            const auto ex = pop();
            if (ex.tag != IlAtomTag::Exception || !ex.bits) site.error(3, "invalid thrown exception");
            interlocked_raise(graph, fn, ins, static_cast<uint32_t>(ex.bits), site);
        }
        case 0x28: case 0x6f: case 0x73: {
            const auto id = graph.call(ins.operand);
            if (id == R::Unsupported) site.error(5, "unsupported interlocked call");
            const auto& target = graph.body(id);
            const auto& method = *target.method;
            const bool construct = (op == 0x73);
            const auto count = method.parameter_count + (!construct && !(method.flags & 0x10u) ? 1u : 0u);
            if (count > stack.size()) site.error(3, "missing interlocked arguments");
            std::vector<IlAtomCell> params(stack.end() - count, stack.end());
            stack.resize(stack.size() - count);
            IlAtomCell created{};
            if (construct) {
                const char* ex_name = nullptr;
                if (id == R::NreCtorMsg) ex_name = "System.NullReferenceException";
                else if (id == R::NseCtorMsg) ex_name = "System.NotSupportedException";
                else site.error(5, "unsupported interlocked constructor");
                const auto ex_id = exception_id(ex_name, site);
                created = {IlAtomTag::Exception, ex_id, {}};
                params.insert(params.begin(), created);
            }
            const bool is_service = target.code.empty() || id == routine;
#ifdef NOVACLR_BCL_AUDIT
            const auto trace = [&](const char* event) {
                const auto* hash = graph.core.image.sha256.data();
                priority_linked(hash, fn.method->token, ins.il, ins.operand, hash, method.token,
                                method.type.c_str(), method.name.c_str(), event);
            };
            trace(is_service ? "service" : "enter");
#endif
            std::optional<IlAtomCell> result;
            if (is_service) {
                result = interlocked_service(binding, id, ins.operand, params, fn, ins, site);
            } else {
#ifdef NOVACLR_BCL_AUDIT
                try {
#endif
                    result = interlocked_run(binding, id, std::move(params), depth + 1, site);
#ifdef NOVACLR_BCL_AUDIT
                } catch (...) {
                    trace("unwind");
                    throw;
                }
                trace("return");
#endif
            }
            if (construct) result = created;
            if (result) stack.push_back(*result);
            break;
        }
        default:
            site.error(5, "unsupported interlocked opcode");
        }
    }
    caller_site.error(3, "interlocked method fell through");
}

void interlocked_call(Frame& frame, const Instruction& ins, const Call& call,
                      Location site, const LinkedInterlocked& binding) {
    const auto args = frame.take(call.signature.parameters.size());
    const InterlockedRootGuard guard(interlocked_roots_);
    for (const auto& a : args) interlocked_roots_.push_back(a);

    const auto& gen = binding.generic();
    const auto tag = static_cast<uint8_t>(call.id >> 8);
    const auto to_cell = [&](size_t idx, const Value& v) -> IlAtomCell {
        if (idx == 0) return IlAtomCell::byref(v);
        if (gen.valid) {
            if (!gen.is_value_type) return IlAtomCell::ref(v);
            if (gen.element_tag == 12) return IlAtomCell::f32(v.bits);
            if (gen.element_tag == 13) return IlAtomCell::f64(v.numeric().bits);
            if (gen.size_bytes == 8) return IlAtomCell::i64(v.numeric().bits);
            if (gen.size_bytes == 0) return {IlAtomTag::StructVal, 0, v};
            return IlAtomCell::i32(v.bits);
        }
        if (tag == 0x0e || tag == 0x1c) return IlAtomCell::ref(v);
        if (tag == 12) return IlAtomCell::f32(v.bits);
        if (tag == 13) return IlAtomCell::f64(v.numeric().bits);
        if (tag == 10 || tag == 11 || ((tag == 0x18 || tag == 0x19) && sizeof(void*) == 8))
            return IlAtomCell::i64(v.numeric().bits);
        return IlAtomCell::i32(v.bits);
    };

    std::vector<IlAtomCell> params;
    params.reserve(args.size());
    for (size_t i = 0; i < args.size(); ++i) params.push_back(to_cell(i, args[i]));

    const auto& entry_method = binding.target();
#ifdef NOVACLR_BCL_AUDIT
    auto audited = ins;
    if ((ins.operand >> 24) == 0xfc) audited.operand = call.method;
    linked_event(frame, audited, binding.image(), entry_method, "enter");
    std::optional<IlAtomCell> out;
    try {
        out = interlocked_run(binding, binding.root(), std::move(params), 1, site);
    } catch (...) {
        linked_event(frame, audited, binding.image(), entry_method, "unwind");
        priority_trace(entry_method.type.c_str(), entry_method.name.c_str(),
                       frame.function->method->token, ins.il, 0x20001u, entry_method.token);
        throw;
    }
    linked_event(frame, audited, binding.image(), entry_method, "return");
    priority_trace(entry_method.type.c_str(), entry_method.name.c_str(),
                   frame.function->method->token, ins.il, 0x20000u, entry_method.token);
#else
    (void)ins;
    (void)entry_method;
    const auto out = interlocked_run(binding, binding.root(), std::move(params), 1, site);
#endif
    if (!out || call.signature.result.kind == Kind::Void) return;
    if (out->tag == IlAtomTag::Ref) {
        auto rv = out->value;
        if (!rv.bits && call.signature.result.kind != Kind::Void)
            rv.kind = call.signature.result.kind;
        frame.stack.push_back(rv);
        return;
    }
    if (out->tag == IlAtomTag::Float32) {
        frame.stack.push_back({static_cast<uint32_t>(out->bits), Kind::F32});
        return;
    }
    if (out->tag == IlAtomTag::Float64) {
        frame.stack.push_back(Value::from({Kind::F64, out->bits}));
        return;
    }
    if (out->tag == IlAtomTag::Int64) {
        frame.stack.push_back(Value::from({Kind::I64, out->bits}));
        return;
    }
    if (out->tag == IlAtomTag::Int32) {
        frame.stack.push_back({static_cast<uint32_t>(out->bits), Kind::I32});
        return;
    }
    site.error(3, "invalid interlocked return value");
}

// Standalone bare-load fallback (used ONLY when neither System.Threading nor System.Private.CoreLib is registered).
Value atomic_standalone(const Call& call, const std::vector<Value>& args, Location site) {
    using Op = AtomicOp;
    const auto op = static_cast<Op>(call.id & 0xffu);
    const auto tag = static_cast<uint8_t>(call.id >> 8);
    if (op == Op::ProcessWideFence) {
        if (!LinkedInterlocked::process_wide_barrier())
            site.error(5, "process-wide memory barrier unavailable");
        return {};
    }
    if (op == Op::Fence || op == Op::ReadFence || op == Op::WriteFence) {
        std::atomic_thread_fence(std::memory_order_seq_cst);
        return {};
    }
    const auto address = args.at(0);
    if (op != Op::Load && op != Op::Read && address.read_only) site.error(3, "invalid atomic address");
    if (atomic_is_null(address)) site.error(6, "System.NullReferenceException");
    if (tag == 0x11) site.error(6, "System.NotSupportedException");
    const std::lock_guard<std::mutex> guard(atomic_access_lock());
    if (tag == 0x0e || tag == 0x1c) {
        const auto expected = call.signature.result.kind != Kind::Void ? call.signature.result
            : (args.size() > 1 ? Type{args[1].kind} : Type{Kind::Object});
        const auto previous = atomic_read_ref(address, expected, site);
        const bool should_write = op == Op::Store || op == Op::Exchange ||
            (op == Op::CompareExchange && object_equal(previous, args.at(2), true));
        if (should_write) atomic_write_ref(address, args.at(1), site);
        return op == Op::Store ? Value{} : previous;
    }
    const uint8_t width = (tag == 2 || tag == 4 || tag == 5) ? 1u
        : (tag == 3 || tag == 6 || tag == 7) ? 2u
        : (tag == 10 || tag == 11 || tag == 13 || ((tag == 0x18 || tag == 0x19) && sizeof(void*) == 8)) ? 8u
        : 4u;
    const uint64_t mask = width == 1 ? 0xffull : width == 2 ? 0xffffull : width == 4 ? 0xffffffffull : ~0ull;
    const uint64_t before = atomic_read_bits(address, width, site) & mask;
    if (op == Op::Read || op == Op::Load) return atomic_make_scalar(tag, before);
    if (op == Op::Exchange || op == Op::CompareExchange || op == Op::Store) {
        const auto get_bits = [](Value v) -> uint64_t {
            return v.kind == Kind::I32 || v.kind == Kind::F32 ? uint64_t{v.bits} : v.numeric().bits;
        };
        if (op != Op::CompareExchange || before == (get_bits(args.at(2)) & mask))
            atomic_write_bits(address, width, get_bits(args.at(1)) & mask, site);
        return op == Op::Store ? Value{} : atomic_make_scalar(tag, before);
    }
    uint64_t after = before;
    switch (op) {
    case Op::Add: after += args.at(1).numeric().bits; break;
    case Op::Increment: ++after; break;
    case Op::Decrement: --after; break;
    case Op::And: after &= args.at(1).numeric().bits; break;
    case Op::Or: after |= args.at(1).numeric().bits; break;
    default: site.error(3, "invalid atomic operation");
    }
    atomic_write_bits(address, width, after & mask, site);
    return atomic_make_scalar(tag, (op == Op::And || op == Op::Or) ? before : (after & mask));
}
