using System;
using System.Runtime.CompilerServices;

[module: SkipLocalsInit]

namespace CrossFrame;

public static class Calls
{
    private static int stamp;

    private static Parent Select(int n)
    {
        if (n < 0) return new Parent();
        return new Child();
    }

    public static int ViaBase(int n)
    {
        stamp = 9;
        int r = Select(n).Put(out int slot, n);
        return stamp + 2 * slot + r;
    }

    public static int ViaInterface(int n)
    {
        stamp = 7;
        IWriter target = Select(n);
        int r = target.Put(out int slot, n);
        return stamp + 2 * slot + r;
    }

    private static int Forward(Parent target, int n)
    {
        int r = target.Put(out int slot, n);
        return 3 * slot + r;
    }

    private static int Later(int n) => Forward(new Child(), n);

    public static int Late(int n)
    {
        stamp = 15;
        int first = Forward(new Parent(), n);
        return first + (n > 0 ? Later(n) : stamp);
    }

    public static int Caught(int n)
    {
        stamp = 5;
        try
        {
            int r = Select(n).Put(out int slot, n == 7 ? 13 : n);
            return stamp + 3 * slot + r;
        }
        catch (NullReferenceException)
        {
            return stamp + 77;
        }
    }

    public static int OnlyParent(int n)
    {
        int r = new Parent().Put(out int slot, n);
        return 5 * slot + r;
    }

    public static int OnlyBox(int n)
    {
        IWriter target = new Parcel();
        int r = target.Put(out int slot, n);
        return 6 * slot + r;
    }
}
