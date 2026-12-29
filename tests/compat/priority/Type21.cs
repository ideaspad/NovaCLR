using System;
using System.Diagnostics.Tracing;
using System.Runtime.CompilerServices;

public static class Type21Cases
{
    public static int NamedEnum(int x)
    {
        Type type = x < 0 ? typeof(DayOfWeek) : typeof(EventKeywords);
        string name = type.Name;
        string full = type.FullName!;
        string space = type.Namespace!;
        if (!type.IsEnum || !type.IsValueType || full != space + "." + name) return -101;
        return unchecked(x * 31 + name.Length * 7 + space.Length + name[x & 3]);
    }

    public static int NestedEnum(int x)
    {
        Type type = typeof(Environment.SpecialFolder);
        if (type.FullName != "System.Environment+SpecialFolder" || type.Namespace != "System") return -102;
        if (type.Name != "SpecialFolder" || !type.IsEnum || !type.IsValueType) return -103;
        return x ^ type.FullName[x & 15];
    }

    public static int StringOwner(int x)
    {
        Type type = typeof(CompilerFeatureRequiredAttribute);
        if (type.IsEnum || type.IsValueType || type.Namespace != "System.Runtime.CompilerServices") return -104;
        var field = type.GetField(x < 0 ? "RefStructs" : "RequiredMembers")!;
        string value = (string)field.GetRawConstantValue()!;
        return unchecked(type.Name.Length * 31 + type.FullName!.Length + value.Length + x);
    }

    public static int Signedness(int x)
    {
        Type type = x < 0 ? typeof(long) : typeof(ulong);
        object raw = type.GetField("MaxValue")!.GetRawConstantValue()!;
        Type actual = raw.GetType();
        if (actual.IsEnum || !actual.IsValueType || actual.Name != type.Name) return -105;
        return unchecked(actual.FullName!.Length * 97 + actual.Name[0] + x);
    }

    public static int EnumAndRaw(int x)
    {
        Type type = typeof(DayOfWeek);
        var field = type.GetField(x < 0 ? "Sunday" : "Friday")!;
        Type boxed = field.GetValue(null)!.GetType();
        Type raw = field.GetRawConstantValue()!.GetType();
        if (!boxed.IsEnum || raw.IsEnum || boxed.Name != type.Name || raw.FullName != "System.Int32") return -106;
        return x ^ (boxed.Name.Length * 31 + raw.Name.Length);
    }

    public static int NonEnumValue(int x)
    {
        Type type = x < 0 ? typeof(TimeSpan) : typeof(int);
        if (type.IsEnum || !type.IsValueType || type.Namespace != "System") return -107;
        return unchecked(x * 37 + type.FullName!.Length + type.Name[x & 3]);
    }

    public static int BuiltIns(int x)
    {
        Type type = x < 0 ? typeof(string) : typeof(object);
        if (type.IsValueType || type.IsEnum || !typeof(bool).IsValueType) return -108;
        if (typeof(string) != "text".GetType()) return -109;
        return x ^ type.Name[0] ^ typeof(bool).FullName!.Length;
    }

    public static int NarrowPrimitives(int x)
    {
        Type first = x < 0 ? typeof(sbyte) : typeof(byte);
        Type second = x < 0 ? typeof(short) : typeof(ushort);
        if (first.IsEnum || second.IsEnum || !first.IsValueType || !second.IsValueType) return -110;
        return x ^ (first.Name.Length * 23 + second.Name.Length);
    }

    public static int RealPrimitives(int x)
    {
        Type first = x < 0 ? typeof(float) : typeof(double);
        if (first.IsEnum || !first.IsValueType || first.Namespace != "System") return -111;
        return x ^ first.Name[0];
    }

    public static int StructOwners(int x)
    {
        Type type = x < 0 ? typeof(System.Reflection.Metadata.SequencePoint)
                          : typeof(System.Runtime.InteropServices.ComTypes.TYPEATTR);
        if (type.IsEnum || !type.IsValueType) return -112;
        return x ^ type.Name.Length ^ (type.Namespace!.Length * 7);
    }

    public static int ByteOwners(int x)
    {
        Type type = x < 0 ? typeof(System.Buffers.StandardFormat)
                          : typeof(System.Reflection.Metadata.SignatureHeader);
        if (type.IsEnum || !type.IsValueType) return -113;
        return x ^ type.FullName!.Length ^ type.Name[x & 3];
    }
}
