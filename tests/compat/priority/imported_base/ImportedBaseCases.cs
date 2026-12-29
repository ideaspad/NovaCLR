using Across;

public sealed class Leaf : Branch
{
    public override int Read(int x) => unchecked(x * 21 + 17);
    public override int Transform<U>(U value, int x) => unchecked(x ^ 431);
}

public sealed class Quiet : Root { }

public sealed class SlotLeaf : NewSlot
{
    public override int Read(int x) => unchecked(x + 87);
}

public sealed class Stateful : Root
{
    public int State;

    public override int Read(int x)
    {
        State = unchecked(State * 3 + x);
        return State;
    }
}

public static class ImportedBaseCases
{
    private static int Read<T>(T value, int x) where T : Root => value.Read(x);
    private static int Inherited<T>(T value, int x) where T : Root => value.Inherited(x);
    private static int Transform<T, U>(T value, U data, int x) where T : Root => value.Transform(data, x);
    private static int Relay<T>(T value, int x) where T : Root => Read(value, x);
    private static int ForwardRelay<T>(T value, int x) where T : Root => Forward.Read(value, x);
    private static int ViaSlot<T>(T value, int x) where T : NewSlot => value.Read(x);
    private static int Pair<T, U>(T first, U second, int x) where T : Root where U : Root =>
        unchecked(first.Read(x) * 7 + second.Read(x));
    private static int Collect(int x)
    {
        System.GC.Collect();
        return unchecked(x + 5);
    }
    private static int AcrossCollection<T>(T item, int x) where T : Root => item.Read(Collect(x));
    private static object Erase<T>(T value) where T : Root => value;

    public static int Plain(int x)
    {
        Root item = new Leaf();
        return item.Read(x);
    }

    public static int Local(int x) => Read(new Leaf(), x);
    public static int LocalBase(int x) => Read(new Quiet(), x);
    public static int Exact(int x) => Read(new Root(), x);
    public static int External(int x) => Read(new Branch(), x);
    public static int BaseView(int x) => Read<Root>(new Leaf(), x);
    public static int Inherit(int x) => Inherited(new Leaf(), x);
    public static int InheritOther(int x) => Inherited(new Branch(), x);
    public static int Nested(int x) => Relay(new Leaf(), x);
    public static int GenericOverride(int x) => Transform(new Leaf(), x, x);
    public static int Mixed(int x) =>
        unchecked(Transform(new Leaf(), x, x) + Transform(new Branch(), "a", x) * 3);
    public static int MixedReverse(int x) =>
        unchecked(Transform(new Branch(), "b", x) * 7 + Transform(new Leaf(), x, x));
    public static int FromLibrary(int x) => Forward.Read(new Leaf(), x);
    public static int FromLibraryOther(int x) => Forward.Read(new Branch(), x);
    public static int LibraryBaseView(int x) => Forward.Inherited<Root>(new Leaf(), x);
    public static int MultipleScopes(int x) => Pair(new Branch(), new Quiet(), x);
    public static int MultipleLibraryScopes(int x) =>
        unchecked(Forward.Read(new Leaf(), x) + Forward.Read(new Branch(), x) * 7 + Forward.Read(new Quiet(), x));
    public static int Collection(int x) => AcrossCollection<Root>(new Leaf(), x);
    public static int LibraryNull(int x)
    {
        try { return Forward.Read<Leaf>(null, x); }
        catch (System.NullReferenceException) { return x ^ 173; }
    }
    public static int ForwardLocal(int x) => ForwardRelay(new Leaf(), x);
    public static int ForwardExternal(int x) => ForwardRelay(new Branch(), x);
    public static int DistinctSlots(int x)
    {
        var item = new SlotLeaf();
        return unchecked(Forward.Read(item, x) + 3 * ViaSlot(item, x));
    }
    public static int LibraryState(int x)
    {
        var item = new Stateful { State = 13 };
        Forward.Read(item, x);
        return item.State;
    }
    public static int Identity(int x)
    {
        var value = new Leaf();
        return object.ReferenceEquals(Erase(value), value) ? x ^ 79 : 0;
    }
    public static int Null(int x)
    {
        try { return Read<Leaf>(null, x); }
        catch (System.NullReferenceException) { return x ^ 137; }
    }
}
