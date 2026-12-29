    // Included in NumericRun. All field and MemberRef tokens below belong to
    // the already verified CoreLib image, never to an importing assembly.
    PoolState& pool() {
        if (!statics.pool) statics.pool = std::make_shared<PoolState>();
        return *statics.pool;
    }
    Word pool_field(Word owner, uint32_t token, bool byref) {
        if (owner.role == Role::KeyAddress) {
            require(token == 0x04000e53 && owner.id < pool().keys.size());
            auto& key = pool().keys[owner.id];
            return byref ? address(key) : key;
        }
        // There is one registered TLS array. An additional key would
        // require the general weak table implementation.
        if (owner.role == Role::EntryAddress) require(!owner.id);
        auto& data = pool().fields[{owner.role, owner.id, token}];
        if (data.role == Role::Empty && (token == 0x0a0010ea || token == 0x0a001bae || token == 0x0a001bb0 ||
                                         token == 0x04000bff || token == 0x04000c00))
            data = number(0);
        require(byref || data.role != Role::Empty);
        return byref ? address(data) : data;
    }
    Word pool_root(const Method& caller, const Instruction& ins, uint32_t depth) {
        auto& roots = pool().roots;
        if (!roots.count(ins.operand)) {
            if (ins.operand == 0x0a0010e1 || ins.operand == 0x0a0010eb) return {Role::Null};
            if (ins.operand == 0x04000d93 || ins.operand == 0x04000d94) return number(0);
            const auto type_initializer = ins.operand == 0x0a0010cb ? 0x060039df :
                ins.operand == 0x04000264 ? 0x0600058f :
                ins.operand == 0x04000c01 || ins.operand == 0x04000c02 ? 0x06003a2a :
                ins.operand == 0x04000d95 ? 0x0600417f : ins.operand == 0x040020a4 ? 0x060099f4 : 0x06003a1b;
            const auto& cctor = definition(graph.image_, type_initializer);
            if (depth <= 1) fail(7, "interpolation pool initializer depth");
            Arguments args{};
            if (observer) observer(graph.image_, caller, ins, cctor, "enter");
            const auto result = run(cctor, args, depth - 1, 2);
            method = caller.token;
            offset = ins.il;
            require(result.role == Role::Empty && roots.count(ins.operand));
            if (observer) observer(graph.image_, caller, ins, cctor, "return");
        }
        return roots.at(ins.operand);
    }
    Word pool_references(Role role, uint32_t length) {
        // Account for all rows and per-partition slots, including any
        // environment overrides, before allocating the managed array.
        constexpr size_t max_references = (8u << 20) / sizeof(Word);
        require(length && (role == Role::Partitions || role == Role::Rows || role == Role::Spill));
        if (length > max_references - pool().reference_count)
            fail(7, "interpolation pool reference limit");
        pool().reference_count += length;
        const auto id = ++pool().next_handle;
        pool().references[id].assign(length, Word{Role::Null});
        return {role, id, id, length};
    }
    Word pool_instance(uint32_t ctor) {
        switch (ctor) {
        case 0x06003a1f: case 0x06003a26: {
            const auto id = ++pool().next_handle;
            return {ctor == 0x06003a1f ? Role::PartitionSet : Role::Partition, id, id};
        }
        case 0x06003a1a: return {Role::Pool, 1};
        case 0x0600822f: return {Role::Registry, 1};
        case 0x0600824b: return {Role::Container, 1};
        case 0x060006ed: return {Role::Gate, 1};
        case 0x06003a1c: return {Role::DelegateTarget, 1};
        case 0x0600137a: return {Role::Callback, 1};
        default: return {};
        }
    }
    Word pool_service(uint32_t target, Arguments& args) {
        auto& data = pool();
        const auto a = args[0], b = args[1];
        switch (target) {
        case 0x0600008f: return number(data.last_error);
        case 0x060000ce: data.last_error = u32(a); return {};
        case 0x06007ad2: data.pinvoke_error = u32(a); return {};
#if defined(_WIN32)
        case 0x0600014a: {
            // Only these two settings are read by the verified pool cctor.
            // No caller-provided key or native pointer crosses this boundary.
            require(method == 0x060000e5 && a.role == Role::Pointer && !a.bits && a.id &&
                    b.role == Role::Pointer && scratch(b.id));
            const auto name = strings.text(a.id);
            require(name == u"DOTNET_SYSTEM_BUFFERS_SHAREDARRAYPOOL_MAXPARTITIONCOUNT" ||
                    name == u"DOTNET_SYSTEM_BUFFERS_SHAREDARRAYPOOL_MAXARRAYSPERPARTITION");
            const auto capacity = u32(args[2]);
            auto* destination_bytes = write(b, uint64_t{capacity} * 2);
            std::wstring key(name.begin(), name.end());
            std::vector<wchar_t> buffer(capacity);
            const auto saved = GetLastError();
            SetLastError(data.last_error);
            const auto length = GetEnvironmentVariableW(key.c_str(), buffer.data(), capacity);
            data.last_error = GetLastError();
            SetLastError(saved);
            if (length && length < capacity)
                std::memcpy(destination_bytes, buffer.data(), (static_cast<size_t>(length) + 1) * sizeof(wchar_t));
            return number(length);
        }
        case 0x06000553: {
            // Environment.GetProcessorCount is a QCall in this CoreLib.
            require(method == 0x0600058f);
            DWORD_PTR affinity = 0, system = 0;
            if (!GetProcessAffinityMask(GetCurrentProcess(), &affinity, &system))
                fail(5, "unavailable process affinity");
            uint32_t count = 0;
            for (; affinity; affinity &= affinity - 1) ++count;
            if (!count) count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
            if (!count || count > INT32_MAX) fail(5, "unavailable processor count");
            return number(count);
        }
        case 0x06000144: {
            require(method == 0x060000de && a.role == Role::Slot && value(a).role == Role::Processor);
            PROCESSOR_NUMBER current{};
            GetCurrentProcessorNumberEx(&current);
            destination(a) = {Role::Processor, 0, current.Group, current.Number};
            // The Win32 export is void. The pinned managed wrapper declares a
            // result which its caller must immediately discard.
            return {Role::IgnoredResult};
        }
        case 0x060000bd: case 0x060000be: {
            LARGE_INTEGER counter{};
            const bool frequency = target == 0x060000be;
            const auto ok = frequency ? QueryPerformanceFrequency(&counter) : QueryPerformanceCounter(&counter);
            if (!ok || (frequency && counter.QuadPart <= 0)) fail(5, "unavailable performance counter");
            destination(a) = wide(static_cast<uint64_t>(counter.QuadPart));
            return number(static_cast<uint32_t>(ok));
        }
#endif
        case 0x06003e00: {
            require(a.role == Role::Slot && b.role == Role::PartitionSet && args[2].role == Role::Null);
            const auto previous = value(a);
            require(previous.role == Role::Null || previous.role == Role::PartitionSet);
            if (previous.role == Role::Null) destination(a) = b;
            return previous;
        }
        case 0x06003e2f:
            require((a.role == Role::Gate || a.role == Role::Partition) && !data.entered());
            data.monitor_role = a.role;
            data.monitor_id = a.id;
            return number(1);
        case 0x06003e38:
            require(data.entered() && data.monitor_role == a.role && data.monitor_id == a.id);
            data.detach_monitor();
            return number(0);
        case 0x06008106:
            require(a.role == Role::Buckets);
            return number(data.bucket_hash);
        case 0x06008107:
            require(a.role == Role::StackHandle && a.slot && a.slot->role == Role::Buckets);
            if (!data.bucket_hash) data.bucket_hash = ++data.next_handle;
            return number(data.bucket_hash);
        case 0x06004d1b:
            require(a.role == Role::Buckets && b.role == Role::Null && data.dependent_key.role == Role::Empty);
            data.dependent_key = a;
            data.dependent_value = b;
            return wide(++data.next_handle);
        case 0x06007aa3:
            require(a.role == Role::Pool && !u32(b) && data.weak_target.role == Role::Empty);
            data.weak_target = a;
            return wide(++data.next_handle);
        case 0x06008178:
            require(a.role == Role::Table && (a.id == bool_type || a.id == byte_type));
            return number(a.id == bool_type ? 2u : 5u);
        case 0x06003e0e: {
            const auto previous = value(a);
            require(a.role == Role::Slot && u32(previous) < 256 && u32(b) < 256);
            destination(a) = b;
            return previous;
        }
        case 0x06001321:
            require(a.role == Role::Slot && b.role == Role::DelegateTarget && args[2].role == Role::MethodPointer);
            return {Role::Delegate, 1, args[2].id};
        default: fail(5, "unsupported interpolation pool service");
        }
    }
