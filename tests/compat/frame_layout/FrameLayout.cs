using System;
using System.Globalization;
using System.IO;
using System.Runtime.CompilerServices;

public static class FrameProbe
{
    [SkipLocalsInit]
    public static int Route(int x, int divisor)
    {
        int selected;
        if (x < 0)
            selected = unchecked(x - 1);
        else
            selected = unchecked(x + 1);
        return unchecked(Quotient(selected, divisor) + selected);
    }

    public static int Quotient(int value, int divisor)
    {
        int doubled = unchecked(value + value);
        return unchecked(doubled / divisor - doubled);
    }
}

internal static class Reference
{
    private static void Main(string[] args)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        using var rows = new StreamWriter(args[0]);
        foreach (var name in new[] { nameof(FrameProbe.Route), nameof(FrameProbe.Quotient) })
        {
            var method = typeof(FrameProbe).GetMethod(name);
            var body = method.GetMethodBody();
            rows.WriteLine($"{name} {method.MetadataToken} {method.GetParameters().Length} " +
                           $"{body.LocalVariables.Count} {body.MaxStackSize} {(body.InitLocals ? 1 : 0)}");
        }

        foreach (var (x, divisor) in new[] {
            (9, 3), (-9, 3), (0, -1), (-1, 0), (int.MinValue, 3), (int.MaxValue, -1),
            (1073741823, -1), (-5, -4)
        })
        {
            try
            {
                rows.WriteLine($"{x} {divisor} Value {FrameProbe.Route(x, divisor)}");
            }
            catch (ArithmeticException error)
            {
                rows.WriteLine($"{x} {divisor} {error.GetType().Name} 0");
            }
        }
    }
}
