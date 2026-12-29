#if WIDE_GROUP
extern alias twin;
using Other = twin::Remote;
#endif
using System;
using System.Globalization;

public static class Local
{
    public static int Top(int value, int divisor) => Hop(value, divisor) - 17;

    public static int Hop(int value, int divisor) => Clip(unchecked((byte)value), divisor);
    public static sbyte Clip(byte value, int divisor) => unchecked((sbyte)Divide(value, divisor));
    public static int Divide(int value, int divisor) => value / divisor;

    public static int Pulse(int value, int count)
    {
        short sum = unchecked((short)value);
        for (int i = 0; i < (count & 7); ++i)
            sum = unchecked((short)(sum * 31 + int.PopCount(value)));
        return sum;
    }

    public static int Linked(int value, int extra) => Remote.Bump(value) + extra;
    public static int NarrowFirst(int value, int d) => Clip(unchecked((byte)value), d) + Remote.Bump(value);
    public static int LinkedFirst(int value, int d) => Remote.Bump(value) + Clip(unchecked((byte)value), d);

    public static int MixedLocals(int value, int count)
    {
        short sum = unchecked((short)value);
        for (int i = 0; i < (count & 7); ++i)
            sum = unchecked((short)(sum * 31 + Remote.Bump(value)));
        return sum;
    }

    public static int WideLinked(int x, int y) =>
        (int)(checked(unchecked(x < 0 ? (long)(uint)y : y) * ((long)Remote.Combine(x, y) << 8)) >> 32);

    public static long Scale(long value, int factor) => checked(value * factor);
    public static int WideInt(int x, int y) => (int)(Scale(((long)x << 32) | (uint)y, y) >> 32);
    public static int WidePair(int x, int y) =>
        (int)(Remote.Multiply(((long)x << 32) | (uint)y, ((long)y << 32) | (uint)x) >> 32);

    private static long Mix(long left, long right)
    {
        left = unchecked(left - right);
        for (int i = 0; i < 3; ++i)
            left = unchecked((left << 7) ^ (left >> 32) ^ right);
        return unchecked(left + Pulse((int)right, 3));
    }

    public static int WideChain(int x, int y)
    {
        long bits = ((long)y << 32) | (uint)x;
        bits ^= Mix(x < 0 ? (long)(uint)y : y, ((long)x << 32) | (uint)y);
        return unchecked((int)(bits ^ (bits >> 32)));
    }

    private static ulong Product(ulong left, ulong right) => checked(left * right);
    public static int WideUnsigned(int x, int y) =>
        (int)(Product(((ulong)(uint)x << 32) | (uint)y, (uint)y) >> 32);

    private static long Marker() => unchecked((long)0xfedcba9876543210UL);

    private static long Scramble(int amount, long bits, int y, long salt)
    {
        long value = bits ^ Marker();
        for (int i = 0; i < 3; ++i)
            value = unchecked((value << amount) ^ (value >> 29) ^ salt);
        return value ^ y;
    }

    private static int Fold(int amount, long bits, int y, long salt)
    {
        long result = Scramble(amount, bits, y, salt);
        return (int)(result ^ (result >> 32));
    }

    public static int WideFold(int x, int y) => Fold(y, ((long)x << 32) | (uint)y, x, (uint)x);
    private static ulong Positive(int value) => checked((ulong)value);
    public static int WidePositive(int x, int y) => (int)(Positive(x) >> (y & 31));

    public static int WideFirst(int x, int y) => (int)Scale(x, y) + Remote.Bump(y);
    public static int RemoteFirst(int x, int y) => Remote.Bump(y) + (int)Scale(x, y);

    public static int RemoteUnsigned(int x, int y) =>
        (int)(Remote.Multiply(((ulong)(uint)x << 32) | (uint)y, (uint)y) >> 32);
    public static int RemoteDivide(int x, int y) => (int)(Remote.Divide((long)x << 32, y) >> 32);
    public static int RemoteFold(int x, int y) =>
        Remote.Fold(y, ((long)x << 32) | (uint)y, x, ((ulong)(uint)y << 32) | (uint)x);
    public static int RemoteSeed(int x, int y) =>
        unchecked((int)((((long)x << 32) ^ Remote.Seed() ^ Remote.Multiply((long)x, y)) >> 32));
    public static int NeedsInitialization(int x, int y) => (int)Initialized.Echo((long)x + y);
    public static int Constructed(int x, int y) => (int)Generic<int>.Echo((long)x + y);

    public static int Tunnel(int x, int y)
    {
        long bits = Visit(((long)x << 32) | (uint)y, x, y);
        return unchecked((int)(bits ^ (bits >> 32)) + Plain(x, y));
    }

    public static long Visit(long bits, int x, int y)
    {
        for (int i = 0; i < 2; ++i)
            bits = unchecked((bits << 7) ^ ((long)Relay(x, y) << 32) ^ (uint)Bias((int)bits, i));
        return bits;
    }

    public static int Relay(int x, int y)
    {
        ulong bits = Tail(((ulong)(uint)y << 32) | (uint)x, x, y);
        return (int)(bits ^ (bits >> 32));
    }

    public static ulong Tail(ulong bits, int x, int y) =>
        unchecked((bits << 19) ^ (bits >> 11) ^ ((ulong)(uint)Ratio(x, y) << 33) ^ (uint)Ratio(x, y));
    public static int Ratio(int x, int y) => x / y;
    public static int Bias(int x, int y) => unchecked((x << 5) ^ (x >> 11) ^ y);
    public static int Plain(int x, int y) => unchecked(x - y);

    public static int RemoteCascade(int x, int y)
    {
        long bits = Remote.Seed() ^ (((long)x << 32) | (uint)y);
        int fold = Remote.Fold(y, bits, x, ((ulong)(uint)y << 32) | (uint)x);
        return fold ^ (int)(Remote.Reduce(bits, y) >> 23);
    }

    public static int NoInput() => (int)(Remote.Seed() >> 32);
    public static int Triple(int left, int bits, int divisor) =>
        (int)(Remote.Divide(((long)left << 32) | (uint)bits, divisor) >> 19);

#if WIDE_CHAIN
    public static int RunTail(int x, int y) => (int)(Remote.Through((long)x << 32, y) >> 32);
    public static int RunMiddle(int x, int y) => (int)(Remote.Layer((long)x << 32, y) >> 16);
    public static int RunReduce(int x, int y)
    {
        long bits = Remote.Seed() ^ (((long)x << 32) | (uint)y);
        long result = Remote.Salted(bits, y);
        return (int)(result ^ (result >> 32));
    }
    public static int RunPair(int x, int y)
    {
        ulong bits = Remote.Scale(((ulong)(uint)x << 32) | (uint)y, y);
        return (int)(Remote.Multiply((long)(bits >> 1), y) >> 32);
    }
    public static int RunChoice(int x, int y) => (int)(Remote.Pick((long)x << 32, y) >> 21);
    public static int BadLeaf(int x, int y) => (int)Remote.Blocked(x + y);
    public static int GenericLeaf(int x, int y) => (int)Remote.Constructed(x + y);
#endif

#if WIDE_GROUP
    // The same type name, signature and MethodDef ids occur in each DLL.
    public static int Couple(int x, int y)
    {
        long bits = Remote.Divide((long)x << 32, y) ^ Remote.Seed();
        long reduced = Other.Reduce(bits, y - 1);
        return (int)(reduced >> 17) ^ Remote.Fold(y, reduced, x, (ulong)Other.Seed());
    }

    public static int Reverse(int x, int y)
    {
        long bits = Other.Divide((long)x << 32, y) ^ Other.Seed();
        long reduced = Remote.Reduce(bits, y - 1);
        return (int)(reduced >> 17) ^ Other.Fold(y, reduced, x, (ulong)Remote.Seed());
    }

    public static int Product(int x, int y)
    {
        ulong bits = Remote.Multiply(((ulong)(uint)x << 32) | (uint)y, (uint)y);
        return (int)(Other.Multiply((long)(bits >> 1), y) >> 32);
    }

    public static int Choose(int x, int y) =>
        y < 0 ? (int)(Remote.Seed() >> 32) ^ x : (int)(Other.Seed() >> 32) ^ x;

    private static void GroupTokens()
    {
        const System.Reflection.BindingFlags flags = System.Reflection.BindingFlags.Static |
            System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic;
        foreach (Type type in new[] {typeof(Remote), typeof(Other)})
        foreach (var method in type.GetMethods(flags))
        {
            string name = method.Name == "Multiply" && method.ReturnType == typeof(ulong)
                ? "Unsigned" : method.Name;
            Console.WriteLine($"{type.Assembly.GetName().Name} {method.MetadataToken:X8} {name}");
        }
    }
#endif

    private static void Helper(string name, params Type[] parameters)
    {
        const System.Reflection.BindingFlags flags = System.Reflection.BindingFlags.Static |
            System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic;
        var method = typeof(Remote).GetMethod(name, flags, null, parameters, null)!;
        Console.WriteLine($"helper {method.MetadataToken:X8} {method.Name}");
    }

    private static string Result(Func<int, int, int> call, int x, int y)
    {
        try { return call(x, y).ToString(); }
        catch (OverflowException) { return "OverflowException"; }
        catch (DivideByZeroException) { return "DivideByZeroException"; }
    }

    public static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        bool callbacks = args.Length == 1 && args[0] == "--wide-callbacks";
        bool dispatch = args.Length == 1 && args[0] == "--dispatch";
        bool helpers = args.Length == 1 && args[0] == "--wide-helpers";
        bool bridge = helpers || (args.Length == 1 && args[0] == "--wide-bridge");
        string[] names = callbacks
            ? [nameof(Tunnel), nameof(Relay), nameof(Ratio), nameof(Bias), nameof(Plain), nameof(Visit), nameof(Tail)]
            : bridge
            ? [nameof(WidePair), nameof(RemoteUnsigned), nameof(RemoteDivide), nameof(RemoteFold), nameof(RemoteSeed)]
            : [nameof(Top), nameof(Clip), nameof(Pulse), nameof(WideInt), nameof(WideChain),
               nameof(WideUnsigned), nameof(WideFold), nameof(WidePositive)];
        if (helpers) names = [.. names, nameof(RemoteCascade)];
        if (dispatch) names = [nameof(NoInput), nameof(Triple)];
#if WIDE_CHAIN
        bool chain = args.Length == 1 && args[0] == "--wide-chain";
        if (chain)
        {
            foreach (var reference in typeof(Local).Assembly.GetReferencedAssemblies())
                if (reference.Name == "Twin") throw new InvalidOperationException("direct reference to leaf");
            names = [nameof(RunTail), nameof(RunMiddle), nameof(RunReduce), nameof(RunPair),
                     nameof(RunChoice), nameof(BadLeaf), nameof(GenericLeaf), nameof(NoInput)];
        }
#endif
#if WIDE_GROUP
        bool group = args.Length == 1 && args[0] == "--wide-group";
        if (group) names = [nameof(Couple), nameof(Reverse), nameof(Product), nameof(Choose), nameof(NoInput)];
#endif
        foreach (string name in names)
            Console.WriteLine($"token {typeof(Local).GetMethod(name)!.MetadataToken:X8} {name}");
#if WIDE_CHAIN
        if (chain) Remote.ChainTokens();
#endif
#if WIDE_GROUP
        if (group) GroupTokens();
#endif
        if (helpers)
        {
            Helper(nameof(Remote.Multiply), typeof(long), typeof(long));
            Helper(nameof(Remote.Multiply), typeof(ulong), typeof(ulong));
            Helper(nameof(Remote.Divide), typeof(long), typeof(int));
            Helper(nameof(Remote.Seed));
            Helper("Shift", typeof(long), typeof(int));
            Helper(nameof(Remote.Fold), typeof(int), typeof(long), typeof(int), typeof(ulong));
            Helper(nameof(Remote.Reduce), typeof(long), typeof(int));
            Helper(nameof(Remote.Bump), typeof(int));
        }
        foreach (int value in new[] { int.MinValue, -32769, -1, 0, 127, 128, 255, 256, 32768, int.MaxValue })
        foreach (int divisor in new[] { -1, 0, 1, 2, 7 })
        {
#if WIDE_CHAIN
            if (chain)
            {
                Console.WriteLine($"{value} {divisor} {Result(RunTail, value, divisor)} " +
                                  $"{Result(RunMiddle, value, divisor)} {Result(RunReduce, value, divisor)} " +
                                  $"{Result(RunPair, value, divisor)} {Result(RunChoice, value, divisor)}");
                continue;
            }
#endif
#if WIDE_GROUP
            if (group)
            {
                Console.WriteLine($"{value} {divisor} {Result(Couple, value, divisor)} " +
                                  $"{Result(Reverse, value, divisor)} {Result(Product, value, divisor)} " +
                                  $"{Choose(value, divisor)}");
                continue;
            }
#endif
            if (dispatch)
            {
                int bits = unchecked(value * 31 + divisor);
                string triple = Result((a, b) => Triple(a, bits, b), value, divisor);
                Console.WriteLine($"{value} {divisor} {bits} {NoInput()} {triple}");
                continue;
            }
            if (callbacks)
            {
                Console.WriteLine($"{value} {divisor} {Result(Tunnel, value, divisor)}");
                continue;
            }
            if (bridge)
            {
                Console.WriteLine($"{value} {divisor} {Result(WidePair, value, divisor)} " +
                                  $"{Result(RemoteUnsigned, value, divisor)} {Result(RemoteDivide, value, divisor)} " +
                                  $"{RemoteFold(value, divisor)} {RemoteSeed(value, divisor)}" +
                                  (helpers ? $" {Result(RemoteCascade, value, divisor)}" : ""));
                continue;
            }
            string top;
            try { top = Top(value, divisor).ToString(); }
            catch (DivideByZeroException) { top = "DivideByZeroException"; }
            Console.WriteLine($"{value} {divisor} {top} {Pulse(value, divisor)} {Linked(value, divisor)} " +
                              $"{Result(WideLinked, value, divisor)} {Result(WideInt, value, divisor)} " +
                              $"{Result(WidePair, value, divisor)} {Result(WideChain, value, divisor)} " +
                              $"{Result(WideUnsigned, value, divisor)} {WideFold(value, divisor)} " +
                              $"{Result(WidePositive, value, divisor)}");
        }
    }
}
