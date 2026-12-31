using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Slots;

public ref struct Bundle
{
    public ref int A;
    public ref int B;
    public ref int C;
    public ref int D;
    public Bundle(ref int a, ref int b)
    {
        A = ref a;
        B = ref b;
        C = ref a;
        D = ref b;
    }
}

public ref struct Mixed
{
    public ref int A;
    public ref int B;
    public int C;
}

[StructLayout(LayoutKind.Sequential, Pack = 1)]
public ref struct Packed
{
    public ref int A;
    public ref int B;
}

public ref struct Nested
{
    public int Index;
    public Bundle Child;
    public object Root;
}

public static class Sample
{
    private static Bundle Make(ref int a, ref int b) => new Bundle(ref a, ref b);
    private static Bundle Echo(Bundle source) => source;
    private static ref int Select(Bundle source, bool second)
    {
        if (second) return ref source.B;
        return ref source.C;
    }

    public static int ReturnLocal(int x)
    {
        int a = x - 2, b = x + 7;
        var bundle = Make(ref a, ref b);
        bundle.C += 4;
        bundle.D *= 3;
        return a + b;
    }

    public static int ReturnCopy(int x)
    {
        int a = x - 2, b = x + 7;
        var bundle = Echo(new Bundle(ref a, ref b));
        bundle.C += 4;
        bundle.D *= 3;
        return a + b;
    }

    public static int ReturnRef(int x)
    {
        int a = x - 2, b = x + 7;
        var bundle = new Bundle(ref a, ref b);
        Select(bundle, x > 0) += 15;
        return a * 2 + b;
    }

    private sealed class Holder
    {
        internal int Number;
    }

    public static int Retain(int x)
    {
        var bundle = new Bundle(ref new Holder { Number = x + 6 }.Number,
                                ref new Holder { Number = x - 9 }.Number);
        GC.Collect();
        bundle.D -= 4;
        bundle.A += 5;
        GC.Collect();
        return bundle.C + bundle.B;
    }

    public static int Transfer(int x)
    {
        int a = x + 3, b = x - 4;
        var source = new Bundle(ref a, ref b);
        var next = source;
        next.D = ref a;
        next.C += 4;
        next.B -= 5;
        GC.Collect();
        return source.A + source.B + next.C + next.D;
    }
}
