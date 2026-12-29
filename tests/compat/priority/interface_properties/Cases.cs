extern alias Twin;

using System;
using System.Runtime;
using PropertyContracts;
using PropertyReceivers;
using TwinCell = Twin::PropertyContracts.ICell;
using TwinDefault = Twin::PropertyContracts.IDefault;

public sealed class Forwarding : Readable, ICell { }

public sealed class Own : ICell
{
    private int data;

    int ICell.Value
    {
        get => data + 27;
        set => data = value * 13;
    }
}

public sealed class Derived : Parent
{
    public override int Value
    {
        get => base.Value - 5;
        set => base.Value = value * 19;
    }
}

public sealed class CallerAbstractChild : AbstractBase
{
    private int stored;

    public override int Value
    {
        get => stored - 7;
        set => stored = value * 11;
    }
}

public sealed class ViaPlain : PlainBase, ICell { }

public interface ICallerLocal
{
    int Tag { get; }
}

public sealed class LocalAndImported : ICallerLocal, ICell
{
    public int Value { get; set; }
    public int Tag => Value ^ 53;
}

public interface ICallerSub : IDefault
{
    int IDefault.Value
    {
        get => Base + 65;
        set => Base = value * 12;
    }
}

public sealed class CallerSubImpl : ICallerSub
{
    public int Base { get; set; }
}

public sealed class CallerDefault : ILeft
{
    public int Base { get; set; }
}

public static class PropertyCases
{
    private static ICell AsCell(IIndex index) => index;
    private static int Read(IRead source) => source.Value;
    private static IDefault WidenRemote(IRemoteSub sub) => sub;
    private static IDefault WidenCaller(ICallerSub sub) => sub;

    public static int Implicit(int x)
    {
        ICell cell = new Ordinary();
        cell.Value = x;
        return ((IRead)cell).Value ^ 17;
    }

    public static int Explicit(int x)
    {
        var split = new Split();
        ICell cell = split;
        cell.Value = x;
        var before = cell.Value;
        ((IWrite)split).Value = x + 5;
        return before + ((IRead)split).Value + split.Value;
    }

    public static int ReadOnly(int x)
    {
        var source = new Readable { Value = x };
        return Read(source) + 19;
    }

    public static int Indexers(int x)
    {
        IIndex index = new PropertyReceivers.Index();
        index[3] = x;
        var first = index["abc"];
        index[(string)null] = x + 2;
        return first ^ index[5] ^ AsCell(index).Value;
    }

    public static int Reference(int x)
    {
        IBox box = new Box();
        box.Item = new Ordinary { Value = x };
        GC.Collect();
        var cell = (ICell)box.Item;
        box.Item = null;
        GC.Collect();
        return box.Item == null ? cell.Value + 23 : -101;
    }

    public static int Override(int x)
    {
        ICell cell = new Child();
        cell.Value = x;
        return cell.Value;
    }

    public static int HiddenSlot(int x)
    {
        var item = new Hidden();
        ((ICell)item).Value = x + 3;
        return item.Value + 11 * ((ICell)item).Value;
    }

    public static int Remap(int x)
    {
        var item = new Rebound();
        ((ICell)item).Value = x + 3;
        return item.Value + 11 * ((ICell)item).Value;
    }

    public static int AbstractImpl(int x)
    {
        ICell a = new ConcreteFromAbstract();
        ICell b = new CallerAbstractChild();
        a.Value = x;
        b.Value = x + 2;
        return a.Value ^ b.Value;
    }

    public static int LocalContract(int x)
    {
        var item = new Local();
        ((ILocal)item).Value = x;
        return 7 * item.Value + ((ILocal)item).Value;
    }

    public static int Forward(int x)
    {
        var item = new Forwarding();
        ((ICell)item).Value = x;
        var plain = new ViaPlain();
        ((ICell)plain).Value = x + 4;
        var mixed = new LocalAndImported();
        ((ICell)mixed).Value = x + 6;
        return item.Value + ((ICell)item).Value + plain.Value + ((ICallerLocal)mixed).Tag;
    }

    public static int CallerBody(int x)
    {
        ICell cell = new Own();
        cell.Value = x;
        return cell.Value;
    }

    public static int CallerOverride(int x)
    {
        ICell cell = new Derived();
        cell.Value = x;
        return cell.Value;
    }

    public static int DefaultHierarchy(int x)
    {
        IDefault root = new DefaultRoot();
        root.Value = x;
        int a = root.Value + root.Computed;
        root[3] = x + 1;
        a ^= root[4];

        IDefault left = new DefaultLeft();
        left.Value = x;
        int b = left.Value + left.Computed;
        left[3] = x + 1;
        b ^= left[4];

        IDefault joined = new DefaultJoin();
        joined.Value = x;
        int c = joined.Value + joined.Computed;

        IDefault restored = new DefaultRestore();
        restored.Value = x;
        int d = restored.Value + restored.Computed;

        IDefault refined = new ChildRefined();
        refined.Value = x;
        int e = refined.Value;

        IAbstractSlot filled = new DefaultFilled();
        return (a ^ b) + (c ^ d) + e + filled.Tag;
    }

    public static int CrossAssemblyDefault(int x)
    {
        IRemoteSub remoteSub = new RemoteSubImpl();
        IDefault remote = WidenRemote(remoteSub);
        remote.Value = x;
        int a = remote.Value + remote.Computed;

        IDefault hidden = new RemoteHiddenImpl();
        hidden.Value = x;
        int b = hidden.Value + hidden.Computed;

        ICallerSub callerSub = new CallerSubImpl();
        IDefault localSub = WidenCaller(callerSub);
        localSub.Value = x;
        int c = localSub.Value + localSub.Computed;

        IDefault callerDef = new CallerDefault();
        callerDef.Value = x;
        int d = callerDef.Value + callerDef.Computed;

        return (a ^ b) + (c ^ d);
    }

    public static int ClassBeatsDefault(int x)
    {
        IDefault imp = new ImplicitOverDefault();
        imp.Value = x;
        int a = imp.Value + imp.Computed;

        IDefault exp = new ExplicitOverDefault();
        exp.Value = x;
        int b = exp.Value + exp.Computed;

        IDefault fixedReab = new ReabstractFixed();
        fixedReab.Value = x;
        int c = fixedReab.Value + fixedReab.Computed;

        IDefault rep = new RepeatDiamond();
        rep.Value = x;
        int d = rep.Value;

        IDefault ovr = new OverrideDiamond();
        ovr.Value = x;
        int e = ovr.Value;

        IDefault hid = new RepeatHidden();
        hid.Value = x;
        int f = hid.Value;

        IDefault fam = new FamilyDefault();
        fam.Value = x;
        int g = fam.Value;

        return a + b + c + (d ^ e) + (f ^ g);
    }

    public static int AmbiguityReject(int x)
    {
        int flags = 0;
        IDefault amb = new Ambiguous();
        try { _ = amb.Value; return -201; }
        catch (AmbiguousImplementationException) { flags |= 1; }

        try { amb.Value = x; return -202; }
        catch (AmbiguousImplementationException) { flags |= 2; }

        try { _ = amb.Computed; return -203; }
        catch (AmbiguousImplementationException) { flags |= 4; }

        IDefault inh = new InheritedAmbiguous();
        try { _ = inh.Value; return -204; }
        catch (AmbiguousImplementationException) { flags |= 8; }

        IDefault mixed = new AmbiguousReabstract();
        try { _ = mixed.Value; return -205; }
        catch (AmbiguousImplementationException) { flags |= 16; }

        // Same interface still dispatches cleanly on a valid receiver after faults.
        IDefault ok = new DefaultJoin();
        ok.Value = x;
        return ok.Value ^ (flags * 17);
    }

    public static int ReabstractionReject(int x)
    {
        int flags = 0;
        IDefault reab = new Reabstracted();
        try { _ = reab.Value; return -211; }
        catch (EntryPointNotFoundException) { flags |= 1; }

        try { reab.Value = x; return -212; }
        catch (EntryPointNotFoundException) { flags |= 2; }

        try { _ = reab.Computed; return -213; }
        catch (EntryPointNotFoundException) { flags |= 4; }

        // Restored and class-implemented receivers still execute cleanly.
        IDefault ok = new DefaultRestore();
        ok.Value = x;
        return ok.Value ^ (flags * 29);
    }

    public static int TwinIdentity(int x)
    {
        object item = new Other();
        if (item is ICell || item is not TwinCell real) return -103;
        real.Value = x;
        int first;
        try
        {
            return ((ICell)item).Value;
        }
        catch (InvalidCastException)
        {
            first = real.Value ^ 73;
        }

        // Cross-assembly diamond with Twin::IRight does NOT conflict with Contracts::ILeft.
        var dual = new TwinNoConflict();
        IDefault left = dual;
        left.Value = x;
        TwinDefault right = dual;
        right.Value = x + 3;
        return first ^ left.Value ^ right.Value;
    }

    public static int Null(int x)
    {
        ICell cell = null;
        try
        {
            cell.Value = x;
            return -107;
        }
        catch (NullReferenceException)
        {
            cell = new Ordinary();
            cell.Value = x + 13;
            return cell.Value;
        }
    }

    public static int Control(int x)
    {
        return x ^ 31;
    }

    private static void Row(string name, Func<int, int> test)
    {
        Console.Write("PropertyCases\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + test(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Row(nameof(Implicit), Implicit);
        Row(nameof(Explicit), Explicit);
        Row(nameof(ReadOnly), ReadOnly);
        Row(nameof(Indexers), Indexers);
        Row(nameof(Reference), Reference);
        Row(nameof(Override), Override);
        Row(nameof(HiddenSlot), HiddenSlot);
        Row(nameof(Remap), Remap);
        Row(nameof(AbstractImpl), AbstractImpl);
        Row(nameof(LocalContract), LocalContract);
        Row(nameof(Forward), Forward);
        Row(nameof(CallerBody), CallerBody);
        Row(nameof(CallerOverride), CallerOverride);
        Row(nameof(DefaultHierarchy), DefaultHierarchy);
        Row(nameof(CrossAssemblyDefault), CrossAssemblyDefault);
        Row(nameof(ClassBeatsDefault), ClassBeatsDefault);
        Row(nameof(AmbiguityReject), AmbiguityReject);
        Row(nameof(ReabstractionReject), ReabstractionReject);
        Row(nameof(TwinIdentity), TwinIdentity);
        Row(nameof(Null), Null);
        Row(nameof(Control), Control);
    }
}
