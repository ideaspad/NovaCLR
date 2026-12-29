using System;
using System.Reflection;
using System.Runtime.CompilerServices;

public static class CompilerNames20Cases
{
    // Keep the two lookups explicit so each call site can be inspected in IL.
    public static int RefStructs(int x)
    {
        var field = typeof(CompilerFeatureRequiredAttribute).GetField("RefStructs")!;
        var name = (string)field.GetValue(null)!;
        return unchecked(x * 31 + name.Length * 17 + name[x & 7]);
    }

    public static int RequiredMembers(int x)
    {
        var field = typeof(CompilerFeatureRequiredAttribute).GetField("RequiredMembers")!;
        var name = (string)field.GetValue(null)!;
        return unchecked(x * 37 + name.Length * 13 + name[name.Length - 1 - (x & 7)]);
    }

    public static int Flags(int x)
    {
        var type = typeof(CompilerFeatureRequiredAttribute);
        var field = type.GetField(x < 0 ? "RefStructs" : "RequiredMembers")!;
        FieldAttributes flags = field.Attributes;
        return (int)flags ^ (field.IsLiteral ? 1 : 2) ^ (field.IsStatic ? 4 : 8) ^
            (field.IsInitOnly ? 16 : 32) ^ x;
    }

    public static int Feature(int x)
    {
        var field = typeof(CompilerFeatureRequiredAttribute)
            .GetField(x < 0 ? "RequiredMembers" : "RefStructs")!;
        string value = (string)field.GetValue(null)!;
        string raw = (string)field.GetRawConstantValue()!;
        var attribute = new CompilerFeatureRequiredAttribute(value) { IsOptional = x == 0 };
        return attribute.FeatureName == raw ? x ^ value.Length ^ (attribute.IsOptional ? 17 : 0) : -501;
    }

    public static int Repeat(int x)
    {
        var field = typeof(CompilerFeatureRequiredAttribute)
            .GetField(x < 0 ? "RefStructs" : "RequiredMembers")!;
        object first = field.GetValue(null)!;
        object second = field.GetValue(null)!;
        object raw = field.GetRawConstantValue()!;
        int aliases = (ReferenceEquals(first, second) ? 1 : 0) | (ReferenceEquals(second, raw) ? 2 : 0);
        return (string)first == (string)raw ? x ^ (aliases << 8) ^ ((string)second).Length : -503;
    }

    public static int Missing(int x)
    {
        var type = typeof(CompilerFeatureRequiredAttribute);
        return type.GetField(x < 0 ? "refstructs" : "RequiredMember") is null ? x ^ 41 : -502;
    }
}
