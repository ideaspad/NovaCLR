// Standalone .NET 10.0.14 reference. Define VECTOR_ORACLE only for this
// probe so Routes.csproj keeps its own entry point. Run twice in separate
// processes, once with default intrinsics and once with DOTNET_EnableHWIntrinsic=0.
#if VECTOR_ORACLE
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Numerics;
using System.Runtime.InteropServices;

public static class VectorOracle
{
    // Fix the input layout across processes, including software mode.
    private const int Width = 8;

    private static (string Status, int Value) Measure(IEnumerable<int> source)
    {
        try { return ("ok", Enumerable.Sum(source)); }
        catch (OverflowException exception) { return ("overflow", exception.HResult); }
    }

    private static void Emit(string id, int[] values)
    {
        var arrayResult = Measure(values);
        var listResult = Measure(new List<int>(values));
        if (arrayResult != listResult)
            throw new InvalidOperationException($"Array/list mismatch for {id}: {arrayResult}, {listResult}");
        Console.WriteLine($"{id}\t{arrayResult.Status}\t{arrayResult.Value}\t{string.Join(',', values)}");
    }

    private static void Threshold(int length)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var (family, step, last) in new[] { ("Cancel", 1, Width + 1), ("Overflow", -1, Width) })
        {
            for (int i = 0; i < inputs.Length; ++i)
            {
                var values = new int[length];
                values[0] = inputs[i];
                values[1] = step;
                values[last] = -step;
                Emit($"{family}{length}_{i}", values);
            }
        }
    }

    private static void Blocks(int length, int step, string sign)
    {
        int boundary = step == 1 ? int.MaxValue : int.MinValue;
        // The first 4 vectors are mandatory. The subsequent loops test
        // index < length - stride (System.Linq 06000114, IL_0132/0193).
        // For lengths above 32 even a full last vector can be a scalar tail.
        int tail = Math.Max(4 * Width, (length - 1) / Width * Width);
        for (int block = 0; block < length / Width; ++block)
        {
            var values = new int[length];
            int start = block * Width;
            // The first vector adds to zero. Its overflow can only occur
            // during horizontal reduction. Each later vector overflows a
            // single lane. A scalar final block instead sees cancellation.
            if (block == 0)
            {
                values[0] = boundary;
                values[1] = step;
            }
            else
            {
                int lane = (block - 1) % Width;
                values[start - Width + lane] = boundary;
                values[start - Width + (lane + 1) % Width] = -step;
                values[start + lane] = step;
            }
            string family = start < tail ? "Block" : "Boundary";
            Emit($"{family}{sign}{length}_{block}", values);
        }
        if (tail == length) return;
        var onlyTail = new int[length];
        for (int i = tail; i < length; ++i)
            onlyTail[i] = step * (i - tail + 1);
        Emit($"TailOnly{sign}{length}", onlyTail);
        for (int i = tail; i < length; ++i)
        {
            var values = new int[length];
            values[tail - 1] = boundary;
            values[i] = step;
            Emit($"TailOverflow{sign}{length}_{i - tail}", values);
        }
    }

    private static void RandomInputs(int length)
    {
        var random = new Random(20261227 + length);
        for (int trial = 0; trial < 12; ++trial)
        {
            var values = new int[length];
            for (int i = 0; i < length; ++i)
                values[i] = trial < 6 ? random.Next(-1000000, 1000001) :
                    (int)random.NextInt64(int.MinValue, (long)int.MaxValue + 1);
            Emit($"Random{length}_{trial}", values);
        }
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        bool accelerated = Vector.IsHardwareAccelerated;
        Console.Error.WriteLine($"Runtime={Environment.Version} Accelerated={accelerated} Width={Vector<int>.Count}");
        Console.Error.WriteLine(typeof(Enumerable).Assembly.Location);
        Console.Error.WriteLine(typeof(int).Assembly.Location);
        if (!OperatingSystem.IsWindows() || RuntimeInformation.ProcessArchitecture != Architecture.X64 ||
            Environment.Version != new Version(10, 0, 14) ||
            (accelerated && (Vector<int>.Count != Width || !System.Runtime.Intrinsics.X86.Avx2.IsSupported)))
            throw new InvalidOperationException("Expected Windows x64 .NET 10.0.14, hardware width 8 or software");
        int[] lengths = [32, 33, 39, 40, 41, 56, 63, 64, 65, 96, 97, 129, 256];
        foreach (int length in lengths)
        {
            Threshold(length);
            Blocks(length, 1, "Positive");
            Blocks(length, -1, "Negative");
            RandomInputs(length);
        }
    }
}
#endif
