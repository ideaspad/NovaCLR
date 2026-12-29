using System;
using System.Reflection;
using Selection;

public sealed class Right : Selector<int>
{
    public override U Pick<U>(int seed, U left, U right) => right;
    public override U Pick<U>(U first, int middle, U last) => first;
    public Func<int, string, string, string> BaseAddress() => base.Pick<string>;

    public int DirectFirst(int x)
    {
        var a = base.Pick<int>(seed: x, left: x + 3, right: x - 9);
        Selector<int> parent = this;
        return a * 3 + parent.Pick<int>(seed: x, left: x - 14, right: x + 27);
    }

    public int VirtualFirst(int x)
    {
        Selector<int> parent = this;
        var a = parent.Pick<int>(seed: x, left: x - 14, right: x + 27);
        return a * 5 + base.Pick<int>(seed: x, left: x + 3, right: x - 9);
    }
}

public sealed class Other : Selector<string>
{
    public override U Pick<U>(string seed, U left, U right) => right;
}

public class Hidden : Selector<int>
{
    public new virtual U Pick<U>(int seed, U left, U right) => right;
}

public static class SelectorApp
{
    public static int Declaration(int x)
    {
        var value = new Selector<int>();
        return value.Pick<int>(seed: x, left: x + 17, right: x - 11);
    }

    public static int Override(int x)
    {
        Selector<int> value = new Right();
        return value.Pick<int>(seed: x, left: x + 17, right: x - 11);
    }

    public static int Overload(int x)
    {
        Selector<int> value = new Right();
        return value.Pick<int>(first: x + 7, middle: x, last: x + 41);
    }

    public static int NewSlot(int x)
    {
        Selector<int> value = new Hidden();
        return value.Pick<int>(seed: x, left: x - 19, right: x + 21);
    }

    public static int TextOwner(int x)
    {
        Selector<string> value = new Other();
        return value.Pick<int>("x", x + 5, x + 23);
    }

    public static int TextMethod(int x)
    {
        Selector<int> value = new Right();
        return value.Pick<string>(x, "left", "right").Length + x;
    }

    public static int DirectFirst(int x) => new Right().DirectFirst(x);

    public static int VirtualFirst(int x) => new Right().VirtualFirst(x);

    public static int BothOwners(int x)
    {
        Selector<int> numbers = new Right();
        Selector<string> words = new Other();
        return numbers.Pick<int>(first: x + 2, middle: x, last: x - 23) * 5
            + words.Pick<int>(x + 13, "s", x - 11);
    }

    public static int Address(int x)
    {
        Selector<int> value = new Right();
        var pick = new Func<int, string, string, string>(value.Pick<string>);
        return pick(x, "left", "right").Length;
    }

    public static int HiddenAddress(int x)
    {
        Selector<int> value = new Hidden();
        var pick = new Func<int, string, string, string>(value.Pick<string>);
        return x + pick(x, "old", "hidden").Length;
    }

    public static int AddressOverload(int x)
    {
        Selector<int> value = new Right();
        var a = new Func<int, string, string, string>(value.Pick<string>);
        var b = new Func<string, int, string, string>(value.Pick<string>);
        return x + a(x, "a", "right").Length * 7 + b("first", x, "b").Length;
    }

    public static int AddressBeforeCall(int x)
    {
        Selector<string> value = new Other();
        var pick = new Func<string, int, int, int>(value.Pick<int>);
        return pick("seed", x + 2, x + 11) - value.Pick<int>("seed", x - 19, x - 7);
    }

    public static int CallBeforeAddress(int x)
    {
        Selector<string> value = new Other();
        var a = value.Pick<int>("seed", x + 9, x - 13);
        var pick = new Func<string, int, int, int>(value.Pick<int>);
        return a * 3 + pick("seed", x - 11, x + 7);
    }

    public static int Identity(int x)
    {
        var item = new Right();
        Selector<int> value = item;
        var a = new Func<int, string, string, string>(value.Pick<string>);
        var b = new Func<int, string, string, string>(value.Pick<string>);
        var direct = item.BaseAddress();
        if (a != b || a == direct || direct != item.BaseAddress()) return 101;
        return x + a(x, "l", "right").Length * 3 + direct(x, "l", "right").Length;
    }

    private static Func<int, string, string, string>? _selected;
    private static Func<int, string, string, string>? _hidden;
    private static Func<string, int, int, int>? _numeric;
    private static Func<int, string, string, string>? _direct;

    public static int Save(int x)
    {
        var item = new Right();
        Selector<int> value = item;
        Selector<int> hidden = new Hidden();
        Selector<string> words = new Other();
        _selected = new Func<int, string, string, string>(value.Pick<string>);
        _hidden = new Func<int, string, string, string>(hidden.Pick<string>);
        _numeric = new Func<string, int, int, int>(words.Pick<int>);
        _direct = item.BaseAddress();
        return x + _selected(x, "l", "right").Length * 11 + _hidden(x, "l", "right").Length;
    }

    public static int Restore(int x)
    {
        if (_selected == _direct || _hidden == _direct) return -991;
        return _hidden!(x, "l", "right").Length + 13 * _selected!(x, "l", "right").Length
            + 29 * _direct!(x, "direct", "override").Length + _numeric!("x", x - 6, x + 17);
    }

    public static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Sites.Read();
            return;
        }
        Console.WriteLine(Environment.Version);
        foreach (var method in typeof(SelectorApp).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.ReturnType != typeof(int)) continue;
            int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
            var f = method.CreateDelegate<Func<int, int>>();
            Console.WriteLine("SelectorApp\t" + method.Name + "\t" + string.Join("\t", Array.ConvertAll(values, f.Invoke)));
        }
    }
}
