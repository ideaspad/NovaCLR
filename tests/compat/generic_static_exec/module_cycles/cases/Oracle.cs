using System;

static class Oracle
{
    private static void Row(Func<int, int> action, int input = 0)
    {
        int status = 0;
        int result;
        try { result = action(input); }
        catch (TypeInitializationException error)
        {
            Exception inner = error;
            while (inner is TypeInitializationException) inner = inner.InnerException;
            if (inner is not DivideByZeroException) throw;
            result = 111111;
            status = 6;
        }
        Console.WriteLine($"{action.Method.Name} {input} {status} {result}");
    }

    private static void Main(string[] args)
    {
        Row(Guest.Plain, 3);
        if (args[0] == "right") Row(Guest.RightType);
        else Row(Guest.LeftType);
        Row(Guest.ReadLeft);
        Row(Guest.ReadRight);
        Row(Guest.EditLeft, 5);
        Row(Guest.EditRight, 4);
        Row(Guest.ReadRight);
        Row(Guest.ReadLeft);
        Row(Guest.LeftType);
        Row(Guest.RightType);
        Row(Guest.Plain, -3);
    }
}
