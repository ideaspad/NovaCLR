using System;
using System.Collections.Generic;

namespace Unrelated;

public static class Transfer
{
    private sealed class Payload
    {
        public int Id;
    }

    public static int CopyData(int x)
    {
        var a = new int[8193];
        var b = new int[8194];
        a[0] = x;
        a[8192] = 9;
        b[8193] = 5;
        Array.Copy(a, b, a.Length);
        return b[0] + b[8192] + b[8193];
    }

    public static int CopyReference(int x)
    {
        var a = new Payload[2050];
        var b = new Payload[2051];
        a[0] = new Payload { Id = 3 };
        a[2049] = new Payload { Id = x };
        b[2050] = new Payload { Id = 2 };
        Array.Copy(a, b, a.Length);
        a[0].Id += 2;
        a[2049] = null;
        GC.Collect();
        return b[0].Id + b[2049].Id + b[2050].Id;
    }

    public static int Grow(int x)
    {
        var list = new List<Payload>();
        for (int i = 0; i < 5; ++i)
            list.Add(new Payload { Id = x + i });
        GC.Collect();
        return list[0].Id + list[4].Id + list.Count;
    }
}
