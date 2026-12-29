// Bind both the declaration in Assembly and the sealed RuntimeAssembly
// implementation. The P/Invoke below is the only resource lookup service.
const auto qcall = "System.Runtime.CompilerServices.QCallAssembly";
const auto file_access = "System.IO.FileAccess";
const auto manifest_stream = "System.Reflection.RuntimeAssembly+ManifestResourceStream";
const auto unmanaged_stream = "System.IO.UnmanagedMemoryStream";
const auto marshal = "System.Runtime.InteropServices.Marshalling.Utf16StringMarshaller";
const auto in_attribute = "System.Runtime.InteropServices.InAttribute";
const auto out_of_range = "System.ArgumentOutOfRangeException";
const auto handle = bind.owner(qcall);
const auto backing = bind.owner(manifest_stream);
const auto unmanaged = bind.owner(unmanaged_stream);
require(t.get(2, handle & mask, 0) == 0x100108 && t.get(2, handle & mask, 3) == value_base &&
        core.classes.at(backing).sealed && core.classes.at(backing).enclosing == concrete &&
        t.get(2, backing & mask, 3) == ((unmanaged & mask) << 2) &&
        t.get(2, unmanaged & mask, 3) == ((bind.owner("System.IO.Stream") & mask) << 2) &&
        t.get(2, bind.owner("System.IO.Stream") & mask, 3) == ((bind.owner("System.MarshalByRefObject") & mask) << 2) &&
        t.get(2, bind.owner("System.MarshalByRefObject") & mask, 3) == ((bind.owner("System.Object") & mask) << 2) &&
        t.get(2, bind.owner(file_access) & mask, 3) == ((bind.owner("System.Enum") & mask) << 2),
        "invalid resource stream hierarchy");
bind.field(file_access, "value__", 0x606, {6, 8});
const auto qptr = bind.field(qcall, "_ptr", 1, {6, 0x0f, 1});
const auto qassembly = bind.field(qcall, "_assembly", 1, {6, 0x18});
bind.pair_layout(qcall, qptr, qassembly);
const auto stream_fields = std::map<uint32_t, Field>{
    {qptr, Field::QPointer}, {qassembly, Field::QAssembly},
    {bind.field(runtime, "m_assembly", 1, {6, 0x18}), Field::NativeAssembly},
    {bind.field(manifest_stream, "_manifestAssembly", 0x21, bind.typed({6, 0x12}, runtime)), Field::Owner},
    {bind.field(unmanaged_stream, "_mem", 1, {6, 0xf, 5}), Field::Data},
    {bind.field(unmanaged_stream, "_offset", 1, {6, 0x19}), Field::Offset},
    {bind.field(unmanaged_stream, "_length", 1, {6, 0x19}), Field::Size},
    {bind.field(unmanaged_stream, "_capacity", 1, {6, 0x19}), Field::Capacity},
    {bind.field(unmanaged_stream, "_access", 1, bind.typed({6, 0x11}, file_access)), Field::Access},
    {bind.field(unmanaged_stream, "_isOpen", 1, {6, 2}), Field::IsOpen}
};
const auto zero = bind.field("System.IntPtr", "Zero", 0x36, {6, 0x18});
add(Id::VirtualOpen, {assembly, name, 0x1c6, 0, single, K::Stream, {K::Assembly, K::Text}});
add(Id::Open, {runtime, name, 0xc6, 0, single, K::Stream, {K::Assembly, K::Text},
               bind.typed({7, 3, 0x12}, runtime, {0xf, 5, 9}), {K::Assembly, K::Data, K::Int}});
add(Id::AssemblyCtor, {qcall, ".ctor", 0x1883, 0, bind.typed({0x20, 1, 1, 0x10, 0x12}, runtime),
                       K::Void, {K::Self, K::AssemblyRef}});
add(Id::AsPointer, {unsafe_type, "AsPointer", 0x96, 0x100, {0x10,1,1,0xf,1,0x10,0x1e,0},
                    K::Pointer, {K::AssemblyRef}});
add(Id::NativeAssembly, {runtime, "GetUnderlyingNativeHandle", 0x83, 0, {0x20,0,0x18},
                         K::Native, {K::Assembly}});
add(Id::GetResource, {runtime, "GetResource", 0x91, 0, bind.typed({0,3,0xf,5,0x11},qcall,{14,0x10,9}),
                      K::Data, {K::QAssembly,K::Text,K::OutSize},
                      {7,4,0xf,9,0x45,0x10,9,0xf,1,0x45,0x10,3},
                      {K::SizePointer,K::OutSize,K::NamePointer,K::PinnedText}});
add(Id::MarshalName, {marshal, "GetPinnableReference", 0x96, 0, bind.typed({0,1,0x1f},in_attribute,{0x10,3,14}),
                      K::PinnedText, {K::Text}});
add(Id::PinName, {text, "GetPinnableReference", 0x86, 0, bind.typed({0x20,0,0x1f},in_attribute,{0x10,3}),
                  K::PinnedText, {K::Text}});
add(Id::Lookup, {runtime, "<GetResource>g____PInvoke|36_0", 0x2093, 0x80,
                 bind.typed({0,3,0xf,5,0x11},qcall,{0xf,7,0xf,9}),
                 K::Data, {K::QAssembly,K::NamePointer,K::SizePointer}});
const auto& native = *at(Id::Lookup).function.method;
require(!native.rva && !native.il_size, "invalid manifest import body");
unsigned imports = 0;
for (uint32_t row = 1; row <= t.count(28); ++row) {
    if (t.get(28,row,1) != (((native.token & mask) << 1) | 1u)) continue;
    const auto scope = t.get(28,row,3);
    require(scope && scope <= t.count(26) && t.get(28,row,0) == 0x101 &&
            t.string(t.get(26,scope,0)) == "QCall" &&
            t.string(t.get(28,row,2)) == "AssemblyNative_GetResource", "invalid resource QCall");
    ++imports;
}
require(imports == 1, "missing or duplicate resource QCall");

add(Id::StreamCtor, {manifest_stream, ".ctor", 0x1883, 0,
                     bind.typed(bind.typed({0x20,5,1,0x12},runtime,{0xf,5,10,10,0x11}),file_access),
                     K::Void, {K::StreamSelf,K::Assembly,K::Data,K::Wide,K::Wide,K::Int}});
const auto initialize = bind.typed({0x20,4,1,0xf,5,10,10,0x11}, file_access);
const Shape parameters{K::StreamSelf,K::Data,K::Wide,K::Wide,K::Int};
add(Id::UnmanagedCtor, {unmanaged_stream, ".ctor", 0x1886, 0, initialize, K::Void, parameters});
add(Id::BaseStream, {"System.IO.Stream", ".ctor", 0x1884, 0, {0x20,0,1}, K::Void,{K::StreamSelf}});
add(Id::MarshalByRef, {"System.MarshalByRefObject", ".ctor", 0x1884, 0, {0x20,0,1}, K::Void,{K::StreamSelf}});
add(Id::ObjectCtor, {"System.Object", ".ctor", 0x1886, 0, {0x20,0,1}, K::Void,{K::StreamSelf}});
add(Id::Initialize, {unmanaged_stream, "Initialize", 0x84, 0, initialize, K::Void, parameters});
add(Id::NullPointer, {null_error, "ThrowIfNull", 0x96, 0, {0,2,1,0xf,1,14}, K::Void, {K::Data,K::Text}});
add(Id::Negative, {out_of_range, "ThrowIfNegative", 0x96, 0, {0x10,1,2,1,0x1e,0,14}, K::Void, {K::Wide,K::Text}});
add(Id::Sign, {"System.Int64","IsNegative",0x96,0,{0,1,2,10}, K::Int, {K::Wide}});
add(Id::SignSlot, {"System.Numerics.INumberBase`1","IsNegative",0x4d6,0,{0,1,2,0x13,0}, K::Int, {K::Wide}});
add(Id::ThrowNegative, {out_of_range, "ThrowNegative", 0x91, 0, {0x10,1,2,1,0x1e,0,14}, K::Void, {K::Wide,K::Text}});
// The QCall admits only a bounded region with exactly its file length
// and FileAccess.Read. The following error branches are never services.
const auto message = [&](Id id, const char* getter) {
    add(id, {"System.SR", getter, 0x893, 0, {0,0,14}, K::Text, {}});
};
message(Id::LengthError, "get_ArgumentOutOfRange_LengthGreaterThanCapacity");
message(Id::WrapError, "get_ArgumentOutOfRange_UnmanagedMemStreamWrapAround");
message(Id::AccessError, "get_ArgumentOutOfRange_Enum");
message(Id::AlreadyOpen, "get_InvalidOperation_CalledTwice");
add(Id::RangeCtor, {out_of_range, ".ctor", 0x1886, 0, {0x20,2,1,14,14}, K::Exception, {K::Text,K::Text}});
add(Id::InvalidCtor, {"System.InvalidOperationException", ".ctor", 0x1886, 0, {0x20,1,1,14},
                      K::Exception, {K::Text}});
