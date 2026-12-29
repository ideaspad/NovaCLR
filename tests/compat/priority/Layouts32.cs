using System;
using System.Runtime.InteropServices;
#pragma warning disable CS0618

[StructLayout(LayoutKind.Explicit, Pack = 1, Size = 13)]
internal struct LayoutWord32
{
    [FieldOffset(0)] internal long Payload;
    [FieldOffset(0)] internal int Lower;
    [FieldOffset(4)] internal int Upper;
    [FieldOffset(9)] internal int Last;
}

[StructLayout(LayoutKind.Sequential)]
internal struct LayoutLeaf32
{
    internal object Item;
    internal string Text;
    internal int[] Items;
}

[StructLayout(LayoutKind.Explicit, Size = 48)]
internal struct LayoutRecord32
{
    [FieldOffset(0)] internal object Owner;
    [FieldOffset(8)] internal LayoutLeaf32 Child;
    [FieldOffset(32)] internal LayoutWord32 Number;
    [FieldOffset(32)] internal int NumberLow;
}

internal struct LayoutOuter32
{
    internal int Prefix;
    internal LayoutRecord32 Record;
}

public static class Layouts32Cases
{
    private static int Mix(int left, int right) => unchecked(left * 31 + right);

    public static int OverlayArray(int x)
    {
        var words = new LayoutWord32[3];
        words[1].Payload = ((long)x << 32) | 0x01020304;
        words[1].Last = x + 1;
        words[2] = words[1];
        words[2].Lower ^= x;
        var snapshot = words[2];
        words[2] = default;
        return Mix(words[1].Lower, Mix(snapshot.Lower, Mix(snapshot.Upper, snapshot.Last))) + words[2].Last;
    }

    public static int ExplicitCopy(int x)
    {
        LayoutRecord32 value = default;
        value.Owner = (object)(x + 3);
        value.Child.Item = (object)x;
        value.Child.Text = "kept";
        value.Child.Items = new int[1];
        value.Child.Items[0] = x + 7;
        value.Number.Lower = x + 2;
        var copy = value;
        value = default;
        GC.Collect();
        return Mix((int)copy.Owner, Mix((int)copy.Child.Item,
            Mix(copy.Child.Text.Length, Mix(copy.Child.Items[0], copy.NumberLow))));
    }

    public static int NestedArrayRoots(int x)
    {
        var values = new LayoutOuter32[2];
        values[1].Record.Owner = (object)x;
        values[1].Record.Child.Items = new int[2];
        values[1].Record.Child.Items[1] = x + 4;
        values[1].Record.Child.Text = "ok";
        values[1].Prefix = x + 2;
        values[0] = values[1];
        values[1] = default;
        GC.Collect();
        var copy = values[0];
        return Mix(copy.Prefix, Mix((int)copy.Record.Owner, copy.Record.Child.Items[1] + copy.Record.Child.Text.Length));
    }

    public static int BoxedValueRoot(int x)
    {
        LayoutRecord32 value = default;
        value.Child.Item = (object)(x + 1);
        value.Number.Payload = (long)x << 32;
        object boxed = value;
        value = default;
        GC.Collect();
        var copy = (LayoutRecord32)boxed;
        return Mix((int)copy.Child.Item, copy.Number.Upper);
    }

    public static int SequentialRoot(int x)
    {
        LayoutLeaf32 item = default;
        item.Item = (object)x;
        item.Items = new int[1];
        item.Items[0] = ~x;
        GC.Collect();
        return Mix((int)item.Item, item.Items[0]);
    }

    public static int StringWrapper(int x)
    {
        string s = x == 0 ? null : "abc";
        var b = new BStrWrapper(s);
        var c = new BStrWrapper((object)s);
        return b.WrappedObject == c.WrappedObject ? x : ~x;
    }

    public static int WrongString(int x)
    {
        try { return new BStrWrapper((object)x).WrappedObject.Length; }
        catch (InvalidCastException) { return x; }
    }

    public static int ErrorCodes(int x)
    {
        var direct = new ErrorWrapper(x);
        var boxed = new ErrorWrapper((object)x);
        return Mix(direct.ErrorCode, boxed.ErrorCode);
    }

    public static int ExceptionError(int x)
    {
        var ex = new InvalidOperationException("sample");
        var fromException = new ErrorWrapper(ex);
        var fromNull = new ErrorWrapper((Exception)null);
        return Mix(fromException.ErrorCode ^ x, fromNull.ErrorCode);
    }

    public static int WrongError(int x)
    {
        try { return new ErrorWrapper((object)"invalid").ErrorCode; }
        catch (ArgumentException) { return ~x; }
    }

    public static int Currency(int x)
    {
        decimal amount = (decimal)x / 100m;
        var direct = new CurrencyWrapper(amount);
        var boxed = new CurrencyWrapper((object)amount);
        return direct.WrappedObject == boxed.WrappedObject ? (int)(direct.WrappedObject * 100m) : x ^ 3;
    }

    public static int WrongCurrency(int x)
    {
        try { return (int)new CurrencyWrapper((object)x).WrappedObject; }
        catch (ArgumentException) { return x; }
    }

    public static int ObjectWrappers(int x)
    {
        var u = new UnknownWrapper((object)x);
        var v = new VariantWrapper((object)(x + 1));
        GC.Collect();
        return Mix((int)u.WrappedObject, (int)v.WrappedObject);
    }

    public static int SignalAlias(int x)
    {
        var a = new PosixSignalContext((PosixSignal)x);
        var b = a;
        b.Cancel = !a.Cancel && (x & 1) == 1;
        return Mix((int)b.Signal, a.Cancel ? 2 : 3);
    }

    public static int Collector(int x)
    {
        var collector = new HandleCollector("handles", 3, 9);
        var alias = collector;
        alias.Add();
        collector.Add();
        alias.Remove();
        var other = new HandleCollector(null, 7);
        return Mix(x, Mix(collector.Count, Mix(collector.InitialThreshold, Mix(alias.MaximumThreshold,
            Mix(collector.Name.Length, Mix(other.MaximumThreshold, other.Name.Length))))));
    }

    public static int CollectorRange(int x)
    {
        try { return new HandleCollector("x", x, 7).InitialThreshold; }
        catch (ArgumentOutOfRangeException) { return 11; }
        catch (ArgumentException) { return 23; }
    }

    public static int CollectorUnderflow(int x)
    {
        var collector = new HandleCollector("x", 5);
        try { collector.Remove(); return 1; }
        catch (InvalidOperationException) { return Mix(x, collector.Count); }
    }

    public static int NativeFields(int x)
    {
        LayoutNative32 value = default;
        value.Signed = (nint)((long)x << 17);
        value.Unsigned = (nuint)(uint)x;
        var items = new LayoutNative32[2];
        items[1] = value;
        value = default;
        return Mix((int)((long)items[1].Signed >> 17), (int)items[1].Unsigned);
    }

    private static int ReadAcrossCollection(ref int value)
    {
        GC.Collect();
        value++;
        return value;
    }

    public static int InteriorRoot(int x)
    {
        var storage = new LayoutOuter32[1];
        storage[0].Record.Child.Item = (object)x;
        storage[0].Record.Number.Lower = x ^ 77;
        int result = ReadAcrossCollection(ref storage[0].Record.NumberLow);
        return Mix(result, (int)storage[0].Record.Child.Item);
    }

    public static int CollectorPromotion(int x)
    {
        var collector = new HandleCollector("track", 0);
        int before = GC.CollectionCount(0);
        collector.Add();
        collector.Add();
        collector.Add();
        int after = GC.CollectionCount(0);
        return after > before && collector.Count == 3 ? x : ~x;
    }

    public static int CollectorBadMax(int x)
    {
        try { return new HandleCollector(null, 0, -1).MaximumThreshold; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "maximumThreshold" ? x : ~x; }
    }

    public static int NullWrappers(int x)
    {
        var b = new BStrWrapper((object)null);
        var u = new UnknownWrapper(null);
        var v = new VariantWrapper(null);
        return b.WrappedObject == null && u.WrappedObject == null && v.WrappedObject == null ? x : ~x;
    }
}

internal struct LayoutNative32
{
    internal nint Signed;
    internal nuint Unsigned;
}

internal delegate int LayoutReader32();

internal class LayoutOwner32
{
    internal int Value;
    internal int Read() => Value;
}

[StructLayout(LayoutKind.Explicit)]
internal struct LayoutHandle32
{
    [FieldOffset(0)] internal LayoutReader32 Reader;
    [FieldOffset(8)] internal LayoutOwner32 Owner;
    [FieldOffset(16)] internal int Tail;
}

public static class MoreLayout32Cases
{
    private static LayoutHandle32 Make(int n)
    {
        var owner = new LayoutOwner32 { Value = n };
        return new LayoutHandle32 { Reader = owner.Read, Owner = owner, Tail = n + 5 };
    }

    public static int DelegateRoot(int x)
    {
        var record = Make(x);
        record.Owner = null;
        GC.Collect();
        return record.Reader() ^ record.Tail;
    }

    public static int ArrayDelegateRoot(int x)
    {
        var storage = new LayoutHandle32[3];
        storage[2] = Make(x);
        storage[2].Owner = null;
        GC.Collect();
        return storage[2].Reader() ^ storage[2].Tail;
    }

    public static int RecordObjectRoot(int x)
    {
        LayoutHandle32 value = default;
        value.Owner = new LayoutOwner32 { Value = x };
        GC.Collect();
        return value.Owner.Read();
    }

    public static int WrapperArray(int x)
    {
        var u = new UnknownWrapper(new int[] { x });
        var v = new VariantWrapper((object)x);
        GC.Collect();
        return ((int[])u.WrappedObject)[0] + (int)v.WrappedObject;
    }

    public static int ErrorParam(int x)
    {
        try { return new ErrorWrapper((object)null).ErrorCode; }
        catch (ArgumentException e) { return e.ParamName == "errorCode" ? x : ~x; }
    }

    public static int CollectParam(int x)
    {
        try { return new HandleCollector("x", 3, 2).InitialThreshold; }
        catch (ArgumentException e) { return e.ParamName == "initialThreshold" ? x : ~x; }
    }

    public static int CountRecovery(int x)
    {
        var v = new HandleCollector(null, 0, 0);
        try { v.Remove(); }
        catch (InvalidOperationException) { v.Add(); }
        return v.Count + x;
    }
}
