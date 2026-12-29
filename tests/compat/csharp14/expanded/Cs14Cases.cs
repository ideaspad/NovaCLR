using System;

public struct Pair
{
    public int A;
    public int B;

    public Pair(int a, int b)
    {
        A = a;
        B = b;
    }

    public int Sum
    {
        get => field;
        set => field = value < 0 ? 0 : value;
    }
}

public class BaseFieldBox
{
    public virtual int Value
    {
        get => field;
        set => field = value + 1;
    } = 5;
}

public sealed class DerivedFieldBox : BaseFieldBox
{
    public override int Value
    {
        get => field + base.Value;
        set
        {
            base.Value = value;
            field = value * 2;
        }
    }
}

public interface IFieldCounter
{
    int Count { get; set; }
}

public sealed class InterfaceFieldCounter : IFieldCounter
{
    public int Count
    {
        get => field;
        set => field = value < 0 ? 0 : field + value;
    } = 3;
}

public sealed class PlainFieldBox
{
    public int Level
    {
        get => field;
        set => field = value < 0 ? 0 : (value > 100 ? 100 : value);
    } = 10;

    public string Label
    {
        get => field ??= "default";
        set => field = value;
    }

    public int PrivateHits
    {
        get => field;
        private set => field = value;
    } = 2;

    public int Bump(int delta)
    {
        PrivateHits += delta;
        return PrivateHits;
    }

    public static int Shared
    {
        get => field;
        set => field = value < 0 ? 0 : value;
    } = 7;
}

public struct StructFieldBox
{
    public int Total
    {
        get => field;
        set => field = value < 0 ? 0 : field + value;
    }

    public int[] Items
    {
        get => field;
        set => field = value;
    }
}

public sealed class GenericFieldBox<T>
{
    public T Item
    {
        get => field;
        set => field = value;
    }

    public int Hits
    {
        get => field;
        set => field += value;
    } = 10;

    public int Secret
    {
        get => field;
        private set => field = value;
    } = 4;

    public GenericFieldBox() { }

    public GenericFieldBox(T initial)
    {
        Item = initial;
    }

    public T ReplaceAndBump(T next, int delta)
    {
        T prev = this.Item;
        this.Item = next;
        this.Hits = delta;
        this.Secret = this.Secret + delta;
        return prev;
    }
}

public struct GenericValueBox<T>
{
    public T Value
    {
        get => field;
        set => field = value;
    }

    public int Writes
    {
        get => field;
        set => field = value;
    }

    public GenericValueBox(T initial)
    {
        Value = initial;
        Writes = 1;
    }

    public T Swap(T next)
    {
        T prev = Value;
        Value = next;
        Writes = Writes + 1;
        return prev;
    }
}

public class BaseItem { }
public sealed class DerivedItem : BaseItem { }

public static class Cs14Extensions
{
    extension<T>(T[] source)
    {
        public T[] AppendOne(T item) => [..source, item];
        public T[] PrependAndAppend(T head, T tail) => [head, ..source, tail];
        public T FirstOr(T fallback) => source.Length > 0 ? source[0] : fallback;
        public T[] SliceCopy(int start) => source.AsSpan(start).ToArray();
    }

    extension<T>(GenericFieldBox<T> box)
    {
        public int TotalScore => box.Hits * 10 + box.Secret;

        public T SwapViaExt(T next, int bonus)
        {
            T old = box.Item;
            box.Item = next;
            box.Hits = bonus;
            return old;
        }
    }

    extension(string text)
    {
        public char[] WrapChars(char open, char close) => [open, ..text, close];
        public int WrappedLength => text.WrapChars('[', ']').Length;
    }

    extension(ref Pair pair)
    {
        public void AddBoth(int dx, int dy)
        {
            pair.A += dx;
            pair.B += dy;
            pair.Sum = pair.A + pair.B;
        }
    }

    extension(Pair)
    {
        public static Pair Unit => new Pair(1, 2);
        public static Pair operator +(Pair left, Pair right) => new Pair(left.A + right.A, left.B + right.B);
    }
}

public static class Cs14Cases
{
    public static int SpreadBoolArray(int x)
    {
        bool b0 = (x & 1) != 0;
        bool b1 = (x & 2) != 0;
        bool b2 = (x & 4) == 0;
        bool[] a = [b0, b1];
        bool[] empty = [];
        bool[] combined = [..empty, ..a, b2, false, true];
        int mask = combined.Length * 100;
        for (int i = 0; i < combined.Length; i++)
        {
            if (combined[i]) mask |= (1 << i);
        }
        return mask;
    }

    public static int SpreadStringArray(int x)
    {
        string[] a = ["ab", "cde"];
        string tail = (x & 1) == 0 ? "fg" : "hijk";
        string[] b = ["z", ..a, tail];
        Span<string> sp = b;
        sp[0] = "XY";
        // Overlapping upward copy: ["XY", "ab", "cde", tail] -> indices 0..2 copied to 1..3 => ["XY", "XY", "ab", tail]
        sp.Slice(0, 2).CopyTo(sp.Slice(1, 2));
        GC.Collect();
        string[] copy = sp.ToArray();
        int score = copy.Length * 1000 + copy[0].Length * 100 + copy[1].Length * 10 + copy[2].Length + copy[3].Length;
        Span<string> slice = sp.Slice(1, 2);
        slice.Fill("ok!");
        ReadOnlySpan<string> ro = b;
        score += ro[0].Length + b[1].Length * 7 + b[2].Length * 3;
        slice.Clear();
        score += b[1] == null ? 13 : 0;
        return score;
    }

    public static int SpreadObjectArray(int x)
    {
        int n = x & 255;
        object[] a = ["hi", n];
        object[] b = [..a, "end"];
        Span<object> sp = b;
        sp[1] = (n + 5) & 255;
        string[] words = ["alpha", "beta"];
        ReadOnlySpan<object> cov = ReadOnlySpan<object>.CastUp((ReadOnlySpan<string>)words);
        object[] dest = new object[3];
        dest[2] = 99;
        cov.CopyTo(dest);
        GC.Collect();
        object[] snapshot = cov.ToArray();
        int total = b.Length * 1000 + ((string)b[0]).Length * 100 + (int)b[1] + ((string)b[2]).Length;
        total += ((string)dest[0]).Length * 10 + ((string)dest[1]).Length + (int)dest[2];
        total += snapshot.Length * 5 + ((string)snapshot[1]).Length;
        return total;
    }

    public static int SpreadCharFromString(int x)
    {
        string s = (x & 1) == 0 ? "abcd" : "xyz12";
        char[] chars = ['<', ..s, '>'];
        int sum = chars.Length * 1000;
        for (int i = 0; i < chars.Length; i++)
        {
            sum += chars[i];
        }
        return sum;
    }

    public static int SpreadCharFromStringUnwind(int x)
    {
        string s = (x & 1) == 0 ? "hello" : "world!";
        int score = 0;
        try
        {
            foreach (char c in s)
            {
                score += c;
                if (c == 'l') throw new InvalidOperationException();
            }
        }
        catch (InvalidOperationException)
        {
            score += 5000;
        }
        CharEnumerator e = s.GetEnumerator();
        if (e.MoveNext()) score += e.Current;
        ((IDisposable)e).Dispose();
        ((IDisposable)e).Dispose();
        try
        {
            _ = e.MoveNext();
        }
        catch (NullReferenceException)
        {
            score += 100;
        }
        try
        {
            _ = e.Current;
        }
        catch (NullReferenceException)
        {
            score += 20;
        }
        return score;
    }

    public static int SpreadNumericAll(int x)
    {
        int m = x & 15;
        sbyte[] sb = [..new sbyte[] { -5, 3 }, (sbyte)(m - 8)];
        byte[] ub = [..new byte[] { 10, 200 }, (byte)(m + 1)];
        short[] i16 = [..new short[] { -300, 12 }, (short)(m * 10)];
        ushort[] u16 = [..new ushort[] { 40000, 5 }, (ushort)(m + 2)];
        char[] ch = [..new char[] { 'A', 'B' }, (char)('C' + m)];
        int[] i32 = [..new int[] { -7, 19 }, m];
        uint[] u32 = [..new uint[] { 1u, 2u }, (uint)(m + 3)];
        long[] i64 = [..new long[] { -1000L, 50L }, m * 100L];
        ulong[] u64 = [..new ulong[] { 10UL, 20UL }, (ulong)(m + 4)];
        float[] f32 = [..new float[] { 1.5f, 2.5f }, m + 0.5f];
        double[] f64 = [..new double[] { 3.25, 4.75 }, m + 0.25];
        return sb[0] + sb[2] + ub[1] + ub[2] + i16[0] + i16[2] + (u16[0] & 255) + u16[2]
             + ch[2] + i32[1] + i32[2] + (int)u32[2] + (int)(i64[0] + i64[2]) + (int)u64[2]
             + (int)(f32[0] + f32[2]) + (int)(f64[0] + f64[2]);
    }

    public static int SpreadSpanEdges(int x)
    {
        int score = 0;
        string[] s = ["a", "bb", "ccc"];
        Span<string> sp = s;
        Span<string> tiny = new string[2];
        if (!sp.TryCopyTo(tiny)) score += 1;
        try
        {
            sp.CopyTo(tiny);
        }
        catch (ArgumentException)
        {
            score += 10;
        }
        try
        {
            _ = sp[3];
        }
        catch (IndexOutOfRangeException)
        {
            score += 100;
        }
        // Downward overlap: indices 1..3 copied to 0..2 => ["bb", "ccc", "ccc"]
        sp.Slice(1, 2).CopyTo(sp.Slice(0, 2));
        score += (s[0].Length * 1000) + (s[1].Length * 10000);
        // Covariant array into writable Span<object> throws ArrayTypeMismatchException
        BaseItem[] derived = new DerivedItem[2];
        object[] asObj = derived;
        try
        {
            _ = new Span<object>(asObj);
        }
        catch (ArrayTypeMismatchException)
        {
            score += 100000;
        }
        // Null array spread throws NullReferenceException
        string[] nullStrings = (x & 1) == 0 ? null : null;
        try
        {
            string[] bad = [..nullStrings, "z"];
            score += bad.Length;
        }
        catch (NullReferenceException)
        {
            score += 1000000;
        }
        return score;
    }

    public static int FieldPlainAndVirtual(int x)
    {
        int n = x & 63;
        PlainFieldBox p = new PlainFieldBox();
        int initial = p.Level;
        p.Level = n + 80;
        string defLabel = p.Label;
        p.Label = (x & 1) == 0 ? "hello" : "world!";
        GC.Collect();
        int bumped = p.Bump(3);
        PlainFieldBox.Shared = n;
        DerivedFieldBox d = new DerivedFieldBox();
        d.Value = n;
        IFieldCounter c = new InterfaceFieldCounter();
        c.Count = n;
        c.Count = -5;
        return initial + p.Level + defLabel.Length * 10 + p.Label.Length * 100 + bumped * 7
             + PlainFieldBox.Shared + d.Value + c.Count;
    }

    public static int FieldStruct(int x)
    {
        int m = x & 31;
        StructFieldBox b = default;
        b.Total = m;
        b.Total = -4;
        b.Total = 6;
        b.Items = [1, m, m + 2];
        return b.Total * 100 + b.Items.Length * 10 + b.Items[2];
    }

    public static int FieldGenericClassInt(int x)
    {
        int m = x & 255;
        GenericFieldBox<int> box = new GenericFieldBox<int>();
        box.Item = m;
        box.Hits = 5;
        int prev = box.ReplaceAndBump(m + 7, 3);
        return prev * 1000 + box.Item * 10 + box.Hits + box.Secret;
    }

    public static int FieldGenericClassString(int x)
    {
        GenericFieldBox<string> box = new GenericFieldBox<string>();
        box.Item = (x & 1) == 0 ? "world" : "hi";
        GC.Collect();
        string old = box.ReplaceAndBump("longer!", 4);
        GC.Collect();
        return old.Length * 1000 + box.Item.Length * 100 + box.Hits * 10 + box.Secret;
    }

    public static int FieldGenericClassArray(int x)
    {
        int m = x & 31;
        GenericFieldBox<int[]> box = new GenericFieldBox<int[]>([1, 2, m]);
        GC.Collect();
        int[] prev = box.ReplaceAndBump([..box.Item, m + 1], 2);
        GC.Collect();
        return prev.Length * 1000 + box.Item.Length * 100 + box.Item[3] + box.Hits;
    }

    public static int FieldGenericStruct(int x)
    {
        int m = x & 63;
        GenericValueBox<int> ib = new GenericValueBox<int>(m);
        int oldI = ib.Swap(m + 9);
        GenericValueBox<string> sb = new GenericValueBox<string>((x & 1) == 0 ? "cat" : "tiger");
        GC.Collect();
        string oldS = sb.Swap("elephant");
        GC.Collect();
        return oldI * 1000 + ib.Value * 10 + ib.Writes + oldS.Length * 100 + sb.Value.Length + sb.Writes;
    }

    public static int FieldGenericNullRef(int x)
    {
        GenericFieldBox<int> box = (x & 1) == 0 ? null : null;
        int score = 0;
        try
        {
            box.Item = 42;
        }
        catch (NullReferenceException)
        {
            score += 11;
        }
        try
        {
            score += box.Hits;
        }
        catch (NullReferenceException)
        {
            score += 22;
        }
        // C# 14 null-conditional assignment on null receiver is a no-op
        box?.Hits = 99;
        GenericFieldBox<int> live = new GenericFieldBox<int>(3);
        live?.Hits = 5;
        return score + live.Item + live.Hits;
    }

    public static int ExtGenericSpreadPrimitives(int x)
    {
        int m = x & 15;
        bool[] b = new bool[] { true, false }.AppendOne((m & 1) != 0);
        sbyte[] sb = new sbyte[] { -4, 2 }.AppendOne((sbyte)(m - 6));
        byte[] ub = new byte[] { 200, 1 }.AppendOne((byte)(m + 3));
        short[] i16 = new short[] { -120, 4 }.AppendOne((short)(m * 5));
        ushort[] u16 = new ushort[] { 50000, 3 }.AppendOne((ushort)(m + 7));
        char[] ch = new char[] { 'a', 'b' }.AppendOne((char)('c' + m));
        int[] i32 = new int[] { 10, 20 }.PrependAndAppend(-1, m);
        uint[] u32 = new uint[] { 5u, 6u }.AppendOne((uint)(m + 2));
        long[] i64 = new long[] { -500L, 12L }.AppendOne(m * 10L);
        ulong[] u64 = new ulong[] { 11UL, 22UL }.AppendOne((ulong)(m + 9));
        double[] f64 = new double[] { 2.5, 3.5 }.AppendOne(m + 0.5);

        int acc = (b[0] ? 1 : 0) + (b[2] ? 2 : 0) + b.Length * 10;
        acc += sb.FirstOr((sbyte)0) + sb[2];
        acc += ub.FirstOr((byte)0) + ub[2];
        acc += i16.FirstOr((short)0) + i16[2];
        acc += (u16.FirstOr((ushort)0) & 255) + u16[2];
        acc += ch.FirstOr('?') + ch[2];
        acc += i32.FirstOr(0) + i32[3] + i32.Length;
        acc += (int)(u32.FirstOr(0u) + u32[2]);
        acc += (int)(i64.FirstOr(0L) + i64[2]);
        acc += (int)(u64.FirstOr(0UL) + u64[2]);
        acc += (int)(f64.FirstOr(0.0) + f64[2]);
        return acc;
    }

    public static int ExtGenericSpreadReferences(int x)
    {
        string[] s = new string[] { "one", "two" }.PrependAndAppend("zero", (x & 1) == 0 ? "three" : "four!");
        string[] sSlice = s.SliceCopy(1);
        object[] o = new object[] { "head", x & 31 }.AppendOne("tail");
        object[] oSlice = o.SliceCopy(1);
        GC.Collect();
        return s.Length * 1000 + s.FirstOr("").Length * 100 + s[3].Length * 10 + sSlice.Length
             + sSlice[0].Length + o.Length * 5 + (int)o[1] + ((string)o[2]).Length + oSlice.Length;
    }

    public static int ExtGenericFieldBox(int x)
    {
        int m = x & 63;
        GenericFieldBox<int> ib = new GenericFieldBox<int>(m);
        int oldI = ib.SwapViaExt(m + 4, 6);
        GenericFieldBox<string> sb = new GenericFieldBox<string>((x & 1) == 0 ? "foo" : "foobar");
        string oldS = sb.SwapViaExt("qux!", 8);
        GC.Collect();
        return oldI + ib.Item + ib.TotalScore + oldS.Length * 100 + sb.Item.Length * 10 + sb.TotalScore;
    }

    public static int ExtStringAndRefStruct(int x)
    {
        string s = (x & 1) == 0 ? "nova" : "clr14";
        char[] wrapped = s.WrapChars('(', ')');
        Pair p = Pair.Unit + new Pair(x & 15, (x >> 1) & 15);
        p.AddBoth(2, 3);
        return s.WrappedLength * 1000 + wrapped[0] + wrapped[wrapped.Length - 1] + p.A * 10 + p.B + p.Sum;
    }
}

public static class Program
{
    private static readonly int[] Inputs = [0, 1, -1, int.MinValue, int.MaxValue];

    private static void Emit(string name, Func<int, int> fn)
    {
        Console.Write("Cs14Cases\t");
        Console.Write(name);
        for (int i = 0; i < Inputs.Length; i++)
        {
            Console.Write('\t');
            Console.Write(fn(Inputs[i]));
        }
        Console.WriteLine();
    }

    public static void Main()
    {
        Emit(nameof(Cs14Cases.SpreadBoolArray), Cs14Cases.SpreadBoolArray);
        Emit(nameof(Cs14Cases.SpreadStringArray), Cs14Cases.SpreadStringArray);
        Emit(nameof(Cs14Cases.SpreadObjectArray), Cs14Cases.SpreadObjectArray);
        Emit(nameof(Cs14Cases.SpreadCharFromString), Cs14Cases.SpreadCharFromString);
        Emit(nameof(Cs14Cases.SpreadCharFromStringUnwind), Cs14Cases.SpreadCharFromStringUnwind);
        Emit(nameof(Cs14Cases.SpreadNumericAll), Cs14Cases.SpreadNumericAll);
        Emit(nameof(Cs14Cases.SpreadSpanEdges), Cs14Cases.SpreadSpanEdges);
        Emit(nameof(Cs14Cases.FieldPlainAndVirtual), Cs14Cases.FieldPlainAndVirtual);
        Emit(nameof(Cs14Cases.FieldStruct), Cs14Cases.FieldStruct);
        Emit(nameof(Cs14Cases.FieldGenericClassInt), Cs14Cases.FieldGenericClassInt);
        Emit(nameof(Cs14Cases.FieldGenericClassString), Cs14Cases.FieldGenericClassString);
        Emit(nameof(Cs14Cases.FieldGenericClassArray), Cs14Cases.FieldGenericClassArray);
        Emit(nameof(Cs14Cases.FieldGenericStruct), Cs14Cases.FieldGenericStruct);
        Emit(nameof(Cs14Cases.FieldGenericNullRef), Cs14Cases.FieldGenericNullRef);
        Emit(nameof(Cs14Cases.ExtGenericSpreadPrimitives), Cs14Cases.ExtGenericSpreadPrimitives);
        Emit(nameof(Cs14Cases.ExtGenericSpreadReferences), Cs14Cases.ExtGenericSpreadReferences);
        Emit(nameof(Cs14Cases.ExtGenericFieldBox), Cs14Cases.ExtGenericFieldBox);
        Emit(nameof(Cs14Cases.ExtStringAndRefStruct), Cs14Cases.ExtStringAndRefStruct);
    }
}
