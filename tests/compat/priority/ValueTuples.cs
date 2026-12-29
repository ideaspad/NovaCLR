#nullable disable
using System;

// The eight-element overloads encode the last logical value inside Rest.
// Every projection contributes independently, including reads after copying.
public static class ValueTupleCases
{
    public static int Empty(int x)
    {
        var empty = ValueTuple.Create();
        ValueTuple other = default;
        return empty.Equals(other) ? x ^ empty.CompareTo(other) : 42;
    }

    public static int RoundTrip1(int x)
    {
        unchecked
        {
            var source = ValueTuple.Create(x);
            var made = new ValueTuple<int>(
                x);
            var copy = source.ToTuple().ToValueTuple();
            if (!copy.Equals(made) || source.CompareTo(copy) != 0) return -17;
            made.Item1 = ~copy.Item1;
            var order = source.CompareTo(made);
            return copy.Item1 + order * 31;
        }
    }

    public static int RoundTrip2(int x)
    {
        unchecked
        {
            var source = ValueTuple.Create(x, ~x);
            var made = new ValueTuple<int, int>(
                x, ~x);
            var copy = source.ToTuple().ToValueTuple();
            if (!copy.Equals(made) || source.CompareTo(copy) != 0) return -17;
            made.Item2 = ~copy.Item2;
            var order = source.CompareTo(made);
            return copy.Item1 + copy.Item2 * 3 + order * 31;
        }
    }

    public static int RoundTrip3(int x)
    {
        unchecked
        {
            var source = ValueTuple.Create(x, ~x, x + 13);
            var made = new ValueTuple<int, int, int>(
                x, ~x, x + 13);
            var copy = source.ToTuple().ToValueTuple();
            if (!copy.Equals(made) || source.CompareTo(copy) != 0) return -17;
            made.Item3 = ~copy.Item3;
            var order = source.CompareTo(made);
            return copy.Item1 + copy.Item2 * 3 + copy.Item3 * 5 + order * 31;
        }
    }

    public static int RoundTrip4(int x)
    {
        unchecked
        {
            var source = ValueTuple.Create(x, ~x, x + 13, x ^ 47);
            var made = new ValueTuple<int, int, int, int>(
                x, ~x, x + 13, x ^ 47);
            var copy = source.ToTuple().ToValueTuple();
            if (!copy.Equals(made) || source.CompareTo(copy) != 0) return -17;
            made.Item4 = ~copy.Item4;
            var order = source.CompareTo(made);
            return copy.Item1 + copy.Item2 * 3 + copy.Item3 * 5 + copy.Item4 * 7 + order * 31;
        }
    }

    public static int RoundTrip5(int x)
    {
        unchecked
        {
            var source = ValueTuple.Create(x, ~x, x + 13, x ^ 47, x - 5);
            var made = new ValueTuple<int, int, int, int, int>(
                x, ~x, x + 13, x ^ 47, x - 5);
            var copy = source.ToTuple().ToValueTuple();
            if (!copy.Equals(made) || source.CompareTo(copy) != 0) return -17;
            made.Item5 = ~copy.Item5;
            var order = source.CompareTo(made);
            return copy.Item1 + copy.Item2 * 3 + copy.Item3 * 5 + copy.Item4 * 7
                + copy.Item5 * 11 + order * 31;
        }
    }

    public static int RoundTrip6(int x)
    {
        unchecked
        {
            var source = ValueTuple.Create(x, ~x, x + 13, x ^ 47, x - 5, x * 23);
            var made = new ValueTuple<int, int, int, int, int, int>(
                x, ~x, x + 13, x ^ 47, x - 5, x * 23);
            var copy = source.ToTuple().ToValueTuple();
            if (!copy.Equals(made) || source.CompareTo(copy) != 0) return -17;
            made.Item6 = ~copy.Item6;
            var order = source.CompareTo(made);
            return copy.Item1 + copy.Item2 * 3 + copy.Item3 * 5 + copy.Item4 * 7
                + copy.Item5 * 11 + copy.Item6 * 13 + order * 31;
        }
    }

    public static int RoundTrip7(int x)
    {
        unchecked
        {
            var source = ValueTuple.Create(x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19);
            var made = new ValueTuple<int, int, int, int, int, int, int>(
                x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19);
            var copy = source.ToTuple().ToValueTuple();
            if (!copy.Equals(made) || source.CompareTo(copy) != 0) return -17;
            made.Item7 = ~copy.Item7;
            var order = source.CompareTo(made);
            return copy.Item1 + copy.Item2 * 3 + copy.Item3 * 5 + copy.Item4 * 7
                + copy.Item5 * 11 + copy.Item6 * 13 + copy.Item7 * 17 + order * 31;
        }
    }

    public static int RoundTrip8(int x)
    {
        unchecked
        {
            var source = ValueTuple.Create(x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19, x - 29);
            var made = new ValueTuple<int, int, int, int, int, int, int, ValueTuple<int>>(
                x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19, new ValueTuple<int>(x - 29));
            var copy = source.ToTuple().ToValueTuple();
            if (!copy.Equals(made) || source.CompareTo(copy) != 0) return -17;
            made.Rest = new ValueTuple<int>(x ^ 31);
            var order = source.CompareTo(made);
            return copy.Item1 + copy.Item2 * 3 + copy.Item3 * 5 + copy.Item4 * 7
                + copy.Item5 * 11 + copy.Item6 * 13 + copy.Item7 * 17 + copy.Rest.Item1 * 19 + order * 31;
        }
    }

    public static int RoundTrip9(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + copy.Item9;
        }
    }

    public static int RoundTrip10(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + copy.Item10;
        }
    }

    public static int RoundTrip11(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + copy.Item11;
        }
    }

    public static int RoundTrip12(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + copy.Item12;
        }
    }

    public static int RoundTrip13(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + copy.Item13;
        }
    }

    public static int RoundTrip14(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81, x * 3);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m, out var n);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + n * 27 + copy.Item14;
        }
    }

    public static int RoundTrip15(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81, x * 3,
                x ^ 127);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m, out var n, out var o);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + n * 27
                + o * 29 + copy.Item15;
        }
    }

    public static int RoundTrip16(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81, x * 3,
                x ^ 127, x + 113);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m, out var n, out var o,
                out var p);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + n * 27
                + o * 29 + p * 31 + copy.Item16;
        }
    }

    public static int RoundTrip17(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81, x * 3,
                x ^ 127, x + 113, x - 151);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m, out var n, out var o,
                out var p, out var q);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + n * 27
                + o * 29 + p * 31 + q * 33 + copy.Item17;
        }
    }

    public static int RoundTrip18(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81, x * 3,
                x ^ 127, x + 113, x - 151, x * 17);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m, out var n, out var o,
                out var p, out var q, out var r);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + n * 27
                + o * 29 + p * 31 + q * 33 + r * 35 + copy.Item18;
        }
    }

    public static int RoundTrip19(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81, x * 3,
                x ^ 127, x + 113, x - 151, x * 17, x ^ 91);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m, out var n, out var o,
                out var p, out var q, out var r, out var s);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + n * 27
                + o * 29 + p * 31 + q * 33 + r * 35 + s * 37 + copy.Item19;
        }
    }

    public static int RoundTrip20(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81, x * 3,
                x ^ 127, x + 113, x - 151, x * 17, x ^ 91, x + 211);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m, out var n, out var o,
                out var p, out var q, out var r, out var s, out var t);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + n * 27
                + o * 29 + p * 31 + q * 33 + r * 35 + s * 37 + t * 39 + copy.Item20;
        }
    }

    public static int RoundTrip21(int x)
    {
        unchecked
        {
            var source = (x, ~x, x + 13, x ^ 47, x - 5, x * 23, x + 19,
                x - 29, x * 7, x ^ 31, -x, x + 49, x - 81, x * 3,
                x ^ 127, x + 113, x - 151, x * 17, x ^ 91, x + 211, x * 37);
            var tuple = source.ToTuple();
            var copy = tuple.ToValueTuple();
            if (!source.Equals(copy) || source.CompareTo(copy) != 0) return -17;
            tuple.Deconstruct(out var a, out var b, out var c, out var d, out var e,
                out var f, out var g, out var h, out var i, out var j,
                out var k, out var l, out var m, out var n, out var o,
                out var p, out var q, out var r, out var s, out var t,
                out var u);
            return a * 1 + b * 3 + c * 5 + d * 7 + e * 9 + f * 11 + g * 13
                + h * 15 + i * 17 + j * 19 + k * 21 + l * 23 + m * 25 + n * 27
                + o * 29 + p * 31 + q * 33 + r * 35 + s * 37 + t * 39 + u * 41 + copy.Item21;
        }
    }

    public static int RestCopy(int x)
    {
        var original = (x, 2, 3, 4, 5, 6, 7, ~x);
        var copy = original;
        copy.Rest.Item1 = x ^ 17;
        if (copy.Item1 != x || original.Item8 != ~x || original.Equals(copy)) return 1;
        int changed = copy.Item8;
        copy = default;
        if (copy.Item8 != 0 || copy.Item1 != 0) return 2;
        return changed;
    }

    public static int LongRest(int x)
    {
        var nine = new Tuple<int, int, int, int, int, int, int, Tuple<int, int>>(
            x, 2, 3, 4, 5, 6, 7, new Tuple<int, int>(~x, x ^ 23));
        var value = nine.ToValueTuple();
        var tail = value.Rest;
        tail.Item2 = x ^ 31;
        value.Rest = tail;
        var copy = value.ToTuple();
        if (nine.Rest.Item2 != (x ^ 23) || copy.Item1 != x || copy.Rest.Item1 != ~x) return 1;
        return copy.Rest.Item2;
    }

    public static int Copy(int x)
    {
        var a = (x, ~x);
        var b = a;
        b.Item2 = x ^ 13;
        a.Item1 = x ^ 79;
        return unchecked(a.Item1 + a.Item2 * 7 + b.Item1 * 13 + b.Item2 * 29);
    }

    public static int Reset(int x)
    {
        var a = (x, ~x);
        var b = a;
        a = default;
        return unchecked(a.Item1 + a.Item2 * 7 + b.Item1 * 13 + b.Item2 * 29);
    }

    public static int NullSource(int x)
    {
        Tuple<int> tuple = x < 0 ? null : Tuple.Create(x);
        try
        {
            return tuple.ToValueTuple().Item1;
        }
        catch (NullReferenceException)
        {
            return 23;
        }
    }
}
