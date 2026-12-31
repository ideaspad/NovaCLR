namespace DispatchCases;

public interface IJoin : IFirst, ISecond
{
    int IDefault.Read(int value) => value + 21;
}

public class Joined : DefaultOnly, IJoin {}
public class InheritedJoin : Joined {}
public class Prior { public virtual int Read(int value) => value + 32; }
public class ClassWinner : Prior, IJoin {}

public interface IOffset<T> { int Map(int value) => value + 40; }
public interface ISpecific<T> : IOffset<T> { int IOffset<T>.Map(int value) => value + 41; }
public class Closed : ISpecific<int>, IOffset<uint> {}

public interface IState
{
    int Add(int value);
    int Twice(int value) => Add(value) + Add(value);
}

public struct Accumulator : IState
{
    public int Total;
    public int Add(int value) => Total += value;
}

public static class Entry
{
    private static int Apply(ILeft receiver, int value) => receiver.Read(value);

    private static ILeft Create() => new Base();

    public static int Pair(int value) => Apply(new Last(), value) + Apply(Create(), value);

    public static int Literal(int value) => Apply(new Last(), 37) + Apply(Create(), 37) + value;

    public static int Explicit(int value) => ((IRight)new Derived()).Read(value);

    public static int Boxed(int value) => Apply(new Counter(), value);

    private static int Mutate<T>(ref T receiver, int value) where T : ILeft => receiver.Read(value);

    public static int Constrained(int value)
    {
        Counter counter = default;
        Mutate(ref counter, value);
        return counter.Count;
    }

    public static int Separate(int value)
    {
        Counter counter = default;
        ILeft copy = counter;
        Apply(copy, value);
        return Apply(copy, 1) + 100 * counter.Count;
    }

    public static int Null(int value)
    {
        try { return ((ILeft)null).Read(++value); }
        catch (System.NullReferenceException) { return value; }
    }

    public static int Default(int value) => ((IDefault)new DefaultOnly()).Read(value);
    public static int Join(int value) => ((IDefault)new InheritedJoin()).Read(value);
    public static int PriorWins(int value) => ((IDefault)new ClassWinner()).Read(value);
    public static int Generic(int value)
    {
        var data = new Closed();
        return 100 * ((IOffset<int>)data).Map(value) + ((IOffset<uint>)data).Map(value);
    }

    private static int Run<T>(ref T data, int value) where T : IState => data.Twice(value);

    public static int DefaultCopy(int value)
    {
        Accumulator data = default;
        int result = Run(ref data, value);
        return data.Total * 100 + result;
    }

    public static int Single(int value)
    {
        _ = new Base();
        return Apply(new Last(), value);
    }

    private static int Compare<T>(T value, T other) where T : System.IComparable<T> =>
        value.CompareTo(other);
    public static int Numeric(int value) => Compare(value, 7);

    public static int BoxAlias(int value)
    {
        IState receiver = new Accumulator();
        IState alias = receiver;
        int sum = Run(ref receiver, value);
        return sum + 100 * alias.Add(0);
    }

    public static int CloneLiteral(int value)
    {
        System.ICloneable source = "literal";
        return source.Clone() == source ? value : 0;
    }

    private static int Use(IChange implementation, int start)
    {
        int cell = start;
        implementation.Change(ref cell, start);
        return cell;
    }

    public static int WriterOnly(int value)
    {
        _ = new Observer();
        return Use(new Writer(), value);
    }

    public static int AlternateWrite(int value) =>
        Use(new Writer(), value) * 100 + Use(new Observer(), value);

    public static int AlternateRead(int value) =>
        Use(new Observer(), value) * 100 + Use(new Writer(), value);
}

public interface IChange { void Change(ref int cell, int input); }
public sealed class Writer : IChange
{
    public void Change(ref int cell, int input) => cell = input + 5;
}

public sealed class Observer : IChange
{
    public void Change(ref int cell, int input) {}
}

public sealed class Adapter<T> : ILeft
{
    public int Read(int value) => value + 11;
}

public static class Sources
{
    private static readonly ILeft Frozen = new Last();
    private static ILeft mutable;
    private static ILeft Make<T>() => new Adapter<T>();
    private static object Vector<T>(int count) => new T[count];
    private static ILeft Choose(int value) => value > 0 ? new Base() : new Last();

    public static int ThroughStatic(int value)
    {
        _ = new Base();
        return Frozen.Read(value);
    }

    public static int ThroughFactory(int value)
    {
        _ = new Base();
        _ = Make<uint>();
        return Make<int>().Read(value);
    }

    public static int ThroughArray(int value)
    {
        _ = Vector<uint>(1);
        return Vector<int>(2).Equals(null) ? 0 : value;
    }

    public static int ThroughMutable(int value)
    {
        mutable = value > 0 ? new Base() : new Last();
        return mutable.Read(value);
    }

    public static int ThroughChoice(int value) => Choose(value).Read(value);

    private static int Probe(System.Array items) => items.Equals(null) ? 0 : 1;

    public static int First(int value)
    {
        _ = new uint[1];
        return value + Probe(new int[1]);
    }

    public static int Both(int value) => value + Probe(new int[1]) + Probe(new uint[1]);

    public static int Reentry(int value) => Bootstrap.Part.Read(value);
}

public sealed class Bootstrap : ILeft
{
    public static readonly ILeft Part = new Bootstrap();
    private int state;

    private Bootstrap()
    {
        try { Part.Read(++state); }
        catch (System.NullReferenceException) { state += 5; }
    }

    public int Read(int value) => value + state;
}

public sealed class Shadow
{
    public new System.Type GetType() => null;
}

public static class RuntimeSources
{
    private static bool Same(object left, object right) => left.GetType() == right.GetType();

    public static int Compare(int value)
    {
        object left = new Base();
        object right = value > 0 ? new Base() : new Last();
        return Same(left, right) ? 11 : 12;
    }

    public static int Missing(int value)
    {
        try { return Same(new Base(), null) ? 1 : 2; }
        catch (System.NullReferenceException) { return value + 10; }
    }

    public static int EqualsExplicitly(int value)
    {
        object left = new Base();
        object right = value > 0 ? new Base() : new Last();
        return left.GetType().Equals(right.GetType()) ? 31 : 32;
    }

    public static int Hidden(int value) => new Shadow().GetType() == null ? value : 0;
}

public delegate int Work(int value);

public class Worker
{
    public virtual int Map<T>(int value) => value + 10;
    public virtual int Grow<T>(int value)
    {
        if (value < 0) return 1;
        Work call = Grow<T[]>;
        return call(-1);
    }
}

public sealed class DerivedWorker : Worker
{
    public override int Map<T>(int value) => value + 20;
}

public static class Capture
{
    private static Work saved;
    private static int Call(Work call, int value) => call(value);
    private static Work Bind<T>(Worker worker) => worker.Map<T>;
    private static int Direct<T>(Worker worker, int value)
    {
        Work work = worker.Map<T>;
        System.GC.Collect();
        return work(value);
    }

    public static int Early(int value) =>
        Call(Bind<int>(value > 0 ? new Worker() : new DerivedWorker()), value);

    public static int Late(int value) =>
        Direct<uint>(value > 0 ? new Worker() : new DerivedWorker(), value);

    public static int SaveOnly(int value)
    {
        saved = new Worker().Grow<int>;
        return value;
    }

    public static int Growing(int value)
    {
        Work call = new Worker().Grow<int>;
        return call(value);
    }
}

public class Recorder
{
    private int cell;
    public virtual int Write<T>(int value)
    {
        Broadcast.Trace = 10 * Broadcast.Trace + 1;
        cell += value;
        System.GC.Collect();
        return cell;
    }
}

public sealed class Stopper : Recorder
{
    public override int Write<T>(int value)
    {
        Broadcast.Trace = 10 * Broadcast.Trace + 2;
        System.GC.Collect();
        if (value < 0) throw null;
        return 99;
    }
}

public static class Broadcast
{
    public static Work First, Middle, Current;
    public static int Trace;
    private static Work Bind<T>(Recorder receiver) => receiver.Write<T>;

    public static int Save(int value)
    {
        First = Bind<int>(new Recorder());
        Middle = Bind<int>(new Stopper());
        return value;
    }

    public static int Run(int value)
    {
        First = Middle = null;
        Trace = 0;
        int result;
        try { result = Current(value); }
        catch (System.NullReferenceException) { result = -7; }
        System.GC.Collect();
        return Trace * 1000 + result;
    }
}

public delegate int Repeat(int value);

public class Repeater
{
    private static int Via(Repeat call, int value) => call(value);
    public virtual int Current<T>(int value)
    {
        if (value < 0) return 3;
        Repeat next = Current<T[]>;
        return Via(next, -1);
    }

    public static int Delayed(int value) => new Repeater().Current<int>(value);
}

public sealed class Book : ILeft
{
    public int Cell;
    public int Read(int value) => Cell += value;

    public ILeft Choose(int value)
    {
        if (value == 1) return new Last();
        if (value == 2) return new Last();
        if (value == 3) return null;
        if (value == 4) throw null;
        return new Last();
    }
}

public static class Exits
{
    private static Book saved;
    private static int position;

    public static int Empty(int value)
    {
        ILeft receiver = null;
        int sequence = value;
        try { return receiver.Read(++sequence); }
        catch (System.NullReferenceException) { return sequence; }
    }

    public static int Either(int value)
    {
        ILeft receiver = value < 0 ? new Last() : null;
        try { return receiver.Read(value); }
        catch (System.NullReferenceException) { return value + 10; }
    }

    public static int Select(int value)
    {
        _ = new Base();
        try { return new Book().Choose(value).Read(value); }
        catch (System.NullReferenceException) { return value + 100; }
    }

    private static ILeft Mixed(int value)
    {
        if (value == 0) return new Base();
        if (value < 0) throw null;
        return new Last();
    }

    public static int Alternate(int value)
    {
        try { return Mixed(value).Read(value); }
        catch (System.NullReferenceException) { return value - 100; }
    }

    public static int Save(int value)
    {
        saved = value < 0 ? null : new Book { Cell = value };
        return value;
    }

    private static int Enter<T>(ref T receiver, int value) where T : ILeft =>
        receiver.Read(value + ++position);

    public static int Apply(int value)
    {
        try { return Enter(ref saved, value); }
        catch (System.NullReferenceException) { return 1000 + position; }
    }

    private static int Read<T>(ref T target, int value) where T : ILeft => target.Read(value);

    public static int Swap(int value)
    {
        ILeft first = new Last();
        ILeft second = new Counter();
        if (value < 0) (first, second) = (second, first);
        int prior = Read(ref first, value);
        first = second;
        System.GC.Collect();
        return 100 * prior + Read(ref first, value);
    }

    public static int TextMiss(int input)
    {
        object text = "abc";
        if (text is IAbsent missing) return missing.Read(input);
        return input + 3;
    }

    public static int TypedMiss(int input)
    {
        object value = saved;
        try { return (value as IAbsent).Read(++input); }
        catch (System.NullReferenceException) { return input + 5; }
    }

    public static int Retained(int input)
    {
        _ = new Base();
        object actual = saved ??= new Book { Cell = input };
        System.GC.Collect();
        return (actual as ILeft).Read(input);
    }

    public static int Both(int input)
    {
        object current = input < 0 ? new Last() : saved;
        try { return (current as ILeft).Read(input); }
        catch (System.NullReferenceException) { return input + 10; }
    }
}

public interface IAbsent { int Read(int value); }
