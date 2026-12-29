namespace Grid;

public sealed class Node<T>
{
    public T Value;
    public Node(T value) => Value = value;
    public T Get() => Value;
    public void Set(T item) => Value = item;
}
