#nullable disable
using System;

// TASK-028. Exercise the real Tuple.Create MethodSpecs and the corresponding
// instance MemberRefs. Each getter contributes with a distinct weight.
public static class TupleCases
{
    public static int CreateOne(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x);
            return t.Item1;
        }
    }

    public static int NewOne(int x)
    {
        unchecked
        {
            var t = new Tuple<int>(~x);
            return t.Item1;
        }
    }

    public static int CreateTwo(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7);
            return t.Item1 + t.Item2 * 3;
        }
    }

    public static int NewTwo(int x)
    {
        unchecked
        {
            var t = new Tuple<int, int>(~x, x - 3);
            return t.Item1 + t.Item2 * 3;
        }
    }

    public static int CreateThree(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5;
        }
    }

    public static int NewThree(int x)
    {
        unchecked
        {
            var t = new Tuple<int, int, int>(~x, x - 3, x + 9);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5;
        }
    }

    public static int CreateFour(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7;
        }
    }

    public static int NewFour(int x)
    {
        unchecked
        {
            var t = new Tuple<int, int, int, int>(~x, x - 3, x + 9, x ^ 73);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7;
        }
    }

    public static int CreateFive(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11, -x);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7
                + t.Item5 * 11;
        }
    }

    public static int NewFive(int x)
    {
        unchecked
        {
            var t = new Tuple<int, int, int, int, int>(~x, x - 3, x + 9, x ^ 73, x * 7);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7
                + t.Item5 * 11;
        }
    }

    public static int CreateSix(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11, -x, x ^ 35);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7
                + t.Item5 * 11 + t.Item6 * 13;
        }
    }

    public static int NewSix(int x)
    {
        unchecked
        {
            var t = new Tuple<int, int, int, int, int, int>(~x, x - 3, x + 9, x ^ 73, x * 7, x - 107);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7
                + t.Item5 * 11 + t.Item6 * 13;
        }
    }

    public static int CreateSeven(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11, -x, x ^ 35, x * 5);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7
                + t.Item5 * 11 + t.Item6 * 13 + t.Item7 * 17;
        }
    }

    public static int NewSeven(int x)
    {
        unchecked
        {
            var t = new Tuple<int, int, int, int, int, int, int>(~x, x - 3, x + 9, x ^ 73, x * 7, x - 107, -x);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7
                + t.Item5 * 11 + t.Item6 * 13 + t.Item7 * 17;
        }
    }

    public static int CreateEight(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11, -x, x ^ 35, x * 5, x + 31);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7
                + t.Item5 * 11 + t.Item6 * 13 + t.Item7 * 17 + t.Rest.Item1 * 19;
        }
    }

    public static int NewEight(int x)
    {
        unchecked
        {
            var rest = new Tuple<int>(x - 77);
            var t = new Tuple<int, int, int, int, int, int, int, Tuple<int>>(
                ~x, x - 3, x + 9, x ^ 73, x * 7, x - 107, -x, rest);
            return t.Item1 + t.Item2 * 3 + t.Item3 * 5 + t.Item4 * 7
                + t.Item5 * 11 + t.Item6 * 13 + t.Item7 * 17 + t.Rest.Item1 * 19;
        }
    }

    public static int NullRest(int x)
    {
        Tuple<int> rest = x < 0 ? null : Tuple.Create(~x);
        try
        {
            var t = new Tuple<int, int, int, int, int, int, int, Tuple<int>>(1, 2, 3, 4, 5, 6, 7, rest);
            return t.Rest.Item1;
        }
        catch (ArgumentException)
        {
            return 83;
        }
    }

    public static int DeconstructOne(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x);
            t.Deconstruct(out var a);
            return a;
        }
    }

    public static int DeconstructTwo(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7);
            t.Deconstruct(out var a, out var b);
            return a + b * 3;
        }
    }

    public static int DeconstructThree(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x);
            t.Deconstruct(out var a, out var b, out var c);
            return a + b * 3 + c * 5;
        }
    }

    public static int DeconstructFour(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11);
            t.Deconstruct(out var a, out var b, out var c, out var d);
            return a + b * 3 + c * 5 + d * 7;
        }
    }

    public static int DeconstructFive(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11, -x);
            t.Deconstruct(out var a, out var b, out var c, out var d,
                out var e);
            return a + b * 3 + c * 5 + d * 7 + e * 11;
        }
    }

    public static int DeconstructSix(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11, -x, x ^ 35);
            t.Deconstruct(out var a, out var b, out var c, out var d,
                out var e, out var f);
            return a + b * 3 + c * 5 + d * 7 + e * 11 + f * 13;
        }
    }

    public static int DeconstructSeven(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11, -x, x ^ 35, x * 5);
            t.Deconstruct(out var a, out var b, out var c, out var d,
                out var e, out var f, out var g);
            return a + b * 3 + c * 5 + d * 7 + e * 11 + f * 13 + g * 17;
        }
    }

    public static int DeconstructEight(int x)
    {
        unchecked
        {
            var t = Tuple.Create(x, x + 7, ~x, x - 11, -x, x ^ 35, x * 5, x + 31);
            t.Deconstruct(out var a, out var b, out var c, out var d,
                out var e, out var f, out var g, out var h);
            return a + b * 3 + c * 5 + d * 7 + e * 11 + f * 13 + g * 17 + h * 19;
        }
    }

    public static int DeconstructAlias(int x)
    {
        var t = Tuple.Create(x, ~x, x ^ 79);
        t.Deconstruct(out int y, out y, out y);
        return y;
    }

    public static int DeconstructNull(int x)
    {
        Tuple<int> t = x < 0 ? null : Tuple.Create(~x);
        int y = x ^ 23;
        try
        {
            t.Deconstruct(out y);
        }
        catch (NullReferenceException)
        {
            return y;
        }
        return y;
    }

    public static int DeconstructArray(int x)
    {
        var items = new int[2];
        var pair = Tuple.Create(x, x ^ 133);
        pair.Deconstruct(out items[1], out items[0]);
        return unchecked(items[1] * 5 + items[0]);
    }

    public static int Independent(int x)
    {
        var left = Tuple.Create(x, ~x);
        var alias = left;
        var right = new Tuple<int, int>(unchecked(x + 3), x ^ 71);
        return unchecked(alias.Item2 * 11 + right.Item1 - left.Item1 * 3 + right.Item2 * 5);
    }

    public static int NullReceiver(int x)
    {
        Tuple<int, int> value = x < 0 ? null : Tuple.Create(x, ~x);
        try
        {
            return value.Item2;
        }
        catch (NullReferenceException)
        {
            return 37;
        }
    }
}
