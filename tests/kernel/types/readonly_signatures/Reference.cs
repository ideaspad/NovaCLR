using System;
using Positions;

static class Reference
{
    static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();
        foreach (int x in new[] { -71, 0, 17, int.MinValue, int.MaxValue })
        {
            Console.WriteLine($"Positions.UseFields Read {x} {UseFields.Read(x)}");
            Console.WriteLine($"Positions.UseFields FixedWrite {x} {UseFields.FixedWrite(x)}");
            Console.WriteLine($"Positions.UseFields Rebind {x} {UseFields.Rebind(x)}");
            Console.WriteLine($"Positions.Entry ByInstance {x} {Entry.ByInstance(x)}");
            Console.WriteLine($"Positions.Entry ByStatic {x} {Entry.ByStatic(x)}");
            Console.WriteLine($"Positions.Entry ReadInstance {x} {Entry.ReadInstance(x)}");
            Console.WriteLine($"Positions.Entry ReadStatic {x} {Entry.ReadStatic(x)}");
            Console.WriteLine($"Positions.Entry ReadGeneric {x} {Entry.ReadGeneric(x)}");
            Console.WriteLine($"Positions.Entry ReadDirect {x} {Entry.ReadDirect(x)}");
        }
    }
}
