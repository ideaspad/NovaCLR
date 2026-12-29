using System;
using System.Reflection;
using System.Runtime.CompilerServices;

public static class Root
{
    public static int Route(int x, int y) =>
        x > y ? Left.Side.Map(x, y, x < 0) : Right.Side.Map(x, y, x < 0);

    public static int Wide(int x, int y)
    {
        ulong bits = ((ulong)(uint)x << 32) | (uint)y;
        return x < y ? Left.Side.Mix(bits, y == 4) : Right.Side.Mix(bits, y == 4);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Local(int x, int y)
    {
        short seed = x > y ? Left.Side.Map(x, y, x < 0) : Right.Side.Map(x, y, x < 0);
        char total = unchecked((char)(x + seed * 17));
        for (int i = 1; i <= 2; ++i)
        {
            seed = unchecked((short)(seed - i - y));
            total = unchecked((char)(total + seed));
        }
        int value = seed + (y == 4 ? 0 : total);
        return checked((short)value);
    }

    public static int Guard(int x, int y)
    {
        if (y == 0 && x >= 0)
            return -1;
        return x < y ? Left.Side.Ratio(x, y) : Right.Side.Ratio(x, y);
    }

    public static int Choose(int x, int y)
    {
        ulong bits = ((ulong)(uint)x << 16) | (uint)y;
        return x < y ? Left.Side.Width(bits) : Right.Side.Width(bits);
    }

    public static uint Unsigned(int x, int y) => unchecked((uint)Left.Side.Map(x, y, true));
    public static short ShortRoot(int x, int y) => Left.Side.Map(x, y, true);
    public static char CharRoot(int x, int y) => Left.Side.Width((ulong)(uint)x);
    public static int BadFloat(int x, int y) => (int)Left.Side.Real(x) + Right.Side.Map(x, y, false);
    public static int BadDouble(int x, int y) => (int)Left.Side.WideReal(x, y) + Right.Side.Map(x, y, true);
    public static int BadFloatLocal(int x, int y)
    {
        float value = x;
        return (int)value + Left.Side.Map(x, y, true) + Right.Side.Map(x, y, false);
    }
    public static bool Hidden(int x, int y) => Left.Side.Map(x, y, true) < Right.Side.Map(x, y, false);
    public static int BadByte(int x, int y) => Left.Side.Byte((byte)x) + Right.Side.Map(y, x, false);
    public static int BadWide(int x, int y) => (int)Left.Side.Small((ushort)x, y) + Right.Side.Map(y, x, true);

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
            if (pc < 0 || il[pc + 1] != 0x2a || il[pc] is not (0x5b or 0x83 or 0x87 or 0x8b or 0xb5 or 0xb6))
                throw new InvalidOperationException($"Unexpected fault site {site} {Convert.ToHexString(il)}", error);
            return FormattableString.Invariant(
                $"{error.GetType().Name}@{site.Module.Assembly.GetName().Name}@{site.MetadataToken}@{pc}@{il[pc]}");
        }
    }

    private static MethodBase FailureSite(Exception error)
    {
        // The runtime can raise the exception in an internal throw helper.
        // Read the innermost frame that belongs to the managed input graph.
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
        foreach (int x in new[] { 17, -1, 0, 32767, -32768, 65535, int.MinValue })
        foreach (int y in new[] { 32768, 0, 32767, -1, 65535, 4, 65536, 128, 1 })
            Console.WriteLine($"{x} {y} {Result(Route, x, y)} {Result(Wide, x, y)} " +
                              $"{Result(Local, x, y)} {Result(Guard, x, y)} {Result(Choose, x, y)}");
        return 0;
    }
}
