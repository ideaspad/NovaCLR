// Build with the same net10.0 reference pack and deterministic Roslyn compiler
// as KernelCases. The intentionally unsupported sentinel is a method whose
// signature is inside the supported scalar subset.
namespace Nova.Tests;

using System.Collections;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

public static class ProofCases
{
    private static int writes;

    [MethodImpl(MethodImplOptions.InternalCall)]
    private static extern int UnsupportedSink(int x);

    private static int Floating(int x) => UnsupportedSink(x);
    private static int Leaf(int x) => x == 1 ? 17 : Floating(x);
    private static int Middle(int x) => Leaf(x);
    private static int Relay(int x) => Middle(x);
    private static int Forward(int x) => Relay(x);

    public static int Constant(int _) => Middle(1);
    public static int Variable(int x) => Middle(x);
    public static int Mixed(int _) => Middle(1) + Middle(2);
    public static int LateConflict(int x) => Middle(1) + Forward(x);
    public static int LateAgreement(int _) => Middle(1) + Forward(1);

    private static int Identity<T>(int x) => x == 0 ? 5 : 7;
    public static int Separate(int _) => 10 * Identity<int>(0) + Identity<uint>(1);
    public static int Shared(int _) => 10 * Identity<int>(0) + Identity<int>(1);
    public static int Reversed(int _) => 10 * Identity<uint>(0) + Identity<int>(1);

    private static int Effect(int x)
    {
        writes++;
        return x == 1 ? 11 : Floating(x);
    }

    public static int Effects(int _) => Effect(1) + writes;

    private static int Size(int[] a) => a.Length == 0 ? 20 : Floating(a.Length);
    public static int Empty(int _) => Size(new int[0]);
    public static int NonEmpty(int _) => Size(new int[1]);
    public static int UnknownSize(int n) => Size(new int[n]);
    public static int MixedSize(int _) => Size(new int[0]) + Size(new int[1]);

    private static int Last(int end, int[] values) =>
        (uint)end <= (uint)values.Length && values.Length - end == 0 ? end : Floating(end);

    public static int SameEnd(int _) => Last(3, new int[3]) + Last(7, new int[7]);
    public static int WrongEnd(int _) => SameEnd(0) + Last(3, new int[7]);

    private sealed class Meter
    {
        internal int Value;
        internal int Other;
        internal int[] Data;
    }

    private static int Emit(int amount, int[] data) => amount > 0 ? amount : Floating(data.Length);
    private static int Limit(int amount) => (uint)amount < 10 ? amount : Floating(amount);
    private static void Reset(Meter target) => target.Value = -1;

    private static int Read(Meter source)
    {
        if (source.Value > 0)
            return Emit(source.Value, source.Data);
        return 0;
    }

    public static int Positive(int x) => Read(new Meter { Value = x });
    public static int Unsigned(int x)
    {
        var source = new Meter { Value = x };
        if ((uint)source.Value < 10)
            return Limit(source.Value);
        return -1;
    }

    public static int ReadLoop(int x)
    {
        var source = new Meter { Value = x };
        int sum = 0;
        while (source.Value > 0)
        {
            if (source.Value > 0)
                sum += Emit(source.Value, source.Data);
            source.Value--;
        }
        return sum;
    }

    public static int DifferentRoot(int x)
    {
        var first = new Meter { Value = x };
        var second = new Meter { Value = -x };
        if (first.Value > 0)
            return Emit(second.Value, first.Data);
        return 0;
    }

    public static int DifferentField(int x)
    {
        var source = new Meter { Value = x, Other = -x };
        if (source.Value > 0)
            return Emit(source.Other, source.Data);
        return 0;
    }

    public static int AliasStore(int x)
    {
        var source = new Meter { Value = x };
        var alias = source;
        if (source.Value > 0)
        {
            alias.Value = -1;
            return Emit(source.Value, source.Data);
        }
        return 0;
    }

    public static int AliasCall(int x)
    {
        var source = new Meter { Value = x };
        if (source.Value > 0)
        {
            Reset(source);
            return Emit(source.Value, source.Data);
        }
        return 0;
    }

    public static int AlternatePath(int x)
    {
        var source = new Meter { Value = x, Data = new int[1] };
        if (x == -1 || source.Value > 0)
            return Emit(source.Value, source.Data);
        return 0;
    }

    private sealed class Counter<T>
    {
        internal int Amount;
        private int changes;
        private static Counter<T> published;

        internal Counter() { }
        internal Counter(int _) { Amount = 3; }
        internal Counter(int first, int second)
        {
            published = this;
            published.Amount = first + second;
        }
        internal int Inspect() => Amount == 0 ? 23 : 29;
        internal int Guard() => Amount == 0 ? 31 : Floating(Amount);
        private int Observe() => Amount;
        private int Clamp(int x, int minimum)
        {
            int value = unchecked(x + 1);
            if (value < minimum)
                value = minimum;
            return value;
        }
        private int EarlyReturn(int x, int minimum)
        {
            if (x == 5)
                return -1;
            int value = unchecked(x + 1);
            if (value < minimum)
                value = minimum;
            return value;
        }
        internal int GuardClamp(int x) => Clamp(x, 1) >= Amount ? 41 : Floating(x);
        internal int GuardEarly(int x) => EarlyReturn(x, 1) >= Amount ? 41 : Floating(x);
        internal int Relay()
        {
            changes++;
            return Observe() + Guard();
        }

        internal void Modify() { Amount = 1; }
    }

    private static Counter<int> saved;

    public static int Fresh(int _) => new Counter<int>().Relay();
    public static int SignedFloor(int x) => new Counter<int>().GuardClamp(x);
    public static int Early(int x) => new Counter<int>().GuardEarly(x);
    public static int GreaterField(int x) => new Counter<int>(x).GuardClamp(x);
    public static int FreshEmpty(int _) => new Counter<int>().Inspect();
    public static int FreshFull(int x) => new Counter<int>(x).Inspect();
    public static int FreshMixed(int x) => new Counter<int>().Inspect() + new Counter<int>(x).Inspect();

    public static int AfterWrite(int x)
    {
        var counter = new Counter<int>();
        var first = counter.Inspect();
        counter.Amount = x;
        return first + counter.Inspect();
    }

    public static int AfterCall(int x)
    {
        var counter = new Counter<int>();
        counter.Modify();
        return counter.Guard();
    }

    private static void Expose(ref int value) { }
    public static int ExposedAddress(int _)
    {
        var counter = new Counter<int>();
        Expose(ref counter.Amount);
        return counter.Guard();
    }

    public static int ConstructorEscape(int x) => new Counter<int>(x, 1).Guard();

    public static int ViaAlias(int x)
    {
        var counter = new Counter<int>();
        var alias = counter;
        alias.Amount = x;
        return counter.Guard();
    }

    public static int Escaped(int x)
    {
        var counter = new Counter<int>();
        saved = counter;
        saved.Amount = x;
        return counter.Guard();
    }

    public static int ConditionalWrite(int x)
    {
        var counter = new Counter<int>();
        if (x != 0)
        {
            counter.Amount = x;
        }
        return counter.Guard();
    }

    private static void Record(int x) { writes = x; }
    public static int ScalarCall(int x)
    {
        var counter = new Counter<int>();
        Record(x);
        return counter.Guard() + writes;
    }

    private sealed class Ledger<T>
    {
        internal int Count;
        internal void Step(int x)
        {
            if (x > 0) { Count++; return; }
            Count = Count + 1;
        }
        internal void UnlessZero(int x)
        {
            if (x == 0) { Count = 17; throw null; }
            Count++;
        }
        internal int RequireFive() => Count == 5 ? Count : Floating(Count);
        internal int RequireOne() => Count == 1 ? Count : Floating(Count);
        internal int Under(int bound) => Count < bound ? Count : Floating(Count);
    }

    private static int Observe(Ledger<int> other) => other.Count;
    private static void Rewrite(Ledger<int> other, int x) => other.Count = x;
    private static int SecondReader() => Observe(new Ledger<int>());
    private static int SecondGuard() => new Ledger<int>().RequireOne();

    public static int Ordered(int x)
    {
        var item = new Ledger<int>();
        Rewrite(item, 1);
        int result = item.Under(2);
        Rewrite(item, 8);
        return result + item.Under(10) + x;
    }

    public static int ReversedPair(int x)
    {
        var item = new Ledger<int>();
        Rewrite(item, 1);
        int result = item.Under(2);
        Rewrite(item, 8);
        return result + item.Under(7) + x;
    }

    public static int PartialTie(int x)
    {
        var item = new Ledger<int>();
        Rewrite(item, 1);
        int result = item.Under(2);
        Rewrite(item, 8);
        return result + item.Under(8) + x;
    }

    public static int MovedAlias(int x)
    {
        var item = new Ledger<int>();
        Rewrite(item, 1);
        int result = item.Under(2);
        var alias = item;
        Rewrite(alias, x);
        return result + item.Under(10);
    }

    private static int Bump(int x) => x + 2;
    private static int Other(int x) => new System.Func<int,int>(Bump)(x);
    public static int WithDelegate(int x)
    {
        var item = new Ledger<int>();
        item.Step(x);
        return Observe(item) + Other(x);
    }

    public static int Coexisting(int x)
    {
        var item = new Ledger<int>();
        item.Step(x);
        return Observe(item) + SecondReader();
    }

    public static int HiddenConflict(int x)
    {
        var item = new Ledger<int>();
        item.Step(x);
        return item.RequireOne() + SecondGuard();
    }

    public static int Repeated(int x)
    {
        var item = new Ledger<int>();
        item.Step(x);
        item.Step(x);
        var alias = item;
        alias.Step(x);
        alias.Step(x);
        item.Step(x);
        return Observe(alias) + item.RequireFive();
    }

    public static int NormalExit(int x)
    {
        var item = new Ledger<int>();
        item.UnlessZero(x);
        return item.RequireOne();
    }

    public static int Mutated(int x)
    {
        var item = new Ledger<int>();
        item.Step(x);
        Rewrite(item, x);
        return item.RequireOne();
    }

    public static int Divergent(int x)
    {
        var item = new Ledger<int>();
        item.Step(x);
        if (x > 0) item.Step(x);
        return item.RequireOne();
    }

    public static int Caught(int x)
    {
        var item = new Ledger<int>();
        try { item.UnlessZero(x); }
        catch { }
        return item.RequireOne();
    }

    private interface Sink<T> { void Push(T element); }
    private sealed class Shelf<T> : Sink<T>, IEnumerable<T>
    {
        private int generation, total;
        private T latest;
        public void Push(T element) { generation += 7; total++; latest = element; }
        public IEnumerator<T> GetEnumerator() => new Reader(this);
        IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();

        private struct Reader : IEnumerator<T>
        {
            private Shelf<T> source;
            private int stamp, position;
            internal Reader(Shelf<T> q) { source = q; stamp = q.generation; position = -1; }
            public T Current => source.latest;
            object IEnumerator.Current => Current;
            public void Dispose() { }
            public void Reset() { position = -1; }
            public bool MoveNext()
            {
                if (source.generation != stamp) return Floating(position) > 1;
                position++;
                if (position >= source.total) return false;
                return true;
            }
        }
    }

    private static int SumShelf(IEnumerable<int> input, int x)
    {
        int result = x;
        foreach (int item in input) result += item;
        return result;
    }

    public static int IndependentCursor(int x)
    {
        var items = new Shelf<int>();
        Sink<int> sink = items;
        sink.Push(x);
        sink.Push(x + 1);
        sink.Push(x + 2);
        return SumShelf(items, x);
    }

    public static int ProducerLoop(int x)
    {
        var items = new Shelf<int>();
        Sink<int> sink = items;
        for (int i = 0; i < 6; i++) sink.Push(x + i);
        return SumShelf(items, x);
    }

    public static int OtherProducer(int x)
    {
        var items = new Shelf<int>();
        var other = new Shelf<int>();
        Sink<int> sink = items;
        for (int i = 0; i < 6; i++) sink.Push(x + i);
        return SumShelf(other, x);
    }

    public static int VariableLoop(int x)
    {
        var items = new Shelf<int>();
        Sink<int> sink = items;
        for (int i = 0; i < x; i++) sink.Push(i);
        return SumShelf(items, x);
    }

    public static int WriteWhileReading(int x)
    {
        var items = new Shelf<int>();
        Sink<int> sink = items;
        sink.Push(x);
        IEnumerable<int> current = items;
        foreach (int item in current) sink.Push(item);
        return x;
    }

    public static int Choose(int x) => x switch
    {
        0 => 11,
        1 => 7,
        2 => 15,
        3 => 3,
        4 => 9,
        _ => -1
    };
}
