using System;

namespace Evidence;

public static class Delivery
{
    public static int Nested(int input)
    {
        int state = 11;
        try
        {
            Warehouse.Pack(out Manifest cargo, input, ref state);
            GC.Collect();
            return cargo.Items.First.Number - 3 * cargo.Items.Second.Number + 5 * cargo.Fee + state;
        }
        catch (NullReferenceException)
        {
            return state + 700;
        }
    }

    public static int Recovery(int input)
    {
        var cargo = new Manifest
        {
            Items = new Pair { First = new Cell { Number = 3 }, Second = new Cell { Number = 6 } },
            Fee = 7
        };
        int state = 9, phase = 0;
        try
        {
            Warehouse.Pack(out cargo, input, ref state);
            phase = 2;
        }
        catch (NullReferenceException) when (cargo.Items.First.Number == input)
        {
            phase = 5;
        }
        finally
        {
            GC.Collect();
            phase = phase * 10 + 8;
        }
        return phase * 1000 + state * 100 + cargo.Fee * 10 +
               cargo.Items.First.Number - cargo.Items.Second.Number;
    }
}
