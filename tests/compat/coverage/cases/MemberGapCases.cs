using System;
using System.Reflection;
using System.Runtime.InteropServices;

public class MemberGapCounter
{
    public int Value;

    public virtual int Amount
    {
        get => Value + 5;
        set => Value = value - 7;
    }

    public int this[int row, int offset]
    {
        get => Value + row * 3 - offset;
        set => Value = value ^ (row + offset * 17);
    }

    public int Measure([In] int row, string label, int scale = 5) => Value + row * scale;

    public void Reset() => Value = 0;
}

public sealed class MemberGapWriteOnly
{
    public int Value;

    public int this[int column]
    {
        set => Value = column + value;
    }
}

public sealed class MemberGapDerived : MemberGapCounter
{
    public override int Amount
    {
        get => Value * 3 - 2;
        set => Value = value + 31;
    }
}

public static class MemberGapCases
{
    public static int LocalProperty(int x)
    {
        var obj = new MemberGapCounter();
        var property = typeof(MemberGapCounter).GetProperty("Amount");
        property.SetValue(obj, x);
        return (int)property.GetValue(obj) + obj.Value;
    }

    public static int LocalIndexer(int x)
    {
        var obj = new MemberGapDerived();
        var property = typeof(MemberGapDerived).GetProperty("Item");
        var index = new object[] { x, 7 };
        property.SetValue(obj, x + 3, index);
        index[1] = x - 1;
        return (int)property.GetValue(obj, index) ^ obj.Value;
    }

    public static int LocalVirtualSlot(int x)
    {
        const BindingFlags flags = BindingFlags.Public | BindingFlags.Instance;
        var obj = new MemberGapDerived();
        var property = typeof(MemberGapCounter).GetProperty("Amount", flags);
        property.SetValue(obj, x + 1, flags, null, null, null);
        return (int)property.GetValue(obj, flags, null, null, null) - obj.Value;
    }

    public static int MethodArity(int x) =>
        typeof(MemberGapCounter).GetMethod("Measure").GetParameters().Length + x;

    public static int IndexArity(int x) =>
        typeof(MemberGapDerived).GetProperty("Item").GetIndexParameters().Length * 5 + x;

    public static int ArgumentName(int x) =>
        typeof(MemberGapCounter).GetMethod("Measure").GetParameters()[1].Name == "label" ? x + 13 : -1;

    public static int IndexPosition(int x) =>
        typeof(MemberGapDerived).GetProperty("Item").GetIndexParameters()[1].Position + x;

    public static int ArgumentFlag(int x) =>
        typeof(MemberGapCounter).GetMethod("Measure").GetParameters()[2].IsOptional ? x + 37 : -1;

    public static int ParameterType(int x)
    {
        var info = typeof(MemberGapCounter).GetMethod("Measure").GetParameters();
        return info[1].ParameterType == typeof(string) && info[2].ParameterType == typeof(int) ? x - 19 : -1;
    }

    public static int ArgumentAttributes(int x)
    {
        var info = typeof(MemberGapCounter).GetMethod("Measure").GetParameters();
        var first = info[0];
        if (!first.IsIn || first.IsOptional || first.IsOut || first.IsRetval || first.IsLcid) return -1;
        return x ^ ((int)first.Attributes * 37 + (int)info[2].Attributes);
    }

    public static int NoParameters(int x) =>
        x + typeof(MemberGapCounter).GetMethod("Reset").GetParameters().Length +
        typeof(MemberGapCounter).GetProperty("Amount").GetIndexParameters().Length;

    public static int SetterIndex(int x)
    {
        var info = typeof(MemberGapWriteOnly).GetProperty("Item").GetIndexParameters();
        return info.Length == 1 && info[0].Name == "column" && info[0].Position == 0 ? x + 29 : -1;
    }
}
