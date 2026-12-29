public interface IScore { int Score(int x); }
public interface IOther { int Score(int x); }
public interface ILeft : IScore { }
public interface IRight : IScore { }
public interface IPair : ILeft, IRight { int Score(int x, int y); }

public class Plain : IScore
{
    public virtual int Score(int x) => x + 1;
}

public class Override : Plain
{
    public override int Score(int x) => x + 2;
}

public class Hidden : Override
{
    public new virtual int Score(int x) => x + 3;
}

public sealed class Rebind : Hidden, IScore
{
    public override int Score(int x) => x + 4;
}

public class Both : IScore, IOther
{
    public virtual int Score(int x) => x + 5;
    int IScore.Score(int x) => x + 6;
    int IOther.Score(int x) => x + 7;
}

public class Child : Both
{
    public override int Score(int x) => x + 8;
}

public sealed class Reimplement : Child, IScore
{
    int IScore.Score(int x) => x + 9;
}

public abstract class Base : IPair
{
    public abstract int Score(int x);
    public virtual int Score(int x, int y) => x - y;
}

public abstract class Middle : Base
{
    public abstract override int Score(int x, int y);
}

public sealed class Leaf : Middle
{
    public sealed override int Score(int x) => x + 10;
    public override int Score(int x, int y) => x + y;
}

public class Existing
{
    public int Score(int x) => x + 11;
}

public sealed class ViaBase : Existing, IScore { }

public interface IDefault
{
    int Read(int x) => x + 101;
    int Forward(int x) => Read(x) + 29;
}

public interface IChosen : IDefault { int IDefault.Read(int x) => x + 102; }
public interface IAlternate : IDefault { int IDefault.Read(int x) => x + 103; }
public interface IMarker : IDefault { }
public interface IJoin : IChosen, IAlternate { int IDefault.Read(int x) => x + 104; }
public interface IAgain : IChosen { abstract int IDefault.Read(int x); }
public interface IRestore : IAgain { int IDefault.Read(int x) => x + 105; }
public interface IShadow : IChosen { new int Read(int x) => x + 106; }
public interface INoBody { int Read(int x); }
public interface IFilled : INoBody { int INoBody.Read(int x) => x + 107; }

public class Basic : IDefault { }
public sealed class InheritedDefault : Basic, IChosen { }
public sealed class Chosen : IChosen, IMarker { }
public sealed class Joined : IJoin { }
public sealed class Restored : IRestore { }
public sealed class Shadow : IShadow { }
public sealed class Filled : IFilled { }
public sealed class ClassWinner : IChosen, IAlternate
{
    public int Read(int x) => x + 108;
}
public sealed class ExplicitWinner : IAlternate, IChosen
{
    int IDefault.Read(int x) => x + 109;
}
public sealed class ReabstractWinner : IAgain
{
    public int Read(int x) => x + 110;
}

// A second branch reaches the same slot. Repeating the contract alone
// does not replace the inherited mapping with an unrelated public slot.
public class MappedBase : IChosen, System.IEquatable<MappedBase>
{
    bool System.IEquatable<MappedBase>.Equals(MappedBase other) => ReferenceEquals(this, other);
    int IDefault.Read(int x) => x + 130;
    public virtual int Read(int x) => x + 131;
}
public sealed class RepeatDiamond : MappedBase, IAlternate { }
public sealed class RepeatRoot : MappedBase, IDefault { }
public sealed class OverrideDiamond : MappedBase, IAlternate
{
    public override int Read(int x) => x + 132;
}
public sealed class OverrideClassOnly : MappedBase
{
    public override int Read(int x) => x + 133;
}

// The class hierarchy has its own, non-public Read slot. It must not
// replace an inherited interface default or a private explicit mapping.
public interface ICallback : IJoin
{
    int IDefault.Forward(int x) => Read(x) + 41;
}
public interface IRelay : ICallback { }
public class FamilyBase
{
    protected virtual int Read(int x) => x + 141;
}
public class FamilyDefault : FamilyBase, IRelay { }
public class FamilyExplicit : FamilyDefault, IRelay
{
    protected override int Read(int x) => x + 142;
    int IDefault.Read(int x) => x + 143;
}
public sealed class FamilyChild : FamilyExplicit
{
    protected override int Read(int x) => x + 144;
}
public sealed class FamilyNew : FamilyExplicit, IRelay
{
    public new int Read(int x) => x + 145;
}

public struct ImplicitValue : IDefault { public int Read(int x) => x + 111; }
public struct ExplicitValue : IDefault { int IDefault.Read(int x) => x + 112; }
public struct DefaultValue : IDefault { }
public struct DerivedValue : IChosen, IMarker { }

public class PublicAncestor
{
    public virtual int Read(int x) => x + 151;
}
public class FamilyBridge : PublicAncestor
{
    protected new virtual int Read(int x) => x + 152;
}
public sealed class ThroughBridge : FamilyBridge, IRelay { }
// One class introduces a separate virtual slot under an explicit interface
// binding. Only some children repeat the contract and supply their own body.
public class HiddenRead : MappedBase
{
    public new virtual int Read(int x) => x + 161;
}
public sealed class RepeatHidden : HiddenRead, IDefault { }
public sealed class OverrideHidden : HiddenRead
{
    public override int Read(int x) => x + 162;
}
public sealed class BindHidden : HiddenRead, IDefault
{
    public override int Read(int x) => x + 163;
}
public class ExplicitHidden : HiddenRead, IDefault
{
    public override int Read(int x) => x + 164;
    int IDefault.Read(int x) => x + 165;
}
public sealed class RepeatExplicit : ExplicitHidden, IAlternate { }

public static class InterfaceCases
{
    public static int ClosedSigned(int x) => ((IChannel<int>)new PairBase()).Choose(x);
    public static int ClosedExplicit(int x) => ((IChannel<int>)new PairExplicit()).Choose(x);
    public static int ClosedInherited(int x) => ((IChannel<int>)new SignedOnly()).Choose(x);
    public static int ClosedRebound(int x) => ((IChannel<int>)new PairSigned()).Choose(x);

    public static int ClosedBoth(int x)
    {
        var pair = new PairExplicit();
        int first = ((IChannel<int>)pair).Choose(x);
        int second = ((IChannel<uint>)pair).Choose((uint)first);
        return ((IChannel<int>)pair).Choose(3 * second + first);
    }

    public static int ClosedReverse(int x)
    {
        var pair = new PairUnsigned();
        int first = ((IChannel<uint>)pair).Choose((uint)x);
        int second = ((IChannel<int>)pair).Choose(first);
        return ((IChannel<uint>)pair).Choose((uint)(3 * second + first));
    }

    public static int ClosedTagged(int x)
    {
        var pair = new TaggedPair();
        int first = ((ITaggedChannel<int>)pair).Choose(x);
        int second = ((ITaggedChannel<uint>)pair).Choose(first);
        return ((ITaggedChannel<int>)pair).Choose(3 * second + first);
    }

    private static int ClosedPair(PairBase value, int x) =>
        ((IChannel<int>)value).Choose(x) + 3 * ((IChannel<uint>)value).Choose((uint)x);

    private static int AbstractPair(ReboundAxis value, int x) =>
        ((IChannel<int>)value).Choose(x) + 3 * ((IChannel<uint>)value).Choose((uint)x);

    private static int UnsignedChoice(UnsignedRoot value, int x) =>
        ((IChannel<uint>)value).Choose((uint)x);

    public static int ClosedUnsigned(int x) => UnsignedChoice(new BothChannels(), x);

    private static int ClassPair(PairBase value, int x) =>
        value.Choose(x) + 3 * value.Choose((uint)x);

    public static int ClosedHidden(int x) => ClosedPair(new ScopedOverride(), x);
    public static int ClosedRetargeted(int x) => ClosedPair(new AxisLeaf(), x);
    public static int ClosedAbstract(int x) =>
        AbstractPair(new AxisBody(), x) - 2 * AbstractPair(new AxisLeaf(), x);
    public static int ClosedClass(int x) => ClassPair(new AxisLeaf(), x);
    public static int ClosedNew(int x)
    {
        NewAxis value = new AxisLeaf();
        return value.Choose(x) - ClassPair(value, x);
    }

    private static int One(IScore o, int x) => o.Score(x);
    private static int Other(IOther o, int x) => o.Score(x);
    private static int Pair(IPair o, int x) => o.Score(x, 37) + One(o, x);
    private static int Class(Base o, int x) => o.Score(x) - o.Score(x, 71);
    private static int Public(Both o, int x) => o.Score(x);
    private static int Cast(object o, int x) => o is IOther ? One((IScore)o, x) : x - 7;
    private static int Read(IDefault o, int x) => o.Read(x);
    private static int Forward(IDefault o, int x) => o.Forward(x);
    private static int ShadowRead(IShadow o, int x) => o.Read(x);
    private static int FilledRead(INoBody o, int x) => o.Read(x);

    public static int Default(int x) => Read(new Basic(), x);
    public static int DerivedDefault(int x) => Read(new InheritedDefault(), x);
    public static int Specific(int x) => Read(new Chosen(), x);
    public static int JoinedDefault(int x) => Read(new Joined(), x);
    public static int Forwarded(int x) => Forward(new Joined(), x);
    public static int Reabstracted(int x) => Read(new Restored(), x);
    public static int ShadowBase(int x) => Read(new Shadow(), x);
    public static int ShadowNew(int x) => ShadowRead(new Shadow(), x);
    public static int FilledBody(int x) => FilledRead(new Filled(), x);
    public static int ClassWins(int x) => Read(new ClassWinner(), x);
    public static int ExplicitWins(int x) => Read(new ExplicitWinner(), x);
    public static int RestoredByClass(int x) => Read(new ReabstractWinner(), x);
    public static int KeepDiamond(int x) => Read(new RepeatDiamond(), x);
    public static int KeepRoot(int x) => Read(new RepeatRoot(), x);
    public static int BindDiamond(int x) => Read(new OverrideDiamond(), x);
    public static int KeepClass(int x) => Read(new OverrideClassOnly(), x);
    private static int HiddenPublic(HiddenRead o, int x) => o.Read(x);
    public static int RepeatHiddenSlot(int x) => Read(new RepeatHidden(), x);
    public static int OverrideHiddenSlot(int x) => Read(new OverrideHidden(), x);
    public static int BindHiddenSlot(int x) => Read(new BindHidden(), x);
    public static int ExplicitHiddenSlot(int x) => Read(new ExplicitHidden(), x);
    public static int RepeatExplicitSlot(int x) => Forward(new RepeatExplicit(), x);
    public static int RepeatPublicSlot(int x) => HiddenPublic(new RepeatExplicit(), x);
    public static int Through(int x) => Forward(new ThroughBridge(), x);
    public static int FamilyFallback(int x) => Read(new FamilyDefault(), x);
    public static int FamilyOverride(int x) => Read(new FamilyExplicit(), x);
    public static int FamilyRetained(int x) => Read(new FamilyChild(), x);
    public static int FamilyReplaced(int x) => Read(new FamilyNew(), x);
    public static int RelayFallback(int x) => Forward(new FamilyDefault(), x);
    public static int RelayOverride(int x) => Forward(new FamilyExplicit(), x);
    public static int RelayRetained(int x) => Forward(new FamilyChild(), x);
    public static int RelayReplaced(int x) => Forward(new FamilyNew(), x);
    public static int BoxDefault(int x) => Read(new DefaultValue(), x);
    public static int BoxDirect(int x) => Read(new ImplicitValue(), x);
    public static int BoxExplicit(int x) => Read(new ExplicitValue(), x);
    public static int BoxDerived(int x) => Read(new DerivedValue(), x);
    public static int CatchConflict(int x)
    {
        try { return Read(new Chosen(), x); }
        catch (System.Runtime.AmbiguousImplementationException) { return x + 120; }
        catch (System.EntryPointNotFoundException) { return x + 121; }
    }

    public static int Implicit(int x) => One(new Plain(), x);
    public static int Overridden(int x) => One(new Override(), x);
    public static int HiddenSlot(int x) => One(new Hidden(), x);
    public static int NewBinding(int x) => One(new Rebind(), x);
    public static int Explicit(int x) => One(new Both(), x);
    public static int Second(int x) => Other(new Both(), x);
    public static int Inherited(int x) => One(new Child(), x);
    public static int Rebound(int x) => One(new Reimplement(), x);
    public static int Unchanged(int x) => Other(new Reimplement(), x);
    public static int PublicSlot(int x) => Public(new Child(), x);
    public static int Diamond(int x) => Pair(new Leaf(), x);
    public static int Abstract(int x) => Class(new Leaf(), x);
    public static int BaseMethod(int x) => One(new ViaBase(), x);
    public static int InterfaceCast(int x) => Cast(new Both(), x);
    public static int NoInterface(int x) => Cast(new Plain(), x);
    public static int Null(int x)
    {
        try { return One(null, x); }
        catch (System.NullReferenceException) { return x + 12; }
    }
}
