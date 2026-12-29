namespace Store;

public interface ISource<out T>
{
    T Read();
    int Count(int x);
}

public interface ISink<in T>
{
    int Accept(T value);
}

public interface IBox<T>
{
    int Cost(int x);
}

public class Parent { }
public sealed class Child : Parent { }
