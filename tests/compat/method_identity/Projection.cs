extern alias Left;
extern alias Right;
using L = Left::Coincident.Frame.Item;
using R = Right::Coincident.Frame.Item;

namespace Wire;

#if ROOT
public class Root<TLeft, TRight, TValue, TArray>
{
    public static TValue Echo(TValue value) => value;
    public static U Mix<U>(TValue first, U second) => second;
    public static U Mix<U>(U first, TValue second) => first;
}

public class Choice<TLeft, TRight, TLeftArray, TRightArray, THolder>
{
    public static int Select(TLeft value) => 1;
    public static int Select(TRight value) => 2;
    public static int Select<U>(U[] values) => values.Length;
    public static int Select(TLeftArray values) => 3;
    public static int Select(TRightArray values) => 4;
    public static int Select(THolder value) => 5;
}
#elif RELAY
public class Adapter<T, U> : Root<L, U, T, T[]> { }
public class Choices<U, V> : Choice<L, U, L[], U[], V> { }
#else
public class Owner<T> : Adapter<T, R> { }
public class Api
{
    public class Methods : Choices<R, Holder<R>> { }
}
public class Holder<T> { }
#endif
