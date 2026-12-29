public interface IRoot
{
    int Read(int x) => x + 1;
    int Forward(int x) => Read(x) + 53;
}

public interface IArm : IRoot { int IRoot.Read(int x) => x + 2; }
public interface IStill : IArm { }
public interface ISide : IRoot { int IRoot.Read(int x) => x + 3; }
public interface IEraser : IArm { abstract int IRoot.Read(int x); }
public interface IRestore : IEraser { int IRoot.Read(int x) => x + 4; }
public interface IJoin : IRestore, ISide { int IRoot.Read(int x) => x + 5; }
public interface IShadow : IArm { new int Read(int x) => x + 6; }
public interface IMarker : IRoot { }
public interface IStatic { static abstract int Read(int x); }
public interface ICallback : IArm, System.IEquatable<int>
{
    bool System.IEquatable<int>.Equals(int other) => other == 0;
    int IRoot.Forward(int x) => Read(x) + 3 * Read(5);
}
public interface ITransit : ICallback { }
public struct InheritedCallback : ITransit { }
public struct MutableCallback : ITransit
{
    private int total;
    int IRoot.Read(int x) => total += x;
}

public struct Inherited : IStill { }
public struct Restored : IRestore { }
public struct Diamond : IJoin { }
public struct Compound : IStill, ISide, IShadow
{
    public int Read(int x) => x + 7;
    int IRoot.Read(int x) => x + 8;
    int IShadow.Read(int x) => x + 9;
}
public struct Separate : IStill, IStatic
{
    int IRoot.Read(int x) => x + 10;
    static int IStatic.Read(int x) => x + 11;
}
public struct StaticValue : IStatic
{
    public static int Read(int x) => 2 * x + 13;
    public static int Read(uint x) => (int)x + 19;
}
public interface IArithmetic<T>
{
    static abstract T Add(T left, T right);
}
public struct SignedOps : IArithmetic<int>, IArithmetic<uint>
{
    public static int Add(int left, int right) => left + right;
    static uint IArithmetic<uint>.Add(uint left, uint right) => left + right + 17;
}
public struct PairOps : IArithmetic<PairOps>
{
    public int Value;
    public static PairOps Add(PairOps left, PairOps right) =>
        new PairOps { Value = left.Value + right.Value };
}
public interface IShift<T>
{
    static virtual int Shift(int x) => x + 13;
    static virtual T Identity(T value) => value;
    static virtual T Pick(T left, T right) => left;
}

public struct DualShift : IShift<int>, IShift<uint>
{
    static int IShift<uint>.Shift(int x) => x - 9;
}

public struct ReverseShift : IShift<uint>, IShift<int>
{
    static int IShift<int>.Shift(int x) => x * 3;
}

// An unrelated local interface hierarchy cannot remap IShift<byte>.
public interface ITag { }
public interface ITagged : ITag { }
public struct ThirdShift : IShift<byte>, ITagged { }

public interface ILift<T> : IShift<T>
{
    static virtual T Mirror(T value) => value;
}

public struct Lifted : ILift<int>, IShift<uint>
{
    static int IShift<uint>.Shift(int x) => x - 19;
}

public interface IRedirect<T> : IShift<T>
{
    static int IShift<T>.Shift(int x) => x + 47;
}

public struct Redirected : IRedirect<int> { }

public struct Split : IRestore, IMarker { }
public struct Removed : IStill, IMarker { }
public struct Comparable : IRoot, IStatic, System.IEquatable<Comparable>
{
    static int IStatic.Read(int x) => 3 * x - 23;
    int IRoot.Read(int x) => x + 37;
    bool System.IEquatable<Comparable>.Equals(Comparable other) => true;
}

public interface IUpper<T> : ILift<T> { }
public struct TwiceLifted : IUpper<int>, IUpper<uint> { }
public interface IUpperRedirect<T> : IRedirect<T> { }
public struct TwiceRedirected : IUpperRedirect<int> { }
public interface IFixedLift<T> : ILift<int> { }
public struct Remapped : IFixedLift<uint> { }

public interface IOtherShift<T> : IShift<T>
{
    static int IShift<T>.Shift(int x) => x - 29;
}

// Resolve a diamond on the derived interface. This override has locals
// that the root declaration does not have.
public interface ICombinedShift<T> : IOtherShift<T>, IRedirect<T>
{
    static int IShift<T>.Shift(int x)
    {
        int sum = x;
        for (int i = 1; i <= 3; ++i) sum += i;
        return sum;
    }

    static T IShift<T>.Pick(T left, T right) => right;
}

public struct JoinedShift : ICombinedShift<int> { }
public struct ExplicitShift : IOtherShift<int>, IRedirect<int>
{
    static int IShift<int>.Shift(int x) => 2 * x - 7;
}

public struct SeparateShift : IRedirect<uint>, IShift<int> { }
public struct ForkShift : IRedirect<int>, ITag { }

public interface IThirdShift<T> : IUpperRedirect<T>
{
    static int IShift<T>.Shift(int x) => x - 61;
}

public interface ICheckedShift<T> : IThirdShift<T> where T : ITag { }
public interface ILeafShift<T> : ICheckedShift<T> where T : ITag { }
public struct TaggedValue : ITag { }
public struct PlainShift : IShift<TaggedValue> { }
public struct DeepShift : ILeafShift<TaggedValue>, ITag { }
public struct SplitShift : IThirdShift<int>, IRedirect<uint>, ITag { }

public interface IScale<T>
{
    static abstract int Scale(int x);
}

public interface IScaleBase<T> : IScale<T>
{
    static int IScale<T>.Scale(int x) => x * 7;
}

public interface IScaleBridge<T> : IScaleBase<T> { }
public interface IScaleTop<T> : IScaleBridge<T>
{
    static int IScale<T>.Scale(int x) => x * 5 + 13;
}

public interface IScaleLeaf<T> : IScaleTop<T> { }
public struct SimpleScale : IScaleBase<int> { }
public struct MiddleScale : IScaleBridge<int> { }
public struct DeepScale : IScaleLeaf<int> { }
public struct ExplicitScale : IScaleLeaf<int>
{
    static int IScale<int>.Scale(int x) => x - 19;
}

public interface IVoice
{
    int Read(int x) => x + 3;
    int Relay(int x) => Read(x) + 53;
}

public interface IVoiceBase : IVoice, IScaleBridge<int>
{
    int IVoice.Read(int x) => x + 27;
    static int IScale<int>.Scale(int x) => 3 * x + 2;
}

public interface IVoiceMiddle : IVoiceBase { }
public interface IVoiceLeaf : IVoiceMiddle, IScale<uint>
{
    int IVoice.Read(int x) => x - 17;
    static int IScale<int>.Scale(int x) => x - 25;
    static int IScale<uint>.Scale(int x) => x + 31;
}

public interface IVoicePlain : IVoice, IScaleLeaf<int> { }
// A sibling on the UInt32 closure cannot supersede IScaleLeaf<int>.
public interface IVoicePeer : IVoice, IScaleLeaf<uint>, IScale<int>
{
    static int IScale<int>.Scale(int x) => x + 63;
}

public interface IVoiceMath : IVoiceBase, IArithmetic<int>, IArithmetic<uint>
{
    static int IArithmetic<int>.Add(int left, int right) => left + 2 * right;
    static uint IArithmetic<uint>.Add(uint left, uint right) => left - 3 * right;
}

public struct VoiceMath : IVoiceMath { }
public struct VoiceBase : IVoiceMiddle { }
public struct VoiceLeaf : IVoiceLeaf { }
public struct VoicePlain : IVoicePlain { }
public struct VoiceFork : IVoicePlain, IScaleLeaf<uint>, ITag { }
public struct VoiceExplicit : IVoiceLeaf
{
    int IVoice.Read(int x) => x - 13;
    static int IScale<int>.Scale(int x) => x + 17;
}

public static class GenericCases
{
    private static int Read<T>(T value, int x) where T : struct, IRoot => value.Read(x);
    private static int Shadow<T>(T value, int x) where T : struct, IShadow => value.Read(x);
    private static int Forward<T>(T value, int x) where T : struct, IRoot => value.Forward(x);
    private static int Relay<T>(T value, int x) where T : struct, IArm => Read(value, x);

    private static int StaticRead<T>(int x) where T : struct, IStatic => T.Read(x);
    public static int StaticPair(int x) => StaticRead<StaticValue>(x) - StaticRead<Separate>(x);
    public static int StaticExplicit(int x) => StaticRead<Separate>(x);

    private static int AddSigned<T>(int x) where T : struct, IArithmetic<int> => T.Add(x, 9);
    private static uint AddUnsigned<T>(uint x) where T : struct, IArithmetic<uint> => T.Add(x, 9);
    private static T AddSelf<T>(T left, T right) where T : struct, IArithmetic<T> => T.Add(left, right);
    public static int StaticSigned(int x) => AddSigned<SignedOps>(x);
    public static int StaticBoth(int x) => (int)AddUnsigned<SignedOps>((uint)x) + AddSigned<SignedOps>(x);
    public static int StaticSelf(int x) =>
        AddSelf(new PairOps { Value = x }, new PairOps { Value = -7 }).Value;

    private static int ShiftSigned<T>(int x) where T : struct, IShift<int> => T.Shift(x);
    private static int ShiftUnsigned<T>(int x) where T : struct, IShift<uint> => T.Shift(x);
    private static int ShiftByte<T>(int x) where T : struct, IShift<byte> => T.Shift(x);
    private static V Echo<T, V>(V value) where T : struct, IShift<V> => T.Identity(value);

    public static int StaticDefaults(int x) => ShiftSigned<DualShift>(x) + 2 * ShiftUnsigned<DualShift>(x);
    public static int StaticReverse(int x) => ShiftUnsigned<ReverseShift>(x) + 2 * ShiftSigned<ReverseShift>(x);
    public static int StaticIdentities(int x) => Echo<DualShift, int>(x) + (int)Echo<DualShift, uint>((uint)x + 1);
    public static int StaticThird(int x) => ShiftByte<ThirdShift>(x);

    private static int FromParent<T>(int x) where T : struct, ILift<int> => T.Shift(x);
    private static int FromChild<T>(int x) where T : struct, ILift<int> => T.Mirror(x);
    public static int StaticParent(int x) => FromParent<Lifted>(x) + 2 * ShiftUnsigned<Lifted>(x);
    public static int StaticChild(int x) => FromChild<Lifted>(x) + Echo<Lifted, int>(x + 1);
    private static int FromRoot<T>(int x) where T : struct, IUpper<int> => T.Shift(x);
    public static int StaticRoot(int x) => FromRoot<TwiceLifted>(x) + 2 * ShiftUnsigned<TwiceLifted>(x + 1);
    public static int StaticMiddle(int x) => FromChild<TwiceLifted>(x) + Echo<TwiceLifted, int>(x + 3);
    public static int StaticRemap(int x) => ShiftSigned<Remapped>(x);
    public static int StaticUpperRedirect(int x) => ShiftSigned<TwiceRedirected>(x);
    public static int StaticRedirect(int x) => ShiftSigned<Redirected>(x);

    private static V Pick<T, V>(V left, V right) where T : struct, IShift<V> => T.Pick(left, right);
    public static int StaticPick(int x) => Pick<JoinedShift, int>(x, x + 31) + 2 * Pick<Redirected, int>(x, x - 7);
    public static int StaticJoin(int x) => ShiftSigned<JoinedShift>(x);
    public static int StaticWinner(int x) => ShiftSigned<ExplicitShift>(x);
    public static int StaticDistinct(int x) => ShiftSigned<SeparateShift>(x) + 3 * ShiftUnsigned<SeparateShift>(x);
    public static int StaticFork(int x) => ShiftSigned<ForkShift>(x);

    // Both calls share a MemberRef but have different constrained operands.
    private static int ShiftPair<T, U>(int x) where T : struct, IShift<int> where U : struct, IShift<int> =>
        T.Shift(x) + 2 * U.Shift(x);
    public static int StaticTwoTargets(int x) => ShiftPair<Redirected, JoinedShift>(x);
    public static int StaticTwoReverse(int x) => ShiftPair<JoinedShift, Redirected>(x);

    private static int ShiftTagged<T>(int x, T receiver) where T : struct, IShift<TaggedValue> => T.Shift(x);
    private static int ScaleValue<T>(int x) where T : struct, IScale<int> => T.Scale(x);
    public static int StaticConcrete(int x) => ShiftTagged<PlainShift>(x, default);
    public static int StaticDeep(int x) => ShiftTagged<DeepShift>(x, default);
    public static int StaticSplit(int x) => ShiftSigned<SplitShift>(x) + 2 * ShiftUnsigned<SplitShift>(x);
    public static int StaticScale(int x) => ScaleValue<SimpleScale>(x);
    public static int StaticBridge(int x) => ScaleValue<MiddleScale>(x);
    public static int StaticScaleTop(int x) => ScaleValue<DeepScale>(x);
    public static int StaticScaleWinner(int x) => ScaleValue<ExplicitScale>(x);

    // One closed method calls a static abstract slot, a default instance
    // method, and a boxed callback through that same instance declaration.
    private static int Voice<T>(T value, int x) where T : struct, IVoice, IScale<int> =>
        T.Scale(x) + 2 * value.Read(x) + 3 * value.Relay(x);
    private static int ScaleUnsigned<T>(int x) where T : struct, IScale<uint> => T.Scale(x);
    public static int BlendBase(int x) => Voice(default(VoiceBase), x);
    public static int BlendLeaf(int x) => Voice(default(VoiceLeaf), x);
    public static int BlendPlain(int x) => Voice(default(VoicePlain), x);
    public static int BlendExplicit(int x) => Voice(default(VoiceExplicit), x);
    public static int BlendBoth(int x) => ScaleValue<VoiceLeaf>(x) + 2 * ScaleUnsigned<VoiceLeaf>(x);
    public static int BlendFork(int x) => ScaleValue<VoiceFork>(x);

    // A pending expression and a prior observable store have different
    // exception order when the constrained slot itself cannot be resolved.
    private static int GuardScale<T>(int x) where T : struct, IScale<int>
    {
        if (x < 0) return 29;
        try { return T.Scale(84 / x); }
        catch (System.DivideByZeroException) { return 31; }
        catch (System.Runtime.AmbiguousImplementationException) { return 37; }
    }

    public static int BlendGuard(int x) => GuardScale<VoiceFork>(x);

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private static int Evaluate(int x) => 84 / x;

    private static int GuardCall<T>(int x) where T : struct, IScale<int>
    {
        try { return T.Scale(Evaluate(x)); }
        catch (System.DivideByZeroException) { return 31; }
        catch (System.Runtime.AmbiguousImplementationException) { return 37; }
    }

    private static int GuardStore<T>(int x) where T : struct, IScale<int>
    {
        int marker = 0;
        try
        {
            marker = 84 / x;
            return T.Scale(marker);
        }
        catch (System.DivideByZeroException) { return 31; }
        catch (System.Runtime.AmbiguousImplementationException) { return 37 + marker; }
    }

    public static int BlendCall(int x) => GuardCall<VoiceFork>(x);
    public static int BlendStore(int x) => GuardStore<VoiceFork>(x);

    public static int BlendFinally(int x)
    {
        int result = x;
        try { result = BlendFork(x); }
        catch (System.Runtime.AmbiguousImplementationException) { result += 8; }
        finally { result += 3; }
        return result;
    }

    private static int observed;
    public static int LastFilter(int x) => observed + x;

    public static int StaticFilter(int x)
    {
        observed = x;
        int result;
        try { result = ShiftSigned<ForkShift>(x); }
        catch (System.SystemException) { result = -1; }
        catch (System.Runtime.AmbiguousImplementationException e)
            when (e.HResult == unchecked((int)0x8013106a) && x > 0) { result = 41; }
        catch (System.Exception) { result = 43; }
        return result;
    }

    public static int BlendUnsigned(int x) => ScaleUnsigned<VoiceFork>(x);
    private static int VoiceRelay<T>(T value, int x) where T : struct, IVoice => value.Relay(x);
    public static int BlendRelay(int x) => VoiceRelay(default(VoiceFork), x);
    public static int BlendTyped(int x) => AddSigned<VoiceMath>(x) + 2 * (int)AddUnsigned<VoiceMath>((uint)x);
    public static int BlendMath(int x) => BlendTyped(x) + Voice(default(VoiceMath), x);

    public static int Mixed(int x) => Read(default(Inherited), x) + 3 * Read(default(Restored), x)
        - Read(default(Diamond), x) - 2 * Read(default(Compound), x);
    public static int TwoSlots(int x) => Read(default(Compound), x) - Shadow(default(Compound), x);
    public static int Independent(int x) => Read(default(Separate), x);
    public static int Coexisting(int x) => Read(default(Comparable), x);
    public static int StaticComparable(int x) => StaticRead<Comparable>(x);
    public static int Combined(int x) => StaticRead<Comparable>(x) + Forward(default(Comparable), x)
        - 2 * Read(default(Comparable), x);
    public static int BoxedCallback(int x) => Forward(default(Comparable), x);
    public static int InheritedBox(int x) => Forward(default(InheritedCallback), x);
    public static int MutableBox(int x) => Forward(default(MutableCallback), x);
    public static int Nested(int x) => Relay(default(Diamond), x) + 2 * Relay(default(Compound), x);
    public static int Callback(int x) => Forward(default(Diamond), x) - Forward(default(Separate), x);
    public static int Ambiguous(int x) => x == 0 ? 42 : Read(default(Split), x);
    public static int Reabstracted(int x) => x == 0 ? 43 : Read(default(Removed), x);
    public static int Catch(int x)
    {
        int a, b;
        try { a = Relay(default(Split), x); }
        catch (System.Runtime.AmbiguousImplementationException) { a = x + 17; }
        try { b = Relay(default(Removed), x); }
        catch (System.EntryPointNotFoundException) { b = x + 31; }
        return a + 3 * b + Relay(default(Diamond), x);
    }
}
