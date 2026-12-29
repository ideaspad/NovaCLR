// Included inside execute.cpp (inside anonymous namespace or Execution helper scope)
// Bounded verified CIL interpreter for System.Collections.Generic.PriorityQueue<TElement, TPriority>.

struct PqVal {
    enum class K : uint8_t {
        Null = 0,
        I32,
        I64,
        F32,
        F64,
        String,
        Object,
        Queue,
        Unordered,
        NodeArray,
        NodeTuple,
        DefaultComparer,
        ComparisonComparer,
        StringComparer,
        RuntimeTypeHandle,
        RuntimeType,
        TypeHandleVal,
        MethodTablePtr,
        ResourceMgr,
        BoxedI32,
        BoxedGeneric,
        ExceptionObj,
        ByRefArg,
        ByRefLocal,
        ByRefQueueField,
        ByRefArrayElem,
        ByRefOutSlot,
    };

    K k = K::Null;
    uint64_t u = 0;
    uint32_t aux = 0;
    uint32_t aux2 = 0;
    LinkedPriorityQueueState::NodePair pair{};
    std::string ex_reason;
    uint32_t ex_msg = 0;
    uint32_t ex_param = 0;
    bool ex_has_actual = false;
    int32_t ex_actual_i32 = 0;

    static PqVal i32(int32_t v) noexcept {
        PqVal r; r.k = K::I32; r.u = static_cast<uint64_t>(static_cast<uint32_t>(v)); return r;
    }
    static PqVal u32(uint32_t v) noexcept {
        PqVal r; r.k = K::I32; r.u = static_cast<uint64_t>(v); return r;
    }
    static PqVal i64(int64_t v) noexcept {
        PqVal r; r.k = K::I64; r.u = static_cast<uint64_t>(v); return r;
    }
    static PqVal f32_bits(uint32_t bits) noexcept {
        PqVal r; r.k = K::F32; r.u = bits; return r;
    }
    static PqVal f64_bits(uint64_t bits) noexcept {
        PqVal r; r.k = K::F64; r.u = bits; return r;
    }
    static PqVal str(uint32_t id) noexcept {
        PqVal r; r.k = K::String; r.u = id; return r;
    }
    static PqVal obj(uint32_t id) noexcept {
        PqVal r; r.k = K::Object; r.u = id; return r;
    }
    int32_t as_i32() const noexcept { return static_cast<int32_t>(static_cast<uint32_t>(u)); }
    uint32_t as_u32() const noexcept { return static_cast<uint32_t>(u); }
    int64_t as_i64() const noexcept { return static_cast<int64_t>(u); }
    uint64_t as_u64() const noexcept { return u; }
    float as_f32() const noexcept {
        const uint32_t bits = static_cast<uint32_t>(u);
        float out = 0.0f;
        std::memcpy(&out, &bits, sizeof(out));
        return out;
    }
    double as_f64() const noexcept {
        double out = 0.0;
        std::memcpy(&out, &u, sizeof(out));
        return out;
    }
    bool truthy() const noexcept {
        switch (k) {
        case K::Null: return false;
        case K::I32: return static_cast<uint32_t>(u) != 0;
        case K::I64: return u != 0;
        case K::F32: return static_cast<uint32_t>(u) != 0;
        case K::F64: return u != 0;
        case K::String:
        case K::Object:
        case K::Queue:
        case K::Unordered:
        case K::NodeArray:
        case K::ComparisonComparer:
        case K::StringComparer:
        case K::ResourceMgr:
            return u != 0;
        case K::DefaultComparer:
        case K::BoxedI32:
        case K::BoxedGeneric:
        case K::RuntimeType:
        case K::RuntimeTypeHandle:
        case K::MethodTablePtr:
        case K::ExceptionObj:
            return true;
        default:
            return u != 0;
        }
    }
};

struct PqFault {
    std::string reason;
    uint32_t msg = 0;
    uint32_t param = 0;
    bool has_actual = false;
    int32_t actual_i32 = 0;
    uint32_t existing_raised_id = 0; // non-zero if propagated directly from a user callback Raised
};

static PqVal pq_cell_to_val(const LinkedPriorityQueueState::Cell& c, PqElemTag tag) noexcept {
    switch (tag) {
    case PqElemTag::I32:
    case PqElemTag::U32: return PqVal::u32(static_cast<uint32_t>(c.bits));
    case PqElemTag::I64:
    case PqElemTag::U64: return PqVal::i64(static_cast<int64_t>(c.bits));
    case PqElemTag::F32: return PqVal::f32_bits(static_cast<uint32_t>(c.bits));
    case PqElemTag::F64: return PqVal::f64_bits(c.bits);
    case PqElemTag::String: return PqVal::str(static_cast<uint32_t>(c.bits));
    case PqElemTag::Object: return PqVal::obj(static_cast<uint32_t>(c.bits));
    default: return {};
    }
}

static LinkedPriorityQueueState::Cell pq_val_to_cell(const PqVal& v, PqElemTag tag) noexcept {
    LinkedPriorityQueueState::Cell c{};
    switch (tag) {
    case PqElemTag::I32:
    case PqElemTag::U32: c.bits = static_cast<uint32_t>(v.u); c.kind = 0; break;
    case PqElemTag::I64:
    case PqElemTag::U64: c.bits = v.u; c.kind = 0; break;
    case PqElemTag::F32: c.bits = static_cast<uint32_t>(v.u); c.kind = 0; break;
    case PqElemTag::F64: c.bits = v.u; c.kind = 0; break;
    case PqElemTag::String: c.bits = static_cast<uint32_t>(v.u); c.kind = 1; break;
    case PqElemTag::Object: c.bits = static_cast<uint32_t>(v.u); c.kind = 2; break;
    default: break;
    }
    return c;
}

static PqVal pq_comparer_cell_to_val(const LinkedPriorityQueueState::Cell& c, PqElemTag prio) noexcept {
    if (c.kind == 0 && c.bits == 0) return PqVal{};
    PqVal v;
    if (c.kind == 2) { v.k = PqVal::K::Object; v.u = c.bits; }
    else if (c.kind == 3) { v.k = PqVal::K::DefaultComparer; v.u = static_cast<uint64_t>(prio); }
    else if (c.kind == 4) { v.k = PqVal::K::ComparisonComparer; v.u = c.bits; v.aux = c.aux; v.aux2 = c.aux2; }
    else if (c.kind == 5) { v.k = PqVal::K::StringComparer; v.u = c.bits; v.aux = c.aux; }
    return v;
}

static LinkedPriorityQueueState::Cell pq_val_to_comparer_cell(const PqVal& v) noexcept {
    LinkedPriorityQueueState::Cell c{};
    switch (v.k) {
    case PqVal::K::Null: break;
    case PqVal::K::Object: c.kind = 2; c.bits = v.u; break;
    case PqVal::K::DefaultComparer: c.kind = 3; c.bits = v.u; break;
    case PqVal::K::ComparisonComparer: c.kind = 4; c.bits = v.u; c.aux = v.aux; c.aux2 = v.aux2; break;
    case PqVal::K::StringComparer: c.kind = 5; c.bits = v.u; c.aux = v.aux; break;
    default: break;
    }
    return c;
}

static PqVal pq_default_val(PqElemTag tag) noexcept {
    return pq_cell_to_val({}, tag);
}

static std::u16string pq_i32_to_u16(int32_t v) {
    const std::string s = std::to_string(v);
    return std::u16string(s.begin(), s.end());
}

static std::u16string pq_format_2(const std::u16string& fmt, const std::u16string& a0, const std::u16string& a1) {
    std::u16string out;
    out.reserve(fmt.size() + a0.size() + a1.size());
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] == u'{' && i + 2 < fmt.size() && fmt[i + 2] == u'}') {
            if (fmt[i + 1] == u'0') { out += a0; i += 2; continue; }
            if (fmt[i + 1] == u'1') { out += a1; i += 2; continue; }
        }
        out.push_back(fmt[i]);
    }
    return out;
}

static bool pq_vals_equal(const PqVal& a, const PqVal& b) noexcept {
    if (a.k == PqVal::K::F64 || b.k == PqVal::K::F64) return a.as_f64() == b.as_f64();
    if (a.k == PqVal::K::F32 || b.k == PqVal::K::F32) return a.as_f32() == b.as_f32();
    if (a.k == PqVal::K::Null && b.k == PqVal::K::Null) return true;
    if (a.k == PqVal::K::Null) return !b.truthy();
    if (b.k == PqVal::K::Null) return !a.truthy();
    if (a.k == PqVal::K::DefaultComparer && b.k == PqVal::K::DefaultComparer) return true;
    if (a.k == PqVal::K::DefaultComparer || b.k == PqVal::K::DefaultComparer) return false;
    if (a.k == PqVal::K::ComparisonComparer && b.k == PqVal::K::ComparisonComparer) return a.u == b.u;
    if (a.k == PqVal::K::ComparisonComparer || b.k == PqVal::K::ComparisonComparer) return false;
    if (a.k == PqVal::K::StringComparer && b.k == PqVal::K::StringComparer) return a.u == b.u;
    if (a.k == PqVal::K::StringComparer || b.k == PqVal::K::StringComparer) return false;
    return a.u == b.u;
}
