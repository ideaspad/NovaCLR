using DockClock;

namespace BerthTariffs;

public static class Tariff
{
    public static int Cents(int minutes, int lengthMetres, int blockMinutes)
    {
        bool large = lengthMetres > 12;
        int due = minutes.AfterGrace(large ? 10 : 15);
        int blocks = due.BlocksOf(blockMinutes);
        return checked(blocks * (large ? 275 : 150));
    }
}
