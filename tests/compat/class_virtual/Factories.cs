public class Item { public int Value; }
public class Special : Item, IDetail { }
public class Precise : Special { }

public class Factory : IFactory
{
    public virtual Item Make(int x) => new Item { Value = x + 1 };
    public virtual Item Make(uint x) => new Item { Value = (int)x + 101 };
}

public class First : Factory
{
    public override Item Make(int x) => new Item { Value = x + 2 };
}

public class Narrow : First
{
    public override Special Make(int x) => new Special { Value = x + 3 };
}

public class Repeat : Narrow
{
    public override Special Make(int x) => new Special { Value = x + 4 };
}

public class Again : Repeat
{
    public override Precise Make(int x) => new Precise { Value = x + 5 };
}

public sealed class Leaf : Again
{
    public sealed override Precise Make(int x) => new Precise { Value = x + 6 };
}

public class Hidden : Repeat
{
    public new virtual Special Make(int x) => new Special { Value = x + 7 };
}

public sealed class HiddenLeaf : Hidden
{
    public override Special Make(int x) => new Special { Value = x + 8 };
}

public abstract class Reopen : Narrow
{
    public abstract override Special Make(int x);
}

public sealed class Recovered : Reopen
{
    public override Special Make(int x) => new Special { Value = x + 9 };
}

public interface IFactory { Item Make(int x); }

public class Gap : First { }
public class Across : Gap
{
    public override Special Make(int x) => new Special { Value = x + 10 };
}
public sealed class AcrossLeaf : Across
{
    public override Special Make(int x) => new Special { Value = x + 11 };
}
public class Explicit : Repeat, IFactory
{
    Item IFactory.Make(int x) => new Item { Value = x + 12 };
}
public sealed class ExplicitLeaf : Explicit
{
    public override Special Make(int x) => new Special { Value = x + 13 };
}

// Rejoin the original interface signature without changing Factory's
// older virtual slot, then narrow the newly bound slot independently.
public class Rebind : Repeat, IFactory
{
    public new virtual Item Make(int x) => new Item { Value = x + 14 };
}
public class RebindChild : Rebind
{
    public override Item Make(int x) => new Item { Value = x + 15 };
}
public sealed class RebindNarrow : RebindChild
{
    public override Special Make(int x) => new Special { Value = x + 16 };
}

public interface IProduct { }
public interface IDetail : IProduct { }

// Each step narrows the result through a different reference conversion.
// The uint overload uses a separate return shape and never participates.
public class Wide
{
    public virtual object Create(int x) => new Item { Value = x + 21 };
    public virtual object Create(uint x) => "base";
}
public class Contract : Wide
{
    public override IProduct Create(int x) => new Special { Value = x + 22 };
    public override string Create(uint x) => "other";
}
public class Detail : Contract
{
    public override IDetail Create(int x) => new Special { Value = x + 23 };
}
public class GapDetail : Detail { }
public class Concrete : GapDetail
{
    public override Special Create(int x) => new Special { Value = x + 24 };
}
public sealed class ConcreteLeaf : Concrete
{
    public override Precise Create(int x) => new Precise { Value = x + 25 };
}

public static class FactoryCases
{
    private static int Root(Factory value, int x) => value.Make(x).Value;
    private static int Middle(Narrow value, int x) => value.Make(x).Value;
    private static int New(Hidden value, int x) => value.Make(x).Value;
    private static int Deep(Again value, int x) => value.Make(x).Value;

    public static int Base(int x) => Root(new First(), x);
    public static int Covariant(int x) => Root(new Narrow(), x);
    public static int Inherited(int x) => Root(new Repeat(), x);
    public static int Twice(int x) => Root(new Again(), x);
    public static int Override(int x)
    {
        var value = new Leaf();
        return Root(value, x) + 3 * Middle(value, x) + 7 * Deep(value, x);
    }
    public static int Fork(int x)
    {
        var value = new HiddenLeaf();
        return Root(value, x) + 3 * Middle(value, x) + 7 * New(value, x);
    }
    public static int Reabstract(int x) => Root(new Recovered(), x);
    public static int Overload(int x) => ((Factory)new Leaf()).Make((uint)x).Value;

    private static int ViaInterface(IFactory value, int x) => value.Make(x).Value;
    public static int InterfaceChain(int x) => ViaInterface(new Leaf(), x);
    public static int InterfaceHidden(int x) => ViaInterface(new HiddenLeaf(), x);
    public static int InterfaceRecovery(int x) => ViaInterface(new Recovered(), x);
    public static int AcrossGap(int x) => Root(new AcrossLeaf(), x) + 3 * ViaInterface(new AcrossLeaf(), x);
    public static int ExplicitBinding(int x) =>
        Root(new ExplicitLeaf(), x) + 3 * ViaInterface(new ExplicitLeaf(), x);

    private static int Rebound(Rebind value, int x) =>
        Root(value, x) + 3 * ViaInterface(value, x) + 7 * value.Make(x).Value;
    public static int ReboundOverride(int x) => Rebound(new RebindChild(), x);
    public static int ReboundCovariant(int x) => Rebound(new RebindNarrow(), x);

    private static int ObjectSlot(Wide value, int x) => ((Item)value.Create(x)).Value;
    private static int ContractSlot(Contract value, int x) => ((Item)value.Create(x)).Value;
    private static int DetailSlot(Detail value, int x) => ((Item)value.Create(x)).Value;

    public static int ObjectResult(int x) => ObjectSlot(new ConcreteLeaf(), x);
    public static int InterfaceResult(int x) => ContractSlot(new ConcreteLeaf(), x);
    public static int SubinterfaceResult(int x) => DetailSlot(new ConcreteLeaf(), x);
    public static int Intermediate(int x) =>
        ObjectSlot(new Contract(), x) + 3 * ContractSlot(new GapDetail(), x) + 7 * DetailSlot(new Concrete(), x);
}
