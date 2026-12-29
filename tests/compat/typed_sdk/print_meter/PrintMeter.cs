namespace Kiosk;

// A replacement component has the same public identity and contract, but a
// different price per page. Its running total belongs to this component.
public static class Quota
{
#if COLOR
    private const int Rate = 3;
#else
    private const int Rate = 1;
#endif
    private static int used;

    public static int Read() => used;

    public static int Charge(int pages, int copies)
    {
        int bill = checked(pages * copies * Rate);
        used = checked(used + bill);
        return used;
    }
}
