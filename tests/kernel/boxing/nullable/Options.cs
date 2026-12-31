using System;

namespace Independent;

public static class Options
{
    private enum Code : int { Zero }
    private struct Entry { public object Data; }

    // Keep a typed boundary between construction and boxing. Otherwise
    // Roslyn can lower (object)(int?)x directly to a box of int.
    private static object Wrap(int x) => Pack<int>(x);
    private static object Blank() => Pack<int>(null);
    private static object Pack<T>(T? item) where T : struct => item;
    private static T? Read<T>(object item) where T : struct => (T?)item;
    private static object Record(int x) => Pack<Entry>(new Entry { Data = x });

    public static int Number(int x)
    {
        object boxed = Wrap(x);
        GC.Collect();
        return (int)boxed;
    }

    public static int Missing(int x)
    {
        object boxed = Blank();
        GC.Collect();
        return boxed == null ? x : -991;
    }

    public static int Present(int x)
    {
        object boxed = x;
        int? value = (int?)boxed;
        return value.HasValue ? value.GetValueOrDefault() : -992;
    }

    public static int Absent(int x)
    {
        int? value = (int?)Blank();
        return value.HasValue ? -993 : x + value.GetValueOrDefault();
    }

    public static int Wrong(int x)
    {
        object boxed = (long)x;
        try { return ((int?)boxed).GetValueOrDefault(); }
        catch (InvalidCastException) { return -994; }
    }

    public static int WrongEnum(int x)
    {
        object boxed = x;
        try { return (int)Read<Code>(boxed).GetValueOrDefault(); }
        catch (InvalidCastException) { return -982; }
    }

    public static int WrongUnderlying(int x)
    {
        object boxed = (Code)x;
        try { return Read<int>(boxed).GetValueOrDefault(); }
        catch (InvalidCastException) { return -983; }
    }

    public static int Child(int x)
    {
        object boxed = Record(x);
        GC.Collect();
        Entry? item = (Entry?)boxed;
        return item.HasValue ? (int)item.GetValueOrDefault().Data : -995;
    }

    public static int ChildNone(int x)
    {
        object boxed = Pack<Entry>(null);
        Entry? item = Read<Entry>(boxed);
        return boxed == null && !item.HasValue ? x : -996;
    }

    public static int Copy(int x)
    {
        object boxed = Record(x);
        Entry copy = Read<Entry>(boxed).GetValueOrDefault();
        copy.Data = x + 11;
        GC.Collect();
        Entry original = (Entry)boxed;
        return (int)copy.Data - (int)original.Data;
    }

    public static int Enumeration(int x)
    {
        object boxed = Pack<Code>((Code)x);
        Code? value = Read<Code>(boxed);
        return value.HasValue ? (int)value.GetValueOrDefault() : -997;
    }

    public static int Generic(int x)
    {
        object boxed = Pack<int>(x);
        int? value = Read<int>(boxed);
        return value.HasValue ? value.GetValueOrDefault() : -998;
    }

    public static int Sweep(int x)
    {
        GC.Collect();
        return x;
    }
}
