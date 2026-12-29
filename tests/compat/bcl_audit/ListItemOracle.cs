using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;

static class Oracle
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Item(List<int> source, int index) => source[index];

    static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8)
            throw new InvalidOperationException();
        var method = typeof(Oracle).GetMethod(nameof(Item));
        var il = method.GetMethodBody().GetILAsByteArray();
        int call = Array.IndexOf(il, (byte)0x6f);
        if (call < 0) throw new InvalidOperationException();
        int site = BitConverter.ToInt32(il, call + 1);
        var target = method.Module.ResolveMethod(site);
        if (target != typeof(List<int>).GetProperty("Item").GetMethod)
            throw new InvalidOperationException();
        Console.WriteLine($"{site} {target.MetadataToken}");

        foreach (int count in new[] { 0, 1, 2, 4, 17, 63 })
        foreach (int extra in new[] { 0, 7 })
        {
            var list = new List<int>(count + extra);
            for (int i = 0; i < count; i++)
                list.Add(i switch { 0 => int.MinValue, 1 => int.MaxValue, _ => ~i });
            foreach (int index in new[] { int.MinValue, -1, 0, count / 2, count - 1, count,
                                          list.Capacity - 1, int.MaxValue })
            {
                Console.Write($"{list.Capacity} {list.Count} {index} ");
                foreach (int value in list) Console.Write($"{value} ");
                try
                {
                    int result = Item(list, index);
                    Console.WriteLine($"return {result}");
                }
                catch (ArgumentOutOfRangeException ex) when (ex.ParamName == "index")
                {
                    Console.WriteLine("range");
                }
            }
        }
    }
}
