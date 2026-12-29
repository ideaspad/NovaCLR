// Included by linked_scalar.cpp. The public array and stream wrappers
// share the same task and cancellation projections. The Memory<T>
// overloads have a separate ABI.
namespace stream_async {
constexpr Type task{Kind::TaskValue};
constexpr Type task_int{Kind::TaskValue, 1};
constexpr Type cancel{Kind::CancelToken};
constexpr Type integer{Kind::I32};
constexpr std::string_view tasks = "System.Threading.Tasks";
constexpr std::string_view threading = "System.Threading";

bool named(const Module& module, uint32_t token, std::string_view ns, std::string_view name,
           uint32_t flags, bool generic = false) {
    const auto& t = module.tables;
    const auto rid = token & 0xffffffu;
    if (token >> 24 != 2 || !rid || rid > t.count(2)) return false;
    const auto& cls = module.classes.at(token);
    return cls.generic == generic && !cls.enclosing && cls.attributes == flags &&
           t.string(t.get(2, rid, 2)) == ns && t.string(t.get(2, rid, 1)) == name;
}

bool token_type(Shape& shape) {
    uint32_t owner = 0;
    return shape.take({0x11}) && shape.type_def(owner) &&
           named(shape.module(), owner, threading, "CancellationToken", 0x100109);
}

bool task_type(Shape& shape, bool read, bool generic = false) {
    uint32_t owner = 0;
    if (read && !shape.take({0x15})) return false;
    return shape.take({0x12}) && shape.type_def(owner) &&
           named(shape.module(), owner, tasks, read ? "Task`1" : "Task", 0x100001, read) &&
           (!read || (generic ? shape.take({1, 0x1e, 0}) : shape.take({1, 8})));
}

bool flush_root(const Module& module, const Method& method, LinkedSignature& slots) {
    const bool wrapper = method.type == "System.IO.Stream";
    const bool inherited = wrapper && method.parameter_count == 1;
    const auto owner = module.owners.at(method.token);
    const auto base = wrapper ? owner : module.classes.at(owner).base;
    if (!linked_core_module(module) || !stream_definition(module, base, "Stream", 0x100081) ||
        (!wrapper && !stream_definition(module, owner, "MemoryStream", 0x100001)) ||
        method.impl_flags || !method.il_size || method.calling_convention != 0x20 ||
        method.flags != (inherited ? 0x1c6 : wrapper ? 0x86 : 0xc6) ||
        method.parameter_count != (wrapper && !inherited ? 0u : 1u) ||
        method.local_count != (wrapper ? 0u : 1u) || method.has_sections == wrapper)
        return false;
    const auto& t = module.tables;
    Shape sig(module, t.blob(t.get(6, method.token & 0xffffffu, 4)));
    if (!sig.take({0x20, static_cast<uint8_t>(method.parameter_count)}) || !task_type(sig, false))
        return false;
    slots = {{task, {}, true}, 0x12, {}};
    if (wrapper) {
        if (inherited) {
            if (!token_type(sig)) return false;
            slots.signature.parameters.push_back(cancel);
            slots.parameters.push_back(0x11);
        }
        return sig.end() && !method.local_signature;
    }
    const auto local = method.local_signature & 0xffffffu;
    if (!token_type(sig) || !sig.end() || method.local_signature >> 24 != 17 ||
        !local || local > t.count(17)) return false;
    Shape locals(module, t.blob(t.get(17, local, 0)));
    if (!locals.take({7, 1}) || !task_type(locals, false) || !locals.end()) return false;
    slots.signature.parameters.push_back(cancel);
    slots.parameters.push_back(0x11);
    return true;
}

constexpr Type value_int{Kind::ValueTaskInt};
constexpr Type value_void{Kind::ValueTaskInt, 1};

bool value_type(Shape& sig, bool read, bool generic = false) {
    uint32_t owner = 0;
    return (!read || sig.take({0x15})) && sig.take({0x11}) && sig.type_def(owner) &&
           named(sig.module(), owner, tasks, read ? "ValueTask`1" : "ValueTask", 0x100101, read) &&
           (!read || (generic ? sig.take({1, 0x1e, 0}) : sig.take({1, 8})));
}

bool byte_window(Shape& sig, bool read) {
    uint32_t owner = 0;
    return sig.take({0x15, 0x11}) && sig.type_def(owner) &&
           named(sig.module(), owner, "System", read ? "Memory`1" : "ReadOnlyMemory`1", 0x100109, true) &&
           sig.take({1, 5});
}

// SyncStream inherits both the Memory<byte> and the array/cancellation
// overloads. Preserve the original Stream receiver across that callvirt.
bool inherited_buffer(const Module& module, const Method& method, LinkedSignature& slots) {
    const bool read = method.name == "ReadAsync";
    if (!linked_core_module(module) || (!read && method.name != "WriteAsync") ||
        method.type != "System.IO.Stream" || method.flags != 0x1c6 || method.impl_flags ||
        method.calling_convention != 0x20 || !method.il_size || method.has_sections ||
        !stream_definition(module, module.owners.at(method.token), "Stream", 0x100081)) return false;
    Shape sig(module, {method.signature_offset, method.signature_size});
    if (method.parameter_count == 4) {
        if (method.local_signature || method.local_count || !sig.take({0x20, 4}) || !task_type(sig, read) ||
            !sig.take({0x1d, 5, 8, 8}) || !token_type(sig) || !sig.end()) return false;
        slots = {{read ? task_int : task, {{Kind::ByteArray}, integer, integer, cancel}, true},
                 static_cast<uint8_t>(read ? 0x15 : 0x12), {0x1d, 8, 8, 0x11}};
        return true;
    }
    const auto row = method.local_signature & 0xffffffu;
    const auto& t = module.tables;
    if (method.parameter_count != 2 || !sig.take({0x20, 2}) || !value_type(sig, read) ||
        !byte_window(sig, read) || !token_type(sig) || !sig.end() ||
        method.local_count != (read ? 2u : 3u) || method.local_signature >> 24 != 17 ||
        !row || row > t.count(17)) return false;
    Shape local(module, t.blob(t.get(17, row, 0)));
    uint32_t segment = 0, span = 0;
    if (!local.take({7, static_cast<uint8_t>(method.local_count), 0x15, 0x11}) || !local.type_def(segment) ||
        !named(module, segment, "System", "ArraySegment`1", 0x102109, true) || !local.take({1, 5, 0x1d, 5}) ||
        (!read && (!local.take({0x15, 0x11}) || !local.type_def(span) ||
            !named(module, span, "System", "ReadOnlySpan`1", 0x100109, true) || !local.take({1, 5}))) ||
        !local.end()) return false;
    slots = {{read ? value_int : value_void, {{read ? Kind::ByteMemory : Kind::ReadOnlyByteMemory}, cancel}, true},
             static_cast<uint8_t>(read ? 0x15 : 0x11), {0x15, 0x11}};
    return true;
}

bool memory_root(const Module& module, const Method& method, LinkedSignature& slots) {
    const bool read = method.name == "ReadAsync";
    if (!linked_core_module(module) || (!read && method.name != "WriteAsync") ||
        method.type != "System.IO.MemoryStream" || method.flags != 0xc6 || method.impl_flags ||
        method.calling_convention != 0x20 || !method.il_size || !method.has_sections ||
        method.local_count != 2 || method.local_signature >> 24 != 17) return false;
    const auto owner = module.owners.at(method.token);
    const auto& t = module.tables;
    const auto row = method.local_signature & 0xffffffu;
    if (!stream_definition(module, owner, "MemoryStream", 0x100001) ||
        !stream_definition(module, module.classes.at(owner).base, "Stream", 0x100081) ||
        !row || row > t.count(17)) return false;
    Shape sig(module, t.blob(t.get(6, method.token & 0xffffffu, 4)));
    Shape local(module, t.blob(t.get(17, row, 0)));
    uint32_t segment = 0;
    if (!sig.take({0x20, 2}) || !value_type(sig, read) || !byte_window(sig, read) ||
        !token_type(sig) || !sig.end() || !local.take({7, 2, 0x15, 0x11}) || !local.type_def(segment) ||
        !named(module, segment, "System", "ArraySegment`1", 0x102109, true) ||
        !local.take({1, 5}) || !value_type(local, read) || !local.end()) return false;
    slots = {{read ? value_int : value_void, {{read ? Kind::ByteMemory : Kind::ReadOnlyByteMemory}, cancel}, true},
             static_cast<uint8_t>(read ? 0x15 : 0x11), {0x15, 0x11}};
    return true;
}

bool root(const Module& module, const Method& method, LinkedSignature& slots) {
    if (method.type == "System.IO.Stream" && (method.parameter_count == 2 || method.parameter_count == 4))
        return inherited_buffer(module, method, slots);
    if (method.parameter_count == 2) return memory_root(module, method, slots);
    const bool read = method.name == "ReadAsync";
    const bool wrapper = method.type == "System.IO.Stream";
    if ((!read && method.name != "WriteAsync") || !linked_core_module(module) ||
        method.impl_flags || !method.il_size || method.calling_convention != 0x20 ||
        method.flags != (wrapper ? 0x86 : 0xc6) || method.parameter_count != (wrapper ? 3u : 4u) ||
        method.local_count != (wrapper ? 0u : read ? 2u : 1u) || method.has_sections == wrapper)
        return false;
    const auto owner = module.owners.at(method.token);
    const auto base = wrapper ? owner : module.classes.at(owner).base;
    if (!stream_definition(module, base, "Stream", 0x100081) ||
        (!wrapper && (method.type != "System.IO.MemoryStream" ||
                      !stream_definition(module, owner, "MemoryStream", 0x100001)))) return false;
    const auto& t = module.tables;
    Shape sig(module, t.blob(t.get(6, method.token & 0xffffffu, 4)));
    if (!sig.take({0x20, static_cast<uint8_t>(method.parameter_count)}) || !task_type(sig, read) ||
        !sig.take({0x1d, 5, 8, 8})) return false;
    slots = {{read ? task_int : task, {{Kind::ByteArray}, integer, integer}, true},
             static_cast<uint8_t>(read ? 0x15 : 0x12), {0x1d, 8, 8}};
    if (wrapper) return sig.end() && !method.local_signature;
    const auto local = method.local_signature & 0xffffffu;
    if (!token_type(sig) || !sig.end() || method.local_signature >> 24 != 17 ||
        !local || local > t.count(17)) return false;
    Shape locals(module, t.blob(t.get(17, local, 0)));
    if (!(read ? locals.take({7, 2, 8}) : locals.take({7, 1})) ||
        !task_type(locals, read) || !locals.end()) return false;
    slots.signature.parameters.push_back(cancel);
    slots.parameters.push_back(0x11);
    return true;
}

bool write_slot(const Module& module, const Method& slot) {
    if (slot.type != "System.IO.Stream" || slot.name != "WriteAsync" || slot.flags != 0x1c6 ||
        slot.impl_flags || !slot.il_size || slot.calling_convention != 0x20 || slot.parameter_count != 4)
        return false;
    const auto& t = module.tables;
    Shape sig(module, t.blob(t.get(6, slot.token & 0xffffffu, 4)));
    return sig.take({0x20, 4}) && task_type(sig, false) && sig.take({0x1d, 5, 8, 8}) &&
           token_type(sig) && sig.end();
}

// Stream uses three distinct nonvirtual wrappers and one virtual slot.
// Only the overriding slot has the typed MemoryStream local and catch.
bool copy_root(const Module& module, const Method& method, LinkedSignature& slots) {
    const auto count = method.parameter_count;
    const bool wrapper = method.type == "System.IO.Stream";
    if (method.name != "CopyToAsync" || !linked_core_module(module) || !method.il_size ||
        method.impl_flags || method.calling_convention != 0x20 || !count ||
        (wrapper ? count > 2 : count != 3) || method.flags != (wrapper ? 0x86 : 0xc6) ||
        method.local_count != (wrapper ? 0u : 4u) || method.has_sections == wrapper) return false;
    const auto owner = module.owners.at(method.token);
    const auto base = wrapper ? owner : module.classes.at(owner).base;
    if (!stream_definition(module, base, "Stream", 0x100081) ||
        (!wrapper && (method.type != "System.IO.MemoryStream" ||
                      !stream_definition(module, owner, "MemoryStream", 0x100001)))) return false;
    const auto& t = module.tables;
    Shape sig(module, t.blob(t.get(6, method.token & 0xffffffu, 4)));
    uint32_t stream = 0;
    if (!sig.take({0x20, static_cast<uint8_t>(count)}) || !task_type(sig, false) ||
        !sig.take({0x12}) || !sig.type_def(stream) || stream != base) return false;
    slots = {{task, {io_record::stream_type}, true}, 0x12, {0x12}};
    const bool sized = count > 1 && sig.take({8});
    if (!wrapper && !sized) return false;
    if (sized) {
        slots.signature.parameters.push_back(integer);
        slots.parameters.push_back(8);
    }
    if (!wrapper || (count == 2 && !sized)) {
        if (!token_type(sig)) return false;
        slots.signature.parameters.push_back(cancel);
        slots.parameters.push_back(0x11);
    }
    if (!sig.end()) return false;
    if (wrapper) return !method.local_signature;
    const auto row = method.local_signature & 0xffffffu;
    if (method.local_signature >> 24 != 17 || !row || row > t.count(17)) return false;
    Shape local(module, t.blob(t.get(17, row, 0)));
    return local.take({7, 4, 8, 8, 0x12}) && local.type_def(stream) && stream == owner &&
           task_type(local, false) && local.end();
}

std::vector<Type> locals(const Method& method) {
    if (method.type == "System.IO.Stream" && method.parameter_count == 2 &&
        (method.name == "ReadAsync" || method.name == "WriteAsync")) {
        std::vector<Type> vars{{Kind::ByteSegment}, {Kind::ByteArray}};
        if (method.name == "WriteAsync") vars.push_back({Kind::ReadOnlyByteSpan});
        return vars;
    }
    if (method.type != "System.IO.MemoryStream") return {};
    if (method.name == "CopyToAsync") return {integer, integer, io_record::memory_stream, task};
    if (method.parameter_count == 2)
        return {{Kind::ByteSegment}, method.name == "ReadAsync" ? value_int : value_void};
    return method.name == "ReadAsync" ? std::vector<Type>{integer, task_int} : std::vector<Type>{task};
}

// Canonical external TypeRefs are checked again by resolution and bind_call.
// The result and first argument distinguish the two-parameter Memory<T> slots.
bool reference(const MemberIdentity& ref) {
    const bool read = ref.name == "ReadAsync";
    const auto& b = ref.signature;
    const bool copy = ref.name == "CopyToAsync";
    const bool flush = ref.name == "FlushAsync";
    if (b.size() < (flush ? 4u : copy ? 6u : 8u) || b.size() > 23 || b[0] != 0x20 ||
        (flush ? b[1] > 1 : copy ? !b[1] || b[1] > 3 : b[1] < 2 || b[1] > 4)) return false;
    size_t i = 2;
    const auto take = [&](uint8_t tag) { return i < b.size() && b[i++] == tag; };
    const auto type = [&]() {
        if (i >= b.size()) return false;
        const auto token = metadata::accessor::compressed(metadata::ByteReader(b), i);
        return (token & 3u) == 1u && (token >> 2);
    };
    if (flush) return take(0x12) && type() && (!b[1] || (take(0x11) && type())) && i == b.size();
    if (copy) {
        if (!take(0x12) || !type() || !take(0x12) || !type()) return false;
        if (b[1] == 1) return i == b.size();
        if (i < b.size() && b[i] == 8) {
            ++i;
            if (b[1] == 2) return i == b.size();
        } else if (b[1] == 3) return false;
        return take(0x11) && type() && i == b.size();
    }
    if (b[1] == 2)
        return (!read || take(0x15)) && take(0x11) && type() && (!read || (take(1) && take(8))) &&
               take(0x15) && take(0x11) && type() && take(1) && take(5) && take(0x11) && type() &&
               i == b.size();
    return (!read || take(0x15)) && take(0x12) && type() && (!read || (take(1) && take(8))) &&
           take(0x1d) && take(5) && take(8) && take(8) &&
           (b[1] == 3 || (take(0x11) && type())) && i == b.size();
}
}  // namespace stream_async
