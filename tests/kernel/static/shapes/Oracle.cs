using System;

using Evidence;

if (Environment.Version != new Version(10, 0, 14)) throw new InvalidOperationException();

// Adding unrelated methods may move a MethodDef. Expected values come
// from the C# expressions, independently of the metadata row numbers.
static int Expected(string name, int n) => name switch
{
    nameof(Consumer.Fields) => n * 2 + 1,
    nameof(Consumer.Spread) => n < 0 ? 6 * n + 36 : 20 * (n + 2),
    nameof(Consumer.Closed) => n + 9,
    nameof(Delivery.Nested) => n == 0 ? 701 : (n < 0 ? 15 : 40) - n,
    nameof(Delivery.Recovery) => n == 0 ? 58164 : 28098 + 100 * n + (n < 0 ? 40 : 90),
    nameof(Consumer.Handles) => n < 0 ? 8 * n - 11 : n == 0 ? 73 : 8 * n + 10,
    nameof(Consumer.Filtered) => n + (n < 0 ? -3 : 1),
    nameof(Consumer.Protected) => n * 2 + (n < 0 ? -2 : 5),
    nameof(Consumer.Cleanup) => 2 - n * 2,
    _ => throw new InvalidOperationException(name)
};

Console.WriteLine("owner,method,token,argument,expected,collections");
var inputs = new[] { -8, 0, 11, int.MinValue, int.MaxValue };
var methods = new Func<int, int>[]
{
    Consumer.Fields, Consumer.Spread, Consumer.Closed, Delivery.Nested, Delivery.Recovery,
    Consumer.Handles, Consumer.Filtered, Consumer.Protected, Consumer.Cleanup
};
foreach (var method in methods)
{
    foreach (int n in inputs)
    {
        int result = method(n);
        if (result != Expected(method.Method.Name, n) || result != method(n))
            throw new InvalidOperationException(method.Method.Name);
        // Expected explicit calls in the source, independent of automatic GC.
        int calls = method.Method.Name switch
        {
            nameof(Consumer.Fields) or nameof(Delivery.Recovery) or nameof(Consumer.Protected) => 2,
            nameof(Delivery.Nested) => n == 0 ? 1 : 2,
            nameof(Consumer.Cleanup) => n == 0 ? 0 : 1,
            _ => 0
        };
        Console.WriteLine($"{method.Method.DeclaringType.FullName},{method.Method.Name}," +
                          $"{method.Method.MetadataToken},{n},{result},{calls}");
    }
}
Console.Error.WriteLine(typeof(GC).GetMethod(nameof(GC.Collect), Type.EmptyTypes).MetadataToken);
