public static class VolatileCases
{
    public static volatile int Cell;

    public static int Read(int unused) => Cell;

    public static int WriteAndRead(int value)
    {
        Cell = value;
        return Cell;
    }

    public static int Cycle(int delta)
    {
        int before = Cell;
        Cell = unchecked(before + delta);
        int between = Cell;
        Cell = unchecked(between * 3 + 1);
        return unchecked((before * 31 + between) * 31 + Cell);
    }

    public static int Fault(int divisor)
    {
        Cell = unchecked(Cell + 1);
        return Cell / divisor;
    }
}
