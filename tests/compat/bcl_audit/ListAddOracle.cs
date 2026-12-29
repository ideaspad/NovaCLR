using System;
using System.Collections.Generic;
using System.Reflection;

internal static class Entry
{
    private static void Append(List<int> target, int item) => target.Add(item);

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8)
            throw new InvalidOperationException();
        var type = typeof(List<int>);
        var version = type.GetField("_version", BindingFlags.Instance | BindingFlags.NonPublic)!;
        var items = type.GetField("_items", BindingFlags.Instance | BindingFlags.NonPublic)!;
        var append = typeof(Entry).GetMethod(nameof(Append), BindingFlags.NonPublic | BindingFlags.Static)!;
        var code = append.GetMethodBody()!.GetILAsByteArray()!;
        int call = Array.IndexOf(code, (byte)0x6f);
        int token = BitConverter.ToInt32(code, call + 1);
        var target = append.Module.ResolveMethod(token)!;
        if (call < 0 || target != type.GetMethod("Add", [typeof(int)]))
            throw new InvalidOperationException();
        Console.WriteLine($"{token} {target.MetadataToken}");
        foreach (int capacity in new[] { 0, 1, 2, 3, 4, 7, 19, 64 })
        foreach (int count in new HashSet<int> { 0, capacity / 2, Math.Max(0, capacity - 1), capacity })
        foreach (int item in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
        {
            var list = new List<int>(capacity);
            for (int i = 0; i < count; i++) list.Add(unchecked(~item + i));
            var old = (int[])items.GetValue(list)!;
            for (int i = count; i < capacity; i++) old[i] = 1000 + i;
            int before = item == 1 ? int.MaxValue : item == -1 ? -1 : count;
            version.SetValue(list, before);
            Console.Write($"{capacity} {count} {before} {item}");
            foreach (int prior in old) Console.Write($" {prior}");
            Append(list, item);
            var current = (int[])items.GetValue(list)!;
            Console.Write($" {list.Capacity} {list.Count} {version.GetValue(list)} {Convert.ToInt32(old == current)}");
            foreach (int x in current) Console.Write($" {x}");
            Console.WriteLine();
        }
    }
}
