using System;

public static class LocalConstantCases
{
    public const int Negative = unchecked((int)0x81234567);
    public const int Zero = 0;
    public const char Letter = '\u9876';
    public const bool Flag = true;
    public const short Short = -2077;
    public const uint Bits = 0xfedcba98u;
    public static int Writable;
    private const int Hidden = 36;

    public static int Signed(int x) =>
        (int)typeof(LocalConstantCases).GetField(x < 0 ? "Negative" : "Zero")!.GetRawConstantValue()! ^ x;

    public static int Character(int x) =>
        (char)typeof(LocalConstantCases).GetField("Letter")!.GetRawConstantValue()! ^ x;

    public static int Unsigned(int x) =>
        unchecked((int)(uint)typeof(LocalConstantCases).GetField("Bits")!.GetRawConstantValue()!) ^ x;

    public static int Narrow(int x) =>
        (short)typeof(LocalConstantCases).GetField("Short")!.GetRawConstantValue()! ^ x;

    public static int Boolean(int x) =>
        (bool)typeof(LocalConstantCases).GetField("Flag")!.GetRawConstantValue()! ? x ^ 27 : x;

    public static int WrongBox(int x)
    {
        try { return (int)typeof(LocalConstantCases).GetField("Letter")!.GetRawConstantValue()!; }
        catch (InvalidCastException) { return x ^ 57; }
    }

    public static int NotConstant(int x)
    {
        try { return (int)typeof(LocalConstantCases).GetField("Writable")!.GetRawConstantValue()!; }
        catch (InvalidOperationException) { return x ^ 53; }
    }

    public static int MissingField(int x)
    {
        try { return (int)typeof(LocalConstantCases).GetField(x < 0 ? "Hidden" : "zero")!.GetRawConstantValue()!; }
        catch (NullReferenceException) { return x ^ 37; }
    }
}
