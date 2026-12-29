namespace Wire;

public interface ISource<out T>
{
    T Read();
    int Sample(int x);
}

public interface ISink<in T>
{
    int Submit(T value);
}

public interface IConversion<in TFrom, out TTo>
{
    TTo Convert(TFrom value);
}

public interface IMeasure<out T>
{
    int Measure(int x);
}

public interface IFixed<T>
{
    int Value(int x);
}

public class TextSource : ISource<string>
{
    private readonly string _name;
    private readonly int _seed;
    public TextSource(string name, int x)
    {
        _name = name;
#if TWIN
        _seed = x - 193;
#else
        _seed = x + 29;
#endif
    }

    public string Read() => _name;
    public virtual int Sample(int x) => Step(x) - _seed;
    public virtual int Step(int x) => x + _seed * 3;
}

public sealed class ExplicitSource : ISource<string>, ISource<object>
{
    private readonly string _text;
    private readonly int _seed;

    public ExplicitSource(string text, int x)
    {
        _text = text;
        _seed = x ^ 83;
    }

    string ISource<string>.Read() => _text;
    object ISource<object>.Read() => null!;
    int ISource<string>.Sample(int x) => x - _seed * 3;
    int ISource<object>.Sample(int x) => _seed + x * 7;
}

public sealed class GeneralSink : ISink<object>
{
    private readonly int _seed;
    public GeneralSink(int x) => _seed = x + 41;
    public int Submit(object value) => value == null ? -_seed : _seed * 5;
}

public sealed class MultipleSink : ISink<object>, ISink<string>
{
    private readonly int _seed;
    public MultipleSink(int x) => _seed = x - 53;
    public int Submit(object value) => value == null ? -_seed : _seed + 11;
    public int Submit(string value) => value == null ? _seed : _seed + 211;
}

public sealed class TextConversion : IConversion<object, string>
{
    private readonly string _name;
    public TextConversion(string value) => _name = value;
    public string Convert(object value) => value == null ? null! : _name;
}

public sealed class NumberSource : IMeasure<int>
{
    public int Measure(int x) => x + 73;
}

public sealed class TextFixed : IFixed<string>
{
    public int Value(int x) => x - 79;
}

public class Parent
{
    public int Weight;
    public Parent(int x) => Weight = x + 311;
}

public sealed class Child : Parent
{
    public Child(int x) : base(x - 19) { }
}

public sealed class AnimalSink : ISink<Parent>
{
    public int Submit(Parent value) => value.Weight + 139;
}

public sealed class AnimalEcho : IConversion<Child, Child>
{
    public Child Convert(Child value) => value;
}

public sealed class ObjectSource : ISource<object>
{
    public object Read() => null!;
    public int Sample(int x) => x + 83;
}

public sealed class TextSink : ISink<string>
{
    public int Submit(string value) => value == null ? 97 : 211;
}

public sealed class ParentMeasure : IMeasure<Parent>
{
    public int Measure(int x) => x - 401;
}

public sealed class ChildMeasure : IMeasure<Child>
{
    public int Measure(int x) => x + 401;
}

public sealed class OtherReturn { }

public sealed class ProjectedSource : ISource<OtherReturn>
{
    public OtherReturn Read() => null!;
    public int Sample(int x) => x + 439;
}

public sealed class FirstGeneral : ISink<object>, ISink<Parent>
{
    public int Submit(object value) => value == null ? 443 : 449;
    public int Submit(Parent value) => value.Weight + 457;
}

public sealed class FirstParent : ISink<Parent>, ISink<object>
{
    public int Submit(object value) => value == null ? 461 : 463;
    public int Submit(Parent value) => value.Weight + 467;
}
