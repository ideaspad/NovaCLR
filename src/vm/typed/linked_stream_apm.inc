// Included by linked_scalar.cpp after linked_stream_work.inc.
// Stream+SyncStream inherits the Memory<byte> and ReadOnlyMemory<byte>
// async slots from Stream and routes them through Stream's original APM
// pipeline (BeginEnd* -> TaskFactory.FromAsyncTrim -> SyncStream.Begin*/End*
// -> MemoryStream/NullStream inner stream). Every managed frame executes
// original .NET 10.0.14 CoreLib IL; only genuine VM/runtime boundaries
// (MethodTable override checks, delegate ctors, Task/TaskToAsyncResult/
// SemaphoreSlim/ExecutionContext primitives) are recorded as services.

namespace stream_apm {
using namespace stream_apm_slot;
using stream_async::cancel;
using stream_async::integer;
using stream_async::named;
using stream_async::task;
using stream_async::task_int;
using stream_async::tasks;
using stream_async::threading;
using stream_work::class_slot;
using stream_work::closure_type;
using Op = StreamApmOp;
using R = StreamApmRole;
constexpr auto stream = io_record::stream_type;
constexpr Type async_res{Kind::AsyncResult};
constexpr Type byte_array{Kind::ByteArray};
constexpr Type awaiter_int{Kind::TaskAwaiter, 1};
constexpr Type awaiter_addr{Kind::TaskAwaiterAddress, 1};
constexpr Type cancel_addr{Kind::CancelAddress};

// ReadWriteTask field indices encoded in edge.data[1].
using WorkField = StreamApmWorkField;

// Closure cache slot indices encoded in edge.data[1].
enum class CacheSlot : uint32_t {
    BeginRead = 0, EndRead = 1, BeginWrite = 2, EndWrite = 3,
    WorkRead = 4, WorkWrite = 5, Ready = 6,
    InvokeMain = 7, InvokeCache = 8
};

// The public Memory<byte> ABI represents byte arrays and default views.
// TryGetArray is executed. A non-array result would require MemoryManager
// and a pooled buffer, so make its sole entry an explicit unsupported edge.
bool pool_entry(const LinkedFunction& body, const Instruction& ins) {
    if (!body.synchronized_buffer() || !body.async_memory() || ins.op != 0x28 || ins.operand >> 24 != 10)
        return false;
    const auto& fn = body.function;
    const auto& m = *body.module;
    const auto& t = m.tables;
    const auto row = ins.operand & 0xffffffu;
    if (!row || row > t.count(10) || t.string(t.get(10, row, 1)) != "get_Shared") return false;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return false;
    Shape spec(m, t.blob(t.get(27, parent >> 3, 0)));
    uint32_t pool = 0;
    if (!spec.take({0x15, 0x12}) || !spec.type_def(pool) ||
        !named(m, pool, "System.Buffers", "ArrayPool`1", 0x100081, true) || !spec.end({1, 5}))
        return false;
    const auto pc = body.readonly_array() ? 3u : 4u;
    if (pc >= fn.code.size()) return false;
    const auto& branch = fn.code.at(pc);
    if (branch.op != 0x2c || branch.target <= pc || branch.target >= fn.code.size() ||
        fn.code.at(branch.target - 1).op != 0x2a || fn.code.at(branch.target).il != ins.il)
        return false;
    for (size_t i = 0; i < branch.target; ++i) {
        if (i == pc) continue;
        const auto& op = fn.code[i];
        if (op.target >= branch.target && op.target < fn.code.size()) return false;
        for (auto tgt : op.targets)
            if (tgt >= branch.target && tgt < fn.code.size()) return false;
    }
    return true;
}

bool stream_type_def(Shape& sig, uint32_t& owner) {
    return sig.take({0x12}) && sig.type_def(owner) && stream_definition(sig.module(), owner, "Stream", 0x100081);
}

bool nested_stream(const Module& m, uint32_t token, std::string_view name, uint32_t attrs) {
    const auto it = m.classes.find(token);
    if (it == m.classes.end() || token >> 24 != 2) return false;
    const auto& cls = it->second;
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    return !cls.generic && cls.attributes == attrs && cls.enclosing &&
        stream_definition(m, cls.enclosing, "Stream", 0x100081) &&
        t.string(t.get(2, row, 2)).empty() && t.string(t.get(2, row, 1)) == name;
}

bool params_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x11}) && sig.type_def(owner) &&
        nested_stream(sig.module(), owner, "ReadWriteParameters", 0x10010b);
}

bool rw_task_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x12}) && sig.type_def(owner) &&
        nested_stream(sig.module(), owner, "ReadWriteTask", 0x100103);
}

bool async_result_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, "System", "IAsyncResult", 0x1000a1);
}

bool async_callback_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, "System", "AsyncCallback", 0x101);
}

bool context_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, threading, "ExecutionContext", 0x100101);
}

bool context_callback_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, threading, "ContextCallback", 0x101);
}

bool semaphore_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, threading, "SemaphoreSlim", 0x100001);
}

bool void_task_result(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x11}) && sig.type_def(owner) &&
        named(sig.module(), owner, tasks, "VoidTaskResult", 0x100108);
}

bool promise_owner(const Module& m, uint32_t token) {
    const auto it = m.classes.find(token);
    if (it == m.classes.end() || token >> 24 != 2) return false;
    const auto& cls = it->second;
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    return cls.generic && cls.attributes == 0x100103 && cls.enclosing &&
        named(m, cls.enclosing, tasks, "TaskFactory`1", 0x100001, true) &&
        t.string(t.get(2, row, 2)).empty() && t.string(t.get(2, row, 1)) == "FromAsyncTrimPromise`1";
}

bool promise_type(Shape& sig, bool mvar_second) {
    uint32_t owner = 0;
    return sig.take({0x15, 0x12}) && sig.type_def(owner) && promise_owner(sig.module(), owner) &&
        sig.take({2, 0x13, 0}) && (mvar_second ? sig.take({0x1e, 0}) : sig.take({0x13, 1}));
}

bool func2_work(Shape& sig, bool var_ret = false) {
    uint32_t owner = 0;
    return sig.take({0x15, 0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, "System", "Func`2", 0x101, true) &&
        sig.take({2, 0x1c}) && (var_ret ? sig.take({0x13, 0}) : sig.take({8}));
}

bool func3_end(Shape& sig, bool open, bool read, bool mvar_first = false) {
    uint32_t owner = 0;
    uint32_t stream_tok = 0;
    if (!sig.take({0x15, 0x12}) || !sig.type_def(owner) ||
        !named(sig.module(), owner, "System", "Func`3", 0x101, true) || !sig.take({3}))
        return false;
    if (open) {
        if (!(mvar_first ? sig.take({0x1e, 0}) : sig.take({0x13, 1}))) return false;
        return async_result_type(sig) && sig.take({0x13, 0});
    }
    return stream_type_def(sig, stream_tok) && async_result_type(sig) &&
        (read ? sig.take({8}) : void_task_result(sig));
}

bool func5_begin(Shape& sig, bool open) {
    uint32_t owner = 0;
    uint32_t stream_tok = 0;
    if (!sig.take({0x15, 0x12}) || !sig.type_def(owner) ||
        !named(sig.module(), owner, "System", "Func`5", 0x101, true) || !sig.take({5}))
        return false;
    if (open) {
        if (!sig.take({0x1e, 0, 0x1e, 1})) return false;
    } else {
        if (!stream_type_def(sig, stream_tok) || !params_type(sig)) return false;
    }
    return async_callback_type(sig) && sig.take({0x1c}) && async_result_type(sig);
}

bool action2_ready(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x15, 0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, "System", "Action`2", 0x101, true) &&
        sig.take({2}) && stream_async::task_type(sig, false) && sig.take({0x1c});
}

bool task_awaiter_int(Shape& sig, bool open = false) {
    uint32_t owner = 0;
    return sig.take({0x15, 0x11}) && sig.type_def(owner) &&
        named(sig.module(), owner, "System.Runtime.CompilerServices", "TaskAwaiter`1", 0x100109, true) &&
        (open ? sig.take({1, 0x13, 0}) : sig.take({1, 8}));
}

bool task_var_type(Shape& sig) {
    uint32_t owner = 0;
    return sig.take({0x15, 0x12}) && sig.type_def(owner) &&
        named(sig.module(), owner, tasks, "Task`1", 0x100001, true) && sig.take({1, 0x13, 0});
}

bool rwt_closure_type(const Module& m, uint32_t token, uint32_t rwt_owner) {
    const auto it = m.classes.find(token);
    if (it == m.classes.end() || token >> 24 != 2) return false;
    const auto& cls = it->second;
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    return !cls.generic && cls.attributes == 0x100183 && cls.enclosing == rwt_owner &&
        linked_time::named(m, cls.base, "Object") &&
        t.string(t.get(2, row, 2)).empty() && t.string(t.get(2, row, 1)) == "<>O";
}

// Resolve a MemberRef on a TypeSpec to the unique matching MethodDef on the
// generic TypeDef. Checks name, signature bytes, and owner match.
const Method* resolve_spec_method(const Module& m, uint32_t token, uint32_t& owner, Bytes& spec_blob) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return nullptr;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return nullptr;
    spec_blob = blob(m, 27, parent >> 3, 0);
    Shape sp(m, t.blob(t.get(27, parent >> 3, 0)));
    if (!sp.take({0x15}) || !(sp.take({0x12}) || sp.take({0x11})) || !sp.type_def(owner)) return nullptr;
    const auto name = t.string(t.get(10, row, 1));
    const auto raw = blob(m, 10, row, 2);
    const auto rid = owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* found = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& cand = definition(m.image, 0x06000000u | i);
        if (cand.name != name || signature(m.image, cand) != raw) continue;
        if (found || m.owners.at(cand.token) != owner) return nullptr;
        found = &cand;
    }
    return found;
}

// Resolve a MemberRef field on a TypeSpec to its FieldDef row.
uint32_t resolve_spec_field(const Module& m, uint32_t token, uint32_t& owner, Bytes& spec_blob,
                            std::string_view& name, Bytes& field_sig) {
    const auto& t = m.tables;
    const auto row = token & 0xffffffu;
    if (token >> 24 != 10 || !row || row > t.count(10)) return 0;
    const auto parent = t.get(10, row, 0);
    if ((parent & 7u) != 4 || !(parent >> 3) || (parent >> 3) > t.count(27)) return 0;
    spec_blob = blob(m, 27, parent >> 3, 0);
    Shape sp(m, t.blob(t.get(27, parent >> 3, 0)));
    if (!sp.take({0x15, 0x12}) || !sp.type_def(owner)) return 0;
    name = t.string(t.get(10, row, 1));
    field_sig = blob(m, 10, row, 2);
    const auto rid = owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(4) + 1 : t.get(2, rid + 1, 4);
    uint32_t found = 0;
    for (auto i = t.get(2, rid, 4); i < end; ++i) {
        if (t.string(t.get(4, i, 1)) != name || blob(m, 4, i, 2) != field_sig) continue;
        if (found) return 0;
        found = 0x04000000u | i;
    }
    return found;
}

// Verify FromAsyncTrimPromise<TResult, TInstance>::.cctor exact IL:
// ldnull; ldftn CompleteFromAsyncResult; newobj AsyncCallback..ctor; stsfld s_completeFromAsyncResult; ret.
const Method* verify_promise_cctor(const Module& m, uint32_t p_owner, uint32_t field_def) {
    const auto& t = m.tables;
    const auto rid = p_owner & 0xffffffu;
    const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
    const Method* cctor = nullptr;
    const Method* callback_fn = nullptr;
    for (auto i = t.get(2, rid, 5); i < end; ++i) {
        const auto& method = definition(m.image, 0x06000000u | i);
        if (method.name == ".cctor") {
            if (cctor) return nullptr;
            cctor = &method;
        } else if (method.name == "CompleteFromAsyncResult") {
            if (callback_fn) return nullptr;
            callback_fn = &method;
        }
    }
    if (!cctor || !callback_fn || cctor->flags != 0x1891 || cctor->impl_flags || cctor->has_sections ||
        cctor->local_signature || cctor->il_size != 18 || signature(m.image, *cctor) != Bytes{0, 0, 1})
        return nullptr;
    const metadata::ByteReader il(m.image.bytes);
    const auto at = cctor->il_offset;
    if (il.read8(at) != 0x14 || il.read8(at + 1) != 0xfe || il.read8(at + 2) != 0x06 ||
        il.read8(at + 7) != 0x73 || il.read8(at + 12) != 0x80 || il.read8(at + 17) != 0x2a)
        return nullptr;
    uint32_t fn_owner = 0, st_owner = 0;
    Bytes fn_spec, st_spec, st_sig;
    std::string_view st_name;
    const auto* target = resolve_spec_method(m, il.read32(at + 3), fn_owner, fn_spec);
    const auto ctor_tok = il.read32(at + 8);
    if (!target || target != callback_fn || fn_owner != p_owner || ctor_tok >> 24 != 6 ||
        !(ctor_tok & 0xffffffu) || (ctor_tok & 0xffffffu) > m.image.methods.size()) return nullptr;
    const auto& ac_ctor = definition(m.image, ctor_tok);
    if (ac_ctor.name != ".ctor" || ac_ctor.flags != 0x1886 || ac_ctor.impl_flags != 3 ||
        !named(m, m.owners.at(ctor_tok), "System", "AsyncCallback", 0x101) ||
        signature(m.image, ac_ctor) != Bytes{0x20, 2, 1, 0x1c, 0x18}) return nullptr;
    const auto st_def = resolve_spec_field(m, il.read32(at + 13), st_owner, st_spec, st_name, st_sig);
    if (!st_def || st_def != field_def || st_owner != p_owner) return nullptr;
    return callback_fn;
}

bool worker(const Module& m, const Method& method, bool read, LinkedSignature& slots,
            Type& receiver, std::vector<Type>& vars) {
    const auto role = stream_apm_role(method);
    if (role == R::None || !linked_core_module(m) || method.impl_flags || !method.il_size) return false;
    const auto owner = m.owners.at(method.token);
    const auto& t = m.tables;
    Shape sig(m, {method.signature_offset, method.signature_size});
    uint32_t stream_tok = 0, exc1 = 0, exc2 = 0;
    receiver = {};
    vars.clear();
    const bool expect_sections = role == R::SyncBeginRead || role == R::SyncBeginWrite ||
        role == R::SyncEndRead || role == R::SyncEndWrite || role == R::ReadDelegate ||
        role == R::WriteDelegate || role == R::EndRead || role == R::EndWrite || role == R::PromiseComplete;
    if (method.has_sections != expect_sections) return false;
    switch (role) {
    case R::BeginEndRead:
    case R::BeginEndWrite: {
        const bool is_read = role == R::BeginEndRead;
        if (is_read != read || !stream_definition(m, owner, "Stream", 0x100081) || method.flags != 0x81 ||
            !sig.take({0x20, 3}) || !stream_async::task_type(sig, is_read) || !sig.end({0x1d, 5, 8, 8}))
            return false;
        receiver = stream;
        slots = {{is_read ? task_int : task, {byte_array, integer, integer}, true},
                 static_cast<uint8_t>(is_read ? 0x15 : 0x12), {0x1d, 8, 8}};
        vars = {params};
        break;
    }
    case R::Trim: {
        if (!named(m, owner, tasks, "TaskFactory`1", 0x100001, true) || method.flags != 0x93 ||
            !sig.take({0x10, 2, 4}) || !task_var_type(sig) || !sig.take({0x1e, 0, 0x1e, 1}) ||
            !func5_begin(sig, true) || !func3_end(sig, true, read, true) || !sig.end())
            return false;
        slots = {{promise, {stream, params, begin_fn, end_fn}, false},
                 static_cast<uint8_t>(read ? 0x15 : 0x12), {0x12, 0x11, 0x15, 0x15}};
        vars = {promise, async_res};
        break;
    }
    case R::PromiseCtor: {
        if (!promise_owner(m, owner) || method.flags != 0x1883 ||
            !sig.take({0x20, 2, 1, 0x13, 1}) || !func3_end(sig, true, read, false) || !sig.end())
            return false;
        receiver = promise;
        slots = {{{}, {stream, end_fn}, true}, 1, {0x12, 0x15}};
        break;
    }
    case R::PromiseCallback: {
        if (!promise_owner(m, owner) || method.flags != 0x93 ||
            !sig.take({0, 1, 1}) || !async_result_type(sig) || !sig.end())
            return false;
        slots = {{{}, {async_res}, false}, 1, {0x12}};
        vars = {promise, stream, end_fn};
        break;
    }
    case R::PromiseComplete: {
        if (!promise_owner(m, owner) || method.flags != 0x83 ||
            !sig.take({0x20, 4, 1, 0x13, 1}) || !func3_end(sig, true, read, false) ||
            !async_result_type(sig) || !sig.end({2}))
            return false;
        receiver = promise;
        slots = {{{}, {stream, end_fn, async_res, integer}, true}, 1, {0x12, 0x15, 0x12, 2}};
        const auto row = method.local_signature & 0xffffffu;
        if (method.local_count != 3 || method.local_signature >> 24 != 17 || !row || row > t.count(17))
            return false;
        Shape loc(m, t.blob(t.get(17, row, 0)));
        if (!loc.take({7, 3, 0x13, 0, 0x12}) || !loc.type_def(exc1) ||
            !named(m, exc1, "System", "OperationCanceledException", 0x102001) ||
            !loc.take({0x12}) || !loc.type_def(exc2) ||
            !named(m, exc2, "System", "Exception", 0x102001) || !loc.end())
            return false;
        vars = {read ? integer : void_result, {Kind::Exception, exc1}, {Kind::Exception, exc2}};
        break;
    }
    case R::BeginReadDelegate:
    case R::BeginWriteDelegate: {
        if ((role == R::BeginReadDelegate) != read || !closure_type(m, owner) || method.flags != 0x83 ||
            !sig.take({0x20, 4}) || !async_result_type(sig) || !stream_type_def(sig, stream_tok) ||
            !params_type(sig) || !async_callback_type(sig) || !sig.end({0x1c}))
            return false;
        receiver = singleton;
        slots = {{async_res, {stream, params, callback, promise}, true}, 0x12, {0x12, 0x11, 0x12, 0x1c}};
        break;
    }
    case R::EndReadDelegate:
    case R::EndWriteDelegate: {
        const bool is_read = role == R::EndReadDelegate;
        if (is_read != read || !closure_type(m, owner) || method.flags != 0x83 ||
            !sig.take({0x20, 2}) || !(is_read ? sig.take({8}) : void_task_result(sig)) ||
            !stream_type_def(sig, stream_tok) || !async_result_type(sig) || !sig.end())
            return false;
        receiver = singleton;
        slots = {{is_read ? integer : void_result, {stream, async_res}, true},
                 static_cast<uint8_t>(is_read ? 8 : 0x11), {0x12, 0x12}};
        if (!is_read) vars = {void_result};
        break;
    }
    case R::ReadDelegate:
    case R::WriteDelegate: {
        if ((role == R::ReadDelegate) != read || !closure_type(m, owner) || method.flags != 0x83 ||
            !sig.end({0x20, 1, 8, 0x1c}))
            return false;
        receiver = singleton;
        slots = {{integer, {promise}, true}, 8, {0x1c}};
        vars = {rw_task, integer};
        break;
    }
    case R::ReadyDelegate: {
        if (!closure_type(m, owner) || method.flags != 0x83 ||
            !sig.take({0x20, 2, 1}) || !stream_async::task_type(sig, false) || !sig.end({0x1c}))
            return false;
        receiver = singleton;
        slots = {{{}, {task, rw_task}, true}, 1, {0x12, 0x1c}};
        break;
    }
    case R::SyncBeginRead:
    case R::SyncBeginWrite: {
        if ((role == R::SyncBeginRead) != read || !nested_stream_type(m, owner, "SyncStream") ||
            method.flags != 0xc6 || !sig.take({0x20, 5}) || !async_result_type(sig) ||
            !sig.take({0x1d, 5, 8, 8}) || !async_callback_type(sig) || !sig.end({0x1c}))
            return false;
        receiver = stream;
        slots = {{async_res, {byte_array, integer, integer, callback, promise}, true},
                 0x12, {0x1d, 8, 8, 0x12, 0x1c}};
        vars = {integer, stream, integer, async_res};
        break;
    }
    case R::SyncEndRead:
    case R::SyncEndWrite: {
        const bool is_read = role == R::SyncEndRead;
        if (is_read != read || !nested_stream_type(m, owner, "SyncStream") || method.flags != 0xc6 ||
            !sig.take({0x20, 1, static_cast<uint8_t>(is_read ? 8 : 1)}) || !async_result_type(sig) || !sig.end())
            return false;
        receiver = stream;
        slots = {{is_read ? integer : Type{}, {async_res}, true}, static_cast<uint8_t>(is_read ? 8 : 1), {0x12}};
        vars = {stream, integer};
        if (is_read) vars.push_back(integer);
        break;
    }
    case R::NullBeginRead:
    case R::NullBeginWrite: {
        if ((role == R::NullBeginRead) != read || !nested_stream_type(m, owner, "NullStream") ||
            method.flags != 0xc6 || !sig.take({0x20, 5}) || !async_result_type(sig) ||
            !sig.take({0x1d, 5, 8, 8}) || !async_callback_type(sig) || !sig.end({0x1c}))
            return false;
        receiver = stream;
        slots = {{async_res, {byte_array, integer, integer, callback, promise}, true},
                 0x12, {0x1d, 8, 8, 0x12, 0x1c}};
        break;
    }
    case R::NullEndRead:
    case R::NullEndWrite: {
        const bool is_read = role == R::NullEndRead;
        if (is_read != read || !nested_stream_type(m, owner, "NullStream") || method.flags != 0xc6 ||
            !sig.take({0x20, 1, static_cast<uint8_t>(is_read ? 8 : 1)}) || !async_result_type(sig) || !sig.end())
            return false;
        receiver = stream;
        slots = {{is_read ? integer : Type{}, {async_res}, true}, static_cast<uint8_t>(is_read ? 8 : 1), {0x12}};
        break;
    }
    case R::BaseBeginRead:
    case R::BaseBeginWrite: {
        if ((role == R::BaseBeginRead) != read || !stream_definition(m, owner, "Stream", 0x100081) ||
            method.flags != 0x1c6 || !sig.take({0x20, 5}) || !async_result_type(sig) ||
            !sig.take({0x1d, 5, 8, 8}) || !async_callback_type(sig) || !sig.end({0x1c}))
            return false;
        receiver = stream;
        slots = {{async_res, {byte_array, integer, integer, callback, promise}, true},
                 0x12, {0x1d, 8, 8, 0x12, 0x1c}};
        break;
    }
    case R::BeginRead:
    case R::BeginWrite: {
        const bool is_read = role == R::BeginRead;
        if (is_read != read || !stream_definition(m, owner, "Stream", 0x100081) || method.flags != 0x83 ||
            !sig.take({0x20, 7}) || !stream_async::task_type(sig, is_read) ||
            !sig.take({0x1d, 5, 8, 8}) || !async_callback_type(sig) || !sig.end({0x1c, 2, 2}))
            return false;
        receiver = stream;
        slots = {{rw_task, {byte_array, integer, integer, callback, promise, integer, integer}, true},
                 static_cast<uint8_t>(is_read ? 0x15 : 0x12), {0x1d, 8, 8, 0x12, 0x1c, 2, 2}};
        vars = {semaphore, task, rw_task};
        break;
    }
    case R::EndRead:
    case R::EndWrite: {
        const bool is_read = role == R::EndRead;
        if (is_read != read || !stream_definition(m, owner, "Stream", 0x100081) || method.flags != 0x1c6 ||
            !sig.take({0x20, 1, static_cast<uint8_t>(is_read ? 8 : 1)}) || !async_result_type(sig) || !sig.end())
            return false;
        receiver = stream;
        slots = {{is_read ? integer : Type{}, {async_res}, true}, static_cast<uint8_t>(is_read ? 8 : 1), {0x12}};
        vars = {rw_task, awaiter_int};
        if (is_read) vars.push_back(integer);
        break;
    }
    case R::WorkCtor: {
        if (!nested_stream(m, owner, "ReadWriteTask", 0x100103) || method.flags != 0x1886 ||
            !sig.take({0x20, 9, 1, 2, 2}) || !func2_work(sig) || !sig.take({0x1c}) ||
            !stream_type_def(sig, stream_tok) || !sig.take({0x1d, 5, 8, 8}) ||
            !async_callback_type(sig) || !sig.end())
            return false;
        receiver = rw_task;
        slots = {{{}, {integer, integer, work_fn, promise, stream, byte_array, integer, integer, callback}, true},
                 1, {2, 2, 0x15, 0x1c, 0x12, 0x1d, 8, 8, 0x12}};
        break;
    }
    case R::WorkComplete: {
        if (!nested_stream(m, owner, "ReadWriteTask", 0x100103) || method.flags != 0x1e1 ||
            !sig.take({0x20, 1, 1}) || !stream_async::task_type(sig, false) || !sig.end())
            return false;
        receiver = rw_task;
        slots = {{{}, {rw_task}, true}, 1, {0x12}};
        vars = {context, context_fn};
        break;
    }
    case R::WorkInvoke: {
        if (!nested_stream(m, owner, "ReadWriteTask", 0x100103) || method.flags != 0x91 ||
            !sig.end({0, 1, 1, 0x1c}))
            return false;
        slots = {{{}, {rw_task}, false}, 1, {0x1c}};
        vars = {rw_task};
        break;
    }
    case R::Clear: {
        if (!nested_stream(m, owner, "ReadWriteTask", 0x100103) || method.flags != 0x83 ||
            !sig.end({0x20, 0, 1}))
            return false;
        receiver = rw_task;
        slots = {{{}, {}, true}, 1, {}};
        break;
    }
    case R::Ready: {
        if (!stream_definition(m, owner, "Stream", 0x100081) || method.flags != 0x91 ||
            !sig.take({0, 2, 1}) || !stream_async::task_type(sig, false) || !rw_task_type(sig) || !sig.end())
            return false;
        slots = {{{}, {task, rw_task}, false}, 1, {0x12, 0x12}};
        vars = {cancel};
        break;
    }
    case R::Start: {
        if (!stream_definition(m, owner, "Stream", 0x100081) || method.flags != 0x91 ||
            !sig.take({0, 1, 1}) || !rw_task_type(sig) || !sig.end())
            return false;
        slots = {{{}, {rw_task}, false}, 1, {0x12}};
        break;
    }
    case R::Release: {
        if (!stream_definition(m, owner, "Stream", 0x100081) || method.flags != 0x81 ||
            !sig.take({0x20, 1, 1}) || !rw_task_type(sig) || !sig.end())
            return false;
        receiver = stream;
        slots = {{{}, {rw_task}, true}, 1, {0x12}};
        break;
    }
    default: return false;
    }
    if (!read) slots.readonly_parameters = 1u << 31;
    if (method.parameter_count != slots.parameters.size() ||
        method.calling_convention != (role == R::Trim ? 0x10u : slots.signature.instance ? 0x20u : 0u) ||
        method.local_count != vars.size())
        return false;
    if (vars.empty()) return !method.local_signature;
    if (role == R::PromiseComplete) return true; // already validated above
    const auto row = method.local_signature & 0xffffffu;
    if (method.local_signature >> 24 != 17 || !row || row > t.count(17)) return false;
    Shape loc(m, t.blob(t.get(17, row, 0)));
    if (!loc.take({7, static_cast<uint8_t>(vars.size())})) return false;
    switch (role) {
    case R::BeginEndRead: case R::BeginEndWrite: return params_type(loc) && loc.end();
    case R::Trim: return promise_type(loc, true) && async_result_type(loc) && loc.end();
    case R::PromiseCallback:
        return promise_type(loc, false) && loc.take({0x13, 1}) && func3_end(loc, true, read, false) && loc.end();
    case R::EndWriteDelegate: return void_task_result(loc) && loc.end();
    case R::ReadDelegate: case R::WriteDelegate: return rw_task_type(loc) && loc.end({8});
    case R::SyncBeginRead: case R::SyncBeginWrite:
        return loc.take({2}) && stream_type_def(loc, stream_tok) && loc.take({2}) &&
            async_result_type(loc) && loc.end();
    case R::SyncEndRead: case R::SyncEndWrite:
        return stream_type_def(loc, stream_tok) && loc.take({2}) && (role == R::SyncEndWrite || loc.take({8})) &&
            loc.end();
    case R::BeginRead: case R::BeginWrite:
        return semaphore_type(loc) && stream_async::task_type(loc, false) && rw_task_type(loc) && loc.end();
    case R::EndRead: case R::EndWrite:
        return rw_task_type(loc) && task_awaiter_int(loc) && (role == R::EndWrite || loc.take({8})) && loc.end();
    case R::WorkComplete: return context_type(loc) && context_callback_type(loc) && loc.end();
    case R::WorkInvoke: return rw_task_type(loc) && loc.end();
    case R::Ready: return stream_async::token_type(loc) && loc.end();
    default: return false;
    }
}

bool op_edge(LinkedEdge& edge, Op op, Type result, std::initializer_list<Type> args,
             const Method* service = nullptr, uint32_t extra = UINT32_MAX) {
    edge.kind = LinkedKind::StreamApm;
    edge.signature = {result, args, false};
    edge.service = service;
    edge.data = {static_cast<uint32_t>(op)};
    if (extra != UINT32_MAX) edge.data.push_back(extra);
    return true;
}

bool throw_guard(const Module& m, const Method& method, LinkedEdge& edge) {
    if (method.type != "System.ThrowHelper" || method.flags != 0x93 || method.impl_flags || !method.il_size)
        return false;
    Shape sig(m, {method.signature_offset, method.signature_size});
    uint32_t a = 0, b = 0;
    if (method.name == "ThrowArgumentNullException")
        return sig.take({0, 1, 1, 0x11}) && sig.type_def(a) && sig.end() &&
            named(m, a, "System", "ExceptionArgument", 0x100) && op_edge(edge, Op::Guard, {}, {integer});
    if (method.name == "ThrowArgumentException" || method.name == "ThrowInvalidOperationException") {
        if (method.parameter_count == 1)
            return sig.take({0, 1, 1, 0x11}) && sig.type_def(a) && sig.end() &&
                named(m, a, "System", "ExceptionResource", 0x100) && op_edge(edge, Op::Guard, {}, {integer});
        return method.name == "ThrowArgumentException" && sig.take({0, 2, 1, 0x11}) && sig.type_def(a) &&
            sig.take({0x11}) && sig.type_def(b) && sig.end() &&
            named(m, a, "System", "ExceptionResource", 0x100) &&
            named(m, b, "System", "ExceptionArgument", 0x100) && op_edge(edge, Op::Guard, {}, {integer, integer});
    }
    return false;
}

bool delegate_ctor(const Module& m, uint32_t token, std::string_view name, bool& is_func5, bool& is_func3,
                   bool& is_func2, bool& is_action2, bool read, const Method*& ctor) {
    uint32_t owner = 0;
    Bytes spec_blob;
    ctor = resolve_spec_method(m, token, owner, spec_blob);
    if (!ctor || ctor->name != ".ctor" || ctor->flags != 0x1886 || ctor->impl_flags != 3 || ctor->il_size ||
        signature(m.image, *ctor) != Bytes{0x20, 2, 1, 0x1c, 0x18})
        return false;
    const auto row = token & 0xffffffu;
    const auto spec_row = m.tables.get(10, row, 0) >> 3;
    Shape shape(m, m.tables.blob(m.tables.get(27, spec_row, 0)));
    is_func5 = is_func3 = is_func2 = is_action2 = false;
    if (name == "Func`5") { is_func5 = func5_begin(shape, false) && shape.end(); return is_func5; }
    if (name == "Func`3") { is_func3 = func3_end(shape, false, read) && shape.end(); return is_func3; }
    if (name == "Func`2") { is_func2 = func2_work(shape) && shape.end(); return is_func2; }
    if (name == "Action`2") { is_action2 = action2_ready(shape) && shape.end(); return is_action2; }
    return false;
}

bool project(const LinkedFunction& body, const Instruction& ins, LinkedEdge& edge,
             const Method*& target, uint8_t& target_arg) {
    target = nullptr;
    target_arg = 0;
    if (ins.constraint || ins.tail || ins.implementation || ins.read_only ||
        ins.alignment || ins.is_volatile || !valid_linked_internal(body))
        return false;
    const auto& m = *body.module;
    const auto& t = m.tables;
    const bool read = !body.apm_write();
    const uint8_t apm_arg = read ? 8u : 0x11u;

    // Entry from inherited Stream.ReadAsync/WriteAsync(byte[], int, int, CancellationToken)
    if (body.synchronized_buffer() && !body.async_memory()) {
        if (ins.op != 0x28 || ins.operand >> 24 != 6 || !(ins.operand & 0xffffffu) ||
            (ins.operand & 0xffffffu) > m.image.methods.size()) return false;
        const auto& method = definition(m.image, ins.operand);
        const bool is_read = !body.readonly_array();
        if (m.owners.at(method.token) != body.function.owner ||
            stream_apm_role(method) != (is_read ? R::BeginEndRead : R::BeginEndWrite))
            return false;
        target = &method;
        target_arg = is_read ? 8u : 0x11u;
        return op_edge(edge, Op::Call, body.function.signature.result,
                       {stream, byte_array, integer, integer});
    }

    const auto role = body.apm_role();
    if (role == R::None) return false;
    const auto stream_base = [&]() -> uint32_t {
        if (body.function.method->type == "System.IO.Stream") return body.function.owner;
        if (role == R::SyncBeginRead || role == R::SyncBeginWrite || role == R::SyncEndRead ||
            role == R::SyncEndWrite || role == R::NullBeginRead || role == R::NullBeginWrite ||
            role == R::NullEndRead || role == R::NullEndWrite)
            return m.classes.at(body.function.owner).base;
        if (body.function.method->type == "System.IO.Stream+<>c" ||
            body.function.method->type == "System.IO.Stream+ReadWriteTask")
            return m.classes.at(body.function.owner).enclosing;
        return 0;
    };

    // 1. initobj (0xfe15)
    if (ins.op == 0xfe15) {
        if (role == R::BeginEndRead || role == R::BeginEndWrite) {
            return ins.operand >> 24 == 2 &&
                nested_stream(m, ins.operand, "ReadWriteParameters", 0x10010b) &&
                op_edge(edge, Op::InitParams, {}, {params_addr});
        }
        if (role == R::EndWriteDelegate) {
            return ins.operand >> 24 == 2 && named(m, ins.operand, tasks, "VoidTaskResult", 0x100108) &&
                op_edge(edge, Op::InitVoid, {}, {void_addr});
        }
        if (role == R::Ready) {
            return ins.operand >> 24 == 2 && named(m, ins.operand, threading, "CancellationToken", 0x100109) &&
                op_edge(edge, Op::InitCancel, {}, {cancel_addr});
        }
        if (role == R::PromiseCallback) {
            const auto row = ins.operand & 0xffffffu;
            return ins.operand >> 24 == 27 && row && row <= t.count(27) &&
                blob(m, 27, row, 0) == Bytes{0x13, 1} &&
                op_edge(edge, Op::InitPromiseStream, {}, {promise_stream_addr});
        }
        return false;
    }

    // 2. isinst (0x75) and castclass (0x74)
    if (ins.op == 0x75) {
        if (role == R::ReadDelegate || role == R::WriteDelegate) {
            return ins.operand >> 24 == 2 && nested_stream(m, ins.operand, "ReadWriteTask", 0x100103) &&
                op_edge(edge, Op::IsWork, rw_task, {task});
        }
        if (role == R::EndRead || role == R::EndWrite) {
            return ins.operand >> 24 == 2 && nested_stream(m, ins.operand, "ReadWriteTask", 0x100103) &&
                op_edge(edge, Op::IsWork, rw_task, {async_res});
        }
        if (role == R::PromiseCallback) {
            const auto row = ins.operand & 0xffffffu;
            if (ins.operand >> 24 != 27 || !row || row > t.count(27)) return false;
            Shape sp(m, t.blob(t.get(27, row, 0)));
            return promise_type(sp, false) && sp.end() && op_edge(edge, Op::IsPromise, promise, {promise});
        }
        return false;
    }
    if (ins.op == 0x74) {
        if (role == R::ReadyDelegate || role == R::WorkInvoke) {
            return ins.operand >> 24 == 2 && nested_stream(m, ins.operand, "ReadWriteTask", 0x100103) &&
                op_edge(edge, Op::CastWork, rw_task, {rw_task});
        }
        return false;
    }

    // 3. ldftn (0xfe06)
    if (ins.op == 0xfe06) {
        if (ins.operand >> 24 != 6 || !(ins.operand & 0xffffffu) ||
            (ins.operand & 0xffffffu) > m.image.methods.size()) return false;
        const auto& fn = definition(m.image, ins.operand);
        const auto r = stream_apm_role(fn);
        bool ok = false;
        if (role == R::BeginEndRead) ok = r == R::BeginReadDelegate || r == R::EndReadDelegate;
        else if (role == R::BeginEndWrite) ok = r == R::BeginWriteDelegate || r == R::EndWriteDelegate;
        else if (role == R::BeginRead) ok = r == R::ReadDelegate;
        else if (role == R::BeginWrite) ok = r == R::WriteDelegate;
        else if (role == R::Ready) ok = r == R::ReadyDelegate;
        else if (role == R::WorkComplete) ok = r == R::WorkInvoke;
        if (!ok) return false;
        target = &fn;
        target_arg = apm_arg;
        return op_edge(edge, Op::Function, pointer, {});
    }

    // 4. Field instructions (0x7b ldfld, 0x7c ldflda, 0x7d stfld, 0x7e ldsfld, 0x80 stsfld)
    if (ins.op == 0x7b || ins.op == 0x7c || ins.op == 0x7d || ins.op == 0x7e || ins.op == 0x80) {
        if (ins.operand >> 24 == 10) {
            // MemberRef field on generic TypeSpec
            uint32_t f_owner = 0;
            Bytes f_spec, f_sig;
            std::string_view f_name;
            const auto f_def = resolve_spec_field(m, ins.operand, f_owner, f_spec, f_name, f_sig);
            if (!f_def) return false;
            const auto f_flags = t.get(4, f_def & 0xffffffu, 0);
            if (role == R::Trim && ins.op == 0x7e) {
                Shape sp(m, t.blob(t.get(27, t.get(10, ins.operand & 0xffffffu, 0) >> 3, 0)));
                Shape fs(m, t.blob(t.get(4, f_def & 0xffffffu, 2)));
                if (!promise_type(sp, true) || !sp.end() || f_name != "s_completeFromAsyncResult" ||
                    f_flags != 0x33 || !fs.take({6}) || !async_callback_type(fs) || !fs.end())
                    return false;
                const auto* cb_method = verify_promise_cctor(m, f_owner, f_def);
                if (!cb_method) return false;
                target = cb_method;
                target_arg = apm_arg;
                return op_edge(edge, Op::AsyncCallback, callback, {});
            }
            if ((role == R::PromiseCtor || role == R::PromiseCallback) && promise_owner(m, f_owner)) {
                Shape sp(m, t.blob(t.get(27, t.get(10, ins.operand & 0xffffffu, 0) >> 3, 0)));
                if (!promise_type(sp, false) || !sp.end() || f_flags != 1) return false;
                if (f_name == "m_thisRef" && f_sig == Bytes{6, 0x13, 1}) {
                    if (ins.op == 0x7d) return op_edge(edge, Op::SetPromiseStream, {}, {promise, stream});
                    if (ins.op == 0x7b) return op_edge(edge, Op::GetPromiseStream, stream, {promise});
                    if (ins.op == 0x7c) return op_edge(edge, Op::AddrPromiseStream, promise_stream_addr, {promise});
                }
                if (f_name == "m_endMethod") {
                    Shape fs(m, t.blob(t.get(4, f_def & 0xffffffu, 2)));
                    if (!fs.take({6}) || !func3_end(fs, true, read, false) || !fs.end()) return false;
                    if (ins.op == 0x7d) return op_edge(edge, Op::SetPromiseEnd, {}, {promise, end_fn});
                    if (ins.op == 0x7b) return op_edge(edge, Op::GetPromiseEnd, end_fn, {promise});
                }
                return false;
            }
            if (role == R::NullBeginRead && ins.op == 0x7e) {
                Shape sp(m, t.blob(t.get(27, t.get(10, ins.operand & 0xffffffu, 0) >> 3, 0)));
                Shape fs(m, t.blob(t.get(4, f_def & 0xffffffu, 2)));
                if (!stream_async::task_type(sp, true) || !sp.end() || f_name != "s_defaultResultTask" ||
                    f_flags != 0x33 || !fs.take({6}) || !task_var_type(fs) || !fs.end())
                    return false;
                return op_edge(edge, Op::DefaultTask, task_int, {});
            }
            return false;
        }
        // Local FieldDef (0x04...)
        const auto rid = ins.operand & 0xffffffu;
        const auto it = m.owners.find(ins.operand);
        if (ins.operand >> 24 != 4 || !rid || rid > t.count(4) || it == m.owners.end()) return false;
        const auto f_owner = it->second;
        const auto flags = t.get(4, rid, 0);
        const auto name = t.string(t.get(4, rid, 1));
        Shape fs(m, t.blob(t.get(4, rid, 2)));
        if (!fs.take({6})) return false;

        // ReadWriteParameters fields
        if (nested_stream(m, f_owner, "ReadWriteParameters", 0x10010b) && flags == 3) {
            if ((role == R::BeginEndRead || role == R::BeginEndWrite) && ins.op == 0x7d) {
                if (name == "Buffer" && fs.end({0x1d, 5}))
                    return op_edge(edge, Op::SetBuffer, {}, {params_addr, byte_array});
                if (name == "Offset" && fs.end({8}))
                    return op_edge(edge, Op::SetOffset, {}, {params_addr, integer});
                if (name == "Count" && fs.end({8}))
                    return op_edge(edge, Op::SetCount, {}, {params_addr, integer});
            }
            if ((role == R::BeginReadDelegate || role == R::BeginWriteDelegate) && ins.op == 0x7b) {
                if (name == "Buffer" && fs.end({0x1d, 5}))
                    return op_edge(edge, Op::GetBuffer, byte_array, {params});
                if (name == "Offset" && fs.end({8}))
                    return op_edge(edge, Op::GetOffset, integer, {params});
                if (name == "Count" && fs.end({8}))
                    return op_edge(edge, Op::GetCount, integer, {params});
            }
            return false;
        }
        // SyncStream::_stream
        if (body.apm_sync() && f_owner == body.function.owner && ins.op == 0x7b &&
            name == "_stream" && flags == 0x21) {
            uint32_t st = 0;
            return stream_type_def(fs, st) && st == m.classes.at(f_owner).base && fs.end() &&
                op_edge(edge, Op::InnerStream, stream, {stream});
        }
        // Stream::_asyncActiveSemaphore
        if (role == R::Release && f_owner == body.function.owner && ins.op == 0x7b &&
            name == "_asyncActiveSemaphore" && flags == 2) {
            return semaphore_type(fs) && fs.end() && op_edge(edge, Op::LoadSemaphore, semaphore, {stream});
        }
        // Task::m_taskScheduler
        if (role == R::Start && ins.op == 0x7d && name == "m_taskScheduler" && flags == 3 &&
            named(m, f_owner, tasks, "Task", 0x100001)) {
            return class_slot(fs, "TaskScheduler", 0x100081) && fs.end() &&
                op_edge(edge, Op::SetScheduler, {}, {rw_task, scheduler});
        }
        // Stream+<>c static fields
        if (closure_type(m, f_owner) && m.classes.at(f_owner).enclosing == body.function.owner &&
            (ins.op == 0x7e || ins.op == 0x80)) {
            uint32_t c_tok = 0;
            if (name == "<>9" && flags == 0x36 && ins.op == 0x7e)
                return fs.take({0x12}) && fs.type_def(c_tok) && c_tok == f_owner && fs.end() &&
                    op_edge(edge, Op::Closure, singleton, {});
            if (flags != 0x16) return false;
            auto cache_op = [&](CacheSlot slot, Type val_type) {
                return ins.op == 0x7e
                    ? op_edge(edge, Op::Cached, val_type, {}, nullptr, static_cast<uint32_t>(slot))
                    : op_edge(edge, Op::Publish, {}, {val_type}, nullptr, static_cast<uint32_t>(slot));
            };
            if (role == R::BeginEndRead && name == "<>9__50_0" && func5_begin(fs, false) && fs.end())
                return cache_op(CacheSlot::BeginRead, begin_fn);
            if (role == R::BeginEndRead && name == "<>9__50_1" && func3_end(fs, false, true) && fs.end())
                return cache_op(CacheSlot::EndRead, end_fn);
            if (role == R::BeginEndWrite && name == "<>9__63_0" && func5_begin(fs, false) && fs.end())
                return cache_op(CacheSlot::BeginWrite, begin_fn);
            if (role == R::BeginEndWrite && name == "<>9__63_1" && func3_end(fs, false, false) && fs.end())
                return cache_op(CacheSlot::EndWrite, end_fn);
            if (role == R::BeginRead && name == "<>9__41_0" && func2_work(fs) && fs.end())
                return cache_op(CacheSlot::WorkRead, work_fn);
            if (role == R::BeginWrite && name == "<>9__53_0" && func2_work(fs) && fs.end())
                return cache_op(CacheSlot::WorkWrite, work_fn);
            if (role == R::Ready && name == "<>9__54_0" && action2_ready(fs) && fs.end())
                return cache_op(CacheSlot::Ready, ready_fn);
            return false;
        }
        // ReadWriteTask static ContextCallback caches (s_invokeAsyncCallback / <>O.<0>__InvokeAsyncCallback)
        if (role == R::WorkComplete && (ins.op == 0x7e || ins.op == 0x80)) {
            if (f_owner == body.function.owner && name == "s_invokeAsyncCallback" && flags == 0x11 &&
                context_callback_type(fs) && fs.end())
                return ins.op == 0x7e
                    ? op_edge(edge, Op::ContextCached, context_fn, {}, nullptr, static_cast<uint32_t>(CacheSlot::InvokeMain))
                    : op_edge(edge, Op::ContextPublish, {}, {context_fn}, nullptr, static_cast<uint32_t>(CacheSlot::InvokeMain));
            if (rwt_closure_type(m, f_owner, body.function.owner) &&
                name == "<0>__InvokeAsyncCallback" && flags == 0x16 && context_callback_type(fs) && fs.end())
                return ins.op == 0x7e
                    ? op_edge(edge, Op::ContextCached, context_fn, {}, nullptr, static_cast<uint32_t>(CacheSlot::InvokeCache))
                    : op_edge(edge, Op::ContextPublish, {}, {context_fn}, nullptr, static_cast<uint32_t>(CacheSlot::InvokeCache));
            return false;
        }
        // ReadWriteTask instance fields
        if (nested_stream(m, f_owner, "ReadWriteTask", 0x100103) && (ins.op == 0x7b || ins.op == 0x7d)) {
            const bool store = ins.op == 0x7d;
            auto wf = [&](WorkField id, Type ft) {
                return store ? op_edge(edge, Op::SetWorkField, {}, {rw_task, ft}, nullptr, static_cast<uint32_t>(id))
                             : op_edge(edge, Op::GetWorkField, ft, {rw_task}, nullptr, static_cast<uint32_t>(id));
            };
            uint32_t st = 0;
            if (name == "_isRead" && flags == 0x23 && fs.end({2})) return wf(WorkField::IsRead, integer);
            if (name == "_apm" && flags == 0x23 && fs.end({2})) return wf(WorkField::Apm, integer);
            if (name == "_endCalled" && flags == 3 && fs.end({2})) return wf(WorkField::EndCalled, integer);
            if (name == "_stream" && flags == 3 && stream_type_def(fs, st) && fs.end())
                return wf(WorkField::Stream, stream);
            if (name == "_buffer" && flags == 3 && fs.end({0x1d, 5})) return wf(WorkField::Buffer, byte_array);
            if (name == "_offset" && flags == 0x23 && fs.end({8})) return wf(WorkField::Offset, integer);
            if (name == "_count" && flags == 0x23 && fs.end({8})) return wf(WorkField::Count, integer);
            if (name == "_callback" && flags == 1 && async_callback_type(fs) && fs.end())
                return wf(WorkField::Callback, callback);
            if (name == "_context" && flags == 1 && context_type(fs) && fs.end())
                return wf(WorkField::Context, context);
            return false;
        }
        return false;
    }

    // 5. newobj (0x73), call (0x28), callvirt (0x6f)
    if (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73) return false;

    // 5a. MethodSpec (0x2b...)
    if (ins.operand >> 24 == 43) {
        const auto row = ins.operand & 0xffffffu;
        if (!row || row > t.count(43) || ins.op != 0x28) return false;
        const auto coded = t.get(43, row, 0);
        if ((coded & 1u) == 0) {
            // MethodDef MethodSpec: TaskToAsyncResult::End<int>
            if (role != R::NullEndRead || !(coded >> 1) || (coded >> 1) > m.image.methods.size())
                return false;
            const auto& method = definition(m.image, 0x06000000u | (coded >> 1));
            Shape ms(m, {method.signature_offset, method.signature_size});
            if (method.name != "End" || method.flags != 0x96 || method.impl_flags ||
                !named(m, m.owners.at(method.token), tasks, "TaskToAsyncResult", 0x100181) ||
                blob(m, 43, row, 1) != Bytes{0x0a, 1, 8} ||
                !ms.take({0x10, 1, 1, 0x1e, 0}) || !async_result_type(ms) || !ms.end())
                return false;
            return op_edge(edge, Op::AdapterEndInt, integer, {async_res}, &method);
        }
        // MemberRef MethodSpec: TaskFactory<TResult>::FromAsyncTrim<Stream, ReadWriteParameters>
        if (role != R::BeginEndRead && role != R::BeginEndWrite) return false;
        const auto mr_tok = 0x0a000000u | (coded >> 1);
        uint32_t tf_owner = 0;
        Bytes tf_spec;
        const auto* trim = resolve_spec_method(m, mr_tok, tf_owner, tf_spec);
        if (!trim || stream_apm_role(*trim) != R::Trim) return false;
        const auto spec_row = t.get(10, mr_tok & 0xffffffu, 0) >> 3;
        Shape owner_sp(m, t.blob(t.get(27, spec_row, 0)));
        uint32_t tf_def = 0;
        if (!owner_sp.take({0x15, 0x12}) || !owner_sp.type_def(tf_def) || tf_def != tf_owner ||
            !owner_sp.take({1}) || !(read ? owner_sp.take({8}) : void_task_result(owner_sp)) || !owner_sp.end())
            return false;
        Shape inst(m, t.blob(t.get(43, row, 1)));
        uint32_t st = 0;
        if (!inst.take({0x0a, 2}) || !stream_type_def(inst, st) || !params_type(inst) || !inst.end())
            return false;
        target = trim;
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, read ? task_int : task, {stream, params, begin_fn, end_fn});
    }

    // 5b. MemberRef (0x0a...)
    if (ins.operand >> 24 == 10) {
        const auto row = ins.operand & 0xffffffu;
        if (!row || row > t.count(10)) return false;
        if (ins.op == 0x73) {
            bool f5 = false, f3 = false, f2 = false, a2 = false;
            const Method* ctor = nullptr;
            if ((role == R::BeginEndRead || role == R::BeginEndWrite) &&
                delegate_ctor(m, ins.operand, "Func`5", f5, f3, f2, a2, read, ctor))
                return op_edge(edge, Op::Delegate, begin_fn, {singleton, pointer}, ctor);
            if ((role == R::BeginEndRead || role == R::BeginEndWrite) &&
                delegate_ctor(m, ins.operand, "Func`3", f5, f3, f2, a2, read, ctor))
                return op_edge(edge, Op::Delegate, end_fn, {singleton, pointer}, ctor);
            if ((role == R::BeginRead || role == R::BeginWrite) &&
                delegate_ctor(m, ins.operand, "Func`2", f5, f3, f2, a2, read, ctor))
                return op_edge(edge, Op::Delegate, work_fn, {singleton, pointer}, ctor);
            if (role == R::Ready &&
                delegate_ctor(m, ins.operand, "Action`2", f5, f3, f2, a2, read, ctor))
                return op_edge(edge, Op::Delegate, ready_fn, {singleton, pointer}, ctor);
            if (role == R::Trim) {
                uint32_t p_owner = 0;
                Bytes p_spec;
                const auto* p_ctor = resolve_spec_method(m, ins.operand, p_owner, p_spec);
                if (!p_ctor || stream_apm_role(*p_ctor) != R::PromiseCtor) return false;
                Shape sp(m, t.blob(t.get(27, t.get(10, row, 0) >> 3, 0)));
                if (!promise_type(sp, true) || !sp.end()) return false;
                target = p_ctor;
                target_arg = apm_arg;
                return op_edge(edge, Op::NewPromise, promise, {stream, end_fn});
            }
            return false;
        }
        uint32_t m_owner = 0;
        Bytes m_spec;
        const auto* callee = resolve_spec_method(m, ins.operand, m_owner, m_spec);
        if (!callee) return false;
        Shape sp(m, t.blob(t.get(27, t.get(10, row, 0) >> 3, 0)));
        if (role == R::Trim && ins.op == 0x6f && callee->name == "Invoke" && callee->impl_flags == 3 &&
            func5_begin(sp, true) && sp.end()) {
            // Look up Stream+<>c::<BeginEndReadAsync>b__50_0 / <BeginEndWriteAsync>b__63_0 in the same module.
            const auto target_role = read ? R::BeginReadDelegate : R::BeginWriteDelegate;
            for (const auto& cand : m.image.methods) {
                if (stream_apm_role(cand) == target_role) {
                    if (target) return false;
                    target = &cand;
                }
            }
            target_arg = apm_arg;
            return target && op_edge(edge, Op::InvokeBegin, async_res,
                                     {begin_fn, stream, params, callback, promise}, callee);
        }
        if ((role == R::Trim || role == R::PromiseCallback) && ins.op == 0x6f &&
            stream_apm_role(*callee) == R::PromiseComplete &&
            promise_type(sp, role == R::Trim) && sp.end()) {
            target = callee;
            target_arg = apm_arg;
            return op_edge(edge, Op::Call, {}, {promise, stream, end_fn, async_res, integer});
        }
        if (role == R::PromiseCtor && ins.op == 0x28 && callee->name == ".ctor" &&
            callee->flags == 0x1883 && !callee->impl_flags && !callee->parameter_count &&
            task_var_type(sp) && sp.end()) {
            return op_edge(edge, Op::BasePromiseCtor, {}, {promise}, callee);
        }
        if (role == R::PromiseComplete) {
            if (ins.op == 0x6f && callee->name == "Invoke" && callee->impl_flags == 3 &&
                func3_end(sp, true, read, false) && sp.end()) {
                const auto target_role = read ? R::EndReadDelegate : R::EndWriteDelegate;
                for (const auto& cand : m.image.methods) {
                    if (stream_apm_role(cand) == target_role) {
                        if (target) return false;
                        target = &cand;
                    }
                }
                target_arg = apm_arg;
                return target && op_edge(edge, Op::InvokeEnd, read ? integer : void_result,
                                         {end_fn, stream, async_res}, callee);
            }
            if (ins.op == 0x28 && task_var_type(sp) && sp.end()) {
                if (callee->name == "TrySetResult" && callee->flags == 0x83 && !callee->impl_flags)
                    return op_edge(edge, Op::TrySetResult, integer,
                                   {promise, read ? integer : void_result}, callee);
                if (callee->name == "DangerousSetResult" && callee->flags == 0x83 && !callee->impl_flags)
                    return op_edge(edge, Op::DangerousSetResult, {},
                                   {promise, read ? integer : void_result}, callee);
            }
            return false;
        }
        if (role == R::WorkCtor && ins.op == 0x28 && callee->name == ".ctor" &&
            callee->parameter_count == 4 && !callee->impl_flags &&
            stream_async::task_type(sp, true) && sp.end()) {
            Shape cs(m, {callee->signature_offset, callee->signature_size});
            if (!cs.take({0x20, 4, 1}) || !func2_work(cs, true) || !cs.take({0x1c}) ||
                !stream_async::token_type(cs) || !class_slot(cs, "TaskCreationOptions", 0x101, 0x11) || !cs.end())
                return false;
            return op_edge(edge, Op::BaseWorkCtor, {},
                           {rw_task, work_fn, promise, cancel, integer}, callee);
        }
        if ((role == R::EndRead || role == R::EndWrite)) {
            if (ins.op == 0x6f && callee->name == "GetAwaiter" && callee->flags == 0x86 &&
                !callee->impl_flags && stream_async::task_type(sp, true) && sp.end())
                return op_edge(edge, Op::GetAwaiter, awaiter_int, {rw_task}, callee);
            if (ins.op == 0x28 && callee->name == "GetResult" && callee->flags == 0x86 &&
                !callee->impl_flags && task_awaiter_int(sp) && sp.end())
                return op_edge(edge, Op::GetResult, integer, {awaiter_addr}, callee);
        }
        return false;
    }

    // 5c. Local MethodDef (0x06...)
    if (ins.operand >> 24 != 6 || !(ins.operand & 0xffffffu) ||
        (ins.operand & 0xffffffu) > m.image.methods.size()) return false;
    const auto& method = definition(m.image, ins.operand);
    const auto m_owner = m.owners.at(method.token);
    const auto& m_name = method.name;
    Shape ms(m, {method.signature_offset, method.signature_size});

    // ThrowHelper guards (unreachable error paths in SyncEnd*, End*, PromiseCallback)
    if (ins.op == 0x28 && (role == R::SyncEndRead || role == R::SyncEndWrite ||
                           role == R::EndRead || role == R::EndWrite || role == R::PromiseCallback) &&
        throw_guard(m, method, edge))
        return true;

    // HasOverriddenBeginEndRead / HasOverriddenBeginEndWrite (VM MethodTable override service)
    if ((ins.op == 0x28 && (role == R::BeginEndRead || role == R::BeginEndWrite)) ||
        (ins.op == 0x6f && (role == R::SyncBeginRead || role == R::SyncBeginWrite))) {
        const auto expect = read ? "HasOverriddenBeginEndRead" : "HasOverriddenBeginEndWrite";
        if (m_name == expect && method.flags == 0x81 && !method.impl_flags &&
            stream_definition(m, m_owner, "Stream", 0x100081) && ms.end({0x20, 0, 2}))
            return op_edge(edge, Op::HasOverride, integer, {stream}, &method);
    }

    // Monitor::Enter / Monitor::Exit in SyncStream APM wrappers -> existing linked Monitor IL!
    if (body.apm_sync() && ins.op == 0x28 && method.type == monitor_type) {
        LinkedSignature mon_sig;
        if (!monitor_signature(m, method, true, mon_sig)) return false;
        if (m_name == "Enter" && mon_sig.signature.parameters.size() == 2) {
            target = &method;
            return op_edge(edge, Op::Call, {}, {stream, {Kind::ByRef, 2}});
        }
        if (m_name == "Exit" && mon_sig.signature.parameters.size() == 1) {
            target = &method;
            return op_edge(edge, Op::Call, {}, {stream});
        }
        return false;
    }

    // Existing non-APM linked helpers called from APM frames
    if (ins.op == 0x28 && (role == R::BeginRead || role == R::BeginWrite) &&
        m_name == "ValidateBufferArguments" && m_owner == body.function.owner) {
        LinkedSignature checked;
        if (!buffer_helper(m, method, checked)) return false;
        target = &method;
        return op_edge(edge, Op::Call, {}, {byte_array, integer, integer});
    }
    if (ins.op == 0x28 && (role == R::BeginRead || role == R::BeginWrite) &&
        method.type == "System.ThrowHelper" &&
        m_name == (read ? "ThrowNotSupportedException_UnreadableStream" : "ThrowNotSupportedException_UnwritableStream")) {
        LinkedSignature checked;
        if (!buffer_helper(m, method, checked)) return false;
        target = &method;
        return op_edge(edge, Op::Call, {}, {});
    }
    if (ins.op == 0x6f && (role == R::BeginRead || role == R::BeginWrite) &&
        m_owner == body.function.owner && m_name == (read ? "get_CanRead" : "get_CanWrite") &&
        method.flags == 0xdc6 && !method.impl_flags && ms.end({0x20, 0, 2})) {
        const auto impl = body.stream_route == StreamRoute::SyncNull
            ? null_stream_implementation(m, m_owner) : stream_implementation(m, m_owner);
        const auto* over = matching_stream_slot(m, impl, method);
        LinkedSignature checked;
        if (!over || !stream_signature(m, *over, checked)) return false;
        target = over;
        return op_edge(edge, Op::Call, integer, {stream});
    }
    if (ins.op == 0x6f && (role == R::ReadDelegate || role == R::WriteDelegate) &&
        m_owner == stream_base() && m_name == (read ? "Read" : "Write") &&
        method.flags == 0x5c6 && !method.impl_flags &&
        ms.end({0x20, 3, static_cast<uint8_t>(read ? 8 : 1), 0x1d, 5, 8, 8})) {
        const auto impl = body.stream_route == StreamRoute::SyncNull
            ? null_stream_implementation(m, m_owner) : stream_implementation(m, m_owner);
        const auto* over = matching_stream_slot(m, impl, method);
        LinkedSignature checked;
        if (!over || !stream_signature(m, *over, checked)) return false;
        target = over;
        return op_edge(edge, Op::Call, read ? integer : Type{}, {stream, byte_array, integer, integer});
    }
    if (ins.op == 0x28 && role == R::NullBeginWrite && m_name == "get_CompletedTask" &&
        named(m, m_owner, tasks, "Task", 0x100001)) {
        target = &method;
        return op_edge(edge, Op::Call, task, {});
    }
    if (ins.op == 0x28 && role == R::WorkCtor && m_name == "get_None" &&
        named(m, m_owner, threading, "CancellationToken", 0x100109)) {
        target = &method;
        return op_edge(edge, Op::Call, cancel, {});
    }
    if (ins.op == 0x6f && role == R::PromiseComplete && m_name == "get_CancellationToken" &&
        named(m, m_owner, "System", "OperationCanceledException", 0x102001)) {
        target = &method;
        return op_edge(edge, Op::Call, cancel, {{Kind::Exception, m_owner}});
    }
    if (ins.op == 0x28 && (role == R::Ready || role == R::Start) && m_name == "get_Default" &&
        named(m, m_owner, tasks, "TaskScheduler", 0x100081)) {
        target = &method;
        return op_edge(edge, Op::Call, scheduler, {});
    }
    if (ins.op == 0x28 && (role == R::ReadDelegate || role == R::WriteDelegate) &&
        m_name == "get_InternalCurrent" && named(m, m_owner, tasks, "Task", 0x100001)) {
        target = &method;
        return op_edge(edge, Op::Call, task, {});
    }

    // Virtual Stream::BeginRead/BeginWrite/EndRead/EndWrite dispatch
    if (ins.op == 0x6f && (role == R::BeginReadDelegate || role == R::BeginWriteDelegate) &&
        m_owner == stream_base() && m_name == (read ? "BeginRead" : "BeginWrite") && method.flags == 0x1c6) {
        const auto sync_type = nested_stream_implementation(m, m_owner, "SyncStream");
        const auto* over = matching_stream_slot(m, sync_type, method);
        if (!over || stream_apm_role(*over) != (read ? R::SyncBeginRead : R::SyncBeginWrite)) return false;
        target = over;
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, async_res, {stream, byte_array, integer, integer, callback, promise});
    }
    if (ins.op == 0x6f && (role == R::EndReadDelegate || role == R::EndWriteDelegate) &&
        m_owner == stream_base() && m_name == (read ? "EndRead" : "EndWrite") && method.flags == 0x1c6) {
        const auto sync_type = nested_stream_implementation(m, m_owner, "SyncStream");
        const auto* over = matching_stream_slot(m, sync_type, method);
        if (!over || stream_apm_role(*over) != (read ? R::SyncEndRead : R::SyncEndWrite)) return false;
        target = over;
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, read ? integer : Type{}, {stream, async_res});
    }
    if (ins.op == 0x6f && (role == R::SyncBeginRead || role == R::SyncBeginWrite) &&
        m_owner == stream_base()) {
        if (m_name == (read ? "BeginReadInternal" : "BeginWriteInternal")) {
            if (stream_apm_role(method) != (read ? R::BeginRead : R::BeginWrite)) return false;
            target = &method;
            target_arg = apm_arg;
            return op_edge(edge, Op::Call, async_res,
                           {stream, byte_array, integer, integer, callback, promise, integer, integer});
        }
        if (m_name == (read ? "BeginRead" : "BeginWrite") && method.flags == 0x1c6) {
            if (body.stream_route == StreamRoute::SyncNull) {
                const auto null_type = null_stream_implementation(m, m_owner);
                const auto* over = matching_stream_slot(m, null_type, method);
                if (!over || stream_apm_role(*over) != (read ? R::NullBeginRead : R::NullBeginWrite))
                    return false;
                target = over;
            } else {
                if (stream_apm_role(method) != (read ? R::BaseBeginRead : R::BaseBeginWrite)) return false;
                target = &method;
            }
            target_arg = apm_arg;
            return op_edge(edge, Op::Call, async_res,
                           {stream, byte_array, integer, integer, callback, promise});
        }
        return false;
    }
    if (ins.op == 0x6f && (role == R::SyncEndRead || role == R::SyncEndWrite) &&
        m_owner == stream_base() && m_name == (read ? "EndRead" : "EndWrite") && method.flags == 0x1c6) {
        if (body.stream_route == StreamRoute::SyncNull) {
            const auto null_type = null_stream_implementation(m, m_owner);
            const auto* over = matching_stream_slot(m, null_type, method);
            if (!over || stream_apm_role(*over) != (read ? R::NullEndRead : R::NullEndWrite)) return false;
            target = over;
        } else {
            if (stream_apm_role(method) != (read ? R::EndRead : R::EndWrite)) return false;
            target = &method;
        }
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, read ? integer : Type{}, {stream, async_res});
    }

    // Direct APM-to-APM calls
    const auto callee_role = stream_apm_role(method);
    if ((role == R::BeginEndRead || role == R::BeginEndWrite) && ins.op == 0x28 &&
        callee_role == (read ? R::BeginRead : R::BeginWrite)) {
        target = &method;
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, read ? task_int : task,
                       {stream, byte_array, integer, integer, callback, promise, integer, integer});
    }
    if ((role == R::BaseBeginRead || role == R::BaseBeginWrite) && ins.op == 0x28 &&
        callee_role == (read ? R::BeginRead : R::BeginWrite)) {
        target = &method;
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, async_res,
                       {stream, byte_array, integer, integer, callback, promise, integer, integer});
    }
    if ((role == R::BeginRead || role == R::BeginWrite) && ins.op == 0x73 && callee_role == R::WorkCtor) {
        target = &method;
        target_arg = apm_arg;
        return op_edge(edge, Op::NewWork, rw_task,
                       {integer, integer, work_fn, promise, stream, byte_array, integer, integer, callback});
    }
    if ((role == R::BeginRead || role == R::BeginWrite) && ins.op == 0x28 &&
        (callee_role == R::Ready || callee_role == R::Start)) {
        target = &method;
        target_arg = apm_arg;
        if (callee_role == R::Ready) return op_edge(edge, Op::Call, {}, {task, rw_task});
        return op_edge(edge, Op::Call, {}, {rw_task});
    }
    if ((role == R::Ready || role == R::ReadyDelegate) && ins.op == 0x28 && callee_role == R::Start) {
        target = &method;
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, {}, {rw_task});
    }
    if (((role == R::EndRead || role == R::EndWrite) && ins.op == 0x28 && callee_role == R::Release) ||
        ((role == R::ReadDelegate || role == R::WriteDelegate) && ins.op == 0x6f && callee_role == R::Release)) {
        target = &method;
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, {}, {stream, rw_task});
    }
    if ((role == R::ReadDelegate || role == R::WriteDelegate) && ins.op == 0x6f && callee_role == R::Clear) {
        target = &method;
        target_arg = apm_arg;
        return op_edge(edge, Op::Call, {}, {rw_task});
    }

    // Service calls on MethodDefs
    if ((role == R::Trim || role == R::PromiseCallback) && ins.op == 0x6f &&
        m_name == "get_CompletedSynchronously" && method.flags == 0xdc6 &&
        named(m, m_owner, "System", "IAsyncResult", 0x1000a1) && ms.end({0x20, 0, 2}))
        return op_edge(edge, Op::CompletedSync, integer, {async_res}, &method);
    if (role == R::PromiseCallback && ins.op == 0x6f && m_name == "get_AsyncState" &&
        method.flags == 0xdc6 && named(m, m_owner, "System", "IAsyncResult", 0x1000a1) && ms.end({0x20, 0, 0x1c}))
        return op_edge(edge, Op::AsyncState, promise, {async_res}, &method);
    if (role == R::PromiseComplete && ins.op == 0x28 && named(m, m_owner, tasks, "Task", 0x100001)) {
        if (m_name == "TrySetCanceled" && method.flags == 0x83 && !method.impl_flags &&
            ms.take({0x20, 2, 2}) && stream_async::token_type(ms) && ms.end({0x1c})) {
            const auto oce = body.function.locals.at(1);
            return op_edge(edge, Op::TrySetCanceled, integer, {promise, cancel, oce}, &method);
        }
        if (m_name == "TrySetException" && method.flags == 0x83 && !method.impl_flags &&
            ms.end({0x20, 1, 2, 0x1c})) {
            const auto exc = body.function.locals.at(2);
            return op_edge(edge, Op::TrySetException, integer, {promise, exc}, &method);
        }
    }
    if ((role == R::NullBeginRead || role == R::NullBeginWrite) && ins.op == 0x28 &&
        m_name == "Begin" && method.flags == 0x96 && !method.impl_flags &&
        named(m, m_owner, tasks, "TaskToAsyncResult", 0x100181) &&
        ms.take({0, 3}) && async_result_type(ms) && stream_async::task_type(ms, false) &&
        async_callback_type(ms) && ms.end({0x1c}))
        return op_edge(edge, Op::AdapterBegin, async_res,
                       {role == R::NullBeginRead ? task_int : task, callback, promise}, &method);
    if (role == R::NullEndWrite && ins.op == 0x28 && m_name == "End" && method.flags == 0x96 &&
        !method.impl_flags && named(m, m_owner, tasks, "TaskToAsyncResult", 0x100181) &&
        ms.take({0, 1, 1}) && async_result_type(ms) && ms.end())
        return op_edge(edge, Op::AdapterEnd, {}, {async_res}, &method);
    if ((role == R::BeginRead || role == R::BeginWrite) && ins.op == 0x28 &&
        m_name == "EnsureAsyncActiveSemaphoreInitialized" && method.flags == 0x82 && !method.impl_flags &&
        m_owner == body.function.owner && ms.take({0x20, 0}) && semaphore_type(ms) && ms.end())
        return op_edge(edge, Op::Semaphore, semaphore, {stream}, &method);
    if ((role == R::BeginRead || role == R::BeginWrite) && ins.op == 0x6f &&
        named(m, m_owner, threading, "SemaphoreSlim", 0x100001) && method.flags == 0x86 && !method.impl_flags) {
        if (m_name == "WaitAsync" && ms.take({0x20, 0}) && stream_async::task_type(ms, false) && ms.end())
            return op_edge(edge, Op::WaitAsync, task, {semaphore}, &method);
        if (m_name == "Wait" && ms.end({0x20, 0, 1}))
            return op_edge(edge, Op::WaitSync, {}, {semaphore}, &method);
    }
    if (role == R::Release && ins.op == 0x6f && m_name == "Release" && method.flags == 0x86 &&
        !method.impl_flags && named(m, m_owner, threading, "SemaphoreSlim", 0x100001) && ms.end({0x20, 0, 8}))
        return op_edge(edge, Op::Release, integer, {semaphore}, &method);
    if (role == R::WorkCtor && ins.op == 0x28) {
        if (m_name == "Capture" && method.flags == 0x96 && !method.impl_flags &&
            named(m, m_owner, threading, "ExecutionContext", 0x100101) &&
            ms.take({0, 0}) && context_type(ms) && ms.end())
            return op_edge(edge, Op::CaptureContext, context, {}, &method);
        if (m_name == "AddCompletionAction" && method.flags == 0x83 && !method.impl_flags &&
            named(m, m_owner, tasks, "Task", 0x100001) && ms.take({0x20, 2, 1}) &&
            class_slot(ms, "ITaskCompletionAction", 0x1000a0) && ms.end({2})) {
            // Bind ReadWriteTask::ITaskCompletionAction.Invoke as the deferred target.
            const auto rid = body.function.owner & 0xffffffu;
            const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
            for (auto i = t.get(2, rid, 5); i < end; ++i) {
                const auto& cand = definition(m.image, 0x06000000u | i);
                if (stream_apm_role(cand) == R::WorkComplete) {
                    if (target) return false;
                    target = &cand;
                }
            }
            target_arg = apm_arg;
            return target && op_edge(edge, Op::AddCompletion, {}, {rw_task, rw_task, integer}, &method);
        }
    }
    if (role == R::Ready && ins.op == 0x6f && named(m, m_owner, tasks, "Task", 0x100001)) {
        if (m_name == "get_IsCompleted" && method.flags == 0x9e6 && !method.impl_flags && ms.end({0x20, 0, 2}))
            return op_edge(edge, Op::IsCompleted, integer, {task}, &method);
        if (m_name == "ContinueWith" && method.flags == 0x86 && !method.impl_flags &&
            ms.take({0x20, 5}) && stream_async::task_type(ms, false) && action2_ready(ms) && ms.take({0x1c}) &&
            stream_async::token_type(ms) && class_slot(ms, "TaskContinuationOptions", 0x101, 0x11) &&
            class_slot(ms, "TaskScheduler", 0x100081) && ms.end())
            return op_edge(edge, Op::ContinueWith, task,
                           {task, ready_fn, rw_task, cancel, integer, scheduler}, &method);
    }
    if (role == R::Start && ins.op == 0x6f && m_name == "ScheduleAndStart" && method.flags == 0x83 &&
        !method.impl_flags && named(m, m_owner, tasks, "Task", 0x100001) && ms.end({0x20, 1, 1, 2}))
        return op_edge(edge, Op::Schedule, {}, {rw_task, integer}, &method);
    if (role == R::WorkComplete && ins.op == 0x73 && m_name == ".ctor" && method.flags == 0x1886 &&
        method.impl_flags == 3 && !method.il_size &&
        named(m, m_owner, threading, "ContextCallback", 0x101) && ms.end({0x20, 2, 1, 0x1c, 0x18}))
        return op_edge(edge, Op::ContextDelegate, context_fn, {{Kind::Object}, pointer}, &method);
    if (role == R::WorkComplete && ins.op == 0x28 && m_name == "RunInternal" && method.flags == 0x93 &&
        !method.impl_flags && named(m, m_owner, threading, "ExecutionContext", 0x100101) &&
        ms.take({0, 3, 1}) && context_type(ms) && context_callback_type(ms) && ms.end({0x1c})) {
        const auto rid = body.function.owner & 0xffffffu;
        const auto end = rid == t.count(2) ? t.count(6) + 1 : t.get(2, rid + 1, 5);
        for (auto i = t.get(2, rid, 5); i < end; ++i) {
            const auto& cand = definition(m.image, 0x06000000u | i);
            if (stream_apm_role(cand) == R::WorkInvoke) {
                if (target) return false;
                target = &cand;
            }
        }
        target_arg = apm_arg;
        return target && op_edge(edge, Op::RunContext, {}, {context, context_fn, rw_task}, &method);
    }
    if ((role == R::WorkComplete || role == R::WorkInvoke) && ins.op == 0x6f &&
        m_name == "Invoke" && method.flags == 0x1c6 && method.impl_flags == 3 && !method.il_size &&
        named(m, m_owner, "System", "AsyncCallback", 0x101) &&
        ms.take({0x20, 1, 1}) && async_result_type(ms) && ms.end()) {
        for (const auto& cand : m.image.methods) {
            if (stream_apm_role(cand) == R::PromiseCallback) {
                if (target) return false;
                target = &cand;
            }
        }
        target_arg = apm_arg;
        return target && op_edge(edge, Op::InvokeAsyncCallback, {}, {callback, rw_task}, &method);
    }
    return false;
}

// Verify the lock critical section of SyncStream.Begin*/End* matches the
// exact try/finally Monitor.Enter/Monitor.Exit shape (no store to lockObj
// or lockTaken inside try; Exit runs iff lockTaken is true).
bool sync_apm_lock(const LinkedFunction& body) {
    const auto& fn = body.function;
    if (fn.handlers.size() != 1) return false;
    const auto& h = fn.handlers.front();
    if (h.catch_type || h.filter != UINT32_MAX || h.fault || h.end != h.handler ||
        h.begin >= h.end || h.handler >= h.handler_end || h.handler_end > fn.code.size() ||
        h.handler_end - h.handler != 5)
        return false;
    const bool begin = body.apm_begin();
    const uint32_t obj_ld = begin ? 0x07u : 0x06u;
    const uint32_t taken_ld = begin ? 0x08u : 0x07u;
    const uint32_t taken_idx = begin ? 2u : 1u;
    const auto& code = fn.code;
    const auto release = h.handler + 3;
    if (code[h.handler].op != taken_ld || code[h.handler + 1].op != 0x2c ||
        code[h.handler + 1].target != release + 1 || code[h.handler + 2].op != obj_ld ||
        code[release].op != 0x28 || code[release + 1].op != 0xdc)
        return false;
    bool entered = false, called = false, exited = false;
    for (size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (i >= h.begin &&
            ((begin ? (ins.op == 0x0b || ins.op == 0x0c) : (ins.op == 0x0a || ins.op == 0x0b)) ||
             ((ins.op == 0x13 || ins.op == 0xfe0e) && (ins.operand == taken_idx || ins.operand + 1 == taken_idx)) ||
             (ins.op == 0xfe0d) || (ins.op == 0x12 && (entered || ins.operand != taken_idx))))
            return false;
        const auto it = body.edges.find(ins.il);
        if (it == body.edges.end()) continue;
        const auto* target = it->second.target;
        if (!target) continue;
        if (i == release) {
            exited = called && target->monitor() && target->function.method->name == "Exit";
        } else if (i < h.begin || i >= h.end) {
            return false;
        } else if (target->monitor()) {
            if (entered || ins.op != 0x28 || target->function.method->name != "Enter") return false;
            entered = true;
        } else if (target->apm_worker()) {
            if (!entered || ins.op != 0x6f) return false;
            called = true;
        } else return false;
    }
    return exited;
}

bool shape(const LinkedFunction& body) {
    const auto role = body.apm_role();
    const auto& code = body.function.code;
    const auto& m = *body.module;
    const auto matches = [&](std::initializer_list<uint32_t> ops) {
        return code.size() == ops.size() &&
            std::equal(code.begin(), code.end(), ops.begin(),
                       [](const Instruction& ins, uint32_t op) { return ins.op == op; });
    };
    if (body.apm_sync()) return sync_apm_lock(body);
    switch (role) {
    case R::BeginEndRead:
    case R::BeginEndWrite:
        if (!matches({2, 0x28, 0x2d, 2, 3, 4, 5, 0x14, 0x14, 0x17, 0x16, 0x28, 0x2a,
                      2, 0x12, 0xfe15, 0x12, 3, 0x7d, 0x12, 4, 0x7d, 0x12, 5, 0x7d, 6,
                      0x7e, 0x25, 0x2d, 0x26, 0x7e, 0xfe06, 0x73, 0x25, 0x80,
                      0x7e, 0x25, 0x2d, 0x26, 0x7e, 0xfe06, 0x73, 0x25, 0x80, 0x28, 0x2a}) ||
            code[2].target != 13 || code[28].target != 35 || code[37].target != 44 ||
            code[26].operand != code[34].operand || code[35].operand != code[43].operand ||
            code[30].operand != code[39].operand)
            return false;
        return stream_work::empty_closure(m, code[30].operand);
    case R::Trim:
        return matches({2, 5, 0x73, 0x0a, 4, 2, 3, 0x7e, 6, 0x6f, 0x0b, 7, 0x6f, 0x2c,
                        6, 2, 5, 7, 0x16, 0x6f, 6, 0x2a}) && code[13].target == 20;
    case R::PromiseCtor:
        return matches({2, 0x28, 2, 3, 0x7d, 2, 4, 0x7d, 0x2a});
    case R::PromiseCallback:
        return matches({2, 0x2d, 0x1f, 0x28, 2, 0x6f, 0x75, 0x0a, 6, 0x2d, 0x1f, 0x1f, 0x28,
                        6, 0x7b, 0x0b, 6, 0x7b, 0x0c, 6, 0x7c, 0xfe15, 6, 0x14, 0x7d,
                        8, 0x2d, 0x1f, 0x1f, 0x28, 2, 0x6f, 0x2d, 6, 7, 8, 2, 0x17, 0x6f, 0x2a}) &&
            code[1].target == 4 && code[9].target == 13 && code[26].target == 30 && code[32].target == 39;
    case R::PromiseComplete: {
        const auto& hs = body.function.handlers;
        return hs.size() == 2 && hs[0].catch_type && hs[1].catch_type &&
            !hs[0].fault && !hs[1].fault && hs[0].filter == UINT32_MAX && hs[1].filter == UINT32_MAX &&
            matches({4, 3, 5, 0x6f, 0x0a, 0x0e, 0x2c, 2, 6, 0x28, 0x26, 0x2b,
                     2, 6, 0x28, 0xde, 0x0b, 2, 7, 0x6f, 7, 0x28, 0x26, 0xde,
                     0x0c, 2, 8, 0x28, 0x26, 0xde, 0x2a}) &&
            code[5].operand == 4 && code[6].target == 12 && code[11].target == 15 &&
            code[15].target == 30 && code[23].target == 30 && code[29].target == 30;
    }
    case R::BeginReadDelegate:
    case R::BeginWriteDelegate:
        return matches({3, 4, 0x7b, 4, 0x7b, 4, 0x7b, 5, 0x0e, 0x6f, 0x2a}) && code[8].operand == 4;
    case R::EndReadDelegate:
        return matches({3, 4, 0x6f, 0x2a});
    case R::EndWriteDelegate:
        return matches({3, 4, 0x6f, 0x12, 0xfe15, 6, 0x2a});
    case R::NullBeginRead:
        return matches({0x7e, 0x0e, 0x0e, 0x28, 0x2a}) && code[1].operand == 4 && code[2].operand == 5;
    case R::NullBeginWrite:
        return matches({0x28, 0x0e, 0x0e, 0x28, 0x2a}) && code[1].operand == 4 && code[2].operand == 5;
    case R::NullEndRead:
    case R::NullEndWrite:
        return matches({3, 0x28, 0x2a});
    case R::BaseBeginRead:
    case R::BaseBeginWrite:
        return matches({2, 3, 4, 5, 0x0e, 0x0e, 0x16, 0x17, 0x28, 0x2a}) &&
            code[4].operand == 4 && code[5].operand == 5;
    case R::BeginRead:
    case R::BeginWrite: {
        const uint32_t flag_op = role == R::BeginRead ? 0x17u : 0x16u;
        return matches({3, 4, 5, 0x28, 2, 0x6f, 0x2d, 0x28, 2, 0x28, 0x0a, 0x14, 0x0b,
                        0x0e, 0x2c, 6, 0x6f, 0x0b, 0x2b, 6, 0x6f,
                        flag_op, 0x0e, 0x7e, 0x25, 0x2d, 0x26, 0x7e, 0xfe06, 0x73, 0x25, 0x80,
                        0x0e, 2, 3, 4, 5, 0x0e, 0x73, 0x0c,
                        7, 0x2c, 7, 8, 0x28, 0x2b, 8, 0x28, 8, 0x2a}) &&
            code[6].target == 8 && code[13].operand == 6 && code[14].target == 19 &&
            code[18].target == 21 && code[22].operand == 7 && code[25].target == 32 &&
            code[23].operand == code[31].operand && code[32].operand == 5 && code[37].operand == 4 &&
            code[41].target == 46 && code[45].target == 48 &&
            stream_work::empty_closure(m, code[27].operand);
    }
    case R::WorkCtor:
        return matches({2, 5, 0x0e, 0x28, 0x1e, 0x28,
                        2, 3, 0x7d, 2, 4, 0x7d, 2, 0x0e, 0x7d, 2, 0x0e, 0x7d, 2, 0x0e, 0x7d, 2, 0x0e, 0x7d,
                        0x0e, 0x2c, 2, 0x0e, 0x7d, 2, 0x28, 0x7d, 2, 2, 0x16, 0x28, 0x2a}) &&
            code[2].operand == 4 && code[13].operand == 5 && code[16].operand == 6 &&
            code[19].operand == 7 && code[22].operand == 8 && code[24].operand == 9 &&
            code[25].target == 36 && code[27].operand == 9;
    case R::Ready:
        return matches({2, 0x6f, 0x2c, 3, 0x28, 0x2a,
                        2, 0x7e, 0x25, 0x2d, 0x26, 0x7e, 0xfe06, 0x73, 0x25, 0x80,
                        3, 0x12, 0xfe15, 6, 0x20, 0x28, 0x6f, 0x26, 0x2a}) &&
            code[2].target == 6 && code[9].target == 16 && code[7].operand == code[15].operand &&
            code[20].operand == 0x80000u && stream_work::empty_closure(m, code[11].operand);
    case R::Start:
        return matches({2, 0x28, 0x7d, 2, 0x16, 0x6f, 0x2a});
    case R::ReadyDelegate:
        return matches({4, 0x74, 0x28, 0x2a});
    case R::ReadDelegate: {
        const auto& hs = body.function.handlers;
        return hs.size() == 1 && !hs[0].catch_type && !hs[0].fault && hs[0].filter == UINT32_MAX &&
            matches({0x28, 0x75, 0x0a, 6, 0x7b, 6, 0x7b, 6, 0x7b, 6, 0x7b, 0x6f, 0x0b, 0xde,
                     6, 0x7b, 0x2d, 6, 0x7b, 6, 0x6f, 6, 0x6f, 0xdc, 7, 0x2a}) &&
            code[13].target == 24 && code[16].target == 21;
    }
    case R::WriteDelegate: {
        const auto& hs = body.function.handlers;
        return hs.size() == 1 && !hs[0].catch_type && !hs[0].fault && hs[0].filter == UINT32_MAX &&
            matches({0x28, 0x75, 0x0a, 6, 0x7b, 6, 0x7b, 6, 0x7b, 6, 0x7b, 0x6f, 0x16, 0x0b, 0xde,
                     6, 0x7b, 0x2d, 6, 0x7b, 6, 0x6f, 6, 0x6f, 0xdc, 7, 0x2a}) &&
            code[14].target == 25 && code[17].target == 22;
    }
    case R::EndRead: {
        const auto& hs = body.function.handlers;
        return hs.size() == 1 && !hs[0].catch_type && !hs[0].fault && hs[0].filter == UINT32_MAX &&
            matches({3, 0x2d, 0x1f, 0x28, 3, 0x75, 0x0a, 6, 0x2c, 6, 0x7b, 0x2d, 0x1f, 0x28, 0x2b,
                     6, 0x7b, 0x2c, 0x1f, 0x28, 0, 6, 0x6f, 0x0b, 0x12, 0x28, 0x0c, 0xde,
                     2, 6, 0x28, 0xdc, 8, 0x2a}) &&
            hs[0].handler == 28 && hs[0].handler_end == 32 && code[27].target == 32;
    }
    case R::EndWrite: {
        const auto& hs = body.function.handlers;
        return hs.size() == 1 && !hs[0].catch_type && !hs[0].fault && hs[0].filter == UINT32_MAX &&
            matches({3, 0x2d, 0x1f, 0x28, 3, 0x75, 0x0a, 6, 0x2c, 6, 0x7b, 0x2c, 0x1f, 0x28, 0x2b,
                     6, 0x7b, 0x2c, 0x1f, 0x28, 0, 6, 0x6f, 0x0b, 0x12, 0x28, 0x26, 0xde,
                     2, 6, 0x28, 0xdc, 0x2a}) &&
            hs[0].handler == 28 && hs[0].handler_end == 32 && code[27].target == 32;
    }
    case R::Release:
        return matches({3, 0x17, 0x7d, 2, 0x7b, 0x6f, 0x26, 0x2a});
    case R::Clear:
        return matches({2, 0x14, 0x7d, 2, 0x14, 0x7d, 0x2a});
    case R::WorkInvoke:
        return matches({2, 0x74, 0x0a, 6, 0x7b, 6, 0x14, 0x7d, 6, 0x6f, 0x2a});
    case R::WorkComplete:
        return matches({2, 0x7b, 0x0a, 6, 0x2d, 2, 0x7b, 2, 0x14, 0x7d, 3, 0x6f, 0x2a,
                        2, 0x14, 0x7d, 0x7e, 0x25, 0x2d, 0x26, 0x7e, 0x25, 0x2d, 0x26,
                        0x14, 0xfe06, 0x73, 0x25, 0x80, 0x25, 0x80, 0x0b, 6, 7, 2, 0x28, 0x2a}) &&
            code[4].target == 13 && code[18].target == 31 && code[22].target == 29 &&
            code[16].operand == code[30].operand && code[20].operand == code[28].operand;
    default: return false;
    }
}

}  // namespace stream_apm
