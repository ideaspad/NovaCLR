extern alias left;
extern alias right;

using Gauge = left::Distant.Gauge;
using Shift = left::Distant.Shift;
using Masked = left::Distant.Masked;
using SealedGauge = left::Distant.SealedGauge;
using AbstractGauge = left::Distant.AbstractGauge;
using RealGauge = left::Distant.RealGauge;

public class GaugeView<T> : Gauge { }
public class PeerView<T> : right::Distant.Gauge { }

public class LocalGauge : Shift
{
    public override int Level
    {
        get => Cell - 49;
        set => Cell = value * 5;
    }

    public override int this[int index]
    {
        get => Cell + 53 * index;
        set => Cell = (value + index) ^ 17;
    }
}

public sealed class LocalFinal : LocalGauge
{
    public sealed override int Level
    {
        get => Cell + 83;
        set => Cell = value * 7;
    }
}

public sealed class LocalReal : AbstractGauge
{
    public override int this[int index]
    {
        get => Cell + 37 * index;
        set => Cell = value ^ index;
    }
}

public static partial class MemberAccessors
{
    public static int VirtualBase(int n)
    {
        var obj = new Gauge();
        var info = typeof(GaugeView<int>).GetProperty("Level");
        info.SetValue(obj, n + 5);
        return (int)info.GetValue(obj) ^ obj.Cell;
    }

    public static int VirtualRemote(int n)
    {
        var obj = new Shift();
        var info = typeof(GaugeView<string>).GetProperty("Level");
        info.SetValue(obj, n - 9);
        return (int)info.GetValue(obj) + obj.Cell;
    }

    public static int VirtualLocal(int n)
    {
        var obj = new LocalGauge();
        var info = typeof(GaugeView<int>).GetProperty("Item");
        info.SetValue(obj, n, new object[] { 3 });
        return (int)info.GetValue(obj, new object[] { n + 5 }) - obj.Cell;
    }

    public static int VirtualMixed(int n)
    {
        var obj = new Shift();
        var local = new LocalGauge();
        var item = typeof(Gauge).GetProperty("Item");
        item.SetValue(obj, n, new object[] { 4 });
        item.SetValue(local, n + 3, new object[] { -3 });
        return (int)item.GetValue(obj, new object[] { -1 }) +
               (int)item.GetValue(local, new object[] { n });
    }

    public static int VirtualLocalFinal(int n)
    {
        var obj = new LocalFinal();
        var mid = typeof(LocalGauge).GetProperty("Level");
        mid.SetValue(obj, n + 3);
        return (int)mid.GetValue(obj) ^ obj.Cell;
    }

    public static int VirtualHidden(int n)
    {
        var obj = new SealedGauge();
        var original = typeof(Gauge).GetProperty("Level");
        var hidden = typeof(Masked).GetProperty("Level");
        original.SetValue(obj, n);
        int first = (int)hidden.GetValue(obj);
        hidden.SetValue(obj, n + 7);
        return first + (int)original.GetValue(obj) - obj.Cell;
    }

    public static int VirtualTwin(int n)
    {
        var obj = new Shift();
        var peer = new right::Distant.Shift();
        var a = typeof(GaugeView<int>).GetProperty("Level");
        var b = typeof(PeerView<int>).GetProperty("Level");
        a.SetValue(obj, n);
        b.SetValue(peer, n + 1);
        return (int)a.GetValue(obj) * 3 - (int)b.GetValue(peer);
    }

    public static int AbstractRemote(int n)
    {
        var obj = new RealGauge();
        var item = typeof(AbstractGauge).GetProperty("Item");
        item.SetValue(obj, n, new object[] { -2 });
        return (int)item.GetValue(obj, new object[] { 4 }) - obj.Cell * 2;
    }

    public static int AbstractLocal(int n)
    {
        var obj = new LocalReal();
        var item = typeof(AbstractGauge).GetProperty("Item");
        item.SetValue(obj, n + 2, new object[] { n });
        return (int)item.GetValue(obj, new object[] { 13 }) + obj.Cell;
    }
}

public static partial class AccessorRejections
{
    public static int WrongVirtualTarget(int n) =>
        (int)typeof(Shift).GetProperty("Level").GetValue(new Gauge());

    public static int WrongAbstractTarget(int n) =>
        (int)typeof(AbstractGauge).GetProperty("Item").GetValue(new LocalGauge(), new object[] { n });
}
