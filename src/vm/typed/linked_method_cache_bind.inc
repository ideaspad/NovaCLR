// RuntimeTypeCache.GetGenericMethodInfo uses CerHashtable<RuntimeMethodInfo,
// RuntimeMethodInfo>. Bind the real closed collection and its hash/monitor
// dependencies. A slot has no meaning outside this checked CoreLib image.
struct MethodCacheProgram {
    enum class Op {
        IL, Query, Virtual, Unavailable, Allocator, Attributes, Entropy, PrimeSpan, Offset,
        Cast, IsNull, Exchange, Acquire, Release, AsBytes, Advance, ReadWord, Distance, Retreat, Before
    };
    enum class Field {
        None, NativeHandle, StaticTable, Lock, Seed, Zero, VolatileValue, LocalTable, Method,
        Cache, Flags, Attributes, Declaring, KeepAlive, Table, Keys, Values, Count, Data, Length,
        V1, V2, V3, V4, Queue1, Queue2, Queue3, HashLength
    };
    struct Spec {
        const char* owner;
        const char* name;
        uint16_t flags, impl;
        Pattern signature;
        Pattern locals{};
        Op action = Op::IL;
    };
    struct Code;
    struct Site {
        const Code* child = nullptr;
        Field field = Field::None;
        uint32_t literal = 0;
    };
    struct Code {
        const Spec* spec = nullptr;
        const Body* query = nullptr;
        Function fn;
        uint32_t count = 0;
        bool returns = false;
        std::vector<Site> sites;
    };

    std::map<uint32_t, Code> methods;
    std::vector<uint8_t> primes;
    const Code* initializer = nullptr;
    const bool value_hash;
    static constexpr auto marshal = "System.Runtime.InteropServices.MemoryMarshal";

    static const std::vector<Spec>& declarations() {
        static const std::vector<Spec> entries{
        {"System.RuntimeType+RuntimeTypeCache", "GetGenericMethodInfo", 0x83, 0x0,
         {0x20,1,0x12,MethodInfoType,0x11,MethodHandleType},
         {7,5,0x12,LoaderAllocator,0x12,RuntimeMethodInfoType,0x12,RuntimeMethodInfoType,2,0x12,MethodInfoType}},
        {"System.RuntimeMethodHandle", "GetLoaderAllocator", 0x93, 0x0,
         {0,1,0x12,LoaderAllocator,0x11,MethodHandleType}},
        {"System.RuntimeMethodHandle", "GetLoaderAllocatorInternal", 0x91, 0x1000,
         {0,1,0x12,LoaderAllocator,0x11,MethodHandleType}, {}, Op::Allocator},
        {"System.RuntimeMethodHandle", "GetAttributes", 0x93, 0x1000,
         {0,1,0x11,MethodFlags,0x11,MethodHandleType}, {}, Op::Attributes},
        {"System.Reflection.RuntimeMethodInfo", ".ctor", 0x1883, 0x0,
         {0x20,6,1,0x11,MethodHandleType,0x12,RuntimeClass,0x12,CacheClass,0x11,MethodFlags,0x11,BindFlags,0x1c}},
        {"System.Reflection.MethodInfo", ".ctor", 0x1884, 0x0, {0x20,0,1}},
        {"System.Reflection.MethodBase", ".ctor", 0x1884, 0x0, {0x20,0,1}},
        {"System.Reflection.MemberInfo", ".ctor", 0x1884, 0x0, {0x20,0,1}},
        {"System.Object", ".ctor", 0x1886, 0x0, {0x20,0,1}},
        {"System.Reflection.MethodInfo", "op_Inequality", 0x896, 0x0,
         {0,2,2,0x12,MethodInfoType,0x12,MethodInfoType}},
        {"System.Reflection.MethodInfo", "op_Equality", 0x896, 0x100,
         {0,2,2,0x12,MethodInfoType,0x12,MethodInfoType}},
        {"System.Reflection.RuntimeMethodInfo", "Equals", 0xc6, 0x0,
         {0x20,1,2,0x1c}, {7,1,0x12,RuntimeMethodInfoType}},
        {"System.Reflection.RuntimeMethodInfo", "GetHashCode", 0xc6, 0x0, {0x20,0,8}, {7,1,0x18}},
        {"System.Reflection.CerHashtable`2", "GetHashCodeHelper", 0x91, 0x0, {0,1,8,0x13,0}, {7,1,0xe}},
        {"System.Reflection.CerHashtable`2", "get_Item", 0x883, 0x0,
         {0x20,1,0x13,1,0x13,0}, {7,6,0x15,0x12,CerStorage,2,0x13,0,0x13,1,8,0x1d,0x13,0,8,0x13,1,0x13,0}},
        {"System.Reflection.CerHashtable`2", "set_Item", 0x883, 0x0,
         {0x20,2,1,0x13,0,0x13,1}, {7,2,0x15,0x12,CerStorage,2,0x13,0,0x13,1,8}},
        {"System.Reflection.CerHashtable`2", "Rehash", 0x81, 0x0,
         {0x20,1,1,8}, {7,6,0x15,0x12,CerStorage,2,0x13,0,0x13,1,
          0x15,0x12,CerStorage,2,0x13,0,0x13,1,0x1d,0x13,0,0x1d,0x13,1,8,0x13,0}},
        {"System.Reflection.CerHashtable`2+Table", ".ctor", 0x1883, 0x0, {0x20,1,1,8}},
        {"System.Reflection.CerHashtable`2+Table", "Insert", 0x83, 0x0,
         {0x20,2,1,0x13,0,0x13,1}, {7,3,8,0x1d,0x13,0,8}},
        {"System.IntPtr", "GetHashCode", 0xc6, 0x0, {0x20,0,8}, {7,1,0xa}},
        {"System.Int64", "GetHashCode", 0xc6, 0x0, {0x20,0,8}},
        {"System.RuntimeType", "GetUnderlyingNativeHandle", 0x83, 0x0, {0x20,0,0x18}},
        {"System.Int32", "GetHashCode", 0xc6, 0x0, {0x20,0,8}},
        {"System.HashCode", "Combine", 0x96, 0x0, {0x10,2,2,8,0x1e,0,0x1e,1}, {7,4,9,9,0x1e,0,0x1e,1}},
        {"System.HashCode", "QueueRound", 0x91, 0x100, {0,2,9,9,9}},
        {"System.HashCode", "MixEmptyState", 0x91, 0x0, {0,0,9}},
        {"System.HashCode", "MixFinal", 0x91, 0x100, {0,1,9,9}},
        {"System.Numerics.BitOperations", "RotateLeft", 0x96, 0x100, {0,2,9,9,8}},
        {"System.HashCode", ".cctor", 0x1891, 0x0, {0,0,1}},
        {"System.HashCode", "GenerateGlobalSeed", 0x91, 0x0, {0,0,9}, {7,1,9}},
        {"Interop", "GetRandomBytes", 0x93, 0x0, {0,2,1,0xf,5,8}, {7,1,0x11,NativeStatus}},
        {"Interop+BCrypt", "BCryptGenRandom", 0x2093, 0x80,
         {0,4,0x11,NativeStatus,0x18,0xf,5,8,8}, {}, Op::Entropy},
        {"System.Collections.HashHelpers", "GetPrime", 0x96, 0x0, {0,1,8,8}, {7,4,0x15,0x11,ByteSpan,1,8,8,8,8}},
        {"System.Collections.HashHelpers", "get_Primes", 0x893, 0x0, {0,0,0x15,0x11,ByteSpan,1,8}},
        {"System.Runtime.CompilerServices.RuntimeHelpers", "CreateSpan", 0x96, 0x0,
         {0x10,1,1,0x15,0x11,ByteSpan,1,0x1e,0,0x11,FmtRuntimeFieldHandle}, {7,1,8}, Op::PrimeSpan},
        {"System.ReadOnlySpan`1", "get_Item", 0x886, 0x100, {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8}},
        {"System.ReadOnlySpan`1", "get_Length", 0x886, 0x0, {0x20,0,8}},
        {"System.Runtime.CompilerServices.Unsafe", "Add", 0x96, 0x100,
         {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,0x18}, {}, Op::Offset},
        {"System.Threading.Volatile", "Read", 0x96, 0x0, {0x10,1,1,0x1e,0,0x10,0x1e,0}},
        {"System.Threading.Volatile", "Write", 0x96, 0x0, {0x10,1,2,1,0x10,0x1e,0,0x1e,0}},
        {"System.Runtime.CompilerServices.Unsafe", "As", 0x96, 0x100, {0x10,1,1,0x1e,0,0x1c}, {}, Op::Cast},
        {"System.Runtime.CompilerServices.Unsafe", "As", 0x96, 0x100,
         {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, {}, Op::Cast},
        {"System.Runtime.CompilerServices.Unsafe", "AsRef", 0x96, 0x100,
         {0x10,1,1,0x10,0x1e,0,0x10,0x1e,0}, {}, Op::Cast},
        {"System.Threading.Interlocked", "CompareExchange", 0x96, 0x100, {0,3,0x1c,0x10,0x1c,0x1c,0x1c}},
        {"System.Runtime.CompilerServices.Unsafe", "IsNullRef", 0x96, 0x100,
         {0x10,1,1,2,0x10,0x1e,0}, {}, Op::IsNull},
        {"System.Threading.Interlocked", "CompareExchangeObject", 0x91, 0x1000,
         {0,3,0x1c,0x10,0x1c,0x1c,0x1c}, {}, Op::Exchange},
        {"System.Threading.Monitor", "Enter", 0x96, 0x0, {0,2,1,0x1c,0x10,2}},
        {"System.Threading.Monitor", "TryEnter_FastPath", 0x91, 0x1000, {0,1,2,0x1c}, {}, Op::Acquire},
        {"System.Threading.Monitor", "Exit", 0x96, 0x0, {0,1,1,0x1c}, {7,1,0x11,LeaveAction}},
        {"System.Threading.Monitor", "Exit_FastPath", 0x91, 0x1000,
         {0,1,0x11,LeaveAction,0x1c}, {}, Op::Release},
        {"System.Object", "Equals", 0x1c6, 0x0, {0x20,1,2,0x1c}, {}, Op::Virtual},
        {"System.Object", "GetHashCode", 0x1c6, 0x0, {0x20,0,8}, {}, Op::Virtual},
        {"System.RuntimeMethodHandleInternal", "IsNullHandle", 0x83, 0x0, {0x20,0,2}, {}, Op::Query},
        {"System.RuntimeMethodHandleInternal", "get_Value", 0x883, 0x0, {0x20,0,0x18}, {}, Op::Query},
        {"System.RuntimeMethodHandle", "GetDeclaringType", 0x93, 0x0,
         {0,1,0x12,RuntimeClass,0x11,MethodHandleType}, {}, Op::Query},
        {"System.RuntimeType+RuntimeTypeCache", "GetRuntimeType", 0x83, 0x0,
         {0x20,0,0x12,RuntimeClass}, {}, Op::Query},
        {"System.String", "GetNonRandomizedHashCode", 0x83, 0x0, {0x20,0,8}, {}, Op::Unavailable},
        {"System.ArgumentException", ".ctor", 0x1886, 0x0, {0x20,1,1,0xe}, {}, Op::Unavailable},
        {"System.ArgumentNullException", ".ctor", 0x1886, 0x0, {0x20,1,1,0xe}, {}, Op::Unavailable},
        {"System.ArgumentNullException", "ThrowIfNull", 0x96, 0x0, {0,2,1,0x1c,0xe}, {}, Op::Query},
        {"System.InvalidOperationException", ".ctor", 0x1886, 0x0, {0x20,0,1}, {}, Op::Unavailable},
        {"System.OutOfMemoryException", ".ctor", 0x1886, 0x0, {0x20,0,1}, {}, Op::Unavailable},
        {"System.SR", "get_Arg_HTCapacityOverflow", 0x893, 0x0, {0,0,0xe}, {}, Op::Unavailable},
        {"System.SR", "get_Arg_InvalidHandle", 0x893, 0x0, {0,0,0xe}, {}, Op::Unavailable},
        {"System.ThrowHelper", "ThrowIndexOutOfRangeException", 0x93, 0x0, {0,0,1}, {}, Op::Unavailable},
        {"System.ThrowHelper", "ThrowNullReferenceException", 0x93, 0x0, {0,0,1}, {}, Op::Unavailable},
        {"System.Threading.Monitor", "Enter_Slowpath", 0x91, 0x8, {0,1,1,0x1c}, {}, Op::Unavailable},
        {"System.Threading.Monitor", "ThrowLockTakenException", 0x91, 0x0, {0,0,1}, {}, Op::Unavailable},
        {"System.Threading.Monitor", "Exit_Slowpath", 0x91, 0x8,
         {0,2,1,0x11,LeaveAction,0x1c}, {}, Op::Unavailable},
        {"System.Collections.HashHelpers", "IsPrime", 0x96, 0x0, {0,1,2,8}, {}, Op::Unavailable},
        };
        return entries;
    }

    // Share the original seed initialization, integer hashing and mixing IL
    // with the method cache, without requiring the cache's reflection graph.
    static const std::vector<Spec>& hash_declarations() {
        static const auto entries = [] {
            std::vector<Spec> items{
                {"System.ValueType", "GetHashCode", 0xc6, 0, {0x20,0,8},
                 {7,9,0xf,0x11,MethodTable,0x10,5,0x11,HashState,9,0x1c,9,9,0xf,0x11,MethodTable,0x11,HashStrategy}},
                {runtime, "GetMethodTable", 0x93, 0, {0,1,0xf,0x11,MethodTable,0x1c}, {}, Op::Query},
                {runtime, "GetRawData", 0x93, 0, {0,1,0x10,5,0x1c}, {}, Op::Query},
                {"System.ValueType", "CanCompareBitsOrUseFastGetHashCode", 0x91, 0,
                 {0,1,2,0xf,0x11,MethodTable}, {}, Op::Query},
                {"System.Runtime.CompilerServices.MethodTable", "GetNumInstanceFieldBytes", 0x86, 0x1000,
                 {0x20,0,9}, {}, Op::Query},
                {"System.HashCode", "Add", 0x86, 0, {0x30,1,1,1,0x1e,0}, {7,1,0x1e,0}},
                {"System.HashCode", "Add", 0x81, 0, {0x20,1,1,8}, {7,4,9,9,9,9}},
                {"System.HashCode", "AddBytes", 0x86, 0, {0x20,1,1,0x15,0x11,ByteSpan,1,5},
                 {7,8,0x10,5,0x10,5,0x10,5,9,9,9,9,9}},
                {"System.HashCode", "ToHashCode", 0x86, 0, {0x20,0,8}, {7,3,9,9,9}},
                {"System.HashCode", "Initialize", 0x91, 0x100, {0,4,1,0x10,9,0x10,9,0x10,9,0x10,9}},
                {"System.HashCode", "Round", 0x91, 0x100, {0,2,9,9,9}},
                {"System.HashCode", "MixState", 0x91, 0x100, {0,4,9,9,9,9,9}},
                {marshal, "CreateReadOnlySpan", 0x96, 0x100, {0x10,1,2,0x15,0x11,ByteSpan,1,0x1e,0,0x10,0x1e,0,8}},
                {marshal, "GetReference", 0x96, 0, {0x10,1,1,0x10,0x1e,0,0x15,0x11,ByteSpan,1,0x1e,0}},
                {byte_span, ".ctor", 0x1883, 0x100, {0x20,2,1,0x10,0x13,0,8}},
                {unsafe_type, "AsRef", 0x96, 0x100, {0x10,1,1,0x10,0x1e,0,0x10,0x1e,0}, {}, Op::AsBytes},
                {unsafe_type, "Add", 0x96, 0x100, {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,8}, {}, Op::Advance},
                {unsafe_type, "ReadUnaligned", 0x96, 0x100, {0x10,1,1,0x1e,0,0x10,5}, {}, Op::ReadWord},
                {unsafe_type, "ByteOffset", 0x96, 0x100, {0x10,1,2,0x18,0x10,0x1e,0,0x10,0x1e,0}, {}, Op::Distance},
                {unsafe_type, "Subtract", 0x96, 0x100, {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,0x18}, {}, Op::Retreat},
                {unsafe_type, "IsAddressLessThan", 0x96, 0x100, {0x10,1,2,2,0x10,0x1e,0,0x10,0x1e,0}, {}, Op::Before},
                // The field strategy is checked at bind time and remains unavailable.
                {handle, "Create", 0x93, 0, {0x10,1,1,0x11,ObjectHandle,0x10,0x1e,0}, {}, Op::Unavailable},
                {"System.ValueType", "GetHashCodeStrategy", 0x91, 0,
                 {0,5,0x11,HashStrategy,0xf,0x11,MethodTable,0x11,ObjectHandle,0x10,9,0x10,9,0x10,0xf,0x11,MethodTable},
                 {}, Op::Unavailable},
                {unsafe_type, "AddByteOffset", 0x96, 0x100,
                 {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,0x19}, {}, Op::Unavailable},
                {unsafe_type, "As", 0x96, 0x100, {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, {}, Op::Unavailable},
                {"System.Single", "GetHashCode", 0xc6, 0x100, {0x20,0,8}, {}, Op::Unavailable},
                {"System.Double", "GetHashCode", 0xc6, 0x100, {0x20,0,8}, {}, Op::Unavailable},
                {runtime, "Box", 0x93, 0, {0,2,0x1c,0xf,0x11,MethodTable,0x10,5}, {}, Op::Unavailable},
            };
            for (const auto& s : declarations()) {
                const std::string_view owner = s.owner, name = s.name;
                if ((owner == "System.HashCode" && name != "Combine") ||
                    (owner == "System.Object" && name == "GetHashCode") ||
                    owner == "System.InvalidOperationException" || owner == "System.OutOfMemoryException" ||
                    (owner == byte_span && name == "get_Length") || owner == "System.IntPtr" ||
                    owner == "System.Int64" || owner == "System.Numerics.BitOperations" ||
                    owner == "Interop" || owner == "Interop+BCrypt") items.push_back(s);
            }
            return items;
        }();
        return entries;
    }

    const Code& lookup(std::string_view owner, std::string_view name, const Pattern& signature) const {
        const Code* found = nullptr;
        for (const auto& item : methods) {
            const auto& s = *item.second.spec;
            if (name != s.name || owner != s.owner || s.signature != signature) continue;
            require(!found, "duplicate method cache target");
            found = &item.second;
        }
        require(found, "missing method cache target");
        return *found;
    }

    static void entropy_import(const Binding& b, const Method& method) {
        const auto& t = b.core.tables;
        require(!method.rva && !method.il_size, "invalid hash seed import body");
        bool found = false;
        for (uint32_t row = 1; row <= t.count(28); ++row) {
            if (t.get(28, row, 1) != (((method.token & mask) << 1) | 1u)) continue;
            const auto module = t.get(28, row, 3);
            require(!found && module && module <= t.count(26) && t.get(28, row, 0) == 0x101 &&
                    t.string(t.get(28, row, 2)) == "BCryptGenRandom" &&
                    t.string(t.get(26, module, 0)) == "BCrypt.dll", "invalid hash seed platform binding");
            found = true;
        }
        require(found, "missing hash seed platform binding");
    }

    // MemberRefs are permitted only on the two concrete specializations
    // above, or on their exact open self references in the implementation.
    static uint32_t resolve_member(const Binding& b, const Method& caller, uint32_t token, bool field) {
        const auto& t = b.core.tables;
        const auto rid = token & mask;
        require((token >> 24) == 10 && rid && rid <= t.count(10), "invalid method cache MemberRef");
        const auto parent = t.get(10, rid, 0);
        require((parent & 7u) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27), "invalid cache TypeSpec");
        const auto blob = t.blob(t.get(27, parent >> 3, 0));
        const auto table = names[CerTable - MethodTable];
        const auto storage = names[CerStorage - MethodTable];
        const char* owner = nullptr;
        if (caller.type == runtime_cache && b.matches(blob,
            {0x15,0x11,CerTable,2,0x12,RuntimeMethodInfoType,0x12,RuntimeMethodInfoType})) owner = table;
        if (caller.type == table || caller.type == storage) {
            if (b.matches(blob, {0x15,0x11,CerTable,2,0x13,0,0x13,1})) owner = table;
            if (b.matches(blob, {0x15,0x12,CerStorage,2,0x13,0,0x13,1})) owner = storage;
        }
        if ((caller.type == "System.Collections.HashHelpers" && b.matches(blob, {0x15,0x11,ByteSpan,1,8})) ||
            (caller.type == "System.HashCode" && b.matches(blob, {0x15,0x11,ByteSpan,1,5})) ||
            (caller.type == marshal && b.matches(blob, {0x15,0x11,ByteSpan,1,0x1e,0})) ||
            (caller.type == byte_span && b.matches(blob, {0x15,0x11,ByteSpan,1,0x13,0}))) owner = byte_span;
        require(owner, "unsupported method cache specialization");
        const auto id = b.type(owner) & mask;
        const auto name = t.string(t.get(10, rid, 1));
        const auto signature = t.blob(t.get(10, rid, 2));
        const auto kind = field ? 4u : 6u;
        const auto column = field ? 4u : 5u;
        const auto end = id == t.count(2) ? t.count(kind) + 1 : t.get(2, id + 1, column);
        uint32_t result = 0;
        for (auto i = t.get(2, id, column); i < end; ++i) {
            if (t.string(t.get(kind, i, field ? 1 : 3)) != name) continue;
            const auto definition = t.blob(t.get(kind, i, field ? 2 : 4));
            const auto* bytes = b.core.image.bytes.data();
            if (signature.size != definition.size ||
                !std::equal(bytes + signature.offset, bytes + signature.offset + signature.size,
                            bytes + definition.offset)) continue;
            require(!result, "ambiguous method cache member");
            result = (kind << 24) | i;
        }
        require(result, "missing method cache member");
        return result;
    }

    static Field resolve_field(const Binding& b, const Method& caller, const Instruction& ins) {
        struct Contract {
            const char* owner;
            const char* name;
            uint32_t flags;
            Pattern signature;
            Field field;
        };
        static const std::vector<Contract> fields{
            {runtime_type, "m_handle", 3, {6,0x18}, Field::NativeHandle},
            {runtime_cache, "s_methodInstantiations", 0x11,
             {6,0x15,0x11,CerTable,2,0x12,RuntimeMethodInfoType,0x12,RuntimeMethodInfoType}, Field::StaticTable},
            {runtime_cache, "s_methodInstantiationsLock", 0x11, {6,0x1c}, Field::Lock},
            {"System.HashCode", "s_seed", 0x31, {6,9}, Field::Seed},
            {"System.HashCode", "_v1", 1, {6,9}, Field::V1},
            {"System.HashCode", "_v2", 1, {6,9}, Field::V2},
            {"System.HashCode", "_v3", 1, {6,9}, Field::V3},
            {"System.HashCode", "_v4", 1, {6,9}, Field::V4},
            {"System.HashCode", "_queue1", 1, {6,9}, Field::Queue1},
            {"System.HashCode", "_queue2", 1, {6,9}, Field::Queue2},
            {"System.HashCode", "_queue3", 1, {6,9}, Field::Queue3},
            {"System.HashCode", "_length", 1, {6,9}, Field::HashLength},
            {"System.IntPtr", "Zero", 0x36, {6,0x18}, Field::Zero},
            {names[VolatileObject - MethodTable], "Value", 6, {6,0x1f,IsVolatile,0x1c}, Field::VolatileValue},
            {names[LoaderAllocator - MethodTable], "m_methodInstantiations", 3,
             {6,0x15,0x11,CerTable,2,0x12,RuntimeMethodInfoType,0x12,RuntimeMethodInfoType}, Field::LocalTable},
            {runtime_method, "m_handle", 0x21, {6,0x18}, Field::Method},
            {runtime_method, "m_reflectedTypeCache", 0x21, {6,0x12,CacheClass}, Field::Cache},
            {runtime_method, "m_bindingFlags", 0x21, {6,0x11,BindFlags}, Field::Flags},
            {runtime_method, "m_methodAttributes", 0x21, {6,0x11,MethodFlags}, Field::Attributes},
            {runtime_method, "m_declaringType", 0x21, {6,0x12,RuntimeClass}, Field::Declaring},
            {runtime_method, "m_keepalive", 0x21, {6,0x1c}, Field::KeepAlive},
            {names[CerTable - MethodTable], "m_Table", 1, {6,0x15,0x12,CerStorage,2,0x13,0,0x13,1}, Field::Table},
            {names[CerStorage - MethodTable], "m_keys", 3, {6,0x1d,0x13,0}, Field::Keys},
            {names[CerStorage - MethodTable], "m_values", 3, {6,0x1d,0x13,1}, Field::Values},
            {names[CerStorage - MethodTable], "m_count", 3, {6,8}, Field::Count},
            {byte_span, "_reference", 0x23, {6,0x10,0x13,0}, Field::Data},
            {byte_span, "_length", 0x21, {6,8}, Field::Length}
        };
        const auto token = ins.operand >> 24 == 10 ? resolve_member(b, caller, ins.operand, true) : ins.operand;
        const auto row = token & mask;
        const auto& t = b.core.tables;
        require(token >> 24 == 4 && row && row <= t.count(4), "invalid method cache field");
        for (const auto& field : fields) {
            if (b.core.owners.at(token) != b.type(field.owner) || t.string(t.get(4, row, 1)) != field.name) continue;
            require(t.get(4, row, 0) == field.flags && b.matches(t.blob(t.get(4, row, 2)), field.signature) &&
                    ((field.flags & 0x10u) != 0) == (ins.op >= 0x7e) &&
                    ins.is_volatile == (field.field == Field::VolatileValue), "invalid method cache field signature");
            return field.field;
        }
        throw metadata::ParseError{5, 0, "unsupported method cache field"};
    }

    static bool application(const Binding& b, const Method& source, const Spec& target, metadata::FileRange spec) {
        const std::string_view owner = target.owner;
        const std::string_view name = target.name;
        if (source.type == "System.ValueType" && source.name == "GetHashCode") {
            if (owner == "System.HashCode" && name == "Add")
                return b.matches(spec, {10,1,0x18}) || b.matches(spec, {10,1,8});
            if (owner == marshal && name == "CreateReadOnlySpan") return b.matches(spec, {10,1,5});
            if (owner == handle && name == "Create") return b.matches(spec, {10,1,0x1c});
            if (owner == unsafe_type && name == "AddByteOffset") return b.matches(spec, {10,1,5});
            if (owner == unsafe_type && name == "As") return b.matches(spec, {10,2,5,0x1c}) ||
                b.matches(spec, {10,2,5,0xc}) || b.matches(spec, {10,2,5,0xd});
            return false;
        }
        if (source.type == "System.HashCode" && source.name == "AddBytes") {
            if (owner == marshal && name == "GetReference") return b.matches(spec, {10,1,5});
            if (owner != unsafe_type) return false;
            if (name == "ReadUnaligned") return b.matches(spec, {10,1,8}) || b.matches(spec, {10,1,9});
            return (name == "Add" || name == "Subtract" || name == "ByteOffset" || name == "IsAddressLessThan") &&
                   b.matches(spec, {10,1,5});
        }
        if (source.type == marshal && source.name == "CreateReadOnlySpan")
            return owner == unsafe_type && name == "AsRef" && b.matches(spec, {10,1,0x1e,0});
        if (owner == "System.Runtime.CompilerServices.RuntimeHelpers" && name == "CreateSpan")
            return source.type == "System.Collections.HashHelpers" && source.name == "get_Primes" &&
                   b.matches(spec, {10,1,8});
        if (owner == "System.HashCode" && name == "Combine")
            return source.type == runtime_method && source.name == "GetHashCode" && b.matches(spec, {10,2,8,8});
        if (owner == unsafe_type) {
            if (name == "Add") return source.type == byte_span && b.matches(spec, {10,1,0x13,0});
            if (name == "IsNullRef") return source.type == "System.Threading.Interlocked" &&
                                           b.matches(spec, {10,1,0x1c});
            return source.type == "System.Threading.Volatile" &&
                   (target.signature[1] == 1 ? b.matches(spec, {10,1,0x1e,0}) :
                                               b.matches(spec, {10,2,0x1e,0,0x11,VolatileObject}));
        }
        if (owner == "System.Threading.Volatile") {
            const bool read = name == "Read";
            const bool key = source.type == names[(read ? CerTable : CerStorage) - MethodTable] &&
                             source.name == (read ? "get_Item" : "Insert") && b.matches(spec, {10,1,0x13,0});
            return key || (source.type == names[CerTable - MethodTable] &&
                           source.name == (read ? "get_Item" : "Rehash") &&
                           b.matches(spec, {10,1,0x15,0x12,CerStorage,2,0x13,0,0x13,1}));
        }
        return false;
    }

    const Code& resolve_call(const Binding& b, const Method& source, const Instruction& ins) const {
        const auto& t = b.core.tables;
        auto target = ins.operand;
        metadata::FileRange spec{};
        if (target >> 24 == 43) {
            const auto row = target & mask;
            require(row && row <= t.count(43) && !(t.get(43, row, 0) & 1u), "invalid cache MethodSpec");
            spec = t.blob(t.get(43, row, 1));
            target = 0x06000000u | (t.get(43, row, 0) >> 1);
        } else if (target >> 24 == 10) target = resolve_member(b, source, target, false);
        const auto found = methods.find(target);
        require(found != methods.end(), "unbound method cache dependency");
        const auto& body = found->second;
        const auto& s = *body.spec;
        require((s.signature[0] & 0x10) ? (spec.size && application(b, source, s, spec)) : !spec.size,
                "invalid cache method arguments");
        require((ins.op != 0x73 || body.fn.method->name == ".ctor") &&
                (ins.op != 0x6f || (s.signature[0] & 0x20)), "invalid method cache call");
        if (s.action == Op::Virtual) {
            require(ins.op == 0x6f, "invalid method cache virtual slot");
            if (value_hash && source.type == "System.ValueType" && !ins.constraint) return body;
            if (source.type == "System.HashCode") {
                if (value_hash && source.name == "Add") {
                    require(body.fn.method->name == "GetHashCode" &&
                            DiagnosticProgram::type_spec(b, ins.constraint, {0x1e,0}), "invalid hash value slot");
                    return lookup("System.IntPtr", "GetHashCode", {0x20,0,8});
                }
                require(source.name == "Combine" && body.fn.method->name == "GetHashCode" &&
                        (DiagnosticProgram::type_spec(b, ins.constraint, {0x1e,0}) ||
                         DiagnosticProgram::type_spec(b, ins.constraint, {0x1e,1})), "invalid constrained hash slot");
                return lookup("System.Int32", "GetHashCode", {0x20,0,8});
            }
            require(!ins.constraint && (source.type == names[CerTable - MethodTable] ||
                    source.type == method_info), "invalid method cache receiver");
            return lookup(runtime_method, s.name, s.signature);
        }
        require(!ins.constraint, "unexpected constrained cache target");
        return body;
    }

    void verify(const Code& body) const {
        const auto& fn = body.fn;
        std::vector<uint32_t> heights(fn.code.size(), UINT32_MAX);
        std::vector<uint32_t> work;
        const auto reach = [&](uint32_t pc, uint32_t depth) {
            require(pc < fn.code.size() && depth <= fn.method->max_stack, "invalid cache IL stack");
            if (heights[pc] == UINT32_MAX) {
                heights[pc] = depth;
                work.push_back(pc);
            } else require(heights[pc] == depth, "incompatible cache IL stack");
        };
        reach(0, 0);
        for (const auto& h : fn.handlers) reach(h.handler, 0);
        while (!work.empty()) {
            const auto pc = work.back();
            work.pop_back();
            const auto& ins = fn.code[pc];
            const auto& site = body.sites.at(pc);
            auto depth = heights[pc];
            if (!value_hash)
                require(ins.op != 0x25 && ins.op != 0x36 && ins.op != 0x38 && ins.op != 0x3a && ins.op != 0x3f &&
                        ins.op != 0x50 && ins.op != 0x54 && ins.op != 0x5e && ins.op != 0xd3,
                        "unsupported method cache instruction");
            const auto consume = [&](uint32_t n) {
                require(n <= depth, "empty cache IL stack");
                depth -= n;
            };
            switch (ins.op) {
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x0f: case 0x10:
                require(ins.operand < body.count, "invalid cache argument");
                if (ins.op == 0x10) consume(1);
                else ++depth;
                break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0x12:
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13:
                require(ins.operand < fn.method->local_count, "invalid cache local");
                if ((ins.op >= 0x0a && ins.op <= 0x0d) || ins.op == 0x13) consume(1);
                else ++depth;
                break;
            case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c:
            case 0x1d: case 0x1e: case 0x1f: case 0x20: case 0x7e: case 0x7f: case 0xd0: ++depth; break;
            case 0x26: case 0x80: case 0xfe15: consume(1); break;
            case 0x28: case 0x6f: case 0x73:
                require(site.child && (ins.op != 0x73 || site.child->count), "invalid cache IL call");
                consume(site.child->count - (ins.op == 0x73));
                if (ins.op == 0x73 || site.child->returns) ++depth;
                break;
            case 0x2a:
                require(depth == (body.returns ? 1u : 0u), "invalid cache return");
                continue;
            case 0x2b: case 0x38: reach(ins.target, depth); continue;
            case 0x25: consume(1); depth += 2; break;
            case 0x45:
                require(value_hash, "invalid cache switch");
                consume(1);
                for (auto target : ins.targets) reach(target, depth);
                break;
            case 0x3a:
            case 0x2c: case 0x2d: consume(1); reach(ins.target, depth); break;
            case 0x36: case 0x3f:
            case 0x2f: case 0x32: case 0x33: case 0x37: consume(2); reach(ins.target, depth); break;
            case 0x50: case 0xd3:
            case 0x47: case 0x4a: case 0x4c: case 0x4d: case 0x66: case 0x69: case 0x6a: case 0x71:
            case 0x75: case 0x7b: case 0x7c: case 0x8c: case 0x8d: case 0x8e: case 0xe0:
                consume(1); ++depth; break;
            case 0x52: case 0x54: case 0x7d: consume(2); break;
            case 0x5e:
            case 0x58: case 0x59: case 0x5a: case 0x5d: case 0x5f: case 0x60: case 0x61: case 0x62: case 0x63:
            case 0x64: case 0x8f: case 0xa3: case 0xfe01: consume(2); ++depth; break;
            case 0xa4: consume(3); break;
            case 0x7a: consume(1); continue;
            case 0xdc:
                require(!depth && fn.handlers.size() == 1 && pc + 1 == fn.handlers.front().handler_end,
                        "invalid method cache endfinally");
                continue;
            case 0xde:
                require(!depth && fn.handlers.size() == 1 && fn.handlers.front().begin <= pc &&
                        pc < fn.handlers.front().end && ins.target >= fn.handlers.front().handler_end,
                        "invalid method cache leave");
                reach(ins.target, 0);
                continue;
            default: throw metadata::ParseError{5, 0, "unsupported method cache instruction"};
            }
            reach(pc + 1, depth);
        }
        require(std::find(heights.begin(), heights.end(), UINT32_MAX) == heights.end(), "unreachable cache IL");
    }

    void link(Binding& b, Code& body) {
        const auto& method = *body.fn.method;
        for (const auto& ins : body.fn.code) {
            Site site;
            require(!ins.tail && !ins.alignment && (!ins.constraint || ins.op == 0x6f) &&
                    (!ins.read_only || ins.op == 0x8f) && (!ins.is_volatile || ins.op == 0x7b || ins.op == 0x7d),
                    "invalid method cache prefix");
            switch (ins.op) {
            case 0x28: case 0x6f: case 0x73:
                site.child = &resolve_call(b, method, ins);
                break;
            case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f: case 0x80:
                site.field = resolve_field(b, method, ins);
                break;
            case 0x75:
                require((method.type == runtime_method && ins.operand == b.type(runtime_method)) ||
                        (method.type == names[CerTable - MethodTable] && ins.operand == b.type("System.String")),
                        "invalid cache type test");
                site.literal = ins.operand == b.type(runtime_method) ? 1u : 0u;
                break;
            case 0x8c: case 0x71: case 0xfe15: case 0x8f: case 0x8d: case 0xa3: case 0xa4: {
                if (value_hash && method.type == "System.ValueType") {
                    require(ins.op == 0xfe15 && ins.operand == b.type("System.HashCode"), "invalid hash state");
                    site.literal = ins.operand;
                    break;
                }
                const bool mvar = method.type == "System.HashCode" || method.type == "System.Threading.Volatile";
                require(mvar || method.type == names[CerTable - MethodTable] ||
                        method.type == names[CerStorage - MethodTable], "invalid cache variable scope");
                const auto kind = mvar ? 0x1eu : 0x13u;
                if (DiagnosticProgram::type_spec(b, ins.operand, {kind,0})) site.literal = 0;
                else {
                    require(method.type != "System.Threading.Volatile" &&
                            DiagnosticProgram::type_spec(b, ins.operand, {kind,1}), "invalid cache variable");
                    site.literal = 1;
                }
                break;
            }
            case 0xd0:
                require(method.type == "System.Collections.HashHelpers" && method.name == "get_Primes" &&
                        b.core.owners.at(ins.operand) == b.type("<PrivateImplementationDetails>"),
                        "invalid cache prime data");
                DiagnosticProgram::table(b, ins.operand, primes, 288);
                break;
            default: break;
            }
            body.sites.push_back(site);
        }
        verify(body);
    }

    MethodCacheProgram(Binding& b, bool hash) : value_hash(hash) {
        const auto& t = b.core.tables;
        const auto table = b.type(names[CerTable - MethodTable]);
        const auto storage = b.type(names[CerStorage - MethodTable]);
        const metadata::MethodSignatureReader signatures(b.core.pe, t);
        require(signatures.type_arity(table) == 2 && signatures.type_arity(storage) == 2 &&
                b.core.classes.at(storage).enclosing == table && b.core.classes.at(storage).sealed &&
                b.core.classes.at(b.type(runtime_method)).sealed, "invalid cache type hierarchy");
        std::map<std::string_view, std::vector<const Spec*>, std::less<>> candidates;
        const auto& selected = value_hash ? hash_declarations() : declarations();
        for (const auto& spec : selected) candidates[spec.owner].push_back(&spec);
        std::set<const Spec*> bound;
        for (const auto& method : b.core.image.methods) {
            const auto found = candidates.find(method.type);
            if (found == candidates.end()) continue;
            for (const auto* s : found->second) {
                if (method.name != s->name || !b.matches(t.blob(t.get(6, method.token & mask, 4)), s->signature))
                    continue;
                require(bound.insert(s).second && method.flags == s->flags && method.impl_flags == s->impl,
                        "invalid method cache declaration");
                auto& body = methods[method.token];
                body.spec = s;
                body.fn.method = &b.definition(method.token);
                body.fn.origin = &b.core.image;
                body.fn.owner = b.core.owners.at(method.token);
                const auto index = (s->signature.front() & 0x10u) ? 2u : 1u;
                body.count = s->signature.at(index) + ((s->signature.front() & 0x20u) ? 1u : 0u);
                body.returns = s->signature.at(index + 1) != 1;
                require(body.count <= query_arguments && method.parameter_count == s->signature.at(index),
                        "invalid cache argument count");
                if (s->action != Op::IL) {
                    if (s->action == Op::Query) body.query = &b.bind(method.token, 0x28, nullptr, 1);
                    else if (s->action == Op::Entropy) entropy_import(b, method);
                    else if (s->impl == 0x1000) require(!method.rva && !method.il_size, "invalid cache internal call");
                    else if (s->action != Op::Unavailable && s->action != Op::Virtual)
                        require(b.intrinsics.count(method.token), "missing method cache intrinsic");
                    continue;
                }
                const auto header = b.core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                        {t.count(1), t.count(2), t.count(27)});
                const auto guarded = method.type == runtime_cache && method.name == "GetGenericMethodInfo";
                require(header.has_sections == guarded && method.has_sections == guarded &&
                        header.il.offset == method.il_offset && header.il.size == method.il_size &&
                        method.il_size && method.il_size <= (value_hash ? 512u : 256u) &&
                        header.max_stack == method.max_stack &&
                        method.max_stack <= query_stack && header.local_signature == method.local_signature &&
                        method.local_count <= (value_hash ? 9u : 8u) && header.init_locals == method.init_locals,
                        "invalid cache frame");
                if (method.local_signature)
                    require(method.local_signature >> 24 == 17 && s->locals.size() > 1 &&
                            method.local_count == s->locals.at(1) &&
                            b.matches(t.blob(t.get(17, method.local_signature & mask, 0)), s->locals),
                            "invalid method cache locals");
                else require(s->locals.empty() && !method.local_count, "missing cache locals");
                b.total += method.il_size;
                decode(b.core, body.fn);
                if (guarded) {
                    const auto start = (header.il.offset + header.il.size + 3) & ~size_t{3};
                    const auto end = header.body.offset + header.body.size;
                    semantics::Regions regions;
                    require(start < end && end <= b.core.image.bytes.size() &&
                            regions.decode(b.core.image.bytes.data() + start, end - start,
                                           static_cast<uint32_t>(header.il.size)) == semantics::RegionStatus::Ok &&
                            regions.clauses().size() == 1, "invalid method cache protection");
                    const auto& region = regions.clauses().front();
                    require(!region.catches() && !region.fault && region.guarded.end == region.handler.begin,
                            "invalid method cache finally");
                    const auto boundary = [&](uint32_t offset) {
                        const auto& code = body.fn.code;
                        const auto point = std::lower_bound(code.begin(), code.end(), offset,
                            [](const Instruction& ins, uint32_t value) { return ins.il < value; });
                        require(point != code.end() && point->il == offset, "invalid method cache boundary");
                        return static_cast<uint32_t>(point - code.begin());
                    };
                    body.fn.handlers.push_back({boundary(region.guarded.begin), boundary(region.guarded.end),
                        boundary(region.handler.begin), boundary(region.handler.end), 0});
                }
                if (method.type == "System.HashCode" && method.name == ".cctor") initializer = &body;
            }
        }
        require(bound.size() == selected.size() && initializer, "missing cache dependency");
        for (auto& item : methods) if (item.second.spec->action == Op::IL) link(b, item.second);
        require(value_hash || !primes.empty(), "missing cache prime table");
    }
};
