using System;

public static class Inventory
{
    public static int Adjust(int operation, int stock, int units, int capacity)
    {
        int balance = operation switch
        {
            0 => checked(stock + units),
            1 => checked(stock - units),
            2 => checked(units * 12),
            3 => units,
            4 => 0,
            5 => capacity,
            _ => stock,
        };
        return Math.Clamp(balance, 0, capacity);
    }
}
