using System;
using System.ComponentModel;
using System.Runtime.CompilerServices;

public static class EventAttributesCases
{
    public static int Dynamic(int x)
    {
        var flags = new bool[3];
        flags[0] = x < 0;
        flags[2] = x != 0;
        var attr = new DynamicAttribute(flags);
        var list = attr.TransformFlags;
        flags[1] = !flags[0];
        list[2] = !list[2];
        return list.Count + (list[0] ? 4 : 0) + (list[1] ? 8 : 0)
            + (flags[2] ? 16 : 0) + (list.IsReadOnly ? 32 : 0) + (list == attr.TransformFlags ? 64 : 0);
    }

    public static int Defaults(int x)
    {
        var flags = new DynamicAttribute().TransformFlags;
        var empty = new DynamicAttribute(new bool[0]).TransformFlags;
        return (flags[0] ? 1 : 0) + flags.Count * 2 + empty.Count * 4 + x;
    }

    public static int RejectNull(int x)
    {
        try { return new DynamicAttribute(null).TransformFlags.Count; }
        catch (ArgumentNullException) { return x ^ 37; }
    }

    public static int RejectIndex(int x)
    {
        var flags = new DynamicAttribute().TransformFlags;
        try { return flags[x] ? 1 : 0; }
        catch (ArgumentOutOfRangeException) { return x ^ 67; }
    }

    public static int Compare(int x)
    {
        string name = x < 0 ? null : x == 0 ? string.Empty : "Changed";
        var a = new DefaultEventAttribute(name);
        var b = new DefaultEventAttribute(name == null ? null : new string(name.ToCharArray()));
        var empty = DefaultEventAttribute.Default;
        return (a.Equals(b) ? 1 : 0) + (empty.Name == null ? 2 : 0) + (a.Equals(empty) ? 4 : 0)
            + (a.Equals(null) ? 8 : 0) + (a.GetHashCode() == b.GetHashCode() ? 16 : 0)
            + (name != null && a.GetHashCode() == name.GetHashCode() ? 32 : 0)
            + (empty == DefaultEventAttribute.Default ? 64 : 0) + (a == b ? 128 : 0);
    }

    public static int Events(int x)
    {
        var empty = EventArgs.Empty;
        var first = new EventArgs();
        var second = new EventArgs();
        GC.Collect();
        return x ^ ((first == second ? 1 : 0) + (empty == EventArgs.Empty ? 2 : 0)
            + (first == EventArgs.Empty ? 4 : 0) + (second == null ? 8 : 0));
    }
}
