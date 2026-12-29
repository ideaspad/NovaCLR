using System;
using System.Runtime.CompilerServices;

public static class ConstantStringCases
{
    public const string Message = "a\0漢\uD801";
    public const string Empty = "";
    public const string Nothing = null;
    public const object NullObject = null;
    public const Exception NullClass = null;
    public const int[] NullArray = null;

    public static int Text(int x)
    {
        string text = (string)typeof(ConstantStringCases).GetField("Message")!.GetRawConstantValue()!;
        if (text.Length != 4 || text[2] != '\u6f22') return 301;
        return text[x & 3] ^ x;
    }

    public static int StringOrObjectNull(int x) =>
        typeof(ConstantStringCases).GetField(x < 0 ? "Nothing" : "NullObject")!.GetRawConstantValue() is null
            ? x ^ 73 : 302;

    public static int ClassOrArrayNull(int x) =>
        typeof(ConstantStringCases).GetField(x < 0 ? "NullClass" : "NullArray")!.GetRawConstantValue() is null
            ? x ^ 37 : 303;

    public static int EmptyIdentity(int x)
    {
        object value = typeof(ConstantStringCases).GetField("Empty")!.GetRawConstantValue()!;
        return ReferenceEquals(value, string.Empty) ? x ^ 57 : 304;
    }

    public static int FreshReads(int x)
    {
        var field = typeof(ConstantStringCases).GetField("Message")!;
        object a = field.GetRawConstantValue()!;
        object b = field.GetRawConstantValue()!;
        if (ReferenceEquals(a, b) || ReferenceEquals(a, Message)) return 305;
        return (string)a == (string)b ? x ^ 31 : 306;
    }

    public static int RefStructs(int x)
    {
        string value = (string)typeof(CompilerFeatureRequiredAttribute)
            .GetField("RefStructs")!.GetRawConstantValue()!;
        return value == "RefStructs" ? x ^ value.Length : 307;
    }

    public static int RequiredMembers(int x)
    {
        string value = (string)typeof(CompilerFeatureRequiredAttribute)
            .GetField("RequiredMembers")!.GetRawConstantValue()!;
        return value == "RequiredMembers" ? x ^ value.Length : 308;
    }

    public static int ExternalNull(int x) =>
        typeof(Microsoft.VisualBasic.Constants).GetField("vbNullString")!.GetRawConstantValue() is null
            ? x ^ 89 : 309;

    public static int MixedFields(int x)
    {
        string pair = (string)typeof(Microsoft.VisualBasic.ControlChars)
            .GetField("CrLf")!.GetRawConstantValue()!;
        char tab = (char)typeof(Microsoft.VisualBasic.ControlChars)
            .GetField("Tab")!.GetRawConstantValue()!;
        return pair == "\r\n" && tab == '\t' ? x ^ pair[x & 1] : 310;
    }
}
