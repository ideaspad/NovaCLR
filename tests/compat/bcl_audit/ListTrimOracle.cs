using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Reflection;

public static class Entry
{
    public static int Empty(int x)
    {
        var list = new List<int>();
        list.TrimExcess();
        return list.Capacity;
    }

    public static int Tiny(int x)
    {
        var list = new List<int>(1);
        list.Add(x);
        list.Clear();
        list.TrimExcess();
        return list.Capacity;
    }

    public static int Threshold(int x)
    {
        var list = new List<int>(10);
        for (int i = 0; i < 9; i++) list.Add(unchecked(x + i));
        list.TrimExcess();
        return list.Capacity;
    }

    public static int Fraction(int x)
    {
        var list = new List<int>(7);
        for (int i = 0; i < 6; i++) list.Add(unchecked(x - i));
        list.TrimExcess();
        return list.Capacity;
    }

    public static int Shrink(int x)
    {
        var list = new List<int>(10);
        for (int i = 0; i < 8; i++) list.Add(unchecked(x * 31 + i));
        var alias = list;
        var cursor = list.GetEnumerator();
        if (!cursor.MoveNext()) return -1;
        alias.TrimExcess();
        list.TrimExcess();
        if (!cursor.MoveNext() || cursor.Current != alias[1]) return -2;
        return unchecked((list.Capacity * 31 + alias.Count) ^ list[0] ^ list[7]);
    }

    public static int Reuse(int x)
    {
        var list = new List<int>();
        int capacityHash = 0;
        for (int i = 0; i < 5; i++)
        {
            list.Add(unchecked(x + i));
            capacityHash = unchecked(31 * capacityHash + list.Capacity);
        }
        var cursor = list.GetEnumerator();
        list.Clear();
        try
        {
            cursor.MoveNext();
            return -1;
        }
        catch (InvalidOperationException) { }
        capacityHash = unchecked((capacityHash * 31 + list.Count) * 31 + list.Capacity);
        for (int i = 0; i < 9; i++)
        {
            list.Add(unchecked(x - i));
            capacityHash = unchecked(31 * capacityHash + list.Capacity);
        }
        return unchecked(capacityHash ^ list[0] ^ list[8]);
    }

    public static int Release(int x)
    {
        var list = new List<int>(17);
        list.Add(x);
        list.Clear();
        int before = list.Capacity;
        list.TrimExcess();
        int after = list.Capacity;
        list.Add(~x);
        return unchecked(((before * 31 + after) * 31 + list.Capacity) ^ list[0]);
    }

    public static int Missing(int x)
    {
        List<int> list = null;
        try { list.TrimExcess(); return -1; }
        catch (NullReferenceException) { return 73; }
    }

    // These inputs run normally on .NET. The VM limits the sum of retained
    // capacities in one invocation. No managed OutOfMemoryException is expected.
    public static int Retained(int x)
    {
        var list = new List<int>(8);
        var other = new List<int>((1 << 20) - 8);
        list.Add(x);
        list.Clear();
        for (int i = 0; i < 8; i++) list.Add(i ^ x);
        return list[7] ^ other.Count;
    }

    public static int NoCredit(int x)
    {
        var list = new List<int>(8);
        var other = new List<int>((1 << 20) - 8);
        list.Add(x);
        list.Clear();
        var next = new List<int>();
        next.Add(~x);
        return list.Capacity ^ other.Count ^ next[0];
    }

    public static int Credit(int x)
    {
        var list = new List<int>(8);
        var other = new List<int>((1 << 20) - 8);
        list.Add(x);
        list.Clear();
        list.TrimExcess();
        var next = new List<int>();
        for (int i = 0; i < 5; i++) next.Add(i ^ x);
        return list.Capacity ^ other.Count ^ next[4];
    }

    public static int Half(int x)
    {
        var list = new List<int>(8);
        var other = new List<int>((1 << 20) - 8);
        for (int i = 0; i < 4; i++) list.Add(unchecked(x + i));
        list.TrimExcess();
        var next = new List<int>();
        next.Add(~x);
        return list.Capacity ^ other.Count ^ next[0] ^ list[3];
    }

    public static int OneShort(int x)
    {
        var list = new List<int>(8);
        var other = new List<int>((1 << 20) - 8);
        for (int i = 0; i < 5; i++) list.Add(unchecked(x + i));
        list.TrimExcess();
        var next = new List<int>();
        next.Add(~x);
        return list.Capacity ^ other.Count ^ next[0] ^ list[3];
    }

    // Each workload fills 16 lists of length 32, or reuses the same list
    // for 16 identical fills. Capacity is observable after each final Add.
    public static int Fresh(int x)
    {
        int sum = 0;
        for (int n = 0; n < 16; n++)
        {
            var list = new List<int>();
            for (int i = 0; i < 32; i++) list.Add(unchecked(x + n + i));
            sum = unchecked(sum * 31 + list[31] + list.Capacity);
        }
        return sum;
    }

    public static int Refill(int x)
    {
        int sum = 0;
        var list = new List<int>();
        for (int n = 0; n < 16; n++)
        {
            list.Clear();
            for (int i = 0; i < 32; i++) list.Add(unchecked(x + n + i));
            sum = unchecked(sum * 31 + list[31] + list.Capacity);
        }
        return sum;
    }

    public static int TrimRefill(int x)
    {
        int sum = 0;
        var list = new List<int>();
        for (int n = 0; n < 16; n++)
        {
            list.Clear();
            list.TrimExcess();
            for (int i = 0; i < 32; i++) list.Add(unchecked(x + n + i));
            sum = unchecked(sum * 31 + list[31] + list.Capacity);
        }
        return sum;
    }

    private static void Layout(MethodInfo trim)
    {
        var flags = BindingFlags.NonPublic | BindingFlags.Instance;
        var items = typeof(List<int>).GetField("_items", flags);
        var version = typeof(List<int>).GetField("_version", flags);
        var caller = typeof(Entry).GetMethod(nameof(Empty));
        var il = caller.GetMethodBody().GetILAsByteArray();
        int call = Array.IndexOf(il, (byte)0x6F);
        int operand = BitConverter.ToInt32(il, call + 1);
        if (caller.Module.ResolveMethod(operand) != trim) throw new Exception("unexpected entry");
        Console.WriteLine($"{operand} {trim.MetadataToken}");
        foreach (int capacity in new int[] { 0, 1, 2, 3, 4, 5, 7, 9, 10, 11, 16, 20, 31, 37, 64 })
        {
            for (int count = 0; count <= capacity; count++)
            {
                var list = new List<int>(capacity);
                for (int i = 0; i < capacity; i++) list.Add(unchecked(17 + i * 65537));
                list.Clear();
                for (int i = 0; i < count; i++) list.Add(unchecked(int.MaxValue - i * 31));
                var before = (int[])items.GetValue(list);
                var old = (int[])before.Clone();
                int previous = (int)version.GetValue(list);
                list.TrimExcess();
                var after = (int[])items.GetValue(list);
                if (!old.AsSpan().SequenceEqual(before)) throw new Exception("modified retired storage");
                Console.WriteLine($"{capacity} {count} {previous} {string.Join(' ', old)} " +
                    $"{list.Capacity} {list.Count} {version.GetValue(list)} {(before == after ? 1 : 0)} {string.Join(' ', after)}");
            }
        }
    }

    private static void Time()
    {
        Converter<int, int>[] workloads = [ Fresh, Refill, TrimRefill ];
        for (int n = -2; n < 11; n++)
        {
            for (int k = 0; k < workloads.Length; k++)
            {
                var run = workloads[(n + 3 + k) % workloads.Length];
                int checksum = 0;
                long allocated = GC.GetAllocatedBytesForCurrentThread();
                long start = Stopwatch.GetTimestamp();
                for (int r = 0; r < 256; r++) checksum = unchecked(checksum * 31 + run(1));
                long elapsed = Stopwatch.GetTimestamp() - start;
                long bytes = GC.GetAllocatedBytesForCurrentThread() - allocated;
                if (n >= 0) Console.WriteLine($"{run.Method.Name}\t{n}\t256\t{elapsed}\t{Stopwatch.Frequency}\t{bytes}\t{checksum}");
            }
        }
    }

    // Observe every backing slot outside the timed region. Clear on Int32
    // may retain old data beyond Count, so checking only live items misses
    // an accidental clear, replacement, or copy of inactive slots.
    private static void Storage()
    {
        var flags = BindingFlags.NonPublic | BindingFlags.Instance;
        var type = typeof(List<int>);
        var items = type.GetField("_items", flags);
        var version = type.GetField("_version", flags);
        var add = type.GetMethod(nameof(List<int>.Add), [typeof(int)]);
        var clear = type.GetMethod(nameof(List<int>.Clear), Type.EmptyTypes);
        Console.WriteLine($"{add.MetadataToken} {clear.MetadataToken}");
        foreach (string label in new[] { nameof(Fresh), nameof(Refill), nameof(TrimRefill) })
        {
            List<int> list = null;
            void Step(char operation, int item)
            {
                var before = (int[])items.GetValue(list);
                if (operation == 'C') list.Clear();
                else if (operation == 'T') list.TrimExcess();
                else list.Add(item);
                var after = (int[])items.GetValue(list);
                Console.WriteLine($"{operation} {item} {list.Count} {list.Capacity} {version.GetValue(list)} " +
                    $"{(before == after ? 1 : 0)} {string.Join(' ', after)}");
            }
            Console.WriteLine(label);
            for (int n = 0; n < 16; n++)
            {
                if (n == 0 || label == nameof(Fresh)) list = new List<int>();
                if (label != nameof(Fresh)) Step('C', 0);
                if (label == nameof(TrimRefill)) Step('T', 0);
                for (int i = 0; i < 32; i++) Step('A', 1 + n + i);
            }
        }
    }

    public static void Main(string[] args)
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        var trim = typeof(List<int>).GetMethod(nameof(List<int>.TrimExcess), Type.EmptyTypes);
        if (trim.Module != typeof(object).Module || trim.MetadataToken != 0x0600A48A ||
            Convert.ToHexString(trim.Module.ResolveSignature(trim.MetadataToken)) != "200001")
            throw new Exception("unexpected TrimExcess");
        Console.Error.WriteLine(trim.Module.FullyQualifiedName);
        if (args.Length == 1 && args[0] == "layout") { Layout(trim); return; }
        if (args.Length == 1 && args[0] == "storage") { Storage(); return; }
        if (args.Length == 1 && args[0] == "time") { Time(); return; }
        if (args.Length != 0) throw new ArgumentException();
        int[] inputs = [ 0, 1, -1, int.MinValue, int.MaxValue ];
        foreach (var run in new Converter<int, int>[] {
            Empty, Tiny, Threshold, Fraction, Shrink, Reuse, Release, Missing,
            Retained, NoCredit, Credit, Half, OneShort, Fresh, Refill, TrimRefill
        })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}

