using System;

namespace Nova.Tests;

public static class StringConstructionCases
{
    public static object Pair()
    {
        string text = string.Concat("A\0\ud800", "\u03b1\udfff");
        GC.Collect();
        return text;
    }

    public static object Three() => string.Concat("x", "\u03b1", "\ud83d\ude00");
    public static object Four() => string.Concat("x", "\0", "\ud83d", "\ude00");
    public static object Nested()
    {
        string left = string.Concat("a", "b");
        string right = string.Concat("\0", "\u03b1");
        GC.Collect();
        return string.Concat(left, right);
    }
    public static object Empty() => string.Concat((string)null, (string)null);
    public static object Left() => string.Concat("raw", "");
    public static object Right() => string.Concat("", "raw");
    public static object Slice()
    {
        ReadOnlySpan<char> view = "\0a\ud800\u03b1z".AsSpan(1, 3);
        GC.Collect();
        string result = new string(view);
        GC.Collect();
        return result;
    }

    public static object EndSlice() => new string("abc".AsSpan(3, 0));
    public static object NullSlice() => new string(((string)null).AsSpan(0, 0));

    public static int MatchingSlices(int n) => "abc".AsSpan(1, 1).SequenceEqual("abb".AsSpan(1, 1)) ? 1 : 0;
    public static int DifferentSlices(int n) =>
        "a\0\ud800".AsSpan(1, 2).SequenceEqual("b\0\ud801".AsSpan(1, 2)) ? 1 : 0;
    public static int EmptySlices(int n) => ((string)null).AsSpan(0, 0).SequenceEqual(default) ? 1 : 0;
    public static int UnequalLengths(int n) => "abcd".AsSpan(0, 2).SequenceEqual(new char[3]) ? 1 : 0;
    public static int ArraySlice(int n)
    {
        var units = new char[2];
        units[0] = 'a';
        units[1] = n == 0 ? 'b' : 'c';
        ReadOnlySpan<char> first = units;
        ReadOnlySpan<char> second = "xab".AsSpan(1, 2);
        GC.Collect();
        return first.SequenceEqual(second) ? 1 : 0;
    }

    public static object NullArray() => new string((char[])null);
    public static object EmptyArray() => new string(new char[0]);
    public static object FromArray()
    {
        var units = new char[4];
        units[0] = 'x';
        units[2] = '\ud800';
        units[3] = '\u03b1';
        string result = new string(units);
        units[0] = 'Y';
        GC.Collect();
        return result;
    }

    public static object Mixed()
    {
        var units = new char[2];
        units[1] = 'a';
        string first = new string(units);
        units[0] = 'b';
        ReadOnlySpan<char> span = units;
        string second = new string(span);
        return string.Concat(first, second);
    }

    public static object UserLoop()
    {
        string value = "a";
        var units = new char[1];
        for (int i = 0; i < 3; i++)
        {
            units[0] = (char)('0' + i);
            value = string.Concat(value, new string(units));
            GC.Collect();
        }
        return value;
    }

    public static object UserFinally()
    {
        var units = new char[1];
        units[0] = 'p';
        try
        {
            return new string(units);
        }
        finally
        {
            units[0] = 'q';
            GC.Collect();
        }
    }

    // Equal and unequal cases cover the byte, word and native-word loops.
    public static int Short(int n) => string.Equals(n == 0 ? "a" : "b", "a") ? 1 : 0;
    public static int Two(int n) => string.Equals(n == 0 ? "a\0" : "a\u0100", "a\0") ? 1 : 0;
    public static int Odd(int n) => string.Equals(n == 0 ? "a\ud800x" : "a\ud801x", "a\ud800x") ? 1 : 0;
    public static int FourUnits(int n) => string.Equals(n == 0 ? "aa\ud800x" : "aa\ud801x", "aa\ud800x") ? 1 : 0;
    public static int Long(int n)
    {
        string value = string.Concat("abc\0\ud800xxx0123456789", n == 0 ? "yz" : "yZ");
        GC.Collect();
        return string.Equals(value, "abc\0\ud800xxx0123456789yz") ? 1 : 0;
    }
}
