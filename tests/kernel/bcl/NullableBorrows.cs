using System;

using System.Runtime.CompilerServices;
namespace Unrelated;
public static class Exercises {
    private static ref T Find<T>(T[] entries, int index) {
        if ((uint)index < (uint)entries.Length) return ref entries[index];
        return ref Unsafe.NullRef<T>();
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
        ref object location = ref Find(values, x > 0 ? 0 : 1);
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
    private static int Relay(ref int value) => ReadUnsafe(ref value);
    public static int Second(int x) {
        int[] data = new int[1];
        data[0] = x;
        int first = ReadUnsafe(ref data[0]);
        return first + Relay(ref Find(data, x));
    }

    public static int Local(int x) {
        ref int location = ref Unsafe.NullRef<int>();
        int[] data = new int[1];
        data[0] = x - 4;
        if (x > 0) location = ref data[0];
        if (!Unsafe.IsNullRef(ref location)) return location + 20;
        return x;
    }

    public static int Immediate(int x) {
        try { return Unsafe.IsNullRef(ref Unsafe.NullRef<int>()) ? x + 2 : x - 8; }
        finally { x++; }
    }

    public static int Stale(int x) {
        int[] data = new int[1];
        ref int value = ref Find(data, 0);
        if (Unsafe.IsNullRef(ref value)) return x;
        value = ref Find(data, x);
        return value;
    }

    private static int Use(ref int value) => value;
    public static int Sink(int x) => Use(ref Find(new int[1], x));

    public static int Different(int x) {
        int[] data = new int[1];
        ref int a = ref Find(data, 0);
        ref int b = ref Find(data, x);
        if (Unsafe.IsNullRef(ref a)) return x;
        return b;
    }

    private static bool IsNullRef(ref int ignored) => false;
    public static int Foreign(int x) {
        ref int value = ref Find(new int[1], x);
        return IsNullRef(ref value) ? x : value;
    }

    public static int Write(int x) {
        int[] data = new int[1];
        data[0] = 23;
        Find(data, x) = 31;
        return data[0];
    }

    public static int ReadItem(int x) {
        ref object item = ref Find(new object[1], x);
        GC.Collect();
        return item == null ? 37 : -1;
    }

    public static int WriteItem(int x) {
        object[] data = new object[1];
        Find(data, x) = new object();
        GC.Collect();
        return data[0] == null ? -1 : 41;
    }

    public static int DirectWrite(int x) {
        Unsafe.NullRef<int>() = x;
        return 0;
    }

    // An ordinary read does not confer a grant to another intrinsic.
    public static int Restricted(int x) {
        int[] data = new int[1];
        ref int value = ref Find(data, x);
        return Unsafe.AreSame(ref value, ref data[0]) ? 1 : 0;
    }

    private struct Pair {
        public int First;
        public int Second;
        public object Item;
    }

    public static int FieldRead(int x) {
        var data = new Pair[1];
        data[0].First = 7;
        data[0].Second = 29;
        return Find(data, x).Second;
    }

    public static int FieldWrite(int x) {
        var data = new Pair[1];
        Find(data, x).Second = 43;
        return data[0].Second - data[0].First;
    }

    public static int FieldObject(int x) {
        var data = new Pair[1];
        ref Pair target = ref Find(data, x);
        target.Item = new object();
        GC.Collect();
        return target.Item == null ? -1 : 47;
    }

    public static int FieldCatch(int x) {
        var data = new Pair[1];
        try {
            Find(data, x).Second = ++data[0].First;
            return data[0].First * 10 + data[0].Second;
        } catch (NullReferenceException) {
            return data[0].First * 100 + data[0].Second;
        }
    }

    public static int ExternalField(int x) {
        var data = new ValueTuple<int, int>[1];
        return Find(data, x).Item2;
    }

    public static int ExternalWrite(int x) {
        var data = new ValueTuple<int, object>[1];
        ref var target = ref Find(data, x);
        target.Item2 = new object();
        GC.Collect();
        return target.Item2 == null ? -1 : 53;
    }

    public static int AddressZero(int x) =>
        Unsafe.IsNullRef(ref Find(new Pair[1], x).First) ? 1 : 2;

    public static int AddressNext(int x) =>
        Unsafe.IsNullRef(ref Find(new Pair[1], x).Second) ? 1 : 2;

    public static int AddressPass(int x) {
        var data = new Pair[1];
        data[0].Second = 41;
        return Use(ref Find(data, x).Second);
    }

    private static ref int Project(ref Pair value) => ref value.Second;
    private static ref readonly int View(in Pair value) => ref value.Second;

    public static int AddressReturn(int x) {
        var data = new Pair[1];
        data[0].Second = 42;
        ref int slot = ref Project(ref Find(data, x));
        data = null;
        GC.Collect();
        return Use(ref slot);
    }

    public static int AddressLocal(int x) {
        Pair local = default;
        ref Pair owner = ref (x == 0 ? ref local : ref Unsafe.NullRef<Pair>());
        ref int slot = ref Project(ref owner);
        GC.Collect();
        slot = 45;
        return local.Second;
    }

    public static int AddressView(int x) {
        var data = new Pair[1];
        ref readonly int slot = ref View(in Find(data, x));
        data[0].Second = 43;
        GC.Collect();
        return slot;
    }

    private static ref readonly Pair ReadOnlyFind(Pair[] data, int x) {
        if (x == 0) return ref data[0];
        return ref Unsafe.NullRef<Pair>();
    }

    public static int AddressControlled(int x) {
        var data = new Pair[1];
        data[0].Second = 44;
        ref readonly Pair owner = ref ReadOnlyFind(data, x);
        ref readonly int slot = ref owner.Second;
        data = null;
        GC.Collect();
        return slot;
    }

    public static int AddressObject(int x) {
        ref object slot = ref Find(new Pair[1], x).Item;
        slot = new object();
        GC.Collect();
        return slot == null ? -1 : 46;
    }

    public static int AddressNested(int x) {
        var data = new ValueTuple<int, Pair>[1];
        ref int slot = ref Find(data, x).Item2.Second;
        slot = 47;
        GC.Collect();
        return data[0].Item2.Second;
    }

    public static int AddressOrder(int x) {
        var data = new Pair[1];
        try {
            ref int slot = ref Find(data, x).Second;
            slot = ++data[0].First;
            return data[0].First * 10 + data[0].Second;
        } catch (NullReferenceException) {
            return data[0].First * 100 + data[0].Second;
        }
    }

    private static ref int FromChoice(Pair[] data, int x) {
        ref Pair owner = ref (x == 0 ? ref data[0] : ref Unsafe.NullRef<Pair>());
        return ref owner.Second;
    }

    private static ref readonly int ReadChoice(Pair[] data, int x) {
        ref Pair owner = ref (x != 0 ? ref Unsafe.NullRef<Pair>() : ref data[0]);
        return ref owner.Second;
    }

    public static int AddressChoice(int x) {
        ref int field = ref FromChoice(new Pair[1], x);
        field = 87;
        GC.Collect();
        return field;
    }

    public static int AddressReadChoice(int x) {
        var data = new Pair[1];
        data[0].Second = 90;
        ref readonly int field = ref ReadChoice(data, x);
        data = null;
        GC.Collect();
        return field;
    }

    private static ref int FromCallee(Pair[] data, int x) => ref Find(data, x).Second;
    private static ref int RelayField(ref Pair value) => ref Project(ref value);
    private static ref int ForwardField(Pair[] data, int x) => ref RelayField(ref Find(data, x));

    public static int AddressCallee(int x) {
        ref int field = ref FromCallee(new Pair[1], x);
        field = 88;
        GC.Collect();
        return field;
    }

    public static int AddressRelay(int x) {
        ref int field = ref ForwardField(new Pair[1], x);
        field = 89;
        GC.Collect();
        return field;
    }

    private static ref Pair Select(int x, ref Pair first, ref Pair second) =>
        ref (x == 0 ? ref first : ref second);

    private static ref int Swapped(ref Pair a, ref Pair b, int x) =>
        ref Project(ref Select(x, ref b, ref a));

    public static int AddressStable(int x) {
        var data = new Pair[2];
        data[0].Second = 70;
        data[1].Second = 71;
        ref int field = ref Swapped(ref data[0], ref data[1], x);
        data = null;
        GC.Collect();
        return field;
    }

    private static ref int CycleA(ref Pair value, int x) {
        if (x == 0) return ref value.Second;
        return ref CycleB(ref value);
    }

    private static ref int CycleB(ref Pair value) => ref CycleA(ref value, 0);

    public static int Cycle(int x) {
        var data = new Pair[1];
        data[0].Second = 99;
        return CycleA(ref data[0], x);
    }

    public static int RestrictedAlias(int x) {
        var data = new Pair[1];
        ref Pair owner = ref Find(data, x);
        try {
            ref int field = ref owner.Second;
            field = 1;
        } catch (NullReferenceException) {
            return Unsafe.AreSame(ref owner, ref data[0]) ? 2 : 3;
        }
        return data[0].Second;
    }
}
