extern alias Twin;

using PropertyContracts;

namespace PropertyReceivers;

public class Ordinary : ICell, IRead
{
    public int Value { get; set; }
}

public class Split : ICell, IRead, IWrite
{
    public int Value { get; set; }

    int ICell.Value
    {
        get => Value + 17;
        set => Value = 3 * value;
    }

    int IRead.Value => Value + 41;
    int IWrite.Value { set => Value = 7 * value; }
}

public sealed class Index : IIndex
{
    public int Value { get; set; }

    int IIndex.this[int offset]
    {
        get => Value + offset;
        set => Value = value - offset;
    }

    int IIndex.this[string label]
    {
        get => Value ^ (label == null ? 31 : 47);
        set => Value = value * (label == null ? 7 : 11);
    }
}

public sealed class Box : IBox
{
    object IBox.Item { get; set; }
}

public class Parent : ICell
{
    public virtual int Value { get; set; }
}

public sealed class Child : Parent
{
    public override int Value
    {
        get => base.Value + 11;
        set => base.Value = 5 * value;
    }
}

public sealed class Hidden : Parent
{
    public new int Value { get; set; }
}

public sealed class Rebound : Parent, ICell
{
    public new int Value { get; set; }
}

public abstract class AbstractBase : ICell
{
    public abstract int Value { get; set; }
}

public sealed class ConcreteFromAbstract : AbstractBase
{
    private int stored;

    public override int Value
    {
        get => stored + 19;
        set => stored = value * 3;
    }
}

public class PlainBase
{
    public int Value { get; set; }
}

public sealed class Other : Twin::PropertyContracts.ICell
{
    public int Value { get; set; }
}

public class Readable : IRead
{
    public int Value { get; set; }
}

public interface ILocal
{
    int Value { get; set; }
}

// The declaration column of this MethodImpl is a MethodDef in Receivers.dll.
public sealed class Local : ILocal
{
    public int Value { get; set; }
    int ILocal.Value
    {
        get => Value ^ 61;
        set => Value = value + 9;
    }
}

// Default interface property receivers (same-assembly & cross-assembly).
public class DefaultRoot : IDefault
{
    public int Base { get; set; }
}

public class DefaultLeft : ILeft
{
    public int Base { get; set; }
}

public sealed class DefaultJoin : IJoin
{
    public int Base { get; set; }
}

public sealed class DefaultRestore : IRestore
{
    public int Base { get; set; }
}

public sealed class DefaultFilled : IFilled { }

public sealed class ChildRefined : DefaultRoot, ILeft { }

// Cross-assembly interface inheritance & default override in Receivers.dll.
public interface IRemoteSub : IDefault
{
    int IDefault.Value
    {
        get => Base + 60;
        set => Base = value * 9;
    }
}

public sealed class RemoteSubImpl : IRemoteSub
{
    public int Base { get; set; }
}

// Unreferenced by Cases.dll: tests default override discovery for interfaces
// absent from the caller's TypeRef table.
public interface IRemoteHidden : IDefault
{
    int IDefault.Value
    {
        get => Base + 64;
        set => Base = value * 6;
    }
}

public sealed class RemoteHiddenImpl : IRemoteHidden
{
    public int Base { get; set; }
}

// Class overrides winning over diamond ambiguity and reabstraction.
public sealed class ImplicitOverDefault : ILeft, IRight
{
    public int Base { get; set; }
    public int Value
    {
        get => Base + 80;
        set => Base = value + 8;
    }
}

public sealed class ExplicitOverDefault : ILeft, IRight
{
    public int Base { get; set; }
    int IDefault.Value
    {
        get => Base + 90;
        set => Base = value + 9;
    }
}

public sealed class ReabstractFixed : IReabstract
{
    public int Base { get; set; }
    public int Value
    {
        get => Base + 75;
        set => Base = value + 5;
    }
}

// Base class explicit mapping vs repeated interface / hidden virtual slot.
public class MappedBase : ILeft
{
    public int Base { get; set; }

    int IDefault.Value
    {
        get => Base + 130;
        set => Base = value * 13;
    }

    public virtual int Value
    {
        get => Base + 131;
        set => Base = value * 17;
    }
}

public sealed class RepeatDiamond : MappedBase, IRight { }

public sealed class OverrideDiamond : MappedBase, IRight
{
    public override int Value
    {
        get => Base + 132;
        set => Base = value * 19;
    }
}

public class HiddenBase : MappedBase
{
    public new virtual int Value
    {
        get => Base + 161;
        set => Base = value * 23;
    }
}

public sealed class RepeatHidden : HiddenBase, IDefault { }

// Protected class slot must not hijack an interface default slot.
public class FamilyBase
{
    protected virtual int Value
    {
        get => 141;
        set { }
    }
}

public sealed class FamilyDefault : FamilyBase, ILeft
{
    public int Base { get; set; }
}

// Cross-image twin interfaces: Contracts::ILeft + Twin::IRight do NOT conflict.
public sealed class TwinNoConflict : ILeft, Twin::PropertyContracts.IRight
{
    public int Base { get; set; }
    private int twinBase;

    int Twin::PropertyContracts.IDefault.Base
    {
        get => twinBase;
        set => twinBase = value;
    }
}

// Runtime conflict receivers (compiled against non-conflicting Contracts.dll,
// executed against RUNTIME_CONFLICT Contracts.dll).
public sealed class Ambiguous : ILeft, IRight
{
    public int Base { get; set; }
}

public sealed class InheritedAmbiguous : DefaultLeft, IRight { }

public sealed class Reabstracted : IReabstract
{
    public int Base { get; set; }
}

public sealed class AmbiguousReabstract : IReabstract, IRight
{
    public int Base { get; set; }
}
