using Channels;
using Branches;

namespace Endpoints;

public class Pipe<T, U> : IFeed<U>, ITag<U>
{
    public T Key;
    public U Value;

    public Pipe(T key, U value)
    {
        Key = key;
        Value = value;
    }

    public virtual U Read<A>(A marker) => Value;
}

public class Split<T, U> : IDuplex<object, U>
{
    public T Key;
    public U Value;

    public Split(T key, U value)
    {
        Key = key;
        Value = value;
    }

    public virtual U Read<A>(A marker) => Value;
    public virtual A Send<A>(object value, A first, A last) => value == null ? first : last;
}

public class TwoWriters<T, U> : IWriter<object>, IWriter<string>
{
    public virtual A Send<A>(object value, A first, A last) => first;
    public virtual A Send<A>(string value, A first, A last) => last;
}
