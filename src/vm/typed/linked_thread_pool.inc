namespace novaclr::vm::typed {
namespace {

std::string pool_signature(const Module& core, metadata::FileRange range) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    if (range.size > 64) return {};
    for (size_t i = 0; i < range.size; ++i) {
        const auto b = core.image.bytes.at(range.offset + i);
        result += hex[b >> 4];
        result += hex[b & 15];
    }
    return result;
}

std::string pool_owner(const Module& core, uint32_t type) {
    const auto& t = core.tables;
    const auto row = type & 0xffffffu;
    const auto enclosing = core.classes.at(type).enclosing;
    const std::string name(t.string(t.get(2, row, 1)));
    if (enclosing) return pool_owner(core, enclosing) + "+" + name;
    const std::string ns(t.string(t.get(2, row, 2)));
    return ns.empty() ? name : ns + "." + name;
}

void pool_import(const Module& core, const Method& method, bool thread) {
    const auto& t = core.tables;
    unsigned found = 0;
    for (uint32_t i = 1; i <= t.count(28); ++i) {
        if (t.get(28, i, 1) != (((method.token & 0xffffffu) << 1) | 1u)) continue;
        const auto library = t.get(28, i, 3);
        if (!library || library > t.count(26) || t.get(28, i, 0) != 0x101 ||
            t.string(t.get(26, library, 0)) != (thread ? "QCall" : "kernel32.dll") ||
            t.string(t.get(28, i, 2)) != (thread ? "ThreadNative_GetCurrentThread" : method.name))
            throw metadata::ParseError{4, method.signature_offset, "unexpected thread pool import"};
        ++found;
    }
    if (found != 1) throw metadata::ParseError{4, method.signature_offset, "invalid thread pool import count"};
}

}  // namespace

LinkedThreadPool::LinkedThreadPool(const Module& core, uint32_t definition, Type delegate, bool state)
    : core_(core), signature_{{Kind::I32}, {delegate}, false} {
    using R = Routine;
    using F = Field;
    if (state) signature_.parameters.push_back({Kind::Object});
    // These TypeDef signatures are local to the hash-checked CoreLib only.
    // The calling MemberRef and its forwarded WaitCallback are linked separately.
    struct Target {
        R id;
        const char* type;
        const char* name;
        const char* signature;
        uint32_t flags;
        uint32_t impl;
    };
    static constexpr Target targets[] = {
        {R::CaptureCtor, "System.Threading.QueueUserWorkItemCallback", ".ctor", "20030112900c1c128f04", 0x1883, 0x0},
        {R::CaptureExecute, "System.Threading.QueueUserWorkItemCallback", "Execute", "200001", 0xc6, 0x0},
        {R::ClassInit, "System.Threading.QueueUserWorkItemCallback", ".cctor", "000001", 0x1891, 0x0},
        {R::ClosureInit, "System.Threading.QueueUserWorkItemCallback+<>c", ".cctor", "000001", 0x1891, 0x0},
        {R::ClosureCtor, "System.Threading.QueueUserWorkItemCallback+<>c", ".ctor", "200001", 0x1886, 0x0},
        {R::Shim, "System.Threading.QueueUserWorkItemCallback+<>c", "<.cctor>b__6_0", "200101129018", 0x83, 0x0},
        {R::HasNotifications, "System.Threading.ExecutionContext", "get_HasChangeNotifications", "200002", 0x883, 0x0},
        {R::RunCaptured, "System.Threading.ExecutionContext", "RunForThreadPoolUnsafe", "10010301128f0415128364011e00101e00", 0x93, 0x0},
        {R::ActionCtor, "System.Action`1", ".ctor", "2002011c18", 0x1886, 0x3},
        {R::ActionInvoke, "System.Action`1", "Invoke", "2001011300", 0x1c6, 0x3},
        {R::Queue, "System.Threading.ThreadPool", "QueueUserWorkItem", "00010212900c", 0x96, 0x0},
        {R::QueueState, "System.Threading.ThreadPool", "QueueUserWorkItem", "00020212900c1c", 0x96, 0x0},
        {R::UnsafeQueue, "System.Threading.ThreadPool", "UnsafeQueueUserWorkItem", "00020212900c1c", 0x96, 0x0},
        {R::Capture, "System.Threading.ExecutionContext", "Capture", "0000128f04", 0x96, 0x0},
        {R::Current, "System.Threading.Thread", "get_CurrentThread", "0000128e5c", 0x896, 0x0},
        {R::Initialize, "System.Threading.Thread", "InitializeCurrentThread", "0000128e5c", 0x91, 0x8},
        {R::IsDefault, "System.Threading.ExecutionContext", "get_IsDefault", "200002", 0x883, 0x0},
        {R::ThrowNull, "System.ThrowHelper", "ThrowArgumentNullException", "000101118790", 0x93, 0x0},
        {R::ArgumentName, "System.ThrowHelper", "GetArgumentName", "00010e118790", 0x91, 0x0},
        {R::NullCtor, "System.ArgumentNullException", ".ctor", "2001010e", 0x1886, 0x0},
        {R::ObjectCtor, "System.Object", ".ctor", "200001", 0x1886, 0x0},
        {R::BaseCtor, "System.Threading.QueueUserWorkItemCallbackBase", ".ctor", "200001", 0x1884, 0x0},
        {R::ItemCtor, "System.Threading.QueueUserWorkItemCallbackDefaultContext", ".ctor", "20020112900c1c", 0x1883, 0x0},
        {R::BaseExecute, "System.Threading.QueueUserWorkItemCallbackBase", "Execute", "200001", 0x1c6, 0x0},
        {R::Execute, "System.Threading.QueueUserWorkItemCallbackDefaultContext", "Execute", "200001", 0xc6, 0x0},
        {R::Enqueue, "System.Threading.ThreadPoolWorkQueue", "Enqueue", "2002011c02", 0x86, 0x0},
        {R::ConcurrentEnqueue, "System.Collections.Concurrent.ConcurrentQueue`1", "Enqueue", "2001011300", 0x86, 0x0},
        {R::TryEnqueue, "System.Collections.Concurrent.ConcurrentQueueSegment`1", "TryEnqueue", "2001021300", 0x86, 0x0},
        {R::EnsureRequested, "System.Threading.ThreadPoolWorkQueue", "EnsureThreadRequested", "200001", 0x83, 0x100},
        {R::Request, "System.Threading.ThreadPool", "RequestWorkerThread", "000001", 0x93, 0x0},
        {R::WindowsFlag, "System.Threading.ThreadPool", "get_UseWindowsThreadPool", "000002", 0x893, 0x0},
        {R::WindowsRequest, "System.Threading.WindowsThreadPool", "RequestWorkerThread", "000001", 0x93, 0x0},
        {R::DispatchAddress, "System.Threading.WindowsThreadPool", "DispatchCallback", "000301181818", 0x91, 0x0},
        {R::Create, "Interop+Kernel32", "CreateThreadpoolWork", "0003181b0903011818181818", 0x2093, 0x80},
        {R::Submit, "Interop+Kernel32", "SubmitThreadpoolWork", "00010118", 0x2093, 0x80},
        {R::Close, "Interop+Kernel32", "CloseThreadpoolWork", "00010118", 0x2093, 0x80},
        {R::GetThread, "System.Threading.Thread", "GetCurrentThread", "000101119efc", 0x2091, 0x80},
        {R::Exchange, "System.Threading.Interlocked", "Exchange", "000208100808", 0x96, 0x100},
        {R::CompareExchange, "System.Threading.Interlocked", "CompareExchange", "00030810080808", 0x96, 0x100},
        {R::CompareHandle, "System.Threading.Interlocked", "CompareExchange", "00031810181818", 0x96, 0x100},
        {R::Read, "System.Threading.Volatile", "Read", "0001081008", 0x96, 0x0},
        {R::Write, "System.Threading.Volatile", "Write", "000201100808", 0x96, 0x0},
        {R::Invoke, "System.Threading.WaitCallback", "Invoke", "2001011c", 0x1c6, 0x3},
        {R::CompareWide, "System.Threading.Interlocked", "CompareExchange", "00030a100a0a0a", 0x96, 0x100},
        {R::Handle, "System.Runtime.CompilerServices.ObjectHandleOnStack", "Create", "100101119efc101e00", 0x93, 0},
        {R::As, "System.Runtime.CompilerServices.Unsafe", "As", "100201101e01101e00", 0x96, 0x100},
        {R::AsRef, "System.Runtime.CompilerServices.Unsafe", "AsRef", "100101101e00101e00", 0x96, 0x100},
    };
    const auto& t = core.tables;
    for (const auto& method : core.image.methods) {
        for (const auto& target : targets) {
            if (method.flags != target.flags || method.impl_flags != target.impl ||
                method.name != target.name || method.type != target.type ||
                pool_signature(core, {method.signature_offset, method.signature_size}) != target.signature) continue;
            if (!calls_.emplace(method.token, target.id).second || functions_.count(target.id))
                throw metadata::ParseError{4, method.signature_offset, "ambiguous thread pool declaration"};
            auto& fn = functions_[target.id];
            fn.origin = &core.image;
            fn.method = &method;
            fn.owner = core.owners.at(method.token);
            switch (target.id) {
            case R::GetThread: case R::Create: case R::Submit: case R::Close:
                pool_import(core, method, target.id == R::GetThread);
                break;
            case R::ActionCtor: case R::ActionInvoke:
            case R::DispatchAddress: case R::Invoke: case R::NullCtor: case R::Handle:
            case R::As: case R::AsRef: case R::Exchange: case R::CompareExchange: case R::CompareWide:
                break;
            default:
                if (method.has_sections || !method.il_size)
                    throw metadata::ParseError{5, method.il_offset, "unexpected thread pool method body"};
                decode(core, fn);
                break;
            }
            bytes_ += sizeof(Function) + fn.code.size() * sizeof(Instruction);
        }
    }
    entry_ = call(definition);
    if (functions_.size() != std::size(targets) ||
        (state ? (entry_ != R::QueueState && entry_ != R::UnsafeQueue) : entry_ != R::Queue))
        throw metadata::ParseError{4, 0, "missing thread pool declaration"};

    struct Storage {
        F id;
        const char* type;
        const char* name;
        const char* signature;
        uint32_t flags;
    };
    static constexpr Storage storage[] = {
        {F::CapturedCallback, "System.Threading.QueueUserWorkItemCallback", "_callback", "0612900c", 1},
        {F::CapturedState, "System.Threading.QueueUserWorkItemCallback", "_state", "061c", 0x21},
        {F::Context, "System.Threading.QueueUserWorkItemCallback", "_context", "06128f04", 0x21},
        {F::ContextShim, "System.Threading.QueueUserWorkItemCallback", "s_executionContextShim",
         "061512836401129018", 0x31},
        {F::Closure, "System.Threading.QueueUserWorkItemCallback+<>c", "<>9", "0612901c", 0x36},
        {F::Notifications, "System.Threading.ExecutionContext", "m_localChangeNotifications", "061d128e80", 0x21},
        {F::Zero, "System.IntPtr", "Zero", "0618", 0x36},
        {F::ExecutionContext, "System.Threading.Thread", "_executionContext", "06128f04", 0x3},
        {F::ThreadSlot, "System.Threading.Thread", "t_currentThread", "06128e5c", 0x11},
        {F::DefaultContext, "System.Threading.ExecutionContext", "Default", "06128f04", 0x33},
        {F::Suppressed, "System.Threading.ExecutionContext", "m_isFlowSuppressed", "0602", 0x21},
        {F::DefaultFlag, "System.Threading.ExecutionContext", "m_isDefault", "0602", 0x21},
        {F::Experiment, "System.Threading.ThreadPoolWorkQueue", "s_prioritizationExperiment", "0602", 0x33},
        {F::Assignable, "System.Threading.ThreadPoolWorkQueue", "s_assignableWorkItemQueueCount", "0608", 0x31},
        {F::Logging, "System.Threading.ThreadPoolWorkQueue", "_loggingEnabled", "0602", 0x1},
        {F::WorkItems, "System.Threading.ThreadPoolWorkQueue", "workItems", "061512aa24011c", 0x23},
        {F::Separated, "System.Threading.ThreadPoolWorkQueue", "_separated", "06119000", 0x1},
        {F::Outstanding, "System.Threading.ThreadPoolWorkQueue+CacheLineSeparated", "_hasOutstandingThreadRequest", "0608", 0x6},
        {F::Callback, "System.Threading.QueueUserWorkItemCallbackDefaultContext", "_callback", "0612900c", 0x1},
        {F::State, "System.Threading.QueueUserWorkItemCallbackDefaultContext", "_state", "061c", 0x21},
        {F::WorkQueue, "System.Threading.ThreadPool", "s_workQueue", "06128ff4", 0x33},
        {F::Windows, "System.Threading.ThreadPool", "<UseWindowsThreadPool>k__BackingField", "0602", 0x31},
        {F::Work, "System.Threading.WindowsThreadPool", "s_work", "0618", 0x11},
        {F::Tail, "System.Collections.Concurrent.PaddedHeadAndTail", "Tail", "0608", 0x6},
        {F::VolatileValue, "System.Threading.Volatile+VolatileInt32", "Value", "061f9df408", 6},
    };
    for (uint32_t row = 1; row <= t.count(4); ++row) {
        const auto name = t.string(t.get(4, row, 1));
        for (const auto& match : storage) {
            if (name != match.name || t.get(4, row, 0) != match.flags) continue;
            const auto token = 0x04000000u | row;
            if (pool_owner(core, core.owners.at(token)) == match.type &&
                pool_signature(core, t.blob(t.get(4, row, 2))) == match.signature)
                fields_.emplace(token, match.id);
        }
    }
    if (fields_.size() != std::size(storage))
        throw metadata::ParseError{4, 0, "missing thread pool storage"};

    const metadata::UserStringHeap strings(core.pe);
    for (const auto& body_entry : functions_) {
        const auto& fn = body_entry.second;
        for (const auto& ins : fn.code) {
            const auto token = ins.operand;
            const auto row = token & 0xffffffu;
            if (ins.op == 0x72) {
                auto text = strings.read(token, fn.method->il_offset + ins.il + 1, 1024);
                bytes_ += text.size() * sizeof(char16_t);
                literals_.emplace(token, std::move(text));
            } else if (ins.op == 0x71) {
                if (fn.method != body(R::RunCaptured).method || token >> 24 != 27 ||
                    pool_signature(core, t.blob(t.get(27, row, 0))) != "1e00")
                    throw metadata::ParseError{4, fn.method->il_offset + ins.il, "invalid captured work item"};
            } else if (ins.op == 0x8f) {
                if (token >> 24 != 27 || pool_signature(core, t.blob(t.get(27, row, 0))) != "1511aa30011300")
                    throw metadata::ParseError{4, fn.method->il_offset + ins.il, "invalid queue slot element"};
            } else if (token >> 24 == 43) {
                const auto method = t.get(43, row, 0);
                if (method & 1u) continue;
                const auto id = call(0x06000000u | (method >> 1));
                const auto spec = pool_signature(core, t.blob(t.get(43, row, 1)));
                if ((id == R::RunCaptured && spec == "0a01129018") ||
                    (id == R::Handle && spec == "0a01128e5c") ||
                    (id == R::AsRef && spec == "0a0108") ||
                    (id == R::As && (spec == "0a02081190a0" || spec == "0a02180a")))
                    calls_.emplace(token, id);
            } else if (token >> 24 == 10) {
                const auto parent = t.get(10, row, 0);
                if ((parent & 7u) != 4) continue;
                const auto type = pool_signature(core, t.blob(t.get(27, parent >> 3, 0)));
                const auto name = t.string(t.get(10, row, 1));
                const auto sig = pool_signature(core, t.blob(t.get(10, row, 2)));
                if (type == "1512836401129018" && name == ".ctor" && sig == "2002011c18")
                    calls_.emplace(token, R::ActionCtor);
                if (type == "15128364011e00" && name == "Invoke" && sig == "2001011300")
                    calls_.emplace(token, R::ActionInvoke);
                if (type == "1512aa24011c" && name == "Enqueue" && sig == "2001011300")
                    calls_.emplace(token, R::ConcurrentEnqueue);
                if (type == "1512aa24011300" && name == "_tail" && sig == "061f9df41512aa2c011300")
                    fields_.emplace(token, F::Segment);
                if (type == "1512aa2c011300") {
                    if (name == "TryEnqueue" && sig == "2001021300") calls_.emplace(token, R::TryEnqueue);
                    if (name == "_slots" && sig == "061d1511aa30011300") fields_.emplace(token, F::Slots);
                    if (name == "_slotsMask" && sig == "0608") fields_.emplace(token, F::Mask);
                    if (name == "_headAndTail" && sig == "0611aa34") fields_.emplace(token, F::Positions);
                }
                if (type == "1511aa30011300") {
                    if (name == "SequenceNumber" && sig == "0608") fields_.emplace(token, F::Sequence);
                    if (name == "Item" && sig == "061300") fields_.emplace(token, F::Item);
                }
            }
        }
    }
    bytes_ += calls_.size() * sizeof(decltype(calls_)::value_type) +
              fields_.size() * sizeof(decltype(fields_)::value_type);
}

}  // namespace novaclr::vm::typed
