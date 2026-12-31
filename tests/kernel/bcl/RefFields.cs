using System;
using System.Runtime.CompilerServices;

namespace Unrelated;

public static class Exercises {
    private ref struct Slot {
        internal ref int Number;
        public Slot(ref int number) { Number = ref number; }
    }

    private static int ReadOr(ref int value) => Unsafe.IsNullRef(ref value) ? 1 : value;
    private static int Relay(ref int value) => ReadOr(ref value);

    public static int Empty(int x) {
        Slot s = default;
        return ReadOr(ref s.Number) + x;
    }

    public static int Assigned(int x) {
        int[] data = new int[1];
        data[0] = x;
        Slot s = new(ref data[0]);
        GC.Collect();
        return ReadOr(ref s.Number) + x;
    }

    public static int Chosen(int x) {
        Slot s = default;
        if (x > 0) {
            int[] data = new int[1];
            data[0] = x - 3;
            s = new Slot(ref data[0]);
        }
        GC.Collect();
        return Relay(ref s.Number) + x;
    }

    public static int Rebound(int x) {
        Slot s = default;
        int old = ReadOr(ref s.Number);
        int[] data = new int[1];
        data[0] = x;
        s.Number = ref data[0];
        return old + ReadOr(ref s.Number);
    }

    public static int Reset(int x) {
        int[] data = new int[1];
        data[0] = x;
        Slot s = new(ref data[0]);
        int old = ReadOr(ref s.Number);
        s = default;
        return old - ReadOr(ref s.Number);
    }

    public static int Mixed(int x) {
        Slot s = default;
        int[] data = new int[1];
        data[0] = x;
        int first = ReadOr(ref data[0]);
        return first + Relay(ref s.Number);
    }

    public static int FrameAddress(int x) {
        int local = x - 1;
        return ReadOr(ref x) + ReadOr(ref local);
    }

    private static int _counter;

    public static int StaticAddress(int x) {
        _counter = x;
        return ReadOr(ref _counter);
    }

    private ref struct Cell {
        internal ref object Item;
        public Cell(ref object item) { Item = ref item; }
    }

    private static int Contents(ref object item) {
        if (Unsafe.IsNullRef(ref item)) return 10;
        return item == null ? 20 : 30;
    }

    public static int ObjectAddress(int x) {
        Cell empty = default;
        object[] data = new object[1];
        Cell cell = new(ref data[0]);
        int a = Contents(ref empty.Item);
        int b = Contents(ref cell.Item);
        data[0] = new object();
        GC.Collect();
        return x + 100 * a + 10 * b + Contents(ref cell.Item);
    }
}
