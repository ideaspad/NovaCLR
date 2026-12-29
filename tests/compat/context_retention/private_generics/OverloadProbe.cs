extern alias A;
extern alias B;

using System;
using Grid;

#if BAD_CONSTRAINTS
public static class BadConstraints
{
    public static int BadClassConstraint(int x)
    {
        var bad = new Link<int>(x);
        return bad.Get();
    }

    public static int BadNewConstraint(int x)
    {
        var bad = new NewLink<A::Grid.Node>(new A::Grid.Node(x));
        return bad.Get().Value;
    }
}
#else
public static class OverloadProbe
{
    private static object _a0;
    private static object _b0;
    private static object _a1;
    private static object _b1;
    private static object _a2;
    private static object _b2;

    public static int SameAsmOverload(int x)
    {
        object n0 = new A::Grid.Node(3);
        object n1i = new A::Grid.Node<int>(x);
        object n1s = new A::Grid.Node<string>("hi");
        object n2is = new A::Grid.Node<int, string>(x, "hi");
        object n2si = new A::Grid.Node<string, int>("hi", x);
        object p2is = new A::Grid.Pair<int, string>(x, "hi");
        object p2si = new A::Grid.Pair<string, int>("hi", x);
        int m = 0;
        if (n0 is A::Grid.Node && n0 is not A::Grid.Node<int> && n0 is not A::Grid.Node<int, string>) m |= 1;
        if (n1i is A::Grid.Node<int> && n1i is not A::Grid.Node && n1i is not A::Grid.Node<string> &&
            n1i is not A::Grid.Node<int, string>) m |= 2;
        if (n2is is A::Grid.Node<int, string> && n2is is not A::Grid.Node<string, int> &&
            n2is is not A::Grid.Node<int> && n2is is not A::Grid.Pair<int, string>) m |= 4;
        if (n2si is A::Grid.Node<string, int> && n2si is not A::Grid.Node<int, string>) m |= 8;
        if (p2is is A::Grid.Pair<int, string> && p2is is not A::Grid.Pair<string, int> &&
            p2is is not A::Grid.Node<int, string> && p2si is A::Grid.Pair<string, int>) m |= 16;
        try { _ = (A::Grid.Node<string, int>)n2is; }
        catch (InvalidCastException) { m |= 32; }
        if (((A::Grid.Node<int, string>)n2is).Mark(x) == (x ^ 29) &&
            ((A::Grid.Pair<int, string>)p2is).Mark(x) == (x ^ 31)) m |= 64;
        return x ^ m;
    }

    public static int CrossAsmSameName(int x)
    {
        object a0 = new A::Grid.Node(5);
        object b0 = new B::Grid.Node(5);
        object a1 = new A::Grid.Node<int>(x);
        object b1 = new B::Grid.Node<int>(x);
        object a2 = new A::Grid.Node<int, string>(x, "a");
        object b2 = new B::Grid.Node<int, string>(x, "b");
        int m = 0;
        if (a0 is A::Grid.Node && a0 is not B::Grid.Node && b0 is B::Grid.Node && b0 is not A::Grid.Node) m |= 1;
        if (a1 is A::Grid.Node<int> && a1 is not B::Grid.Node<int> &&
            b1 is B::Grid.Node<int> && b1 is not A::Grid.Node<int>) m |= 2;
        if (a2 is A::Grid.Node<int, string> && a2 is not B::Grid.Node<int, string> &&
            b2 is B::Grid.Node<int, string> && b2 is not A::Grid.Node<int, string>) m |= 4;
        try { _ = (B::Grid.Node<int>)a1; }
        catch (InvalidCastException) { m |= 8; }
        try { _ = (A::Grid.Node<int, string>)b2; }
        catch (InvalidCastException) { m |= 16; }
        if (((A::Grid.Node<int>)a1).Mark(x) == (x ^ 19) && ((B::Grid.Node<int>)b1).Mark(x) == (x ^ 73) &&
            ((A::Grid.Node<int, string>)a2).Mark(x) == (x ^ 29) &&
            ((B::Grid.Node<int, string>)b2).Mark(x) == (x ^ 83)) m |= 32;
        return x ^ m;
    }

    public static int NestedCrossAsm(int x)
    {
        var la0 = new Link<A::Grid.Node>(new A::Grid.Node(5));
        var lb0 = new Link<B::Grid.Node>(new B::Grid.Node(5));
        var la1 = new Link<A::Grid.Node<int>>(new A::Grid.Node<int>(x));
        var lb1 = new Link<B::Grid.Node<int>>(new B::Grid.Node<int>(x));
        var la1s = new Link<A::Grid.Node<string>>(new A::Grid.Node<string>("a"));
        object oa0 = la0, ob0 = lb0, oa1 = la1, ob1 = lb1, oa1s = la1s;
        int m = 0;
        if (oa0 is Link<A::Grid.Node> && oa0 is not Link<B::Grid.Node> && oa0 is not Link<A::Grid.Node<int>>) m |= 1;
        if (ob0 is Link<B::Grid.Node> && ob0 is not Link<A::Grid.Node> && ob0 is not Link<B::Grid.Node<int>>) m |= 2;
        if (oa1 is Link<A::Grid.Node<int>> && oa1 is not Link<B::Grid.Node<int>> &&
            oa1 is not Link<A::Grid.Node<string>> && oa1 is not Link<A::Grid.Node>) m |= 4;
        if (ob1 is Link<B::Grid.Node<int>> && ob1 is not Link<A::Grid.Node<int>> &&
            oa1s is Link<A::Grid.Node<string>> && oa1s is not Link<A::Grid.Node<int>>) m |= 8;
        try { _ = (Link<B::Grid.Node>)oa0; }
        catch (InvalidCastException) { m |= 16; }
        try { _ = (Link<B::Grid.Node<int>>)oa1; }
        catch (InvalidCastException) { m |= 32; }
        var prior = la0.Swap(new A::Grid.Node(7));
        if (prior.Mark(x) == (x ^ 5 ^ 11) && la0.Get().Mark(x) == (x ^ 7 ^ 11) &&
            lb0.Get().Mark(x) == (x ^ 5 ^ 41) &&
            la1.Get().Mark(x) == (x ^ 19) && lb1.Get().Mark(x) == (x ^ 73)) m |= 64;
        return x ^ m;
    }

    public static int ConstrainedCrossAsm(int x)
    {
        var la = new NewLink<A::Grid.DefaultNode>(new A::Grid.DefaultNode());
        var lb = new NewLink<B::Grid.DefaultNode>(new B::Grid.DefaultNode());
        object oa = la, ob = lb;
        int m = 0;
        if (oa is NewLink<A::Grid.DefaultNode> && oa is not NewLink<B::Grid.DefaultNode>) m |= 1;
        if (ob is NewLink<B::Grid.DefaultNode> && ob is not NewLink<A::Grid.DefaultNode>) m |= 2;
        if (la.Get().Mark(x) == (x ^ 5 ^ 37) && lb.Get().Mark(x) == (x ^ 5 ^ 97)) m |= 4;
        return x ^ m;
    }

    public static int StaticRootsSave(int x)
    {
        _a0 = new Link<A::Grid.Node>(new A::Grid.Node(3));
        _b0 = new Link<B::Grid.Node>(new B::Grid.Node(3));
        _a1 = new Link<A::Grid.Node<int>>(new A::Grid.Node<int>(x));
        _b1 = new Link<B::Grid.Node<int>>(new B::Grid.Node<int>(x));
        _a2 = new A::Grid.Node<int, string>(x, "alpha");
        _b2 = new B::Grid.Node<int, string>(x, "beta");
        GC.Collect();
        return x ^ 1;
    }

    public static int StaticRootsCheck(int x)
    {
        GC.Collect();
        int m = 0;
        if (_a0 is Link<A::Grid.Node> la0 && _a0 is not Link<B::Grid.Node> && la0.Get().Mark(x) == (x ^ 3 ^ 11)) m |= 1;
        if (_b0 is Link<B::Grid.Node> lb0 && _b0 is not Link<A::Grid.Node> && lb0.Get().Mark(x) == (x ^ 3 ^ 41)) m |= 2;
        if (_a1 is Link<A::Grid.Node<int>> la1 && _a1 is not Link<B::Grid.Node<int>> &&
            la1.Get().Mark(la1.Get().Get()) == (int.MaxValue ^ 19)) m |= 4;
        if (_b1 is Link<B::Grid.Node<int>> lb1 && _b1 is not Link<A::Grid.Node<int>> &&
            lb1.Get().Mark(lb1.Get().Get()) == (int.MaxValue ^ 73)) m |= 8;
        if (_a2 is A::Grid.Node<int, string> na2 && _a2 is not B::Grid.Node<int, string> &&
            na2.GetFirst() == int.MaxValue && na2.GetSecond() == "alpha") m |= 16;
        if (_b2 is B::Grid.Node<int, string> nb2 && _b2 is not A::Grid.Node<int, string> &&
            nb2.GetFirst() == int.MaxValue && nb2.GetSecond() == "beta") m |= 32;
        return x ^ m;
    }

    public static int CastAndTypeof(int x)
    {
        object a1 = new A::Grid.Node<int>(x);
        object b1 = new B::Grid.Node<int>(x);
        Type ta = typeof(A::Grid.Node<int>);
        Type tb = typeof(B::Grid.Node<int>);
        int m = 0;
        if (ta != tb && ta == typeof(A::Grid.Node<int>) && tb == typeof(B::Grid.Node<int>)) m |= 1;
        if (a1 is A::Grid.Node<int> && a1 is not B::Grid.Node<int>) m |= 2;
        if (b1 is B::Grid.Node<int> && b1 is not A::Grid.Node<int>) m |= 4;
        if (((A::Grid.Node<int>)a1).Mark(x) == (x ^ 19) && ((B::Grid.Node<int>)b1).Mark(x) == (x ^ 73)) m |= 8;
        return x ^ m;
    }

    private static void Write(Func<int, int> test)
    {
        Console.Write("OverloadProbe\t" + test.Method.Name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + test(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        foreach (var test in new Func<int, int>[] {
            SameAsmOverload, CrossAsmSameName, NestedCrossAsm, ConstrainedCrossAsm,
            StaticRootsSave, StaticRootsCheck, CastAndTypeof
        })
        {
            Write(test);
        }
    }
}
#endif
