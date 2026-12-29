using Microsoft.VisualBasic;

public static class RouteCases
{
    public static int Sum(int input)
    {
        int[] values = input == 0 ? [1, 2, 3] : [int.MaxValue, 1];
        int result;
        try { result = Enumerable.Sum(values); }
        catch (OverflowException) { result = -1; }
        if (input == 0)
            return values[0] == 1 && values[1] == 2 && values[2] == 3 ? result : -2;
        return values[0] == int.MaxValue && values[1] == 1 ? result : -2;
    }

    public static int Grow(int input)
    {
        var list = new List<int>(1) { 5, input };
        return list[0] == 5 && list.Count == 2 ? list[1] : 42;
    }

    public static int TypeOf(int input) => new object().GetType() == typeof(object) ? 1 : 0;

    public static int Main()
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        void Emit(string type, string name, Func<int, int> method) =>
            Console.WriteLine(type + "\t" + name + "\t" + string.Join("\t", inputs.Select(method)));
        Emit(nameof(RouteCases), nameof(Sum), Sum);
        Emit(nameof(RouteCases), nameof(Grow), Grow);
        Emit(nameof(RouteCases), nameof(TypeOf), TypeOf);
        Emit(typeof(Conversion).FullName!, "Fix", Conversion.Fix);
        Emit(typeof(Conversion).FullName!, "Int", Conversion.Int);
        Emit(typeof(Strings).FullName!, "Len", Strings.Len);
        return 0;
    }
}
