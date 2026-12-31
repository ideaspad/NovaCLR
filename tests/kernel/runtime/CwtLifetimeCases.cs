#nullable enable

using System;
using System.Runtime;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace Nova.LifetimeTests;

public static class CwtLifetimeCases
{
    private sealed class KeyNode
    {
        public readonly int Id;

        public KeyNode(int id)
        {
            Id = id;
        }
    }

    private sealed class ValNode
    {
        public readonly int Tag;
        public object? BackRef;

        public ValNode(int tag, object? backRef = null)
        {
            Tag = tag;
            BackRef = backRef;
        }
    }

    private sealed class ResurrectNode
    {
        public static int FinalizeCount;
        public static ResurrectNode? Saved;

        public readonly int Id;

        public ResurrectNode(int id)
        {
            Id = id;
        }

        ~ResurrectNode()
        {
            ++FinalizeCount;
            if (FinalizeCount == 1)
            {
                Saved = this;
            }
        }
    }

    private sealed class ThrowCtorNode
    {
        public static int FinalizeCount;
        public static int ObservedTag;

        public int Tag;

        public ThrowCtorNode(int tag)
        {
            Tag = tag;
            throw new Exception("ctor boom");
        }

        ~ThrowCtorNode()
        {
            ObservedTag = Tag;
            ++FinalizeCount;
        }
    }

    private sealed class CloneNode
    {
        public static int TotalCount;
        public static int OrigCount;
        public static int CloneCount;

        public int Role;
        public KeyNode? Peer;

        public CloneNode(int role, KeyNode? peer)
        {
            Role = role;
            Peer = peer;
        }

        public CloneNode CloneAs(int newRole)
        {
            var copy = (CloneNode)MemberwiseClone();
            copy.Role = newRole;
            return copy;
        }

        ~CloneNode()
        {
            ++TotalCount;
            if (Role == 1)
            {
                ++OrigCount;
            }
            else if (Role == 2)
            {
                ++CloneCount;
            }
        }
    }

    private sealed class CountNode
    {
        public static int Calls;

        ~CountNode()
        {
            ++Calls;
        }
    }

    private static WeakGCHandle<ResurrectNode> s_wgShort;
    private static WeakGCHandle<ResurrectNode> s_wgLong;
    private static GCHandle<KeyNode> s_strongHandle;
    private static WeakGCHandle<KeyNode> s_strongObserver;
    private static WeakReference? s_wrShort;
    private static WeakReference? s_wrLong;
    private static WeakReference<ResurrectNode>? s_wrgShort;
    private static WeakReference<ResurrectNode>? s_wrgLong;
    private static DependentHandle s_depAB;
    private static DependentHandle s_depBC;
    private static KeyNode? s_chainRoot;
    private static WeakGCHandle<KeyNode> s_cycleKeyObs;
    private static WeakGCHandle<ValNode> s_cycleValObs;
    private static WeakGCHandle<KeyNode> s_chainAObs;
    private static WeakGCHandle<ValNode> s_chainBObs;
    private static WeakGCHandle<ValNode> s_chainCObs;

    public static int OrdinaryControl(int value)
    {
        return value + 7;
    }

    private static void FullCollect()
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
    }

    // ------------------------------------------------------------------
    // 1. Zero-experiment WeakGCHandle<T> (short & trackResurrection)
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CreateWeakGCHandles(int seed)
    {
        var obj = new ResurrectNode(seed);
        s_wgShort = new WeakGCHandle<ResurrectNode>(obj, false);
        s_wgLong = new WeakGCHandle<ResurrectNode>(obj, true);
        GC.KeepAlive(obj);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InspectWeakGCHandlesPhase1(int seed)
    {
        bool sOk = s_wgShort.TryGetTarget(out _);
        bool lOk = s_wgLong.TryGetTarget(out var resurrected);
        bool same = lOk && ReferenceEquals(resurrected, ResurrectNode.Saved) && resurrected!.Id == seed;
        return (sOk ? 1 : 0) | (lOk ? 2 : 0) | (same ? 4 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InspectWeakGCHandlesPhase2()
    {
        bool sOk = s_wgShort.TryGetTarget(out _);
        bool lOk = s_wgLong.TryGetTarget(out _);
        return (sOk ? 1 : 0) | (lOk ? 2 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool RetargetAndDisposeWeakGCHandle(int seed)
    {
        var fresh = new ResurrectNode(seed + 1);
        GC.SuppressFinalize(fresh);
        s_wgShort.SetTarget(fresh);
        bool ok = s_wgShort.TryGetTarget(out var got) && ReferenceEquals(got, fresh) && got.Id == seed + 1;
        bool allocBefore = s_wgShort.IsAllocated;
        s_wgShort.Dispose();
        bool allocAfter = s_wgShort.IsAllocated;
        bool nreCaught = false;
        try
        {
            _ = s_wgShort.TryGetTarget(out _);
        }
        catch (NullReferenceException)
        {
            nreCaught = true;
        }
        s_wgLong.Dispose();
        GC.KeepAlive(fresh);
        return ok && allocBefore && !allocAfter && nreCaught;
    }

    public static int WeakGCHandleShortAndLong(int seed)
    {
        ResurrectNode.FinalizeCount = 0;
        ResurrectNode.Saved = null;
        CreateWeakGCHandles(seed);
        FullCollect();
        int p1 = InspectWeakGCHandlesPhase1(seed);
        int fin1 = ResurrectNode.FinalizeCount;
        ResurrectNode.Saved = null;
        FullCollect();
        int p2 = InspectWeakGCHandlesPhase2();
        bool rd = RetargetAndDisposeWeakGCHandle(seed);
        // Expected: fin1==1, p1==6 (short=0,long=1,same=1), p2==0, rd==true -> 100601
        return fin1 * 100000 + p1 * 100 + p2 * 10 + (rd ? 1 : 0);
    }

    // ------------------------------------------------------------------
    // 2. Zero-experiment GCHandle<T> (strong handle + dispose + NRE)
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CreateStrongGCHandle(int seed)
    {
        var obj = new KeyNode(seed);
        s_strongHandle = new GCHandle<KeyNode>(obj);
        s_strongObserver = new WeakGCHandle<KeyNode>(obj, false);
        GC.KeepAlive(obj);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int ReadStrongGCHandleTarget()
    {
        return s_strongHandle.Target.Id;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool SwapStrongGCHandleTarget(int nextSeed)
    {
        var next = new KeyNode(nextSeed);
        s_strongHandle.Target = next;
        bool ok = ReferenceEquals(s_strongHandle.Target, next) && s_strongHandle.Target.Id == nextSeed;
        GC.KeepAlive(next);
        return ok;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool StrongObserverAlive()
    {
        return s_strongObserver.TryGetTarget(out _);
    }

    public static int StrongGCHandleLifecycle(int seed)
    {
        CreateStrongGCHandle(seed);
        GC.Collect();
        bool aliveBefore = s_strongHandle.IsAllocated && ReadStrongGCHandleTarget() == seed && StrongObserverAlive();
        bool swapped = SwapStrongGCHandleTarget(seed + 5);
        GC.Collect();
        bool oldCollected = !StrongObserverAlive();
        int afterSwapId = ReadStrongGCHandleTarget();
        s_strongHandle.Dispose();
        bool notAlloc = !s_strongHandle.IsAllocated;
        bool nreCaught = false;
        try
        {
            _ = s_strongHandle.Target;
        }
        catch (NullReferenceException)
        {
            nreCaught = true;
        }
        s_strongObserver.Dispose();
        return (aliveBefore ? 1 : 0)
             | (swapped ? 2 : 0)
             | (oldCollected ? 4 : 0)
             | (afterSwapId == seed + 5 ? 8 : 0)
             | (notAlloc ? 16 : 0)
             | (nreCaught ? 32 : 0);
    }

    // ------------------------------------------------------------------
    // 3. Pinned GCHandle negative control (MUST stay rejected!)
    // ------------------------------------------------------------------
    public static int PinnedGCHandleDenied(int seed)
    {
        var arr = new int[] { seed };
        var h = GCHandle.Alloc(arr, GCHandleType.Pinned);
        h.Free();
        return arr[0];
    }

    // ------------------------------------------------------------------
    // 4. Zero-experiment Throwing ctor + MemberwiseClone independence
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool CreateThrowingCtor(int seed)
    {
        try
        {
            _ = new ThrowCtorNode(seed);
            return false;
        }
        catch (Exception)
        {
            return true;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool CreateSuppressedAndCloned(KeyNode peer)
    {
        var orig = new CloneNode(1, peer);
        int h1 = RuntimeHelpers.GetHashCode(orig);
        GC.SuppressFinalize(orig);
        var copy = orig.CloneAs(2);
        int h2 = RuntimeHelpers.GetHashCode(copy);
        bool ok = ReferenceEquals(copy.Peer, peer) && h1 != 0 && h2 != 0 && h1 != h2;
        GC.KeepAlive(orig);
        GC.KeepAlive(copy);
        return ok;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CreateReregisteredAndCloned(KeyNode peer)
    {
        var orig = new CloneNode(1, peer);
        GC.ReRegisterForFinalize(orig);
        var copy = orig.CloneAs(2);
        GC.KeepAlive(orig);
        GC.KeepAlive(copy);
    }

    public static int ThrowingCtorAndClone(int seed)
    {
        ThrowCtorNode.FinalizeCount = 0;
        ThrowCtorNode.ObservedTag = 0;
        bool caught = CreateThrowingCtor(seed);
        FullCollect();
        bool throwOk = caught && ThrowCtorNode.FinalizeCount == 1 && ThrowCtorNode.ObservedTag == seed;

        var peer = new KeyNode(99);
        CloneNode.TotalCount = 0;
        CloneNode.OrigCount = 0;
        CloneNode.CloneCount = 0;
        bool hashOk = CreateSuppressedAndCloned(peer);
        FullCollect();
        bool caseFOk = hashOk && CloneNode.TotalCount == 1 && CloneNode.OrigCount == 0 && CloneNode.CloneCount == 1;

        CloneNode.TotalCount = 0;
        CloneNode.OrigCount = 0;
        CloneNode.CloneCount = 0;
        CreateReregisteredAndCloned(peer);
        FullCollect();
        bool caseGOk = CloneNode.TotalCount == 3 && CloneNode.OrigCount == 2 && CloneNode.CloneCount == 1;
        GC.KeepAlive(peer);
        return (throwOk ? 1 : 0) | (caseFOk ? 2 : 0) | (caseGOk ? 4 : 0);
    }

    // ------------------------------------------------------------------
    // 5. Zero-experiment GC.SuppressFinalize / ReRegisterForFinalize / Wait
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void SpawnCountMode(int mode)
    {
        var node = new CountNode();
        GC.ReRegisterForFinalize(node);
        GC.ReRegisterForFinalize(node);
        if (mode >= 1)
        {
            GC.SuppressFinalize(node);
        }
        if (mode >= 2)
        {
            GC.SuppressFinalize(node);
        }
        GC.KeepAlive(node);
    }

    public static int SuppressReRegisterWaitDirect(int seed)
    {
        // Plain object (HasFinalizer == false) must be a clean no-op.
        var plain = new KeyNode(seed);
        GC.SuppressFinalize(plain);
        GC.ReRegisterForFinalize(plain);

        CountNode.Calls = 0;
        SpawnCountMode(0);
        FullCollect();
        int r0 = CountNode.Calls; // 3

        CountNode.Calls = 0;
        SpawnCountMode(1);
        FullCollect();
        int r1 = CountNode.Calls; // 2

        CountNode.Calls = 0;
        SpawnCountMode(2);
        FullCollect();
        int r2 = CountNode.Calls; // 2

        GC.KeepAlive(plain);
        return r0 * 100 + r1 * 10 + r2; // 322
    }

    // ------------------------------------------------------------------
    // 6. Experiment: Real CoreLib System.WeakReference (short & long)
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CreateWeakReferences(int seed)
    {
        var obj = new ResurrectNode(seed);
        s_wrShort = new WeakReference(obj, false);
        s_wrLong = new WeakReference(obj, true);
        GC.KeepAlive(obj);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InspectWeakReferencesPhase1(int seed)
    {
        bool trS = s_wrShort!.TrackResurrection;
        bool trL = s_wrLong!.TrackResurrection;
        bool sAlive = s_wrShort.IsAlive;
        bool sNull = s_wrShort.Target is null;
        bool lAlive = s_wrLong.IsAlive;
        var target = s_wrLong.Target as ResurrectNode;
        bool lMatch = ReferenceEquals(target, ResurrectNode.Saved) && target is not null && target.Id == seed;
        return (!trS && trL ? 1 : 0)
             | (!sAlive && sNull ? 2 : 0)
             | (lAlive && lMatch ? 4 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InspectWeakReferencesPhase2()
    {
        bool sAlive = s_wrShort!.IsAlive;
        bool lAlive = s_wrLong!.IsAlive;
        bool lNull = s_wrLong.Target is null;
        return (!sAlive && !lAlive && lNull) ? 1 : 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool RetargetWeakReference(int seed)
    {
        var fresh = new ResurrectNode(seed + 11);
        GC.SuppressFinalize(fresh);
        s_wrShort!.Target = fresh;
        bool ok = s_wrShort.IsAlive && ReferenceEquals(s_wrShort.Target, fresh);
        GC.KeepAlive(fresh);
        return ok;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void DropTransientWeakReference()
    {
        var wr = new WeakReference(new KeyNode(5), false);
        GC.KeepAlive(wr);
    }

    public static int WeakReferenceShortAndLong(int seed)
    {
        ResurrectNode.FinalizeCount = 0;
        ResurrectNode.Saved = null;
        CreateWeakReferences(seed);
        FullCollect();
        int p1 = InspectWeakReferencesPhase1(seed);
        int fin1 = ResurrectNode.FinalizeCount;
        ResurrectNode.Saved = null;
        FullCollect();
        int p2 = InspectWeakReferencesPhase2();
        bool retarget = RetargetWeakReference(seed);
        s_wrShort = null;
        s_wrLong = null;
        DropTransientWeakReference();
        FullCollect();
        // Expected: fin1==1, p1==7, p2==1, retarget==true -> 1711
        return fin1 * 1000 + p1 * 100 + p2 * 10 + (retarget ? 1 : 0);
    }

    // ------------------------------------------------------------------
    // 7. Experiment: Real CoreLib System.WeakReference<T> (short & long + B7)
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CreateGenericWeakReferences(int seed)
    {
        var obj = new ResurrectNode(seed);
        s_wrgShort = new WeakReference<ResurrectNode>(obj, false);
        s_wrgLong = new WeakReference<ResurrectNode>(obj, true);
        GC.KeepAlive(obj);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InspectGenericWeakReferencesPhase1(int seed)
    {
        bool sOk = s_wrgShort!.TryGetTarget(out var st);
        bool lOk = s_wrgLong!.TryGetTarget(out var lt);
        bool lMatch = lOk && ReferenceEquals(lt, ResurrectNode.Saved) && lt!.Id == seed;
        return (!sOk && st is null ? 1 : 0) | (lMatch ? 2 : 0);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int InspectGenericWeakReferencesPhase2()
    {
        bool lOk = s_wrgLong!.TryGetTarget(out var lt);
        return (!lOk && lt is null) ? 1 : 0;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool RetargetGenericWeakReference(int seed)
    {
        var fresh = new ResurrectNode(seed + 13);
        GC.SuppressFinalize(fresh);
        s_wrgShort!.SetTarget(fresh);
        bool ok = s_wrgShort.TryGetTarget(out var got) && ReferenceEquals(got, fresh);
        GC.KeepAlive(fresh);
        return ok;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void DropTransientGenericWeakReferences()
    {
        for (int i = 0; i < 4; ++i)
        {
            var wr = new WeakReference<KeyNode>(new KeyNode(i), (i & 1) != 0);
            GC.KeepAlive(wr);
        }
    }

    public static int WeakReferenceGenericShortAndLong(int seed)
    {
        ResurrectNode.FinalizeCount = 0;
        ResurrectNode.Saved = null;
        CreateGenericWeakReferences(seed);
        FullCollect();
        int p1 = InspectGenericWeakReferencesPhase1(seed);
        int fin1 = ResurrectNode.FinalizeCount;
        ResurrectNode.Saved = null;
        FullCollect();
        int p2 = InspectGenericWeakReferencesPhase2();
        bool retarget = RetargetGenericWeakReference(seed);
        s_wrgShort = null;
        s_wrgLong = null;
        DropTransientGenericWeakReferences();
        FullCollect();
        // Expected: fin1==1, p1==3, p2==1, retarget==true -> 1311
        return fin1 * 1000 + p1 * 100 + p2 * 10 + (retarget ? 1 : 0);
    }

    // ------------------------------------------------------------------
    // 8. Experiment: Real CoreLib System.Runtime.DependentHandle
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void CreateReverseChain(int seed)
    {
        var a = new KeyNode(seed);
        var b = new ValNode(seed + 1);
        var c = new ValNode(seed + 2, a); // C -> A strong back-edge
        // Reverse registration order: B -> C first, then A -> B.
        s_depBC = new DependentHandle(b, c);
        s_depAB = new DependentHandle(a, b);
        s_chainRoot = a;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool VerifyChainAlive(int seed)
    {
        var (a, b) = s_depAB.TargetAndDependent;
        var (b2, c) = s_depBC.TargetAndDependent;
        return ReferenceEquals(a, s_chainRoot)
            && b is ValNode bv && bv.Tag == seed + 1
            && ReferenceEquals(b, b2)
            && c is ValNode cv && cv.Tag == seed + 2 && ReferenceEquals(cv.BackRef, a);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool VerifyChainDead()
    {
        var (a, b) = s_depAB.TargetAndDependent;
        var (b2, c) = s_depBC.TargetAndDependent;
        return a is null && b is null && b2 is null && c is null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int TestDependentHandleMutations(int seed)
    {
        // Null key never retains or revives dependent.
        var empty = new DependentHandle(null, new KeyNode(seed));
        var (et, ed) = empty.TargetAndDependent;
        empty.Dependent = new KeyNode(seed + 1);
        bool nullOk = empty.IsAllocated && et is null && ed is null && empty.Dependent is null;
        empty.Dispose();

        // Retarget Dependent, reject non-null Target, detach Target = null, Dispose throws on access.
        var key = new KeyNode(seed + 2);
        var v1 = new ValNode(1);
        var v2 = new ValNode(2);
        var h = new DependentHandle(key, v1);
        h.Dependent = v2;
        bool retargetOk = ReferenceEquals(h.Target, key) && ReferenceEquals(h.Dependent, v2);

        bool setNonNullThrew = false;
        try
        {
            h.Target = new KeyNode(seed + 3);
        }
        catch (InvalidOperationException)
        {
            setNonNullThrew = true;
        }

        h.Target = null;
        var (dt, dd) = h.TargetAndDependent;
        bool detachOk = dt is null && dd is null;

        h.Dispose();
        bool disposedFlag = !h.IsAllocated;
        bool afterDisposeThrew = false;
        try
        {
            _ = h.Target;
        }
        catch (InvalidOperationException)
        {
            afterDisposeThrew = true;
        }
        GC.KeepAlive(key);
        return (nullOk ? 1 : 0)
             | (retargetOk ? 2 : 0)
             | (setNonNullThrew ? 4 : 0)
             | (detachOk ? 8 : 0)
             | (disposedFlag ? 16 : 0)
             | (afterDisposeThrew ? 32 : 0);
    }

    public static int DependentHandleOperations(int seed)
    {
        CreateReverseChain(seed);
        GC.Collect();
        bool alive = VerifyChainAlive(seed);
        s_chainRoot = null;
        GC.Collect();
        bool dead = VerifyChainDead();
        s_depAB.Dispose();
        s_depBC.Dispose();
        int mut = TestDependentHandleMutations(seed);
        // Expected: alive=1, dead=1, mut=63 -> 1163
        return (alive ? 1000 : 0) + (dead ? 100 : 0) + mut;
    }

    // ------------------------------------------------------------------
    // 9. Experiment: Real CoreLib ConditionalWeakTable basic + cycles
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool AddReverseCycle(ConditionalWeakTable<KeyNode, ValNode> table, int seed)
    {
        var k = new KeyNode(seed);
        var v = new ValNode(seed + 10, k); // value -> key cycle
        table.Add(k, v);
        s_cycleKeyObs = new WeakGCHandle<KeyNode>(k, false);
        s_cycleValObs = new WeakGCHandle<ValNode>(v, false);
        bool ok = table.TryGetValue(k, out var got) && ReferenceEquals(got, v);
        GC.KeepAlive(k);
        return ok;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool AddThreeHopCycle(ConditionalWeakTable<object, object> table, int seed)
    {
        var a = new KeyNode(seed);
        var b = new ValNode(seed + 1);
        var c = new ValNode(seed + 2, a); // C -> A back-edge
        table.Add(b, c); // reverse registration
        table.Add(a, b);
        s_chainAObs = new WeakGCHandle<KeyNode>(a, false);
        s_chainBObs = new WeakGCHandle<ValNode>(b, false);
        s_chainCObs = new WeakGCHandle<ValNode>(c, false);
        GC.Collect();
        bool aliveWithA = table.TryGetValue(a, out var gb) && ReferenceEquals(gb, b)
                       && table.TryGetValue(b, out var gc) && ReferenceEquals(gc, c);
        GC.KeepAlive(a);
        return aliveWithA;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool IsDeadKey(ref WeakGCHandle<KeyNode> h) => !h.TryGetTarget(out _);

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool IsDeadVal(ref WeakGCHandle<ValNode> h) => !h.TryGetTarget(out _);

    public static int ConditionalWeakTableBasicAndCycle(int seed)
    {
        var table = new ConditionalWeakTable<KeyNode, ValNode>();
        var k1 = new KeyNode(seed);
        var v1 = new ValNode(seed + 1);
        var v2 = new ValNode(seed + 2);

        table.Add(k1, v1);
        bool got1 = table.TryGetValue(k1, out var out1) && ReferenceEquals(out1, v1);
        bool dupThrew = false;
        try
        {
            table.Add(k1, v2);
        }
        catch (ArgumentException)
        {
            dupThrew = true;
        }
        bool tryAddDup = !table.TryAdd(k1, v2);
        table.AddOrUpdate(k1, v2);
        bool updated = table.TryGetValue(k1, out var out2) && ReferenceEquals(out2, v2);
        bool remOut = table.Remove(k1, out var removedVal) && ReferenceEquals(removedVal, v2);
        bool remAgain = !table.Remove(k1);
        bool missingAfterRem = !table.TryGetValue(k1, out _);
        bool reAdded = table.TryAdd(k1, v1) && table.TryGetValue(k1, out var out3) && ReferenceEquals(out3, v1);

        bool cycAdded = AddReverseCycle(table, seed + 100);
        GC.Collect();
        bool cycDead = IsDeadKey(ref s_cycleKeyObs) && IsDeadVal(ref s_cycleValObs);
        s_cycleKeyObs.Dispose();
        s_cycleValObs.Dispose();

        var hopTable = new ConditionalWeakTable<object, object>();
        bool hopAlive = AddThreeHopCycle(hopTable, seed + 200);
        GC.Collect();
        bool hopDead = IsDeadKey(ref s_chainAObs) && IsDeadVal(ref s_chainBObs) && IsDeadVal(ref s_chainCObs);
        s_chainAObs.Dispose();
        s_chainBObs.Dispose();
        s_chainCObs.Dispose();

        bool k1StillPresent = table.TryGetValue(k1, out var finalV1) && ReferenceEquals(finalV1, v1);
        GC.KeepAlive(k1);
        GC.KeepAlive(table);
        GC.KeepAlive(hopTable);

        return (got1 ? 1 : 0)
             | (dupThrew ? 2 : 0)
             | (tryAddDup ? 4 : 0)
             | (updated ? 8 : 0)
             | (remOut ? 16 : 0)
             | (remAgain ? 32 : 0)
             | (missingAfterRem ? 64 : 0)
             | (reAdded ? 128 : 0)
             | (cycAdded && cycDead ? 256 : 0)
             | (hopAlive && hopDead ? 512 : 0)
             | (k1StillPresent ? 1024 : 0);
        // Expected: 2047 (0x7ff)
    }

    // ------------------------------------------------------------------
    // 10. Experiment: ConditionalWeakTable Resize + 2-stage Container::Finalize
    // ------------------------------------------------------------------
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void AddDeadBatch(
        ConditionalWeakTable<KeyNode, ValNode> table,
        int baseId,
        WeakGCHandle<KeyNode>[] deadKeys,
        WeakGCHandle<ValNode>[] deadVals)
    {
        for (int i = 0; i < deadKeys.Length; ++i)
        {
            var k = new KeyNode(baseId + i);
            var v = new ValNode(baseId + 100 + i, k); // value -> key cycle
            table.Add(k, v);
            deadKeys[i] = new WeakGCHandle<KeyNode>(k, false);
            deadVals[i] = new WeakGCHandle<ValNode>(v, false);
        }
    }

    public static int ConditionalWeakTableResizeAndFinalize(int seed)
    {
        var table = new ConditionalWeakTable<KeyNode, ValNode>();
        var anchorK = new KeyNode(seed);
        var anchorV = new ValNode(seed + 1000, anchorK);
        table.Add(anchorK, anchorV);

        // Fill 6 dead entries (total 7 < 8) then collect them so Resize() sees dead entries first.
        var deadKeys = new WeakGCHandle<KeyNode>[6];
        var deadVals = new WeakGCHandle<ValNode>[6];
        AddDeadBatch(table, seed + 2000, deadKeys, deadVals);
        GC.Collect();

        // Add 12 live entries (crossing InitialCapacity=8 -> compaction resize + growth resize 8->16).
        const int liveCount = 12;
        var liveKeys = new KeyNode[liveCount];
        var liveVals = new ValNode[liveCount];
        for (int i = 0; i < liveCount; ++i)
        {
            liveKeys[i] = new KeyNode(seed + 10 + i);
            liveVals[i] = new ValNode(seed + 500 + i, liveKeys[i]);
            table.Add(liveKeys[i], liveVals[i]);
        }

        // Run 3 GC + WaitForPendingFinalizers rounds so replaced Container(s) execute
        // BOTH Stage 1 (ReRegisterForFinalize) AND Stage 2 (Dispose dead handles only,
        // keeping transferred live handles intact via _oldKeepAlive).
        FullCollect();
        FullCollect();
        FullCollect();

        int matched = 0;
        for (int i = 0; i < liveCount; ++i)
        {
            if (table.TryGetValue(liveKeys[i], out var got) && ReferenceEquals(got, liveVals[i]) && got.Tag == seed + 500 + i)
            {
                ++matched;
            }
        }
        bool anchorOk = table.TryGetValue(anchorK, out var gotAnchor) && ReferenceEquals(gotAnchor, anchorV);

        int deadSurvived = 0;
        for (int i = 0; i < deadKeys.Length; ++i)
        {
            if (!IsDeadKey(ref deadKeys[i])) ++deadSurvived;
            if (!IsDeadVal(ref deadVals[i])) ++deadSurvived;
            deadKeys[i].Dispose();
            deadVals[i].Dispose();
        }

        GC.KeepAlive(anchorK);
        GC.KeepAlive(liveKeys);
        GC.KeepAlive(table);
        // Expected: anchorOk=1, matched=12, deadSurvived=0 -> 11200
        return (anchorOk ? 10000 : 0) + matched * 100 + deadSurvived;
    }

    // ------------------------------------------------------------------
    // 11. Adversarial FromIntPtr type-confusion negative controls (B5)
    //     NOT run on CoreCLR (UB); NovaCLR MUST reject via checked cast!
    // ------------------------------------------------------------------
    public static int WeakHandleTypeConfusionDenied(int seed)
    {
        var key = new KeyNode(seed);
        var src = new WeakGCHandle<KeyNode>(key, false);
        var forged = WeakGCHandle<ValNode>.FromIntPtr(WeakGCHandle<KeyNode>.ToIntPtr(src));
        bool got = forged.TryGetTarget(out var wrong);
        src.Dispose();
        GC.KeepAlive(key);
        return got && wrong is not null ? wrong.Tag : -1;
    }

    public static int StrongHandleTypeConfusionDenied(int seed)
    {
        var key = new KeyNode(seed);
        var src = new GCHandle<KeyNode>(key);
        var forged = GCHandle<ValNode>.FromIntPtr(GCHandle<KeyNode>.ToIntPtr(src));
        var wrong = forged.Target;
        src.Dispose();
        GC.KeepAlive(key);
        return wrong.Tag;
    }
}

