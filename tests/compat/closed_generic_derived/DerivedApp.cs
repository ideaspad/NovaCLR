using System;
using System.Reflection;
using Projected;

public class Last<T> : Router<T>
{
    public override U Choose<U>(T key, U first, U last) => last;
}
public sealed class Flipped<T> : Router<T>
{
    public override U Choose<U>(T key, U first, U last) => base.Choose<U>(key, last, first);
}
public class Hidden<T> : Router<T>
{
    public new virtual U Choose<U>(T key, U first, U last) => last;
}
public sealed class Second<T> : Last<T>
{
    public override U Choose<U>(T key, U first, U last) => base.Choose<U>(key, last, first);
}
public sealed class Inherit<T> : Last<T> { }
public class Tally<T> : Ledger<T>
{
    private readonly int bias;
    public new int Count;
    public T Middle;
    protected int Depth;

    public Tally(T initial, int seed) : base(initial, seed)
    {
        bias = seed - 1;
        Count = 11;
        Middle = initial;
        Depth = seed + 3;
    }

    public override U Choose<U>(T key, U first, U last)
    {
        Middle = Last;
        Gate += bias;
        Count += base.Count;
        return base.Choose<U>(key, last, first);
    }
}

public sealed class Decision<T> : Tally<T>
{
    public new int Count;
    public T Current;
    public readonly T Start;
    public string? Note;

    public Decision(T initial, int seed) : base(initial, seed)
    {
        Current = initial;
        Start = initial;
        Count = 13;
    }

    public override U Choose<U>(T key, U first, U last)
    {
        Current = key;
        Count += base.Count + Depth;
        return base.Choose<U>(key, first, last);
    }
}

public sealed class Remember<T> : Router<T>
{
    public readonly T Prior;
    public T Previous;
    public T Mirror;
    public readonly string Tag = "before base";
    private byte count;
    public int[]? Buffer;
    public object? Saved;


    public Remember(T initial)
    {
        Prior = initial;
        Previous = initial;
        Mirror = initial;
        count = 255;
    }

    public override U Choose<U>(T key, U first, U last)
    {
        Previous = Mirror;
        Mirror = key;
        count++;
        return count == 0 ? first : last;
    }
}

public sealed class History<T> : Tally<T>
{
    public readonly T Key;

    public History(T initial, int seed) : base(initial, seed)
    {
        Key = Initial;
        Gate += 2;
    }
}

public class Later<T> : Options<T>
{
    public override B Pick<A, B>(A marker, B first, B last) => base.Pick<A, B>(marker, last, first);
    public override B Bound<A, B>(A marker, B first, B last) => last;
    public override B Route<A, B>(T key, A marker, B first, B last) => base.Pick<T, B>(key, last, first);
    public override C Third<A, B, C>(A first, B second, C value) => base.Third<B, A, C>(second, first, value);
    public override H Wide<A, B, C, D, E, F, G, H>(A a, B b, C c, D d, E e, F f, G g, H h)
        => base.Wide<A, B, C, D, E, F, G, H>(a, b, c, d, e, f, g, h);
}

public sealed class Further<T> : Later<T>
{
    public override B Pick<A, B>(A marker, B first, B last) => base.Pick<A, B>(marker, first, last);
}

public sealed class Concrete : Options<int>
{
    public override B Pick<A, B>(A marker, B first, B last) => last;
}

public class Stock<T, U> : Inventory<T, U>
{
    public T Previous;
    public new U Last;
    protected U Remembered;

    public Stock(T key, U item, int seed) : base(key, item, seed)
    {
        Previous = key;
        Last = item;
        Remembered = item;
    }

    public override B Choose<A, B>(T key, U item, A marker, B first, B last)
    {
        Previous = Saved;
        Remembered = base.Last;
        Last = item;
        Count += 3;
        return base.Choose<U, B>(key, item, item, last, first);
    }

    public override A Replace<A>(T key, U item, A value)
    {
        Last = item;
        return base.Replace<A>(key, item, value);
    }
}

public sealed class Shelf<T, U> : Stock<T, U>
{
    public T Current;
    public readonly U Origin;
    public U Old;

    public Shelf(T key, U item, int seed) : base(key, item, seed)
    {
        Current = key;
        Origin = item;
        Old = item;
    }

    public override B Choose<A, B>(T key, U item, A marker, B first, B last)
    {
        Current = key;
        Old = Remembered;
        Count += 7;
        return base.Choose<A, B>(key, item, marker, first, last);
    }
}

public sealed class BoundStock<T, U> : Stock<T, U> where U : class
{
    public BoundStock(T key, U item, int seed) : base(key, item, seed) { }
}

public class Exchanged<X, Y> : Inventory<Y, X>
{
    public X Before;
    public Y Prior;
    public int[]? Values;
    protected X Remembered;

    public Exchanged(X item, Y key, int seed) : base(key, item, seed)
    {
        Before = item;
        Prior = key;
        Remembered = item;
    }

    public override B Choose<A, B>(Y key, X item, A marker, B first, B last)
    {
        Before = Last;
        Prior = Saved;
        Remembered = item;
        Count += 5;
        if (Values != null) Count += Values[0];
        return base.Choose<X, B>(key, item, item, last, first);
    }
}

public sealed class RoundTrip<T, U> : Exchanged<U, T>
{
    public U Prefix;

    public RoundTrip(T key, U item, int seed) : base(item, key, seed)
    {
        Prefix = item;
    }

    public override B Choose<A, B>(T key, U item, A marker, B first, B last)
    {
        Prefix = Remembered;
        Count += 11;
        return base.Choose<U, B>(key, item, item, first, last);
    }
}

public sealed class Inverted<T, U> : Exchanged<U, T>
{
    public Inverted(T key, U item, int seed) : base(item, key, seed) { }
}

public sealed class Repeated<T, U> : Inventory<T, T>
{
    public readonly U Extra;
    public T Value;
    public int[]? Choice;

    public Repeated(T key, U extra, int seed) : base(key, key, seed)
    {
        Extra = extra;
        Value = key;
    }

    public override B Choose<A, B>(T key, T item, A marker, B first, B last)
    {
        Value = item;
        var left = base.Choose<T, B>(key, item, key, first, last);
        return Choice != null && Choice[0] == 3 ? last : left;
    }
}

public class WithText<T> : Inventory<T, string>
{
    protected string Earlier;
    public T Previous;

    public WithText(T key, string item, int seed) : base(key, item, seed)
    {
        Earlier = item;
        Previous = key;
    }

    public override B Choose<A, B>(T key, string item, A marker, B first, B last)
    {
        Previous = Saved;
        Earlier = Last;
        return base.Choose<T, B>(key, item, key, last, first);
    }
}

public sealed class WithTextLeaf<X, Y> : WithText<Y>
{
    public X Label;
    public string Old;

    public WithTextLeaf(X label, Y key, int seed) : base(key, "start", seed)
    {
        Label = label;
        Old = Earlier;
    }

    public override B Choose<A, B>(Y key, string item, A marker, B first, B last)
    {
        Old = Earlier;
        return base.Choose<A, B>(key, item, marker, first, last);
    }
}

public sealed class WithId<T> : Inventory<int, T>
{
    public T Old;

    public WithId(T initial, int seed) : base(seed, initial, seed) => Old = initial;

    public override B Choose<A, B>(int key, T item, A marker, B first, B last)
    {
        Old = Last;
        return base.Choose<T, B>(key, item, item, last, first);
    }
}

public class Thin<X, Y> : Catalog<Y, X>
{
    public Y Before;
    public X Initial;

    public Thin(X item, Y key) : base(key, item)
    {
        Before = Keep;
        Initial = Value;
    }

    public override B Route<A, B>(Y key, X value, A marker, B first, B last)
    {
        Before = Keep;
        return base.Route<A, B>(key, value, marker, last, first);
    }
}

public sealed class ThinLeaf<T> : Thin<int, T>
{
    public ThinLeaf(T key, int item) : base(item, key) { }
}

public class PreserveSlot<X, Y> : Inventory<Y, X>
{
    public PreserveSlot(X item, Y key, int seed) : base(key, item, seed) { }

    public virtual B Choose<A, B>(X key, Y item, A marker, B first, B last) => first;
    public override B Choose<A, B>(Y key, X item, A marker, B first, B last) => last;
}

public class Swapped<X, Y> : Channel<Y, X>
{
    public int[]? Values;

    public Swapped(X item, Y key, int mode) : base(key, item, mode) { }

    public override B Map<A, B>(X item, Y key, A marker, B first, B last)
        => base.Map<A, B>(item, key, marker, last, first);

    public override B Pick<A, B>(A marker, B first, B last)
    {
        if (Values != null) Mode = Values[0];
        return base.Pick<A, B>(marker, last, first);
    }
}

public class SecondBranch<X, Y> : Swapped<Y, X>
{
    public SecondBranch(X key, Y item, int mode) : base(item, key, mode) { }

    public override B Map<A, B>(Y item, X key, A marker, B first, B last)
        => base.Map<A, B>(item, key, marker, last, first);
}

public class HiddenBranch<X, Y> : Swapped<X, Y>
{
    public HiddenBranch(X item, Y key, int mode) : base(item, key, mode) { }

    public new virtual B Pick<A, B>(A marker, B first, B last) where A : class => first;
}

public sealed class Attached : Channel<string, int>
{
    public Attached(int item) : base("attached", item, 1) { }

    public override B Pick<A, B>(A marker, B first, B last) => first;
}

public static class DerivedApp
{
    public static int Control(int x)
    {
        var router = new Router<int>();
        return router.Choose<int>(x, x - 5, x + 9);
    }

    public static int Override(int x)
    {
        Router<int> router = new Last<int>();
        return router.Choose<int>(x, x - 7, x + 11);
    }

    public static int Text(int x)
    {
        Router<string> router = new Last<string>();
        return x + router.Choose<string>("k", "a", "wide").Length;
    }

    public static int Both(int x)
    {
        Router<int> a = new Last<int>();
        Router<string> b = new Last<string>();
        return 5 * b.Choose<int>("a", x + 11, x - 1) - a.Choose<int>(x, ~x, x + 4);
    }

    public static int BaseCall(int x)
    {
        Router<int> a = new Flipped<int>();
        Router<string> b = new Flipped<string>();
        var first = a.Choose<int>(x, x - 23, x + 3);
        var other = b.Choose<int>("", x - 7, x - 5);
        var text = b.Choose<string>("s", "left", "xyz");
        return first - 3 * other + text.Length;
    }

    public static int Hide(int x)
    {
        Router<string> h = new Hidden<string>();
        return h.Choose<int>("", x + 3, ~x);
    }

    public static int Direct(int x) => new Last<int>().Choose<int>(x, ~x, x + 3);

    public static int Chain(int x)
    {
        Router<int> p = new Second<int>();
        return p.Choose<int>(x, x - 29, x + 33);
    }

    public static int Repeat(int x)
    {
        Router<int> a = new Second<int>();
        Router<string> b = new Second<string>();
        Router<int> c = new Inherit<int>();
        var text = a.Choose<string>(x, "a", "second");
        return b.Choose<int>("k", ~x, x + 5) - c.Choose<int>(x, x + 2, x - 9) + text.Length;
    }

    public static int CrossImage(int x)
    {
        Router<int> a = new Last<int>();
        Router<string> b = new Second<string>();
        Router<int> c = new Flipped<int>();
        var r = a.Forward<int>(x, x + 18, x - 14);
        var s = b.Forward<int>("k", x - 2, x + 1);
        return 3 * r - s + c.Forward<string>(x, "first", "xy").Length;
    }

    private static Func<int, string, string, string>? number;
    private static Func<string, string, string, string>? text;
    private static Func<int, int, int, int>? flipped;
    private static Func<int, int, int, int>? remote;

    public static int Save(int x)
    {
        Router<int> a = new Last<int>();
        Router<string> b = new Second<string>();
        Router<int> c = new Flipped<int>();
        number = a.Choose<string>;
        text = b.Choose<string>;
        flipped = c.Choose<int>;
        remote = a.Forward<int>;
        return x + number(x, "left", "end").Length;
    }

    public static int Restore(int x)
    {
        GC.Collect();
        return number!(x, "a", "bcd").Length + text!("k", "aa", "bbbbb").Length * 7
            - flipped!(x, ~x, x - 3) + remote!(x, x - 9, x + 7);
    }

    public static int Other(int x)
    {
        _ = new Router<string>();
        return x + 19;
    }

    public static int Fields(int x)
    {
        var leaf = new Decision<int>(x + 9, x);
        Tally<int> middle = leaf;
        Ledger<int> root = leaf;
        var result = root.Forward<int>(x - 7, 29, 41);
        return result + leaf.Count * 7 - middle.Count * 3 + root.Count
            + leaf.Current + middle.Middle - root.Last - root.Initial + leaf.Start;
    }

    public static int FieldText(int x)
    {
        var leaf = new Decision<string>("hello", x);
        Ledger<string> root = leaf;
        Tally<string> middle = leaf;
        leaf.Note = "keep";
        var text = root.Choose<string>("world!", "a", "abc");
        GC.Collect();
        var result = root.Forward<int>("k", x + 3, x + 7);
        return text.Length + result + leaf.Current.Length + middle.Middle.Length * 3
            + root.Last.Length * 5 + root.Initial.Length * 7 + leaf.Note.Length
            + leaf.Count + root.Count - middle.Count;
    }

    public static int RootFields(int x)
    {
        var root = new Ledger<int>(x, 0);
        var result = root.Choose<int>(x + 3, x, 5);
        return result + root.Count + root.Last - root.Initial;
    }

    public static int TwoClosures(int x)
    {
        var a = new Decision<int>(x + 1, 0);
        var b = new Decision<string>("warm", 3);
        Ledger<int> left = a;
        Ledger<string> right = b;
        var first = left.Forward<string>(x - 1, "xx", "z");
        var second = right.Choose<int>("cold", x + 4, -x);
        return first.Length + second + a.Current + b.Current.Length + left.Count * 2 - right.Count;
    }

    private static Func<string, int, int, int>? stateful;

    public static int SaveFields(int x)
    {
        Ledger<string> source = new Decision<string>("fresh", 0);
        stateful = source.Forward<int>;
        return x + source.Initial.Length;
    }

    public static int ReadFields(int x)
    {
        GC.Collect();
        return stateful!("next", x - 11, x + 19);
    }

    public static int LocalFields(int x)
    {
        var leaf = new Remember<int>(x + 3);
        Router<int> parent = leaf;
        var result = parent.Forward<int>(x - 5, x + 1, ~x);
        return result + leaf.Prior * 2 + leaf.Previous + leaf.Mirror - leaf.Tag.Length;
    }

    public static int TracedFields(int x)
    {
        var leaf = new Remember<int>(x + 3);
        leaf.Buffer = new int[2];
        leaf.Buffer[1] = x - 11;
        leaf.Saved = "tracked";
        GC.Collect();
        return leaf.Buffer[1] + ((string)leaf.Saved).Length;
    }

    public static int InheritedFields(int x)
    {
        var leaf = new History<string>("origin", x);
        Ledger<string> root = leaf;
        var result = root.Forward<int>("changed", x + 11, x - 5);
        GC.Collect();
        return result + root.Last.Length * 3 + leaf.Middle.Length + leaf.Key.Length + leaf.Count;
    }

    public static int MiddleFields(int x)
    {
        var middle = new Tally<int>(x + 1, x);
        Ledger<int> root = middle;
        return root.Choose<int>(x - 3, x, 13) + middle.Count + root.Count;
    }

    public static int PairRoot(int x)
    {
        var a = new Options<int>();
        return a.Pick<string, int>("probe", ~x, x + 8) - a.Pick<int, string>(x, "a", "later").Length;
    }

    public static int PairDerived(int x)
    {
        Options<int> a = new Later<int>();
        Options<string> b = new Further<string>();
        return a.Pick<string, int>("marker", x, x + 17) + b.Pick<int, string>(x, "a", "later").Length;
    }

    public static int PairDirect(int x)
    {
        var leaf = new Further<int>();
        return leaf.Pick<int, int>(x, x - 29, x + 3) - leaf.Pick<string, string>("a", "b", "four").Length;
    }

    public static int PairForward(int x)
    {
        Options<string> a = new Further<string>();
        var first = a.Forward<string, int>("a", x + 11, ~x);
        var second = a.Forward<int, string>(x, "bb", "c");
        return first + second.Length;
    }

    public static int PairReverse(int x)
    {
        Options<int> a = new Later<int>();
        return a.Reverse<int, string>("a", x - 2, x + 9) - a.Reverse<string, int>(x, "", "third").Length;
    }

    public static int PairBound(int x)
    {
        Options<int> a = new Later<int>();
        return a.Bound<string, int>("ok", ~x, x - 3);
    }

    public static int BothReferences(int x)
    {
        Options<int> a = new Later<int>();
        return x + a.Bound<string, string>("ok", "short", "longer").Length;
    }

    public static int PairRoute(int x)
    {
        Options<string> a = new Further<string>();
        Options<int> b = new Later<int>();
        var first = a.Route<int, string>("key", x, "a", "later");
        var next = b.Route<string, int>(x, "marker", x + 3, ~x);
        return first.Length - next;
    }

    public static int PairFields(int x)
    {
        Options<string> a = new Further<string>();
        var value = a.Store<int, int>("new", x, x + 13);
        GC.Collect();
        return value + a.Current.Length;
    }

    public static int Triple(int x)
    {
        Options<string> a = new Later<string>();
        return a.Third<int, string, int>(x, "marker", ~x)
            + a.Third<string, int, string>("a", x, "final").Length;
    }

    public static int Eight(int x)
    {
        Options<int> a = new Later<int>();
        return a.Wide<int, string, int, string, string, int, int, string>(x, "", 0, "m", "n", x, ~x, "abcd").Length
            + a.Wide<string, int, string, int, int, string, string, int>("", x, "a", x, ~x, "b", "c", ~x);
    }

    private static Func<string, int, int, int>? selected;
    private static Func<int, string, string, string>? forwarded;
    private static Func<string, int, int, int>? reversed;
    private static Func<string, int, int, int>? fixedChoice;
    private static Func<int, string, int, int, int>? routed;
    private static Func<int, int, int, string, string, int, int, string, string>? wide;

    public static int SavePair(int x)
    {
        Options<string> a = new Further<string>();
        Options<int> b = new Later<int>();
        Options<int> c = new Concrete();
        selected = a.Pick<string, int>;
        forwarded = b.Forward<int, string>;
        reversed = a.Reverse<int, string>;
        fixedChoice = c.Pick<string, int>;
        routed = b.Route<string, int>;
        wide = b.Wide<int, int, int, string, string, int, int, string>;
        return x + selected("a", 1, 2);
    }

    public static int ReadPair(int x)
    {
        GC.Collect();
        return selected!("a", x, x + 7) + forwarded!(x, "a", "later").Length
            - reversed!("b", x, ~x) + fixedChoice!("c", x + 3, 9)
            + routed!(x, "key", x, x + 4) + wide!(x, x, 0, "a", "b", x, 2, "bc").Length;
    }

    public static int DualRoot(int x)
    {
        var left = new Inventory<int, string>(x + 1, "old", x);
        var right = new Inventory<string, int>("before", x, 2);
        var a = left.Choose<string, int>(x - 4, "hello", "mark", x - 8, ~x);
        var b = right.Forward<int, string>("after", x + 2, x, "a", "last");
        return a + b.Length + left.Start - left.Last.Length + right.Start.Length + right.Last + left.Count;
    }

    public static int DualOverride(int x)
    {
        var leaf = new Shelf<int, string>(x + 11, "initial", 1);
        Stock<int, string> middle = leaf;
        Inventory<int, string> root = leaf;
        var result = root.Forward<string, int>(x - 7, "updated", "mark", ~x, x + 17);
        middle.Last = "hide";
        GC.Collect();
        return result + root.Count + root.Start + root.Last.Length + leaf.Origin.Length + leaf.Old.Length
            + leaf.Current - middle.Previous + middle.Last.Length;
    }

    public static int DualOther(int x)
    {
        var leaf = new Shelf<string, int>("start", x, 2);
        Inventory<string, int> root = leaf;
        var first = root.Choose<int, string>("t", x + 1, 0, "left", "right");
        var second = root.Forward<string, int>("result", x - 3, "id", x - 4, x + 5);
        return first.Length + second + leaf.Current.Length + leaf.Previous.Length + leaf.Old
            - root.Last + leaf.Origin + root.Count;
    }

    public static int DualRepeated(int x)
    {
        Inventory<int, int> numbers = new Shelf<int, int>(x, x - 9, x);
        Inventory<string, string> words = new Shelf<string, string>("foo", "base", 3);
        var result = numbers.Choose<int, int>(x + 2, x + 4, x, x - 5, x - 8);
        var choice = words.Choose<string, string>("bar", "last", "a", "b", "chosen");
        return result - numbers.Last + numbers.Start + choice.Length + words.Last.Length + words.Start.Length;
    }

    public static int DualDirect(int x)
    {
        var leaf = new Shelf<int, string>(x, "initial", 0);
        return leaf.Choose<int, int>(x + 2, "ok", 1, x, x + 4) + leaf.Current;
    }

    public static int DualUnary(int x)
    {
        var leaf = new Stock<string, int>("key", 12, 1);
        Inventory<string, int> root = leaf;
        var first = root.Replace<string>("a", x, "replacement");
        var second = root.Replace<int>("b", x + 8, x + 3);
        return first.Length + second + root.Last + leaf.Last;
    }

    public static int DualTogether(int x)
    {
        var a = new Shelf<int, string>(x + 3, "origin", 1);
        var b = new Shelf<int, int>(x - 7, x, 2);
        Inventory<int, string> text = a;
        Inventory<int, int> number = b;
        var left = text.Choose<int, int>(x - 3, "after", 0, ~x, x + 8);
        var right = number.Choose<int, int>(x + 5, x + 2, 0, x - 1, ~x);
        GC.Collect();
        return left - right + a.Current + b.Current + text.Last.Length - number.Last + number.Count;
    }

    public static int DualInherited(int x)
    {
        var leaf = new BoundStock<int, string>(x, "start", 1);
        Inventory<int, string> root = leaf;
        var result = root.Forward<string, int>(x + 4, "item", "m", x, ~x);
        return result + root.Last.Length + leaf.Previous;
    }

    private static Func<int, string, int, int, int, int>? dual;
    private static Func<int, int, int, int, int, int>? otherDual;
    private static Func<string, int, string, string, string, string>? dualForward;
    private static Func<string, int, int, int>? dualUnary;

    public static int SaveDual(int x)
    {
        Inventory<int, string> a = new Shelf<int, string>(x, "key", 0);
        Inventory<string, int> b = new Shelf<string, int>("a", x, 1);
        Inventory<int, int> c = new Shelf<int, int>(x, x, 2);
        dual = a.Choose<int, int>;
        otherDual = c.Choose<int, int>;
        dualForward = b.Forward<string, string>;
        dualUnary = b.Replace<int>;
        return dual(x, "live", 1, ~x, x + 9);
    }

    public static int ReadDual(int x)
    {
        GC.Collect();
        return dual!(x, "key", x, ~x, x + 2) + dualForward!("val", x, "key", "a", "long").Length
            + dualUnary!("again", x, x - 3) - otherDual!(x, x, 2, ~x, x + 5);
    }

    public static int Exchange(int x)
    {
        var leaf = new Exchanged<string, int>("start", x, 2);
        Inventory<int, string> root = leaf;
        leaf.Values = new int[1];
        leaf.Values[0] = x + 13;
        GC.Collect();
        var value = root.Forward<string, int>(x + 7, "next", "key", ~x, x - 9);
        return value + root.Count + leaf.Before.Length + leaf.Prior + root.Last.Length + leaf.Values[0];
    }

    public static int ExchangeDirect(int x)
    {
        var leaf = new Exchanged<int, string>(x, "abc", 4);
        var value = leaf.Choose<int, string>("new", x + 3, 1, "first", "last");
        return value.Length + leaf.Before + leaf.Prior.Length;
    }

    public static int ExchangeLayers(int x)
    {
        var leaf = new RoundTrip<int, string>(x + 2, "warm", 0);
        Inventory<int, string> root = leaf;
        var first = root.Choose<int, string>(x, "change", x, "a", "first");
        var second = root.Forward<string, int>(x - 1, "last", "k", x - 3, x + 11);
        return first.Length + second - leaf.Prior + leaf.Before.Length + leaf.Prefix.Length + root.Count;
    }

    public static int InheritExchange(int x)
    {
        Inventory<string, int> root = new Inverted<string, int>("initial", x, 1);
        return root.Choose<string, int>("key", x - 1, "marker", x - 3, ~x) + root.Last + root.Count;
    }

    public static int RepeatOwner(int x)
    {
        var a = new Repeated<int, string>(x, "key", 1);
        var b = new Repeated<int, int>(x - 1, x, 2);
        Inventory<int, int> first = a;
        Inventory<int, int> last = b;
        var r = first.Choose<int, int>(x, x + 1, x, ~x, 9);
        var s = last.Choose<int, int>(x - 3, x + 3, x, x - 7, 11);
        return a.Value + b.Value + r - s + a.Extra.Length + b.Extra;
    }

    public static int PartialOwner(int x)
    {
        var a = new WithTextLeaf<string, int>("name", x, 1);
        Inventory<int, string> root = a;
        var first = root.Forward<int, string>(x + 3, "entry", x, "a", "last");
        var next = root.Choose<string, int>(x - 2, "other", "marker", x - 9, x + 7);
        return a.Old.Length + a.Label.Length + a.Previous - next + first.Length + root.Last.Length;
    }

    public static int PartialId(int x)
    {
        var leaf = new WithId<string>("previous", x);
        Inventory<int, string> root = leaf;
        var value = root.Forward<int, int>(x + 5, "next", x, x + 3, x - 1);
        return root.Start + root.Last.Length + value + leaf.Old.Length;
    }

    private static Func<int, int, int, int, int, int>? repeatedText;
    private static Func<int, int, int, int, int, int>? repeatedNumber;
    private static Func<int, string, int, int, int, int>? exchanged;
    private static Func<int, string, int, int, int, int>? partial;

    public static int SaveReordered(int x)
    {
        var a = new Repeated<int, string>(x, "one", 1);
        var b = new Repeated<int, int>(x, 2, 3);
        a.Choice = new int[1];
        a.Choice[0] = 3;
        b.Choice = new int[1];
        b.Choice[0] = 7;
        Inventory<int, int> first = a;
        Inventory<int, int> last = b;
        Inventory<int, string> c = new Inverted<int, string>(x, "third", 4);
        Inventory<int, string> d = new WithTextLeaf<string, int>("name", x, 0);
        repeatedText = first.Choose<int, int>;
        repeatedNumber = last.Choose<int, int>;
        exchanged = c.Choose<int, int>;
        partial = d.Forward<int, int>;
        return x + 7;
    }

    public static int RestoreReordered(int x)
    {
        GC.Collect();
        return repeatedText!(x, 1, 2, x + 19, x + 3) - repeatedNumber!(x, 3, 4, x - 5, x + 11)
            + exchanged!(x, "item", 0, ~x, 9) + partial!(x, "message", 1, x + 3, x - 7);
    }

    public static int LocalAnchor(int x)
    {
        var leaf = new ThinLeaf<string>("original", x);
        GC.Collect();
        return leaf.Before.Length + leaf.Initial;
    }

    public static int LocalSlot(int x)
    {
        var leaf = new Thin<string, int>("item", x);
        var result = leaf.Route<int, string>(x + 1, "new", x, "left", "right");
        return leaf.Before + leaf.Initial.Length + result.Length;
    }

    public static int EqualArguments(int x)
    {
        Inventory<int, int> root = new PreserveSlot<int, int>(x, x, 0);
        return root.Choose<int, int>(x, x, 1, x - 5, x + 13);
    }

    public static int ContractRoot(int x)
    {
        var owner = new Channel<int, string>(x, "before", 0);
        IRoute<string, int> route = owner;
        var picked = route.Map<string, int>("updated", x + 9, "key", x - 5, x + 3);
        var value = route.Recall<string>(x + 1, "next", "value");
        return owner.Key + owner.Item.Length + value.Length + picked;
    }

    public static int ContractSame(int x)
    {
        IRoute<int, int> route = new Channel<int, int>(x, x, 0);
        return route.Map<int, int>(x - 9, x + 4, x, ~x, x + 11);
    }

    public static int ContractDerived(int x)
    {
        var owner = new Swapped<string, int>("start", x, 1);
        IRoute<string, int> route = owner;
        var mapped = route.Map<int, string>("after", x - 5, x, "yes", "longer");
        var value = route.Recall<int>(x - 3, "now", x + 8);
        return value + owner.Key - owner.Item.Length + mapped.Length;
    }

    public static int ContractLayers(int x)
    {
        var owner = new SecondBranch<int, string>(x, "start", 0);
        IRoute<string, int> route = owner;
        IBranch<int, string> branch = owner;
        var mapped = route.Map<int, int>("after", x - 5, x, ~x, x - 11);
        return mapped + branch.Pick<string, int>("key", x + 5, x - 7) + owner.Key;
    }

    public static int ContractHidden(int x)
    {
        IBranch<string, int> branch = new HiddenBranch<int, string>(x, "text", 0);
        return branch.Pick<string, int>("key", ~x, x + 7);
    }

    public static int ContractBranches(int x)
    {
        IBranch<int, string> left = new Swapped<string, int>("key", x, 1);
        IBranch<string, int> right = new Swapped<int, string>(x, "key", 0);
        IBranch<int, string> other = new Mirror<string, int>();
        var a = left.Pick<string, int>("a", x + 3, ~x);
        var b = right.Pick<string, int>("b", x + 9, x + 13);
        return a - b + other.Pick<string, int>("c", x + 21, x - 7);
    }

    public static int ContractConcrete(int x)
    {
        var owner = new Attached(x);
        IBranch<string, int> face = owner;
        var a = face.Pick<string, int>("test", ~x, x + 5);
        Channel<string, int> parent = owner;
        return a + parent.Pick<string, int>("test", x - 7, x + 9) - parent.Item;
    }

    public static int ContractIdentity(int x)
    {
        Channel<int, string> parent = new SecondBranch<int, string>(x, "live", 0);
        IBranch<int, string> face = parent;
        Func<string, int, int, int> a = face.Pick<string, int>;
        Func<string, int, int, int> b = parent.Pick<string, int>;
        return a("a", x + 1, x + 7) + b("b", x, ~x) + (a == b ? 3 : 5);
    }

    public static int ContractMethodOrder(int x)
    {
        var parent = new Channel<int, string>(x, "root", 1);
        IBranch<int, string> face = parent;
        Func<string, int, int, int> a = parent.Pick<string, int>;
        Func<string, int, int, int> b = face.Pick<string, int>;
        return a("a", x - 1, x) - b("b", ~x, x - 7) + (a == b ? 13 : 17);
    }

    public static int ContractMirror(int x)
    {
        IBranch<int, string> left = new Mirror<string, int>();
        IBranch<string, int> right = new Mirror<int, string>();
        return left.Pick<string, int>("a", x + 9, ~x) + right.Pick<string, int>("b", x - 3, x);
    }

    public static int ContractTwins(int x)
    {
        var owner = new TwoRoutes<int, string>();
        IBranch<int, string> first = owner;
        IBranch<string, int> second = owner;
        Func<string, int, int, int> a = first.Pick<string, int>;
        Func<string, int, int, int> b = second.Pick<string, int>;
        return a("a", x + 1, x) + b("b", ~x, x - 2) + (a == b ? 11 : 19);
    }

    public static int ContractSlots(int x)
    {
        var owner = new TwoRoutes<int, string>();
        IRoute<string, int> first = owner;
        IRoute<int, string> second = owner;
        var a = first.Map<int, int>("left", x, x + 2, x + 7, ~x);
        var b = second.Map<int, int>(x, "right", x + 1, x - 5, x + 9);
        return a + b - second.Recall<int>("name", x, x + 4);
    }

    private static Func<string, int, int, int>? leftBranch;
    private static Func<string, int, int, int>? rightBranch;
    private static Func<string, int, int, int>? mirrorBranch;
    private static Func<int, int, int, int, int, int>? sameRoute;

    public static int SaveContracts(int x)
    {
        var a = new Swapped<string, int>("first", x, 1);
        var b = new Swapped<int, string>(x, "second", 0);
        a.Values = new int[1];
        b.Values = new int[1];
        a.Values[0] = 0;
        b.Values[0] = 1;
        IBranch<int, string> left = a;
        IBranch<string, int> right = b;
        IBranch<int, string> other = new Mirror<string, int>();
        IRoute<int, int> same = new Channel<int, int>(x, x, 0);
        leftBranch = left.Pick<string, int>;
        rightBranch = right.Pick<string, int>;
        mirrorBranch = other.Pick<string, int>;
        sameRoute = same.Map<int, int>;
        return x - 3;
    }

    public static int RestoreContracts(int x)
    {
        GC.Collect();
        return leftBranch!("a", x - 3, x + 17) - rightBranch!("b", x + 5, ~x)
            + mirrorBranch!("c", x, x + 9) + sameRoute!(x, x, x, ~x, x + 2);
    }

    public static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Sites.Read();
            return;
        }
        Console.WriteLine(Environment.Version);
        foreach (var method in typeof(DerivedApp).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.ReturnType != typeof(int)) continue;
            int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
            var f = method.CreateDelegate<Func<int, int>>();
            var results = Array.ConvertAll(values, f.Invoke);
            Console.WriteLine("DerivedApp\t" + method.Name + "\t" + string.Join("\t", results));
        }
    }
}
