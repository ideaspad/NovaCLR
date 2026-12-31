namespace Nova.Tests;

public static class EmptyCases
{
    // Same field name and modifiers as String.Empty. The CLR default is null.
    public static readonly string Empty;

    public static int FieldFirst(int value)
    {
        object first = string.Empty;
        System.GC.Collect();
        object second = "";
        if ((object)Empty != null) return -2;
        return first == second ? value : -1;
    }

    public static int LiteralFirst(int value)
    {
        object first = "";
        System.GC.Collect();
        object second = string.Empty;
        if ((object)Empty != null) return -2;
        return first == second ? value : -1;
    }
}
