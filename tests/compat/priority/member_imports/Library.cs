#pragma warning disable CS0169
namespace Distant;

public class Payload { }

public class Origin<T>
{
    public T Item;
    public T Data { get; private set; }
    public T Same => Item;
    public int Mark => 42;
    public Payload Masked => null;
    public Payload Mirror => null;
    public Payload Body;
    public static T Shared;
    public static T Caption { get; set; }
    protected T Protected;
    private T Hidden;
}

public class Route<K, V> : Origin<V>
{
    public K Key;
    public V Extra { get; protected set; }
}

public class Plain
{
    public int Number;
    public string Label => "remote";
}
