using System;
using System.Runtime.CompilerServices;
using Width;

internal static class InheritedReference
{
    private sealed class Raw { internal byte First = 1; }

    private static nint At<T>(object target, ref T field) =>
        Unsafe.ByteOffset(ref Unsafe.As<Raw>(target).First, ref Unsafe.As<T, byte>(ref field));

    public static void Main()
    {
        var l = new Leaf();
        Console.WriteLine($"Header {At(l, ref l.Lead)} {At(l, ref l.Root)}");
        Console.WriteLine($"Record {At(l, ref l.A)} {At(l, ref l.Bits)} {At(l, ref l.Number)} {At(l, ref l.Code)} {At(l, ref l.Tag)} {At(l, ref l.End)} {At(l, ref l.Tail)} {At(l, ref l.B)}");
        Console.WriteLine($"Leaf {At(l, ref l.Last)} {At(l, ref l.Extra)} {At(l, ref l.Only)}");
        Console.WriteLine($"Tail {At(l, ref l.Tail.Left)} {At(l, ref l.Tail.Right)} {At(l, ref l.Tail.Flag)}");
        var s = new Small();
        Console.WriteLine($"Small {At(s, ref s.Code)} {At(s, ref s.Target)}");
        var b = new ByteRun();
        Console.WriteLine($"ByteRun {At(b, ref b.Target)} {At(b, ref b.B1)} {At(b, ref b.B2)} {At(b, ref b.B3)} {At(b, ref b.B4)} {At(b, ref b.B5)} {At(b, ref b.B6)} {At(b, ref b.B7)} {At(b, ref b.B8)}");
        var c = new Container();
        Console.WriteLine($"Container {At(c, ref c.Value)} {At(c, ref c.Code)} {At(c, ref c.Tag)} {At(c, ref c.Value.Root)}");
        var q = new SequentialChild();
        Console.WriteLine($"SequentialChild {At(q, ref q.Extra)}");
        var w = new WideChild();
        Console.WriteLine($"WideChild {At(w, ref w.Bits)} {At(w, ref w.Target)} {At(w, ref w.End)}");
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
        {
            Console.WriteLine($"Check {x} {Work.Check(x)}");
            Console.WriteLine($"Alias {x} {Work.Alias(x)}");
        }
    }
}
