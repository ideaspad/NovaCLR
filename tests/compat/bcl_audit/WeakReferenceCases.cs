using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

internal class WeakItem
{
    internal int Value;
    internal WeakItem(int x) => Value = x;
}

internal sealed class WeakBox<T>
{
    internal int Stamp;
    public WeakBox(int x) => Stamp = x;
}

internal sealed class WeakHolder<T> where T : class
{
    public WeakHolder() { }
    internal WeakReference<T> Slot;
}

internal sealed class ErasedHolder
{
    internal object Any;
}

internal sealed class MultiWatch
{
    internal WeakReference A;
    internal WeakReference B;
    internal WeakReference<WeakItem> C;
    internal WeakReference<WeakItem> D;
}

internal sealed class ArrayWatch
{
    internal WeakReference<int[]> WInt;
    internal WeakReference<object[]> WObj;
    internal WeakReference<uint[]> WU32;
    internal WeakReference<float[]> WF32;
}

internal sealed class DelegateHost
{
    internal int Total;
    internal void Add(int v) => Total += v;
}

internal sealed class FinalizedSubject
{
    internal static FinalizedSubject Resurrected;
    internal static int Runs;
    internal static int Observed;
    internal static WeakReference ShortRaw;
    internal static WeakReference LongRaw;
    internal static WeakReference<FinalizedSubject> ShortTyped;
    internal static WeakReference<FinalizedSubject> LongTyped;
    internal static int AllowResurrect;

    internal int Code;
    internal WeakReference SelfRaw;
    internal WeakReference<FinalizedSubject> SelfTyped;

    internal FinalizedSubject(int x, bool makeSelf)
    {
        Code = x;
        if (makeSelf)
        {
            SelfRaw = new WeakReference(this, true);
            SelfTyped = new WeakReference<FinalizedSubject>(this, true);
        }
    }

    ~FinalizedSubject()
    {
        ++Runs;
        if (ShortRaw != null && !ShortRaw.IsAlive && ShortRaw.Target == null && !ShortRaw.TrackResurrection)
            Observed |= 1;
        if (LongRaw != null && LongRaw.IsAlive && LongRaw.Target == this && LongRaw.TrackResurrection)
            Observed |= 2;
        if (ShortTyped != null && !ShortTyped.TryGetTarget(out var dead) && dead == null)
            Observed |= 4;
        if (LongTyped != null && LongTyped.TryGetTarget(out var live) && live == this)
            Observed |= 8;
        if (AllowResurrect != 0 && Runs == 1)
        {
            Resurrected = this;
            GC.ReRegisterForFinalize(this);
        }
    }
}

public static class WeakReferenceCases
{
    private static int delegateSum;

    private static void Drain()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference CreateEphemeralUntyped(int x, bool track, bool twoArg)
    {
        var item = new WeakItem(x);
        var w = twoArg ? new WeakReference(item, track) : new WeakReference(item);
        GC.Collect();
        if (!w.IsAlive || w.TrackResurrection != track || w.Target != item)
            throw new InvalidOperationException();
        GC.KeepAlive(item);
        return w;
    }

    public static int UntypedLifecycle(int x)
    {
        var shortRef = CreateEphemeralUntyped(x, false, false);
        var longRef = CreateEphemeralUntyped(~x, true, true);
        var explicitFalse = CreateEphemeralUntyped(x ^ 3, false, true);
        GC.Collect();
        int flags = 0;
        if (!shortRef.IsAlive && !shortRef.TrackResurrection && shortRef.Target == null) flags |= 1;
        if (!longRef.IsAlive && longRef.TrackResurrection && longRef.Target == null) flags |= 2;
        if (!explicitFalse.IsAlive && !explicitFalse.TrackResurrection && explicitFalse.Target == null) flags |= 4;
        var rooted = new WeakItem(x ^ 7);
        var live = new WeakReference(rooted);
        GC.Collect();
        if (live.IsAlive && live.Target == rooted && ((WeakItem)live.Target).Value == (x ^ 7)) flags |= 8;
        GC.KeepAlive(rooted);
        return x ^ flags;
    }

    public static int UntypedSetTarget(int x)
    {
        var w = new WeakReference(null, true);
        int flags = (!w.IsAlive && w.TrackResurrection && w.Target == null) ? 1 : 0;
        var first = new WeakItem(x);
        var second = new WeakItem(~x);
        w.Target = first;
        GC.Collect();
        if (w.IsAlive && w.Target == first) flags |= 2;
        w.Target = second;
        GC.Collect();
        if (w.IsAlive && w.Target == second && ((WeakItem)w.Target).Value == ~x) flags |= 4;
        w.Target = null;
        if (!w.IsAlive && w.Target == null && w.TrackResurrection) flags |= 8;
        w.Target = first;
        GC.Collect();
        if (w.IsAlive && w.Target == first) flags |= 16;
        GC.KeepAlive(first);
        GC.KeepAlive(second);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static MultiWatch AttachMultiple(int x)
    {
        var item = new WeakItem(x);
        var m = new MultiWatch
        {
            A = new WeakReference(item, false),
            B = new WeakReference(item, true),
            C = new WeakReference<WeakItem>(item, false),
            D = new WeakReference<WeakItem>(item, true),
        };
        GC.Collect();
        if (!m.A.IsAlive || !m.B.IsAlive || m.A.Target != item || m.B.Target != item)
            throw new InvalidOperationException();
        if (!m.C.TryGetTarget(out var tc) || !m.D.TryGetTarget(out var td) || tc != item || td != item)
            throw new InvalidOperationException();
        GC.KeepAlive(item);
        return m;
    }

    public static int MultipleRefsSameObject(int x)
    {
        var m = AttachMultiple(x);
        GC.Collect();
        int flags = (!m.A.IsAlive && !m.B.IsAlive && m.A.Target == null && m.B.Target == null) ? 1 : 0;
        if (!m.C.TryGetTarget(out var vc) && vc == null && !m.D.TryGetTarget(out var vd) && vd == null) flags |= 2;
        var shared = new WeakItem(x ^ 33);
        m.A.Target = shared;
        m.C.SetTarget(shared);
        GC.Collect();
        if (m.A.Target == shared && !m.B.IsAlive && m.C.TryGetTarget(out vc) && vc == shared && !m.D.TryGetTarget(out _))
            flags |= 4;
        GC.KeepAlive(shared);
        return x ^ flags;
    }

    public static int UntypedNullReceiver(int x)
    {
        WeakReference none = null;
        int flags = 0;
        try { _ = none.IsAlive; } catch (NullReferenceException) { flags |= 1; }
        try { _ = none.TrackResurrection; } catch (NullReferenceException) { flags |= 2; }
        try { _ = none.Target; } catch (NullReferenceException) { flags |= 4; }
        try { none.Target = new object(); } catch (NullReferenceException) { flags |= 8; }
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<WeakItem> CreateEphemeralTyped(int x, bool track)
    {
        var item = new WeakItem(x);
        var w = track ? new WeakReference<WeakItem>(item, true) : new WeakReference<WeakItem>(item);
        GC.Collect();
        if (!w.TryGetTarget(out var got) || got != item || got.Value != x)
            throw new InvalidOperationException();
        GC.KeepAlive(item);
        return w;
    }

    public static int TypedLifecycle(int x)
    {
        var dead1 = CreateEphemeralTyped(x, false);
        var dead2 = CreateEphemeralTyped(~x, true);
        GC.Collect();
        var stale = new WeakItem(99);
        int flags = (!dead1.TryGetTarget(out stale) && stale == null) ? 1 : 0;
        stale = new WeakItem(100);
        if (!dead2.TryGetTarget(out stale) && stale == null) flags |= 2;
        var fresh = new WeakItem(x ^ 55);
        dead1.SetTarget(fresh);
        GC.Collect();
        if (dead1.TryGetTarget(out var live) && live == fresh && live.Value == (x ^ 55)) flags |= 4;
        dead1.SetTarget(null);
        stale = fresh;
        if (!dead1.TryGetTarget(out stale) && stale == null) flags |= 8;
        GC.KeepAlive(fresh);
        return x ^ flags;
    }

    public static int TypedNullReceiver(int x)
    {
        WeakReference<WeakItem> none = null;
        int flags = 0;
        try { _ = none.TryGetTarget(out _); } catch (NullReferenceException) { flags |= 1; }
        try { none.SetTarget(new WeakItem(x)); } catch (NullReferenceException) { flags |= 2; }
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<string> CreateEphemeralString(int x)
    {
        string dynamicText = new string('w', (x & 7) + 4);
        var w = new WeakReference<string>(dynamicText);
        GC.Collect();
        if (!w.TryGetTarget(out var seen) || seen != dynamicText || seen.Length != (x & 7) + 4)
            throw new InvalidOperationException();
        GC.KeepAlive(dynamicText);
        return w;
    }

    public static int TypedStringTargets(int x)
    {
        var dead = CreateEphemeralString(x);
        var interned = new WeakReference<string>("NovaCLR_WeakString_Literal", true);
        GC.Collect();
        string prior = "overwrite_me";
        int flags = (!dead.TryGetTarget(out prior) && prior == null) ? 1 : 0;
        if (interned.TryGetTarget(out var lit) && lit == "NovaCLR_WeakString_Literal") flags |= 2;

        string replacement = new string('k', (x & 7) + 6);
        var holder = new WeakHolder<string> { Slot = dead };
        holder.Slot.SetTarget(replacement);
        var array = new WeakReference<string>[] { holder.Slot, interned };
        GC.Collect();
        if (array[0].TryGetTarget(out var live) && live == replacement) flags |= 4;

        var erased = new ErasedHolder { Any = holder.Slot };
        object boxed = erased.Any;
        if (boxed is WeakReference<string> && !(boxed is WeakReference<object>) && !(boxed is WeakReference))
            flags |= 8;
        object[] cov = array;
        try
        {
            cov[1] = new WeakReference<object>(new object());
        }
        catch (ArrayTypeMismatchException)
        {
            flags |= 16;
        }
        GC.KeepAlive(replacement);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static ArrayWatch CreateEphemeralArrays(int x)
    {
        var a1 = new int[] { x };
        var a2 = new object[] { new WeakItem(x) };
        var a3 = new uint[] { (uint)x };
        var a4 = new float[] { 1.5f };
        var w = new ArrayWatch
        {
            WInt = new WeakReference<int[]>(a1),
            WObj = new WeakReference<object[]>(a2, true),
            WU32 = new WeakReference<uint[]>(a3),
            WF32 = new WeakReference<float[]>(a4, false),
        };
        GC.Collect();
        if (!w.WInt.TryGetTarget(out var r1) || r1 != a1 || r1[0] != x) throw new InvalidOperationException();
        if (!w.WObj.TryGetTarget(out var r2) || r2 != a2) throw new InvalidOperationException();
        if (!w.WU32.TryGetTarget(out var r3) || r3 != a3 || r3[0] != (uint)x) throw new InvalidOperationException();
        if (!w.WF32.TryGetTarget(out var r4) || r4 != a4 || r4[0] != 1.5f) throw new InvalidOperationException();
        GC.KeepAlive(a1);
        GC.KeepAlive(a2);
        GC.KeepAlive(a3);
        GC.KeepAlive(a4);
        return w;
    }

    public static int TypedArrayTargets(int x)
    {
        var w = CreateEphemeralArrays(x);
        GC.Collect();
        var s1 = new int[] { 1 };
        var s2 = new object[] { new object() };
        var s3 = new uint[] { 2u };
        var s4 = new float[] { 3.0f };
        int flags = 0;
        if (!w.WInt.TryGetTarget(out s1) && s1 == null) flags |= 1;
        if (!w.WObj.TryGetTarget(out s2) && s2 == null) flags |= 2;
        if (!w.WU32.TryGetTarget(out s3) && s3 == null) flags |= 4;
        if (!w.WF32.TryGetTarget(out s4) && s4 == null) flags |= 8;

        var liveObj = new object[] { new WeakItem(~x) };
        var liveU32 = new uint[] { (uint)(x ^ 9) };
        var liveF32 = new float[] { -2.25f };
        w.WObj.SetTarget(liveObj);
        w.WU32.SetTarget(liveU32);
        w.WF32.SetTarget(liveF32);
        var objSlots = new WeakReference<object[]>[] { w.WObj };
        GC.Collect();
        if (objSlots[0].TryGetTarget(out var o2) && o2 == liveObj &&
            w.WU32.TryGetTarget(out var o3) && o3 == liveU32 && o3[0] == (uint)(x ^ 9) &&
            w.WF32.TryGetTarget(out var o4) && o4 == liveF32 && o4[0] == -2.25f)
            flags |= 16;
        GC.KeepAlive(liveObj);
        GC.KeepAlive(liveU32);
        GC.KeepAlive(liveF32);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<WeakReference> MakeNested(int x)
    {
        var inner = new WeakReference(new WeakItem(x), true);
        var outer = new WeakReference<WeakReference>(inner, false);
        GC.Collect();
        WeakReference got = new WeakReference(null);
        if (!outer.TryGetTarget(out got) || got != inner) throw new InvalidOperationException();
        GC.KeepAlive(inner);
        return outer;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<Action<int>> MakeDelegateWeak(int x)
    {
        var host = new DelegateHost();
        Action<int> act = host.Add;
        var w = new WeakReference<Action<int>>(act);
        GC.Collect();
        if (!w.TryGetTarget(out var live) || live != act) throw new InvalidOperationException();
        live(x & 15);
        delegateSum = host.Total;
        GC.KeepAlive(act);
        return w;
    }

    public static int TypedNestedAndDelegate(int x)
    {
        delegateSum = 0;
        var outer = MakeNested(x);
        var delWeak = MakeDelegateWeak(x);
        GC.Collect();
        WeakReference priorInner = new WeakReference(null);
        int flags = (!outer.TryGetTarget(out priorInner) && priorInner == null) ? 1 : 0;
        if (!delWeak.TryGetTarget(out var deadDel) && deadDel == null && delegateSum == (x & 15)) flags |= 2;

        var box = new WeakBox<int>(x);
        var boxWeak = new WeakReference<WeakBox<int>>(box, true);
        var erased = new ErasedHolder { Any = boxWeak };
        if (erased.Any is WeakReference<WeakBox<int>> && !(erased.Any is WeakReference<WeakBox<uint>>)) flags |= 4;
        var nextInner = new WeakReference(box);
        outer.SetTarget(nextInner);
        GC.Collect();
        if (outer.TryGetTarget(out var seenInner) && seenInner == nextInner && seenInner.Target == box &&
            boxWeak.TryGetTarget(out var seenBox) && seenBox == box)
            flags |= 8;
        GC.KeepAlive(nextInner);
        GC.KeepAlive(box);
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void InstallResurrection(int x)
    {
        var subject = new FinalizedSubject(x, false);
        FinalizedSubject.ShortRaw = new WeakReference(subject, false);
        FinalizedSubject.LongRaw = new WeakReference(subject, true);
        FinalizedSubject.ShortTyped = new WeakReference<FinalizedSubject>(subject, false);
        FinalizedSubject.LongTyped = new WeakReference<FinalizedSubject>(subject, true);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool CheckAndReleaseResurrected(int x)
    {
        bool ok = FinalizedSubject.Runs == 1 && !FinalizedSubject.ShortRaw.IsAlive &&
            FinalizedSubject.LongRaw.IsAlive && FinalizedSubject.LongRaw.Target == FinalizedSubject.Resurrected &&
            !FinalizedSubject.ShortTyped.TryGetTarget(out _) &&
            FinalizedSubject.LongTyped.TryGetTarget(out var revived) && revived == FinalizedSubject.Resurrected &&
            revived.Code == x;
        FinalizedSubject.Resurrected = null;
        return ok;
    }

    public static int ShortVsLongFinalizer(int x)
    {
        Drain();
        FinalizedSubject.Runs = 0;
        FinalizedSubject.Observed = 0;
        FinalizedSubject.Resurrected = null;
        FinalizedSubject.AllowResurrect = 1;
        InstallResurrection(x);
        Drain();
        GC.Collect();

        int flags = FinalizedSubject.Observed; // expects 1|2|4|8 = 15
        if (CheckAndReleaseResurrected(x))
            flags |= 16;

        // Release resurrected root -> 2nd finalization runs (AllowResurrect=false after run 1) -> long weak clears!
        Drain();
        GC.Collect();
        if (FinalizedSubject.Runs == 2 && !FinalizedSubject.LongRaw.IsAlive &&
            FinalizedSubject.LongRaw.Target == null && !FinalizedSubject.LongTyped.TryGetTarget(out var gone) &&
            gone == null)
            flags |= 32;

        FinalizedSubject.ShortRaw = null;
        FinalizedSubject.LongRaw = null;
        FinalizedSubject.ShortTyped = null;
        FinalizedSubject.LongTyped = null;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void InstallSuppressed(int x)
    {
        var subject = new FinalizedSubject(x, false);
        FinalizedSubject.ShortRaw = new WeakReference(subject, false);
        FinalizedSubject.LongRaw = new WeakReference(subject, true);
        FinalizedSubject.ShortTyped = new WeakReference<FinalizedSubject>(subject, false);
        FinalizedSubject.LongTyped = new WeakReference<FinalizedSubject>(subject, true);
        GC.SuppressFinalize(subject);
    }

    public static int SuppressedFinalizer(int x)
    {
        Drain();
        FinalizedSubject.Runs = 0;
        FinalizedSubject.Observed = 0;
        FinalizedSubject.Resurrected = null;
        FinalizedSubject.AllowResurrect = 0;
        InstallSuppressed(x);
        Drain();
        int flags = 0;
        if (FinalizedSubject.Runs == 0 && !FinalizedSubject.ShortRaw.IsAlive && !FinalizedSubject.LongRaw.IsAlive &&
            !FinalizedSubject.ShortTyped.TryGetTarget(out _) && !FinalizedSubject.LongTyped.TryGetTarget(out _))
            flags = 1;
        FinalizedSubject.ShortRaw = null;
        FinalizedSubject.LongRaw = null;
        FinalizedSubject.ShortTyped = null;
        FinalizedSubject.LongTyped = null;
        return x ^ flags;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void InstallFinalizedWrapper(int x)
    {
        var subject = new FinalizedSubject(x, true);
        FinalizedSubject.LongRaw = new WeakReference(subject, true);
    }

    public static int FinalizedWrapperSetTarget(int x)
    {
        Drain();
        FinalizedSubject.Runs = 0;
        FinalizedSubject.Observed = 0;
        FinalizedSubject.Resurrected = null;
        FinalizedSubject.AllowResurrect = 1;
        FinalizedSubject.ShortRaw = null;
        FinalizedSubject.ShortTyped = null;
        FinalizedSubject.LongTyped = null;
        InstallFinalizedWrapper(x);
        Drain();
        GC.Collect();

        var saved = FinalizedSubject.Resurrected;
        int flags = 0;
        if (saved != null && saved.SelfRaw.TrackResurrection && !saved.SelfRaw.IsAlive && saved.SelfRaw.Target == null)
            flags |= 1;
        if (saved != null && !saved.SelfTyped.TryGetTarget(out var cleared) && cleared == null)
            flags |= 2;

        try
        {
            saved.SelfRaw.Target = saved;
        }
        catch (InvalidOperationException e)
        {
            if (e.HResult == unchecked((int)0x80131509) && e.Message == "Handle is not initialized.")
                flags |= 4;
        }

        try
        {
            saved.SelfTyped.SetTarget(saved);
        }
        catch (InvalidOperationException e)
        {
            if (e.HResult == unchecked((int)0x80131509) && e.Message == "Handle is not initialized.")
                flags |= 8;
        }

        FinalizedSubject.Resurrected = null;
        FinalizedSubject.LongRaw = null;
        Drain();
        return x ^ flags;
    }

    public static int GcHeapIntegrityStress(int x)
    {
        var anchor = new WeakItem(x);
        var wAnchor = new WeakReference<WeakItem>(anchor, true);
        var wRaw = new WeakReference(anchor, false);
        var handle = GCHandle.Alloc(wRaw);
        for (int round = 0; round < 8; ++round)
        {
            for (int i = 0; i < 256; ++i)
            {
                _ = new WeakReference(new WeakItem(i), (i & 1) != 0);
                _ = new WeakReference<WeakItem>(new WeakItem(i), (i & 1) == 0);
            }
            GC.Collect(round % 3);
            if (!wAnchor.TryGetTarget(out var a) || a != anchor || !wRaw.IsAlive || wRaw.Target != anchor)
                return -1;
        }
        GC.Collect();
        int genTarget = GC.GetGeneration(wRaw);
        int genWrapper = GC.GetGeneration((object)wRaw);
        handle.Free();
        GC.KeepAlive(anchor);
        return (genTarget >= 1 && genWrapper >= 1) ? (x ^ 31) : -2;
    }

    public static int RecoveryControl(int x)
    {
        var item = new WeakItem(x);
        var w = new WeakReference<WeakItem>(item);
        bool ok = w.TryGetTarget(out var seen) && seen == item;
        GC.KeepAlive(item);
        return ok ? (x ^ 77) : -1;
    }

    public static int PureControl(int x) => x ^ 123;
}

public static class Program
{
    public static void Main()
    {
        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };
        string[] names = {
            "UntypedLifecycle", "UntypedSetTarget", "MultipleRefsSameObject", "UntypedNullReceiver",
            "TypedLifecycle", "TypedNullReceiver", "TypedStringTargets", "TypedArrayTargets",
            "TypedNestedAndDelegate", "ShortVsLongFinalizer", "SuppressedFinalizer",
            "FinalizedWrapperSetTarget", "GcHeapIntegrityStress", "RecoveryControl", "PureControl",
        };
        foreach (var name in names)
        {
            var mi = typeof(WeakReferenceCases).GetMethod(name);
            var vals = new int[inputs.Length];
            for (int i = 0; i < inputs.Length; i++) vals[i] = (int)mi.Invoke(null, new object[] { inputs[i] });
            Console.WriteLine($"WeakReferenceCases\t{name}\t{string.Join("\t", vals)}");
        }
    }
}
