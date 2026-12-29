using System;
using System.Runtime.CompilerServices;

internal sealed class HelperPayload
{
    public int Number;
    public HelperPayload() => Number = 77;
}

internal sealed class HelperInitializer
{
    static HelperInitializer() => RuntimeHelperCases.Initializations++;
}

// These flags genuinely differ between an interpreter and a JIT runtime.
// Keep their raw values outside the identical-output differential corpus.
internal static class HelperPlatform
{
    public static int Dynamic(int x) => (RuntimeFeature.IsDynamicCodeSupported ? 1 : 0)
        | (RuntimeFeature.IsDynamicCodeCompiled ? 2 : 0);
}

public static class RuntimeHelperCases
{
    public static int HashIdentity(int x)
    {
        var value = new HelperPayload();
        object alias = value;
        int before = RuntimeHelpers.GetHashCode(value);
        value.Number = x;
        GC.Collect();
        if (before != RuntimeHelpers.GetHashCode(alias)) return -1;
        if (RuntimeHelpers.GetHashCode(null) != 0) return -2;
        return value.Number ^ 119;
    }

    public static int Equal(int x)
    {
        object a = x, b = x, c = ~x;
        int mask = RuntimeHelpers.Equals(a, b) ? 1 : 0;
        if (!RuntimeHelpers.Equals(a, c)) mask |= 2;
        if (RuntimeHelpers.Equals(null, null)) mask |= 4;
        object left = new string('a', 3);
        object right = new string('a', 3);
        if (!RuntimeHelpers.Equals(left, right) && RuntimeHelpers.Equals(left, left)) mask |= 8;
        return x ^ mask;
    }

    public static int ObjectValue(int x)
    {
        object box = x;
        var value = new HelperPayload();
        if (!ReferenceEquals(box, RuntimeHelpers.GetObjectValue(box))) return -1;
        if (!ReferenceEquals(value, RuntimeHelpers.GetObjectValue(value))) return -2;
        if (RuntimeHelpers.GetObjectValue(null) != null) return -3;
        return (int)RuntimeHelpers.GetObjectValue(box) ^ value.Number;
    }

    public static int Integers(int x)
    {
        int[] data = [3, 5, 7, 11, 13, 17, 19, 23];
        data[2] = x;
        var part = RuntimeHelpers.GetSubArray(data, 1..^2);
        var copy = data[..];
        var empty = data[^0..];
        if (copy == data || empty != Array.Empty<int>()) return -1;
        data[2] = 0;
        return unchecked(part[1] + 3 * copy[2] + 5 * part.Length + 7 * part[4]);
    }

    public static int References(int x)
    {
        object[] objects = new object[4];
        string[] strings = new string[4];
        objects[1] = new object();
        objects[2] = x;
        strings[2] = x < 0 ? "left" : "right";
        var refs = RuntimeHelpers.GetSubArray(objects, 1..3);
        var text = RuntimeHelpers.GetSubArray(strings, ^3..^1);
        strings[2] = null;
        if (refs[0] != objects[1] || text[0] != null) return -1;
        objects[2] = null;
        GC.Collect();
        return unchecked((int)refs[1] + text[1].Length);
    }

    public static int Bounds(int x)
    {
        int mask = 0;
        int[] data = new int[3];
        try { _ = RuntimeHelpers.GetSubArray<int>(null, ..); }
        catch (ArgumentNullException) { mask |= 1; }
        try { _ = data[2..1]; }
        catch (ArgumentOutOfRangeException) { mask |= 2; }
        try { _ = data[^4..]; }
        catch (ArgumentOutOfRangeException) { mask |= 4; }
        try { _ = data[..4]; }
        catch (ArgumentOutOfRangeException) { mask |= 8; }
        return x ^ mask;
    }

    public static int ReferenceTraits(int x)
    {
        int mask = RuntimeHelpers.IsReferenceOrContainsReferences<int>() ? 1 : 0;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<string>()) mask |= 2;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<object>()) mask |= 4;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<bool>()) mask |= 8;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<nint>()) mask |= 16;
        if (RuntimeHelpers.IsReferenceOrContainsReferences<double>()) mask |= 32;
        return x ^ mask;
    }

    public static int Features(int x)
    {
        if (RuntimeFeature.IsDynamicCodeCompiled != RuntimeFeature.IsSupported("IsDynamicCodeCompiled")) return -1;
        if (RuntimeFeature.IsDynamicCodeSupported != RuntimeFeature.IsSupported("IsDynamicCodeSupported")) return -2;
        if (RuntimeFeature.IsSupported(null) || RuntimeFeature.IsSupported("isDynamicCodeSupported")) return -3;
        return x ^ 17;
    }

    private static int calls;
    private static void Tick() => calls++;

#pragma warning disable SYSLIB0004, CS0618
    public static int Prepare(int x)
    {
        calls = x;
        var action = new Action(Tick);
        RuntimeHelpers.PrepareDelegate(action);
        RuntimeHelpers.PrepareContractedDelegate(action);
        if (calls != x) return -1;
        action();
        return calls;
    }

    public static int StackAndLayout(int x)
    {
        RuntimeHelpers.EnsureSufficientExecutionStack();
        RuntimeHelpers.PrepareConstrainedRegions();
        RuntimeHelpers.PrepareConstrainedRegionsNoOP();
        RuntimeHelpers.ProbeForSufficientStack();
        RuntimeHelpers.PrepareContractedDelegate(null);
        RuntimeHelpers.PrepareDelegate(null);
        return RuntimeHelpers.TryEnsureSufficientExecutionStack() ? RuntimeHelpers.OffsetToStringData ^ x : -1;
    }
#pragma warning restore SYSLIB0004, CS0618

    public static int Zeroed(int x)
    {
        var value = (HelperPayload)RuntimeHelpers.GetUninitializedObject(typeof(HelperPayload));
        int initial = value.Number;
        value.Number = x;
        return unchecked(initial * 13 + value.Number);
    }

    // Inspect a different class so the observation itself cannot trigger
    // the constructor under test.
    internal static int Initializations;
    public static int RunInitializer(int x)
    {
        RuntimeHelpers.RunClassConstructor(typeof(HelperInitializer).TypeHandle);
        RuntimeHelpers.RunClassConstructor(typeof(HelperInitializer).TypeHandle);
        return x ^ Initializations;
    }

    public static int Size(int x)
    {
        return x ^ RuntimeHelpers.SizeOf(typeof(int).TypeHandle)
            ^ (RuntimeHelpers.SizeOf(typeof(HelperPayload).TypeHandle) << 8);
    }

    public static int ConstantSpan(int x)
    {
        ReadOnlySpan<int> values = [2, 5, 7, 9, 11, 13, 19, 23];
        return values[x & 7];
    }
}
