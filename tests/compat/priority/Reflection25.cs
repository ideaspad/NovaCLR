using System;

internal interface IReflection25Root { }
internal interface IReflection25Leaf : IReflection25Root { }
internal class Reflection25Base : IReflection25Leaf
{
    public class Inner { }
}
internal sealed class Reflection25Leaf : Reflection25Base { }
internal enum Reflection25Number { None, One }

public static class Reflection25Cases
{
    public class Outer
    {
        public class Inner { }
    }

    public static int Visibility(int x)
    {
        Type t = x < 0 ? typeof(Reflection25Base.Inner) : typeof(Outer.Inner);
        return x ^ (t.IsVisible ? 1 : 0) ^ (t.IsNestedPublic ? 2 : 0);
    }

    public static int Inheritance(int x)
    {
        Type t = x == 0 ? typeof(Reflection25Base) :
            x < 0 ? typeof(Reflection25Leaf) : typeof(Outer);
        return x ^ (t.IsSubclassOf(typeof(Reflection25Base)) ? 1 : 0)
                 ^ (typeof(Reflection25Base).IsAssignableFrom(t) ? 2 : 0)
                 ^ (t.IsAssignableTo(typeof(Reflection25Leaf)) ? 4 : 0)
                 ^ (t.IsSubclassOf(typeof(object)) ? 8 : 0);
    }

    public static int Interfaces(int x)
    {
        Type t = x == 0 ? typeof(IReflection25Leaf) :
            x < 0 ? typeof(Reflection25Leaf) : typeof(Outer);
        return x ^ (t.IsAssignableTo(typeof(IReflection25Root)) ? 1 : 0)
                 ^ (typeof(IReflection25Leaf).IsAssignableFrom(t) ? 2 : 0)
                 ^ (t.IsSubclassOf(typeof(IReflection25Root)) ? 4 : 0)
                 ^ (typeof(object).IsAssignableFrom(t) ? 8 : 0);
    }

    public static int Equality(int x)
    {
        Type t = x == 0 ? typeof(int) : x < 0 ? typeof(Reflection25Leaf) : typeof(uint);
        return x ^ (t.Equals(typeof(int)) ? 1 : 0) ^ (t.IsEquivalentTo(typeof(uint)) ? 2 : 0)
                 ^ (t == typeof(Reflection25Leaf) ? 4 : 0) ^ (t != typeof(int) ? 8 : 0)
                 ^ (t.UnderlyingSystemType == t ? 16 : 0);
    }

    public static int Parents(int x)
    {
        Type t = x == 0 ? typeof(IReflection25Root) :
            x < 0 ? typeof(Reflection25Leaf) : typeof(Reflection25Base);
        return x ^ (t.BaseType == typeof(Reflection25Base) ? 1 : 0)
                 ^ (t.BaseType == typeof(object) ? 2 : 0)
                 ^ (t.BaseType == null ? 4 : 0)
                 ^ (t.GetElementType() == null ? 8 : 0);
    }

    public static int Nulls(int x)
    {
        Type t = typeof(Reflection25Leaf);
        return x ^ (t.Equals(null) ? 1 : 0) ^ (t.IsAssignableTo(null) ? 2 : 0)
                 ^ (t.IsAssignableFrom(null) ? 4 : 0) ^ (t.IsEquivalentTo(null) ? 8 : 0)
                 ^ (int)Type.GetTypeCode(null);
    }

    public static int Codes(int x)
    {
        Type t = x == 0 ? typeof(DayOfWeek) : x < 0 ? typeof(Reflection25Number) : typeof(string);
        return x ^ (int)Type.GetTypeCode(t) ^ ((int)Type.GetTypeCode(typeof(long)) << 5)
                 ^ ((int)Type.GetTypeCode(typeof(Reflection25Leaf)) << 12)
                 ^ ((int)Type.GetTypeCode(typeof(bool)) << 17);
    }

    public static int Underlying(int x)
    {
        Type t = x < 0 ? typeof(Reflection25Number) : typeof(ConsoleColor);
        return x ^ (int)Type.GetTypeCode(t.GetEnumUnderlyingType());
    }

    private static int MapByArity(int x, int y) => unchecked(x * 7 - y);
    private static int MapByArity(int x) => TimeZoneInfo.Local.Id.Length + x;

    public static int NamedOverload(int x)
    {
        var map = (Func<int, int, int>)Delegate.CreateDelegate(
            typeof(Func<int, int, int>), typeof(Reflection25Cases), "MapByArity");
        return map(x, 11);
    }
}
