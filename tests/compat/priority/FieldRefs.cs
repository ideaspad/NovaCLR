#nullable disable
using System;
using System.Reflection;

internal class FieldBase
{
    public int Value;
    public readonly int Initial;
    public static int Shared = 0;
    public FieldBase Next;
    internal int Hidden;

    public FieldBase(int x)
    {
        Value = Initial = x;
        Next = this;
        Hidden = ~x;
    }
}

internal sealed class FieldChild : FieldBase
{
    public int 额外;
    public FieldChild(int x) : base(x) { 额外 = ~x; }
}

internal struct FieldLeaf
{
    public int Count;
}

internal struct FieldOuter
{
    public FieldLeaf Inner;
}

public static class FieldRefCases
{
    public static int Direct(int x)
    {
        var item = new FieldBase(x);
        var path = new[] { typeof(FieldBase).GetField("Value") };
        var reference = TypedReference.MakeTypedReference(item, path);
        path[0] = null;
        __refvalue(reference, int) ^= 71;
        return unchecked(item.Value * 3 + (int)TypedReference.ToObject(reference));
    }

    public static int Inherited(int x)
    {
        var item = new FieldChild(x);
        var path = new FieldInfo[1];
        var field = item.GetType().GetField("Value");
        path[0] = field;
        if ((object)path[0] == null || path.Length != 1) return -1;
        var reference = TypedReference.MakeTypedReference(item, path);
        item.Value = ~x;
        return __refvalue(reference, int);
    }

    public static int Unicode(int x)
    {
        var item = new FieldChild(x);
        var path = new[] { typeof(FieldChild).GetField("额外") };
        var reference = TypedReference.MakeTypedReference(item, path);
        __refvalue(reference, int) ^= 37;
        return item.额外;
    }

    public static int ReadonlyField(int x)
    {
        var item = new FieldChild(x);
        var path = new[] { typeof(FieldBase).GetField("Initial") };
        var reference = TypedReference.MakeTypedReference(item, path);
        __refvalue(reference, int) ^= 31;
        return item.Initial;
    }

    public static int Nested(int x)
    {
        FieldOuter value = default;
        value.Inner.Count = x;
        object box = value;
        var path = new[] { typeof(FieldOuter).GetField("Inner"), typeof(FieldLeaf).GetField("Count") };
        var first = TypedReference.MakeTypedReference(box, path);
        var second = TypedReference.MakeTypedReference(box, path);
        __refvalue(first, int) ^= 89;
        return unchecked(__refvalue(second, int) + value.Inner.Count);
    }

    public static int Missing(int x)
    {
        var item = new FieldBase(x);
        string name = x < 0 ? "Hidden" : x == 0 ? "value" : "Absent";
        var path = new[] { typeof(FieldBase).GetField(name) };
        try { return __refvalue(TypedReference.MakeTypedReference(item, path), int); }
        catch (ArgumentException) { return 11; }
    }

    public static int NullArguments(int x)
    {
        var item = x < 0 ? null : new FieldBase(x);
        try
        {
            if (x == 0) return (object)typeof(FieldBase).GetField(null) == null ? 1 : 0;
            FieldInfo[] path = x < 0 ? new FieldInfo[0] : null;
            return __refvalue(TypedReference.MakeTypedReference(item, path), int);
        }
        catch (ArgumentNullException) { return 12; }
    }

    public static int StaticOrEmpty(int x)
    {
        var item = new FieldBase(x);
        var path = x < 0 ? new FieldInfo[0] : new[] { typeof(FieldBase).GetField("Shared") };
        try { return __refvalue(TypedReference.MakeTypedReference(item, path), int); }
        catch (ArgumentException) { return 13; }
    }

    public static int WrongOwner(int x)
    {
        var item = new FieldBase(x);
        var path = x < 0
            ? new[] { typeof(FieldChild).GetField("额外") }
            : new[] { typeof(FieldBase).GetField("Next"), typeof(FieldBase).GetField("Value") };
        try { return __refvalue(TypedReference.MakeTypedReference(item, path), int); }
        catch (MissingMemberException) { return 14; }
    }

    public static int ArrayBounds(int x)
    {
        var path = new FieldInfo[1];
        try
        {
            path[x] = typeof(FieldBase).GetField("Value");
            return (object)path[x] == null ? 0 : 1;
        }
        catch (IndexOutOfRangeException) { return 15; }
    }
}
