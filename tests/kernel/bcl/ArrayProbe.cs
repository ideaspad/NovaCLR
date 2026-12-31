using System;
namespace Independent;
public sealed class Box {
    public int Value;
}
public sealed class LocalArray {
    private readonly int stored;
    public LocalArray(int value) { stored = value; }
    public int Length => stored + 100;
}
public sealed class Counter {
    public int State;
    public int Step(int value) {
        State = State * 10 + value;
        return value;
    }
}
public static class Probe {
    public static int Conditional(int value) {
        int[] items = null;
        var c = new Counter();
        items?[c.Step(1)] = c.Step(2);
        items?[c.Step(3)] += c.Step(4);
        return unchecked(value + c.State);
    }

    public static int NullWrite(int value) {
        var c = new Counter();
        try { ((int[])null)[c.Step(1)] = c.Step(2) / (value & 1); }
        catch (DivideByZeroException) { return c.State + 100; }
        catch (NullReferenceException) { return c.State + 200; }
        return -1;
    }

    public static int NullRead(int value) {
        var c = new Counter();
        try { return ((int[])null)[c.Step(3)]; }
        catch (NullReferenceException) { return unchecked(value + c.State); }
    }

    public static int NullCount(int value) {
        try { return ((int[])null).Length; }
        catch (NullReferenceException) { return unchecked(value + 4); }
    }

    public static int NullReferenceWrite(int value) {
        var c = new Counter();
        try { ((object[])null)[c.Step(5)] = new Box { Value = c.Step(6) }; }
        catch (NullReferenceException) {
            GC.Collect();
            return unchecked(value + c.State);
        }
        return -1;
    }

    public static int NullReferenceRead(int value) {
        var c = new Counter();
        try { return ((string[])null)[c.Step(9)].Length; }
        catch (NullReferenceException) { return unchecked(value + c.State); }
    }

    public static int NullNarrow(int value) {
        var c = new Counter();
        try { return ((byte[])null)[c.Step(2)]; }
        catch (NullReferenceException) { return unchecked(value + c.State); }
    }

    public static int NullNative(int value) {
        var c = new Counter();
        try { ((nint[])null)[c.Step(6)] = c.Step(7); }
        catch (NullReferenceException) { return unchecked(value + c.State); }
        return -1;
    }

    public static int NullWide(int value) {
        var c = new Counter();
        try { ((double[])null)[c.Step(7)] = c.Step(8); }
        catch (NullReferenceException) { return unchecked(value + c.State); }
        return -1;
    }

    public static int ReadCount(int value) {
        System.Collections.ICollection items = new Box[value & 7];
        return items.Count;
    }

    public static int ReadLength(int value) {
        Array items = new int[value & 7];
        return items.Length;
    }

    public static int NativeConversion(int value) {
        Array items = new object[value & 7];
        return (int)items.LongLength;
    }

    public static int NullReceiver(int value) {
        System.Collections.ICollection items = value < 0 ? null : new Box[value & 7];
        try { return items.Count; }
        catch (NullReferenceException) { return -1; }
    }

    public static int Shadow(int value) {
        return new LocalArray(value).Length;
    }

    public static int Transfer(int value) {
        Box[] source = new Box[3], destination = new Box[5];
        source[1] = new Box { Value = value };
        Array.Copy(source, destination, 2);
        return destination[1].Value;
    }
    public static int Offset(int value) {
        Box[] source = new Box[3], destination = new Box[5];
        source[1] = new Box { Value = value };
        Array.Copy(source, 1, destination, 2, 1);
        return destination[2].Value;
    }
    public static int Overlap(int value) {
        Box[] items = new Box[3];
        items[0] = new Box { Value = unchecked(value + 1) };
        items[1] = new Box { Value = value };
        Array.Copy(items, 0, items, 1, 2);
        return items[2].Value;
    }
}
