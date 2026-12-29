public static class Ledger
{
    public static int Starts;
    public static int Reentries;
    public static int Attempts;
    public static int Divisor;
    public static int FloatStarts;
    public static int SmallStarts;
    public static int SmallDivisor;
    public static int SmallQuotient;
}

public static class Slot<T>
{
    public static int Value;

    public static long Wide;

    static Slot()
    {
        Ledger.Starts++;
        Value = Ledger.Starts * 100;
        Wide = ((long)Ledger.Starts << 32) | 0x12345678L;
    }

    public static int Current
    {
        get => Value;
        set => Value = value;
    }
}

public class Cell<T>
{
    public static T Value;
    public static T Current
    {
        get => Value;
        set => Value = value;
    }
}

public static class Unsigned<T>
{
    public static ulong Value;
}

public static class Account<TTag, TValue>
{
    public static TValue Balance;
}

public static class Floating<T>
{
    public static float Single;
    public static double Double;
}

public static class Seed<T>
{
    public static readonly T Initial;
    public static readonly float Scale;
    public static readonly double Bias;

    static Seed()
    {
        Ledger.FloatStarts++;
        Initial = Cell<T>.Value;
        Scale = Ledger.FloatStarts + 0.5f;
        Bias = ReadScale() + 0.125;
    }

    private static float ReadScale() => Scale;
    public static T ReadInitial() => Initial;
}

public static class SmallSeed<T>
{
    public static readonly T Initial;
    public static readonly ushort Stamp;

    static SmallSeed()
    {
        Initial = Cell<T>.Value;
        Stamp = (ushort)(0x8000 + ++Ledger.SmallStarts);
        Ledger.SmallQuotient = 84 / Ledger.SmallDivisor;
    }
}

public static class Roots<T>
{
    public static string Label;
    [System.ThreadStatic] public static string ThreadLabel;
    public static int[] Items;
    public static readonly T Original;

    static Roots()
    {
        Original = Cell<T>.Value;
    }
}

public sealed class Counter
{
    public int Value;
    public Counter Next;

    public Counter(int value) => Value = value;
    public int Add(int delta) => Value += delta;
}

// Same field layout as Counter, separate TypeDef and static storage.
public sealed class Peer
{
    public int Value;
    public Peer Next;

    public Peer(int value) => Value = value;
}

public delegate int Update(int delta);

public static class History<T>
{
    public static Counter Saved;
    public static Update Action;
    [System.ThreadStatic] public static Counter Local;
}

namespace Decoy
{
    public sealed class ThreadStaticAttribute : System.Attribute { }
}

public static class ThreadCounts
{
    [System.ThreadStatic] public static int Plain;
    [System.ThreadStatic] public static Update Work;
    [Decoy.ThreadStatic] public static int Shared;
    public static int Starts;
}

public static class LocalSlot<T>
{
    [System.ThreadStatic] public static int Number;
    [System.ThreadStatic] public static long Wide;
    [System.ThreadStatic] public static double Fraction;
    public static int Common;

    static LocalSlot()
    {
        Common = ++ThreadCounts.Starts;
        Number = 100 * Common;
        Wide = ((long)Common << 32) | 7;
        Fraction = Common + 0.125;
    }
}

public static class LocalValue<T>
{
    [System.ThreadStatic] public static T Item;
}

public static class LocalPair<TTag, TValue>
{
    [System.ThreadStatic] public static TValue Item;
    [System.ThreadStatic] public static readonly TValue Frozen;
}

public static class LocalAliases
{
    [System.ThreadStatic] public static string Label;
    [System.ThreadStatic] public static int[] Numbers;
    [System.ThreadStatic] public static Update Action;
}

public static class Recursive<T>
{
    public static readonly int Value;

    static Recursive()
    {
        Ledger.Reentries++;
        Value = 30 + Ledger.Reentries;
        Value = Read() + 5;
    }

    public static int Read() => Value;
}

public sealed class Broken<T>
{
    public static int Value;

    public static readonly long Wide;

    static Broken()
    {
        Ledger.Attempts++;
        Value = 84 / Ledger.Divisor;
        Wide = (long)Value << 32;
    }

    public static int Read() => Value;
}

public static class StaticCases
{
    public static int Starts(int x) => Ledger.Starts;
    public static int Word(int x) => Slot<int>.Value;
    public static int Text(int x) => Slot<string>.Value;
    public static int AddWord(int x) => Slot<int>.Value = unchecked(Slot<int>.Value + x);

    public static int WordProperty(int x)
    {
        Slot<int>.Current = unchecked(Slot<int>.Current + x);
        return Slot<int>.Current;
    }

    public static int TextProperty(int x)
    {
        Slot<string>.Current = x;
        return Slot<string>.Current;
    }

    public static int Both(int x) => unchecked(Slot<int>.Current * 7 + Slot<string>.Current);
    public static int Reverse(int x) => unchecked(Slot<string>.Current * 3 + Slot<int>.Current);

    public static int ReadCell(int x) => Cell<int>.Value;
    public static int WriteCell(int x) => Cell<int>.Value = x;
    public static int CellProperty(int x)
    {
        Cell<int>.Current = unchecked(Cell<int>.Current + x);
        return Cell<int>.Current;
    }

    public static int WideWord(int x) => (int)(Slot<int>.Wide >> 32);
    public static int WideText(int x) => (int)(Slot<string>.Wide >> 32);
    public static int SetWideWord(int x) => (int)(Slot<int>.Wide = ((long)x << 32) | 0x12345678L);
    public static int SetWideText(int x) => (int)(Slot<string>.Wide = ((long)x << 32) | 0x76543210L);
    public static int WideBoth(int x) => unchecked((int)Slot<int>.Wide - (int)Slot<string>.Wide);
    public static int WideReverse(int x) => unchecked((int)Slot<string>.Wide - (int)Slot<int>.Wide);
    public static int ReadWideCell(int x) => (int)(Cell<long>.Value >> 32);
    public static int WriteWideCell(int x) => (int)(Cell<long>.Value = ((long)x << 32) | 17L);
    public static int ReadWideGood(int x) => (int)(Broken<string>.Wide >> 32);
    public static int ReadWideFail(int x) => (int)(Broken<int>.Wide >> 32);

    public static int BumpWideWord(int x)
    {
        ref long value = ref Slot<int>.Wide;
        value = unchecked(value + ((long)x << 32));
        return (int)(value >> 32);
    }

    public static int ReadUnsigned(int x) => (int)(Cell<ulong>.Value >> 32);
    public static int SetUnsigned(int x) => (int)(Cell<ulong>.Value = ((ulong)(uint)x << 32) | 0xffffffffUL);
    public static int BumpUnsigned(int x)
    {
        ref ulong value = ref Cell<ulong>.Value;
        value = unchecked(value + (uint)x);
        return (int)value;
    }

    public static int DistinctUnsigned(int x)
    {
        Unsigned<long>.Value = (ulong)(uint)x << 32;
        Unsigned<ulong>.Value = ulong.MaxValue;
        Unsigned<nuint>.Value = 1UL << 63;
        return (int)(Unsigned<long>.Value >> 32);
    }

    public static int HighNativeOwner(int x) => (int)(Unsigned<nuint>.Value >> 32);
    public static int HighUnsignedOwner(int x) => (int)(Unsigned<ulong>.Value >> 32);
    public static int HighSignedOwner(int x) => (int)(Unsigned<long>.Value >> 32);

    public static int SignedBalance(int x) => (int)(Account<long, long>.Balance >> 32);
    public static int TaggedBalance(int x) => (int)(Account<ulong, long>.Balance >> 32);
    public static int UnsignedBalance(int x) => (int)(Account<long, ulong>.Balance >> 32);

    public static int Transfer(int x)
    {
        ref long credit = ref Account<long, long>.Balance;
        ref long debit = ref Account<ulong, long>.Balance;
        long amount = ((long)x << 32) | 1L;
        credit = unchecked(credit + amount);
        debit = unchecked(debit - amount);
        return unchecked((int)(credit - debit));
    }

    public static int Accumulate(int x)
    {
        ref ulong balance = ref Account<long, ulong>.Balance;
        balance = unchecked(balance + (((ulong)(uint)x << 32) | uint.MaxValue));
        return (int)(balance >> 32);
    }

    public static int SingleSign(int x) => 1.0f / Cell<float>.Value < 0.0f ? 1 : 0;
    public static int DoubleSign(int x) => 1.0 / Cell<double>.Value < 0.0 ? 1 : 0;
    public static int SetZeros(int x)
    {
        Cell<float>.Value = x < 0 ? -0.0f : 0.0f;
        Cell<double>.Value = x < 0 ? 0.0 : -0.0;
        return x;
    }

    public static int StorePrecision(int x)
    {
        Floating<int>.Single = x;
        Floating<int>.Double = x + 0.25;
        Floating<string>.Single = -3.5f;
        Floating<string>.Double = 7.125;
        return x;
    }

    public static int ReadSingle(int x) => (int)Floating<int>.Single;
    public static int ReadDouble(int x) => (int)((Floating<int>.Double - x) * 8.0);
    public static int OtherPrecision(int x) =>
        (int)(Floating<string>.Double * 8.0) + (int)(Floating<string>.Single * 2.0f);
    public static int BumpSingle(int x)
    {
        ref float value = ref Floating<int>.Single;
        value += x;
        return (int)value;
    }

    public static int BumpDouble(int x)
    {
        ref double value = ref Floating<int>.Double;
        value += x * 0.125;
        return (int)value;
    }

    public static int FloatStarts(int x) => Ledger.FloatStarts;
    public static int SeedSingle(int x) => 1.0f / Seed<float>.ReadInitial() < 0.0f ? 1 : 0;
    public static int SeedDouble(int x) => 1.0 / Seed<double>.Initial < 0.0 ? 1 : 0;
    public static int SeedPair(int x) => (int)(Seed<float>.Bias * 8.0 + Seed<double>.Scale * 2.0f);
    public static int SeedReverse(int x) => (int)(Seed<double>.Bias * 8.0 + Seed<float>.Scale * 2.0f);

    public static int TextLength(int x) => Cell<string>.Value == null ? -1 : Cell<string>.Value.Length;
    public static int FirstItem(int x) => Cell<int[]>.Value == null ? -1 : Cell<int[]>.Value[0];

    public static int ReplaceRoots(int x)
    {
        Cell<string>.Value = x < 0 ? "ab" : "three";
        Cell<int[]>.Value = new int[] { x };
        return x;
    }

    public static int KeepAliases(int x)
    {
        Roots<string>.Label = Cell<string>.Value;
        Roots<int[]>.Label = "z";
        Roots<string>.Items = Cell<int[]>.Value;
        Roots<int[]>.Items = new int[] { x };
        return Roots<string>.Items[0] + Roots<int[]>.Items[0];
    }

    public static int AddItem(int x) => Cell<int[]>.Value[0] += x;
    public static int AddAlias(int x) => Roots<string>.Items[0] += x;
    public static int ReadOriginal(int x) => Roots<int[]>.Original[0] + Roots<string>.Original.Length;
    public static int ReadLabels(int x) => Roots<int[]>.Label.Length * 10 + Roots<string>.Label.Length;
    public static int ReadItems(int x) => Roots<int[]>.Items[0] * 100 + Roots<string>.Items[0];

    public static int ClearRoots(int x)
    {
        Cell<string>.Value = null;
        Cell<int[]>.Value = null;
        System.GC.Collect();
        return x;
    }

    public static int ThreadCheck(int x)
    {
        System.GC.Collect();
        return Roots<string>.ThreadLabel.Length + History<int>.Local.Value;
    }

    public static int ThreadUnsupported(int x)
    {
        Cell<string>.Value = "must not run";
        LocalValue<object>.Item = new Counter(x);
        return x;
    }

    public static int SetLocalRefs(int x)
    {
        LocalValue<int[]>.Item = new int[x];
        LocalValue<int[]>.Item[0] = x;
        LocalValue<string>.Item = (x & 1) != 0 ? "abc" : "z";
        LocalValue<Counter>.Item = new Counter(x + 1);
        LocalValue<Counter>.Item.Next = new Counter(x + 2);
        History<int>.Local = new Counter(x + 3);
        History<string>.Local = new Counter(x + 4);
        ThreadCounts.Work = new Counter(x + 5).Add;
        return x;
    }

    public static int ReadLocalRefs(int x)
    {
        System.GC.Collect();
        if (LocalValue<int[]>.Item == null && LocalValue<Counter>.Item == null &&
            LocalValue<string>.Item == null && History<int>.Local == null &&
            History<string>.Local == null && ThreadCounts.Work == null) return -1;
        return LocalValue<int[]>.Item[0] + LocalValue<int[]>.Item.Length +
            LocalValue<string>.Item.Length + LocalValue<Counter>.Item.Value +
            LocalValue<Counter>.Item.Next.Value + History<int>.Local.Value +
            History<string>.Local.Value + ThreadCounts.Work(0);
    }

    // Keep the selected location on the evaluation stack while the RHS
    // collects. Both closures share the same !1 FieldDef.
    public static int PutLocal(int x)
    {
        ((x & 1) != 0 ? ref LocalPair<int, Counter>.Item : ref LocalPair<string, Counter>.Item) =
            NewChain(x);
        return GetLocal(x);
    }

    private static Counter NewChain(int x)
    {
        System.GC.Collect();
        if (x < 0) return null;
        var node = new Counter(x);
        node.Next = new Counter(x + 1);
        node.Next.Next = node;
        return node;
    }

    public static int GetLocal(int x)
    {
        System.GC.Collect();
        ref Counter slot = ref ((x & 1) != 0 ? ref LocalPair<int, Counter>.Item :
            ref LocalPair<string, Counter>.Item);
        Counter node = slot;
        return node == null ? -1 : node.Next.Next.Value * 100 + node.Next.Value;
    }

    public static int ExportLocal(int x)
    {
        Cell<Counter>.Value = LocalPair<int, Counter>.Item;
        return Cell<Counter>.Value == null ? -1 : Cell<Counter>.Value.Value;
    }

    public static int ImportLocal(int x)
    {
        LocalPair<string, Counter>.Item = Cell<Counter>.Value;
        Cell<Counter>.Value = null;
        return GetLocal(0);
    }

    public static int FrozenLocal(int x) => LocalPair<int, Counter>.Frozen == null ? -1 : 1;
    public static int PeerLocal(int x) => LocalPair<string, Peer>.Item == null ? -1 : 1;

    public static int FaultLocal(int x) => PutLocal(x) / (x - 13);

    public static int LocalKinds(int x)
    {
        bool odd = (x & 1) != 0;
        if (x < 0 || x > 1)
        {
            (odd ? ref LocalAliases.Label : ref LocalPair<long, string>.Item) =
                x < 0 ? null : odd ? "odd" : "even";
            (odd ? ref LocalAliases.Numbers : ref LocalPair<long, int[]>.Item) = x < 0 ? null : new int[x];
            (odd ? ref LocalAliases.Action : ref LocalPair<long, Update>.Item) =
                x < 0 ? null : new Counter(x).Add;
        }
        System.GC.Collect();
        var label = (odd ? ref LocalAliases.Label : ref LocalPair<long, string>.Item);
        var numbers = (odd ? ref LocalAliases.Numbers : ref LocalPair<long, int[]>.Item);
        var action = (odd ? ref LocalAliases.Action : ref LocalPair<long, Update>.Item);
        if (label == null && numbers == null && action == null) return -1;
        return numbers.Length * 100 + label.Length * 10 + action(0);
    }

    public static int LocalBytes(int x)
    {
        if (x > 0) LocalValue<int[]>.Item = new int[x];
        if (x == -1) LocalValue<int[]>.Item = null;
        if (x == -2) Cell<int[]>.Value = LocalValue<int[]>.Item;
        if (x == -3) Cell<int[]>.Value = null;
        System.GC.Collect();
        return (int)System.GC.GetTotalMemory(false);
    }

    public static int ThreadRoot(int x)
    {
        Cell<string>.Value = "prior shared";
        Roots<string>.ThreadLabel = "local";
        return Roots<string>.ThreadLabel.Length;
    }

    public static int CurrentCounter(int x) => Cell<Counter>.Value == null ? -1 : Cell<Counter>.Value.Value;

    public static int CurrentPeer(int x) => Cell<Peer>.Value == null ? -1 : Cell<Peer>.Value.Value;

    public static int ReplaceCounter(int x)
    {
        Cell<Counter>.Value = new Counter(x);
        return Cell<Counter>.Value.Value;
    }

    public static int SaveCounters(int x)
    {
        History<int>.Saved = Cell<Counter>.Value;
        Cell<Peer>.Value = new Peer(x + 1);
        History<string>.Saved = new Counter(x);
        History<int>.Saved.Next = History<string>.Saved;
        return Roots<Counter>.Original.Value;
    }

    public static int SavedPair(int x) => History<string>.Saved.Value * 100 + History<int>.Saved.Value;
    public static int AddNext(int x) => History<int>.Saved.Next.Add(x);
    public static int OriginalPair(int x) => Roots<Counter>.Original.Next.Value * 100 + Roots<Counter>.Original.Value;

    public static int BindCounters(int x)
    {
        Cell<Update>.Value = History<int>.Saved.Add;
        History<string>.Action = History<string>.Saved.Add;
        History<int>.Action = new Counter(x).Add;
        return x;
    }

    public static int UpdateOriginal(int x) => Cell<Update>.Value(x);
    public static int UpdateNext(int x) => History<string>.Action(x);
    public static int UpdatePrivate(int x) => History<int>.Action(x);

    public static int DropCounters(int x)
    {
        Cell<Counter>.Value = null;
        History<int>.Saved = null;
        History<string>.Saved = null;
        System.GC.Collect();
        return x;
    }

    public static int DropActions(int x)
    {
        Cell<Peer>.Value = null;
        Cell<Update>.Value = null;
        History<int>.Action = null;
        History<string>.Action = null;
        System.GC.Collect();
        return x;
    }

    public static int EmptyActions(int x) =>
        Cell<Update>.Value == null && History<int>.Action == null && History<string>.Action == null ? 1 : 0;

    public static int ThreadCounter(int x)
    {
        Cell<Counter>.Value = new Counter(x);
        History<int>.Local = Cell<Counter>.Value;
        return History<int>.Local.Value;
    }

    private static int AddNumber(ref int value, int delta) => value += delta;
    public static int LocalNumber(int x) => AddNumber(ref LocalSlot<int>.Number, x);
    public static int LocalText(int x) => LocalSlot<string>.Number += x;
    public static int LocalOrder(int x) => LocalSlot<string>.Number * 1000 + LocalSlot<int>.Number;
    public static int LocalCommon(int x) => LocalSlot<int>.Common * 10 + LocalSlot<string>.Common;
    public static int LocalWide(int x)
    {
        ref long value = ref LocalSlot<int>.Wide;
        value += (long)x << 32;
        return (int)(value >> 32);
    }
    public static int LocalFraction(int x) => (int)((LocalSlot<string>.Fraction += x * 0.125) * 8);
    public static int LocalPlain(int x) => ThreadCounts.Plain += x;
    public static int LocalShared(int x) => ThreadCounts.Shared += x;
    public static int LocalScale(int x) => (int)((LocalValue<double>.Item += x * 0.125) * 8);
    public static int LocalIntItem(int x) => LocalValue<int>.Item += x;
    public static int LocalLongItem(int x) => (int)((LocalValue<long>.Item += (long)x << 32) >> 32);

    private static int ReadStamp<T>() => SmallSeed<T>.Stamp;

    public static int SeedBytes(int x)
    {
        Cell<byte>.Value = (byte)x;
        Cell<sbyte>.Value = (sbyte)x;
        Ledger.SmallDivisor = 2;
        return ReadStamp<byte>() * 10000 + ReadStamp<sbyte>();
    }

    public static int ByteOrder(int x) => ReadStamp<sbyte>() * 10000 + ReadStamp<byte>();
    public static int SavedBytes(int x) => SmallSeed<byte>.Initial * 1000 + SmallSeed<sbyte>.Initial;
    public static int CurrentBytes(int x) => Cell<sbyte>.Value * 1000 + Cell<byte>.Value;

    public static int FailedStamp(int x)
    {
        Ledger.SmallDivisor = x;
        try { return ReadStamp<short>(); }
        catch (System.TypeInitializationException error)
        {
            return error.InnerException is System.DivideByZeroException ? -Ledger.SmallStarts : -1000;
        }
    }

    public static int WordStamp(int x)
    {
        Cell<ushort>.Value = (ushort)x;
        return ReadStamp<ushort>();
    }

    public static int SavedWord(int x) => SmallSeed<ushort>.Initial;
    public static int SmallState(int x) => Ledger.SmallStarts * 1000 + Ledger.SmallQuotient;

    public static int StoreSmall(int x)
    {
        Cell<bool>.Value = x < 0;
        Cell<char>.Value = (char)x;
        Cell<uint>.Value = (uint)x;
        Cell<short>.Value = (short)x;
        return Cell<bool>.Value ? -Cell<char>.Value : Cell<char>.Value;
    }

    public static int SmallBits(int x) => Cell<short>.Value + (int)(Cell<uint>.Value >> 16);

    public static int RecWord(int x) => Recursive<int>.Read();
    public static int RecText(int x) => Recursive<string>.Value;
    public static int Reentries(int x) => Ledger.Reentries;

    public static int SetDivisor(int x) => Ledger.Divisor = x;
    public static int Attempts(int x) => Ledger.Attempts;
    public static int Fail(int x) => Broken<int>.Value;
    public static int Retry(int x) => Broken<int>.Read();
    public static int Good(int x) => Broken<string>.Read();
}
