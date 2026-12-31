namespace Contracts;

public interface IStamp<T> where T : IStamp<T> { }
public interface IExtra { }

public struct Envelope<T>
#if STRICT
    where T : IStamp<T>, IExtra
#endif
{
    public int Value;
}

public struct OnlyClasses<T>
#if STRICT
    where T : class
#endif
{
    public int Value;
}
