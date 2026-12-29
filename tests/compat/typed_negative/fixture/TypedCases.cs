public sealed class Cell
{
    public int Value;
    public static long Wide;
    public static readonly long Constant;
    public readonly int Locked;
    public static readonly int Shared;
    public int Adjusted { get; set => field = value + 1; }
    public void Reset() => Value = 0;
}

public sealed class Other
{
    public int Value;
}

public static class TypedCases
{
    private static ref long WideSlot(long arg) => ref Cell.Wide;
    public static int Wide(int x) => (int)(WideSlot(x) = x);

    public static int Property(int x) => new Cell { Adjusted = x }.Adjusted;
    public static int Build(int x) => new Cell { Value = x }.Value;

    public static int Choose(int x) =>
        (x == 0 ? new Cell { Value = 7 } : new Cell { Value = 9 }).Value;

    private static ref int FieldRef(Cell cell, int x) => ref cell.Value;

    public static int Address(int x)
    {
        var cell = new Cell();
        FieldRef(cell, x) = x + 1;
        return cell.Value;
    }

    public static int ArrayRead(int x) => new int[1] { x }[0];

    private static int Divide(int x) => 12 / (x + 1);

    public static int Rethrow(int x)
    {
        try { return Divide(x); }
        catch (System.DivideByZeroException) { throw; }
    }

    public static int Cleanup(int x)
    {
        int result = 0;
        try { result = x + 1; }
        finally { result += 9; }
        return result;
    }
}
