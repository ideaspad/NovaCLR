using System;
using Nova.Tests;

static class ThreadReference
{
    public static void Main()
    {
        Console.WriteLine(ThreadStorage.Step(2));
        Console.WriteLine(ThreadStorage.Step(3));
        Console.WriteLine(ThreadStorage.Read(0));
        Console.WriteLine(ThreadStorage.Save(37));
        Console.WriteLine(ThreadStorage.Read(0));
        Console.WriteLine(ThreadStorage.Clear(0));
        Console.WriteLine(ThreadStorage.Order(0));
        Console.WriteLine(ThreadStorage.Order(0));
        Console.WriteLine(ThreadStorage.Native(37));
        Console.WriteLine(ThreadStorage.Native(-19));
        Console.WriteLine(ThreadStorage.Native(3));
        Console.WriteLine(ThreadStorage.Nested(37));
        Console.WriteLine(ThreadStorage.Nested(int.MaxValue));
        Console.WriteLine(ThreadStorage.Wide(37));
        Console.WriteLine(ThreadStorage.Wide(-19));
        Console.WriteLine(ThreadStorage.Retry(2));
        Console.WriteLine(ThreadStorage.Retry(4));
    }
}
