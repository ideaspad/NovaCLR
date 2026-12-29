using System;
using System.Diagnostics.Tracing;

public static class WideConstantCases
{
    public const long Negative = unchecked((long)0x81234567fedcba98UL);
    public const ulong Unsigned = 0xfedcba9801234567UL;
    public const EventKeywords Combined = EventKeywords.EventLogClassic | EventKeywords.WdiContext;

    private static int Fold(long value, int x) =>
        unchecked((int)(value >> 32) * 31 + (int)value) ^ x;

    public static int LocalSigned(int x) =>
        Fold((long)typeof(WideConstantCases).GetField("Negative")!.GetRawConstantValue()!, x);

    public static int LocalUnsigned(int x) =>
        Fold(unchecked((long)(ulong)typeof(WideConstantCases).GetField("Unsigned")!.GetRawConstantValue()!), x);

    public static int LocalFlags(int x) =>
        Fold((long)typeof(WideConstantCases).GetField("Combined")!.GetRawConstantValue()!, x);

    public static int EventMask(int x) =>
        Fold((long)typeof(EventKeywords).GetField(x < 0 ? "All" : "EventLogClassic")!.GetRawConstantValue()!, x);

    public static int DayTicks(int x) =>
        Fold((long)typeof(TimeSpan).GetField("TicksPerDay")!.GetRawConstantValue()!, x);

    public static int SignedLimit(int x) =>
        Fold((long)typeof(long).GetField(x < 0 ? "MinValue" : "MaxValue")!.GetRawConstantValue()!, x);

    public static int UnsignedLimit(int x) =>
        Fold(unchecked((long)(ulong)typeof(ulong).GetField("MaxValue")!.GetRawConstantValue()!), x);

    public static int IndependentBoxes(int x)
    {
        var field = typeof(EventKeywords).GetField("EventLogClassic")!;
        object first = field.GetRawConstantValue()!;
        object second = field.GetRawConstantValue()!;
        if (ReferenceEquals(first, second) || !object.Equals(first, second)) return 301;
        if (first.GetType() != typeof(long) || first is ulong) return 302;
        return x ^ 37;
    }

    public static int SurviveCollection(int x)
    {
        object box = unchecked((long)x << 32 | 0x76543210L);
        GC.Collect();
        return Fold((long)box, x);
    }

    public static int UnsignedBox(int x)
    {
        object box = ((ulong)(uint)x << 32) | 0xfedcba98UL;
        if (box is not ulong || box.GetType() != typeof(ulong)) return 303;
        return Fold(unchecked((long)(ulong)box), x);
    }

    public static int WrongSign(int x)
    {
        object box = typeof(EventKeywords).GetField("All")!.GetRawConstantValue()!;
        try { return unchecked((int)(ulong)box); }
        catch (InvalidCastException) { return x ^ 53; }
    }

    public static int WrongWidth(int x)
    {
        object box = typeof(long).GetField("MaxValue")!.GetRawConstantValue()!;
        try { return (int)box; }
        catch (InvalidCastException) { return x ^ 61; }
    }
}
