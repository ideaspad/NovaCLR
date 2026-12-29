using System;
using System.Reflection;

public static class Root
{
    public static int Route(int x, int y)
    {
        uint key = (uint)y;
        uint value = (uint)x < key ? Left.Side.Map(key, x, y < 0) : Right.Side.Map(key, x, y < 0);
        return (int)(value ^ (value >> 16));
    }

    public static int Wide(int x, int y)
    {
        long bits = ((long)x << 32) | (uint)y;
        long value;
        switch ((uint)y)
        {
            case 0:
            case 3: value = Left.Side.Mix((uint)y, bits, x < 0); break;
            case 1: value = Right.Side.Mix((uint)y, ~bits, x >= 0); break;
            case 2: value = Left.Side.Mix((uint)x, ~bits, false); break;
            case 4: value = Right.Side.Mix((uint)x, bits, true); break;
            default: value = Left.Side.Mix((uint)y, bits, x > y); break;
        }
        return (int)(value ^ (value >> 32));
    }

    public static int Local(int x, int y)
    {
        long bits = ((long)y << 32) | (uint)x;
        uint key = bits < 0 ? Left.Side.Map((uint)x, y, true) : Right.Side.Map((uint)y, x, false);
        long value = (ulong)bits < key ? Right.Side.Mix(key, bits, true) : Left.Side.Mix(key, bits, false);
        return (int)(value + (value >> 31));
    }

    public static int Guard(int x, int y)
    {
        if (y == 0 && x >= 0)
            return -1;
        uint result = x < y ? Left.Side.Ratio(x, y) : Right.Side.Ratio(x, y);
        return (int)(result >> 1);
    }

    public static int Choose(int x, int y)
    {
        uint key = (uint)x;
        bool flip = x < y;
        for (int i = 0; i < 2; ++i)
        {
            if (key > (uint)y)
                key = Left.Side.Map(key, y, flip);
            else
                key = Right.Side.Map((uint)y, (int)key, flip);
            flip = key < 0x80000000u;
        }
        return flip ? (int)key : ~(int)key;
    }

    public static uint Unsigned(int x, int y) => Left.Side.Ratio(x, y) ^ Right.Side.Ratio(x, y);
    public static bool Hidden(int x, int y) => Left.Side.Ratio(x, y) < Right.Side.Ratio(x, y);
    public static int BadByte(int x, int y) => (int)(Left.Side.Byte((byte)x) ^ Right.Side.Ratio(x, y));
    public static int BadWide(int x, int y) => (int)(Left.Side.Small((ushort)x, y) ^ Right.Side.Ratio(x, y));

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
