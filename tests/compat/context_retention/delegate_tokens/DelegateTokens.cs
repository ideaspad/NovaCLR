using System;
using System.Runtime.CompilerServices;

public static class DelegateTokens
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Handles(int value)
    {
        Type a = typeof(Action<int>);
        Type b = typeof(Converter<int, int>);
        Type c = typeof(Func<int, int>);
        return a != b && b != c && c != a ? value ^ 23 : -1;
    }

    public static int Change(int value) => value ^ 37;

    public static int Callback(int value)
    {
        var callback = (Converter<int, int>)Delegate.CreateDelegate(
            typeof(Converter<int, int>), typeof(DelegateTokens), nameof(Change));
        return callback(value);
    }

    public static int Metadata(int value)
    {
        Type[] arguments = typeof(Func<int, int>).GetGenericArguments();
        return value ^ arguments.Length;
    }

    public static int Open(int value)
    {
        Type[] arguments = typeof(Action<>).GetGenericArguments();
        return value ^ arguments.Length;
    }

    public static int Vector(int value)
    {
        Type[] arguments = typeof(Converter<int, int>[]).GetGenericArguments();
        return value ^ arguments.Length;
    }

    private static void Row(string name, Func<int, int> call)
    {
        Console.Write("DelegateTokens\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + call(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        Row(nameof(Handles), Handles);
        Row(nameof(Callback), Callback);
        Row(nameof(Metadata), Metadata);
        Row(nameof(Open), Open);
        Row(nameof(Vector), Vector);
    }
}
