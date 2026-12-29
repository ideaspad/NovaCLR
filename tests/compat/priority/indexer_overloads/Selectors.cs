using System;
using System.Reflection;
using Other;

public sealed class Desk
{
    public int this[string key] => key == "ink" ? 17 : 3;
    public int this[int number] => number + 11;
    public int this[int number, string key] => key == "ink" ? number + 27 : 1;
}

public sealed class LocalConflict
{
    public int this[object key, int position] => 1;
    public int this[int key, object position] => 2;
}

public static class Selectors
{
    public static int Local(int x)
    {
        var byNumber = typeof(Desk).GetProperty("Item", new Type[] { typeof(int) });
        var byText = typeof(Desk).GetProperty("Item", new Type[] { typeof(string) });
        var pair = typeof(Desk).GetProperty("Item", new Type[] { typeof(int), typeof(string) });
        if (byNumber == null || byText == null || pair == null) return -1;
        var d = new Desk();
        int n = (int)byNumber.GetValue(d, new object[] { 7 });
        int s = (int)byText.GetValue(d, new object[] { "ink" });
        int k = (int)pair.GetValue(d, new object[] { 5, "ink" });
        return x ^ (n + s * 2 + 3 * k);
    }

    public static int Imported(int x)
    {
        var text = typeof(Remote).GetProperty("Item", new Type[] { typeof(string) });
        var number = typeof(Remote).GetProperty("Item", new Type[] { typeof(int) });
        var pair = typeof(Remote).GetProperty("Item", new Type[] { typeof(string), typeof(int) });
        if (text == null || number == null || pair == null) return -2;
        var r = new Remote();
        int s = (int)text.GetValue(r, new object[] { "tea" });
        if (r.Seen != "tea") return -16;
        int n = (int)number.GetValue(r, new object[] { 8 });
        int k = (int)pair.GetValue(r, new object[] { "mint", 4 });
        if (r.Seen != "mint") return -17;
        return x ^ (s + 2 * n + 3 * k);
    }

    public static int ResultType(int x)
    {
        var yes = typeof(Remote).GetProperty("Item", typeof(int), new Type[] { typeof(string) });
        var no = typeof(Desk).GetProperty("Item", typeof(string), new Type[] { typeof(int) });
        if (yes == null || no != null) return -3;
        return x ^ (int)yes.GetValue(new Remote(), new object[] { "tea" });
    }

    public static int Miss(int x)
    {
        if (typeof(Remote).GetProperty("Item", new Type[0]) != null) return -4;
        if (typeof(Desk).GetProperty("Item", new Type[] { typeof(string), typeof(int) }) != null) return -5;
        if (typeof(Remote).GetProperty("missing", new Type[] { typeof(int) }) != null) return -6;
        return x ^ 71;
    }

    public static int Ambiguous(int x)
    {
        try { typeof(Desk).GetProperty("Item"); return -7; }
        catch (AmbiguousMatchException) { }
        try { typeof(Remote).GetProperty("Item"); return -8; }
        catch (AmbiguousMatchException) { }
        return x ^ 83;
    }

    public static int Nulls(int x)
    {
        try { typeof(Desk).GetProperty("Item", (Type[])null); return -9; }
        catch (ArgumentNullException) { }
        try { typeof(Remote).GetProperty(null, new Type[] { typeof(int) }); return -10; }
        catch (ArgumentNullException) { }
        return x ^ 97;
    }

    public static int BinderConflict(int x)
    {
        var types = new Type[] { typeof(int), typeof(int) };
        try { typeof(LocalConflict).GetProperty("Item", types); return -11; }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message != "Ambiguous match found for 'LocalConflict Int32 Item [System.Object, Int32]'.") return -20;
        }
        try { typeof(Conflict).GetProperty("Item", types); return -12; }
        catch (AmbiguousMatchException ex)
        {
            if (ex.Message != "Ambiguous match found for 'Other.Conflict Int32 Item [System.Object, Int32]'.") return -21;
        }
        return x ^ 111;
    }

    public static int Widen(int x)
    {
        var small = typeof(Desk).GetProperty("Item", new Type[] { typeof(short) });
        var large = typeof(Remote).GetProperty("Item", new Type[] { typeof(long) });
        if (small == null || large != null) return -13;
        return x ^ (int)small.GetValue(new Desk(), new object[] { 13 });
    }

    public static int NullEntry(int x)
    {
        try { typeof(Desk).GetProperty("Item", new Type[1]); return -14; }
        catch (ArgumentNullException) { return x ^ 127; }
    }

    public static int Dynamic(int x)
    {
        Type target = x < 0 ? typeof(Desk) : typeof(Remote);
        var byNumber = target.GetProperty("Item", new Type[] { typeof(int) });
        if (byNumber == null) return -15;
        if (x < 0) return x ^ (int)byNumber.GetValue(new Desk(), new object[] { 9 });
        return x ^ (int)byNumber.GetValue(new Remote(), new object[] { 6 });
    }

    public static int Write(int x)
    {
        var data = typeof(Measures).GetProperty("Item", typeof(int), new Type[] { typeof(int) });
        var hidden = typeof(Measures).GetProperty("Item", new Type[] { typeof(string) });
        if (data == null || hidden != null) return -18;
        var m = new Measures();
        data.SetValue(m, (short)15, new object[] { 7 });
        return x ^ (int)data.GetValue(m, new object[] { 9 });
    }

    public static int Zero(int x)
    {
        var a = typeof(Measures).GetProperty("Total", typeof(int), new Type[0]);
        var b = typeof(Measures).GetProperty("Total", typeof(string), new Type[0]);
        if (a == null || b != null) return -19;
        return x ^ (103 + (int)a.GetValue(new Measures()));
    }

    public static void Main()
    {
        foreach (var method in typeof(Selectors).GetMethods())
        {
            if (!method.IsStatic || method.ReturnType != typeof(int)) continue;
            var call = method.CreateDelegate<Func<int, int>>();
            Console.Write("Selectors\t" + method.Name);
            foreach (var x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + call(x));
            Console.WriteLine();
        }
    }
}
