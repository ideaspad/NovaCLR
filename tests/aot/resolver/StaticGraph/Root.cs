using System;
using System.Globalization;
using System.Reflection;
using System.Runtime.CompilerServices;

public static class RootState
{
    public static readonly int Seed;
    public static int LocalHits;
    public static int InitCount;

    static RootState()
    {
        InitCount = unchecked(InitCount + 1);
        Seed = 41;
        LocalHits = 2;
    }
}

public static class Root
{
    public static int Order(int x, int y)
    {
        RootState.LocalHits = unchecked(RootState.LocalHits + 1);
        int left = Left.Side.ReadOrder(x);
        int right = Right.Side.ReadOrder(y);
        return unchecked(left + right * 3 + RootState.Seed + RootState.InitCount * 10000 + RootState.LocalHits);
    }

    public static int Share(int x, int y)
    {
        // Direct cross-assembly ldsfld/stsfld from Root into Left.Side and Right.Side
        // (same FieldDef tokens in two distinct assemblies).
        Left.Side.Hits = unchecked(Left.Side.Hits + x);
        Right.Side.Hits = unchecked(Right.Side.Hits + y);
        Left.Side.Accum = unchecked(Left.Side.Accum + (long)x * 17L);
        Right.Side.Accum = unchecked(Right.Side.Accum - (long)y * 19L);

        int s1 = Left.Side.Step(x, y);
        int s2 = Right.Side.Step(y, x);
        long w1 = Left.Side.WideStep((long)x << 16, y);
        long w2 = Right.Side.WideStep((long)y << 16, x);
        double f1 = Left.Side.FloatStep((double)x * 0.5, (float)y);
        double f2 = Right.Side.FloatStep((double)y * 0.5, (float)x);
        int fi = unchecked((int)(long)(f1 * 16.0) ^ (int)(long)(f2 * 16.0));
        return unchecked((s1 ^ (s2 * 3)) + (int)(w1 ^ (w2 >> 17)) + fi +
                         Left.Side.Hits * 7 - Right.Side.Hits * 5);
    }

    public static int Lazy(int x, int y)
    {
        int left = Left.Side.ReadLazy(x, y);
        int right = Right.Side.ReadLazy(x, y);
        return unchecked(left + right * 5);
    }

    public static int Fail(int x, int y)
    {
        if (x == 0)
            return unchecked(Left.Side.ReadBrokenSummary() * 1000 + Right.Side.ReadBrokenSummary() + y);
        if (x == 1)
            return Left.Side.TriggerBroken(y);
        if (x == 2)
            return Right.Side.TriggerBroken(y);
        if (x == 3)
            return Left.Side.TriggerOuterBroken(y);
        return Right.Side.TriggerOuterBroken(y);
    }

    public static int Cross(int x, int y)
    {
        RootState.LocalHits = unchecked(RootState.LocalHits + 2);
        nint a = Left.Side.NativeStep((nint)x, (nint)y);
        nint b = Right.Side.NativeStep((nint)1, (nint)2);
        long combined = unchecked((long)a ^ ((long)b << 3));
        return unchecked((int)(combined ^ (combined >> 32)) + RootState.LocalHits +
                         Left.Side.Hits - Right.Side.Hits);
    }

    // Negative refusal roots for emit-time rejection checks.
    public static int BadRefRoot(int x, int y) => Left.Side.ReadBadRef() + Right.Side.Step(x, y);
    public static int BadTlsRoot(int x, int y) => Left.Side.ReadBadTls() + Right.Side.Step(x, y);
    public static int BadGenericRoot(int x, int y) => Left.Side.ReadBadGeneric() + Right.Side.Step(x, y);
    public static uint UnsignedRoot(int x, int y) => (uint)Order(x, y);
    public static double FloatRoot(int x, int y) => (double)Order(x, y);

    private static string RunStep(int which, int x, int y)
    {
        try
        {
            int val = which switch
            {
                0 => Order(x, y),
                1 => Share(x, y),
                2 => Lazy(x, y),
                3 => Fail(x, y),
                _ => Cross(x, y),
            };
            return val.ToString(CultureInfo.InvariantCulture);
        }
        catch (TypeInitializationException ex)
        {
            Exception inner = ex;
            while (inner.InnerException != null) inner = inner.InnerException;
            return $"TypeInit@{ex.TypeName}@{inner.GetType().Name}";
        }
        catch (OverflowException)
        {
            return "OverflowException";
        }
        catch (DivideByZeroException)
        {
            return "DivideByZeroException";
        }
    }

    private static void EmitTokens(string owner, Assembly image)
    {
        var flags = BindingFlags.DeclaredOnly | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static;
        // Emit <Module>..cctor if present (token 0x06000001 with null DeclaringType).
        try
        {
            var firstMethod = image.ManifestModule.ResolveMethod(0x06000001);
            if (firstMethod != null && firstMethod.DeclaringType == null && firstMethod.Name == ".cctor")
            {
                Console.WriteLine($"{owner} {firstMethod.MetadataToken:X8} <Module>..cctor");
            }
        }
        catch (ArgumentOutOfRangeException)
        {
        }
        foreach (var type in image.GetTypes())
        {
            if (type.IsGenericTypeDefinition) continue;
            if (type.TypeInitializer != null)
                Console.WriteLine($"{owner} {type.TypeInitializer.MetadataToken:X8} {type.FullName}..cctor");
            foreach (var method in type.GetMethods(flags))
                Console.WriteLine($"{owner} {method.MetadataToken:X8} {type.FullName}.{method.Name}");
        }
    }

    public static void Main(string[] args)
    {
        bool ref32 = args.Length == 1 && args[0] == "--reference32";
        if (!ref32)
        {
            foreach (string name in new[] { "Root", "Left", "Right", "Common", "Tail" })
            {
                Assembly image = Assembly.Load(name);
                foreach (var reference in image.GetReferencedAssemblies())
                {
                    if ((name == "Root" && reference.Name is "Common" or "Tail") ||
                        ((name == "Left" || name == "Right") && reference.Name == "Tail"))
                        throw new InvalidOperationException();
                }
                EmitTokens(name, image);
            }
        }

        // Ordered stateful scenario script executed in ONE fresh runtime context.
        // Columns: root_index x y result
        // root_index: 0=Order, 1=Share, 2=Lazy, 3=Fail, 4=Cross
        var steps = new (int Which, int X, int Y)[]
        {
            // Phase A: BeforeFieldInit deferral before any lazy field access, then ordered init + once-only proof
            (2, 0, 0),
            (0, 0, 0),
            (0, 5, 7),
            // Phase B: Cross-image mutable static state sharing across int/long/float/double/bool/short/byte
            (1, 10, 3),
            (1, -7, 4),
            (1, 21, -5),
            (0, 9, 11),
            // Phase C: Lazy BeforeFieldInit first field trigger + lazy failure caching + post-failure skip
            (2, 5, 0),
            (2, 9, 0),
            (2, 0, 1),
            (2, 0, 2),
            (2, 0, 0),
            // Phase D: Direct & nested .cctor failure propagation, independent per-image caching & recovery
            (3, 0, 0),
            (3, 1, 0),
            (3, 2, 0),
            (3, 0, 1),
            (3, 3, 0),
            (3, 3, 5),
            (3, 4, 0),
            (3, 4, 6),
            (3, 0, 2),
            // Phase E: Target-width nint static field (32-bit overflow vs 64-bit success) + final coherence
            (4, 100000, 30000),
            (4, 1000, 2000),
            (4, 70000, 70000),
            (4, 500, -300),
            (1, 13, 2),
            (0, 1, 2),
        };

        for (int i = 0; i < steps.Length; i++)
        {
            var s = steps[i];
            Console.WriteLine($"STEP {i} {s.Which} {s.X} {s.Y} {RunStep(s.Which, s.X, s.Y)}");
        }
    }
}
