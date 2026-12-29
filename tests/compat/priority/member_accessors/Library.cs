namespace Distant;

public class Origin
{
    public int Cell;

    public int this[int i]
    {
        get => Cell + 7 * i;
        set => Cell = value - 7 * i;
    }

    public int Plain
    {
        get => Cell + 11;
        set => Cell = value - 11;
    }

    public int Pair(int left, int right) => Cell + left * 13 + right;
    public int ReadOnly => Cell;
    public int Fault => 17 / Cell;
    public int Restricted
    {
        get => Cell + 2;
        private set => Cell = value + 3;
    }
}

public class Branch : Origin
{
#if SECOND
    private const int Scale = 37;
#else
    private const int Scale = 17;
#endif
    public new int this[int i]
    {
        get => (Cell ^ Scale) + Scale * i;
        set => Cell = (value - Scale * i) ^ Scale;
    }

    public int Grid
    {
        get => Cell * Scale;
        set => Cell = value + Scale;
    }
}

public class Plane
{
    public int Cell;

    [System.Runtime.CompilerServices.IndexerName("Tile")]
    public int this[int row, int column]
    {
        get => Cell + 7 * row + 13 * column;
        set => Cell = value + row - 3 * column;
    }
}

public class Gauge
{
    public int Cell;
    public virtual int Level
    {
        get => Cell + 7;
        set => Cell = value - 13;
    }

    public virtual int this[int index]
    {
        get => Cell + index;
        set => Cell = value - index;
    }
}

public class Shift : Gauge
{
#if SECOND
    private const int Factor = 31;
#else
    private const int Factor = 11;
#endif
    public override int Level
    {
        get => Cell * Factor + 3;
        set => Cell = value + Factor;
    }

    public override int this[int index]
    {
        get => Cell + Factor * index;
        set => Cell = value - (Factor + 1) * index;
    }
}

public class Masked : Shift
{
    public new virtual int Level
    {
        get => Cell + 77;
        set => Cell = value + 91;
    }
}

public sealed class SealedGauge : Masked
{
    public sealed override int Level
    {
        get => Cell + 137;
        set => Cell = value - 111;
    }
}

public abstract class AbstractGauge
{
    public int Cell;
    public abstract int this[int index] { get; set; }
}

public sealed class RealGauge : AbstractGauge
{
    public override int this[int index]
    {
        get => Cell + 71 * index;
        set => Cell = value * 3 + index;
    }
}
