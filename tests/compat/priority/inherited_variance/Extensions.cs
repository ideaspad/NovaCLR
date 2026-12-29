using Store;

namespace Branches;

public interface IFeed<out T> : ISource<T> { }
public interface IWriter<in T> : ISink<T> { }
public interface IFilter<in T, out U> : IFeed<U>, IWriter<T> { }
public interface IEnvelope<T> : IBox<T> { }

public sealed class TextFilter : IFilter<object, string>
{
    public string Read() => "branch";
    public int Count(int x) => x + 37;
    public int Accept(object value) => value == null ? 19 : 23;
}

public sealed class Numeric : IFeed<int>
{
    public int Read() => 43;
    public int Count(int x) => x ^ 71;
}

public sealed class Parcel : IEnvelope<string>
{
    public int Cost(int x) => x + 53;
}
