using System;
using System.Globalization;

namespace Shop;

public static class Invoice
{
    public static int Adjust(int subtotal) => checked(subtotal + 7);
    public static int Adjust(int subtotal, int quantity, int price) =>
        checked(subtotal + quantity * price);
    public static int Share(int total, int customers) => total / customers;
}

// Only the independent .NET reference process calls Main.
internal static class Reference
{
    private static void FirstFailure(Func<int, int> calculate)
    {
        for (int row = 0; row < 3; ++row)
        {
            try
            {
                _ = calculate(row);
            }
            catch (ArithmeticException error)
            {
                Console.WriteLine($"row={row} {error.GetType().FullName}");
                return;
            }
        }
        throw new InvalidOperationException("Missing arithmetic failure");
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine(Environment.Version);
        Console.WriteLine(Invoice.Adjust(31));
        int[] totals = [11, int.MaxValue, 17];
        int[] quantities = [2, 1, int.MaxValue];
        int[] prices = [7, 1, 2];
        FirstFailure(i => Invoice.Adjust(totals[i], quantities[i], prices[i]));
        totals[1] = -11;
        quantities[2] = -3;
        for (int i = 0; i < 3; ++i)
            Console.WriteLine(Invoice.Adjust(totals[i], quantities[i], prices[i]));

        int[] amounts = [17, -19, 101];
        int[] customers = [3, 4, 0];
        FirstFailure(i => Invoice.Share(amounts[i], customers[i]));
        customers[2] = 8;
        for (int i = 0; i < 3; ++i)
            Console.WriteLine(Invoice.Share(amounts[i], customers[i]));
    }
}
