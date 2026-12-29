using System;
using System.Reflection;

public static class Root
{
    public static int Plain(int x, int y) => unchecked(Left.Side.Step(x, y) + Right.Side.Step(y, x));

    public static int Mixed(int x, int y) =>
        Left.Side.Step(x, y) ^ (int)(Right.Side.Twist(((long)x << 32) | (uint)y, y) >> 17);

    public static int First(int x, int y) =>
        Left.Side.Enter(x, y) ^ (int)(Right.Side.Pass(((long)x << 32) | (uint)y, y) >> 19);

    public static int Second(int x, int y) =>
        Right.Side.Enter(x, y) ^ Left.Side.Enter(unchecked(x + 13), y - 1);

    public static int Last(int x, int y) =>
        checked(x + 2) ^ ((int)Left.Side.Pass(((long)x << 32) | (uint)y, y) ^ Right.Side.Enter(x, y)) + Left.Side.Step(x, y);

    public static int BadInit(int x, int y) => Left.Side.Initialized(x) + Right.Side.Step(y, x);
    public static int BadGeneric(int x, int y) => Left.Side.Generic(x) + Right.Side.Step(y, x);
    public static int BadNarrow(int x, int y) => Left.Side.Narrow((byte)x) + Right.Side.Step(y, x);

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
            Console.WriteLine($"{x} {y} {Result(Plain, x, y)} {Result(Mixed, x, y)} " +
                              $"{Result(First, x, y)} {Result(Second, x, y)} {Result(Last, x, y)}");
    }
}
