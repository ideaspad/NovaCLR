public interface IChannel<T> { int Choose(T x); }

public class PairBase : IChannel<int>, IChannel<uint>
{
    int IChannel<int>.Choose(int x) => x + 301;
    int IChannel<uint>.Choose(uint x) => (int)x + 302;
    public virtual int Choose(int x) => x + 303;
    public virtual int Choose(uint x) => (int)x + 304;
}

public sealed class PairRepeat : PairBase, IChannel<uint>, IChannel<int> { }

public sealed class PairSigned : PairBase, IChannel<int>
{
    public override int Choose(int x) => x + 305;
    public override int Choose(uint x) => (int)x + 306;
}

public sealed class PairUnsigned : PairBase, IChannel<uint>
{
    public override int Choose(int x) => x + 307;
    public override int Choose(uint x) => (int)x + 308;
}

public sealed class PairExplicit : PairBase, IChannel<uint>, IChannel<int>
{
    int IChannel<uint>.Choose(uint x) => (int)x + 309;
    int IChannel<int>.Choose(int x) => x + 310;
    public override int Choose(int x) => x + 311;
}

// An unused derived interface must not block mapping unrelated receivers.
// SignedOnly implements the closed slot through a local interface chain.
public interface IUnusedChannel : IChannel<uint> { }
public interface ISignedChannel : IChannel<int> { }
public interface ITransitChannel : ISignedChannel { }
public sealed class SignedOnly : ITransitChannel
{
    public int Choose(int x) => x + 312;
}

// Neither the parameter nor the result uses the distinguishing type argument.
public interface ITaggedChannel<T> { int Choose(int x); }

public sealed class TaggedPair : ITaggedChannel<uint>, ITaggedChannel<int>
{
    int ITaggedChannel<uint>.Choose(int x) => x - 19;
    int ITaggedChannel<int>.Choose(int x) => x + 29;
    public int Choose(int x) => x + 41;
}

public static class RebindSites
{
    public static int TaggedSigned(ITaggedChannel<int> value, int x) => value.Choose(x);
    public static int TaggedUnsigned(ITaggedChannel<uint> value, int x) => value.Choose(x);
    public static int Signed(IChannel<int> value, int x) => value.Choose(x);
    public static int Unsigned(IChannel<uint> value, uint x) => value.Choose(x);
}

// The signed slot is rebound to an abstract override. The unsigned slot
// remains on PairBase's explicit body until ScopedAxis repeats its contract.
public abstract class ReboundAxis : PairBase, IChannel<int>
{
    public abstract override int Choose(int x);
    public override int Choose(uint x) => (int)x + 321;
}

public class AxisBody : ReboundAxis
{
    public override int Choose(int x) => x + 322;
}

public class ScopedAxis : AxisBody, IChannel<uint>
{
    protected new virtual int Choose(int x) => x + 323;
    public override int Choose(uint x) => (int)x + 324;
}

public class ScopedOverride : ScopedAxis
{
    protected override int Choose(int x) => x + 325;
    public override int Choose(uint x) => (int)x + 326;
}

// A fresh public slot rebinds only the signed contract. A subsequent
// override must leave the unsigned explicit implementation untouched.
public class NewAxis : ScopedOverride, ITransitChannel, IChannel<uint>
{
    public new virtual int Choose(int x) => x + 327;
    int IChannel<uint>.Choose(uint x) => (int)x + 328;
}

public sealed class AxisLeaf : NewAxis
{
    public override int Choose(int x) => x + 329;
    public override int Choose(uint x) => (int)x + 330;
}

// Its only concrete child also implements the signed contract. That
// cannot authorize a signed call through the unsigned abstract type.
public abstract class UnsignedRoot : IChannel<uint>
{
    public abstract int Choose(uint x);
}

public sealed class BothChannels : UnsignedRoot, IChannel<int>
{
    public override int Choose(uint x) => (int)x + 331;
    int IChannel<int>.Choose(int x) => x + 332;
}
