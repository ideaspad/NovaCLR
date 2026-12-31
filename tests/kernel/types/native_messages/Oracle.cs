using System;
using System.Globalization;
using System.Text;
using System.Threading;
using System.IO;
using InitialMessage;

static class Oracle
{
    static void Emit(string state, Exception error)
    {
        var units = Convert.ToHexString(Encoding.Unicode.GetBytes(error.Message));
        Console.WriteLine($"{error.GetType().FullName}\t{state}\t{error.HResult:X8}\t{units}");
    }

    static void Main()
    {
        if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();
        Console.WriteLine($"{Environment.Version}\t{CultureInfo.CurrentCulture.Name}\t{CultureInfo.CurrentUICulture.Name}");
        Emit("default", new OutOfMemoryException());
        Emit("default", new InsufficientMemoryException());
        Emit("default", new ThreadInterruptedException());
        using var expected = File.CreateText("expected.tsv");
        foreach (int x in new[] { -1, 17 })
        {
            void Output(string name, int result) => expected.WriteLine($"{name}\t{x}\t{result}");
            Output("DefaultMemory", Cases.DefaultMemory(x));
            Output("NullMemory", Cases.NullMemory(x));
            Output("ExplicitMemory", Cases.ExplicitMemory(x));
            Output("EmptyMemory", Cases.EmptyMemory(x));
            Output("LowMemory", Cases.LowMemory(x));
            Output("Interrupted", Cases.Interrupted(x));
            Output("MemoryLength", Cases.MemoryLength(x));
            Output("InterruptedLength", Cases.InterruptedLength(x));
            Output("Arithmetic", Cases.Arithmetic(x));
        }
        var inner = new Exception("inner");
        foreach (var text in new string[] { null, "", "深度\0π" })
        {
            string state = text == null ? "null" : text == "" ? "empty" : "custom";
            Emit(state, new OutOfMemoryException(text));
            Emit(state, new InsufficientMemoryException(text));
            Emit(state, new ThreadInterruptedException(text));
            Emit(state + "-inner", new OutOfMemoryException(text, inner));
            Emit(state + "-inner", new InsufficientMemoryException(text, inner));
            Emit(state + "-inner", new ThreadInterruptedException(text, inner));
        }
    }
}
