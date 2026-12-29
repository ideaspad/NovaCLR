extern alias Shadow;
using System;
using System.Globalization;
using Transfer;

namespace Transfer;

public static class Entry
{
    public static int Single(int x)
    {
        var y = Selection.Pick(new ValueTuple<int>(x), new ValueTuple<int>(x ^ 9), x);
        return y.Item1;
    }

    public static int Direct(int x)
    {
        var y = Selection.Pick((x + 2, ~x), (x * 17, 4 - x), x);
        return y.Item1 * 31 ^ y.Item2;
    }

    public static int Owner(int x)
    {
        var y = Holder<(int, int, int)>.Choose((x, 2 - x, 3), (-3, x, x + 7), x);
        return y.Item1 ^ (y.Item2 * 31 + y.Item3);
    }

    public static int Forward(int x)
    {
        var y = Route<(int, int)>.Through((x, ~x), (13 * x, -9), x);
        return y.Item1 - 17 * y.Item2;
    }

    public static int Wide(int x)
    {
        var y = Route<(int, int, int, int, int, int, int)>.Through(
            (x, 1, 2, 3, 4, 5, ~x), (-x, 6, 7, 8, 9, 10, x + 21), x);
        return y.Item1 + y.Item2 - y.Item3 + y.Item4 - y.Item5 + y.Item6 - y.Item7;
    }

    public static int Reuse(int x)
    {
        var original = (x * 3, x - 7);
        var copy = Selection.Pick(original, (x, -x), x);
        copy.Item1 += 11;
        return original.Item1 - copy.Item1 + copy.Item2;
    }

    public static int Mixed(int x)
    {
        var y = Route<(int, int, int, int)>.Combine((x, 2, 3, ~x),
            (x * 7, 8, 9, 10, x - 3), (x - 3, 12, 13, 14, 15), x);
        return y.Item1 + y.Item2 * y.Item3 - y.Item4 + y.Item5;
    }

    public static int Chain(int x)
    {
        var a = Selection.Pick((0, 0), (x, ~x), x);
        var b = Selection.Pick((x + 3, x, a.Item1, a.Item2, 99, x + 5), (1, 2, 3, 4, 5, 6), -x);
        var c = Selection.Pick(a, (b.Item3, b.Item5), x + 1);
        return a.Item2 + b.Item1 * b.Item2 - b.Item4 + b.Item6 + c.Item1 * c.Item2;
    }

    public static int Same(int x)
    {
        var y = Selection.Check((x, ~x), (x + 5, x + 6), x);
        return y.Item1 ^ y.Item2;
    }

    public static int RestEdit(int x)
    {
        var copy = Holder<(int, int)>.Choose((x, ~x), (x + 3, x - 7), x);
        var full = (x, 1, 2, 3, 4, 5, 6, x + 7, 8, 9, 10, 11, 12, 13, copy.Item2);
        full.Item8 += copy.Item1;
        full.Item15 ^= full.Item8;
        return full.Item15 - copy.Item2;
    }

    public static int Explicit(int x)
    {
        var y = Holder<int>.Explicit<int>((x, x - 1, 3), (-x, x + 1, x + 9), x);
        var z = Holder<int>.Direct((x - 1, x + 7), (~x, x * 3), x);
        return y.Item1 * y.Item2 + y.Item3 - z.Item1 + z.Item2;
    }

    public static int LowHigh(int x)
    {
        long high = ((long)x << 32) | (uint)(x * 41 + 5);
        var y = Route<(int, long)>.Through((~x, high), (x - 3, ~high), x);
        return y.Item1 * 29 ^ (int)y.Item2 ^ (int)(y.Item2 >> 32) * 7;
    }

    public static int HighLow(int x)
    {
        long high = ((long)~x << 32) | (uint)(x * 23 - 5);
        var y = Route<(long, int)>.Through((high, 2 * x), (-high, x + 3), x);
        return (int)(y.Item1 >> 32) * 13 ^ (int)y.Item1 ^ y.Item2 * 17;
    }

    public static int LeftNested(int x)
    {
        long high = ((long)~x << 32) | (uint)(x + 3);
        var y = Route<((int, long), int)>.Through(((x, high), x - 7), ((2, ~high), ~x), x);
        var inner = y.Item1;
        return inner.Item1 + (int)(inner.Item2 >> 32) * 19 - (int)inner.Item2 + y.Item2 * 3;
    }

    public static int RightNested(int x)
    {
        long high = ((long)(x - 1) << 32) | (uint)(x + 7);
        var y = Route<(int, (long, int))>.Through((~x, (high, x - 2)), (x, (~high, 19)), x);
        var inner = y.Item2;
        return y.Item1 - (int)(inner.Item1 >> 32) * 5 - (int)inner.Item1 + inner.Item2 * 7;
    }

    public static int BothNested(int x)
    {
        long high = ((long)(x ^ 19) << 32) | (uint)(x * 7);
        var y = Route<((long, int), (int, long))>.Through(
            ((high, ~x), (x - 9, -high)), ((~high, x - 3), (x, high + 11)), x);
        var a = y.Item1;
        var b = y.Item2;
        return (int)(a.Item1 >> 32) ^ (int)a.Item1 * 3 ^ a.Item2 * 5 ^
               b.Item1 * 7 ^ (int)(b.Item2 >> 32) * 11 ^ (int)b.Item2 * 13;
    }

    public static int NestedRewrite(int x)
    {
        long n = ((long)(x * 11) << 32) | (uint)(x - 3);
        var original = Route<((int, long), (long, int))>.Through(
            ((x, n), (~n, x * 19)), ((~x, -n), (n + 3, 7)), x);
        var copy = original;
        var a = original.Item1;
        var b = original.Item2;
        copy.Item1 = (b.Item2 - 5, b.Item1 + 0x1300000003L);
        copy.Item2 = (a.Item2 ^ 0x2500000005L, a.Item1 + 11);
        copy.Item1.Item2 += 0x1f00000003L;
        copy.Item2.Item1 ^= 0x150000000bL;
        copy.Item1.Item1 -= b.Item2;
        copy.Item2.Item2 = a.Item1 - 13;
        var before = original.Item1;
        var after = copy.Item2;
        var changed = copy.Item1;
        return before.Item1 + (int)(before.Item2 >> 32) * 7 - (int)after.Item1 +
               (int)(after.Item1 >> 32) * 5 - after.Item2 * 11 + changed.Item1 +
               (int)changed.Item2 - (int)(changed.Item2 >> 32) * 19;
    }

    public static int TwoOwners(int x)
    {
        long n = ((long)~x << 32) | (uint)(x + 17);
        var y = PairRoute<((int, long), int), (long, (int, long))>.ChooseBoth(
            ((x, n), ~x), (n - 7, (x, ~n)), (-n, (~x, n)), x);
        var inner = y.Item2;
        return (int)y.Item1 - (int)(y.Item1 >> 32) + inner.Item1 * 5 -
               (int)(inner.Item2 >> 32) * 13 + (int)inner.Item2;
    }

    public static int Zero(int x)
    {
        var y = Holder<(int, long)>.Choose((0, 0L), (x, long.MinValue), x);
        return y.Item1 * 5 ^ (int)y.Item2 ^ (int)(y.Item2 >> 32);
    }

    public static int Rewrite(int x)
    {
        long high = ((long)x << 32) | (uint)(~x + 3);
        var original = (x, high);
        var copy = Holder<(int, long)>.Choose(original, (-x, -high), x);
        copy.Item2 = copy.Item2 + 0x1234567890L;
        copy.Item1 = ~copy.Item1;
        return original.Item1 - (int)original.Item2 + (int)(original.Item2 >> 32) * 7 +
               copy.Item1 * 3 + (int)copy.Item2 + (int)(copy.Item2 >> 32) * 5;
    }

    public static int Across(int x)
    {
        long n = ((long)x << 32) | (uint)(x * 3 + 9);
        var a = Holder<(long, int)>.Choose((n, x), (~n, 2 * x), x);
        var b = Holder<(int, long)>.Choose((a.Item2, a.Item1), (-x, -n), x - 1);
        var c = Holder<(long, int)>.Choose((b.Item2, b.Item1), a, x + 1);
        return (int)c.Item1 - (int)(c.Item1 >> 32) + 13 * c.Item2;
    }

    public static int Compare(int x)
    {
        long n = ((long)(x * 17) << 32) | (uint)(x - 1);
        var y = Selection.Check((n, ~x), (~n, 11), x);
        return (int)y.Item1 - (int)(y.Item1 >> 32) + y.Item2;
    }

    public static int ExplicitWide(int x)
    {
        long n = ((long)x << 32) | (uint)(x - 7);
        var a = Holder<int>.Mixed<long>((x, n), (~x, ~n), x);
        var b = Holder<long>.Mixed<int>((a.Item2, a.Item1), (-n, -x), x + 1);
        return (int)b.Item1 - (int)(b.Item1 >> 32) * 7 + b.Item2 * 13;
    }

    public static int ExplicitNested(int x)
    {
        long n = ((long)~x << 32) | (uint)(x * 5 - 1);
        var a = Holder<int>.Nested<long>(((x, n), x + 9), ((~x, -n), -17), x);
        var b = a.Item1;
        return (int)b.Item2 + (int)(b.Item2 >> 32) * 5 + a.Item2 - b.Item1 * 3;
    }

    public enum SameWidth : long { First }
    public static int UnsignedWide(int x) => Selection.Count<(int, ulong)>(x);
    public static int UnsignedNarrow(int x) => Selection.Count<(long, uint)>(x);
    public static int AsEnum(int x) => Selection.Count<(int, SameWidth)>(x);
    public static int OtherPair(int x) => Selection.Count<(long, long)>(x);
    public static int ImpostorWide(int x) => Selection.Count<Shadow::System.ValueTuple<int, long>>(x);
    public static int TooDeep(int x) => Selection.Count<(((long, int), int), long)>(x);
    public static int MixedImpostor(int x) => Selection.Count<(Shadow::System.ValueTuple<long, int>, int)>(x);

    public static int Unsigned(int x) => Selection.Count<(int, uint)>(x);
    public static int Impostor(int x) => Selection.Count<Shadow::System.ValueTuple<int, int>>(x);
    public static int Nested(int x) => Selection.Count<((int, int), int)>(x);
    public static int Rest(int x) => Selection.Count<(int, int, int, int, int, int, int, int)>(x);

    static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        Console.WriteLine(typeof(object).Assembly.Location);
        int[] xs = [7, -3, 0, int.MinValue, int.MaxValue, 1, -1, 65537, -65537, 0x23456789];
        Func<int, int>[] calls = [Direct, Owner, Forward, Wide, Reuse, Single, Mixed, Chain, Same, RestEdit,
                                  LowHigh, HighLow, LeftNested, RightNested, BothNested, NestedRewrite, TwoOwners,
                                  Rewrite, Across, Compare, Zero,
                                  Unsigned, Impostor, Nested, Rest, UnsignedWide, UnsignedNarrow, AsEnum, OtherPair,
                                  ImpostorWide, TooDeep, MixedImpostor, Explicit, ExplicitWide, ExplicitNested];
        foreach (var call in calls)
        {
            try
            {
                Console.WriteLine(call.Method.Name + " " + string.Join(" ", Array.ConvertAll(xs, v => call(v))));
            }
            catch (System.Security.VerificationException)
            {
                Console.WriteLine(call.Method.Name + " rejected");
            }
        }
    }
}
