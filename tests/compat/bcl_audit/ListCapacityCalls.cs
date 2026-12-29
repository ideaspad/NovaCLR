using System;
using System.Collections.Generic;
using System.Reflection;

public static class Entry
{
    public static int Reserve(int x)
    {
        var list = new List<int>();
        int result = list.EnsureCapacity(x & 7);
        return result * 10 + list.Capacity;
    }

    public static int Existing(int x)
    {
        var list = new List<int>(7);
        list.Add(x);
        int current = list.EnsureCapacity(x & 7);
        return unchecked((current * 31 + list.Count) ^ list[0]);
    }

    public static int Grow(int x)
    {
        var list = new List<int>(3);
        list.Add(x);
        list.Add(~x);
        var alias = list;
        var cursor = list.GetEnumerator();
        if (!cursor.MoveNext()) return -1;
        int actual = alias.EnsureCapacity(4 + (x & 7));
        if (!cursor.MoveNext() || cursor.Current != ~x) return -2;
        return unchecked((actual * 31 + list.Capacity) ^ list[0] ^ list[1]);
    }

    public static int Shrink(int x)
    {
        var list = new List<int>(8);
        list.Add(x);
        list.Add(~x);
        list.Add(unchecked(x + 3));
        var cursor = list.GetEnumerator();
        list.Capacity = 3;
        list.Capacity = 3;
        if (!cursor.MoveNext() || cursor.Current != x) return -1;
        return unchecked((list.Capacity * 31 + list.Count) ^ list[2]);
    }

    public static int Resize(int x)
    {
        var list = new List<int>();
        list.Capacity = 17;
        list.Add(x);
        list.Capacity = 31;
        return unchecked(list.Capacity ^ list[0]);
    }

    public static int Release(int x)
    {
        var list = new List<int>(6);
        list.Add(x);
        list.Clear();
        list.Capacity = 0;
        int empty = list.Capacity;
        list.Add(~x);
        return unchecked((empty * 31 + list.Capacity) ^ list[0]);
    }

    public static int Large(int x)
    {
        var list = new List<int>(129);
        for (int i = 0; i < 129; i++) list.Add(unchecked(i + x));
        int capacity = list.EnsureCapacity(130);
        list.Capacity = 130;
        int hash = capacity * 31 + list.Capacity;
        for (int i = 0; i < 129; i++) hash = unchecked(hash * 31 + list[i]);
        return hash;
    }

    public static int WrongMinimum(int x)
    {
        var list = new List<int>(5);
        list.Add(x);
        var cursor = list.GetEnumerator();
        try { return list.EnsureCapacity(x | int.MinValue); }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "capacity" || !cursor.MoveNext() || cursor.Current != x) return -2;
            return unchecked((e.Message.Length * 31 + list.Capacity) * 31 + list.Count);
        }
    }

    public static int BelowCount(int x)
    {
        var list = new List<int>(5);
        list.Add(x);
        list.Add(~x);
        var cursor = list.GetEnumerator();
        try { list.Capacity = x & 1; return -1; }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName != "value" || !cursor.MoveNext() || cursor.Current != x) return -2;
            return unchecked((e.Message.Length * 31 + list.Capacity) * 31 + list.Count);
        }
    }

    public static int Missing(int x)
    {
        List<int> list = null;
        try { list.Capacity = x; return -1; }
        catch (NullReferenceException) { }
        try { return list.EnsureCapacity(x); }
        catch (NullReferenceException) { return 113; }
        catch (ArgumentOutOfRangeException e) { return e.ParamName == "capacity" ? 127 : -2; }
    }

    public static int EnsureFault(int x) => new List<int>().EnsureCapacity(x | int.MinValue);

    public static int SetFault(int x)
    {
        var list = new List<int>();
        list.Capacity = x | int.MinValue;
        return 0;
    }

    public static int EnsureShort(int x)
    {
        var list = new List<int>(3);
        var other = new List<int>((1 << 20) - 5);
        list.Add(x);
        return list.EnsureCapacity(4) ^ other.Count;
    }

    public static int SetShort(int x)
    {
        var list = new List<int>(3);
        var other = new List<int>((1 << 20) - 5);
        list.Add(x);
        list.Capacity = 6;
        return list.Capacity ^ other.Count;
    }

    public static int Exact(int x)
    {
        var list = new List<int>(3);
        var other = new List<int>((1 << 20) - 6);
        list.Add(x);
        int initial = list.EnsureCapacity(4);
        list.Capacity = 1;
        list.Capacity = 6;
        return unchecked(initial ^ other.Count ^ list[0]);
    }

    public static int Recover(int x)
    {
        var list = new List<int>(3);
        list.Add(x);
        list.Capacity = 1;
        int size = list.EnsureCapacity(3);
        return unchecked(size ^ list[0]);
    }

    private static void Layout(MethodInfo ensure, MethodInfo setter)
    {
        var flags = BindingFlags.NonPublic | BindingFlags.Instance;
        var items = typeof(List<int>).GetField("_items", flags);
        var version = typeof(List<int>).GetField("_version", flags);
        Console.WriteLine($"{ensure.MetadataToken} {setter.MetadataToken}");
        foreach (int count in new[] {0, 1, 2, 3, 4, 5, 7, 8, 9, 12, 15, 16, 17, 31, 32, 33, 63, 64, 65, 127, 128, 129, 511, 512, 513})
        {
            foreach (int initial in new[] {count, count + 3})
            {
                foreach (int request in new[] {-1, 0, count - 1, count, initial, initial + 1, initial * 2 + 7})
                {
                    foreach (bool reserve in new[] {false, true})
                    {
                        var list = new List<int>(initial);
                        for (int i = 0; i < initial; ++i) list.Add(-17 - i);
                        list.Clear();
                        for (int i = 0; i < count; ++i) list.Add(unchecked(i * 8191 + int.MinValue));
                        var before = (int[])items.GetValue(list);
                        int previous = (int)version.GetValue(list);
                        int result = 0;
                        string parameter = "-";
                        try
                        {
                            if (reserve) result = list.EnsureCapacity(request);
                            else list.Capacity = request;
                        }
                        catch (ArgumentOutOfRangeException error)
                        {
                            parameter = error.ParamName;
                        }
                        var after = (int[])items.GetValue(list);
                        Console.WriteLine($"{(reserve ? 1 : 0)} {count} {initial} {request} {previous} " +
                            $"{string.Join(' ', before)} {parameter} {result} {list.Count} {list.Capacity} " +
                            $"{version.GetValue(list)} {(before == after ? 1 : 0)} {string.Join(' ', after)}");
                    }
                }
            }
        }
    }

    public static void Main(string[] args)
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        var list = typeof(List<int>);
        var ensure = list.GetMethod(nameof(List<int>.EnsureCapacity), [typeof(int)]);
        var setter = list.GetProperty(nameof(List<int>.Capacity)).SetMethod;
        var core = typeof(object).Module;
        if (ensure.Module != core || setter.Module != core || ensure.MetadataToken != 0x0600A460 ||
            setter.MetadataToken != 0x0600A444 || Convert.ToHexString(core.ResolveSignature(ensure.MetadataToken)) != "20010808" ||
            Convert.ToHexString(core.ResolveSignature(setter.MetadataToken)) != "20010108")
            throw new Exception("unexpected public capacity methods");
        Console.Error.WriteLine(core.FullyQualifiedName);
        if (args.Length == 1 && args[0] == "layout") { Layout(ensure, setter); return; }
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        if (args.Length == 1 && args[0] == "sites")
        {
            var method = typeof(Entry).GetMethod(nameof(Missing));
            byte[] il = method.GetMethodBody().GetILAsByteArray();
            Console.WriteLine(Convert.ToHexString(il));
            foreach (MethodInfo target in new[] {setter, ensure})
            {
                int calls = 0;
                for (int i = 0; i < il.Length - 4; ++i)
                {
                    if (il[i] != 0x6f || il[i + 4] != 0x0a) continue;
                    var callee = method.Module.ResolveMethod(BitConverter.ToInt32(il, i + 1));
                    if (callee.Module != target.Module || callee.MetadataToken != target.MetadataToken) continue;
                    Console.WriteLine(i);
                    ++calls;
                }
                if (calls != 1) throw new Exception("ambiguous call site");
            }
            return;
        }
        if (args.Length == 1 && args[0] == "direct")
        {
            Console.WriteLine(string.Join(" ", Array.ConvertAll(inputs, Missing)));
            return;
        }
        if (args.Length != 0) throw new ArgumentException();
        foreach (var run in new Converter<int,int>[] {
            Reserve, Existing, Grow, Shrink, Resize, Release, Large, WrongMinimum, BelowCount, Missing,
            EnsureFault, SetFault, EnsureShort, SetShort, Exact, Recover
        })
        {
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, x => {
                try { return run(x); }
                catch (ArgumentOutOfRangeException e) when ((run == EnsureFault && e.ParamName == "capacity") ||
                    (run == SetFault && e.ParamName == "value")) { return 0; }
            })));
        }
    }
}
