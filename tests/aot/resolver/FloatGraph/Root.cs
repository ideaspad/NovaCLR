using System;
using System.Reflection;
using System.Runtime.CompilerServices;

public static class Root
{
    public static int Route(int x, int y) =>
        x > y ? Left.Side.SingleOp(x, y) : Right.Side.SingleOp(x, y);

    public static int Wide(int x, int y)
    {
        double d = (x < 0 && y != 256) ? (double)x : (double)(uint)x;
        long r = x < y ? Left.Side.DoubleOp(d, (float)y) : Right.Side.DoubleOp(d, (float)y);
        return unchecked((int)(r ^ (r >> 32)));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Local(int x, int y)
    {
        float f = (float)(x > y ? Left.Side.SingleOp(x, y) : Right.Side.SingleOp(x, y));
        double acc = (double)f * 1.5 + (double)y * 0.25;
        for (int i = 1; i <= 2; ++i)
        {
            f = f + (float)i * 0.5f;
            acc = acc + (double)f;
        }
        if (y == 65536)
        {
            double edge = x < 0 ? 3.4028235677973366e+38 : 3.4028234663852886e+38;
            float narrowed = (float)edge;
            return narrowed == (1.0f / 0.0f) ? 30001 : 30002;
        }
        return checked((short)acc);
    }

    public static int Guard(int x, int y)
    {
        if (y == 0 && x >= 0)
            return -1;
        double a = (x == -2048) ? (0.0 / 0.0) : (x == 0 && y < 0) ? -0.0 : (double)x * 0.5;
        float b = (y == -65536) ? (0.0f / 0.0f) : (y == 1 && x == 0) ? -0.0f : (float)y;
        return unchecked((int)(x < y ? Left.Side.Compare(a, b) : Right.Side.Compare(a, b)));
    }

    public static int Choose(int x, int y)
    {
        double a = (double)(uint)x * (double)(uint)(y < 0 ? -y : y);
        if (y == 0)
            a = (x == 0) ? -0.1 : (double)x * -2.0;
        return x < y ? Left.Side.NativeCast(a) : Right.Side.NativeCast(a);
    }

    public static uint Unsigned(int x, int y) => unchecked((uint)Left.Side.SingleOp(x, y));
    public static float FloatRoot(int x, int y) => (float)Left.Side.SingleOp(x, y);
    public static double DoubleRoot(int x, int y) => (double)Left.Side.DoubleOp((double)x, (float)y);
    public static bool Hidden(int x, int y) => Left.Side.SingleOp(x, y) < Right.Side.SingleOp(x, y);
    public static int BadObject(int x, int y) => Left.Side.Obj(null) + Right.Side.SingleOp(x, y);

    private static string Result(Func<int, int, int> method, int x, int y)
    {
        try
        {
            return method(x, y).ToString(System.Globalization.CultureInfo.InvariantCulture);
        }
        catch (ArithmeticException error) when (error is DivideByZeroException or OverflowException)
        {
            // All faulting methods have exactly one throwing operation,
            // immediately before ret. NoInlining preserves the owning frame.
            MethodBase site = FailureSite(error);
            byte[] il = site.GetMethodBody().GetILAsByteArray();
            int pc = il.Length - 2;
            if (pc < 0 || il[pc + 1] != 0x2a || il[pc] is not (0x87 or 0xb5 or 0xb7 or 0xb8 or 0xb9 or 0xd5))
                throw new InvalidOperationException($"Unexpected fault site {site} {Convert.ToHexString(il)}", error);
            return FormattableString.Invariant(
                $"{error.GetType().Name}@{site.Module.Assembly.GetName().Name}@{site.MetadataToken}@{pc}@{il[pc]}");
        }
    }

    private static MethodBase FailureSite(Exception error)
    {
        foreach (var frame in new System.Diagnostics.StackTrace(error, false).GetFrames())
        {
            var method = frame.GetMethod();
            if (method?.Module.Assembly.GetName().Name is "Root" or "Left" or "Right" or "Common" or "Tail")
                return method;
        }
        throw new InvalidOperationException("No fixture frame on the managed exception stack.", error);
    }

    public static int Main(string[] args)
    {
        int width = args.Length == 0 ? 8 : args.Length == 1 && args[0] == "--reference32" ? 4 : 0;
        if (IntPtr.Size != width)
        {
            Console.Error.WriteLine("Unexpected native integer width for the reference host.");
            return 1;
        }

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
        foreach (int x in new[] { 17, -1, 0, 255, 16777216, -2048, int.MinValue })
        foreach (int y in new[] { 0, 1, -1, 2, 128, 4, 256, 65536, -65536 })
            Console.WriteLine($"{x} {y} {Result(Route, x, y)} {Result(Wide, x, y)} " +
                              $"{Result(Local, x, y)} {Result(Guard, x, y)} {Result(Choose, x, y)}");
        return 0;
    }
}
