using System;
using HarborDesk;

internal static class Oracle
{
    private static void Request(int minutes, int length, int period)
    {
        string direct;
        try
        {
            direct = Terminal.Quote(minutes, length, period).ToString();
        }
        catch (Exception error) when (error is DivideByZeroException or OverflowException)
        {
            direct = error.GetType().FullName;
        }
        int reviewed = Terminal.QuoteOrReview(minutes, length, period);
        Console.WriteLine($"{minutes} {length} {period}\t{direct}\t{reviewed}");
    }

    public static void Main()
    {
        Console.WriteLine(Environment.Version);
        Request(94, 11, 30);
        Request(11, 13, 15);
        Request(92, 10, 0);
        Request(92, 10, 20);
        Request(int.MaxValue, 17, 1);
        Request(int.MaxValue, 17, 1440);
        Request(0, 20, 0);
        Request(-1, 8, 30);
        foreach (int length in new[] { 12, 13 })
        {
            foreach (int minutes in new[] { 9, 10, 11, 14, 15, 16, 40, 41, 45, 46, 1440 })
            {
                Request(minutes, length, 30);
            }
        }
    }
}
