namespace Nova.Tests;

public static class BorrowCases
{
    public static int Detached(int x)
    {
        var owner = new Holder { Items = new int[2] };
        ref int slot = ref Links.FromContainer(owner, x & 1);
        slot = x;
        owner.Items = null;
        System.GC.Collect();
        slot += 19;
        return slot;
    }

    public static int Maybe(int x)
    {
        int n = x;
        var window = Links.MaybeWindow(ref n, x);
        System.GC.Collect();
        if (window.Count != 0) window.Start += window.Count;
        return n;
    }

    public static int Wrap(int x)
    {
        int a = x;
        Link value = Links.Wrap(ref a);
        value.Item -= 3;
        return a;
    }

    public static int Conditional(int x)
    {
        int a = x, b = x + 3;
        Links.Conditional(ref a, x, ref b).Item += 5;
        return a * 17 + b;
    }

    public static int Forwarded(int x)
    {
        int a = x;
        Links.Forwarded(ref a).Item -= 3;
        return a;
    }

    public static int Slice(int x)
    {
        int[] a = new int[5];
        Window<int> selected = Links.Slice(a, x & 1, 3);
        selected.Start = selected.Count + x;
        return a[0] * 17 + a[1];
    }

    public static int Split(int x)
    {
        int a = 2, b = 12;
        Window<int> window = Links.Split(x, ref a, ref b);
        window.Start *= window.Count;
        return a * 100 + b;
    }

    public static int Receiver(int x)
    {
        int n = x + 6;
        Link link = new Link(ref n);
        Links.ThroughRef(ref link) -= 4;
        return n;
    }

    public static int LocalRead(int x)
    {
        int a = 4, b = 7;
        Links.LocalField(new Link(ref a), new Link(ref b), x) *= 2;
        return a + b * 100;
    }

    public static int Reassign(int x)
    {
        int a = 1, b = x;
        Link source = new Link(ref a);
        Link copy = Links.Change(source, new Link(ref b));
        copy.Item += 5;
        source.Item += 1;
        return b + a * 100;
    }

    public static int Interior(int x)
    {
        int a = 4;
        int[] data = new int[2];
        Link second = Links.RebindLocal(new Link(ref a), data, x & 1);
        second.Item = x;
        return data[0] * 100 + data[1] + a;
    }

    public static int Updated(int x)
    {
        int a = 5, b = x;
        Links.ReferenceAfterUpdate(new Link(ref a), new Link(ref b)) += 1;
        return a * 100 + b;
    }

    public static int Caller(int x)
    {
        int y = x;
        Links.Pass(ref y) += 5;
        return y;
    }

    public static int Choice(int x)
    {
        int a = 13, b = -7;
        Links.Either(ref a, x, ref b) += 5;
        return a * 100 + b;
    }

    public static int Array(int x)
    {
        int[] values = new int[2];
        Links.Element(values, x & 1) = x + 11;
        return values[0] * 100 + values[1];
    }

    public static int Field(int x)
    {
        Holder owner = new Holder();
        Links.Field(owner) = x;
        return owner.Item;
    }

    public static int Project(int x)
    {
        int a = 1;
        Links.FromLink(new Link(ref a)) = x;
        return a;
    }

    public static int Mixed(int x)
    {
        int a = 7;
        var owner = new Holder { Item = -9 };
        ref int target = ref Links.PickField(new Link(ref a), new Link(ref owner.Item), x);
        target += 2;
        return a * 100 + owner.Item;
    }

    public static int Hidden(int x)
    {
        int a = 3, b = 9;
        Link link = Links.Copy(Links.Select(new Link(ref a), x, new Link(ref b)));
        link.Item += 1;
        return a * 100 + b;
    }
}
