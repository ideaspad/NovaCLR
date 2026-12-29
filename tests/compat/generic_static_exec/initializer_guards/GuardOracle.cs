using System;
using Shared;

static void Row(Func<int, int> entry, int x = 0)
{
    bool guest = entry.Method.DeclaringType == typeof(Guest);
    int status = 0;
    int result = 111111;
    try { result = entry(x); }
    catch (TypeInitializationException error) when
        (entry.Method.Name == nameof(Guest.Uncaught) && error.InnerException is DivideByZeroException)
    {
        status = 6;
    }
    Console.WriteLine($"{(guest ? 1 : 0)} {entry.Method.Name} {x} {status} {result}");
}

bool local = args.Length == 1 && args[0] == "local";
Row(LocalAccess.Configure, local ? -20 : 11);
Row(local ? LocalAccess.Read : Guest.Read);
Row(Guest.Initial);
Row(Guest.Closed);
Row(LocalAccess.Initial);
Row(Guest.Seed, 94);
Row(Guest.Edit, -3);
Row(LocalAccess.Read);
Row(LocalAccess.Edit, 2);
Row(Guest.Read);
Row(Guest.Next);
Row(LocalAccess.Closed);
Row(Guest.Starts);
Row(Guest.Wide, 8);
Row(LocalAccess.Wide);
Row(Guest.Local, 3);
Row(LocalAccess.Thread);
Row(local ? Guest.ByAddress : Guest.Writes, 24);
Row(LocalAccess.Writes);
Row(Guest.Writes, -11);
Row(LocalAccess.Writes);
Row(Guest.LazyCount);
Row(Guest.LazyTicket);
Row(Guest.LazyTicket);
Row(Guest.LazyCount);
Row(local ? LocalAccess.Failure : Guest.Crossing);
Row(Guest.Failure);
Row(Guest.Crossing);
Row(LocalAccess.Attempts);
Row(Guest.Divisor, 4);
Row(Guest.Crossing);
Row(Guest.Uncaught);
Row(LocalAccess.Failure);
Row(Guest.Repeated);
Row(Guest.Nested);
Row(Guest.Nested);
Row(Guest.Sibling);
Row(Guest.Crossing);
Row(Guest.Failure);
Row(Guest.Uncaught);
Row(LocalAccess.Attempts);
Row(Guest.Read);
Row(Guest.Starts);
