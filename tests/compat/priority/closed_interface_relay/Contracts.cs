namespace Channels;

public interface IPull<out T>
{
    T Read<A>(A marker);
}

public interface IPush<in T>
{
    A Send<A>(T value, A first, A last);
}

public interface ITag<T> { }
