using System;

namespace ReferenceMatrix;

public interface IRead { int Read(); }

public class Base : IRead
{
    private int value;
    public Base(int x) { value = x; }
    public virtual int Read() => value;
}

public sealed class Child : Base
{
    public Child(int x) : base(x) { }
    public override int Read() => base.Read() ^ 15;
}

public sealed class Other : IRead
{
    private int value;
    public Other(int x) { value = x; }
    int IRead.Read() => value ^ 15;
}

public static class Cases
{
    private static int ViaContract(IRead[,] cells) => cells[1, 0].Read();

    public static int Dispatch(int x)
    {
        var cells = new Base[2, 3];
        cells[1, 0] = new Child(x);
        cells[0, 2] = new Base(x);
        GC.Collect();
        if (cells[0, 0] != null || cells[0, 2].Read() != x) return x;
        return ViaContract(cells);
    }

    public static int Contract(int x)
    {
        var cells = new IRead[2, 3, 1];
        cells[1, 2, 0] = new Other(x);
        cells[1, 1, 0] = new Child(x);
        cells[1, 1, 0] = null;
        GC.Collect();
        if (cells.Length != 6 || cells[1, 1, 0] != null || cells.GetLength(1) != 3) return x;
        return cells[1, 2, 0].Read();
    }

    private static int Assign(ref Base item, int x)
    {
        GC.Collect();
        if (item != null) return x;
        item = new Child(x);
        GC.Collect();
        return item.Read();
    }

    public static int Interior(int x) => Assign(ref (new Base[2, 4])[1, 3], x);

    public static int Covariant(int x)
    {
        Base[,] cells = new Child[2, 1];
        cells[1, 0] = new Child(x);
        IRead[,] view = cells;
        try { view[1, 0] = new Other(x); }
        catch (ArrayTypeMismatchException)
        {
            GC.Collect();
            return view[1, 0].Read();
        }
        return x;
    }

    public static int Invariant(int x)
    {
        Base[,] cells = new Child[1, 1];
        try { return Assign(ref cells[0, 0], x) ^ 15; }
        catch (ArrayTypeMismatchException) { return cells[0, 0] == null ? x ^ 15 : x; }
    }

    public static int Bounds(int x)
    {
        Base[,] cells = new Child[2, 1];
        try { cells[-1, 0] = new Base(x); }
        catch (ArrayTypeMismatchException)
        {
            try { return Assign(ref cells[0, 1], x) ^ 15; }
            catch (ArrayTypeMismatchException) { return x ^ 15; }
        }
        return x;
    }

    public static int ExactBounds(int x)
    {
        Base[,] cells = new Base[1, 1];
        try { cells[0, int.MinValue] = new Child(x); }
        catch (IndexOutOfRangeException)
        {
            try { return Assign(ref cells[int.MaxValue, 0], x) ^ 15; }
            catch (IndexOutOfRangeException) { return x ^ 15; }
        }
        return x;
    }

    public static int Identity(int x)
    {
        object cells = new Child[1, 2];
        if (cells.GetType() != typeof(Child[,]) || cells.GetType() == typeof(Base[,]) ||
            cells is Child[,,] || cells is Other[,] || cells is long[,] || !(cells is IRead[,])) return x;
        Base[,] view = cells as Base[,];
        if (view == null || view.GetType() != typeof(Child[,])) return x;
        view[0, 1] = new Child(x);
        return ((IRead[,])cells)[0, 1].Read();
    }

    public static int Bounded(int x)
    {
        Array cells = Array.CreateInstance(typeof(Child), new[] { 2, 3 }, new[] { -4, 5 });
        if (cells.GetType() != typeof(Child[,]) || cells.Rank != 2 || cells.Length != 6 ||
            cells.GetLowerBound(0) != -4 || cells.GetUpperBound(1) != 7) return x;
        var view = (Base[,])cells;
        view[-3, 6] = new Child(x);
        GC.Collect();
        if (cells.GetValue(-3, 6) != view[-3, 6]) return x;
        try { cells.SetValue(new Base(x), -3, 6); }
        catch (InvalidCastException) { return view[-3, 6].Read(); }
        return x;
    }

    public static int BoundedAlias(int x)
    {
        Array cells = Array.CreateInstance(typeof(IRead), new[] { 2, 1 }, new[] { -2, 3 });
        cells.SetValue(new Other(x), -1, 3);
        ref IRead slot = ref ((IRead[,])cells)[-1, 3];
        if (slot.Read() != (x ^ 15)) return x;
        slot = new Child(x);
        GC.Collect();
        return ((Base)cells.GetValue(-1, 3)).Read();
    }

    public static int Reflection(int x)
    {
        var t = new Child[2, 2].GetType();
        return t.IsArray && !t.IsSZArray && t.GetArrayRank() == 2 && t.GetElementType() == typeof(Child) &&
               typeof(IRead[,]).IsAssignableFrom(t) && !typeof(Child[,,]).IsAssignableFrom(t) &&
               !t.IsAssignableFrom(typeof(Base[,])) ? x ^ 15 : x;
    }

    public static int VariableBound(int x)
    {
        Array cells = Array.CreateInstance(typeof(Base), new[] { 2 }, new[] { -5 });
        if (cells.Rank != 1 || cells.GetType().IsSZArray || cells.GetType() == typeof(Base[]) ||
            cells.GetType().GetElementType() != typeof(Base) || cells.GetType().GetArrayRank() != 1) return x;
        cells.SetValue(new Child(x), -4);
        GC.Collect();
        try { cells.SetValue(new Other(x), -3); }
        catch (IndexOutOfRangeException) { return ((Base)cells.GetValue(-4)).Read(); }
        return x;
    }

    public static int RankLimit(int x)
    {
        var lengths = new int[32];
        Array cells = Array.CreateInstance(typeof(IRead), lengths);
        if (cells.GetType().GetElementType() != typeof(IRead) || cells.Rank != 32 || cells.Length != 0 ||
            cells.GetType().GetArrayRank() != 32 || cells.GetUpperBound(31) != -1) return x;
        try { cells.GetValue(lengths); }
        catch (IndexOutOfRangeException) { return x ^ 15; }
        return x;
    }

    public static int Clone(int x)
    {
        Array cells = Array.CreateInstance(typeof(Base), new[] { 1, 2 }, new[] { -2, 7 });
        cells.SetValue(new Child(x), -2, 8);
        var copy = (Base[,])cells.Clone();
        if (copy.GetType() != typeof(Base[,]) || copy.GetLowerBound(0) != -2 ||
            copy[-2, 8] != cells.GetValue(-2, 8)) return x;
        cells.SetValue(null, -2, 8);
        GC.Collect();
        return copy[-2, 8].Read();
    }

    public static int Cursor(int x)
    {
        var cells = new IRead[1, 2];
        cells[0, 1] = new Other(x);
        var cursor = cells.GetEnumerator();
        cells = null;
        GC.Collect();
        if (!cursor.MoveNext() || cursor.Current != null || !cursor.MoveNext()) return x;
        return ((IRead)cursor.Current).Read();
    }

    public static int NullAndCast(int x)
    {
        Array cells = new Base[1, 1];
        if (cells is Child[,]) return x;
        try { return ((Child[,])cells).Length; }
        catch (InvalidCastException)
        {
            Base[,] missing = null;
            try { missing[0, 0] = new Base(x); }
            catch (NullReferenceException) { return x ^ 15; }
        }
        return x;
    }
}

public static class Program
{
    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (Func<int, int> fn in new Func<int, int>[] {
            Cases.Dispatch, Cases.Contract, Cases.Interior, Cases.Covariant, Cases.Invariant,
            Cases.Bounds, Cases.ExactBounds, Cases.Identity, Cases.Bounded, Cases.BoundedAlias, Cases.Reflection,
            Cases.VariableBound, Cases.RankLimit, Cases.Clone, Cases.Cursor, Cases.NullAndCast })
        {
            Console.Write($"ReferenceMatrix.Cases\t{fn.Method.Name}");
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write($"\t{fn(x)}");
            Console.WriteLine();
        }
    }
}
