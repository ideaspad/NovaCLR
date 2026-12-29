using System;
using System.Runtime.CompilerServices;
using Shared;

static class Oracle
{
    private static void Row(Func<int, int> action, int value = 0)
    {
        int image = action.Method.DeclaringType == typeof(Guest) ? 1 : 0;
        int status = 0;
        int result;
        try { result = action(value); }
        catch (TypeInitializationException e) when (e.InnerException is DivideByZeroException)
        {
            status = 6;
            result = 111111;
        }
        Console.WriteLine($"{image} {action.Method.Name} {value} {status} {result}");
    }

    // Keep the call in its own method. The oracle must arm the defining
    // assembly before the loader executes the client module initializer.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int EnterClient() => Guest.Read(0);

    private static void FailedModule()
    {
        Console.WriteLine($"0 Arm 1 0 {Home.Arm(1)}");
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            try { Console.WriteLine($"1 Read 0 0 {EnterClient()}"); }
            catch (TypeInitializationException error) when
                (error.InnerException is TypeInitializationException inner &&
                 inner.InnerException is DivideByZeroException)
            {
                Console.WriteLine("1 Read 0 6 111111");
            }
            Console.WriteLine($"0 Arm 0 0 {Home.Arm(0)}");
            Console.WriteLine($"0 Count 0 0 {Home.Count(0)}");
            Console.WriteLine($"0 Observe 0 0 {Home.Observe(0)}");
        }
    }

    private static void Main(string[] args)
    {
        if (args.Length != 0)
        {
            FailedModule();
            return;
        }
        Normal();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Normal()
    {
        Row(Guest.Read);
        Row(Home.Count);
        Row(Home.Change, 4);
        Row(Guest.Read);
        Row(Guest.Edit, 2);
        Row(Home.Change, -3);
        Row(Guest.Other);
        Row(Home.Count);
        Row(Guest.Cross, 3);
        Row(Guest.CheckAlias);
        Row(Home.Change);
        Row(Guest.Cross, 1);
        Row(Guest.Nested, 6);
        Row(Guest.Read);
        Row(Guest.Repeat);
        Row(Home.Count);
        Row(Home.Observe);
        Row(Guest.Observe, 7);
        Row(Home.Observe);
        Row(Guest.Configure, 4);
        Row(Home.Fail);
        Row(Guest.Uncaught);
        Row(Guest.Nested);
        Row(Guest.Repeat);
        Row(Home.Count);
        Row(Guest.Safe);
        Row(Home.Alias);
        Row(Guest.Other);
        Row(Home.Count);
        Row(Guest.Read);
        Row(Home.Observe);
        Row(Guest.Nested);
        Row(Home.Count);
    }
}
