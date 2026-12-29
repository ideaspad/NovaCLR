using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;

static class Oracle
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void Set(List<int> list, int i, int value) => list[i] = value;
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void Remove(List<int> list, int i, int value) => list.RemoveAt(i);
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void Empty(List<int> list, int i, int value) => list.Clear();

    static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8)
            throw new InvalidOperationException();
        const BindingFlags fields = BindingFlags.NonPublic | BindingFlags.Instance;
        var version = typeof(List<int>).GetField("_version", fields);
        var items = typeof(List<int>).GetField("_items", fields);
        foreach (var invoke in new Action<List<int>, int, int>[] {Set, Remove, Empty})
        {
            var il = invoke.Method.GetMethodBody().GetILAsByteArray();
            int call = Array.IndexOf(il, (byte)0x6f);
            if (call < 0) throw new InvalidOperationException();
            int site = BitConverter.ToInt32(il, call + 1);
            var target = invoke.Method.Module.ResolveMethod(site);
            if (target.DeclaringType != typeof(List<int>)) throw new InvalidOperationException();
            Console.WriteLine($"{site} {target.MetadataToken}");
            foreach (int count in new[] {0, 1, 2, 5, 32})
            foreach (int start in new[] {0, int.MaxValue, -1})
            foreach (int at in new[] {int.MinValue, -1, 0, 1, count / 2, count - 1, count, int.MaxValue})
            {
                var list = new List<int>(count + 4);
                for (int i = 0; i < count; i++) list.Add(i == 0 ? int.MinValue : ~i);
                version.SetValue(list, start);
                int value = at ^ int.MaxValue;
                Console.Write($"{count} {list.Capacity} {at} {value} {unchecked((uint)start)} ");
                foreach (var x in (int[])items.GetValue(list)) Console.Write($"{x} ");
                try { invoke(list, at, value); Console.Write("return "); }
                catch (ArgumentOutOfRangeException e) when (e.ParamName == "index") { Console.Write("range "); }
                Console.Write($"{list.Count} {unchecked((uint)(int)version.GetValue(list))} ");
                foreach (var x in (int[])items.GetValue(list)) Console.Write($"{x} ");
                Console.WriteLine();
            }
        }
    }
}
