using System;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using Kernel.Typed;

static class Reference
{
    static int Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        Console.WriteLine($"{RuntimeInformation.FrameworkDescription} {RuntimeInformation.RuntimeIdentifier} {RuntimeInformation.ProcessArchitecture}");
        if (Environment.Version != new Version(10, 0, 14)) return 2;

        using var expected = new StreamWriter("expected.tsv");
        using var outcomes = new StreamWriter("outcomes.tsv");
        outcomes.WriteLine("method\tinput\tstatus\tvalue_or_exception");
        int values = 0, exceptions = 0, platform = 0, failed = 0;

        void Row(string name, Func<int, int> method, int x, int wanted, Type error = null, bool vararg = false)
        {
            try
            {
                int value = method(x);
                bool ok = error is null && value == wanted;
                outcomes.WriteLine($"{name}\t{x}\t{(ok ? "value" : "wrong")}\t{value}");
                if (!ok) { ++failed; return; }
                expected.WriteLine($"{name}\t{x}\t{value}");
                ++values;
            }
            catch (Exception ex)
            {
                string status;
                if (ex.GetType() == error)
                {
                    ++exceptions;
                    status = "expected-exception";
                }
                else if (vararg && ex is PlatformNotSupportedException or InvalidProgramException)
                {
                    ++platform;
                    status = "platform-rejected";
                }
                else
                {
                    ++failed;
                    status = "unexpected-exception";
                }
                outcomes.WriteLine($"{name}\t{x}\t{status}\t{ex.GetType().FullName}");
            }
        }

        foreach (int x in new[] { 7, -2, 0, int.MinValue, int.MaxValue })
        {
            unchecked
            {
                Row("Argument", Entry.Argument, x, x + 3);
                Row("Local", Entry.Local, x, ((x + 2) ^ 7) - 1);
                Row("Array", Entry.Array, x, 2 * x + 3);
                Row("Field", Entry.Field, x, 5 - x);
                Row("TypeCheck", Entry.TypeCheck, x, x + 4);
                Row("Mismatch", Entry.Mismatch, x, x + 17);
                Row("Pass", Entry.Pass, x, 4 * x + 27);
                Row("Varargs", Entry.Varargs, x, x + 13, vararg: true);
                Row("Empty", Entry.Empty, x, x + 13, vararg: true);
                Row("Iterator", Entry.Iterator, x, 10 * x + 23, vararg: true);
                Row("EmptyIterator", Entry.EmptyIterator, x, x, vararg: true);
                Row("CursorCopy", Entry.CursorCopy, x, x + 28, vararg: true);
                Row("WrongType", Entry.WrongType, x, 0, typeof(InvalidCastException));
                Row("DefaultIterator", Entry.DefaultIterator, x, 0, typeof(NotSupportedException));
                Row("EmptyHandle", Entry.EmptyHandle, x, 0, typeof(ArgumentException));
            }
        }
        Console.WriteLine($"values={values} expected-exceptions={exceptions} platform-rejected={platform} failures={failed}");
        if (failed != 0 || values + exceptions + platform != 75) return 1;
        return platform != 0 ? 3 : 0;
    }
}
