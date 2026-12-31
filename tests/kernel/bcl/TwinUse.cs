extern alias left;
extern alias right;
using System;
using System.Runtime.CompilerServices;

public static class TwinUse {
    private static ref T Find<T>(T[] data, int x) {
        if (x == 0) return ref data[0];
        return ref Unsafe.NullRef<T>();
    }

    // One MemberRef under two method substitutions. Both fields are Int32.
    private static int FromLeft<T>(int x) {
        var data = new left::Twins.Cell<T>[1];
        data[0].First = 17;
        data[0].Second = 41;
        return Find(data, x).Second;
    }

    public static int Left(int x) => FromLeft<int>(x);
    public static int Unsigned(int x) => FromLeft<uint>(x);

    public static int Right(int x) {
        var data = new right::Twins.Cell<int>[1];
        data[0].Second = 59;
        return Find(data, x).Second;
    }

    public static int Plain(int x) {
        var data = new right::Twins.Plain[1];
        try {
            Find(data, x).Value = 71;
            return data[0].Value;
        } catch (NullReferenceException) {
            return data[0].Value - 1;
        }
    }

    private static int Address<T>(int x) {
        var data = new left::Twins.Cell<T>[1];
        data[0].First = 19;
        data[0].Second = 73;
        ref int field = ref Find(data, x).Second;
        data = null;
        GC.Collect();
        return ++field;
    }

    public static int LeftAddress(int x) => Address<int>(x);
    public static int UnsignedAddress(int x) => Address<uint>(x);

    public static int RightAddress(int x) {
        var data = new right::Twins.Cell<int>[1];
        data[0].Second = 83;
        ref int field = ref Find(data, x).Second;
        data = null;
        GC.Collect();
        return ++field;
    }

    private static ref int Forward<T>(left::Twins.Cell<T>[] data, int x) =>
        ref left::Twins.Access.Relay(ref Find(data, x));

    private static int ViaLeft<T>(int x) {
        ref int slot = ref Forward(new left::Twins.Cell<T>[1], x);
        slot = 91;
        GC.Collect();
        return slot;
    }

    public static int LeftRelay(int x) => ViaLeft<int>(x);
    public static int UnsignedRelay(int x) => ViaLeft<uint>(x);

    private static ref int ForwardRight(right::Twins.Cell<int>[] data, int x) =>
        ref right::Twins.Access.Relay(ref Find(data, x));

    public static int RightRelay(int x) {
        ref int slot = ref ForwardRight(new right::Twins.Cell<int>[1], x);
        slot = 92;
        GC.Collect();
        return slot;
    }
}
