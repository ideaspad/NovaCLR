using System;
using System.Runtime.CompilerServices;
using AuxLib;
using Shared;

public static class Client
{
    private static int trace;
    private static event Action<int> OnClientGlobal;

    private interface ILocalPredator
    {
        int Hunt(int x);
    }

    private sealed class LocalWolf : Dog, ILocalPredator
    {
        public LocalWolf(int tag, int bark) : base(tag, bark) { }
        public override int Speak(int x) => unchecked(Tag * 17 + Bark * 19 + x);
        public int Hunt(int x) => unchecked(Tag * 23 + Bark * 29 + x);
    }

    private sealed class LocalHub : BaseEventHub
    {
        public int Offset;
        public LocalHub(int offset) => Offset = offset;
    }

    private sealed class Tracker
    {
        public int Id;
        public Tracker(int id) => Id = id;
        public void RecordInt(int x) => trace = unchecked(trace * 31 + Id * 7 + x);
        public void RecordAnimal(Animal a) => trace = unchecked(trace * 17 + Id * 5 + a.Tag);
        public int Compute(int x)
        {
            trace = unchecked(trace * 13 + Id + x);
            return unchecked(Id * 11 + x);
        }
        public Husky TransformHusky(Animal a)
        {
            trace = unchecked(trace * 19 + Id + a.Tag);
            return new Husky(a.Tag + Id, Id * 2);
        }
        public LocalWolf TransformWolf(IAnimal a)
        {
            trace = unchecked(trace * 23 + Id + a.Speak(1));
            return new LocalWolf(Id + 3, Id);
        }
    }

    private static Husky MakeHusky() => new Husky(7, 3);
    private static Dog MakeDog() => new Dog(5, 2);
    private static Animal MakeAnimal() => new Animal(11);
    private static LocalWolf MakeWolf() => new LocalWolf(9, 4);
    private static string MakeText() => "alpha";
    private static int MakeNumber() => 42;
    private static Husky CombineToHusky(Animal a, IAnimal b) => new Husky(a.Tag + b.Speak(1), 5);
    private static bool IsPositiveTag(Animal a) => a.Tag > 0;
    private static int TagValue(Animal a) => a.Tag;
    private static void TouchAnimal(Animal a) => trace = unchecked(trace * 23 + a.Tag);
    private static void TouchIAnimal(IAnimal a) => trace = unchecked(trace * 29 + a.Speak(1));
    private static void TouchObject(object o) => trace = unchecked(trace * 37 + (o != null ? 1 : 0));
    private static void TouchThree(object a, Animal b, IAnimal c) =>
        trace = unchecked(trace * 41 + (a != null ? 3 : 0) + b.Tag * 5 + c.Speak(2));
    private static Husky ConvertAnimalToHusky(Animal a) => new Husky(a.Tag + 1, 9);
    private static LocalWolf ConvertAnimalToWolf(Animal a) => new LocalWolf(a.Tag + 2, 6);
    private static int CompareAnimals(Animal a, Animal b) => unchecked(a.Tag - b.Tag);
    private static int CompareIAnimals(IAnimal a, IAnimal b) => unchecked(a.Speak(2) - b.Speak(2));
    private static void HandleDerived(object sender, Dog e) => trace = unchecked(trace * 7 + e.Tag + e.Bark);
    private static void HandleBase(object sender, Animal e) => trace = unchecked(trace * 11 + e.Tag);

    public static int FuncCovariance(int x)
    {
        Func<Husky> fh = MakeHusky;
        Func<Dog> fd = fh;
        Func<Animal> fa = fd;
        Func<IAnimal> fi = fa;
        Func<object> fo = fi;

        if (!ReferenceEquals(fh, fa) || !ReferenceEquals(fa, fi) || !ReferenceEquals(fi, fo)) return -1;
        if (!(fa is Func<Husky>) || !(fa is Func<Dog>) || !(fa is Func<Animal>) ||
            !(fa is Func<IAnimal>) || !(fa is Func<object>)) return -2;

        // Cross-assembly subclass + local interface covariance.
        Func<LocalWolf> fw = MakeWolf;
        Func<Dog> fwDog = fw;
        Func<Animal> fwAnimal = fwDog;
        Func<IAnimal> fwIAnimal = fwAnimal;
        Func<ILocalPredator> fwPred = fw;
        if (!ReferenceEquals(fw, fwAnimal) || !ReferenceEquals(fw, fwIAnimal) || !ReferenceEquals(fw, fwPred))
            return -3;
        if (!(fwAnimal is Func<LocalWolf>) || !(fwAnimal is Func<ILocalPredator>) || (fwAnimal is Func<Husky>))
            return -4;

        // Negative direction must fail isinst and throw InvalidCastException.
        Func<Animal> pure = MakeAnimal;
        if (pure is Func<Dog> || pure is Func<Husky> || pure is Func<LocalWolf>) return -5;
        int caught = 0;
        try { _ = (Func<Dog>)pure; } catch (InvalidCastException) { caught |= 1; }
        try { _ = (Func<Husky>)fwAnimal; } catch (InvalidCastException) { caught |= 2; }
        if (caught != 3) return -6;

        // Multi-argument Func<in T1, in T2, out TResult> and Func<in T, bool>.
        Func<Animal, IAnimal, Husky> f2 = CombineToHusky;
        Func<Dog, Dog, Animal> f2Wide = f2;
        Func<Animal, bool> fbA = IsPositiveTag;
        Func<Dog, bool> fbD = fbA;
        if (!ReferenceEquals(f2, f2Wide) || !ReferenceEquals(fbA, fbD)) return -7;
        if (fbD is Func<Dog, int> || fbD is Func<Animal, int>) return -8;

        var wolf = new LocalWolf((x & 63) + 1, 2);
        var dog = new Dog((x & 31) + 3, 4);
        int r1 = VarianceOps.RunFunc(fa, x);
        int r2 = VarianceOps.PassFunc(fh)().Speak(x);
        int r3 = VarianceOps.AsInterfaceFunc(fd)().Speak(x);
        int r4 = VarianceOps.RunFunc(fwAnimal, x);
        int r5 = fwPred().Hunt(x);
        int r6 = ((IAnimal)fo()).Speak(x);
        int r7 = VarianceOps.RunFunc2(f2Wide, dog, wolf, x);
        int r8 = VarianceOps.RunFuncBool(fbD, wolf);
        return unchecked(r1 * 3 ^ r2 * 5 ^ r3 * 7 ^ r4 * 11 ^ r5 * 13 ^ r6 * 17 ^ r7 * 19 ^ r8 ^ caught);
    }

    public static int ActionContravariance(int x)
    {
        trace = 1;
        Action<Animal> aa = TouchAnimal;
        Action<Dog> ad = aa;
        Action<Husky> ah = ad;
        Action<LocalWolf> aw = ad;
        Action<IAnimal> ai = TouchIAnimal;
        Action<Dog> adFromI = ai;
        Action<LocalWolf> awFromI = ai;
        Action<object> ao = TouchObject;
        Action<Dog> adFromO = ao;

        if (!ReferenceEquals(aa, ad) || !ReferenceEquals(ad, ah) || !ReferenceEquals(ad, aw) ||
            !ReferenceEquals(ai, adFromI) || !ReferenceEquals(ai, awFromI)) return -1;
        if (!(ad is Action<Animal>) || !(ad is Action<Dog>) || !(ad is Action<Husky>) ||
            !(adFromI is Action<IAnimal>) || !(adFromO is Action<object>)) return -2;

        // Wrong direction: Action<Dog> is NOT Action<Animal>.
        Action<Dog> pureDog = d => trace = unchecked(trace + d.Bark);
        if (pureDog is Action<Animal> || pureDog is Action<IAnimal> || pureDog is Action<object>) return -3;
        int caught = 0;
        try { _ = (Action<Animal>)pureDog; } catch (InvalidCastException) { caught = 1; }
        if (caught != 1) return -4;

        // Multi-argument contravariance: Action<object, Animal, IAnimal> -> Action<string, Dog, Dog>.
        Action<object, Animal, IAnimal> a3 = TouchThree;
        Action<string, Dog, Dog> a3Narrow = a3;
        if (!ReferenceEquals(a3, a3Narrow)) return -5;

        var h = new Husky(x & 255, 4);
        var w = new LocalWolf((x & 127) + 1, 5);
        VarianceOps.RunAction(ad, h);
        VarianceOps.RunAction(adFromI, w);
        VarianceOps.RunAction(adFromO, h);
        VarianceOps.RunAction3(a3Narrow, "tag", h, w);
        ah(h);
        aw(w);
        awFromI(w);
        return unchecked(trace ^ caught);
    }

    public static int ConverterComparisonPredicate(int x)
    {
        Converter<Animal, Husky> c1 = ConvertAnimalToHusky;
        Converter<Dog, Animal> c2 = c1;
        Converter<Husky, IAnimal> c3 = c1;
        Converter<LocalWolf, IAnimal> c4 = c1;
        if (!ReferenceEquals(c1, c2) || !ReferenceEquals(c1, c3) || !ReferenceEquals(c1, c4)) return -1;

        Converter<Dog, Animal> pureConv = d => new Animal(d.Tag + d.Bark);
        if (pureConv is Converter<Animal, Husky> || pureConv is Converter<Animal, Animal>) return -2;
        int caught = 0;
        try { _ = (Converter<Animal, Husky>)pureConv; } catch (InvalidCastException) { caught |= 1; }

        // Cross-family casts MUST fail at runtime even with matching Invoke signatures.
        object boxedConv = c2;
        if (boxedConv is Func<Dog, Animal>) return -3;
        try { _ = (Func<Dog, Animal>)boxedConv; } catch (InvalidCastException) { caught |= 2; }

        var d1 = new Dog((x & 127) + 10, 3);
        var w1 = new LocalWolf((x & 63) + 2, 5);
        int r1 = VarianceOps.RunConverter(c2, d1, x);
        int r2 = c3(new Husky((x & 31) + 1, 2)).Speak(x);
        int r3 = c4(w1).Speak(x);

        Comparison<Animal> cmpA = CompareAnimals;
        Comparison<Dog> cmpD = cmpA;
        Comparison<LocalWolf> cmpW = cmpA;
        Comparison<IAnimal> cmpI = CompareIAnimals;
        Comparison<Dog> cmpDI = cmpI;
        if (!ReferenceEquals(cmpA, cmpD) || !ReferenceEquals(cmpA, cmpW) || !ReferenceEquals(cmpI, cmpDI))
            return -4;

        Comparison<Dog> pureCmp = (a, b) => unchecked(a.Bark - b.Bark);
        if (pureCmp is Comparison<Animal>) return -5;
        try { _ = (Comparison<Animal>)pureCmp; } catch (InvalidCastException) { caught |= 4; }

        Predicate<Animal> predA = IsPositiveTag;
        Predicate<Dog> predD = predA;
        Predicate<LocalWolf> predW = predA;
        if (!ReferenceEquals(predA, predD) || !ReferenceEquals(predA, predW)) return -6;
        object boxedPred = predD;
        if (boxedPred is Func<Dog, bool> || boxedPred is Func<Dog, int>) return -7;
        try { _ = (Func<Dog, bool>)boxedPred; } catch (InvalidCastException) { caught |= 8; }

        int s1 = VarianceOps.RunComparison(cmpD, d1, w1);
        int s2 = VarianceOps.RunComparison(cmpDI, d1, w1);
        int s3 = cmpW(w1, new LocalWolf(3, 1));
        int p1 = VarianceOps.RunPredicate(predD, d1);
        int p2 = predW(w1) ? 1 : 0;
        if (caught != 15) return -100 - caught;
        return unchecked(r1 ^ (r2 * 3) ^ (r3 * 5) ^ (s1 * 17) ^ (s2 * 29) ^ (s3 * 31) ^ (p1 * 37) ^ (p2 * 41) ^ caught);
    }

    public static int MethodGroupVariance(int x)
    {
        trace = 3;
        // Direct delegate creation (newobj) with covariant return & contravariant parameters.
        Func<Animal> fFromHusky = MakeHusky;
        Func<IAnimal> fFromWolf = MakeWolf;
        Func<object> fFromText = MakeText;
        Action<Dog> aFromAnimal = TouchAnimal;
        Action<LocalWolf> aFromIAnimal = TouchIAnimal;
        Action<string> aFromObj = TouchObject;
        Converter<Dog, Animal> cFromMethod = ConvertAnimalToHusky;
        Converter<LocalWolf, IAnimal> cFromWolf = ConvertAnimalToWolf;

        // Because newobj constructed Func<Animal> (not Func<Husky>), runtime type is Func<Animal>!
        if (!(fFromHusky is Func<Animal>) || (fFromHusky is Func<Husky>)) return -1;
        if (!(aFromAnimal is Action<Dog>) || (aFromAnimal is Action<Animal>)) return -2;

        var tr = new Tracker(7);
        Func<Dog, Animal> fInst = tr.TransformHusky;
        Func<LocalWolf, IAnimal> fInstWolf = tr.TransformWolf;

        var w = new LocalWolf((x & 63) + 1, 3);
        int r1 = fFromHusky().Speak(x);
        int r2 = fFromWolf().Speak(x);
        int r3 = ((string)fFromText()).Length;
        aFromAnimal(w);
        aFromIAnimal(w);
        aFromObj("ok");
        int r4 = cFromMethod(w).Speak(x);
        int r5 = cFromWolf(w).Speak(x);
        int r6 = fInst(w).Speak(x);
        int r7 = fInstWolf(w).Speak(x);
        return unchecked(trace ^ (r1 * 3) ^ (r2 * 5) ^ (r3 * 7) ^ (r4 * 11) ^ (r5 * 13) ^ (r6 * 17) ^ (r7 * 19));
    }

    public static int InvariantAndValueTypeChecks(int x)
    {
        trace = 5;
        // Value-type delegate arguments MUST remain invariant.
        Func<int> fi = MakeNumber;
        object boxedInt = fi;
        if (boxedInt is Func<object>) return -1;
        int caught = 0;
        try { _ = (Func<object>)boxedInt; } catch (InvalidCastException) { caught |= 1; }

        Func<string> fs = MakeText;
        Func<object> fo = fs;
        if (!ReferenceEquals(fs, fo) || !(fo is Func<string>)) return -2;
        Func<object> pureObj = () => new Animal(x & 15);
        if (pureObj is Func<string>) return -3;
        try { _ = (Func<string>)pureObj; } catch (InvalidCastException) { caught |= 2; }

        Action<object> ao = TouchObject;
        object boxedAo = ao;
        if (boxedAo is Action<int>) return -4;
        try { _ = (Action<int>)boxedAo; } catch (InvalidCastException) { caught |= 4; }

        // In .NET 10, EventHandler<in TEventArgs> is contravariant on reference types,
        // NOT covariant (EventHandler<Dog> is NOT EventHandler<Animal>), and stays invariant for value types.
        EventHandler<Dog> ehDerived = HandleDerived;
        EventHandler<Animal> ehBase = HandleBase;
        EventHandler<Dog> ehFromBase = ehBase;
        if (!ReferenceEquals(ehBase, ehFromBase) || !(ehFromBase is EventHandler<Animal>)) return -5;
        object boxedDerived = ehDerived;
        if (boxedDerived is EventHandler<Animal>) return -6;
        try { _ = (EventHandler<Animal>)boxedDerived; } catch (InvalidCastException) { caught |= 8; }

        EventHandler<int> ehInt = (s, v) => trace = unchecked(trace + v);
        object boxedEhInt = ehInt;
        if (boxedEhInt is EventHandler<object>) return -7;
        try { _ = (EventHandler<object>)boxedEhInt; } catch (InvalidCastException) { caught |= 16; }

        // Func<Animal, int> vs Func<Animal, bool> are distinct despite sharing I4 stack kind.
        Func<Animal, int> fInt = TagValue;
        object boxedFInt = fInt;
        if (boxedFInt is Func<Animal, bool> || boxedFInt is Predicate<Animal>) return -8;
        try { _ = (Func<Animal, bool>)boxedFInt; } catch (InvalidCastException) { caught |= 32; }

        ehDerived(null, new Dog((x & 127) + 1, 3));
        ehFromBase(null, new Dog((x & 63) + 2, 4));
        ehInt(null, x & 31);
        if (caught != 63) return -100 - caught;
        return unchecked(trace ^ fi() ^ ((string)fo()).Length ^ caught);
    }

    public static int MulticastVarianceAndMismatch(int x)
    {
        trace = 0;
        // Same concrete runtime type (Action<Animal>) held in Action<Dog> slots: Combine & Remove succeed.
        var t1 = new Tracker(3);
        var t2 = new Tracker(5);
        Action<Animal> a1 = t1.RecordAnimal;
        Action<Animal> a2 = t2.RecordAnimal;
        Action<Dog> d1 = a1;
        Action<Dog> d2 = a2;
        Action<Dog> both = VarianceOps.CombineActions(d1, d2);
        if (!(both is Action<Animal>)) return -1;
        var dog = new Dog(x & 255, 2);
        both(dog);
        int afterBoth = trace;

        Action<Dog> trimmed = VarianceOps.RemoveActions(both, d1);
        if (!ReferenceEquals(trimmed, d2)) return -2;
        trimmed(dog);
        int afterTrim = trace;

        // Incompatible runtime delegate types MUST throw ArgumentException on Combine/Remove/RemoveAll.
        Func<Animal> fHusky = (Func<Husky>)MakeHusky;
        Func<Animal> fAnimal = MakeAnimal;
        Func<Animal> fDog = (Func<Dog>)MakeDog;
        Func<Animal> fWolf = (Func<LocalWolf>)MakeWolf;
        int caught = 0;
        try { _ = VarianceOps.CombineFuncs(fHusky, fAnimal); } catch (ArgumentException) { caught |= 1; }
        try { _ = VarianceOps.RemoveFuncs(fHusky, fAnimal); } catch (ArgumentException) { caught |= 2; }
        try { _ = VarianceOps.CombineFuncs(fHusky, fDog); } catch (ArgumentException) { caught |= 4; }
        try { _ = VarianceOps.CombineFuncs(fWolf, fHusky); } catch (ArgumentException) { caught |= 8; }
        try { _ = Delegate.RemoveAll(fHusky, fAnimal); } catch (ArgumentException) { caught |= 16; }

        Action<Dog> aDog = d => trace = unchecked(trace + d.Bark);
        Action<Dog> aIAnimal = (Action<IAnimal>)TouchIAnimal;
        try { _ = VarianceOps.CombineActions(d1, aDog); } catch (ArgumentException) { caught |= 32; }
        try { _ = VarianceOps.CombineActions(d1, aIAnimal); } catch (ArgumentException) { caught |= 64; }
        if (caught != 127) return -100 - caught;

        // Same runtime type (Func<Husky> + Func<Husky> and Func<LocalWolf> + Func<LocalWolf>) held as Func<Animal> MUST succeed!
        Func<Animal> fHusky2 = (Func<Husky>)(() => new Husky((x & 15) + 1, 7));
        Func<Animal> joinedH = VarianceOps.CombineFuncs(fHusky, fHusky2);
        if (!(joinedH is Func<Husky>)) return -3;
        Func<Animal> fWolf2 = (Func<LocalWolf>)(() => new LocalWolf((x & 15) + 2, 3));
        Func<Animal> joinedW = VarianceOps.CombineFuncs(fWolf, fWolf2);
        if (!(joinedW is Func<LocalWolf>)) return -4;

        int v1 = joinedH().Speak(x);
        int v2 = joinedW().Speak(x);
        return unchecked(afterBoth * 7 ^ afterTrim * 13 ^ v1 ^ (v2 * 3) ^ caught);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SubscribeIntClosure(EventHub hub, int id, bool detach)
    {
        var tracker = new Tracker(id);
        int salt = id * 3;
        Action<int> handler = v => tracker.RecordInt(v + salt);
        hub.OnInt += handler;
        if (detach) hub.OnInt -= handler;
        return new WeakReference(tracker);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SubscribeCustomClosure(EventHub hub, int id, bool detach)
    {
        var tracker = new Tracker(id);
        Action<int> handler = v => tracker.RecordInt(v ^ id);
        hub.OnCustom += handler;
        if (detach) hub.OnCustom -= handler;
        return new WeakReference(tracker);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SubscribeInheritedClosure(LocalHub hub, int id, bool detach)
    {
        var tracker = new Tracker(id);
        int off = hub.Offset;
        Action<int> handler = v => tracker.RecordInt(v + off);
        hub.OnBase += handler;
        if (detach) hub.OnBase -= handler;
        return new WeakReference(tracker);
    }

    public static int CrossAssemblyInstanceEvents(int x)
    {
        trace = 0;
        var hub = new EventHub();
        var keep1 = SubscribeIntClosure(hub, 11, false);
        var drop1 = SubscribeIntClosure(hub, 22, true);
        var keep2 = SubscribeIntClosure(hub, 33, false);

        GC.Collect();
        if (!keep1.IsAlive || drop1.IsAlive || !keep2.IsAlive) return -1;

        hub.FireInt(x);
        int afterInt = trace;

        hub.ClearInt();
        GC.Collect();
        if (keep1.IsAlive || keep2.IsAlive) return -2;

        // Custom add/remove event across assembly boundary + GC rooting.
        var cKeep = SubscribeCustomClosure(hub, 51, false);
        var cDrop = SubscribeCustomClosure(hub, 52, true);
        GC.Collect();
        if (!cKeep.IsAlive || cDrop.IsAlive) return -3;
        if (hub.CustomAddCount != 2 || hub.CustomRemoveCount != 1) return -4;
        hub.FireCustom(x);
        int afterCustom = trace;
        hub.ClearCustom();
        GC.Collect();
        if (cKeep.IsAlive) return -5;

        // Inherited cross-assembly event on LocalHub : Shared.BaseEventHub.
        var lhub = new LocalHub(17);
        var iKeep = SubscribeInheritedClosure(lhub, 61, false);
        var iDrop = SubscribeInheritedClosure(lhub, 62, true);
        GC.Collect();
        if (!iKeep.IsAlive || iDrop.IsAlive) return -6;
        lhub.FireBase(x);
        int afterBase = trace;
        lhub.ClearBase();
        GC.Collect();
        if (iKeep.IsAlive) return -7;

        // Cross-assembly Func<int, int> event multicast ordering.
        var tA = new Tracker(5);
        var tB = new Tracker(9);
        Func<int, int> fA = tA.Compute;
        Func<int, int> fB = tB.Compute;
        hub.OnCompute += fA;
        hub.OnCompute += fB;
        int comp1 = hub.FireCompute(x);
        hub.OnCompute -= fB;
        int comp2 = hub.FireCompute(x);
        hub.OnCompute -= fA;
        if (hub.FireCompute(x) != -1) return -8;

        return unchecked(afterInt ^ (afterCustom * 3) ^ (afterBase * 5) ^ (comp1 * 7) ^ (comp2 * 11) ^ trace);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SubscribeThreeStatics(int which, int id, bool detach)
    {
        var tracker = new Tracker(id);
        Action<int> handler = v => tracker.RecordInt(v + id * 2);
        if (which == 0)
        {
            OnClientGlobal += handler;
            if (detach) OnClientGlobal -= handler;
        }
        else if (which == 1)
        {
            EventHub.OnGlobal += handler;
            if (detach) EventHub.OnGlobal -= handler;
        }
        else
        {
            AuxHub.OnAuxGlobal += handler;
            if (detach) AuxHub.OnAuxGlobal -= handler;
        }
        return new WeakReference(tracker);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void FireClientGlobal(int x) => OnClientGlobal?.Invoke(x);

    public static int CrossAssemblyStaticEventsIsolation(int x)
    {
        trace = 0;
        OnClientGlobal = null;
        EventHub.ClearGlobal();
        AuxHub.ClearAuxGlobal();

        var wClientKeep = SubscribeThreeStatics(0, 10, false);
        var wClientDrop = SubscribeThreeStatics(0, 11, true);
        var wSharedKeep = SubscribeThreeStatics(1, 20, false);
        var wSharedDrop = SubscribeThreeStatics(1, 21, true);
        var wAuxKeep = SubscribeThreeStatics(2, 30, false);
        var wAuxDrop = SubscribeThreeStatics(2, 31, true);

        GC.Collect();
        if (!wClientKeep.IsAlive || wClientDrop.IsAlive ||
            !wSharedKeep.IsAlive || wSharedDrop.IsAlive ||
            !wAuxKeep.IsAlive || wAuxDrop.IsAlive) return -1;

        FireClientGlobal(x);
        int afterClient = trace;
        EventHub.FireGlobal(x);
        int afterShared = trace;
        AuxHub.FireAuxGlobal(x);
        int afterAux = trace;

        // Clearing Shared.EventHub.OnGlobal must NOT disturb Client or AuxLib!
        EventHub.ClearGlobal();
        GC.Collect();
        if (wSharedKeep.IsAlive || !wClientKeep.IsAlive || !wAuxKeep.IsAlive) return -2;

        // Clearing AuxLib.AuxHub.OnAuxGlobal must NOT disturb Client!
        AuxHub.ClearAuxGlobal();
        GC.Collect();
        if (wAuxKeep.IsAlive || !wClientKeep.IsAlive) return -3;

        OnClientGlobal = null;
        GC.Collect();
        if (wClientKeep.IsAlive) return -4;

        // Also exercise AuxHub instance event.
        var aux = new AuxHub();
        var tAux = new Tracker(44);
        Action<int> ah = tAux.RecordInt;
        aux.OnAuxInt += ah;
        aux.FireAuxInt(x);
        aux.OnAuxInt -= ah;
        aux.FireAuxInt(x);

        return unchecked(afterClient ^ (afterShared * 3) ^ (afterAux * 7) ^ trace);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference SubscribeVariantEvent(EventHub hub, int id, bool detach)
    {
        var tracker = new Tracker(id);
        Action<Animal> aHandler = a => tracker.RecordAnimal(a);
        Action<Dog> dogHandler = aHandler;
        hub.OnDog += dogHandler;
        if (detach) hub.OnDog -= dogHandler;
        return new WeakReference(tracker);
    }

    public static int CrossAssemblyVariantEvents(int x)
    {
        trace = 0;
        var hub = new EventHub();
        var live1 = SubscribeVariantEvent(hub, 41, false);
        var dead1 = SubscribeVariantEvent(hub, 42, true);
        var live2 = SubscribeVariantEvent(hub, 43, false);

        GC.Collect();
        if (!live1.IsAlive || dead1.IsAlive || !live2.IsAlive) return -1;

        var wolf = new LocalWolf((x & 127) + 1, 6);
        hub.FireDog(wolf);
        int afterDog = trace;

        hub.ClearDog();
        GC.Collect();
        if (live1.IsAlive || live2.IsAlive) return -2;

        // Variant Func<Animal, Husky> subscribed to cross-assembly event Func<Dog, Animal>!
        var t1 = new Tracker(7);
        var t2 = new Tracker(13);
        Func<Animal, Husky> h1 = t1.TransformHusky;
        Func<Animal, Husky> h2 = t2.TransformHusky;
        hub.OnTransform += h1;
        hub.OnTransform += h2;

        // Subscribing a DIFFERENT runtime delegate type (Func<IAnimal, LocalWolf>) to an occupied
        // Func<Dog, Animal> event MUST throw ArgumentException via Delegate.Combine!
        Func<IAnimal, LocalWolf> hWolf = t1.TransformWolf;
        int mismatchCaught = 0;
        try { hub.OnTransform += hWolf; } catch (ArgumentException) { mismatchCaught = 1; }
        if (mismatchCaught != 1) return -3;

        Animal res1 = hub.FireTransform(wolf);
        int r1 = res1.Speak(x);
        hub.OnTransform -= h2;
        Animal res2 = hub.FireTransform(wolf);
        int r2 = res2.Speak(x);
        hub.OnTransform -= h1;
        if (hub.FireTransform(wolf) != null) return -4;

        // Once empty, Func<IAnimal, LocalWolf> subscribes and invokes cleanly!
        hub.OnTransform += hWolf;
        Animal res3 = hub.FireTransform(wolf);
        int r3 = res3.Speak(x);
        hub.OnTransform -= hWolf;
        if (hub.FireTransform(wolf) != null) return -5;

        return unchecked(afterDog ^ (r1 * 5) ^ (r2 * 11) ^ (r3 * 17) ^ trace ^ mismatchCaught);
    }

    public static int CrossCallStaticEventPublish(int x)
    {
        trace = 1;
        EventHub.ClearGlobal();
        int salt = unchecked((x & 255) + 13);
        var tracker = new Tracker(71);
        EventHub.OnGlobal += v => tracker.RecordInt(unchecked(v + salt));
        return salt;
    }

    public static int CrossCallStaticEventConsume(int x)
    {
        EventHub.FireGlobal(x);
        return trace;
    }

    public static int CrossCallStaticEventCleanup(int x)
    {
        EventHub.ClearGlobal();
        GC.Collect();
        int before = trace;
        EventHub.FireGlobal(x);
        return trace == before ? unchecked(before ^ x) : -1;
    }

    public static int Recover(int x) => x ^ 0x4E4E;

    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException();
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] cases =
        [
            FuncCovariance,
            ActionContravariance,
            ConverterComparisonPredicate,
            MethodGroupVariance,
            InvariantAndValueTypeChecks,
            MulticastVarianceAndMismatch,
            CrossAssemblyInstanceEvents,
            CrossAssemblyStaticEventsIsolation,
            CrossAssemblyVariantEvents,
            CrossCallStaticEventPublish,
            CrossCallStaticEventConsume,
            CrossCallStaticEventCleanup,
            Recover,
        ];
        foreach (var fn in cases)
            Console.WriteLine($"Client\t{fn.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
    }
}
