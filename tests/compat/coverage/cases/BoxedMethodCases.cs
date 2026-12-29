using System;
using System.Globalization;
using System.Reflection;

public static class BoxedMethodCases
{
    public static int Identity(int value)
    {
        IConvertible box = (long)value;
        Func<IFormatProvider, int> read = box.ToInt32;
        GC.Collect();
        MethodInfo method = read.Method;
        return ReferenceEquals(read.Target, box) && ReferenceEquals(method, read.Method)
            ? method.MetadataToken ^ read(null)
            : -1;
    }

    public static int Owner(int value)
    {
        IConvertible box = value < 0 ? (IConvertible)(long)value : (IConvertible)(char)value;
        Func<IFormatProvider, int> read = box.ToInt32;
        MethodInfo method = read.Method;
        return method.DeclaringType == read.Target.GetType() && method.ReflectedType == read.Target.GetType()
            ? method.Name.Length ^ method.MetadataToken
            : 0;
    }

    public static int Module(int value)
    {
        IConvertible box = (ushort)value;
        Func<IFormatProvider, int> read = box.ToInt32;
        return read.Method.Module == typeof(ushort).Module && read.Method.DeclaringType == typeof(ushort)
            ? read.Method.MetadataToken ^ value
            : 0;
    }

    public static int Flags(int value)
    {
        IConvertible box = value != 0;
        Func<IFormatProvider, double> read = box.ToDouble;
        MethodInfo method = read.Method;
        return method.IsPrivate && method.IsFinal && method.IsVirtual && !method.IsStatic
            ? method.MetadataToken ^ value
            : 0;
    }

    public static int Returns(int value)
    {
        IConvertible box = (byte)value;
        Func<IFormatProvider, ulong> read = box.ToUInt64;
        return read.Method.ReturnType == typeof(ulong)
            ? read.Method.MetadataToken ^ (int)read(null)
            : 0;
    }

    public static int Distinct(int value)
    {
        IConvertible a = (long)value;
        IConvertible b = (long)value;
        IConvertible c = value;
        Func<IFormatProvider, int> first = a.ToInt32;
        Func<IFormatProvider, int> second = b.ToInt32;
        Func<IFormatProvider, int> third = c.ToInt32;
        GC.Collect();
        return first.Method == second.Method && first.Method != third.Method &&
            !ReferenceEquals(first.Target, second.Target) && first.Method.HasSameMetadataDefinitionAs(second.Method)
            ? first.Method.MetadataToken ^ third.Method.MetadataToken
            : 0;
    }

    public static int Last(int value)
    {
        IConvertible a = value;
        IConvertible b = (short)value;
        Func<IFormatProvider, int> first = a.ToInt32;
        Func<IFormatProvider, int> second = b.ToInt32;
        var both = first + second;
        GC.Collect();
        return both.Method == second.Method && ReferenceEquals(both.Target, b)
            ? both.Method.MetadataToken ^ both(NumberFormatInfo.InvariantInfo)
            : 0;
    }

    private delegate int ReadInt32(IFormatProvider provider);

    public static int Named(int value)
    {
        IConvertible box = (double)value;
        ReadInt32 named = box.ToInt32;
        Func<IFormatProvider, int> same = box.ToInt32;
        Func<IFormatProvider, long> other = box.ToInt64;
        return ReferenceEquals(named.Target, same.Target) && ReferenceEquals(named.Method, same.Method) &&
            named.Method != other.Method && named.Method.Module == ((MemberInfo)named.Method.DeclaringType).Module
            ? named.Method.MetadataToken ^ other.Method.MetadataToken ^ value
            : 0;
    }

    public static int Invalid(int value)
    {
        IConvertible box = (char)value;
        Func<IFormatProvider, double> read = box.ToDouble;
        var method = read.Method;
        try
        {
            return (int)read(null);
        }
        catch (InvalidCastException error)
        {
            GC.Collect();
            return method == read.Method && ReferenceEquals(box, read.Target)
                ? method.MetadataToken ^ error.HResult ^ value
                : 0;
        }
    }

    private static Func<IFormatProvider, int> saved;
    private static MethodInfo snapshot;
    private static WeakReference observer;

    internal static int Save(int value)
    {
        IConvertible box = (long)value;
        saved = box.ToInt32;
        snapshot = saved.Method;
        observer = new WeakReference(saved.Target);
        return snapshot.MetadataToken;
    }

    internal static int Restore(int value)
    {
        GC.Collect();
        return ReferenceEquals(observer.Target, saved.Target) && saved.Method == snapshot
            && snapshot.DeclaringType == typeof(long)
            && saved.Target.GetType() == typeof(long) ? saved(null) ^ value : 0;
    }

    internal static int Drop(int value)
    {
        saved = null;
        GC.Collect();
        return snapshot.MetadataToken ^ value;
    }

    internal static int Read(int value)
    {
        GC.Collect();
        return saved == null && !observer.IsAlive && snapshot.DeclaringType == typeof(long)
            && snapshot.ReturnType == typeof(int)
            ? snapshot.MetadataToken ^ value
            : 0;
    }
}
