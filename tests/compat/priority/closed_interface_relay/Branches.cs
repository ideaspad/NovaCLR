using Channels;

namespace Branches;

public interface IFeed<out T> : IPull<T> { }
public interface IWriter<in T> : IPush<T> { }
public interface IDuplex<in T, out U> : IWriter<T>, IFeed<U> { }
