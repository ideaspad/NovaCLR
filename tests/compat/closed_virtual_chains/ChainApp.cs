using System;
using System.Reflection;
using Dispatch;

public class Middle : Choice<int>
{
    public override U Take<U>(int seed, U first, U last) => last;
}
public class Plain : Middle { }
public sealed class Replaced : Plain
{
    public override U Take<U>(int seed, U first, U last) => first;
}
public class Mask : Middle
{
    public new virtual U Take<U>(int seed, U first, U last) => first;
}
public sealed class MaskChild : Mask
{
    public override U Take<U>(int seed, U first, U last) => first;
}
public class Named : Label<string>
{
    public override string Read<U>(string first, string last, U key) => first;
}
public sealed class NamedChild : Named
{
    public override string Read<U>(string first, string last, U key) => last;
}
public class Note
{
    public string Text;
    public Note(string text) { Text = text; }
}
public sealed class DetailedNote : Note
{
    public DetailedNote(string text) : base(text) { }
}
public class Notes : Label<string>
{
    public override Note Read<U>(string first, string last, U key) => new Note(first);
}
public sealed class Details : Notes
{
    public override DetailedNote Read<U>(string first, string last, U key) => new DetailedNote(last);
}
public static class ChainApp
{
    public static int Control(int x)
    {
        Choice<int> p = new Middle();
        return p.Take<int>(x, x + 1, x - 7);
    }

    public static int Inherit(int x)
    {
        Choice<int> p = new Plain();
        return p.Take<int>(x, x + 3, x - 13);
    }

    public static int Replace(int x)
    {
        Choice<int> p = new Replaced();
        return p.Take<int>(x, x + 5, x - 21);
    }

    public static int Hidden(int x)
    {
        Choice<int> p = new MaskChild();
        return p.Take<int>(x, x + 9, x - 17);
    }

    public static int Groups(int x)
    {
        Choice<int> a = new Plain();
        Choice<int> b = new Replaced();
        Choice<int> c = new MaskChild();
        var f = new Func<int, string, string, string>(a.Take<string>);
        var g = new Func<int, string, string, string>(b.Take<string>);
        var h = new Func<int, string, string, string>(c.Take<string>);
        var copy = new Func<int, string, string, string>(b.Take<string>);
        if (f == g || g != copy || h == f) return -99;
        return x + 100 * f(x, "a", "bbb").Length + 10 * g(x, "aa", "bbbb").Length + h(x, "a", "zz").Length;
    }

    private static Func<int, string, string, string>? saved;
    private static Func<int, string, string, string>? other;
    public static int Save(int x)
    {
        Choice<int> p = new Replaced();
        Choice<int> q = new MaskChild();
        saved = p.Take<string>;
        other = q.Take<string>;
        return x;
    }

    public static int Restore(int x)
    {
        GC.Collect();
        return x + saved!(x, "abcd", "xy").Length + 7 * other!(x, "a", "bcd").Length;
    }

    public static int Covariant(int x)
    {
        Label<string> v = new Named();
        return x + ((string)v.Read<int>("ab", "cde", x)).Length;
    }

    public static int Narrow(int x)
    {
        Label<string> v = new NamedChild();
        return x - ((string)v.Read<int>("ab", "cde", x)).Length;
    }

    private static Func<string, string, int, object>? label;
    public static int SaveLabel(int x)
    {
        Label<string> v = new NamedChild();
        label = v.Read<int>;
        return x + ((string)label("x", "right", x)).Length;
    }

    public static int RestoreLabel(int x)
    {
        GC.Collect();
        return x - ((string)label!("first", "last", x)).Length;
    }

    public static int NotesCall(int x)
    {
        Label<string> p = new Notes();
        return x + ((Note)p.Read<int>("note", "other", x)).Text.Length;
    }

    private static Func<string, string, int, object>? detail;
    public static int SaveDetail(int x)
    {
        Label<string> p = new Details();
        detail = p.Read<int>;
        return x + ((DetailedNote)detail("old", "detail", x)).Text.Length;
    }

    public static int RestoreDetail(int x)
    {
        GC.Collect();
        return x - ((Note)detail!("start", "finish", x)).Text.Length;
    }

    public static int Other(int x)
    {
        Choice<string> p = new Choice<string>();
        return p.Take<int>("", x + 9, x + 11);
    }

    public static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            Sites.Read();
            return;
        }
        Console.WriteLine(Environment.Version);
        foreach (var method in typeof(ChainApp).GetMethods(BindingFlags.Public | BindingFlags.Static))
        {
            if (method.ReturnType != typeof(int)) continue;
            int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
            var f = method.CreateDelegate<Func<int, int>>();
            Console.WriteLine("ChainApp\t" + method.Name + "\t" + string.Join("\t", Array.ConvertAll(values, f.Invoke)));
        }
    }
}
