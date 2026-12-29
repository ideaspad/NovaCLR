using System;
using System.Diagnostics.Tracing;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Runtime.InteropServices.ComTypes;

public static class NarrowConstantCases
{
    public const SectionCharacteristics Combined = SectionCharacteristics.MemWrite | SectionCharacteristics.MemRead;
    public const ILOpCode LocalCode = ILOpCode.Readonly;

    public static int LocalFlags(int x) =>
        unchecked((int)(uint)typeof(NarrowConstantCases).GetField("Combined")!.GetRawConstantValue()!) ^ x;

    public static int LocalCodeValue(int x) =>
        (ushort)typeof(NarrowConstantCases).GetField("LocalCode")!.GetRawConstantValue()! ^ x;

    public static int ByteValue(int x) =>
        (byte)typeof(EventChannel).GetField("Admin")!.GetRawConstantValue()! ^ x;

    public static int Int16Value(int x) =>
        (short)typeof(TYPEFLAGS).GetField("TYPEFLAG_FPROXY")!.GetRawConstantValue()! ^ x;

    public static int UInt16Value(int x) =>
        (ushort)typeof(ILOpCode).GetField("Readonly")!.GetRawConstantValue()! ^ x;

    public static int UInt32Value(int x) =>
        unchecked((int)(uint)typeof(SectionCharacteristics).GetField("MemWrite")!.GetRawConstantValue()!) ^ x;

    public static int WrongWidth(int x)
    {
        try { return (int)typeof(EventChannel).GetField("Admin")!.GetRawConstantValue()!; }
        catch (InvalidCastException) { return x ^ 73; }
    }

    public static int WrongSign(int x)
    {
        try { return (short)typeof(ILOpCode).GetField("Readonly")!.GetRawConstantValue()!; }
        catch (InvalidCastException) { return x ^ 41; }
    }

    public static int FieldCase(int x)
    {
        try { return (byte)typeof(EventChannel).GetField("admin")!.GetRawConstantValue()!; }
        catch (NullReferenceException) { return x ^ 37; }
    }
}
