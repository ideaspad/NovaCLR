public static class BaseConstraintCases
{
    private class Root
    {
        public virtual int Read(int x) => unchecked(x + 11);
        public int Inherited(int x) => unchecked(x * 3 + 2);
        public virtual int Convert<U>(U unused, int x) => unchecked(x + 43);
    }

    private class Branch : Root
    {
        public override int Read(int x) => unchecked(x + 23);
        public override int Convert<U>(U unused, int x) => unchecked(x + 57);
    }

    private sealed class Leaf : Branch { }

    private class OtherSlot : Root
    {
        public new virtual int Read(int x) => unchecked(x + 83);
    }

    private sealed class SubSlot : OtherSlot
    {
        public override int Read(int x) => unchecked(x + 97);
    }

    private sealed class Hidden : Root
    {
        public new int Read(int x) => unchecked(x + 77);
    }

    private static int Read<T>(T item, int x) where T : Root => item.Read(x);
    private static int Inherited<T>(T item, int x) where T : Root => item.Inherited(x);
    private static int Convert<T, U>(T item, U witness, int x) where T : Root => item.Convert(witness, x);

    private static int ViaSlot<T>(T item, int x) where T : OtherSlot => item.Read(x);
    private static int Pair<T, U>(T first, U second, int x) where T : Root where U : Root =>
        unchecked(first.Read(x) * 7 + second.Read(x));
    private static object Erase<T>(T item) where T : Root => item;
    private static int Collect(int x)
    {
        System.GC.Collect();
        return unchecked(x + 5);
    }
    private static int AcrossCollection<T>(T item, int x) where T : Root => item.Read(Collect(x));

    private static class Scope<T> where T : Root
    {
        public static int Invoke(T item, int x) => item.Read(x);
    }

    public static int Override(int x) => Read(new Branch(), x);
    public static int Indirect(int x) => Read(new Leaf(), x);
    public static int Inherit(int x) => Inherited(new Leaf(), x);
    public static int BaseView(int x) => Read<Root>(new Leaf(), x);
    public static int HiddenView(int x) => Read(new Hidden(), x);
    public static int GenericOverride(int x) => Convert(new Leaf(), x, x);
    public static int DistinctSlots(int x)
    {
        var item = new SubSlot();
        return unchecked(Read(item, x) + ViaSlot(item, x) * 7);
    }
    public static int MultipleScopes(int x) => Pair(new Leaf(), new Hidden(), x);
    public static int DeclaringType(int x) => Scope<Leaf>.Invoke(new Leaf(), x);
    public static int Collection(int x) => AcrossCollection<Root>(new Leaf(), x);

    public static int Identity(int x)
    {
        var item = new Leaf();
        return object.ReferenceEquals(Erase(item), item) ? x ^ 89 : 0;
    }
    public static int NullInherited(int x)
    {
        try
        {
            return Inherited<Branch>(null, x);
        }
        catch (System.NullReferenceException)
        {
            return x ^ 149;
        }
    }
    public static int Null(int x)
    {
        try
        {
            return Read<Leaf>(null, x);
        }
        catch (System.NullReferenceException)
        {
            return x ^ 137;
        }
    }
}
