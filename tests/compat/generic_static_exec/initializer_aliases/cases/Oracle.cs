using System;

static class Oracle
{
    private static void Main(string[] args)
    {
        int first = int.Parse(args[0]);
        Console.WriteLine($"Prime {first} {Guest.Prime(first)}");
        for (int offset = 0; offset < 3; ++offset)
        {
            int route = (first + offset) % 3;
            Console.WriteLine($"Compare {route} {Guest.Compare(route)}");
            Console.WriteLine($"Prime {route} {Guest.Prime(route)}");
        }
    }
}
