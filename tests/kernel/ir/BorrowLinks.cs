namespace Nova.Tests;

public sealed class Holder
{
    public int Item;
    public int[] Items;
}

public ref struct Link
{
    public ref int Item;
    public Link(ref int value) { Item = ref value; }

    public Link(ref int first, int choose, ref int second)
    {
        Item = ref (choose < 0 ? ref first : ref second);
    }

    // A valid overload whose call requires an additional borrow summary.
    public Link(int unused, ref int value)
    {
        Item = ref Links.Pass(ref value);
    }
}

public ref struct Window<T>
{
    public ref T Start;
    public int Count;
    public Window(ref T start, int count)
    {
        Start = ref start;
        Count = count;
    }
}

public static class Links
{
    public static ref int FromContainer(Holder owner, int index) => ref owner.Items[index];

    public static Window<int> MaybeWindow(ref int source, int choose)
    {
        if (choose < 0) return default;
        return new Window<int>(ref source, 13);
    }

    public static Link Wrap(ref int target) => new Link(ref target);

    public static Link Conditional(ref int first, int choose, ref int second)
        => new Link(ref first, choose, ref second);

    public static Link Forwarded(ref int target) => new Link(0, ref target);

    public static Window<T> Slice<T>(T[] array, int first, int count)
        => new Window<T>(ref array[first], count);

    public static Window<int> Split(int choose, ref int first, ref int second)
    {
        if (choose < 0) return new Window<int>(ref first, 7);
        return new Window<int>(ref second, 4);
    }

    public static ref int ThroughRef(ref Link link) => ref link.Item;

    public static ref int LocalField(Link first, Link second, int choose)
    {
        Link selected = first;
        if (choose < 0) selected = second;
        return ref selected.Item;
    }

    public static Link Change(Link source, Link location)
    {
        source.Item = ref location.Item;
        return source;
    }

    public static Link RebindLocal(Link source, int[] data, int index)
    {
        Link copy = source;
        copy.Item = ref data[index];
        return copy;
    }

    public static ref int ReferenceAfterUpdate(Link source, Link destination)
    {
        source.Item = ref destination.Item;
        return ref source.Item;
    }

    public static ref T Pass<T>(ref T x) => ref x;
    public static ref int Either(ref int x, int condition, ref int y)
    {
        if (condition < 0) return ref y;
        return ref x;
    }
    public static ref T Element<T>(T[] source, int index) => ref source[index];
    public static ref int Field(Holder x) => ref x.Item;
    public static ref int FromLink(Link value) => ref value.Item;
    public static ref int PickField(Link first, Link second, int condition)
    {
        if (condition > 0) return ref first.Item;
        return ref second.Item;
    }
    public static Link Copy(Link value) => value;
    public static Link Select(Link a, int choose, Link b) => choose > 0 ? a : b;
}
