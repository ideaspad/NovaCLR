#if GC_STRING_PINS
using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal static class StringPins
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static (GCHandle, GCHandle, GCHandle, WeakReference, IntPtr) Setup(int id)
    {
        char[] units = id switch
        {
            0 => [],
            1 => ['A', '\0', 'B'],
            2 => ['\uD83D', '\uDE00'],
            3 => ['\uD800'],
            4 => ['\uDFFF'],
            5 => ['\0'],
            6 => ['\u4E2D', '\u6587', '\0', '\0'],
            _ => throw new ArgumentOutOfRangeException(nameof(id))
        };
        string item = new string(units);
        int generation = GC.GetGeneration(item);
        string duplicate = new string(units);
        Array.Fill(units, 'X');
        var first = GCHandle.Alloc(item, GCHandleType.Pinned);
        var alias = GCHandle.Alloc(item, GCHandleType.Pinned);
        var other = GCHandle.Alloc(duplicate, GCHandleType.Pinned);
        Console.WriteLine($"new {id} {item.Length} {generation} " +
                          $"{(ReferenceEquals(item, duplicate) ? 1 : 0)} " +
                          $"{(ReferenceEquals(item, string.Empty) ? 1 : 0)}");
        return (first, alias, other, new WeakReference(item), first.AddrOfPinnedObject());
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Inspect(GCHandle alias, GCHandle other, WeakReference weak, IntPtr initial)
    {
        var current = alias.AddrOfPinnedObject();
        int length = ((string)alias.Target!).Length;
        byte[] storage = new byte[(length + 1) * 2];
        Marshal.Copy(current, storage, 0, storage.Length);
        Console.WriteLine($"pin {(weak.IsAlive ? 1 : 0)} {(current != IntPtr.Zero ? 1 : 0)} " +
                          $"{(current == initial ? 1 : 0)} {(current == other.AddrOfPinnedObject() ? 1 : 0)} " +
                          $"{Convert.ToHexString(storage)}");
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference Replace(GCHandle alias)
    {
        var next = new string(new char[] { 'Z', '\0' });
        alias.Target = next;
        return new WeakReference(next);
    }

    private static void Run(int id)
    {
        var (first, alias, other, weak, initial) = Setup(id);
        GC.Collect(0);
        first.Free();
        GC.Collect();
        Inspect(alias, other, weak, initial);
        other.Free();
        WeakReference next = Replace(alias);
        GC.Collect();
        Console.WriteLine($"replace {(weak.IsAlive ? 1 : 0)} {(next.IsAlive ? 1 : 0)} " +
                          $"{Marshal.ReadInt16(alias.AddrOfPinnedObject())}");
        alias.Target = null;
        GC.Collect();
        Console.WriteLine($"clear {(weak.IsAlive ? 1 : 0)} {(next.IsAlive ? 1 : 0)} " +
                          $"{(alias.AddrOfPinnedObject() == IntPtr.Zero ? 1 : 0)}");
        alias.Free();
    }

    public static void Main()
    {
        for (int id = 0; id < 7; ++id)
            Run(id);
    }
}
#endif
