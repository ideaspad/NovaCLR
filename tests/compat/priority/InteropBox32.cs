using System;
using System.Runtime.InteropServices.ComTypes;

internal sealed class InteropCarrier32
{
    internal object Before;
    internal object Current;
}

public static class InteropBox32Cases
{
    private static InteropCarrier32 link;
    private static object descriptor;

    public static int HeapAliases(int x)
    {
        var old = link;
        var value = new CONNECTDATA { pUnk = x, dwCookie = x + 1 };
        link = new InteropCarrier32 { Before = value };
        value.dwCookie = ~x;
        value.pUnk = x + 3;
        link.Current = value;
        GC.Collect();
        int prior = old == null ? x : (int)((CONNECTDATA)old.Current).pUnk;
        var a = (CONNECTDATA)link.Before;
        var b = (CONNECTDATA)link.Current;
        return prior ^ (int)a.pUnk ^ (int)b.pUnk ^ a.dwCookie ^ b.dwCookie;
    }

    public static int LargestPayload(int x)
    {
        object old = descriptor;
        TYPEATTR value = default;
        value.cFuncs = (short)x;
        value.guid = new Guid("11223344-5678-90ab-1234-9876543210fe");
        value.tdescAlias = new TYPEDESC { lpValue = (nint)(x + 15), vt = (short)(x + 16) };
        value.wTypeFlags = (TYPEFLAGS)(x + 18);
        descriptor = value;
        GC.Collect();
        int prior = old == null ? ~x : (int)((TYPEATTR)old).wTypeFlags;
        var copy = (TYPEATTR)descriptor;
        if (copy.guid != value.guid) return -42;
        return prior ^ copy.cFuncs ^ (int)copy.tdescAlias.lpValue ^ copy.tdescAlias.vt ^ (int)copy.wTypeFlags;
    }

    public static int ClearedReference(int x)
    {
        var data = new CONNECTDATA { pUnk = x };
        object boxed = data;
        data.pUnk = null;
        object empty = data;
        GC.Collect();
        if (((CONNECTDATA)empty).pUnk != null) return ~x;
        return (int)((CONNECTDATA)boxed).pUnk;
    }

    public static int OldToYoung(int x)
    {
        var owner = new InteropCarrier32();
        GC.Collect();
        var value = new CONNECTDATA { pUnk = x };
        owner.Before = value;
        for (int i = 0; i < 128; ++i)
        {
            value.dwCookie = i + x;
            owner.Current = value;
            if ((i & 31) == 0) GC.Collect(0);
        }
        GC.Collect();
        return (int)((CONNECTDATA)owner.Before).pUnk + ((CONNECTDATA)owner.Current).dwCookie;
    }

    public static int SharedBox(int x)
    {
        object box = new CONNECTDATA { pUnk = x, dwCookie = 7 };
        object[] pairs = new object[] { box, box };
        GC.Collect();
        var a = (CONNECTDATA)pairs[0];
        a.pUnk = "copy";
        GC.Collect();
        return object.ReferenceEquals(pairs[0], pairs[1]) && object.ReferenceEquals(a.pUnk, "copy")
            ? (int)((CONNECTDATA)pairs[1]).pUnk : ~x;
    }
}
