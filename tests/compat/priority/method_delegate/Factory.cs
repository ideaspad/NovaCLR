using System;

public static class MethodFactory
{
    private delegate int Work(int value);
    private delegate int Read(Parent state, int value);
    public class Parent
    {
        public int Mask;
        public Parent(int mask) => Mask = mask;
        public int Apply(int value) => value ^ Mask;
    }
    public sealed class Child : Parent
    {
        public Child() : base(27) {}
    }
    public static int Static(int x) => x ^ 27;
    public static int WithState(Parent state, int x) => x ^ state.Mask;

    public static int Simple(int x)
    {
        var target = new Work(Static).Method.CreateDelegate(typeof(Work));
        return ((Work)target)(x);
    }
    public static int Generic(int x) =>
        new Work(Static).Method.CreateDelegate<Func<int, int>>()(x);
    public static int Closed(int x)
    {
        var state = new Child();
        var target = new Read(WithState).Method.CreateDelegate(typeof(Func<int, int>), state);
        GC.Collect();
        return ReferenceEquals(target.Target, state) ? ((Func<int, int>)target)(x) : -123;
    }
    public static int Bound(int x)
    {
        var state = new Child();
        var target = new Work(new Parent(1).Apply).Method.CreateDelegate<Work>(state);
        GC.Collect();
        return ReferenceEquals(target.Target, state) ? target(x) : -123;
    }
    public static int Lookup(int x) =>
        typeof(MethodFactory).GetMethod(nameof(WithState))!.CreateDelegate<Func<int, int>>(new Child())(x);
    public static int WrongType(int x)
    {
        try { new Work(Static).Method.CreateDelegate(typeof(int)); }
        catch (ArgumentException ex) { if (ex.ParamName == "delegateType") return x ^ 27; }
        return -123;
    }
    public static int MissingType(int x)
    {
        try { new Work(Static).Method.CreateDelegate(null!); }
        catch (ArgumentNullException ex) { if (ex.ParamName == "delegateType") return x ^ 27; }
        return -123;
    }
    public static int Mismatch(int x)
    {
        var method = new Read(WithState).Method;
        try { method.CreateDelegate<Work>(); }
        catch (ArgumentException) { return method.CreateDelegate<Work>(new Child())(x); }
        return -123;
    }
    public static void Main()
    {
        foreach (var name in new[] { nameof(Simple), nameof(Generic), nameof(Closed), nameof(Bound),
                                      nameof(Lookup), nameof(WrongType), nameof(MissingType), nameof(Mismatch) })
        {
            var target = typeof(MethodFactory).GetMethod(name)!.CreateDelegate<Work>();
            Console.Write("MethodFactory\t" + name);
            foreach (int x in new[] {0, 1, -1, int.MinValue, int.MaxValue})
                Console.Write("\t" + target(x));
            Console.WriteLine();
        }
    }
}
