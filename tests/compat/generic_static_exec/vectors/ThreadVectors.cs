public static class Slot<TTag, T>
{
    [System.ThreadStatic] public static T[] Items;
    [System.ThreadStatic] public static T Saved;
    [System.ThreadStatic] public static int Count;
    [System.ThreadStatic] public static long Wide;
    public static object[] Shared;
    public static int Total;
}

public sealed class Node
{
    public int Value;
    public Node Next;
    public Node(int value) => Value = value;
}

public static class Mark<TTag, T>
{
    public static T Value;
    public static readonly T Frozen;
    static Mark()
    {
        Frozen = Value;
        ThreadVectors.MarkCount++;
    }
}

public static class ThreadVectors
{
    internal static int MarkCount;

    private static void CopyCode(in char source, out char destination) => destination = source;

    private static int InspectMark(in bool active, in char code)
    {
        CopyCode(in code, out char snapshot);
        return snapshot + (active ? 65536 : 0);
    }

    private static int ChangeMark(ref bool active, ref char code, in bool flag, in char letter, int x)
    {
        active = !active;
        code = (char)(code + x);
        return InspectMark(in flag, in letter);
    }

    private static void ResetMark(out bool active, out char code, int x)
    {
        active = x < 0;
        code = (char)x;
    }

    public static int UpdateMark(int x)
    {
        ref bool flag = ref ((x & 1) == 0 ? ref Mark<int, bool>.Value : ref Mark<string, bool>.Value);
        ref char letter = ref ((x & 1) == 0 ? ref Mark<int, char>.Value : ref Mark<string, char>.Value);
        return ChangeMark(ref flag, ref letter, in flag, in letter, x);
    }

    public static int ReadMark(int x) => (x & 1) == 0
        ? InspectMark(in Mark<int, bool>.Value, in Mark<int, char>.Value)
        : InspectMark(in Mark<string, bool>.Value, in Mark<string, char>.Value);

    public static int FrozenMark(int x) =>
        InspectMark(in Mark<int, bool>.Frozen, in Mark<int, char>.Frozen) + MarkCount;

    public static int SetMark(int x)
    {
        ResetMark(out Mark<int, bool>.Value, out Mark<int, char>.Value, x);
        return ReadMark(0);
    }

    private static int ShiftBytes(ref sbyte left, ref byte right, in sbyte signed, in byte unsigned, int delta)
    {
        left = (sbyte)(left + delta);
        right = (byte)(right + delta);
        return signed * 1000 + unsigned;
    }

    public static int BumpBytes(int x)
    {
        ref sbyte left = ref Mark<int, sbyte>.Value;
        ref byte right = ref Mark<int, byte>.Value;
        return ShiftBytes(ref left, ref right, in left, in right, x);
    }

    private static void ResetWords(out short left, out ushort right, int x)
    {
        left = (short)x;
        right = (ushort)x;
    }

    private static int InspectWords(in short left, in ushort right) => left * 10000 + right;

    public static int PutWords(int x)
    {
        ResetWords(out Mark<int, short>.Value, out Mark<int, ushort>.Value, x);
        return InspectWords(in Mark<int, short>.Value, in Mark<int, ushort>.Value);
    }

    public static int BumpWords(int x)
    {
        ref short left = ref Mark<int, short>.Value;
        ref ushort right = ref Mark<int, ushort>.Value;
        left += (short)x;
        right += (ushort)x;
        return InspectWords(in left, in right);
    }

    private static object[] Build(int x)
    {
        System.GC.Collect();
        if (x < 0) return null;
        var parent = new Node(x);
        parent.Next = new Node(x + 1);
        parent.Next.Next = parent;
        int[] data = new int[2];
        data[1] = x + 2;
        object[] roots = new object[3];
        roots[0] = parent;
        roots[1] = data;
        roots[2] = (x & 1) == 0 ? "even" : "odd";
        System.GC.Collect();
        return roots;
    }

    private static int Inspect(object[] roots)
    {
        System.GC.Collect();
        if (roots == null) return -1;
        Node parent = (Node)roots[0];
        return parent.Next.Next.Value * 100 + parent.Next.Value * 10 +
            ((int[])roots[1])[1] + ((string)roots[2]).Length;
    }

    public static int Put(int x)
    {
        ((x & 1) == 0 ? ref Slot<int, object>.Items : ref Slot<string, object>.Items) = Build(x);
        return Read(x);
    }

    public static int Read(int x)
    {
        System.GC.Collect();
        return Inspect((x & 1) == 0 ? ref Slot<int, object>.Items : ref Slot<string, object>.Items);
    }

    public static int Export(int x)
    {
        Slot<int, object>.Shared = (x & 1) == 0 ? Slot<int, object>.Items : Slot<string, object>.Items;
        return Inspect(Slot<int, object>.Shared);
    }

    public static int Import(int x)
    {
        Slot<int, object[]>.Saved = Slot<int, object>.Shared;
        Slot<int, object>.Shared = null;
        return Imported(x);
    }

    public static int Imported(int x)
    {
        System.GC.Collect();
        return Inspect(Slot<int, object[]>.Saved);
    }

    public static int Words(int x)
    {
        if (x < 0) Slot<int, int>.Items = null;
        if (x > 0)
        {
            Slot<int, int>.Items = new int[2];
            Slot<int, int>.Items[1] = x;
        }
        System.GC.Collect();
        return Slot<int, int>.Items == null ? -1 : Slot<int, int>.Items[1];
    }

    public static int Scalar(int x)
    {
        Slot<int, object>.Count += x;
        Slot<int, object>.Wide += (long)x << 32;
        return Slot<int, object>.Count * 100 + (int)(Slot<int, object>.Wide >> 32);
    }

    public static int Shared(int x) => Slot<int, object>.Total += x;
    public static int Fault(int x) => Put(x) / (x - 41);

    public static int LiveBytes(int x)
    {
        System.GC.Collect();
        return (int)System.GC.GetTotalMemory(false);
    }

    // Unsupported substitutions must fail verification before Total changes.
    public static int Jagged(int x)
    {
        Slot<int, object>.Total = x;
        Slot<int, int[]>.Items = null;
        return x;
    }

    public static int Unsigned(int x)
    {
        Slot<int, object>.Total = x;
        Slot<int, uint>.Items = null;
        return x;
    }
}
