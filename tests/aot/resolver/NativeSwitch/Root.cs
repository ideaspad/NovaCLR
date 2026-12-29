using System;
using System.Reflection;

public static class Root
{
    public static int Route(int x, int y)
    {
        // Equal low words, different switch targets when the high word is nonzero.
        nuint key = ((nuint)(uint)x << 32) | (uint)y;
        // Widen before the fold. A native shift by 32 on a 32-bit
        // target shifts by zero, which would erase the entire result.
        ulong value = x < y ? Left.Side.Map(key, x, y < 0) : Right.Side.Map(key, x, y < 0);
        return (int)(value ^ (value >> 32));
    }

    public static int Wide(int x, int y)
    {
        long bits = ((long)x << 32) | (uint)y;
        nint chosen = ((nint)y) switch
        {
            0 or 3 => Left.Side.Mix(y, bits, x < 0),
            1 => Right.Side.Mix(y, ~bits, x >= 0),
            2 => Left.Side.Mix(x, ~bits, false),
            4 => Right.Side.Mix(x, bits, true),
            _ => Left.Side.Mix(y, bits, x > y)
        };
        long value = chosen;
        return (int)(value ^ (value >> 32));
    }

    public static int Local(int x, int y)
    {
        nint start = x < y ? x : (nint)(uint)x;
        nint key = -start;
        long bits = ((long)y << 32) | (uint)x;
        nint value = key < 0 ? Right.Side.Mix(key, bits, true) : Left.Side.Mix(key, bits, false);
        return (int)(value + (value >> 31));
    }

    public static int Guard(int x, int y)
    {
        if (y == 0 && x >= 0)
            return -1;
        return (int)((x < y ? Left.Side.Ratio(x, y) : Right.Side.Ratio(x, y)) >> 1);
    }

    public static int Choose(int x, int y)
    {
        nuint key = (uint)x;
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

    public static nuint Unsigned(int x, int y) => Left.Side.Ratio(x, y) ^ Right.Side.Ratio(x, y);
    public static bool Hidden(int x, int y) => Left.Side.Ratio(x, y) < Right.Side.Ratio(x, y);
    public static int BadByte(int x, int y) => (int)(Left.Side.Byte((byte)x) ^ Right.Side.Ratio(x, y));
    public static int BadWide(int x, int y) => (int)(Left.Side.Small((ushort)x, y) ^ (long)Right.Side.Ratio(x, y));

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

    public static int Main(string[] args)
    {
        int width = args.Length == 0 ? 8 : args.Length == 1 && args[0] == "--reference32" ? 4 : 0;
        if (IntPtr.Size != width)
        {
            Console.Error.WriteLine("Unexpected native integer width for the reference host.");
            return 1;
        }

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
        return 0;
    }
}
