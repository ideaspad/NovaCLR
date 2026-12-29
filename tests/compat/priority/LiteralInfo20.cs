using System;
using System.Diagnostics.Tracing;
using System.Reflection;
using System.Runtime.CompilerServices;

public static class LiteralInfoCases
{
    public sealed class Data
    {
        public int Mutable;
        public readonly int Frozen = 17;
        public static int Shared;
        public static readonly int Fixed = 31;
        public const int Number = -79;
        public const string Text = "a\0b";
        public const object None = null;
        public const LoadHint Hint = LoadHint.Always;
        private const int Hidden = 47;
    }

    public static int InstanceFlags(int x)
    {
        var field = typeof(Data).GetField(x < 0 ? "Frozen" : "Mutable")!;
        if (field.IsStatic || field.IsLiteral || field.IsInitOnly != (x < 0)) return 301;
        return (int)field.Attributes ^ x;
    }

    public static int StaticFlags(int x)
    {
        var field = typeof(Data).GetField(x < 0 ? "Fixed" : "Shared")!;
        if (!field.IsStatic || field.IsLiteral || field.IsInitOnly != (x < 0)) return 302;
        return (int)field.Attributes ^ x;
    }

    public static int LiteralFlags(int x)
    {
        var field = typeof(Data).GetField("Number")!;
        if (!field.IsLiteral || !field.IsStatic || field.IsInitOnly) return 303;
        return ((int)field.Attributes + (int)field.GetValue(null)!) ^ x;
    }

    public static int HiddenField(int x)
    {
        try { return (int)typeof(Data).GetField("Hidden")!.Attributes; }
        catch (NullReferenceException) { return x ^ 73; }
    }

    public static int EnumIdentity(int x)
    {
        var field = typeof(LoadHint).GetField(x < 0 ? "Always" : "Sometimes")!;
        object value = field.GetValue(null)!;
        object raw = field.GetRawConstantValue()!;
        if (value.GetType() != typeof(LoadHint) || raw.GetType() != typeof(int)) return 304;
        if (object.Equals(value, raw) || !object.Equals(value, field.GetValue(null))) return 305;
        return (int)value ^ x;
    }

    public static int LocalEnum(int x)
    {
        object value = typeof(Data).GetField("Hint")!.GetValue(null)!;
        return value.GetType() == typeof(LoadHint) ? (int)value ^ x : 306;
    }

    public static int WideEnum(int x)
    {
        object value = typeof(EventKeywords).GetField("EventLogClassic")!.GetValue(null)!;
        return value.GetType() == typeof(EventKeywords) ? (int)((long)value >> 32) ^ x : 307;
    }

    public static int Character(int x)
    {
        var field = typeof(char).GetField(x < 0 ? "MinValue" : "MaxValue")!;
        object value = field.GetValue(null)!;
        return value.GetType() == typeof(char) ? (char)value ^ x : 308;
    }

    public static int TextOrNull(int x)
    {
        object value = typeof(Data).GetField(x < 0 ? "None" : "Text")!.GetValue(null)!;
        return value is null ? x ^ 17 : x ^ ((string)value).Length;
    }

    public static int StaticTarget(int x) =>
        (int)typeof(Data).GetField("Number")!.GetValue((object)x)! ^ x;

    public static int Ticks(int x) =>
        (int)((long)typeof(TimeSpan).GetField("TicksPerDay")!.GetValue(null)! >> 32) ^ x;

    public static int Hours(int x)
    {
        var field = typeof(TimeSpan).GetField("HoursPerDay")!;
        object value = field.GetValue(null)!;
        return field.IsLiteral && value.GetType() == typeof(int) ? (int)value ^ x : 309;
    }

    public static int Int32Limit(int x) =>
        (int)typeof(int).GetField(x < 0 ? "MaxValue" : "MinValue")!.GetValue(null)! ^ x;

    public static int UInt32Limit(int x) =>
        unchecked((int)(uint)typeof(uint).GetField("MaxValue")!.GetValue(null)!) ^ x;
}
