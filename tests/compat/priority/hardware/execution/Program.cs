using System;
using System.Linq;
using System.Reflection;
using System.Runtime.Intrinsics;
using System.Runtime.Intrinsics.Arm;
using System.Runtime.Intrinsics.X86;
using System.Runtime.Intrinsics.Wasm;

if (Environment.Version.ToString() != "10.0.14" ||
    Environment.GetEnvironmentVariable("DOTNET_EnableHWIntrinsic") != "0" ||
    Sse2.IsSupported || Bmi1.IsSupported || Popcnt.IsSupported ||
    X86Base.IsSupported || AdvSimd.IsSupported || PackedSimd.IsSupported) throw new InvalidOperationException();
foreach (var method in typeof(IsaExecutionCases).GetMethods(BindingFlags.Public | BindingFlags.Static)
                                     .OrderBy(m => m.Name, StringComparer.Ordinal))
{
    var probe = method.CreateDelegate<Func<int, int>>();
    var results = new[] { 0, 1, -1, int.MinValue, int.MaxValue }.Select(x => probe(x));
    Console.WriteLine($"IsaExecutionCases\t{method.Name}\t{string.Join("\t", results)}");
}

public static class IsaExecutionCases
{
    static int Advance(ref int x, int n) { x = x * 10 + n; return x; }

    public static int Order(int x)
    {
        try { Bmi1.AndNot((uint)Advance(ref x, 3), (uint)Advance(ref x, 7)); return -777; }
        catch (PlatformNotSupportedException) { return x; }
    }

    public static int ArgumentThrows(int x)
    {
        try { Popcnt.PopCount((uint)(17 / x)); return -778; }
        catch (DivideByZeroException) { return 8001; }
        catch (PlatformNotSupportedException) { return x ^ 8002; }
    }

    public static int CatchBase(int x)
    {
        try { X86Base.Pause(); return -779; }
        catch (NotSupportedException) { return x ^ 773; }
    }

    public static int Filter(int x)
    {
        try { Sse2.Add(default(Vector128<int>), default(Vector128<int>)); return -780; }
        catch (PlatformNotSupportedException) when (x < 0) { return 1701; }
        catch (PlatformNotSupportedException) { return 1702; }
    }

    static int CrossFrame(int x)
    {
        AdvSimd.Abs(default(Vector128<short>));
        return -781;
    }

    public static int Unwind(int x)
    {
        try
        {
            try { return CrossFrame(x); }
            finally { x += 101; }
        }
        catch (PlatformNotSupportedException) { return x ^ 37; }
    }

    public static int SlotCopy(int x)
    {
        Vector128<byte> a = default;
        Vector128<byte> b = a;
        a = default;
        try { PackedSimd.Add(b, a); return -782; }
        catch (PlatformNotSupportedException) { return ~x; }
    }

    public static int Guard(int x)
    {
        if (Sse2.IsSupported) Sse2.Add(default(Vector128<int>), default(Vector128<int>));
        return x ^ 30;
    }

    public static int HResult(int x)
    {
        try { X86Base.Pause(); return -783; }
        catch (PlatformNotSupportedException ex) { return ex.HResult ^ x; }
    }

    public static int Rethrow(int x)
    {
        try
        {
            try { Sse2.Add(default(Vector128<byte>), default(Vector128<byte>)); return -784; }
            catch (PlatformNotSupportedException) { x ^= 3; throw; }
        }
        catch (NotSupportedException) { return x ^ 16; }
    }
}
