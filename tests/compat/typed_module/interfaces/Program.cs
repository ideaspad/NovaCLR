using System;

public interface IBase { int Value(); }
public interface ILeft : IBase { }
public interface IRight : IBase { }
public interface IDiamond : ILeft, IRight { }
public interface IUnrelated { int Value(); }
public interface IOpen<T> { T Identity(T input); }

public abstract class Base : IDiamond
{
    public abstract int Value();
}

public class Open<T> { }
public static class Family
{
    public abstract class Middle : Base { }
}

public class Derived : Family.Middle
{
    public override int Value() => 1;
}

public sealed class Leaf : Derived, IUnrelated { }
public sealed class Unrelated : IUnrelated
{
    public int Value() => 2;
}

public static class Cases
{
    public static IBase Field;
    public static ILeft Upcast(Base value) => value;
    // Supply independent TypeRef rows for the native metadata variants.
    public static Type[] SpareReferences() => [typeof(Environment), typeof(Math), typeof(ConsoleColor)];

    public static void Main()
    {
        Type[] types = [typeof(IBase), typeof(ILeft), typeof(IRight), typeof(IDiamond),
                        typeof(IUnrelated), typeof(Base), typeof(Derived), typeof(Leaf),
                        typeof(Unrelated), typeof(Family.Middle)];
        foreach (Type target in types)
        {
            foreach (Type source in types)
            {
                int compatible = target.IsAssignableFrom(source) ? 1 : 0;
                Console.WriteLine($"{target.MetadataToken} {source.MetadataToken} {compatible}");
            }
        }
    }
}
