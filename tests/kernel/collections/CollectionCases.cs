using System;
using System.Collections;
using System.Collections.Generic;

namespace CollectionCases;

public static class Workload
{
    private sealed class Item
    {
        public int Value;
    }

    private struct Payload
    {
        public Item Link;
    }

    private struct Packet
    {
        public int Delta;
        public Payload Data;
    }

    private static Packet Make(int value) =>
        new Packet { Delta = 1, Data = new Payload { Link = new Item { Value = value } } };

    private static int disposed;

    private sealed class ReferenceCursor : IEnumerable<Packet>, IEnumerator<Packet>
    {
        public Packet Data;
        private int position;
        public IEnumerator<Packet> GetEnumerator() => this;
        IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
        public bool MoveNext() => ++position == 1;
        public Packet Current => Data;
        object IEnumerator.Current => Current;
        public void Reset() => position = 0;
        public void Dispose() => ++disposed;
    }

    private struct ValueCursor : IEnumerable<Packet>, IEnumerator<Packet>
    {
        public Packet Data;
        private int position;
        public IEnumerator<Packet> GetEnumerator() => this;
        IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
        public bool MoveNext() => ++position == 1;
        public Packet Current => Data;
        object IEnumerator.Current => Current;
        public void Reset() => position = 0;
        public void Dispose() => ++disposed;
    }

    private static int Sum(IEnumerable<Packet> input, int start)
    {
        int total = start;
        foreach (var packet in input)
        {
            GC.Collect();
            total = checked(total + packet.Data.Link.Value + packet.Delta);
        }
        return total;
    }

    public static int Empty(int value) => Sum(new List<Packet>(), value);

    public static int One(int value)
    {
        ICollection<Packet> list = new List<Packet>();
        list.Add(Make(value));
        return Sum(list, 0);
    }

    public static int ListFault(int value)
    {
        ICollection<Packet> list = new List<Packet>();
        list.Add(Make(1));
        try { return Sum(list, value); }
        catch (OverflowException) { return 41; }
    }

    private static int MutatingSum(ICollection<Packet> input, int value)
    {
        int sum = 0;
        foreach (var item in input)
        {
            sum += item.Delta;
            if (value < 0) input.Add(item);
        }
        return sum;
    }

    public static int MixedWrite(int value)
    {
        ICollection<Packet> list = new List<Packet>();
        list.Add(Make(1));
        try { return MutatingSum(list, value); }
        catch (InvalidOperationException) { return 43; }
    }

    public static int Repeated(int value)
    {
        ICollection<Packet> list = new List<Packet>();
        list.Add(Make(value));
        int first = Sum(list, 0);
        list.Add(Make(1));
        return first + Sum(list, 0);
    }

    public static int Alternate(int value)
    {
        disposed = 0;
        int first = Sum(new ReferenceCursor { Data = Make(value) }, 0);
        int second = Sum(new ValueCursor { Data = Make(value + 1) }, 0);
        return 10000 * disposed + 100 * first + second;
    }

    public static int CursorFault(int value)
    {
        disposed = 0;
        try { return Sum(new ReferenceCursor { Data = Make(1) }, value); }
        catch (OverflowException) { return 40 + disposed; }
    }
}
