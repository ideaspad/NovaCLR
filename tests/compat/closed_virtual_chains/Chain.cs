namespace Dispatch;

public class Choice<T>
{
    public virtual U Take<U>(T seed, U first, U last) => first;
}

public class Label<T>
{
    public virtual object Read<U>(T first, T last, U key) => null!;
}
