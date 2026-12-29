using System;

public class CopyBase : ICloneable
{
    public int Number;
    public CopyBase(int n) { Number = n; }
    public virtual object Clone() => new CopyBase(Number ^ 7);
}

public sealed class OverrideCopy : CopyBase
{
    public OverrideCopy(int n) : base(n) { }
    public override object Clone() => new CopyBase(Number ^ 18);
}

public sealed class ShadowCopy : CopyBase
{
    public ShadowCopy(int n) : base(n) { }
    public new object Clone() => new CopyBase(Number ^ 33);
}

public sealed class RenewCopy : CopyBase, ICloneable
{
    public RenewCopy(int n) : base(n) { }
    public new object Clone() => new CopyBase(Number ^ 42);
}

public sealed class ExplicitCopy : CopyBase, ICloneable
{
    public ExplicitCopy(int n) : base(n) { }
    object ICloneable.Clone() => new CopyBase(Number ^ 55);
}

public sealed class NameOnly
{
    public object Clone() => this;
}

public struct Cell
{
    public int Number;
}

public delegate int Unary(int input);

public interface ICopy : ICloneable { }

public sealed class DerivedCopy : CopyBase, ICopy
{
    public DerivedCopy(int n) : base(n) { }
    public override object Clone() => new CopyBase(Number ^ 81);
}

public sealed class ThrowingCopy : CopyBase
{
    public ThrowingCopy(int n) : base(n) { }
    public override object Clone() => throw new InvalidOperationException();
}

public static class Entry
{
    public static int Direct(int x)
    {
        ICloneable input = new Version(1, 2, 3, 4);
        var result = (Version)input.Clone();
        return ReferenceEquals(input, result) ? 0 : result.Revision ^ x;
    }

    public static int Text(int x)
    {
        ICloneable input = "abc";
        return ReferenceEquals(input, input.Clone()) ? x ^ 5 : 0;
    }

    public static int ArrayData(int x)
    {
        int[] source = [x, x ^ 42];
        ICloneable input = source;
        var result = (int[])input.Clone();
        source[0] = 9;
        return result[0] ^ source[0] ^ result[1];
    }

    private static object Copy(ICloneable input) => input.Clone();
    public static int Parent(int x) => ((CopyBase)Copy(new CopyBase(x))).Number;
    public static int Child(int x) => ((CopyBase)Copy(new OverrideCopy(x))).Number;
    public static int Shadow(int x) => ((CopyBase)Copy(new ShadowCopy(x))).Number;
    public static int Renew(int x) => ((CopyBase)Copy(new RenewCopy(x))).Number;
    public static int Explicit(int x) => ((CopyBase)Copy(new ExplicitCopy(x))).Number;

    public static int Mixed(int x)
    {
        ICloneable input = x < 0 ? "abc" : new Version(7, 4);
        var result = Copy(input);
        return result is Version v ? v.Major ^ x : ((string)result).Length ^ x;
    }

    public static int NullReceiver(int x)
    {
        ICloneable input = null;
        try { return ReferenceEquals(input, input.Clone()) ? x : 0; }
        catch (NullReferenceException) { return x ^ 1; }
    }

    public static int IsClone(int x)
    {
        object value = x < 0 ? new NameOnly() : new OverrideCopy(x);
        return value is ICloneable ? x ^ 5 : x ^ 8;
    }

    public static int Cast(int x)
    {
        object value = x < 0 ? new NameOnly() : new Version(1, 7);
        try { return ((Version)((ICloneable)value).Clone()).Minor ^ x; }
        catch (InvalidCastException) { return x ^ 6; }
    }

    public static int DirectText(int x) => ReferenceEquals("abc", "abc".Clone()) ? x ^ 7 : x;

    private static int ConvertNumber(int input) => input ^ 13;
    public static int Callable(int x)
    {
        var original = new Unary(ConvertNumber);
        var copy = (Unary)Copy(original);
        return ReferenceEquals(original, copy) ? 0 : copy(x);
    }

    public static int Derived(int x) => ((CopyBase)Copy(new DerivedCopy(x))).Number;

    public static int Recovery(int x)
    {
        try { Copy(new ThrowingCopy(x)); }
        catch (InvalidOperationException) { return ((CopyBase)Copy(new OverrideCopy(x))).Number; }
        return 0;
    }

    public static int ViaBox(int x)
    {
        object input = new ExplicitCopy(x);
        return ((CopyBase)((ICloneable)input).Clone()).Number;
    }

    public static int Shadowed(int x)
    {
        var input = new ShadowCopy(x);
        return ((CopyBase)input.Clone()).Number ^ ((CopyBase)((ICloneable)input).Clone()).Number;
    }

    public static int Matrix(int x)
    {
        var source = new int[1, 2];
        source[0, 1] = x;
        var copy = (int[,])Copy(source);
        source[0, 1] = 11;
        return copy[0, 1] ^ source[0, 1];
    }

    public static int Cells(int x)
    {
        var source = new Cell[1];
        source[0].Number = x;
        var copy = (Cell[])Copy(source);
        source[0].Number = 17;
        return copy[0].Number ^ source[0].Number;
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [
            Direct, Text, ArrayData, Parent, Child, Shadow, Renew, Explicit, Mixed, NullReceiver, IsClone, Cast, DirectText,
            Callable, Derived, Recovery, ViaBox, Shadowed, Matrix, Cells
        ];
        foreach (var run in methods)
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
