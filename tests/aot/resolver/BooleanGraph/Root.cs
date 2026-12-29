using System;
using System.Reflection;

public static class Root
{
    public static int Route(int x, int y) =>
        (Left.Side.Check(x, y) ? 17 : 31) + (Right.Side.Check(x, y) ? 71 : -13);

    public static int Wide(int x, int y)
    {
        long bits = ((long)x << 32) | (uint)y;
        return (Left.Side.Match(bits, y) ? 4 : -3) ^ (Right.Side.Match(~bits, y) ? 7 : 11);
    }

    public static int Local(int x, int y) => Left.Side.Measure(x, y) ^ Right.Side.Measure(y, x);

    public static int Guard(int x, int y)
    {
        if ((y == 0 && x >= 0) || (y != 0 && Left.Side.Check(x, y)))
            return -1;
        return Right.Side.Ratio(x, y) ? 23 : 29;
    }

    public static int Choose(int x, int y)
    {
        bool active = x < y;
        for (int i = 0; i < 2; ++i)
            active = !active ^ ((x & (1 << i)) != 0);
        switch ((x + y) & 3)
        {
            case 0: return active && Left.Side.Ratio(x, y) ? 11 : 12;
            case 1: return active || Right.Side.Check(x, y) ? 21 : 22;
            case 2: return Left.Side.Ratio(x, y) == Right.Side.Ratio(x, y) ? 31 : 32;
            default: return active ? Left.Side.Measure(x, y) : Right.Side.Measure(x, y);
        }
    }

    public static bool Hidden(int x, int y) => Left.Side.Check(x, y) && Right.Side.Check(x, y);
    public static int BadByte(int x, int y) => Left.Side.ByteTest((byte)x, y) ? 1 : Right.Side.Measure(x, y);
    public static int BadWide(int x, int y) => Left.Side.ByteWide((byte)x, y) ? 2 : Right.Side.Measure(x, y);
    public static int BadChar(int x, int y) => Left.Side.Character(x) + Right.Side.Measure(x, y);
    public static int BadLocal(int x, int y)
    {
        short value = (short)x;
        for (int i = 0; i < 3; ++i)
            value = unchecked((short)(value * 3 + y));
        return value + Left.Side.Measure(x, y) + Right.Side.Measure(x, y);
    }

    private static string Result(Func<int, int, int> method, int x, int y)
    {
        try
        {
            return method(x, y).ToString(System.Globalization.CultureInfo.InvariantCulture);
        }
        catch (DivideByZeroException)
        {
            return "DivideByZeroException";
        }
        catch (OverflowException)
        {
            return "OverflowException";
        }
    }

    public static void Main()
    {
        // Assert the DLLs really require the two dependency hops.
        foreach (string name in new[] { "Root", "Left", "Right", "Common", "Tail" })
        {
            Assembly image = Assembly.Load(name);
            foreach (var reference in image.GetReferencedAssemblies())
            {
                if ((name == "Root" && reference.Name is "Common" or "Tail") ||
                    ((name == "Left" || name == "Right") && reference.Name == "Tail"))
                    throw new InvalidOperationException();
            }
            var type = image.GetType(name is "Left" or "Right" ? name + ".Side" : name, true);
            foreach (var method in type.GetMethods(BindingFlags.DeclaredOnly | BindingFlags.Public |
                                                   BindingFlags.NonPublic | BindingFlags.Static))
                Console.WriteLine($"{name} {method.MetadataToken:X8} {method.Name}");
        }
        foreach (int x in new[] { 17, -31, 0, 1, int.MinValue, int.MaxValue, 123456789 })
        foreach (int y in new[] { 3, 0, 1, -1, 2, 4, -3, int.MinValue, int.MaxValue })
            Console.WriteLine($"{x} {y} {Result(Route, x, y)} {Result(Wide, x, y)} " +
                              $"{Result(Local, x, y)} {Result(Guard, x, y)} {Result(Choose, x, y)}");
    }
}
