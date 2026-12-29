using System;
using System.Globalization;

public static class OverflowApp
{
    private static int Receive(int mode, int x)
    {
        int phase = 0;
        Exception saved = null;
        try { return OverflowBridge.Forward(mode, ref phase); }
        catch (ArithmeticException e) when ((saved = e) != null && (phase = 10 * phase + 5) == 12345)
        {
            if (phase != 123456 || e != saved || e is not OverflowException) return -1;
            string expected = mode == 1 ? "counter exhausted" : "Arithmetic operation resulted in an overflow.";
            if (e.Message != expected) return -2;
            return e.HResult ^ phase ^ x;
        }
    }

    public static int Default(int x) => Receive(0, x);
    public static int Text(int x) => Receive(1, x);
    public static int NullText(int x) => Receive(2, x);

    public static int Filter(int x)
    {
        int phase = 0;
        Exception original = new InvalidOperationException();
        try { return OverflowBridge.Filter(original, ref phase); }
        catch (InvalidOperationException e) when (e == original && (phase = 10 * phase + 7) == 1234567)
        {
            return e == original ? phase ^ x : -1;
        }
    }

    public static int Replace(int x)
    {
        int phase = 0;
        Exception first = null;
        try { return OverflowSource.Replace(ref phase); }
        catch (ArithmeticException e) when (phase == 1 && (first = e) != null && (phase = 10 * phase + 2) == 12)
        {
            return -1;
        }
        catch (OverflowException e) when ((phase = 10 * phase + 4) == 1234)
        {
            if (e == first || first == null || first.Message != "first failure") return -2;
            if (e.Message != "last failure" || phase != 12345) return -3;
            return e.HResult ^ first.HResult ^ phase ^ x;
        }
    }

    public static int Base(int x)
    {
        try { return OverflowSource.Base(x); }
        catch (ArithmeticException e)
        {
            if (e is OverflowException || e.Message != "Overflow or underflow in the arithmetic operation.") return -1;
            return e.HResult ^ x;
        }
    }

    public static int Empty(int x)
    {
        Exception e = OverflowSource.Empty(x);
        return e is OverflowException && e.Message.Length == 0 ? e.HResult ^ x : -1;
    }

    public static int Local(int x) => x ^ 19;

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        void Row(string name, Converter<int, int> method) =>
            Console.WriteLine("OverflowApp\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, method)));
        Row(nameof(Default), Default);
        Row(nameof(Text), Text);
        Row(nameof(NullText), NullText);
        Row(nameof(Filter), Filter);
        Row(nameof(Replace), Replace);
        Row(nameof(Base), Base);
        Row(nameof(Empty), Empty);
        Row(nameof(Local), Local);
    }
}
