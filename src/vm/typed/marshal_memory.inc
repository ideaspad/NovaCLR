// Included by runtime_helper.cpp. The image owns a virtual address space;
// this code never treats a managed integer as a process pointer.
namespace {

enum class MarshalOp : uint32_t {
    Global = 0x200, Task, ResizeGlobal, ResizeTask, FreeGlobal, FreeTask, FreeBStr,
    ClearGlobal, ClearTask, ClearBStr,
    ToGlobalAnsi, ToGlobalAuto, ToGlobalUni, ToTaskAnsi, ToTaskAuto, ToTaskUtf8, ToTaskUni, ToBStr,
    FromAnsi, FromAuto, FromUtf8, FromUni, FromBStr,
    SetPInvoke, SetSystem, GetPInvoke, GetSystem, End
};

// Called only after the Marshal facade, assembly identity and absence of
// generic substitutions have been checked.
bool bind_marshal_memory(const BindingRequest& request, Call& result) {
    using Op = MarshalOp;
    constexpr Type pointer{sizeof(void*) == 8 ? Kind::I64 : Kind::I32};
    constexpr Type text{Kind::String}, integer{Kind::I32};
    const auto bind = [&](Op operation, Type output, std::initializer_list<Type> args = {}) {
        result = {{output, args, false}, {}, request.token, Builtin::RuntimeHelper,
                  static_cast<uint32_t>(operation)};
        return true;
    };
    const auto& sig = request.shape;
    const auto name = request.name;
    if (name == "AllocHGlobal") {
        if (sig.end({0, 1, 0x18, 8})) return bind(Op::Global, pointer, {integer});
        return sig.end({0, 1, 0x18, 0x18}) && bind(Op::Global, pointer, {pointer});
    }
    if (name == "AllocCoTaskMem" && sig.end({0, 1, 0x18, 8})) return bind(Op::Task, pointer, {integer});
    if (name == "ReAllocHGlobal" && sig.end({0, 2, 0x18, 0x18, 0x18}))
        return bind(Op::ResizeGlobal, pointer, {pointer, pointer});
    if (name == "ReAllocCoTaskMem" && sig.end({0, 2, 0x18, 0x18, 8}))
        return bind(Op::ResizeTask, pointer, {pointer, integer});
    if (sig.end({0, 1, 1, 0x18})) {
        if (name == "FreeHGlobal") return bind(Op::FreeGlobal, {}, {pointer});
        if (name == "FreeCoTaskMem") return bind(Op::FreeTask, {}, {pointer});
        if (name == "FreeBSTR") return bind(Op::FreeBStr, {}, {pointer});
        if (name == "ZeroFreeGlobalAllocAnsi" || name == "ZeroFreeGlobalAllocUnicode")
            return bind(Op::ClearGlobal, {}, {pointer});
        if (name == "ZeroFreeCoTaskMemAnsi" || name == "ZeroFreeCoTaskMemUTF8" ||
            name == "ZeroFreeCoTaskMemUnicode") return bind(Op::ClearTask, {}, {pointer});
        if (name == "ZeroFreeBSTR") return bind(Op::ClearBStr, {}, {pointer});
    }
    if (sig.end({0, 1, 0x18, 0x0e})) {
        if (name == "StringToHGlobalAnsi") return bind(Op::ToGlobalAnsi, pointer, {text});
        if (name == "StringToHGlobalAuto") return bind(Op::ToGlobalAuto, pointer, {text});
        if (name == "StringToHGlobalUni") return bind(Op::ToGlobalUni, pointer, {text});
        if (name == "StringToCoTaskMemAnsi") return bind(Op::ToTaskAnsi, pointer, {text});
        if (name == "StringToCoTaskMemAuto") return bind(Op::ToTaskAuto, pointer, {text});
        if (name == "StringToCoTaskMemUTF8") return bind(Op::ToTaskUtf8, pointer, {text});
        if (name == "StringToCoTaskMemUni") return bind(Op::ToTaskUni, pointer, {text});
        if (name == "StringToBSTR") return bind(Op::ToBStr, pointer, {text});
    }
    const auto decode = [&](Op op) {
        if (sig.end({0, 1, 0x0e, 0x18})) return bind(op, text, {pointer});
        return op != Op::FromBStr && sig.end({0, 2, 0x0e, 0x18, 8}) && bind(op, text, {pointer, integer});
    };
    if (name == "PtrToStringAnsi") return decode(Op::FromAnsi);
    if (name == "PtrToStringAuto") return decode(Op::FromAuto);
    if (name == "PtrToStringUTF8") return decode(Op::FromUtf8);
    if (name == "PtrToStringUni") return decode(Op::FromUni);
    if (name == "PtrToStringBSTR") return decode(Op::FromBStr);
    if (sig.end({0, 1, 1, 8})) {
        if (name == "SetLastPInvokeError") return bind(Op::SetPInvoke, {}, {integer});
        if (name == "SetLastSystemError") return bind(Op::SetSystem, {}, {integer});
    }
    if (sig.end({0, 0, 8})) {
        if (name == "GetLastPInvokeError" || name == "GetLastWin32Error") return bind(Op::GetPInvoke, integer);
        if (name == "GetLastSystemError") return bind(Op::GetSystem, integer);
    }
    return false;
}

}  // namespace

uint64_t TypeMemory::resize(Storage& storage, Family family, uint64_t address, uint64_t size) {
    if (size > static_cast<uint64_t>(INT32_MAX)) throw StorageError{7, "virtual allocation exceeds limit"};
    const auto count = static_cast<uint32_t>(size);
    if (!address) return reserve(storage, family, 0, count);
    const auto it = blocks_.find(address);
    if (it == blocks_.end() || it->second.family != family)
        throw StorageError{5, "invalid virtual reallocation"};
    if (!count && family == Family::Task) {
        blocks_.erase(it);
        return 0;
    }

    // Reserve and copy before revoking the original range. The cumulative
    // allocation charge prevents resize/free loops from evading the budget.
    const auto next = reserve(storage, family, 0, count);
    const auto& src = it->second.bytes;
    auto& dst = blocks_.at(next).bytes;
    std::copy_n(src.begin(), std::min(src.size(), dst.size()), dst.begin());
    blocks_.erase(it);
    return next;
}

void TypeMemory::release(Family family, uint64_t address, bool clear) {
    if (!address) return;
    const uint32_t prefix = family == Family::BStr ? 4u : 0u;
    const auto it = address >= prefix ? blocks_.find(address - prefix) : blocks_.end();
    if (it == blocks_.end() || it->second.family != family)
        throw StorageError{5, "invalid virtual release"};
    if (clear) {
        // Wipe the complete association, including data beyond embedded NULs.
        auto& bytes = it->second.bytes;
        volatile uint8_t* data = bytes.data();
        for (size_t i = 0; i < bytes.size(); ++i) data[i] = 0;
    }
    blocks_.erase(it);
}

uint64_t TypeMemory::encode(Storage& storage, StringPool& strings, Family family, Codec codec, uint32_t text) {
    if (!text) return 0;
    const auto& source = strings.text(text);
    // StringPool bounds every string to fewer than 8M UTF-16 units.
    if (codec == Codec::Unicode) {
        const uint32_t prefix = family == Family::BStr ? 4u : 0u;
        const auto size = static_cast<uint32_t>(source.size()) * 2u;
        const auto base = reserve(storage, family, 0, prefix + size + 2u);
        auto& bytes = blocks_.at(base).bytes;
        if (prefix) access(base, 0, 4, true, size);
        size_t offset = prefix;
        for (const auto unit : source) {
            bytes[offset++] = static_cast<uint8_t>(unit);
            bytes[offset++] = static_cast<uint8_t>(unit >> 8);
        }
        return base + prefix;
    }

    // No host code page is consulted. Only ASCII is guaranteed to convert
    // identically across Windows ANSI code pages.
    if (codec == Codec::Ansi && std::any_of(source.begin(), source.end(), [](char16_t c) { return c > 127; }))
        throw StorageError{5, "non-ASCII Windows ANSI conversion requires a code page"};
    std::vector<uint8_t> encoded(source.size() * 3u);
    const auto written = bcl::net10::encoding::Encoder{}.convert(
        source.data(), source.size(), encoded.data(), encoded.size(), true);
    if (written.status != bcl::net10::encoding::Status::Ok || !written.completed)
        throw StorageError{3, "UTF-8 encoding failed"};
    const auto base = reserve(storage, family, 0, static_cast<uint32_t>(written.written) + 1u);
    std::copy_n(encoded.begin(), written.written, blocks_.at(base).bytes.begin());
    return base;
}

uint32_t TypeMemory::decode(StringPool& strings, Codec codec, uint64_t address, bool counted, int32_t length,
                            bool bstr) {
    if (!address) {
        if (counted || bstr) throw StorageError{6, "System.ArgumentNullException"};
        return 0;
    }
    if (counted && length < 0) throw StorageError{6, "System.ArgumentOutOfRangeException"};

    auto it = blocks_.upper_bound(address);
    if (it == blocks_.begin()) throw StorageError{5, "unknown virtual string"};
    --it;
    const auto start = address - it->first;
    const auto& bytes = it->second.bytes;
    if (start > bytes.size()) throw StorageError{5, "invalid virtual string offset"};
    if (bstr) {
        if (it->second.family != Family::BStr || start != 4u)
            throw StorageError{5, "invalid BSTR association"};
        const auto size = access(address, -4, 4, false, 0);
        if ((size & 1u) || size > bytes.size() - 6u)
            throw StorageError{5, "invalid BSTR length"};
        counted = true;
        length = static_cast<int32_t>(size / 2u);
    }
    const size_t width = codec == Codec::Unicode ? 2u : 1u;
    const auto available = (bytes.size() - static_cast<size_t>(start)) / width;
    size_t count = counted ? static_cast<size_t>(length) : 0;
    if (count > available) throw StorageError{5, "virtual string length exceeds block"};
    if (counted && !count) return strings.create({});
    if (!available) throw StorageError{5, "missing virtual string terminator"};
    const auto* data = bytes.data() + static_cast<size_t>(start);
    if (!counted) {
        while (count < available && (data[count * width] || (width == 2 && data[count * width + 1]))) ++count;
        if (count == available) throw StorageError{5, "missing virtual string terminator"};
    }
    if (!count) return strings.create({});
    std::u16string value(count, u'\0');
    if (codec == Codec::Unicode) {
        for (size_t i = 0; i < count; ++i)
            value[i] = static_cast<char16_t>(data[2 * i] | (data[2 * i + 1] << 8));
    } else {
        if (codec == Codec::Ansi && std::any_of(data, data + count, [](uint8_t c) { return c > 127; }))
            throw StorageError{5, "non-ASCII Windows ANSI conversion requires a code page"};
        const auto read = bcl::net10::encoding::Decoder{}.convert(data, count, value.data(), value.size(), true);
        if (read.status != bcl::net10::encoding::Status::Ok || !read.completed)
            throw StorageError{3, "UTF-8 decoding failed"};
        value.resize(read.written);
    }
    return strings.create(value);
}

bool TypeMemory::handles(uint32_t id) {
    return id >= static_cast<uint32_t>(MarshalOp::Global) && id < static_cast<uint32_t>(MarshalOp::End);
}

uint64_t TypeMemory::invoke(Storage& storage, StringPool& strings, const Call& call, uint64_t first, uint64_t second) {
    using Op = MarshalOp;
#ifdef _WIN32
    constexpr Codec automatic = Codec::Unicode;
    constexpr Codec ansi = Codec::Ansi;
#else
    constexpr Codec automatic = Codec::Utf8;
    constexpr Codec ansi = Codec::Utf8;
#endif
    const auto op = static_cast<Op>(call.id);
    const auto text = static_cast<uint32_t>(first);
    const auto read = [&](Codec codec, bool bstr = false) {
        return decode(strings, codec, first, call.signature.parameters.size() == 2,
                      interp::signed_bits(static_cast<uint32_t>(second)), bstr);
    };
    switch (op) {
    case Op::Global: return resize(storage, Family::Global, 0, first);
    case Op::Task: return resize(storage, Family::Task, 0, first);
    case Op::ResizeGlobal: return resize(storage, Family::Global, first, second);
    case Op::ResizeTask: return resize(storage, Family::Task, first, second);
    case Op::FreeGlobal: case Op::ClearGlobal: release(Family::Global, first, op == Op::ClearGlobal); return 0;
    case Op::FreeTask: case Op::ClearTask: release(Family::Task, first, op == Op::ClearTask); return 0;
    case Op::FreeBStr: case Op::ClearBStr: release(Family::BStr, first, op == Op::ClearBStr); return 0;
    case Op::ToGlobalAnsi: return encode(storage, strings, Family::Global, ansi, text);
    case Op::ToGlobalAuto: return encode(storage, strings, Family::Global, automatic, text);
    case Op::ToGlobalUni: return encode(storage, strings, Family::Global, Codec::Unicode, text);
    case Op::ToTaskAnsi: return encode(storage, strings, Family::Task, ansi, text);
    case Op::ToTaskAuto: return encode(storage, strings, Family::Task, automatic, text);
    case Op::ToTaskUtf8: return encode(storage, strings, Family::Task, Codec::Utf8, text);
    case Op::ToTaskUni: return encode(storage, strings, Family::Task, Codec::Unicode, text);
    case Op::ToBStr: return encode(storage, strings, Family::BStr, Codec::Unicode, text);
    case Op::FromAnsi: return read(ansi);
    case Op::FromAuto: return read(automatic);
    case Op::FromUtf8: return read(Codec::Utf8);
    case Op::FromUni: return read(Codec::Unicode);
    case Op::FromBStr: return read(Codec::Unicode, true);
    case Op::SetPInvoke: case Op::SetSystem: case Op::GetPInvoke: case Op::GetSystem: {
        // Model the two distinct thread-local values per image without
        // reading or modifying the embedding host's own platform state.
        static std::atomic<uint64_t> next{1};
        static thread_local const uint64_t id = next.fetch_add(1, std::memory_order_relaxed);
        if (!errors_.count(id)) storage.charge(128);
        auto& slots = errors_[id];
        if (op == Op::GetSystem) return slots.platform;
        if (op == Op::GetPInvoke) return slots.pinvoke;
        if (op == Op::SetSystem) slots.platform = static_cast<uint32_t>(first);
        else slots.pinvoke = static_cast<uint32_t>(first);
        return 0;
    }
    case Op::End: break;
    }
    throw StorageError{3, "unknown virtual marshal operation"};
}
