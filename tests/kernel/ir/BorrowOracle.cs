using System;
using Nova.Tests;

public static class Oracle
{
    static void Main()
    {
        foreach (int x in new [] {-17, 0, 6, 15})
        {
            Console.WriteLine($"Caller,{x},{BorrowCases.Caller(x)}");
            Console.WriteLine($"Choice,{x},{BorrowCases.Choice(x)}");
            Console.WriteLine($"Array,{x},{BorrowCases.Array(x)}");
            Console.WriteLine($"Field,{x},{BorrowCases.Field(x)}");
            Console.WriteLine($"Hidden,{x},{BorrowCases.Hidden(x)}");
            Console.WriteLine($"Project,{x},{BorrowCases.Project(x)}");
            Console.WriteLine($"Mixed,{x},{BorrowCases.Mixed(x)}");
            Console.WriteLine($"Receiver,{x},{BorrowCases.Receiver(x)}");
            Console.WriteLine($"LocalRead,{x},{BorrowCases.LocalRead(x)}");
            Console.WriteLine($"Reassign,{x},{BorrowCases.Reassign(x)}");
            Console.WriteLine($"Interior,{x},{BorrowCases.Interior(x)}");
            Console.WriteLine($"Updated,{x},{BorrowCases.Updated(x)}");
            Console.WriteLine($"Wrap,{x},{BorrowCases.Wrap(x)}");
            Console.WriteLine($"Conditional,{x},{BorrowCases.Conditional(x)}");
            Console.WriteLine($"Detached,{x},{BorrowCases.Detached(x)}");
            Console.WriteLine($"Maybe,{x},{BorrowCases.Maybe(x)}");
            if (BorrowCases.Forwarded(x) != BorrowCases.Wrap(x))
                throw new InvalidOperationException("Reference constructor variants disagree");
            Console.WriteLine($"Slice,{x},{BorrowCases.Slice(x)}");
            Console.WriteLine($"Split,{x},{BorrowCases.Split(x)}");
        }
    }
}
