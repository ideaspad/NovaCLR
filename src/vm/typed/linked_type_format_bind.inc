// The failure path needs the actual Int32.ToString and SR.Format graphs.
// This walker has its own char/object span specializations. In particular,
// it must not reuse the byte specialization used by the namespace reader.
struct DiagnosticProgram {
    enum class Op {
        IL, NoIsa, NewString, Allocate, SpanData, As, AsRef, Add, BitCast, ArrayData,
        Equatable, References, Memmove, NoVector, CopyBlock
    };
    enum class Field {
        None, NumberCache, UsingKeys, FirstChar, Length, Array, Chars, Position, Reference, Count
    };
    struct Spec {
        const char* owner;
        const char* name;
        uint16_t flags;
        uint16_t impl;
        Pattern signature;
        Pattern locals{};
        Op action = Op::IL;
    };
    struct Code;
    struct Site {
        const Code* child = nullptr;
        const Body* query = nullptr;
        const Body* runtime_string = nullptr;
        uint32_t literal = 0;
        Field field = Field::None;
        std::u16string text;
    };
    struct Code {
        const Spec* spec = nullptr;
        Function fn;
        std::vector<Site> sites;
        uint32_t count = 0;
        bool returns = false;
    };
    std::map<uint32_t, Code> methods;
    std::vector<uint8_t> digits, logarithms;

    static const std::vector<Spec>& contracts() {
        static const std::vector<Spec> table{
// Diagnostic frame contracts resolve named TypeDefs. No metadata row identifies an implementation.
        {"System.Buffer", "Memmove", 0x93, 0x100, {0x10,1,3,1,0x10,0x1e,0,0x10,0x1e,0,0x19}},
        {"System.Buffers.Text.FormattingHelpers", "CountDigits", 0x96, 0x100, {0,1,8,9}, {7,2,0x15,0x11,ByteSpan,1,
            10,10}},
        {"System.Char", "System.IUtfChar<System.Char>.CastFrom", 0x91, 0x0, {0,1,3,9}},
        {"System.Int16", "System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality",
            0x91, 0x0, {0,2,2,6,6}},
        {"System.Int32", "ToString", 0xc6, 0x0, {0x20,0,0xe}},
        {"System.MemoryExtensions", "TrimEnd", 0x96, 0x0,
            {0,2,0x15,0x11,ByteSpan,1,3,0x15,0x11,ByteSpan,1,3,3}, {7,1,8}},
        {"System.MemoryExtensions", "AsSpan", 0x96, 0x100, {0,1,0x15,0x11,ByteSpan,1,3,0xe}, {7,1,0x15,0x11,ByteSpan,
            1,3}},
        {"System.MemoryExtensions", "AsSpan", 0x96, 0x100, {0,2,0x15,0x11,ByteSpan,1,3,0xe,8}, {7,1,0x15,0x11,
            ByteSpan,1,3}},
        {"System.MemoryExtensions", "IndexOfAny", 0x96, 0x100, {0x10,1,3,8,0x15,0x11,ByteSpan,1,0x1e,0,0x1e,0,0x1e,0}},
        {"System.Number", "<UInt32ToDecStrForKnownSmallNumber>g__CreateAndCacheString|50_0", 0x93, 0x8, {0,1,0xe,9},
            {7,1,0xe}},
        {"System.Number", "GetTwoDigitsBytesRef", 0x91, 0x100, {0,1,0x10,5,2}},
        {"System.Number", "Int32ToDecStr", 0x96, 0x0, {0,1,0xe,8}},
        {"System.Number", "UInt32ToDecChars", 0x93, 0x100, {0x10,1,2,0xf,0x1e,0,0xf,0x1e,0,9}},
        {"System.Number", "UInt32ToDecStr", 0x93, 0x0, {0,1,0xe,9}},
        {"System.Number", "UInt32ToDecStrForKnownSmallNumber", 0x93, 0x0, {0,1,0xe,9}},
        {"System.Number", "UInt32ToDecStr_NoSmallNumberCheck", 0x91, 0x0, {0,1,0xe,9}, {7,2,8,0x45,0x10,3}},
        {"System.Number", "WriteTwoDigits", 0x93, 0x100, {0x10,1,2,1,9,0xf,0x1e,0}},
        {"System.Number", "get_TwoDigitsCharsAsBytes", 0x891, 0x0, {0,0,0x15,0x11,ByteSpan,1,5}},
        {"System.Numerics.BitOperations", "Log2", 0x96, 0x100, {0,1,8,9}},
        {"System.Numerics.BitOperations", "Log2SoftwareFallback", 0x91, 0x0, {0,1,8,9}, {7,1,0x15,0x11,ByteSpan,1,5}},
        {"System.Numerics.BitOperations", "get_Log2DeBruijn", 0x891, 0x0, {0,0,0x15,0x11,ByteSpan,1,5}},
        {"System.PackedSpanHelpers", "get_PackedIndexOfIsSupported", 0x896, 0x0, {0,0,2}},
        {"System.ReadOnlySpan`1", ".ctor", 0x1886, 0x100, {0x20,1,1,0x1d,0x13,0}},
        {"System.ReadOnlySpan`1", ".ctor", 0x1883, 0x100, {0x20,2,1,0x10,0x13,0,8}},
        {"System.ReadOnlySpan`1", ".ctor", 0x1886, 0x100, {0x20,2,1,0xf,1,8}},
        {"System.ReadOnlySpan`1", "CopyTo", 0x86, 0x100, {0x20,1,1,0x15,0x11,FmtSpan,1,0x13,0}},
        {"System.ReadOnlySpan`1", "Slice", 0x86, 0x100, {0x20,2,0x15,0x11,ByteSpan,1,0x13,0,8,8}},
        {"System.ReadOnlySpan`1", "get_Item", 0x886, 0x100, {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8}},
        {"System.ReadOnlySpan`1", "get_Length", 0x886, 0x0, {0x20,0,8}},
        {"System.ReadOnlySpan`1", "op_Implicit", 0x896, 0x0, {0,1,0x15,0x11,ByteSpan,1,0x13,0,0x1d,0x13,0}},
        {"System.Runtime.CompilerServices.RuntimeHelpers", "CreateSpan", 0x96, 0x0, {0x10,1,1,0x15,0x11,ByteSpan,1,
            0x1e,0,0x11,FmtRuntimeFieldHandle}, {}, Op::SpanData},
        {"System.Runtime.CompilerServices.RuntimeHelpers", "IsBitwiseEquatable", 0x93, 0x0, {0x10,1,0,2}, {},
            Op::Equatable},
        {"System.Runtime.CompilerServices.RuntimeHelpers", "IsReferenceOrContainsReferences", 0x96, 0x0, {0x10,1,0,
            2}, {}, Op::References},
        {"System.Runtime.CompilerServices.TypeHandle", "TypeHandleOf", 0x96, 0x100, {0x10,1,0,0x11,NativeType}},
        {"System.Runtime.CompilerServices.Unsafe", "Add", 0x96, 0x100, {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,8}, {},
            Op::Add},
        {"System.Runtime.CompilerServices.Unsafe", "Add", 0x96, 0x100, {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,0x19}, {},
            Op::Add},
        {"System.Runtime.CompilerServices.Unsafe", "Add", 0x96, 0x100, {0x10,1,2,0x10,0x1e,0,0x10,0x1e,0,0x18}, {},
            Op::Add},
        {"System.Runtime.CompilerServices.Unsafe", "As", 0x96, 0x100, {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}, {}, Op::As},
        {"System.Runtime.CompilerServices.Unsafe", "BitCast", 0x96, 0x100, {0x10,2,1,0x1e,1,0x1e,0}, {}, Op::BitCast},
        {"System.Runtime.CompilerServices.Unsafe", "CopyBlockUnaligned", 0x96, 0x100, {0,3,1,0x10,5,0x10,5,9}, {},
            Op::CopyBlock},
        {"System.Runtime.InteropServices.MemoryMarshal", "AsBytes", 0x96, 0x100, {0x10,1,1,0x15,0x11,ByteSpan,1,5,
            0x15,0x11,ByteSpan,1,0x1e,0}},
        {"System.Runtime.InteropServices.MemoryMarshal", "GetArrayDataReference", 0x96, 0x0, {0x10,1,1,0x10,0x1e,0,
            0x1d,0x1e,0}, {}, Op::ArrayData},
        {"System.Runtime.InteropServices.MemoryMarshal", "GetReference", 0x96, 0x0, {0x10,1,1,0x10,0x1e,0,0x15,0x11,
            ByteSpan,1,0x1e,0}},
        {"System.Runtime.Intrinsics.Vector128", "get_IsHardwareAccelerated", 0x896, 0x0, {0,0,2}, {}, Op::NoVector},
        {"System.Runtime.Intrinsics.X86.Lzcnt", "get_IsSupported", 0x896, 0x0, {0,0,2}, {}, Op::NoIsa},
        {"System.Runtime.Intrinsics.X86.Sse2", "get_IsSupported", 0x896, 0x0, {0,0,2}, {}, Op::NoIsa},
        {"System.Runtime.Intrinsics.X86.X86Base", "get_IsSupported", 0x896, 0x0, {0,0,2}, {}, Op::NoIsa},
        {"System.SR", "Format", 0x93, 0x0, {0,2,0xe,0xe,0x1d,0x1c}},
        {"System.SR", "Format", 0x93, 0, {0,2,14,14,0x1c}, {7,1,0x15,0x11,FmtInlineArray2,1,0x1c}},
        {"System.String", "Format", 0x96, 0, {0,2,14,14,0x1c}},
        {"System.SR", "Format", 0x93, 0, {0,3,14,14,0x1c,0x1c}, {7,1,0x15,0x11,FmtInlineArray3,1,0x1c}},
        {"System.String", "Format", 0x96, 0, {0,3,14,14,0x1c,0x1c}, {7,1,0x11,FmtTwoObjects}},
        {"System.TwoObjects", ".ctor", 0x1886, 0, {0x20,2,1,0x1c,0x1c}},
        {"<PrivateImplementationDetails>", "InlineArrayFirstElementRef", 0x93, 0, {0x10,2,1,0x10,0x1e,1,0x10,0x1e,0}},
        {"<PrivateImplementationDetails>", "InlineArrayElementRef", 0x93, 0, {0x10,2,2,0x10,0x1e,1,0x10,0x1e,0,8}},
        {"<PrivateImplementationDetails>", "InlineArrayAsReadOnlySpan", 0x93, 0,
         {0x10,2,2,0x15,0x11,ByteSpan,1,0x1e,1,0x10,0x1e,0,8}},
        {"System.Runtime.InteropServices.MemoryMarshal", "CreateReadOnlySpan", 0x96, 0x100,
         {0x10,1,2,0x15,0x11,ByteSpan,1,0x1e,0,0x10,0x1e,0,8}},
        {"System.Runtime.InteropServices.MemoryMarshal", "GetReference", 0x96, 0,
         {0x10,1,1,0x10,0x1e,0,0x15,0x11,FmtSpan,1,0x1e,0}},
        {"System.Int32", "TryFormat", 0x1e6, 0,
         {0x20,4,2,0x15,0x11,FmtSpan,1,3,0x10,8,0x15,0x11,ByteSpan,1,3,0x12,FmtIFormatProvider}},
        {"System.Number", "TryFormatInt32", 0x96, 0x100,
         {0x10,1,6,2,8,8,0x15,0x11,ByteSpan,1,3,0x12,FmtIFormatProvider,0x15,0x11,FmtSpan,1,0x1e,0,0x10,8}},
        {"System.Number", "TryUInt32ToDecStr", 0x93, 0,
         {0x10,1,3,2,9,0x15,0x11,FmtSpan,1,0x1e,0,0x10,8}, {7,2,8,0x45,0x10,0x1e,0}},
        {byte_span, ".ctor", 0x1886, 0x100, {0x20,1,1,0x10,0x13,0}},
        {unsafe_type, "AsRef", 0x96, 0x100, {0x10,1,1,0x10,0x1e,0,0x10,0x1e,0}, {}, Op::AsRef},
        {"System.SR", "UsingResourceKeys", 0x93, 0x0, {0,0,2}},
        {"System.SpanHelpers+DontNegate`1", "NegateIfNeeded", 0x96, 0x0, {0,1,2,2}},
        {"System.SpanHelpers", "IndexOfAnyValueType", 0x91, 0x100, {0x10,2,4,8,0x10,0x1e,0,0x1e,0,0x1e,0,8}, {7,3,3,
            3,3}},
        {"System.SpanHelpers", "IndexOfAnyValueType", 0x93, 0x100, {0x10,1,4,8,0x10,0x1e,0,0x1e,0,0x1e,0,8}},
        {"System.SpanHelpers", "Memmove", 0x93, 0x0, {0,3,1,0x10,5,0x10,5,0x19}, {}, Op::Memmove},
        {"System.SpanHelpers", "NonPackedIndexOfAnyValueType", 0x93, 0x0, {0x10,2,4,8,0x10,0x1e,0,0x1e,0,0x1e,0,8},
            {7,0x16,0x19,0x1e,0,0x10,0x1e,0,0x10,0x1e,0,0x15,0x11,Vector512Type,1,0x1e,0,0x15,0x11,Vector512Type,1,
            0x1e,0,0x15,0x11,Vector512Type,1,0x1e,0,0x15,0x11,Vector512Type,1,0x1e,0,0x10,0x1e,0,0x10,0x1e,0,0x15,
            0x11,Vector256Type,1,0x1e,0,0x15,0x11,Vector256Type,1,0x1e,0,0x15,0x11,Vector256Type,1,0x1e,0,0x15,0x11,
            Vector256Type,1,0x1e,0,0x10,0x1e,0,0x10,0x1e,0,0x15,0x11,Vector128Type,1,0x1e,0,0x15,0x11,Vector128Type,
            1,0x1e,0,0x15,0x11,Vector128Type,1,0x1e,0,0x15,0x11,Vector128Type,1,0x1e,0,0x10,0x1e,0,0x10,0x1e,0}},
        {"System.Span`1", ".ctor", 0x1886, 0x100, {0x20,2,1,0xf,1,8}},
        {"System.Span`1", ".ctor", 0x1883, 0x100, {0x20,2,1,0x10,0x13,0,8}},
        {"System.Span`1", "Slice", 0x86, 0x100, {0x20,2,0x15,0x11,FmtSpan,1,0x13,0,8,8}},
        {"System.Span`1", "Slice", 0x86, 0x100, {0x20,1,0x15,0x11,FmtSpan,1,0x13,0,8}},
        {"System.Span`1", "ToString", 0xc6, 0x0, {0x20,0,0xe}, {7,1,0x11,FmtDefaultInterpolatedStringHandler}},
        {"System.Span`1", "get_Item", 0x886, 0x100, {0x20,1,0x10,0x13,0,8}},
        {"System.Span`1", "get_Length", 0x886, 0x0, {0x20,0,8}},
        {"System.String", ".ctor", 0x1886, 0x1000, {0x20,1,1,0x15,0x11,ByteSpan,1,3}, {}, Op::NewString},
        {"System.String", "CopyTo", 0x86, 0x100, {0x20,1,1,0x15,0x11,FmtSpan,1,3}},
        {"System.String", "FastAllocateString", 0x93, 0x0, {0,1,0xe,0x18}, {7,1,0x11,NativeType}},
        {"System.String", "FastAllocateString", 0x93, 0x1000, {0,2,0xe,0xf,0x11,MethodTable,0x18}, {}, Op::Allocate},
        {"System.String", "Format", 0x96, 0x0, {0,2,0xe,0xe,0x1d,0x1c}},
        {"System.String", "FormatHelper", 0x91, 0x0, {0,3,0xe,0x12,FmtIFormatProvider,0xe,0x15,0x11,ByteSpan,1,0x1c},
            {7,2,0x11,FmtValueStringBuilder,0x15,0x11,FmtSpan,1,3}},
        {"System.String", "GetPinnableReference", 0x86, 0x0, {0x20,0,0x1f,FmtInAttribute,0x10,3}},
        {"System.String", "GetRawStringData", 0x83, 0x0, {0x20,0,0x10,3}},
        {"System.String", "ToString", 0xc6, 0x0, {0x20,0,0xe}},
        {"System.String", "get_Chars", 0x886, 0x0, {0x20,1,3,8}},
        {"System.Text.ValueStringBuilder", ".ctor", 0x1886, 0x0, {0x20,1,1,0x15,0x11,FmtSpan,1,3}},
        {"System.Text.ValueStringBuilder", "<AppendFormatHelper>g__MoveNext|0_0", 0x93, 0x100, {0,2,3,0xe,0x10,8}},
        {"System.Text.ValueStringBuilder", "Append", 0x86, 0x100, {0x20,1,1,0xe}, {7,1,8}},
        {"System.Text.ValueStringBuilder", "Append", 0x86, 0x100, {0x20,1,1,3},
            {7,2,8,0x15,0x11,FmtSpan,1,3}},
        {"System.Text.ValueStringBuilder", "Append", 0x86, 0x0, {0x20,1,1,0x15,0x11,ByteSpan,1,3}},
        {"System.Text.ValueStringBuilder", "AppendFormatHelper", 0x83, 0x0, {0x20,3,1,0x12,FmtIFormatProvider,0xe,
            0x15,0x11,ByteSpan,1,0x1c}, {7,0x11,0x12,FmtICustomFormatter,8,3,8,2,0x15,0x11,ByteSpan,1,3,8,0xe,0xe,
            0x1c,0x15,0x11,ByteSpan,1,3,8,3,8,0x12,FmtISpanFormattable,8,0x12,FmtIFormattable}},
        {"System.Text.ValueStringBuilder", "AppendSlow", 0x81, 0x0, {0x20,1,1,0xe}, {7,1,8}},
        {"System.Text.ValueStringBuilder", "Dispose", 0x86, 0x100, {0x20,0,1}, {7,1,0x1d,3}},
        {"System.Text.ValueStringBuilder", "EnsureCapacity", 0x86, 0x0, {0x20,1,1,8}},
        {"System.Text.ValueStringBuilder", "ToString", 0xc6, 0x0, {0x20,0,0xe}, {7,1,0x15,0x11,FmtSpan,1,3}},
        {"System.UInt32", "Log2", 0x96, 0x0, {0,1,9,9}},
        };
        return table;
    }

    static bool application(const Binding& b, const Method& m, const Method& target, metadata::FileRange blob) {
        struct Instance {
            const char* owner;
            const char* caller;
            const char* type;
            const char* method;
            Pattern arguments;
        };
        static const std::vector<Instance> list{
        {"System.Buffer", "Memmove", "System.Runtime.CompilerServices.RuntimeHelpers",
            "IsReferenceOrContainsReferences", {10,1,0x1e,0}},
        {byte_span, ".ctor", unsafe_type, "AsRef", {10,1,0x13,0}},
        {"System.TwoObjects", ".ctor", "<PrivateImplementationDetails>", "InlineArrayFirstElementRef",
         {10,2,0x11,FmtTwoObjects,0x1c}},
        {"System.TwoObjects", ".ctor", "<PrivateImplementationDetails>", "InlineArrayElementRef",
         {10,2,0x11,FmtTwoObjects,0x1c}},
        {"System.String", "Format", "<PrivateImplementationDetails>", "InlineArrayAsReadOnlySpan",
         {10,2,0x11,FmtTwoObjects,0x1c}},
        {"<PrivateImplementationDetails>", "InlineArrayFirstElementRef", unsafe_type, "As", {10,2,0x1e,0,0x1e,1}},
        {"<PrivateImplementationDetails>", "InlineArrayElementRef", unsafe_type, "As", {10,2,0x1e,0,0x1e,1}},
        {"<PrivateImplementationDetails>", "InlineArrayElementRef", unsafe_type, "Add", {10,1,0x1e,1}},
        {"<PrivateImplementationDetails>", "InlineArrayAsReadOnlySpan", unsafe_type, "AsRef", {10,1,0x1e,0}},
        {"<PrivateImplementationDetails>", "InlineArrayAsReadOnlySpan", unsafe_type, "As", {10,2,0x1e,0,0x1e,1}},
        {"<PrivateImplementationDetails>", "InlineArrayAsReadOnlySpan", "System.Runtime.InteropServices.MemoryMarshal",
         "CreateReadOnlySpan", {10,1,0x1e,1}},
        {"System.Runtime.InteropServices.MemoryMarshal", "CreateReadOnlySpan", unsafe_type, "AsRef", {10,1,0x1e,0}},
        {"System.Int32", "TryFormat", "System.Number", "TryFormatInt32", {10,1,3}},
        {"System.Number", "TryFormatInt32", "System.Number", "TryUInt32ToDecStr", {10,1,0x1e,0}},
        {"System.Number", "TryUInt32ToDecStr", "System.Runtime.InteropServices.MemoryMarshal",
         "GetReference", {10,1,0x1e,0}},
        {"System.Number", "TryUInt32ToDecStr", "System.Number", "UInt32ToDecChars", {10,1,0x1e,0}},
        {"System.Buffer", "Memmove", "System.Runtime.CompilerServices.Unsafe", "As", {10,2,0x1e,0,5}},
        {"System.Buffers.Text.FormattingHelpers", "CountDigits", "System.Runtime.CompilerServices.RuntimeHelpers",
            "CreateSpan", {10,1,10}},
        {"System.MemoryExtensions", "AsSpan", "System.Runtime.CompilerServices.Unsafe", "Add", {10,1,3}},
        {"System.MemoryExtensions", "IndexOfAny", "System.Runtime.CompilerServices.RuntimeHelpers",
            "IsBitwiseEquatable", {10,1,0x1e,0}},
        {"System.MemoryExtensions", "IndexOfAny", "System.Runtime.CompilerServices.Unsafe", "As", {10,2,0x1e,0,6}},
        {"System.MemoryExtensions", "IndexOfAny", "System.Runtime.CompilerServices.Unsafe", "BitCast", {10,2,0x1e,0,6}},
        {"System.MemoryExtensions", "IndexOfAny", "System.Runtime.InteropServices.MemoryMarshal", "GetReference",
            {10,1,0x1e,0}},
        {"System.MemoryExtensions", "IndexOfAny", "System.SpanHelpers", "IndexOfAnyValueType", {10,1,6}},
        {"System.Number", "GetTwoDigitsBytesRef", "System.Runtime.InteropServices.MemoryMarshal", "GetReference",
            {10,1,5}},
        {"System.Number", "UInt32ToDecChars", "System.Number", "WriteTwoDigits", {10,1,0x1e,0}},
        {"System.Number", "UInt32ToDecStr_NoSmallNumberCheck", "System.Number", "UInt32ToDecChars", {10,1,3}},
        {"System.Number", "WriteTwoDigits", "System.Runtime.CompilerServices.Unsafe", "Add", {10,1,5}},
        {"System.Number", "get_TwoDigitsCharsAsBytes", "System.Runtime.InteropServices.MemoryMarshal", "AsBytes",
            {10,1,3}},
        {"System.ReadOnlySpan`1", ".ctor", "System.Runtime.CompilerServices.RuntimeHelpers",
            "IsReferenceOrContainsReferences", {10,1,0x13,0}},
        {"System.ReadOnlySpan`1", ".ctor", "System.Runtime.InteropServices.MemoryMarshal", "GetArrayDataReference",
            {10,1,0x13,0}},
        {"System.ReadOnlySpan`1", "CopyTo", "System.Buffer", "Memmove", {10,1,0x13,0}},
        {"System.ReadOnlySpan`1", "Slice", "System.Runtime.CompilerServices.Unsafe", "Add", {10,1,0x13,0}},
        {"System.ReadOnlySpan`1", "get_Item", "System.Runtime.CompilerServices.Unsafe", "Add", {10,1,0x13,0}},
        {"System.Runtime.InteropServices.MemoryMarshal", "AsBytes", "System.Runtime.CompilerServices.RuntimeHelpers",
            "IsReferenceOrContainsReferences", {10,1,0x1e,0}},
        {"System.Runtime.InteropServices.MemoryMarshal", "AsBytes", "System.Runtime.CompilerServices.Unsafe", "As",
            {10,2,0x1e,0,5}},
        {"System.Runtime.InteropServices.MemoryMarshal", "AsBytes", "System.Runtime.InteropServices.MemoryMarshal",
            "GetReference", {10,1,0x1e,0}},
        {"System.SpanHelpers", "IndexOfAnyValueType", "System.SpanHelpers", "IndexOfAnyValueType", {10,2,0x1e,0,0x15,
            0x11,FmtSpanHelpersDontNegate,1,0x1e,0}},
        {"System.SpanHelpers", "IndexOfAnyValueType", "System.SpanHelpers", "NonPackedIndexOfAnyValueType", {10,2,
            0x1e,0,0x1e,1}},
        {"System.SpanHelpers", "NonPackedIndexOfAnyValueType", "System.Runtime.CompilerServices.Unsafe", "Add", {10,
            1,0x1e,0}},
        {"System.Span`1", ".ctor", "System.Runtime.CompilerServices.RuntimeHelpers",
            "IsReferenceOrContainsReferences", {10,1,0x13,0}},
        {"System.Span`1", "Slice", "System.Runtime.CompilerServices.Unsafe", "Add", {10,1,0x13,0}},
        {"System.Span`1", "ToString", "System.Runtime.CompilerServices.Unsafe", "As", {10,2,0x13,0,3}},
        {"System.Span`1", "get_Item", "System.Runtime.CompilerServices.Unsafe", "Add", {10,1,0x13,0}},
        {"System.String", "CopyTo", "System.Buffer", "Memmove", {10,1,3}},
        {"System.String", "FastAllocateString", "System.Runtime.CompilerServices.TypeHandle", "TypeHandleOf", {10,1,
            0xe}},
        {"System.String", "get_Chars", "System.Runtime.CompilerServices.Unsafe", "Add", {10,1,3}},
        {"System.Text.ValueStringBuilder", "AppendFormatHelper", "System.MemoryExtensions", "IndexOfAny", {10,1,3}},
        };
        for (const auto& item : list) {
            if (m.type == item.owner && m.name == item.caller &&
                target.type == item.type && target.name == item.method && b.matches(blob, item.arguments))
                return true;
        }
        return false;
    }

    const Code* find(std::string_view owner, std::string_view name, const Pattern& sig) const {
        for (const auto& item : methods) {
            const auto& def = *item.second.spec;
            if (owner == def.owner && name == def.name && sig == def.signature) return &item.second;
        }
        return nullptr;
    }

    static bool type_spec(const Binding& b, uint32_t token, const Pattern& sig) {
        const auto& t = b.core.tables;
        const auto row = token & mask;
        return token >> 24 == 27 && row && row <= t.count(27) && b.matches(t.blob(t.get(27, row, 0)), sig);
    }

    const Code* specialized(const Binding& b, const Method& caller, const Instruction& ins) const {
        struct Ref {
            const char* name;
            Pattern owner;
            Pattern signature;
            const char* type;
            const char* member;
            Pattern target;
        };

        static const std::vector<Ref> list{
        {".ctor", {0x15,0x11,ByteSpan,1,0x1e,0}, {0x20,2,1,0x10,0x13,0,8},
         byte_span, ".ctor", {0x20,2,1,0x10,0x13,0,8}},
        {"get_Length", {0x15,0x11,FmtSpan,1,0x1e,0}, {0x20,0,8},
         names[FmtSpan - MethodTable], "get_Length", {0x20,0,8}},
        {".ctor", {0x15,0x11,ByteSpan,1,0x1c}, {0x20,1,1,0x10,0x13,0},
         byte_span, ".ctor", {0x20,1,1,0x10,0x13,0}},
        {".ctor", {0x15,0x11,FmtSpan,1,3}, {0x20,2,1,0xf,1,8}, "System.Span`1", ".ctor", {0x20,2,1,0xf,1,8}},
        {"Slice", {0x15,0x11,FmtSpan,1,3}, {0x20,2,0x15,0x11,FmtSpan,1,0x13,0,8,8}, "System.Span`1", "Slice", {0x20,
            2,0x15,0x11,FmtSpan,1,0x13,0,8,8}},
        {"get_Length", {0x15,0x11,ByteSpan,1,3}, {0x20,0,8}, "System.ReadOnlySpan`1", "get_Length", {0x20,0,8}},
        {"get_Length", {0x15,0x11,FmtSpan,1,3}, {0x20,0,8}, "System.Span`1", "get_Length", {0x20,0,8}},
        {"Slice", {0x15,0x11,ByteSpan,1,3}, {0x20,2,0x15,0x11,ByteSpan,1,0x13,0,8,8}, "System.ReadOnlySpan`1",
            "Slice", {0x20,2,0x15,0x11,ByteSpan,1,0x13,0,8,8}},
        {".ctor", {0x15,0x11,ByteSpan,1,5}, {0x20,2,1,0xf,1,8}, "System.ReadOnlySpan`1", ".ctor", {0x20,2,1,0xf,1,8}},
        {"op_Equality", {0x15,0x12,FmtIEqualityOperators3,3,0x1e,0,0x1e,0,2}, {0,2,0x13,2,0x13,0,0x13,1},
            "System.Int16",
            "System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality", {0,2,2,6,6}},
        {"Slice", {0x15,0x11,FmtSpan,1,3}, {0x20,1,0x15,0x11,FmtSpan,1,0x13,0,8}, "System.Span`1", "Slice", {0x20,1,
            0x15,0x11,FmtSpan,1,0x13,0,8}},
        {"get_Item", {0x15,0x11,FmtSpan,1,3}, {0x20,1,0x10,0x13,0,8}, "System.Span`1", "get_Item", {0x20,1,0x10,0x13,
            0,8}},
        {".ctor", {0x15,0x11,ByteSpan,1,3}, {0x20,2,1,0x10,0x13,0,8}, "System.ReadOnlySpan`1", ".ctor", {0x20,2,1,
            0x10,0x13,0,8}},
        {"op_Implicit", {0x15,0x11,ByteSpan,1,0x1c}, {0,1,0x15,0x11,ByteSpan,1,0x13,0,0x1d,0x13,0},
            "System.ReadOnlySpan`1", "op_Implicit", {0,1,0x15,0x11,ByteSpan,1,0x13,0,0x1d,0x13,0}},
        {"get_Length", {0x15,0x11,ByteSpan,1,0x1c}, {0x20,0,8}, "System.ReadOnlySpan`1", "get_Length", {0x20,0,8}},
        {"get_Item", {0x15,0x11,ByteSpan,1,3}, {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8},
            byte_span, "get_Item", {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8}},
        {"get_Item", {0x15,0x11,ByteSpan,1,0x1c}, {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8},
            "System.ReadOnlySpan`1", "get_Item", {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8}},
        {"CopyTo", {0x15,0x11,ByteSpan,1,3}, {0x20,1,1,0x15,0x11,FmtSpan,1,0x13,0}, "System.ReadOnlySpan`1",
            "CopyTo", {0x20,1,1,0x15,0x11,FmtSpan,1,0x13,0}},
        {"get_Item", {0x15,0x11,ByteSpan,1,5}, {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8}, "System.ReadOnlySpan`1",
            "get_Item", {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8}},
        {"get_Length", {0x15,0x11,ByteSpan,1,0x1e,0}, {0x20,0,8}, "System.ReadOnlySpan`1", "get_Length", {0x20,0,8}},
        {"get_Length", {0x15,0x11,FmtSpan,1,0x13,0}, {0x20,0,8}, "System.Span`1", "get_Length", {0x20,0,8}},
        {".ctor", {0x15,0x11,FmtSpan,1,0x13,0}, {0x20,2,1,0x10,0x13,0,8}, "System.Span`1", ".ctor", {0x20,2,1,0x10,
            0x13,0,8}},
        {"CastFrom", {0x15,0x12,FmtIUtfChar,1,0x1e,0}, {0,1,0x13,0,9}, "System.Char",
            "System.IUtfChar<System.Char>.CastFrom", {0,1,3,9}},
        {".ctor", {0x15,0x11,ByteSpan,1,0x13,0}, {0x20,2,1,0x10,0x13,0,8}, "System.ReadOnlySpan`1", ".ctor", {0x20,2,
            1,0x10,0x13,0,8}},
        {".ctor", {0x15,0x11,ByteSpan,1,0x13,0}, {0x20,1,1,0x1d,0x13,0}, "System.ReadOnlySpan`1", ".ctor", {0x20,1,1,
            0x1d,0x13,0}},
        {"NegateIfNeeded", {0x15,0x12,FmtSpanHelpersINegator,1,0x1e,0}, {0,1,2,2}, "System.SpanHelpers+DontNegate`1",
            "NegateIfNeeded", {0,1,2,2}},
        {"get_Item", {0x15,0x11,ByteSpan,1,10}, {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8}, "System.ReadOnlySpan`1",
            "get_Item", {0x20,1,0x1f,FmtInAttribute,0x10,0x13,0,8}},
        {".ctor", {0x15,0x11,ByteSpan,1,5}, {0x20,2,1,0x10,0x13,0,8}, "System.ReadOnlySpan`1", ".ctor", {0x20,2,1,
            0x10,0x13,0,8}},
        };
        const auto& t = b.core.tables;
        const auto row = ins.operand & mask;
        require(row && row <= t.count(10), "invalid format member reference");
        const auto parent = t.get(10, row, 0);
        if ((parent & 7u) != 4u) return nullptr;
        const auto owner = 0x1b000000u | (parent >> 3);
        const auto name = t.string(t.get(10, row, 1));
        const auto sig = t.blob(t.get(10, row, 2));
        for (const auto& ref : list) {
            if (name != ref.name || !type_spec(b, owner, ref.owner) || !b.matches(sig, ref.signature)) continue;
            if (name == "op_Equality" || name == "NegateIfNeeded" || name == "CastFrom") {
                const auto slot = name == "NegateIfNeeded" ? 1u : 0u;
                require(ins.op == 0x28 && type_spec(b, ins.constraint, {0x1e,slot}) &&
                        (name == "CastFrom" ? caller.type == "System.Number" && caller.name == "UInt32ToDecChars" :
                         caller.type == "System.SpanHelpers" && caller.name == "NonPackedIndexOfAnyValueType"),
                        "invalid format constrained receiver");
            } else require(!ins.constraint, "unexpected format span constraint");
            return find(ref.type, ref.member, ref.target);
        }
        return nullptr;
    }

    void resolve(Binding& b, const Method& m, const Instruction& ins, Site& site) const {
        const auto& t = b.core.tables;
        const auto token = ins.operand;
        if (token >> 24 == 10) site.child = specialized(b, m, ins);
        else if (token >> 24 == 43) {
            const auto row = token & mask;
            require(row && row <= t.count(43), "invalid format method specification");
            const auto target = t.get(43, row, 0);
            if (target & 1u) return;
            const auto found = methods.find(0x06000000u | (target >> 1));
            if (found == methods.end()) return;
            const auto& callee = found->second;
            if (!application(b, m, *callee.fn.method, t.blob(t.get(43, row, 1)))) return;
            require(!ins.constraint && ins.op == 0x28 && (callee.spec->signature.front() & 0x10),
                    "invalid format method arguments");
            site.child = &callee;
        } else {
            const auto row = token & mask;
            require(token >> 24 == 6 && row && row <= b.core.image.methods.size(), "invalid format method token");
            const auto& target = b.core.image.methods.at(row - 1);
            if (target.type == "System.ISpanFormattable" && target.name == "TryFormat") {
                const Pattern signature{0x20,4,2,0x15,0x11,FmtSpan,1,3,0x10,8,0x15,0x11,ByteSpan,1,3,0x12,
                                        FmtIFormatProvider};
                require(ins.op == 0x6f && !ins.constraint && m.type == names[FmtValueStringBuilder - MethodTable] &&
                        m.name == "AppendFormatHelper" && !target.impl_flags && target.flags == 0x5c6 &&
                        !target.rva && b.matches(t.blob(t.get(6, row, 4)), signature),
                        "invalid formatting interface call");
                site.child = find("System.Int32", "TryFormat", signature);
                require(site.child, "missing Int32 format override");
            } else if (target.type == "System.Object" && target.name == "ToString") {
                require(ins.op == 0x6f && !target.impl_flags && target.flags == 0x1c6 &&
                        b.matches(t.blob(t.get(6, row, 4)), {0x20,0,14}), "invalid diagnostic virtual slot");
                if (m.type == "System.String" && m.name == "FormatHelper") {
                    require(ins.constraint == b.type(names[FmtValueStringBuilder - MethodTable]),
                            "invalid builder receiver");
                    site.child = find(names[FmtValueStringBuilder - MethodTable], "ToString", {0x20,0,14});
                } else if (m.type == names[FmtValueStringBuilder - MethodTable] && m.name == "ToString") {
                    require(type_spec(b, ins.constraint, {0x15,0x11,FmtSpan,1,3}), "invalid span receiver");
                    site.child = find(names[FmtSpan - MethodTable], "ToString", {0x20,0,14});
                } else {
                    require(!ins.constraint && m.type == names[FmtValueStringBuilder - MethodTable] &&
                            m.name == "AppendFormatHelper", "unexpected formatting receiver");
                    site.child = find("System.String", "ToString", {0x20,0,14});
                    site.runtime_string = &b.bind(b.method_named(runtime_type, "ToString", {0x20,0,14}),
                                                  ins.op, nullptr, 1);
                }
                require(site.child, "missing format override");
            } else if ((target.type == type_class && (target.name == "GetTypeFromHandle" ||
                        target.name == "op_Equality" || target.name == "get_TypeHandle")) ||
                       (target.type == native_type && (target.name == ".ctor" || target.name == "AsMethodTable")) ||
                       (target.type == type_handle && target.name == "ToIntPtr") ||
                       (target.type == "System.ArgumentNullException" && target.name == "ThrowIfNull") ||
                       (target.type == "System.String" && target.name == "get_Length")) {
                require(!ins.constraint, "unexpected diagnostic prefix");
                site.query = &b.bind(token, ins.op, nullptr, 1);
            } else if (const auto it = methods.find(token); it != methods.end()) {
                require(!ins.constraint && !(it->second.spec->signature.front() & 0x10),
                        "invalid diagnostic direct call");
                site.child = &it->second;
            }
        }
        // Unlinked calls are terminal unsupported edges, including vectorized
        // and custom formatting branches. They cannot produce a value.
        if (!site.child) return;
        const auto& method = *site.child->fn.method;
        require((ins.op != 0x73 || method.name == ".ctor") &&
                (ins.op != 0x6f || !(method.flags & 0x10)), "incorrect diagnostic invocation");
    }

    static void field(const Binding& b, const Instruction& ins, Site& site) {
        const auto& t = b.core.tables;
        const auto row = ins.operand & mask;
        if (ins.operand >> 24 == 10) {
            require(row && row <= t.count(10), "invalid span storage reference");
            const auto coded = t.get(10, row, 0);
            require((coded & 7u) == 4u, "invalid span storage scope");
            const auto token = 0x1b000000u | (coded >> 3);
            const auto name = t.string(t.get(10, row, 1));
            const auto sig = t.blob(t.get(10, row, 2));
            const auto valid = [&](Named type) {
                return type_spec(b, token, {0x15,0x11,type,1,0x13,0}) ||
                       type_spec(b, token, {0x15,0x11,type,1,0x1e,0}) ||
                       type_spec(b, token, {0x15,0x11,type,1,3});
            };
            if (!valid(FmtSpan) && !valid(ByteSpan)) return;
            if (name == "_reference" && b.matches(sig, {6,0x10,0x13,0})) site.field = Field::Reference;
            if (name == "_length" && b.matches(sig, {6,8})) site.field = Field::Count;
            return;
        }
        require(ins.operand >> 24 == 4 && row && row <= t.count(4), "invalid diagnostic field token");
        struct SpecField {
            const char* owner;
            const char* name;
            uint32_t flags;
            Pattern signature;
            Field member;
        };
        static const std::vector<SpecField> list{
            {"System.Number", "s_smallNumberCache", 0x31, {6,0x1d,14}, Field::NumberCache},
            {"System.SR", "s_usingResourceKeys", 0x31, {6,2}, Field::UsingKeys},
            {"System.String", "_firstChar", 0x81, {6,3}, Field::FirstChar},
            {"System.String", "_stringLength", 0xa1, {6,8}, Field::Length},
            {"System.Text.ValueStringBuilder", "_arrayToReturnToPool", 1, {6,0x1d,3}, Field::Array},
            {"System.Text.ValueStringBuilder", "_chars", 1, {6,0x15,0x11,FmtSpan,1,3}, Field::Chars},
            {"System.Text.ValueStringBuilder", "_pos", 1, {6,8}, Field::Position}
        };
        for (const auto& s : list) {
            if (s.name != t.string(t.get(4, row, 1))) continue;
            const auto owner = b.type(s.owner) & mask;
            const auto end = owner == t.count(2) ? t.count(4) + 1 : t.get(2, owner + 1, 4);
            require(row >= t.get(2, owner, 4) && row < end && s.flags == t.get(4, row, 0) &&
                    b.matches(t.blob(t.get(4, row, 2)), s.signature), "diagnostic field mismatch");
            site.field = s.member;
            return;
        }
    }

    // CountDigits and Log2SoftwareFallback use compiler-emitted, immutable
    // field data. Check class layout and the payload boundary before copying.
    static void table(const Binding& b, uint32_t token, std::vector<uint8_t>& data, uint32_t size) {
        const auto& t = b.core.tables;
        const auto row = token & mask;
        require(token >> 24 == 4 && row && row <= t.count(4) && t.get(4, row, 0) == 0x133,
                "invalid formatting data field");
        const auto sig = t.blob(t.get(4, row, 2));
        bool checked = false;
        for (uint32_t n = 1; n <= t.count(15); ++n) {
            if (t.get(15, n, 1) != size) continue;
            const auto coded = t.get(15, n, 2) << 2;
            if (coded < 0x80 || coded >= 0x4000 ||
                !b.matches(sig, {6,0x11,0x80u | (coded >> 8),coded & 255u})) continue;
            require(!checked && (t.get(2, coded >> 2, 0) & 0x18) == 0x10, "invalid formatting table layout");
            checked = true;
        }
        require(checked && data.empty(), "invalid formatting table size");
        for (uint32_t i = 1; i <= t.count(29); ++i) {
            if (t.get(29, i, 1) != row) continue;
            const auto span = b.core.pe.map_payload_rva(t.get(29, i, 0), t.offset(29, i, 0),
                                                        "invalid formatting field RVA");
            require(data.empty() && span.size >= size, "truncated formatting field");
            const auto from = b.core.image.bytes.begin() + span.offset;
            data.assign(from, from + size);
        }
        require(!data.empty(), "missing formatting field RVA");
    }

    explicit DiagnosticProgram(Binding& b) {
        const auto& t = b.core.tables;
        b.check_layout(FmtSpan, {"_reference", "_length"});
        b.check_layout(ByteSpan, {"_reference", "_length"});
        b.check_layout(FmtTwoObjects, {"_arg0"});
        // InlineArrayFirstElementRef reinterprets the containing struct. Verify
        // the storage size and component type independently of the MethodSpec.
        const auto pair = b.type("System.TwoObjects") & mask;
        const auto first = t.get(2, pair, 4);
        require(t.get(4, first, 0) == 1 && b.matches(t.blob(t.get(4, first, 2)), {6,0x1c}),
                "invalid diagnostic object storage");
        const auto inline_ctor = b.method_named("System.Runtime.CompilerServices.InlineArrayAttribute", ".ctor",
                                                {0x20,1,1,8});
        bool pair_size = false;
        for (uint32_t row = 1; row <= t.count(12); ++row) {
            if (t.get(12, row, 0) != ((pair << 5) | 3u) ||
                t.get(12, row, 1) != (((inline_ctor & mask) << 3) | 2u)) continue;
            require(!pair_size && b.matches(t.blob(t.get(12, row, 2)), {1,0,2,0,0,0,0,0}),
                    "invalid diagnostic object count");
            pair_size = true;
        }
        const auto int32 = b.type("System.Int32") & mask;
        const auto iface = (b.type("System.ISpanFormattable") & mask) << 2;
        bool implemented = false;
        for (uint32_t row = 1; row <= t.count(9); ++row) {
            if (t.get(9, row, 0) != int32 || t.get(9, row, 1) != iface) continue;
            require(!implemented, "ambiguous Int32 formatting interface");
            implemented = true;
        }
        require(pair_size && implemented, "missing diagnostic formatting metadata");
        b.check_layout(FmtValueStringBuilder, {"_arrayToReturnToPool", "_chars", "_pos"});
        std::map<std::string_view, std::vector<const Spec*>, std::less<>> catalog;
        for (const auto& spec : contracts()) catalog[spec.owner].push_back(&spec);
        std::set<const Spec*> bound;
        for (const auto& method : b.core.image.methods) {
            const auto candidates = catalog.find(method.type);
            if (candidates == catalog.end()) continue;
            for (const auto* s : candidates->second) {
                if (method.name != s->name || !b.matches(t.blob(t.get(6, method.token & mask, 4)), s->signature))
                    continue;
                require(bound.insert(s).second && method.flags == s->flags && method.impl_flags == s->impl,
                        "ambiguous or malformed diagnostic method");
                auto& body = methods[method.token];
                body.spec = s;
                body.fn.method = &b.definition(method.token);
                body.fn.origin = &b.core.image;
                body.fn.owner = b.core.owners.at(method.token);
                const uint32_t index = s->signature.front() & 0x10 ? 2 : 1;
                body.count = s->signature.at(index) + ((s->signature.front() & 0x20) ? 1u : 0u);
                body.returns = s->signature.at(index + 1) != 1;
                require(body.count <= query_arguments && method.parameter_count == s->signature.at(index),
                        "invalid formatting parameter list");
                if (s->action != Op::IL) {
                    if (s->action == Op::NoIsa) {
                        const auto owner = body.fn.owner & mask;
                        bool hardware = false;
                        const auto attribute = b.type("System.Runtime.CompilerServices.IntrinsicAttribute") & mask;
                        for (uint32_t i = 1; i <= t.count(12); ++i) {
                            const auto ctor = t.get(12, i, 1);
                            if (t.get(12, i, 0) == ((owner << 5) | 3u) && (ctor & 7) == 2 &&
                                b.core.owners.at(0x06000000u | (ctor >> 3)) == (0x02000000u | attribute))
                                hardware = true;
                        }
                        require(hardware, "missing ISA intrinsic owner");
                    } else if (s->impl == 0x1000)
                        require(!method.rva && !method.il_size, "invalid string internal call");
                    else require(b.intrinsics.count(method.token), "missing formatting intrinsic");
                    continue;
                }
                const auto header = b.core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                         {t.count(1), t.count(2), t.count(27)});
                require(!header.has_sections && !method.has_sections && header.il.offset == method.il_offset &&
                        header.il.size == method.il_size && method.il_size && method.il_size <= 2048 &&
                        header.max_stack == method.max_stack && method.max_stack <= 12 &&
                        header.local_signature == method.local_signature && method.local_count <= 24 &&
                        header.init_locals == method.init_locals, "invalid diagnostic IL body");
                if (method.local_signature)
                    require(method.local_signature >> 24 == 17 && s->locals.size() > 1 &&
                            method.local_count == s->locals.at(1) &&
                            b.matches(t.blob(t.get(17, method.local_signature & mask, 0)), s->locals),
                            "invalid diagnostic locals");
                else require(s->locals.empty() && !method.local_count, "missing diagnostic locals");
                b.total += method.il_size;
                decode(b.core, body.fn);
            }
        }
        require(bound.size() == contracts().size(), "missing diagnostic method");
        for (auto& entry : methods) {
            auto& body = entry.second;
            const auto& method = *body.fn.method;
            for (const auto& ins : body.fn.code) {
                Site s;
                require(!ins.tail && !ins.is_volatile && !ins.alignment && !ins.read_only &&
                        (!ins.constraint || ins.op == 0x28 || ins.op == 0x6f), "invalid formatting prefix");
                switch (ins.op) {
                case 0x28: case 0x6f: case 0x73: resolve(b, method, ins, s); break;
                case 0x72:
                    s.text = metadata::UserStringHeap(b.core.pe).read(ins.operand, method.il_offset + ins.il + 1, 1024);
                    break;
                case 0x7b: case 0x7c: case 0x7d: case 0x7e: field(b, ins, s); break;
                case 0x7f:
                    require(method.type == "System.Numerics.BitOperations" && method.name == "get_Log2DeBruijn",
                            "unsupported static data address");
                    table(b, ins.operand, logarithms, 32);
                    break;
                case 0x74: case 0x75:
                    require((ins.op == 0x74 && ins.operand == b.type("System.ICustomFormatter")) ||
                            (ins.op == 0x75 && (ins.operand == b.type("System.ISpanFormattable") ||
                                                ins.operand == b.type("System.IFormattable"))),
                            "invalid formatting interface");
                    s.literal = ins.operand == b.type("System.ISpanFormattable");
                    break;
                case 0x71: case 0x81: case 0xfe1c:
                    require(type_spec(b, ins.operand, {0x1e,0}), "invalid diagnostic scalar type");
                    break;
                case 0xfe15:
                    require(type_spec(b, ins.operand, {0x15,0x11,ByteSpan,1,3}) ||
                            type_spec(b, ins.operand, {0x15,0x11,ByteSpan,1,0x13,0}) ||
                            (method.type == "System.SR" && method.name == "Format" &&
                             type_spec(b, ins.operand, {0x15,0x11,FmtInlineArray2,1,0x1c})) ||
                            (method.type == "System.SR" && method.name == "Format" &&
                             type_spec(b, ins.operand, {0x15,0x11,FmtInlineArray3,1,0x1c})) ||
                            (method.type == "System.TwoObjects" && method.name == ".ctor" &&
                             ins.operand == b.type("System.TwoObjects")) ||
                            ins.operand == b.type(names[FmtValueStringBuilder - MethodTable]),
                            "invalid format initializer");
                    break;
                case 0xd0:
                    if (method.type == "System.Buffers.Text.FormattingHelpers" && method.name == "CountDigits") {
                        table(b, ins.operand, digits, 256);
                    } else if (method.type == native_type && type_spec(b, ins.operand, {0x1e,0}))
                        s.literal = static_cast<uint32_t>(Kind::String);
                    else if ((method.type == names[FmtSpan - MethodTable] ||
                             (method.type == "System.Number" && method.name == "WriteTwoDigits")) &&
                             (type_spec(b, ins.operand, {0x13,0}) || ins.operand == b.type("System.Char")))
                        s.literal = static_cast<uint32_t>(Kind::Character);
                    else if (method.type == "System.Number" && method.name == "WriteTwoDigits" &&
                             type_spec(b, ins.operand, {0x1e,0}))
                        s.literal = static_cast<uint32_t>(Kind::Character);
                    else if (method.type == "System.SpanHelpers" &&
                             (ins.operand == b.type("System.Byte") || ins.operand == b.type("System.Int16") ||
                              type_spec(b, ins.operand, {0x1e,0})))
                        s.literal = static_cast<uint32_t>(ins.operand == b.type("System.Byte") ? Kind::U8 : Kind::I16);
                    break;
                default: break;
                }
                body.sites.push_back(std::move(s));
            }
        }
    }
};
