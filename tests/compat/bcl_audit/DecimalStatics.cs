using System;
using System.Numerics;

public static class Entry
{
    private static bool IsZeroOf<T>(T value) where T : INumberBase<T> => T.IsZero(value);
    private static bool IsNormalOf<T>(T value) where T : INumberBase<T> => T.IsNormal(value);
    private static T ZeroOf<T>() where T : INumberBase<T> => T.Zero;
    private static T OneOf<T>() where T : INumberBase<T> => T.One;
    private static T NegativeOf<T>() where T : ISignedNumber<T> => T.NegativeOne;
    private static T AdditiveOf<T>() where T : IAdditiveIdentity<T, T> => T.AdditiveIdentity;
    private static T ProductOf<T>() where T : IMultiplicativeIdentity<T, T> => T.MultiplicativeIdentity;
    private static T MinOf<T>() where T : IMinMaxValue<T> => T.MinValue;
    private static T MaxOf<T>() where T : IMinMaxValue<T> => T.MaxValue;

    private static decimal Input(int x) => x switch
    {
        0 => new decimal(0, 0, 0, true, 28),
        1 => new decimal(0, 0, 0, false, 7),
        -1 => new decimal(1, 0, 0, true, 28),
        int.MinValue => decimal.MinValue,
        _ => decimal.MaxValue
    };

    private static int Word(decimal d, int x)
    {
        int[] words = decimal.GetBits(d);
        int index = x switch { 0 => 0, 1 => 1, -1 => 2, _ => 3 };
        return words[index];
    }

    public static int IsZero(int x) => IsZeroOf(Input(x)) ? 1 : -1;
    public static int IsNormal(int x) => IsNormalOf(Input(x)) ? 1 : -1;
    public static int Zero(int x) => Word(ZeroOf<decimal>(), x);
    public static int One(int x) => Word(OneOf<decimal>(), x);
    public static int Negative(int x) => Word(NegativeOf<decimal>(), x);
    public static int Additive(int x) => Word(AdditiveOf<decimal>(), x);
    public static int Product(int x) => Word(ProductOf<decimal>(), x);
    public static int Min(int x) => Word(MinOf<decimal>(), x);
    public static int Max(int x) => Word(MaxOf<decimal>(), x);
    public static int Chain(int x) => IsZeroOf(ZeroOf<decimal>()) && IsNormalOf(OneOf<decimal>())
        ? Word(NegativeOf<decimal>(), x) : 19;

    // These roots are for the private, mutated-image probe only.
    public static int CatchInitialization(int x)
    {
        try { return Zero(x); }
        catch (ArgumentOutOfRangeException) { return -8; }
        catch (TypeInitializationException e)
        {
            if (e.InnerException is not ArgumentOutOfRangeException inner) return -9;
            string name = inner.ParamName;
            return name.Length == 5 && name[0] == 's' && name[1] == 'c' && name[2] == 'a' &&
                   name[3] == 'l' && name[4] == 'e' && (int)inner.ActualValue == 255 ? 17 : -11;
        }
    }

    public static int CatchGuard(int x)
    {
        try { return Max(x); }
        catch (ArgumentOutOfRangeException) { return 23; }
        catch (TypeInitializationException) { return -10; }
    }

    private static void Row(string name, Func<int, int> f)
    {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine($"Entry\t{name}\t{string.Join('\t', Array.ConvertAll(values, f.Invoke))}");
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || !OperatingSystem.IsWindows() ||
            System.Runtime.InteropServices.RuntimeInformation.ProcessArchitecture !=
            System.Runtime.InteropServices.Architecture.X64)
            throw new InvalidOperationException("requires .NET 10.0.14 on Windows x64");
        Row(nameof(IsZero), IsZero);
        Row(nameof(IsNormal), IsNormal);
        Row(nameof(Zero), Zero);
        Row(nameof(One), One);
        Row(nameof(Negative), Negative);
        Row(nameof(Additive), Additive);
        Row(nameof(Product), Product);
        Row(nameof(Min), Min);
        Row(nameof(Max), Max);
        Row(nameof(Chain), Chain);
    }
}
