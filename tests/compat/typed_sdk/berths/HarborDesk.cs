using System;
using BerthTariffs;

namespace HarborDesk;

public static class Terminal
{
    public static int Quote(int minutes, int lengthMetres, int blockMinutes)
    {
        int baseCents = Tariff.Cents(minutes, lengthMetres, blockMinutes);
        return baseCents == 0 ? 0 : checked(baseCents + 35);
    }

    public static int QuoteOrReview(int minutes, int lengthMetres, int blockMinutes)
    {
        try
        {
            return Quote(minutes, lengthMetres, blockMinutes);
        }
        catch (DivideByZeroException)
        {
            return -1;
        }
        catch (OverflowException)
        {
            return -2;
        }
    }
}
