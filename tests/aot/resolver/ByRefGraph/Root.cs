using System;
using System.Globalization;
using System.Reflection;

public static class Root
{
    public static int Alias(int x, int y)
    {
        // 1. Distinct ref locals + argument address (ldarga on x/y).
        int a = x;
        int b = y;
        int r1 = Left.Side.AliasPass(ref a, ref b, x);
        // 2. Self-aliased ref call: same local passed twice (ref a, ref a)!
        int r2 = Right.Side.AliasPass(ref a, ref a, y);
        // 3. Direct cross-assembly ldsflda from Root into Left.SideState & Right.SideState
        //    (identical FieldDef tokens in distinct assemblies).
        int r3 = Left.Side.AliasPass(ref Left.SideState.LocalHits, ref Right.SideState.LocalHits, 2);
        return unchecked(r1 + r2 * 3 + r3 * 5 + a * 7 + b * 11 +
                         Left.SideState.LocalHits - Right.SideState.LocalHits);
    }

    public static int OutDiv(int x, int y)
    {
        int r1 = Left.Side.DivRemPass(x, y, out int q1, out int r1Rem);
        int r2 = Right.Side.DivRemPass(y, x, out int q2, out int r2Rem);
        return unchecked(r1 + r2 * 3 + q1 * 5 + r1Rem * 7 + q2 * 11 + r2Rem * 13);
    }

    public static int WideRef(int x, int y)
    {
        long acc = ((long)x << 16) ^ (uint)y;
        long delta = (long)y * 7L + 3L;
        float f32 = (float)x * 0.25f;
        double f64 = (double)y * 0.5 + 1.25;
        long w1 = Left.Side.WideFloatPass(ref acc, in delta, ref f32, ref f64);
        long w2 = Right.Side.WideFloatPass(ref Left.SideState.LocalAccum, in acc, ref f32, ref f64);
        long w3 = Left.Side.WideFloatPass(ref Right.SideState.LocalAccum, in delta, ref f32, ref f64);
        int fi = unchecked((int)(long)(f64 * 16.0) ^ (int)(long)(f32 * 16.0));
        long mix = unchecked(acc ^ w1 ^ (w2 >> 11) ^ (w3 >> 7));
        return unchecked((int)(mix ^ (mix >> 32)) + fi);
    }

    public static int NarrowRef(int x, int y)
    {
        sbyte sb = unchecked((sbyte)x);
        byte ub = unchecked((byte)y);
        short s16 = unchecked((short)(x * 13));
        ushort u16 = unchecked((ushort)(y * 19));
        char ch = unchecked((char)('A' + (x & 31)));
        bool fl = (y & 1) != 0;
        int r1 = Left.Side.NarrowPass(ref sb, ref ub, ref s16, ref u16, ref ch, ref fl, x);
        int r2 = Right.Side.NarrowPass(ref sb, ref ub, ref s16, ref u16, ref ch, ref fl, y);
        return unchecked(r1 + r2 * 3 + sb * 5 + ub * 7 + s16 * 11 + u16 * 13 + (int)ch * 17 + (fl ? 23 : -23));
    }

    public static int NativeRef(int x, int y)
    {
        nint acc = x;
        nint r1 = Left.Side.NativePass(ref acc, (nint)x, (nint)y, out nint p1);
        nint r2 = Right.Side.NativePass(ref acc, (nint)1, (nint)2, out nint p2);
        long combined = unchecked((long)acc ^ ((long)r1 << 3) ^ ((long)r2 << 5) ^ ((long)p1 << 7) ^ (long)p2);
        return unchecked((int)(combined ^ (combined >> 32)));
    }

    // Negative refusal roots for emit-time rejection checks.
    public static int BadEscapeRoot(int x, int y)
    {
        int v = x;
        ref int escaped = ref Left.Side.EscapeRef(ref v);
        return unchecked(escaped + Right.Side.DivRemPass(x, y, out _, out _));
    }

    public static int BadPointerRoot(int x, int y) =>
        unchecked(Left.Side.RawPointer(x) + Right.Side.DivRemPass(x, y, out _, out _));

    public static int BadObjRefRoot(int x, int y)
    {
        object? o = null;
        return unchecked(Left.Side.BadRefObject(ref o) + Right.Side.DivRemPass(x, y, out _, out _));
    }

    public static uint UnsignedRoot(int x, int y) => (uint)Alias(x, y);
    public static double FloatRoot(int x, int y) => (double)Alias(x, y);

    private static string RunStep(int which, int x, int y)
    {
        try
        {
            int val = which switch
            {
                0 => Alias(x, y),
                1 => OutDiv(x, y),
                2 => WideRef(x, y),
                3 => NarrowRef(x, y),
                _ => NativeRef(x, y),
            };
            return val.ToString(CultureInfo.InvariantCulture);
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
        // root_index: 0=Alias, 1=OutDiv, 2=WideRef, 3=NarrowRef, 4=NativeRef
        var steps = new (int Which, int X, int Y)[]
        {
            // Phase A: Aliasing (distinct, self-aliased ref a/ref a, cross-asm ldsflda) + overflow & recovery
            (0, 10, 3),
            (0, -7, 4),
            (0, 1500000000, 1000000000), // checked overflow inside AliasAdd on local ref before static mutation!
            (0, 5, -2),                  // clean recovery after overflow
            // Phase B: Multi-out DivRem + zero/MinValue/-1 guard + conditional ref local
            (1, 100, 7),
            (1, -55, 6),
            (1, 42, 0),             // den == 0 returns false cleanly (sets out=0)
            (1, 0, 19),             // second call den == 0
            (1, int.MinValue, -1),  // MinValue / -1 guarded cleanly
            (1, 13, 13),            // q == r boundary for conditional ref local
            // Phase C: ref/in/out wide (I8/U8) + float (R4/R8) + ldsflda static accumulation
            (2, 12, 5),
            (2, -9, 11),
            (2, 100, -3),
            (2, 0, 0),
            // Phase D: All 6 narrow ref types (sbyte/byte/short/ushort/char/bool) sign/zero wrap
            (3, 127, 255),
            (3, -128, 0),
            (3, 300, -400),
            (3, 32767, 65535),
            (3, -1, 1),
            // Phase E: Native nint ref/in/out + ldsflda TailState.NativeSlot (real 32/64-bit diffs!)
            (4, 100000, 30000),     // 3e9: succeeds on 64-bit, OverflowException on 32-bit!
            (4, 1000, 2000),        // accumulates on different NativeSlot state (64-bit vs 32-bit!)
            (4, 70000, 70000),      // 4.9e9: succeeds on 64-bit, OverflowException on 32-bit!
            (4, 500, -300),         // succeeds on both with divergent accumulated state!
            (4, -400, 250),
            // Phase F: Cross-root coherence after all mutations & faults
            (0, 8, -3),
            (2, 7, 9),
            (3, 42, 99),
        };

        for (int i = 0; i < steps.Length; i++)
        {
            var s = steps[i];
            Console.WriteLine($"STEP {i} {s.Which} {s.X} {s.Y} {RunStep(s.Which, s.X, s.Y)}");
        }
    }
}
