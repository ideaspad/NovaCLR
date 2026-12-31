using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
namespace Unrelated;
public static class Exercises {
    private static ref int Find(int[] entries, int index) {
        if ((uint)index < (uint)entries.Length) return ref entries[index];
        return ref Unsafe.NullRef<int>();
    }
    private static ref object Lookup(object[] entries, int index) {
        if (index == 0) return ref entries[0];
        return ref Unsafe.NullRef<object>();
    }
    public static int Read(int x) {
        int[] values = new int[1];
        values[0] = x;
        ref int value = ref Find(values, x < 0 ? 2 : 0);
        GC.Collect();
        return Unsafe.IsNullRef(ref value) ? x - 10 : value + 10;
    }
    public static int Objects(int x) {
        object[] values = new object[1];
        ref object location = ref Lookup(values, x > 0 ? 0 : 1);
        GC.Collect();
        if (Unsafe.IsNullRef(ref location)) return x - 5;
        if (location != null) return -12;
        location = new object();
        GC.Collect();
        return values[0] == null ? -13 : x + 5;
    }
    public static int BadResult(int x) => Find(new int[1], x);
    public static int WrongBranch(int x) {
        ref int location = ref Find(new int[1], x);
        return Unsafe.IsNullRef(ref location) ? location : x;
    }
    public static int Forward(int x) => ReadUnsafe(ref Find(new int[1], x));
    private static int ReadUnsafe(ref int location) => Unsafe.IsNullRef(ref location) ? 1 : location;
    public static int Dict(int x) {
        var map = new Dictionary<string, object>();
        map.Add("one", null);
        return map.TryGetValue(x > 0 ? "one" : "two", out var item) ? (item == null ? 2 : 3) : 4;
    }
    private ref struct Box { internal ref int Slot; public Box(ref int slot){ Slot = ref slot; } }
    public static int Default(int x) { Box b=default; return Check(ref b.Slot) + x; }
    private static int Check(ref int value) => Unsafe.IsNullRef(ref value) ? 1 : 0;
    public static int Direct(int x) { Box b=default; return Unsafe.IsNullRef(ref b.Slot) ? 1 + x : x; }
    public static int Branch(int x) { Box b=default; if (x > 0) b = new Box(ref (new int[1])[0]); return Check(ref b.Slot) + x; }
    public static int DefaultCase(int x) { Box b=default; return ReadUnsafe(ref b.Slot) + x; }
}
