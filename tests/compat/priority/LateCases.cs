#nullable disable
using System;
using L = Microsoft.VisualBasic.CompilerServices.LateBinding;
using N = Microsoft.VisualBasic.CompilerServices.NewLateBinding;
using Microsoft.VisualBasic;

public sealed class LateFieldTarget
{
    public int Counter;
}

public static class LateCases
{
    public static int LegacyMembers(int x)
    {
        string text = x < 0 ? "alpha" : "BETA";
        object[] args = new object[1];
        args[0] = x & 3;
        L.LateCall(text, null, "Substring", args, null, null);
        int count = (int)L.LateGet(text, null, "lEnGtH", null, null, null);
        string tail = (string)L.LateGet(text, null, "substring", args, null, null);
        return 3 * count + 5 * tail.Length + tail[0];
    }

    public static int NewMembers(int x)
    {
        string text = x > 0 ? "upper" : "lower";
        object[] args = new object[2];
        args[0] = x & 3;
        args[1] = 2;
        string part = (string)N.LateCall(text, null, "SUBSTRING", args, null, null, null, false);
        int count = (int)N.LateGet(text, null, "Length", null, null, null, null);
        return count + 17 * part[0] + 23 * part[1];
    }

    public static int OldFields(int x)
    {
        var target = new LateFieldTarget();
        object[] value = new object[1];
        value[0] = x;
        L.LateSet(target, null, "counter", value, null);
        int before = (int)L.LateGet(target, null, "Counter", null, null, null);
        value[0] = ~x;
        L.LateSetComplex(target, null, "COUNTER", value, null, false, false);
        return unchecked(before + 3 * target.Counter);
    }

    public static int NewFields(int x)
    {
        var target = new LateFieldTarget();
        object[] value = new object[1];
        value[0] = x;
        N.LateSet(target, null, "counter", value, null, null);
        int before = (int)N.LateGet(target, null, "Counter", null, null, null, null);
        value[0] = ~x;
        N.LateSetComplex(target, null, "COUNTER", value, null, null, false, false);
        int second = target.Counter;
        value[0] = x ^ 73;
        N.LateSet(target, null, "Counter", value, null, null, false, false, CallType.Let);
        return unchecked(before + 3 * second + 5 * target.Counter);
    }

    public static int OldIndex(int x)
    {
        int[] a = new int[3];
        object[] args = new object[2];
        int i = x & 1;
        args[0] = i;
        args[1] = x;
        L.LateIndexSet(a, args, null);
        object[] index = new object[1];
        index[0] = i;
        int first = (int)L.LateIndexGet(a, index, null);
        args[1] = ~x;
        L.LateIndexSetComplex(a, args, null, false, false);
        return unchecked(first + 3 * a[i]);
    }

    public static int NewIndex(int x)
    {
        int[] a = new int[2];
        object[] args = new object[2];
        int i = x & 1;
        args[0] = i;
        args[1] = x;
        N.LateIndexSet(a, args, null);
        object[] index = new object[1];
        index[0] = i;
        int first = (int)N.LateIndexGet(a, index, null);
        args[1] = ~x;
        N.LateIndexSetComplex(a, args, null, false, false);
        int next = (int)N.LateCallInvokeDefault(a, index, null, false);
        return unchecked(first + 3 * next + 7 * (int)N.LateGetInvokeDefault(a, index, null, false));
    }

    public static int InvalidArguments(int x)
    {
        int result = x;
        try { N.LateGet(null, null, "Length", null, null, null, null); }
        catch (NullReferenceException) { result ^= 1; }
        try { L.LateGet("a", null, "Absent", null, null, null); }
        catch (MissingMemberException) { result ^= 2; }
        try { N.LateIndexGet(new int[1], null, null); }
        catch (RankException) { result ^= 4; }
        try { L.LateIndexGet(new int[1], null, null); }
        catch (NullReferenceException) { result ^= 8; }
        object[] index = new object[1];
        index[0] = -1;
        try { N.LateIndexGet(new int[1], index, null); }
        catch (IndexOutOfRangeException) { result ^= 16; }
        return result;
    }

    // The .NET 10 reference assembly permits these VB runtime entry points
    // only inside an obsolete context. Exercise their real MemberRefs.
    [Obsolete("VB runtime fallback compatibility probe", true)]
    public static int FallbackMembers(int x)
    {
        string text = x > 0 ? "upper" : "lower";
        object[] args = new object[1];
        args[0] = x & 3;
        string part = (string)N.FallbackCall(text, "Substring", args, new string[0], false);
        int count = (int)N.FallbackGet(text, "Length", new object[0], new string[0]);
        var target = new LateFieldTarget();
        args[0] = x;
        N.FallbackSet(target, "Counter", args);
        int first = target.Counter;
        args[0] = ~x;
        N.FallbackSetComplex(target, "counter", args, false, false);
        return unchecked(part[0] + count + 3 * first + 5 * target.Counter);
    }

    [Obsolete("VB runtime fallback compatibility probe", true)]
    public static int FallbackIndex(int x)
    {
        int[] a = new int[2];
        object[] args = new object[2];
        int i = x & 1;
        args[0] = i;
        args[1] = x;
        N.FallbackIndexSet(a, args, null);
        object[] index = new object[1];
        index[0] = i;
        int first = a[i];
        try { N.FallbackInvokeDefault1(a, index, null, false); }
        catch (InvalidCastException) { first ^= 19; }
        args[1] = ~x;
        N.FallbackIndexSetComplex(a, args, null, false, false);
        int next = (int)N.FallbackInvokeDefault2(a, index, null, false);
        return unchecked(first + 3 * next + 7 * a[i]);
    }
}
