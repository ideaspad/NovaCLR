using System;
using System.Runtime.CompilerServices;

public static class ClassTargets
{
    public class Parent
    {
        public int Value;
        public Parent(int value) => Value = value;
    }

    public sealed class Child : Parent
    {
        public Child(int value) : base(value) { }
    }

    public sealed class Holder<T>
    {
        public int Value;
        public Holder(int value) => Value = value;
    }

    private sealed class Hidden<T>
    {
        public int Value;
        public Hidden(int value) => Value = value;
    }

    private delegate int Read(Parent state, int x);
    private delegate int ReadChild(Child state, int x);
    private delegate int ReadHolder(Holder<int> state, int x);
    private delegate int ReadHidden(Hidden<int> state, int x);
    private delegate int Two(Parent left, Parent right);
    private delegate int TwoChildren(Parent left, Child right);
    private delegate int Narrow(Child item);
    private delegate int Broad(Parent item);
    private delegate Child MakeChild(Parent state, int x);
    private delegate Parent MakeParent(Parent state, int x);
    private delegate Child ProjectChild(int x);
    private delegate Parent Project(int x);

    public static int Apply(Parent state, int x) => x ^ state.Value;
    public static int Reflect(Parent state, int x) => x ^ state.Value;
    private static int ChildOnly(Child state, int x) => x ^ state.Value;
    private static int Generic(Holder<int> state, int x) => x ^ state.Value;
    private static int Private(Hidden<int> state, int x) => x ^ state.Value;
    private static int Compare(Parent left, Parent right) => left.Value ^ right.Value;
    private static int Specific(Parent left, Child right) => left.Value ^ right.Value;
    private static Child Copy(Parent state, int x) => new Child(x ^ state.Value);
    private static Parent CopyBase(Parent state, int x) => new Parent(x ^ state.Value);

    public static int Simple(int x)
    {
        var state = new Parent(27);
        var d = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), state, new Read(Apply).Method);
        return ReferenceEquals(d.Target, state) ? d(x) : -1;
    }

    public static int Inherited(int x)
    {
        var state = new Child(27);
        var d = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), state, new Read(Apply).Method);
        return ReferenceEquals(d.Target, state) ? d(x) : -2;
    }

    public static int Cell(int x)
    {
        var state = new Holder<int>(27);
        var d = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), state, new ReadHolder(Generic).Method);
        GC.Collect();
        return ReferenceEquals(d.Target, state) ? d(x) : -3;
    }

    public static int HiddenCell(int x)
    {
        var state = new Hidden<int>(27);
        var d = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), state, new ReadHidden(Private).Method);
        return d(x);
    }

    public static int Input(int x)
    {
        var source = new Two(Compare);
        var d = (Narrow)Delegate.CreateDelegate(typeof(Narrow), new Child(27), source.Method);
        return d(new Child(x));
    }

    public static int Output(int x)
    {
        var source = new MakeChild(Copy);
        var d = (Project)Delegate.CreateDelegate(typeof(Project), new Child(27), source.Method);
        return d(x).Value;
    }

    public static int Wrong(int x)
    {
        var state = new Parent(27);
        if (Delegate.CreateDelegate(typeof(Func<int, int>), state, new ReadChild(ChildOnly).Method, false) != null)
            return -4;
        if (Delegate.CreateDelegate(typeof(Broad), state, new TwoChildren(Specific).Method, false) != null)
            return -5;
        if (Delegate.CreateDelegate(typeof(ProjectChild), state, new MakeParent(CopyBase).Method, false) != null)
            return -6;
        try { Delegate.CreateDelegate(typeof(Func<int, int>), new Holder<long>(27), new ReadHolder(Generic).Method); }
        catch (ArgumentException) { return x ^ 27; }
        return -7;
    }

    public static int Lookup(int x)
    {
        var method = typeof(ClassTargets).GetMethod(nameof(Reflect));
        var d = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), new Child(27), method);
        return d(x);
    }

    public static int Callback(int x)
    {
        var d = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), new Child(27),
            typeof(ClassTargets).GetMethod(nameof(Reflect)), true);
        int[] args = new int[1];
        args[0] = x;
        return Array.ConvertAll(args, d)[0];
    }

    private static Func<int, int> saved;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<Parent> Store(int mask)
    {
        Parent state = new Child(mask);
        var method = typeof(ClassTargets).GetMethod(nameof(Reflect));
        saved = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), state, method);
        return new WeakReference<Parent>(state);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Release(int x)
    {
        var callback = saved;
        saved = null;
        GC.Collect();
        return callback(x);
    }

    public static int Lifetime(int x)
    {
        var previous = Store(13);
        GC.Collect();
        var current = Store(27);
        GC.Collect();
        if (previous.TryGetTarget(out _)) return -8;
        int result = Release(x);
        GC.Collect();
        return current.TryGetTarget(out _) ? -9 : result;
    }

    private static void Row(string name, Func<int, int> callback)
    {
        Console.Write("ClassTargets\t" + name);
        foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + callback(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Row(nameof(Simple), Simple);
        Row(nameof(Inherited), Inherited);
        Row(nameof(Cell), Cell);
        Row(nameof(Input), Input);
        Row(nameof(Output), Output);
        Row(nameof(Wrong), Wrong);
        Row(nameof(Lookup), Lookup);
        Row(nameof(Callback), Callback);
        Row(nameof(Lifetime), Lifetime);
        Row(nameof(HiddenCell), HiddenCell);
    }
}
