using System;
using System.Runtime.CompilerServices;
using System.Threading;

public struct LazyPoint
{
    public int X;
    public long Y;
    public LazyPoint(int x, long y) { X = x; Y = y; }
    public override string ToString()
    {
        int x = X;
        long y = Y;
        return "P(" + x.ToString() + "," + y.ToString() + ")";
    }
}

public struct PlainLazyStruct
{
    public int A;
    public PlainLazyStruct(int a) { A = a; }
}

public struct StructWithRef
{
    public LazyBox Box;
    public int Code;
    public StructWithRef(LazyBox box, int code) { Box = box; Code = code; }
}

public class LazyBox
{
    public int Id;
    public string Tag;
    public LazyBox() { Id = 77; Tag = "def"; }
    public LazyBox(int id, string tag) { Id = id; Tag = tag; }
    public override string ToString()
    {
        int id = Id;
        return "B(" + id.ToString() + "," + Tag + ")";
    }
}

public class DerivedLazyBox : LazyBox
{
    public DerivedLazyBox() : base(88, "drv") { }
    public DerivedLazyBox(int id, string tag) : base(id, tag) { }
    public override string ToString()
    {
        int id = Id;
        return "D(" + id.ToString() + "," + Tag + ")";
    }
}

public class PlainLazyClass
{
    public int K;
    public PlainLazyClass() { K = 9; }
}

public class NoDefaultCtorBox
{
    public int V;
    public NoDefaultCtorBox(int v) { V = v; }
}

public class ThrowingDefaultCtorBox
{
    public static int Attempts;
    public int V;
    public ThrowingDefaultCtorBox()
    {
        Attempts++;
        if (Attempts == 1) throw new InvalidOperationException("ctor-boom");
        V = Attempts * 100;
    }
}

public class LazyClosure
{
    public int Factor;
    public LazyBox MakeBox() => new LazyBox(Factor, "made");
    public int MakeInt() => Factor * 3;
}

public class LazyHolder
{
    public Lazy<LazyBox> Item;
}

public class WeakSlot
{
    public WeakReference Ref;
}

public static class LazyCases
{
    private static int s_calls;

    public static int Control(int x) => x * 3;

    public static int IntValue(int x)
    {
        var l = new Lazy<int>(x + 5);
        return l.IsValueCreated && l.ToString() == (x + 5).ToString() ? l.Value : -1;
    }

    public static int LongFactory(int x)
    {
        s_calls = 0;
        var l = new Lazy<long>(() =>
        {
            s_calls++;
            GC.Collect();
            return (long)x * 1000000000L + 7L;
        });
        if (l.IsValueCreated || l.ToString() != "Value is not created.") return -1;
        long a = l.Value;
        long b = l.Value;
        return l.IsValueCreated && s_calls == 1 && a == b && l.ToString() == a.ToString()
            ? (int)(a % 1000000007L) : -2;
    }

    public static int StructFactory(int x)
    {
        s_calls = 0;
        var l = new Lazy<LazyPoint>(
            () => { s_calls++; return new LazyPoint(x, (long)x * 2L); },
            LazyThreadSafetyMode.ExecutionAndPublication);
        if (l.IsValueCreated) return -1;
        var p = l.Value;
        var p2 = l.Value;
        if (!l.IsValueCreated || s_calls != 1 || p.X != p2.X || p.Y != p2.Y) return -2;
        int expectedX = x;
        long expectedY = (long)x * 2L;
        if (l.ToString() != "P(" + expectedX.ToString() + "," + expectedY.ToString() + ")") return -3;
        var plain = new Lazy<PlainLazyStruct>();
        if (plain.IsValueCreated) return -4;
        var pv = plain.Value;
        if (!plain.IsValueCreated || pv.A != 0 || plain.ToString() != "PlainLazyStruct") return -5;
        return p.X + (int)p.Y;
    }

    public static int StringFactory(int x)
    {
        s_calls = 0;
        var l = new Lazy<string>(() => { s_calls++; int v = x; return "val:" + v.ToString(); }, true);
        if (l.IsValueCreated || l.ToString() != "Value is not created.") return -1;
        string s1 = l.Value;
        string s2 = l.Value;
        if (!l.IsValueCreated || s_calls != 1 || !ReferenceEquals(s1, s2) || l.ToString() != s1) return -2;
        object obj = l;
        if (obj.ToString() != s1) return -3;
        return s1.Length;
    }

    public static int NullPayloadAndToString(int x)
    {
        var ls = new Lazy<string>((string)null);
        if (!ls.IsValueCreated || ls.Value != null) return -1;
        int caught = 0;
        try { _ = ls.ToString(); } catch (NullReferenceException) { caught++; }
        var lc = new Lazy<LazyBox>((LazyBox)null);
        if (!lc.IsValueCreated || lc.Value != null) return -2;
        try { _ = lc.ToString(); } catch (NullReferenceException) { caught++; }
        return caught == 2 ? x + 2 : -3;
    }

    public static int ClassDefaultAndDerived(int x)
    {
        var l = new Lazy<LazyBox>();
        if (l.IsValueCreated || l.ToString() != "Value is not created.") return -1;
        var b = l.Value;
        var b2 = l.Value;
        if (!l.IsValueCreated || !ReferenceEquals(b, b2) || b.Id != 77 || l.ToString() != "B(77,def)") return -2;

        var lp = new Lazy<PlainLazyClass>(LazyThreadSafetyMode.None);
        var pv = lp.Value;
        if (!lp.IsValueCreated || pv.K != 9 || lp.ToString() != "PlainLazyClass") return -3;

        Lazy<LazyBox> ld = new Lazy<LazyBox>(() => new DerivedLazyBox(x, "sub"), false);
        var dv = ld.Value;
        if (!ld.IsValueCreated || dv.Id != x || ld.ToString() != $"D({x},sub)") return -4;

        ThrowingDefaultCtorBox.Attempts = 0;
        var lt = new Lazy<ThrowingDefaultCtorBox>(LazyThreadSafetyMode.ExecutionAndPublication);
        try { _ = lt.Value; return -5; }
        catch (System.Reflection.TargetInvocationException e)
        {
            if (!(e.InnerException is InvalidOperationException) || e.InnerException.Message != "ctor-boom") return -6;
        }
        // ViaConstructor does NOT cache ctor exceptions; second attempt succeeds!
        if (lt.IsValueCreated) return -7;
        var tv = lt.Value;
        if (!lt.IsValueCreated || tv.V != 200) return -8;
        return b.Id + x;
    }

    public static int NoDefaultCtorThrows(int x)
    {
        var l1 = new Lazy<NoDefaultCtorBox>();
        int ok = 0;
        try { _ = l1.Value; }
        catch (MissingMemberException e)
        {
            if (e.Message == "The lazily-initialized type does not have a public, parameterless constructor.") ok++;
        }
        var l2 = new Lazy<string>(LazyThreadSafetyMode.PublicationOnly);
        try { _ = l2.Value; }
        catch (MissingMemberException) { ok++; }
        return ok == 2 && !l1.IsValueCreated && !l2.IsValueCreated ? x + 1 : -1;
    }

    public static int AllConstructorsAndModes(int x)
    {
        var a = new Lazy<int>();
        var b = new Lazy<int>(false);
        var c = new Lazy<int>(true);
        var d = new Lazy<int>(LazyThreadSafetyMode.None);
        var e = new Lazy<int>(LazyThreadSafetyMode.PublicationOnly);
        var f = new Lazy<int>(LazyThreadSafetyMode.ExecutionAndPublication);
        if (a.IsValueCreated || b.IsValueCreated || c.IsValueCreated ||
            d.IsValueCreated || e.IsValueCreated || f.IsValueCreated) return -1;
        int sum = a.Value + b.Value + c.Value + d.Value + e.Value + f.Value;
        if (sum != 0 || !a.IsValueCreated || !f.IsValueCreated) return -2;

        s_calls = 0;
        var g = new Lazy<int>(() => ++s_calls + x, false);
        var h = new Lazy<int>(() => ++s_calls + x, true);
        var k = new Lazy<int>(() => ++s_calls + x, LazyThreadSafetyMode.PublicationOnly);
        int v1 = g.Value + g.Value;
        int v2 = h.Value + h.Value;
        int v3 = k.Value + k.Value;
        return s_calls == 3 && v1 == (x + 1) * 2 && v2 == (x + 2) * 2 && v3 == (x + 3) * 2 ? x + 3 : -3;
    }

    public static int RecursiveThrows(int x)
    {
        Lazy<int> l = null;
        var mode = x < 0 ? LazyThreadSafetyMode.None : LazyThreadSafetyMode.ExecutionAndPublication;
        l = new Lazy<int>(() => l.Value + 1, mode);
        InvalidOperationException first = null;
        try { _ = l.Value; return -1; }
        catch (InvalidOperationException e)
        {
            if (e.Message != "ValueFactory attempted to access the Value property of this instance.") return -2;
            first = e;
        }
        GC.Collect();
        if (l.IsValueCreated || l.ToString() != "Value is not created.") return -3;
        try { _ = l.Value; return -4; }
        catch (InvalidOperationException e2)
        {
            return ReferenceEquals(first, e2) && e2.Message == first.Message ? 1 : -5;
        }
    }

    public static int RecursivePublicationOnly(int x)
    {
        s_calls = 0;
        Lazy<int> l = null;
        l = new Lazy<int>(() =>
        {
            int cur = ++s_calls;
            if (cur == 1) return l.Value + 100;
            return x + 42;
        }, LazyThreadSafetyMode.PublicationOnly);
        int res = l.Value;
        // Inner call (cur==2) publishes x+42 FIRST via Interlocked.CompareExchange;
        // outer call discards (x+42)+100 and returns the published value x+42!
        return l.IsValueCreated && s_calls == 2 && res == x + 42 && l.Value == x + 42 ? res : -1;
    }

    public static int ExceptionCacheVsPubOnly(int x)
    {
        s_calls = 0;
        var mode = (x & 1) == 0 ? LazyThreadSafetyMode.ExecutionAndPublication : LazyThreadSafetyMode.None;
        var l1 = new Lazy<string>(() =>
        {
            s_calls++;
            if (s_calls == 1) throw new InvalidOperationException("boom");
            return "ok";
        }, mode);
        InvalidOperationException first = null;
        try { _ = l1.Value; return -1; } catch (InvalidOperationException e) { first = e; }
        GC.Collect();
        if (l1.IsValueCreated) return -2;
        try { _ = l1.Value; return -3; }
        catch (InvalidOperationException e2) { if (!ReferenceEquals(first, e2) || s_calls != 1) return -4; }

        s_calls = 0;
        var l2 = new Lazy<string>(() =>
        {
            s_calls++;
            if (s_calls == 1) throw new InvalidOperationException("retry");
            int c = s_calls;
            return "ok:" + c.ToString();
        }, LazyThreadSafetyMode.PublicationOnly);
        try { _ = l2.Value; return -5; } catch (InvalidOperationException) { }
        if (l2.IsValueCreated) return -6;
        string r = l2.Value;
        string r2 = l2.Value;
        return l2.IsValueCreated && s_calls == 2 && r == "ok:2" && ReferenceEquals(r, r2) ? x + 2 : -7;
    }

    public static int ArgumentAndNullGuards(int x)
    {
        int ok = 0;
        // Null factory checked BEFORE invalid mode
        try { _ = new Lazy<int>(null, (LazyThreadSafetyMode)3); }
        catch (ArgumentNullException e) { if (e.ParamName == "valueFactory") ok++; }

        try { _ = new Lazy<string>((Func<string>)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "valueFactory") ok++; }

        try { _ = new Lazy<long>(() => 1L, (LazyThreadSafetyMode)(x < 0 ? -1 : 3)); }
        catch (ArgumentOutOfRangeException e)
        {
            if (e.ParamName == "mode" && e.ActualValue == null &&
                e.Message == "The mode argument specifies an invalid value. (Parameter 'mode')") ok++;
        }

        Lazy<int> nil = null;
        try { _ = nil.Value; } catch (NullReferenceException) { ok++; }
        try { _ = nil.IsValueCreated; } catch (NullReferenceException) { ok++; }
        try { _ = nil.ToString(); } catch (NullReferenceException) { ok++; }
        return ok == 6 ? x + 6 : -ok;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Lazy<LazyBox> MakeLazyWithWeakClosure(int x, WeakSlot weakClosure)
    {
        var closure = new LazyClosure { Factor = x };
        weakClosure.Ref = new WeakReference(closure);
        return new Lazy<LazyBox>(closure.MakeBox, LazyThreadSafetyMode.ExecutionAndPublication);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference TriggerAndTrackValue(Lazy<LazyBox> l, out int id)
    {
        var box = l.Value;
        id = box.Id;
        return new WeakReference(box);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static LazyHolder MakeHolderWithWeakClosure(int x, WeakSlot weakClosure)
    {
        var closure = new LazyClosure { Factor = x };
        weakClosure.Ref = new WeakReference(closure);
        return new LazyHolder { Item = new Lazy<LazyBox>(closure.MakeBox) };
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void ClearHolder(LazyHolder h)
    {
        h.Item = null;
    }

    public static int FactoryClosureReleased(int x)
    {
        var wc = new WeakSlot();
        var l = MakeLazyWithWeakClosure(x, wc);
        GC.Collect();
        if (!wc.Ref.IsAlive) return -1; // Factory MUST be rooted before Value access!
        var weakVal = TriggerAndTrackValue(l, out int id);
        GC.Collect();
        if (wc.Ref.IsAlive) return -2; // Factory closure MUST be released after initialization!
        if (!weakVal.IsAlive) return -3; // Created value MUST remain rooted by Lazy<T>!

        // Holder reachability: closure stays alive via Holder.Item, collected once Holder.Item cleared!
        var whc = new WeakSlot();
        var holder = MakeHolderWithWeakClosure(x + 1, whc);
        GC.Collect();
        if (!whc.Ref.IsAlive) return -4;
        ClearHolder(holder);
        GC.Collect();
        if (whc.Ref.IsAlive) return -5;
        GC.KeepAlive(holder);

        // Struct holding managed ref remains rooted inside Lazy<StructWithRef>
        var wsb = new WeakSlot();
        var ls = MakeStructRefLazy(x, wsb);
        GC.Collect();
        if (!wsb.Ref.IsAlive) return -6;
        GC.KeepAlive(ls);

        return l.IsValueCreated && l.Value.Id == x ? id : -7;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Lazy<StructWithRef> MakeStructRefLazy(int x, WeakSlot weakBox)
    {
        var box = new LazyBox(x, "in-struct");
        weakBox.Ref = new WeakReference(box);
        return new Lazy<StructWithRef>(new StructWithRef(box, x));
    }

    public static int MetadataUpcast(int x)
    {
        s_calls = 0;
        var lazy = new Lazy<int, int>(() => { s_calls++; return x + 10; }, x + 1);
        Lazy<int> up = lazy;
        if (up.IsValueCreated || lazy.Metadata != x + 1) return -1;
        int v = up.Value;
        return up.IsValueCreated && s_calls == 1 && lazy.Value == v ? v + lazy.Metadata : -2;
    }

    public static int UnhandledLazyThrow(int x)
    {
        var l = new Lazy<int>(() => { int v = x; throw new InvalidOperationException("escape:" + v.ToString()); });
        return l.Value;
    }
}
